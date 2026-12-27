// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Burner/PasskeyPlugin.h"

#include <appmodel.h>  // GetCurrentPackageFullName
#include <commctrl.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "Ids.h"
#include "Localization.h"
#include "Log.h"
#include "Sdk.h"
#include "Sidecar/Areas/Burner/PasskeyPluginAbi.h"
#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar::burner {
namespace {

using namespace passkeys;
using abi::Functions;

using Passkeys = urnet::SidecarWindowsPasskeys;
using Request = urnet::SidecarWindowsPasskeyRequest;
using Reply = urnet::SidecarWindowsPasskeyReply;
using ListedCredential = urnet::SidecarWindowsPasskeyCredential;

// Windows may have started the app for the question: the sign-in is read and the sidecar opens
constexpr std::chrono::seconds kOpening{30};
// a burst of changes to the logins is one look at them
constexpr std::chrono::seconds kBetweenLists{1};
// as the app ends
constexpr std::chrono::milliseconds kEnding{500};

constexpr int kNextAccounts = 900;
constexpr int kFirstAccount = 1000;

PasskeyPlugin* current = nullptr;

HRESULT Result(uint32_t value) { return static_cast<HRESULT>(value); }

// webauthn.dll's functions, or null where this Windows lacks one of them.
const Functions* Dll() {
  static const std::optional<Functions> found = []() -> std::optional<Functions> {
    const HMODULE dll = ::LoadLibraryExW(L"webauthn.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!dll) return std::nullopt;
    Functions all;
    bool complete = true;
    const auto take = [&](auto& function, const char* name) {
      function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(
          reinterpret_cast<void*>(::GetProcAddress(dll, name)));
      complete = complete && function;
    };
    take(all.GetAuthenticatorState, "WebAuthNPluginGetAuthenticatorState");
    take(all.AddAuthenticator, "WebAuthNPluginAddAuthenticator");
    take(all.FreeAddAuthenticatorResponse, "WebAuthNPluginFreeAddAuthenticatorResponse");
    take(all.AddCredentials, "WebAuthNPluginAuthenticatorAddCredentials");
    take(all.RemoveCredentials, "WebAuthNPluginAuthenticatorRemoveCredentials");
    take(all.RemoveAllCredentials, "WebAuthNPluginAuthenticatorRemoveAllCredentials");
    take(all.GetAllCredentials, "WebAuthNPluginAuthenticatorGetAllCredentials");
    take(all.FreeCredentialDetailsArray, "WebAuthNPluginAuthenticatorFreeCredentialDetailsArray");
    take(all.GetOperationSigningPublicKey, "WebAuthNPluginGetOperationSigningPublicKey");
    take(all.FreePublicKeyResponse, "WebAuthNPluginFreePublicKeyResponse");
    take(all.DecodeMakeCredentialRequest, "WebAuthNDecodeMakeCredentialRequest");
    take(all.FreeDecodedMakeCredentialRequest, "WebAuthNFreeDecodedMakeCredentialRequest");
    take(all.EncodeMakeCredentialResponse, "WebAuthNEncodeMakeCredentialResponse");
    take(all.DecodeGetAssertionRequest, "WebAuthNDecodeGetAssertionRequest");
    take(all.FreeDecodedGetAssertionRequest, "WebAuthNFreeDecodedGetAssertionRequest");
    take(all.EncodeGetAssertionResponse, "WebAuthNEncodeGetAssertionResponse");
    take(all.RegisterStatusChangeCallback, "WebAuthNPluginRegisterStatusChangeCallback");
    take(all.UnregisterStatusChangeCallback, "WebAuthNPluginUnregisterStatusChangeCallback");
    if (!complete) return std::nullopt;
    return all;
  }();
  return found ? &*found : nullptr;
}

// The sdk's bytes, which cross in hex. None for what isn't hex: Windows refuses such an answer.
std::vector<uint8_t> BytesOf(const std::string& hex) { return Unhex(hex).value_or(std::vector<uint8_t>{}); }

std::string TextOf(PCWSTR text) { return text ? winrt::to_string(text) : std::string(); }

template <class Decoded>
using Owned = std::unique_ptr<Decoded, void(WINAPI*)(Decoded*)>;

}  // namespace

struct PasskeyPlugin::State {
  std::mutex mutex;
  std::condition_variable changed;

  // ---- what the UI thread says ----
  std::shared_ptr<const Attached> attached;
  bool signedIn = false;
  bool look = true;
  bool turnOn = false;
  bool ending = false;
  // set last by the thread
  bool ended = false;

  // ---- what Windows' calls use ----
  // null while no sidecar is open
  std::shared_ptr<const Passkeys> passkeys;
  // the question that is open by Windows' name for it, "" for none
  std::string question;
  bool takenBack = false;
  // the dialog that asks which account
  HWND asking = nullptr;

  Post main;
};

namespace {

using State = PasskeyPlugin::State;

// A question of Windows', for as long as it is open. One at a time, as Windows' own dialog is.
class Question {
 public:
  Question(State& state, const GUID& transaction)
      : state_(state), id_(Hex(reinterpret_cast<const uint8_t*>(&transaction), sizeof(transaction))) {
    std::lock_guard lock(state_.mutex);
    if (state_.ending || !state_.question.empty()) return;
    state_.question = id_;
    state_.takenBack = false;
    open_ = true;
  }
  ~Question() {
    if (!open_) return;
    std::lock_guard lock(state_.mutex);
    state_.question.clear();
  }
  Question(const Question&) = delete;
  Question& operator=(const Question&) = delete;

  bool isOpen() const { return open_; }
  const std::string& id() const { return id_; }

  // Null where none opened in time, or Windows took the question back.
  std::shared_ptr<const Passkeys> Await() {
    std::unique_lock lock(state_.mutex);
    state_.changed.wait_for(lock, kOpening, [this] { return state_.passkeys || state_.takenBack || state_.ending; });
    return state_.takenBack || state_.ending ? nullptr : state_.passkeys;
  }
  bool isTakenBack() {
    std::lock_guard lock(state_.mutex);
    return state_.takenBack || state_.ending;
  }
  // The dialog came, or went with null. One that comes after the question went closes.
  void SetAsking(HWND dialog) {
    std::lock_guard lock(state_.mutex);
    state_.asking = dialog;
    if (dialog && (state_.takenBack || state_.ending)) ::PostMessageW(dialog, TDM_CLICK_BUTTON, IDCANCEL, 0);
  }

 private:
  State& state_;
  const std::string id_;
  bool open_ = false;
};

// With the mutex held: the open question ends without an answer.
void TakeBack(State& state) {
  state.takenBack = true;
  if (state.asking) ::PostMessageW(state.asking, TDM_CLICK_BUTTON, IDCANCEL, 0);
  state.changed.notify_all();
}

// The daemon's prompt opens over the window that asks, and over the app's own again after that.
class PromptOver {
 public:
  explicit PromptOver(HWND window) {
    if (window && ::IsWindow(window)) Set(window);
  }
  ~PromptOver() {
    const HWND front = ::GetForegroundWindow();
    DWORD process = 0;
    if (front) ::GetWindowThreadProcessId(front, &process);
    Set(process == ::GetCurrentProcessId() ? front : nullptr);
  }
  PromptOver(const PromptOver&) = delete;
  PromptOver& operator=(const PromptOver&) = delete;

 private:
  static void Set(HWND window) {
    urnet::setSidecarInAppPromptWindow(static_cast<int64_t>(reinterpret_cast<intptr_t>(window)));
  }
};

HRESULT CALLBACK OnAccounts(HWND dialog, UINT event, WPARAM, LPARAM, LONG_PTR question) {
  if (event == TDN_CREATED) {
    ::SetForegroundWindow(dialog);
    reinterpret_cast<Question*>(question)->SetAsking(dialog);
  } else if (event == TDN_DESTROYED) {
    reinterpret_cast<Question*>(question)->SetAsking(nullptr);
  }
  return S_OK;
}

// Which of the person's accounts at the site. Windows' own dialog, over the window that asks:
// the app may have no window of its own now.
int64_t ChooseAccount(Question& question, HWND window, const std::string& site, const std::vector<std::string>& accounts) {
  const std::wstring title = Format("burner_provider_get_passkey", std::wstring(winrt::to_hstring(site)));
  const std::wstring next = Localized("next");
  const std::wstring cancel = Localized("cancel");
  for (size_t first = 0;;) {
    const AccountPage page = PageOf(first, accounts.size());
    std::vector<std::wstring> words;
    std::vector<TASKDIALOG_BUTTON> buttons;
    words.reserve(page.count);
    for (size_t i = 0; i < page.count; ++i) words.push_back(ButtonWords(std::wstring(winrt::to_hstring(accounts[page.first + i]))));
    for (size_t i = 0; i < page.count; ++i) buttons.push_back({kFirstAccount + static_cast<int>(i), words[i].c_str()});
    if (page.more) buttons.push_back({kNextAccounts, next.c_str()});
    buttons.push_back({IDCANCEL, cancel.c_str()});
    TASKDIALOGCONFIG config{.cbSize = sizeof(TASKDIALOGCONFIG)};
    config.hwndParent = window && ::IsWindow(window) ? window : nullptr;
    config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW | TDF_USE_COMMAND_LINKS_NO_ICON;
    if (kit::LaidOutFromRight()) config.dwFlags |= TDF_RTL_LAYOUT;
    config.pszWindowTitle = L"URnetwork";
    config.pszMainInstruction = title.c_str();
    config.cButtons = static_cast<UINT>(buttons.size());
    config.pButtons = buttons.data();
    config.nDefaultButton = kFirstAccount;
    config.pfCallback = OnAccounts;
    config.lpCallbackData = reinterpret_cast<LONG_PTR>(&question);
    int pressed = IDCANCEL;
    if (const HRESULT asked = ::TaskDialogIndirect(&config, &pressed, nullptr, nullptr); FAILED(asked)) {
      LogError("passkeys: no dialog for the account ({:#x})", static_cast<uint32_t>(asked));
      return -1;
    }
    if (question.isTakenBack()) return -1;
    if (pressed == kNextAccounts) {
      first = page.first + page.count;
      continue;
    }
    const int64_t chosen = pressed - kFirstAccount;
    return chosen >= 0 && chosen < static_cast<int64_t>(page.count) ? static_cast<int64_t>(page.first) + chosen : -1;
  }
}

// Whether Windows signed these bytes for this app's plugin.
bool IsWindows(const Functions& dll, const abi::OperationRequest& request) {
  DWORD size = 0;
  BYTE* key = nullptr;
  if (FAILED(dll.GetOperationSigningPublicKey(ids::kPasskeyPluginClsid, &size, &key)) || !key) return false;
  const bool verified = urnet::sidecarWindowsPasskeyVerified(
      key, static_cast<int32_t>(size), request.encoded, static_cast<int32_t>(request.encodedSize), request.signature,
      static_cast<int32_t>(request.signatureSize));
  dll.FreePublicKeyResponse(key);
  return verified;
}

Request RequestOf(DWORD rpIdSize, const BYTE* rpId, DWORD hashSize, const BYTE* hash, const abi::CredentialList& credentials,
                  const abi::AuthenticatorOptions* options) {
  Request request = urnet::newSidecarWindowsPasskeyRequest(
      rpId ? std::string(reinterpret_cast<const char*>(rpId), rpIdSize) : std::string(), hash,
      hash ? static_cast<int32_t>(hashSize) : 0);
  for (DWORD i = 0; credentials.credentials && i < credentials.count; ++i) {
    const abi::CredentialEx* credential = credentials.credentials[i];
    if (credential && credential->id) request.addCredential(credential->id, static_cast<int32_t>(credential->idSize));
  }
  // 0 is not said, which is that somebody must be there
  if (options && options->present < 0) request.setWithoutPerson();
  return request;
}

HRESULT ResultOfReply(const Reply& reply) {
  if (!reply) return E_FAIL;
  const std::string outcome = reply.outcome();
  const uint32_t result = ResultOf(outcome);
  if (result != kAnswered) LogInfo("passkeys: Windows asked, and it is {} {}", outcome, reply.errorId());
  return Result(result);
}

HRESULT Make(const Functions& dll, const abi::OperationRequest& asked, Question& question, abi::OperationResponse& response) {
  abi::MakeCredentialRequest* raw = nullptr;
  if (const HRESULT read = dll.DecodeMakeCredentialRequest(asked.encodedSize, asked.encoded, &raw); FAILED(read)) return read;
  const Owned<abi::MakeCredentialRequest> decoded(raw, dll.FreeDecodedMakeCredentialRequest);
  if (!decoded) return E_FAIL;
  const Request request = RequestOf(decoded->rpIdSize, decoded->rpId, decoded->clientDataHashSize, decoded->clientDataHash,
                                    decoded->excluded, decoded->options);
  if (const abi::UserEntity* user = decoded->user) {
    request.setUser(user->id, user->id ? static_cast<int32_t>(user->idSize) : 0, TextOf(user->name));
  }
  for (DWORD i = 0; decoded->algorithms.parameters && i < decoded->algorithms.count; ++i) {
    const abi::CoseParameter& one = decoded->algorithms.parameters[i];
    if (one.type && std::wstring_view(one.type) == abi::kPublicKey) request.addAlgorithm(one.algorithm);
  }
  const std::shared_ptr<const Passkeys> passkeys = question.Await();
  if (!passkeys) return question.isTakenBack() ? Result(kUserCancelled) : E_FAIL;
  const PromptOver over(asked.window);
  const Reply reply = passkeys->create(request, question.id());
  if (const HRESULT result = ResultOfReply(reply); FAILED(result)) return result;
  std::vector<uint8_t> authenticatorData = BytesOf(reply.authenticatorData());
  abi::CredentialAttestation attestation{};
  attestation.version = abi::kCredentialAttestationVersion;
  attestation.format = abi::kAttestationNone;
  attestation.authenticatorDataSize = static_cast<DWORD>(authenticatorData.size());
  attestation.authenticatorData = authenticatorData.data();
  return dll.EncodeMakeCredentialResponse(&attestation, &response.encodedSize, &response.encoded);
}

HRESULT Use(const Functions& dll, const abi::OperationRequest& asked, Question& question, abi::OperationResponse& response) {
  abi::GetAssertionRequest* raw = nullptr;
  if (const HRESULT read = dll.DecodeGetAssertionRequest(asked.encodedSize, asked.encoded, &raw); FAILED(read)) return read;
  const Owned<abi::GetAssertionRequest> decoded(raw, dll.FreeDecodedGetAssertionRequest);
  if (!decoded) return E_FAIL;
  const Request request = RequestOf(decoded->rpIdSize, decoded->rpId, decoded->clientDataHashSize, decoded->clientDataHash,
                                    decoded->allowed, decoded->options);
  const std::shared_ptr<const Passkeys> passkeys = question.Await();
  if (!passkeys) return question.isTakenBack() ? Result(kUserCancelled) : E_FAIL;
  const PromptOver over(asked.window);
  const Reply reply = passkeys->signIn(
      request, question.id(), [&question, window = asked.window](std::string site, std::optional<urnet::StringList> accounts) -> int64_t {
        return accounts ? ChooseAccount(question, window, site, *accounts) : -1;
      });
  if (const HRESULT result = ResultOfReply(reply); FAILED(result)) return result;
  std::vector<uint8_t> credentialId = BytesOf(reply.credentialId());
  std::vector<uint8_t> authenticatorData = BytesOf(reply.authenticatorData());
  std::vector<uint8_t> signature = BytesOf(reply.signature());
  std::vector<uint8_t> userHandle = BytesOf(reply.userHandle());
  abi::UserEntity user{};
  user.version = abi::kUserEntityVersion;
  user.idSize = static_cast<DWORD>(userHandle.size());
  user.id = userHandle.data();
  abi::GetAssertionResponse answer{};
  answer.assertion.version = abi::kAssertionVersion;
  answer.assertion.credential = {abi::kCredentialVersion, static_cast<DWORD>(credentialId.size()), credentialId.data(),
                                 abi::kPublicKey};
  answer.assertion.authenticatorDataSize = static_cast<DWORD>(authenticatorData.size());
  answer.assertion.authenticatorData = authenticatorData.data();
  answer.assertion.signatureSize = static_cast<DWORD>(signature.size());
  answer.assertion.signature = signature.data();
  answer.assertion.userIdSize = user.idSize;
  answer.assertion.userId = user.id;
  answer.user = &user;
  answer.credentialCount = 1;
  return dll.EncodeGetAssertionResponse(&answer, &response.encodedSize, &response.encoded);
}

using Answer = HRESULT (*)(const Functions&, const abi::OperationRequest&, Question&, abi::OperationResponse&);

// Any program can call this: nothing of a request is read, and nobody is asked anything, before
// it is known to be Windows' own.
HRESULT Ask(State& state, const abi::OperationRequest* request, abi::OperationResponse* response, Answer answer) noexcept {
  if (!response) return E_POINTER;
  *response = {};
  const Functions* dll = Dll();
  if (!request || !request->encoded || !request->signature || request->encodedSize > INT32_MAX || request->signatureSize > INT32_MAX) {
    return E_INVALIDARG;
  }
  if (!dll) return Result(kNotSupported);
  try {
    if (!IsWindows(*dll, *request)) {
      LogError("passkeys: a request that Windows didn't sign is refused");
      return Result(kNotWindows);
    }
    if (request->type != abi::kRequestCtap2Cbor) return Result(kNotSupported);
    Question question(state, request->transactionId);
    if (!question.isOpen()) return Result(kBusy);
    return answer(*dll, *request, question, *response);
  } catch (...) {
    LogError("passkeys: an answer to Windows failed");
    return E_FAIL;
  }
}

// What Windows calls, on COM's threads.
struct Authenticator : winrt::implements<Authenticator, abi::IPluginAuthenticator> {
  explicit Authenticator(std::shared_ptr<State> state) : state_(std::move(state)) {}

  HRESULT STDMETHODCALLTYPE MakeCredential(const abi::OperationRequest* request, abi::OperationResponse* response) noexcept override {
    return Ask(*state_, request, response, Make);
  }
  HRESULT STDMETHODCALLTYPE GetAssertion(const abi::OperationRequest* request, abi::OperationResponse* response) noexcept override {
    return Ask(*state_, request, response, Use);
  }
  // Whoever knows the question's name can take it back: that answers nothing.
  HRESULT STDMETHODCALLTYPE CancelOperation(const abi::CancelRequest* request) noexcept override {
    if (!request) return E_INVALIDARG;
    try {
      const std::string id = Hex(reinterpret_cast<const uint8_t*>(&request->transactionId), sizeof(GUID));
      std::shared_ptr<const Passkeys> passkeys;
      {
        std::lock_guard lock(state_->mutex);
        if (state_->question != id) return Result(kNotFound);
        TakeBack(*state_);
        passkeys = state_->passkeys;
      }
      if (passkeys) passkeys->cancel(id);
      return S_OK;
    } catch (...) {
      return E_FAIL;
    }
  }
  // Each use asks the person anew, so what is locked is an app without its sidecar.
  HRESULT STDMETHODCALLTYPE GetLockStatus(abi::LockStatus* status) noexcept override {
    if (!status) return E_POINTER;
    std::lock_guard lock(state_->mutex);
    *status = state_->passkeys ? abi::LockStatus::Unlocked : abi::LockStatus::Locked;
    return S_OK;
  }

 private:
  const std::shared_ptr<State> state_;
};

struct Factory : winrt::implements<Factory, ::IClassFactory> {
  explicit Factory(std::shared_ptr<State> state) : state_(std::move(state)) {}

  HRESULT STDMETHODCALLTYPE CreateInstance(::IUnknown* outer, REFIID iid, void** object) noexcept override {
    if (!object) return E_POINTER;
    *object = nullptr;
    if (outer) return CLASS_E_NOAGGREGATION;
    try {
      return winrt::make<Authenticator>(state_)->QueryInterface(iid, object);
    } catch (...) {
      return winrt::to_hresult();
    }
  }
  HRESULT STDMETHODCALLTYPE LockServer(BOOL) noexcept override { return S_OK; }

 private:
  const std::shared_ptr<State> state_;
};

void Wake(State& state) {
  {
    std::lock_guard lock(state.mutex);
    state.look = true;
  }
  state.changed.notify_all();
}

// The thread that talks with webauthn.dll while no question is open: Burner among Windows'
// passkey managers, and Windows' list of its accounts.
class Keeper {
 public:
  explicit Keeper(std::shared_ptr<State> state) : state_(std::move(state)) {}

  void Run() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    if (dll_) {
      const winrt::com_ptr<::IClassFactory> factory = winrt::make<Factory>(state_).as<::IClassFactory>();
      const HRESULT served = ::CoRegisterClassObject(ids::kPasskeyPluginClsid, factory.get(), CLSCTX_LOCAL_SERVER,
                                                     REGCLS_MULTIPLEUSE, &served_);
      if (FAILED(served)) LogError("passkeys: Windows can't call the app ({:#x})", static_cast<uint32_t>(served));
    }
    while (Turn()) {
    }
    if (served_) ::CoRevokeClassObject(served_);
    if (told_) dll_->UnregisterStatusChangeCallback(&told_);
    changes_ = {};
    passkeys_.reset();
  }

 private:
  bool Turn() {
    std::shared_ptr<const Attached> attached;
    bool signedIn = false, turnOn = false;
    {
      std::unique_lock lock(state_->mutex);
      const auto now = [this] { return state_->ending || state_->turnOn || state_->attached != attached_ || state_->signedIn != signedIn_; };
      state_->changed.wait(lock, [&] { return now() || state_->look; });
      state_->changed.wait_until(lock, listed_ + kBetweenLists, now);
      if (state_->ending) return false;
      attached = state_->attached;
      signedIn = state_->signedIn;
      turnOn = std::exchange(state_->turnOn, false);
      state_->look = false;
    }
    if (attached != attached_) Open(std::move(attached));
    const bool left = signedIn_ && !signedIn;
    signedIn_ = signedIn;
    Standing standing = dll_ ? StandingNow() : Standing::Old;
    if (turnOn) refused_ = standing == Standing::Off && !known_ && !Add();
    if (refused_ && !known_ && dll_) standing = Standing::Refused;
    if (known_ && !told_ && FAILED(dll_->RegisterStatusChangeCallback(OnStatus, state_.get(), ids::kPasskeyPluginClsid, &told_))) told_ = 0;
    // a list that is there from an earlier sign-in, or from before the person turned it off
    if (known_ && (left || (standing == Standing::Off && standing_ != Standing::Off))) dll_->RemoveAllCredentials(ids::kPasskeyPluginClsid);
    if (standing == Standing::On && passkeys_) List();
    standing_ = standing;
    listed_ = std::chrono::steady_clock::now();
    state_->main([standing, open = turnOn && known_] {
      if (PasskeyPlugin* now = PasskeyPlugin::Current()) now->Took(standing, open);
    });
    return true;
  }

  // The logins of the sidecar that is open now.
  void Open(std::shared_ptr<const Attached> attached) {
    attached_ = std::move(attached);
    changes_ = {};
    passkeys_.reset();
    if (attached_) {
      try {
        auto passkeys = std::make_shared<Passkeys>(attached_->sidecar.openWindowsPasskeys(*attached_->api));
        if (*passkeys) {
          changes_ = passkeys->addListener([weak = std::weak_ptr<State>(state_)] {
            if (const auto state = weak.lock()) Wake(*state);
          });
          passkeys_ = std::move(passkeys);
        }
      } catch (...) {
        LogError("passkeys: the logins didn't open");
      }
    }
    {
      std::lock_guard lock(state_->mutex);
      state_->passkeys = passkeys_;
    }
    state_->changed.notify_all();
  }

  Standing StandingNow() {
    abi::AuthenticatorState now = abi::AuthenticatorState::Disabled;
    const HRESULT read = dll_->GetAuthenticatorState(ids::kPasskeyPluginClsid, &now);
    known_ = SUCCEEDED(read);
    if (FAILED(read) && read != Result(kNotFound)) LogError("passkeys: Windows doesn't say where it stands ({:#x})", static_cast<uint32_t>(read));
    return known_ && now == abi::AuthenticatorState::Enabled ? Standing::On : Standing::Off;
  }

  bool Add() {
    const std::vector<uint8_t> info = BytesOf(urnet::sidecarWindowsPasskeyInfo());
    const std::wstring name = Localized("app_name");
    abi::AddAuthenticatorOptions options{};
    options.name = name.c_str();
    options.clsid = &ids::kPasskeyPluginClsid;
    options.pluginRpId = ids::kPasskeyPluginRpId;
    options.infoSize = static_cast<DWORD>(info.size());
    options.info = info.data();
    abi::AddAuthenticatorResponse* response = nullptr;
    const HRESULT added = dll_->AddAuthenticator(&options, &response);
    // its key is asked for with each request
    if (response) dll_->FreeAddAuthenticatorResponse(response);
    known_ = SUCCEEDED(added);
    if (!known_) LogError("passkeys: Windows didn't take the app ({:#x})", static_cast<uint32_t>(added));
    return known_;
  }

  // Brings Windows' list of accounts to what the logins are.
  void List() {
    DWORD count = 0;
    abi::CredentialDetails* all = nullptr;
    const HRESULT read = dll_->GetAllCredentials(ids::kPasskeyPluginClsid, &count, &all);
    if (FAILED(read)) {
      if (read != HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) && read != Result(kNotFound)) {
        LogError("passkeys: Windows' list can't be read ({:#x})", static_cast<uint32_t>(read));
        return;
      }
      count = 0;
      all = nullptr;
    }
    try {
      Change(count, all);
    } catch (...) {
      LogError("passkeys: Windows' list didn't change");
    }
    if (all) dll_->FreeCredentialDetailsArray(count, all);
  }

  void Change(DWORD count, const abi::CredentialDetails* all) {
    urnet::SidecarWindowsPasskeyCredentialList held;
    for (DWORD i = 0; all && i < count; ++i) {
      ListedCredential credential;
      credential.credential_id = Hex(all[i].credentialId, all[i].credentialIdSize);
      credential.rp_id = TextOf(all[i].rpId);
      credential.user_handle = Hex(all[i].userId, all[i].userIdSize);
      credential.user_name = TextOf(all[i].userName);
      held.push_back(std::move(credential));
    }
    // none: the logins can't be read now
    const std::optional<urnet::SidecarWindowsPasskeyChanges> changes = passkeys_->changes(held);
    if (!changes) return;
    if (changes->remove) Tell(*changes->remove, dll_->RemoveCredentials);
    if (changes->add) Tell(*changes->add, dll_->AddCredentials);
  }

  void Tell(const urnet::SidecarWindowsPasskeyCredentialList& credentials,
            HRESULT(WINAPI* tell)(REFCLSID, DWORD, const abi::CredentialDetails*)) {
    struct Kept {
      std::vector<uint8_t> credentialId, userId;
      std::wstring rpId, userName;
    };
    std::vector<Kept> kept;
    for (const ListedCredential& credential : credentials) {
      auto credentialId = Unhex(credential.credential_id);
      auto userId = Unhex(credential.user_handle);
      if (!credentialId || !userId) continue;
      kept.push_back({std::move(*credentialId), std::move(*userId), std::wstring(winrt::to_hstring(credential.rp_id)),
                      std::wstring(winrt::to_hstring(credential.user_name))});
    }
    if (kept.empty()) return;
    std::vector<abi::CredentialDetails> details;
    for (const Kept& one : kept) {
      details.push_back({static_cast<DWORD>(one.credentialId.size()), one.credentialId.data(), one.rpId.c_str(), one.rpId.c_str(),
                         static_cast<DWORD>(one.userId.size()), one.userId.data(), one.userName.c_str(), one.userName.c_str()});
    }
    const HRESULT told = tell(ids::kPasskeyPluginClsid, static_cast<DWORD>(details.size()), details.data());
    if (FAILED(told)) LogError("passkeys: Windows didn't take a change of its list ({:#x})", static_cast<uint32_t>(told));
  }

  static void CALLBACK OnStatus(void* context) { Wake(*static_cast<State*>(context)); }

  const std::shared_ptr<State> state_;
  const Functions* const dll_ = Dll();
  DWORD served_ = 0;
  // the callback for a change in Windows' settings, 0 for none
  DWORD told_ = 0;
  // Burner is one of Windows' passkey managers, turned on or not
  bool known_ = false;
  // Windows didn't take it as the person last pressed it
  bool refused_ = false;
  bool signedIn_ = false;
  Standing standing_ = Standing::Unknown;
  std::chrono::steady_clock::time_point listed_{};
  std::shared_ptr<const Attached> attached_;
  std::shared_ptr<const Passkeys> passkeys_;
  urnet::Sub changes_;
};

}  // namespace

PasskeyPlugin* PasskeyPlugin::Current() { return current; }

bool PasskeyPlugin::IsPackaged() {
  UINT32 length = 0;
  return ::GetCurrentPackageFullName(&length, nullptr) == ERROR_INSUFFICIENT_BUFFER;
}

PasskeyPlugin::PasskeyPlugin(SidecarHost& host) : host_(host), state_(std::make_shared<State>()) {
  state_->main = host.MakeLoops().main;
  state_->attached = host.attached();
  state_->signedIn = host.signIn().has_value();
  current = this;
  std::thread([state = state_] {
    try {
      Keeper(state).Run();
    } catch (...) {
      LogError("passkeys: stopped");
    }
    {
      std::lock_guard lock(state->mutex);
      state->ended = true;
    }
    state->changed.notify_all();
  }).detach();
}

PasskeyPlugin::~PasskeyPlugin() {
  current = nullptr;
  std::unique_lock lock(state_->mutex);
  state_->ending = true;
  const std::string question = state_->question;
  const std::shared_ptr<const Passkeys> passkeys = std::exchange(state_->passkeys, nullptr);
  TakeBack(*state_);
  if (passkeys && !question.empty()) {
    lock.unlock();
    passkeys->cancel(question);
    lock.lock();
  }
  state_->changed.wait_for(lock, kEnding, [this] { return state_->ended; });
}

void PasskeyPlugin::OnHost() {
  {
    std::lock_guard lock(state_->mutex);
    state_->attached = host_.attached();
    state_->signedIn = host_.signIn().has_value();
  }
  state_->changed.notify_all();
}

void PasskeyPlugin::Look() { Wake(*state_); }

void PasskeyPlugin::SetOnChanged(const void* page, std::function<void()> changed) {
  if (!changed && page != page_) return;
  page_ = page;
  changed_ = std::move(changed);
}

void PasskeyPlugin::TurnOn() {
  {
    std::lock_guard lock(state_->mutex);
    state_->turnOn = true;
  }
  state_->changed.notify_all();
}

void PasskeyPlugin::Took(Standing standing, bool openSettings) {
  if (openSettings) {
    winrt::Windows::System::Launcher::LaunchUriAsync(winrt::Windows::Foundation::Uri(ids::kPasskeySettingsUri));
  }
  if (std::exchange(standing_, standing) != standing && changed_) changed_();
}

}  // namespace urnw::sidecar::burner
