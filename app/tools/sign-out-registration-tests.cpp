// Runs the actual SdkHost registration/logout methods and AppController auth
// handler, extracted by tests/sign_out_registration_test.go, over local fakes.
// Every interruption is an explicit hook: no network, SDK runtime, sleep or
// scheduler luck is needed to reproduce the old account crossing a logout.
// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <atomic>
#include <cctype>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <chrono>
#include <iostream>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "AddSignIn.h"
#include "ApiErrorKind.h"
#include "NewAccountSignIn.h"
#include "ClientLimitNotice.h"
#include "SessionLimitNotice.h"
#include "SignOutRun.h"
#include "SsoStack.h"

namespace {
namespace add_sign_in = urnw::add_sign_in;
namespace clientlimit = urnw::clientlimit;
namespace sessionlimit = urnw::sessionlimit;
namespace sso = urnw::sso;
namespace newaccount = urnw::newaccount;
// The sdk's kind of a call's err (ApiErrorKindSdk.h FailureOf) for the bodies
// here: a synthetic err names its kind as "kind:<kind>"; any other reads
// failed, as an error the bridge never handed out does.
namespace apierror {
using urnw::apierror::ApiFailure;
inline ApiFailure FailureOf(const std::optional<std::string>& err) {
  if (!err) return ApiFailure{};
  const std::string prefix = "kind:";
  if (err->rfind(prefix, 0) == 0) {
    return ApiFailure{.kind = err->substr(prefix.size()), .retryAfterMillis = 0};
  }
  return ApiFailure{.kind = urnw::apierror::kFailed, .retryAfterMillis = 0};
}
}  // namespace apierror
int failures = 0;
int checks = 0;
void Check(bool ok, const std::string& message) {
  ++checks;
  if (!ok) {
    ++failures;
    std::cout << "FAIL: " << message << '\n';
  }
}
template <class... Args> void LogInfo(Args&&...) {}
template <class... Args> void LogWarn(Args&&...) {}
template <class... Args> void LogError(Args&&...) {}

namespace urnet {
struct Error {
  std::string message;
  std::optional<std::string> code = {};
  // AuthNetworkClientError.ClientLimitPrompt: the sdk's decision for a refusal
  // the network's client limit made
  std::optional<std::string> client_limit_prompt = {};
};
struct WalletAuthArgs {
  std::optional<std::string> wallet_address, wallet_signature, wallet_message, blockchain;
};
inline const std::string TAO = "tao", SOL = "sol";
struct AuthLoginArgs {
  std::string user_auth, seedphrase, auth_jwt_type, auth_jwt;
  std::optional<WalletAuthArgs> wallet_auth;
  bool result_errors = false;
};
struct AuthLoginWithPasswordArgs { std::string user_auth, password; bool verify_otp_numeric = false; };
struct AuthCodeLoginArgs { std::string auth_code; };
struct AuthVerifyArgs { std::string user_auth, verify_code; };
struct Network { std::string by_jwt; };
struct OptionalNetwork { std::optional<std::string> by_jwt; };
struct Verification { std::optional<Error> send_error; };
struct AuthLoginResult {
  std::optional<Error> error;
  std::optional<Network> network;
  std::optional<std::string> user_auth;
  std::optional<std::vector<std::string>> auth_allowed;
  std::optional<std::string> network_name = {};
  std::optional<bool> password_retired = {};  // AuthVerifyResult's alone
};
struct AuthLoginWithPasswordResult {
  std::optional<Error> error;
  std::optional<Verification> verification_required;
  std::optional<OptionalNetwork> network;
};
struct AuthCodeLoginResult { std::optional<Error> error; std::string by_jwt; };
using AuthVerifyResult = AuthLoginResult;
struct NetworkCreateArgs {
  std::string user_name, network_name, user_auth, password, auth_jwt_type, auth_jwt, referral_code;
  bool terms = false, verify_use_numeric = false, result_errors = false;
  std::optional<WalletAuthArgs> wallet_auth;
};
struct NetworkCreateResult {
  std::optional<Error> error;
  std::optional<Verification> verification_required;
  std::optional<OptionalNetwork> network;
  std::optional<std::string> seedphrase;
};
struct AuthNetworkClientArgs {
  std::string description, device_spec;
  std::optional<bool> admin_refused;
};
struct AuthNetworkClientResult {
  std::optional<Error> error;
  std::optional<std::string> by_client_jwt;
  std::optional<std::string> client_id{};
  std::optional<bool> admin_refused{true};
};
[[maybe_unused]] inline constexpr const char* AccountSignInKept = "kept";
struct SessionSignOutResult {};
struct RemoveNetworkClientArgs { std::optional<std::string> client_id; };
struct RemoveNetworkClientResult { std::optional<Error> error; };
using AuthNetworkClientCallback = std::function<void(std::optional<AuthNetworkClientResult>,
                                                    std::optional<std::string>)>;

// The browser sign-in's names (sdk oauth_browser_sign_in.go, oauth_x.go).
[[maybe_unused]] inline constexpr const char* AuthJwtTypeMicrosoft = "microsoft";
[[maybe_unused]] inline constexpr const char* AuthJwtTypeX = "x";
[[maybe_unused]] inline constexpr const char* BrowserSignInErrorCodeCancelled = "cancelled";
[[maybe_unused]] inline constexpr const char* BrowserSignInErrorCodeNotConfigured = "not_configured";
[[maybe_unused]] inline constexpr const char* BrowserSignInErrorCodeFailed = "failed";
[[maybe_unused]] inline constexpr const char* BrowserSignInErrorCodeNoToken = "no_token";
[[maybe_unused]] inline constexpr const char* BrowserSignInErrorCodeNonceMismatch = "nonce_mismatch";
[[maybe_unused]] inline constexpr const char* BrowserSignInErrorCodeExpired = "expired";
[[maybe_unused]] inline constexpr const char* BrowserSignInErrorCodeNotThisAttempt = "not_this_attempt";

// The code a Finish error's message starts with ("<code>: <message>"), "" for
// any other message (sdk BrowserSignInErrorCodeOf).
[[maybe_unused]] inline std::string browserSignInErrorCodeOf(const std::string& errorMessage) {
  const auto colon = errorMessage.find(": ");
  if (colon == std::string::npos) return std::string();
  const std::string code = errorMessage.substr(0, colon);
  for (const char* known : {BrowserSignInErrorCodeCancelled, BrowserSignInErrorCodeNotConfigured,
                            BrowserSignInErrorCodeFailed, BrowserSignInErrorCodeNoToken,
                            BrowserSignInErrorCodeNonceMismatch, BrowserSignInErrorCodeExpired,
                            BrowserSignInErrorCodeNotThisAttempt}) {
    if (code == known) return code;
  }
  return std::string();
}

// The words of a refused sign-in as the sdk answers them (sdk
// sign_in_refusal_text.go SignInRefusalText): the server's sentence, trimmed
// and with a leading HTTP status dropped, or "" for an empty message or a
// single protocol code.
[[maybe_unused]] inline std::string signInRefusalText(const std::string& message) {
  const auto trim = [](std::string const& value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    return value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
  };
  std::string text = trim(message);
  const auto digit = [&text](std::size_t at) {
    return at < text.size() && std::isdigit(static_cast<unsigned char>(text[at]));
  };
  if (digit(0) && text[0] >= '1' && text[0] <= '5' && digit(1) && digit(2) && text.size() > 3 &&
      text[3] == ' ') {
    text = trim(text.substr(3));
  }
  const bool code = std::all_of(text.begin(), text.end(), [](unsigned char c) {
    return std::isalnum(c) || c == '_' || c == '.' || c == ':' || c == '/' || c == '-';
  });
  return text.empty() || code ? std::string() : text;
}

// The words a sign-in screen shows for a failed sign-in call (sdk
// SignInErrorText): none for a call that failed, else the refusal's words.
[[maybe_unused]] inline std::string signInErrorText(const std::string& callError,
                                                    const std::string& refusal) {
  return callError.empty() ? signInRefusalText(refusal) : std::string();
}

// A failed verify's kind (sdk VerifyRefusalKindForError), faked: a test's
// error text "V:<kind>" has that kind, as the sdk reads the error it handed
// out by its type; any other text is failed, and no error the result's kind.
[[maybe_unused]] inline constexpr const char* VerifyRefusalKindCode = "code";
[[maybe_unused]] inline constexpr const char* VerifyRefusalKindSessionLimit = "session_limit";
[[maybe_unused]] inline constexpr const char* VerifyRefusalKindFailed = "failed";
[[maybe_unused]] inline constexpr const char* VerifyRefusalKindTooManyTries = "too_many_tries";
[[maybe_unused]] inline constexpr const char* VerifyRefusalKindUnreachable = "unreachable";
[[maybe_unused]] inline constexpr const char* VerifyRefusalKindBusy = "busy";
[[maybe_unused]] inline std::string verifyRefusalKindForError(const std::optional<std::string>& callError,
                                                              bool hasResult,
                                                              const std::string& refusalCode,
                                                              const std::string& refusalMessage) {
  if (callError) return callError->rfind("V:", 0) == 0 ? callError->substr(2) : VerifyRefusalKindFailed;
  if (!hasResult) return VerifyRefusalKindFailed;
  if (refusalCode == "session_limit_reached") return VerifyRefusalKindSessionLimit;
  if (!refusalCode.empty() || !refusalMessage.empty()) return VerifyRefusalKindCode;
  return std::string();
}

// A failed sign-in call's kind (sdk SignInFailureKindForError), faked: a
// test's error text "K:<kind>" has that kind, as the sdk reads the error it
// handed out by its type; any other text is failed, and no error none.
[[maybe_unused]] inline constexpr const char* SignInFailureKindTooManyTries = "too_many_tries";
[[maybe_unused]] inline constexpr const char* SignInFailureKindUnreachable = "unreachable";
[[maybe_unused]] inline constexpr const char* SignInFailureKindBusy = "busy";
[[maybe_unused]] inline constexpr const char* SignInFailureKindFailed = "failed";
[[maybe_unused]] inline std::string signInFailureKindForError(const std::optional<std::string>& callError) {
  if (!callError) return std::string();
  return callError->rfind("K:", 0) == 0 ? callError->substr(2) : SignInFailureKindFailed;
}

// The words of a browser return the server refused, a Finish error whose code
// is failed; "" for any other (sdk BrowserSignInRefusalText).
[[maybe_unused]] inline std::string browserSignInRefusalText(const std::string& errorMessage) {
  const auto colon = errorMessage.find(": ");
  if (colon == std::string::npos || errorMessage.substr(0, colon) != BrowserSignInErrorCodeFailed) {
    return std::string();
  }
  return signInRefusalText(errorMessage.substr(colon + 2));
}

// The sdk's Microsoft or X attempt (MicrosoftSignInAttempt, XSignInAttempt):
// its answer to the return is the test's, the identity token or the error
// Finish throws, "<code>: <message>".
struct BrowserSignInResult { std::string IdToken; };
struct BrowserSignInAttempt {
  std::string idToken;
  std::string error;
  std::optional<BrowserSignInResult> finish(const std::string&) const {
    if (!error.empty()) throw std::runtime_error(error);
    return BrowserSignInResult{idToken};
  }
};
using MicrosoftSignInAttempt = BrowserSignInAttempt;
using XSignInAttempt = BrowserSignInAttempt;
}

// The store's English for the lines the sign-in bodies look up
// (Strings/en/Resources.resw); a key it lacks renders as itself, as a missing
// store key does.
[[maybe_unused]] inline std::wstring Localized(std::string_view key) {
  static const std::pair<std::string_view, std::wstring_view> kEnglish[] = {
      {"error_signing_in_with_microsoft", L"Error signing in with Microsoft"},
      {"error_signing_in_with_x", L"Error signing in with X"},
      {"microsoft_sign_in_unavailable",
       L"Sign in with Microsoft isn't available yet. Try another way to sign in."},
      {"x_sign_in_unavailable", L"Sign in with X isn't available yet. Try another way to sign in."},
      {"there_was_an_error_logging_in", L"There was an error logging in"},
  };
  for (auto const& [id, english] : kEnglish) {
    if (id == key) return std::wstring(english);
  }
  return std::wstring(key.begin(), key.end());
}
// the lines above are ASCII
[[maybe_unused]] inline std::string Narrow(std::wstring_view text) {
  std::string narrow;
  for (wchar_t c : text) narrow.push_back(static_cast<char>(c));
  return narrow;
}
enum class AuthState { LoggedOut, Authenticating, LoggedIn, Error };
struct AuthResult {
  bool ok = false;
  bool verification_required = false;
  std::string error;
  int verify_send = 0;
  bool auth_needs_network = false, wallet_needs_network = false;
  std::string network_name = {};
  bool apiFailed = false;
  std::string refusalText = {};
  std::string signInFailureKind = {};
  std::string verifyRefusalKind = {};
  bool passwordRetired = false;
  urnw::apierror::ApiFailure failure = {};
  bool registrationPending = false;
};
int VerifySendNoticeOf(const std::optional<urnet::Error>&) { return 0; }
std::string NormalizeSeedphrase(const std::string& value) { return value; }
struct WalletConnect { enum class Provider { Solana, Bittensor }; };
namespace bittensor {
inline constexpr const char* kWalletTalisman = "synthetic-wallet";
inline constexpr const char* kPurposeCreate = "synthetic-create";
}
struct BittensorProofOutcome {
  bool ok = false;
  std::string error;
  struct Proof { std::string Address, Message, Signature; } proof;
};
namespace signout {
enum class Delivery { Delivered };
struct Service {};
const char* ToString(Delivery) { return "delivered"; }
struct SignOut { Delivery Begin(Service) { return Delivery::Delivered; } };
}

// The hook runs after the production helper releases its admission lock. The
// overloads let the unchanged harness exercise both the old split admission
// and epoch read, and the corrected single decision.
template <class SignIn>
struct ProbedSignOutRun {
  urnw::signoutrun::SignOutRun<SignIn> run;
  std::function<void()> afterAdmission;
  std::function<void()> afterFinish;
  bool Begin() { return run.Begin(); }
  auto Finish() {
    auto next = run.Finish();
    if (afterFinish) std::exchange(afterFinish, {})();
    return next;
  }
  auto Epoch() const { return run.Epoch(); }
  bool Running() const { return run.Running(); }
  bool Defer(SignIn signIn, std::optional<SignIn>& replaced) {
    bool deferred = false;
    if constexpr (requires { run.Defer(signIn, replaced); }) {
      deferred = run.Defer(std::move(signIn), replaced);
    } else {
      std::uint64_t epoch = 0;
      deferred = run.Defer(std::move(signIn), replaced, epoch);
    }
    if (!deferred && afterAdmission) std::exchange(afterAdmission, {})();
    return deferred;
  }
  bool Defer(SignIn signIn, std::optional<SignIn>& replaced, std::uint64_t epoch) {
    bool deferred = false;
    if constexpr (requires { run.Defer(signIn, replaced, epoch); }) {
      deferred = run.Defer(std::move(signIn), replaced, epoch);
    } else {
      deferred = run.Defer(std::move(signIn), replaced);
      epoch = run.Epoch();
    }
    if (!deferred && afterAdmission) std::exchange(afterAdmission, {})();
    return deferred;
  }
  template <class F> bool ApplyIfCurrent(std::uint64_t epoch, F&& apply) {
    if constexpr (requires { run.ApplyIfCurrent(epoch, std::forward<F>(apply)); }) {
      return run.ApplyIfCurrent(epoch, std::forward<F>(apply));
    } else {
      if (epoch != run.Epoch()) return false;
      apply();
      return true;
    }
  }
};

struct LocalState {
  std::string networkJwt = "initial-network";
  std::string clientJwt = "initial-client";
  std::function<void()> beforeClientWrite;
  bool failClientWrite = false;
  std::string getByJwt() { return networkJwt; }
  void setByJwt(const std::string& value) { networkJwt = value; }
  void setByClientJwt(const std::string& value) {
    if (beforeClientWrite) std::exchange(beforeClientWrite, {})();
    if (failClientWrite) throw std::runtime_error("synthetic storage failure");
    clientJwt = value;
  }
  void logout() { networkJwt.clear(); clientJwt.clear(); }
};
struct AsyncLocalState {
  LocalState& state;
  std::vector<std::function<void()>> writes;
  void logout(std::function<void(bool)> done) {
    writes.push_back([this, done] { state.logout(); done(true); });
  }
  void Drain() {
    auto pending = std::exchange(writes, {});
    for (auto& write : pending) write();
  }
};
template <class Result> using ApiAnswer = std::function<void(std::optional<Result>, std::optional<std::string>)>;
struct Api {
  std::string jwt = "initial-network";
  std::vector<ApiAnswer<urnet::AuthLoginResult>> logins;
  std::vector<ApiAnswer<urnet::AuthLoginWithPasswordResult>> passwords;
  std::vector<ApiAnswer<urnet::AuthCodeLoginResult>> codes;
  std::vector<ApiAnswer<urnet::AuthVerifyResult>> verifies;
  std::vector<ApiAnswer<urnet::NetworkCreateResult>> creates;
  std::function<void()> onSignOut;
  bool duplicateSignOutAnswer = false;
  int signOutRequests = 0;
  struct RemovedClient { std::optional<std::string> clientId; std::string networkJwt; };
  std::vector<RemovedClient> removedClients;
  void signOut(std::function<void(urnet::SessionSignOutResult, std::optional<std::string>)> answer) {
    ++signOutRequests;
    if (onSignOut) onSignOut();
    answer({}, {});
    if (duplicateSignOutAnswer) answer({}, {});
  }
  void removeNetworkClient(const std::optional<urnet::RemoveNetworkClientArgs>& args,
                           ApiAnswer<urnet::RemoveNetworkClientResult> answer) {
    removedClients.push_back({.clientId = args ? args->client_id : std::optional<std::string>{}, .networkJwt = jwt});
    answer(urnet::RemoveNetworkClientResult{}, {});
  }
  void setByJwt(std::string value) { jwt = std::move(value); }
  void authLogin(const urnet::AuthLoginArgs&, ApiAnswer<urnet::AuthLoginResult> answer) { logins.push_back(std::move(answer)); }
  void authLoginWithPassword(const urnet::AuthLoginWithPasswordArgs&, ApiAnswer<urnet::AuthLoginWithPasswordResult> answer) { passwords.push_back(std::move(answer)); }
  void authCodeLogin(const urnet::AuthCodeLoginArgs&, ApiAnswer<urnet::AuthCodeLoginResult> answer) { codes.push_back(std::move(answer)); }
  void authVerify(const urnet::AuthVerifyArgs&, ApiAnswer<urnet::AuthVerifyResult> answer) { verifies.push_back(std::move(answer)); }
  // each create's args, as sent
  std::vector<urnet::NetworkCreateArgs> createArgs;
  void networkCreate(const urnet::NetworkCreateArgs& args, ApiAnswer<urnet::NetworkCreateResult> answer) {
    createArgs.push_back(args);
    creates.push_back(std::move(answer));
  }
};
struct Device { void close() {} };
// the account sign-ins that were handed over, and what the sdk makes of each
struct NetworkSpace {
  std::string outcome = "kept";
  std::vector<std::string> accountSignIns;
  std::string keepAccountSignIn(const std::string& byJwt) {
    accountSignIns.push_back(byJwt);
    return outcome;
  }
};
struct Events { void NewSession() {} };
struct Worker { int requests = 0; void Request() { ++requests; } };

// The old handler took two arguments. Supporting it as well makes the original
// production method bodies executable as a negative control, without rewriting
// their behavior in the harness.
struct AuthCallback {
  std::function<void(AuthState, const std::string&, std::uint64_t)> callback;
  explicit operator bool() const { return static_cast<bool>(callback); }
  void operator()(AuthState state, const std::string& error, std::uint64_t epoch = 0) {
    callback(state, error, epoch);
  }
};

struct SdkHost {
  struct DeferredSignIn { std::string byJwt; std::function<void(AuthResult)> done; std::uint64_t epoch = 0; };
  enum class LoginRoute { Error, Login, Password, IncorrectAuth, Create };
  struct LoginRouting { LoginRoute route = LoginRoute::Error; std::string userAuth, error, authAllowed, refusalText, signInFailureKind; };
  struct CreateNetworkParams {
    bool useWalletAuth = false, useAuthJwt = false, terms = true;
    std::string networkName, userAuth, password, referralCode;
  };
  struct InstantAccount {
    bool ok = false;
    std::string error, seedphrase, refusalText, signInFailureKind;
    urnw::apierror::ApiFailure failure = {};
  };
  struct Request {
    std::string networkJwt;
    urnet::AuthNetworkClientCallback callback;
    std::optional<bool> adminRefused;
  };
  struct SessionRequest {};
  // the sign-in the network's client limit refused, for its device list's retry
  struct RefusedSignIn { std::string byJwt; std::uint64_t epoch = 0; };
  std::mutex refusedSignInMutex_;
  std::optional<RefusedSignIn> refusedSignIn_;
  // the sign-in whose client step failed, for its step alone
  struct UnregisteredSignIn { std::string byJwt; std::uint64_t epoch = 0; };
  std::optional<UnregisteredSignIn> unregisteredSignIn_;
  // the create step's request, kept as it was sent until its answer
  struct KeptSignUp {
    urnet::NetworkCreateArgs args;
    std::string ssoProvider;
    std::uint64_t epoch = 0;
    std::string userAuth, authJwt, walletAddress;
    std::uint64_t serial = 0;
  };
  std::optional<KeptSignUp> keptSignUp_;
  std::uint64_t keptSignUpSerial_ = 0;
  // the keyed sign-in calls running
  std::atomic<int> keyedSignIns_{0};
  // a new account's saved sign-in (owner decision 10): what the bodies saved,
  // noted and cleared, in order; the record itself is NewAccountSignIn.h's
  struct SavedNewAccount { std::string byJwt; bool phraseUnconfirmed = false; };
  std::vector<SavedNewAccount> savedNewAccounts;
  std::vector<std::string> newAccountEvents;
  // the network that signed in last (NewAccountSignIn.h ShowsNewPhrase)
  std::mutex newAccountMutex_;
  std::string lastSignInNetworkId_;
  void NoteSignIn(const std::string&);
  std::string LastSignInNetworkId();
  std::string SignedInNetworkId();
  std::string StoredClaimsJwt() const { return local.networkJwt.empty() ? local.clientJwt : local.networkJwt; }
  void SaveNewAccountSignIn(const std::string& byJwt, bool phraseUnconfirmed) {
    savedNewAccounts.push_back({byJwt, phraseUnconfirmed});
    newAccountEvents.push_back("saved " + byJwt);
  }
  void NoteNewAccountSignedIn(const std::string& byJwt) { newAccountEvents.push_back("signed in " + byJwt); }
  void NoteRecoveryPhraseConfirmed(const std::string& byJwt) {
    newAccountEvents.push_back("phrase confirmed " + byJwt);
  }
  void ClearNewAccountSignIn() { newAccountEvents.push_back("cleared"); }
  ProbedSignOutRun<DeferredSignIn> signOutRun_;
  std::mutex mutex_, pendingMutex_;
  std::atomic<bool> loggedIn_{true};
  std::atomic<AuthState> authState_{AuthState::LoggedIn};
  AuthCallback onAuth_;
  std::function<void(bool)> onSignOutProgress_;
  LocalState local;
  AsyncLocalState async{local, {}};
  Api api;
  LocalState* localState_ = &local;
  AsyncLocalState* asyncLocalState_ = &async;
  Api* api_ = &api;
  std::optional<NetworkSpace> networkSpace_{NetworkSpace{}};
  std::optional<Device> device_;
  std::optional<Events> events_;
  std::optional<urnet::WalletAuthArgs> pendingWalletAuth_;
  std::optional<std::string> pendingAuthJwt_, pendingInstantJwt_;
  std::uint64_t pendingInstantEpoch_ = 0;
  std::uint64_t pendingAuthEpoch_ = 0, pendingWalletEpoch_ = 0;
  std::string pendingBittensorWalletId_, walletSignMessage_;
  std::function<void(bool, std::string, std::string, std::string)> walletSignDone_;
  struct Wallet { void SignMessage(const std::string&) {} } wallet_;
  struct Flow {
    std::uint64_t current = 1;
    std::uint64_t Current() const { return current; }
    bool IsCurrent(std::uint64_t value) const { return current == value; }
  } walletFlows_;
  std::function<void(AuthResult)> walletAuthDone_;
  // the Microsoft or X sign-in attempt in flight (SdkHost.h SsoAttempt), the
  // epoch of the sign-in waiting on it, and the add sheet's answer for one the
  // add sheet owns
  struct SsoAttempt {
    std::string provider, state, nonce;
    add_sign_in::SsoPurpose purpose = add_sign_in::SsoPurpose::SignIn;
    std::shared_ptr<urnet::MicrosoftSignInAttempt> microsoft;
    std::shared_ptr<urnet::XSignInAttempt> x;
  };
  std::optional<SsoAttempt> ssoAttempt_;
  std::uint64_t walletAuthEpoch_ = 0;
  std::function<void(std::string, std::string)> ssoAddDone_;
  std::string pendingAuthJwtType_, sessionFailure_;
  SessionRequest pending_;
  bool pendingRequested_ = false;
  std::atomic<bool> serviceRecoveryNeeded_{false}, serviceProviderRunning_{false}, serviceProviderNetworkKey_{false};
  std::atomic<int> serviceProviderMode_{0}, serviceProviderClients_{-1};
  std::condition_variable pendingCv_, watchdogCv_;
  Worker signOutWorker_;
  signout::SignOut signOut_;
  std::vector<Request> requests;
  std::vector<AuthResult> answers;
  std::vector<AuthState> authEvents;
  int reconciles = 0;
  int heldReconnects = 0;
  // the account's last destination, which sign-out forgets (a held reconnect
  // never returns another account's place); its type does not matter here
  std::mutex selectedLocationMutex_;
  std::optional<int> lastConnectLocation_;
  mutable std::function<void()> afterCurrentCheck;
  // the stored sign-in's reads the ui's reads answer from (ReadStoredSignIn):
  // the network jwt each found stored, and the auth states published before it
  struct StoredSignInRead {
    std::string networkJwt;
    std::size_t authEventsBefore = 0;
  };
  std::vector<StoredSignInRead> storedSignInReads;
  void ReadStoredSignIn() { storedSignInReads.push_back({local.networkJwt, authEvents.size()}); }
  // the stored settings' reads (ReadStoredSettings), as the sign-out tail makes
  // one after its wipe: the auth states published before each
  std::vector<std::size_t> storedSettingsReads;
  void ReadStoredSettings() { storedSettingsReads.push_back(authEvents.size()); }
  // the write worker (PostWrite), which the confirms run on: here at once, in
  // order, so each scenario reads as the confirm's own steps
  std::vector<std::string> writes;
  void PostWrite(const char* what, std::function<void()> job) {
    writes.push_back(what);
    if (job) job();
  }

  SdkHost() {
    onAuth_.callback = [this](AuthState state, const std::string&, std::uint64_t) { authEvents.push_back(state); };
  }
  void RegisterNetworkClient(const std::string&, std::function<void(AuthResult)>, std::uint64_t);
  void ServerSignOutLocked();
  void RemoveAbandonedClientLocked(const std::optional<std::string>&);
  void Logout();
  void SignOutTail();
  void SignOutTailLocked();
  void SetAuthState(AuthState, const std::string& = {});
  bool SetRegistrationAuthState(std::uint64_t, AuthState, const std::string& = {});
  bool ContinueAuthAttempt(std::uint64_t, const std::function<void(AuthResult)>&);
  bool SigningOut() const { return signOutRun_.Running(); }
  void SetSignOutProgressHandler(std::function<void(bool)> handler) { onSignOutProgress_ = std::move(handler); }
  void LoginWithPassword(const std::string&, const std::string&, std::function<void(AuthResult)>);
  void LoginWithCode(const std::string&, std::function<void(AuthResult)>);
  void LoginWithSeedphrase(const std::string&, std::function<void(AuthResult)>);
  void VerifyCode(const std::string&, const std::string&, std::function<void(AuthResult)>, bool = false);
  void StartLogin(const std::string&, std::function<void(LoginRouting)>);
  void CreateNetwork(const CreateNetworkParams&, std::function<void(AuthResult)>);
  void SubmitCreateNetwork(const CreateNetworkParams&, std::optional<urnet::WalletAuthArgs>,
                           std::function<void(AuthResult)>, std::uint64_t);
  void SendNetworkCreate(KeptSignUp, std::function<void(AuthResult)>);
  void ResendCreateNetwork(std::function<void(AuthResult)>);
  void RetryRegistration(std::function<void(AuthResult)>);
  void CreateInstantAccount(std::function<void(InstantAccount)>);
  void ConfirmInstantAccount(std::function<void(AuthResult)>);
  void AuthLoginWithSso(const std::string&, const std::string&, std::function<void(AuthResult)>, std::uint64_t);
  void HandleBrowserSignInReturn(const std::string&, const std::string&);
  static std::string SignInRefusalWords(const std::string&, const std::string&);
  void AuthLoginWithWallet(const std::string&, const std::string&, const std::string&,
                           WalletConnect::Provider, std::uint64_t);
  void ApplySignupPreferences(urnet::NetworkCreateArgs&) const {}
  template <class F> void BeginBittensorProof(std::uint64_t, const std::string&, const std::string&,
                                              const std::string&, F) {}
  template <class F> void RequestWalletChallenge(const std::string&, const std::string&,
                                                 const std::string&, F) {}
  // an account sign-in's own epochs (SdkHost.h)
  static constexpr std::uint64_t kAccountSignInEpochs = std::uint64_t{1} << 63;
  static constexpr bool IsAccountSignIn(std::uint64_t epoch) { return (epoch & kAccountSignInEpochs) != 0; }
  std::uint64_t AttemptEpoch() const { return accountSignIn_ != 0 ? accountSignIn_.load() : signOutRun_.Epoch(); }
  template <class Apply> bool ApplyToAttempt(std::uint64_t epoch, Apply&& apply) {
    if (!IsAccountSignIn(epoch)) return signOutRun_.ApplyIfCurrent(epoch, std::forward<Apply>(apply));
    if (!AuthEventIsCurrent(epoch)) return false;
    apply();
    return true;
  }
  std::atomic<std::uint64_t> accountSignIn_{0};
  std::uint64_t accountSignIns_ = 0;
  std::mutex accountSignInMutex_;
  std::function<void(std::string)> accountSignInTold_;
  void BeginAccountSignIn(std::function<void(std::string)>);
  void EndAccountSignIn() { accountSignIn_ = 0; }
  void KeepAccountSignIn(const std::string&, const std::function<void(AuthResult)>&, std::uint64_t);
  bool IsLoggedIn() const { return loggedIn_.load(); }
  // an own sign-in is linked to a Team's first only at the link (tests/team_sign_in_test.go)
  bool LinkedFirst(const std::string&, std::uint64_t, const std::function<void(AuthResult)>&) { return false; }
  bool AuthEventIsCurrent(std::uint64_t epoch) const {
    const bool current = (IsAccountSignIn(epoch) ? accountSignIn_.load() : signOutRun_.Epoch()) == epoch;
    if (current && afterCurrentCheck) std::exchange(afterCurrentCheck, {})();
    return current;
  }
  template <class F> void SetAuthStateHandler(F handler) {
    onAuth_.callback = [handler](AuthState state, const std::string& error, std::uint64_t epoch) {
      if constexpr (std::is_invocable_v<F, AuthState, const std::string&, std::uint64_t>) handler(state, error, epoch);
      else handler(state, error);
    };
  }
  void AuthNetworkClientWithLocale(const urnet::AuthNetworkClientArgs& args, urnet::AuthNetworkClientCallback callback) {
    requests.push_back({api.jwt, std::move(callback), args.admin_refused});
  }
  std::string DeviceDescription() { return "synthetic-device"; }
  std::string DeviceSpec() { return "synthetic-spec"; }
  void TeardownSessionLocked(bool = true, bool = false) { device_.reset(); }
  // the held reconnect around a re-registration (owner rule, 2026-12-16): no
  // tunnel session here, so nothing is held and nothing reconnects
  bool UserConnectedTunnelLocked() const { return false; }
  void ReconnectHeldSession(const char*) { ++heldReconnects; }
  std::uint64_t CancelPendingWalletFlows(const char*) {
    ++walletFlows_.current;
    if (auto done = std::exchange(walletAuthDone_, {})) done(AuthResult{false, false, "superseded"});
    return walletFlows_.current;
  }
  void CancelStartWait(const char*) {}
  // Logout closes the tray menu's network rows (NetworkMenuPresentation.h)
  void CloseNetworkMenu() {}
  // and the earnings email row's controller
  void CloseEarningsEmail() {}
  void ScheduleServiceRetry() {}
  signout::Service SignOutServiceLocked() { return {}; }
  void RequestProviderReconcile(const char*) { ++reconciles; }
  void Start(const std::string& jwt) {
    RegisterNetworkClient(jwt, [this](AuthResult result) { answers.push_back(result); }, signOutRun_.Epoch());
  }
  void Answer(std::size_t index, std::optional<urnet::AuthNetworkClientResult> result,
              std::optional<std::string> error = {}) {
    Check(index < requests.size(), "the expected registration reached the transport");
    if (index >= requests.size()) return;
    auto callback = std::exchange(requests[index].callback, {});
    Check(static_cast<bool>(callback), "a registration completion is consumed once");
    if (callback) callback(std::move(result), std::move(error));
  }
  void SignIn(const std::string& jwt) {
    const auto index = requests.size();
    Start(jwt);
    Answer(index, urnet::AuthNetworkClientResult{{}, jwt + "-client"});
  }
};

namespace winrt::URnetwork::implementation {
struct MainWindow {
  bool signingOut = false;
  void SetSigningOut(bool value) { signingOut = value; }
};
}
struct Window {
  winrt::URnetwork::implementation::MainWindow view;
  explicit operator bool() const { return true; }
  template <class T> T* try_as() { return &view; }
};
struct SidecarHost {
  std::vector<std::optional<std::uint64_t>> signIns;
  void SetSignIn(std::optional<std::uint64_t> signIn) { signIns.push_back(signIn); }
  // what the shared host is told of a sign-out, in order
  std::vector<std::string> told;
  void BeginSignOut() { told.push_back("begins"); }
  void SignedOut() { told.push_back("over"); }
};
// The sign-in through a Team's own provider: the screen's part of it alone.
struct TeamSignInScreen {
  bool there = false;
  void SetScreen(bool shown) { there = shown; }
};
struct AppController {
  SdkHost& sdk_;
  TeamSignInScreen teamSignIn_;
  SidecarHost sidecar_;
  std::vector<std::function<void()>> queued;
  std::function<void()> beforeEnqueue;
  std::vector<AuthState> delivered;
  AuthState state = AuthState::LoggedIn;
  bool windowVisible_ = true;
  Window window_;
  explicit AppController(SdkHost& sdk) : sdk_(sdk) { WireAuth(); WireProgress(); }
  void WireAuth();
  void WireProgress();
  void UpdateTray() {}
  template <class F> void OnUi(F callback) {
    if (beforeEnqueue) std::exchange(beforeEnqueue, {})();
    queued.push_back(std::move(callback));
  }
  void OnAuthState(AuthState value, const std::string&) { state = value; delivered.push_back(value); }
  void Drain() {
    auto pending = std::exchange(queued, {});
    for (auto& callback : pending) callback();
  }
};

// a token here is its network's name
std::optional<std::string> JwtClaimString(const std::string& jwt, const char* claim) {
  if (jwt.empty() || std::string_view(claim) != "network_id") return std::nullopt;
  return jwt;
}

// Exact current production bodies, supplied by the Go test driver.
#include "sign-out-registration-source.inc"

void TestAdmissionAndEpochAreOneDecision() {
  SdkHost host;
  host.signOutRun_.afterAdmission = [&] {
    host.Logout();
    host.SignOutTail();
    host.SignIn("next-network");
  };
  host.Start("old-network");
  // Before the fix the old attempt borrows the new epoch, issues a request
  // under its old network and can overwrite the account that just signed in.
  if (host.requests.size() > 1) host.Answer(1, urnet::AuthNetworkClientResult{{}, "old-client"});
  Check(host.requests.size() == 1, "logout between admission and epoch capture cancels the old registration before dispatch");
  Check(host.api.jwt == "next-network" && host.local.clientJwt == "next-network-client",
        "the old admission cannot replace the next account's API or stored credential");
}

void TestEveryStaleCompletionLeavesTheNextAccountAlone() {
  for (int outcome = 0; outcome < 5; ++outcome) {
    SdkHost host;
    host.Start("old-network");
    host.Logout();
    host.SignOutTail();
    host.SignIn("next-network");
    const auto events = host.authEvents.size();
    switch (outcome) {
      case 0: host.Answer(0, {}, "transport failed"); break;
      case 1: host.Answer(0, {}); break;
      case 2: host.Answer(0, urnet::AuthNetworkClientResult{urnet::Error{"refused"}, {}}); break;
      case 3: host.Answer(0, urnet::AuthNetworkClientResult{}); break;
      case 4: host.Answer(0, urnet::AuthNetworkClientResult{{}, "old-client"}); break;
    }
    Check(host.authState_ == AuthState::LoggedIn && host.authEvents.size() == events,
          "stale registration outcome " + std::to_string(outcome) + " publishes no auth state for the next account");
    Check(host.local.clientJwt == "next-network-client", "stale registration leaves the next credential intact");
    Check(host.answers.size() == 2 && !host.answers.back().ok, "the stale caller is answered once as cancelled");
  }
}

void TestLogoutFinishesItsCredentialWriteBeforeReleasingSignIn() {
  SdkHost host;
  host.Logout();
  host.Start("next-network");
  Check(host.requests.empty(), "the new account waits for the logout tail");
  host.SignOutTail();
  Check(host.async.writes.empty(), "Finish must not leave a destructive credential write queued");
  host.Answer(0, urnet::AuthNetworkClientResult{{}, "next-client"});
  host.async.Drain();
  Check(host.local.networkJwt == "next-network" && host.local.clientJwt == "next-client",
        "draining the old account's writes cannot erase the released sign-in");
}

void TestLogoutDuringPersistenceDoesNotRestoreSignedInState() {
  SdkHost host;
  host.Start("old-network");
  host.local.beforeClientWrite = [&] { host.Logout(); };
  host.Answer(0, urnet::AuthNetworkClientResult{{}, "old-client"});
  Check(!host.loggedIn_, "logout during credential persistence keeps connect admission closed");
  Check(host.authEvents.empty(), "logout during persistence prevents a terminal LoggedIn publication");
  Check(host.answers.size() == 1 && !host.answers.back().ok, "a registration invalidated during persistence is cancelled");
  host.SignOutTail();
}

void TestQueuedOldAuthEventsDoNotReachTheNextAccount() {
  for (bool success : {false, true}) {
    SdkHost host;
    AppController controller(host);
    host.Start("old-network");
    controller.beforeEnqueue = [&] {
      host.Logout();
      host.SignOutTail();
      host.SignIn("next-network");
    };
    if (success) host.Answer(0, urnet::AuthNetworkClientResult{{}, "old-client"});
    else host.Answer(0, {}, "old transport failure");
    controller.Drain();
    Check(controller.state == AuthState::LoggedIn, "a queued old error cannot replace the next account's screen");
    Check(controller.delivered == std::vector<AuthState>{AuthState::LoggedOut, AuthState::LoggedIn},
          "queued old auth events do not restart or overwrite the next account's UI lifecycle");
    Check(controller.sidecar_.signIns.size() == 2 && !controller.sidecar_.signIns[0] && controller.sidecar_.signIns[1],
          "the old account's sidecar is let go before the next account's is asked for");
  }
}

void TestFailedCredentialStorageDoesNotReportSuccessfulSignIn() {
  SdkHost host;
  host.local.logout();
  host.loggedIn_ = false;
  host.authState_ = AuthState::LoggedOut;
  host.local.failClientWrite = true;
  host.SignIn("new-network");
  Check(host.answers.size() == 1 && !host.answers.front().ok && !host.answers.front().error.empty(),
        "a failed credential write answers the sign-in with a storage error");
  Check(!host.loggedIn_ && host.authState_ == AuthState::Error &&
            host.authEvents == std::vector<AuthState>{AuthState::Error},
        "failed credential storage never publishes LoggedIn");
  Check(host.reconciles == 0, "failed credential storage never starts a provider reconcile");
}

// The refusal the account's cap of active sessions makes, as the sdk reads it
// into a sign-in route's result: its code and the sdk's English.
urnet::Error SessionCapRefusal() {
  urnet::Error error;
  error.message = "Too many active sessions. Sign out sessions you no longer use in Account > "
                  "Sessions, then try again.";
  error.code = std::string(sessionlimit::kErrorCodeLimitReached);
  return error;
}

// Return one of the real entrypoints' API responses when the test chooses.
// The network and identity strings are synthetic and never leave this process.
// Outcome 0 answers a network, 1 a refusal, 2 a transport failure, 3 no
// result, 4 a verification (where the route has one) and 5 the session cap's
// refusal.
std::function<void(int)> BeginAuth(SdkHost& host, int kind) {
  const auto done = [&host](AuthResult result) { host.answers.push_back(result); };
  if (kind == 0) {
    host.LoginWithPassword("old@example.invalid", "synthetic-password", done);
    return [&host](int outcome) {
      urnet::AuthLoginWithPasswordResult result;
      if (outcome == 0) result.network = urnet::OptionalNetwork{"old-network"};
      else if (outcome == 1) result.error = urnet::Error{"old refusal"};
      else if (outcome == 5) result.error = SessionCapRefusal();
      else if (outcome == 4) result.verification_required = urnet::Verification{};
      host.api.passwords.at(0)(outcome == 3 ? std::nullopt : std::optional(result),
                                outcome == 2 ? std::optional<std::string>("old transport failure") : std::nullopt);
    };
  }
  if (kind == 1) {
    host.LoginWithCode("synthetic-code", done);
    return [&host](int outcome) {
      urnet::AuthCodeLoginResult result;
      if (outcome == 0) result.by_jwt = "old-network";
      else if (outcome == 1) result.error = urnet::Error{"old refusal"};
      else if (outcome == 5) result.error = SessionCapRefusal();
      host.api.codes.at(0)(outcome == 3 ? std::nullopt : std::optional(result),
                            outcome == 2 ? std::optional<std::string>("old transport failure") : std::nullopt);
    };
  }
  if (kind == 2) host.LoginWithSeedphrase("synthetic phrase", done);
  else if (kind == 3) host.StartLogin("old@example.invalid", [&host](SdkHost::LoginRouting routed) {
    host.answers.push_back(AuthResult{routed.route != SdkHost::LoginRoute::Error, false, routed.error});
  });
  else if (kind == 4) host.VerifyCode("old@example.invalid", "synthetic-code", done);
  else if (kind == 5) {
    host.CreateNetwork({}, done);
    return [&host](int outcome) {
      urnet::NetworkCreateResult result;
      if (outcome == 0) result.network = urnet::OptionalNetwork{"old-network"};
      else if (outcome == 1) result.error = urnet::Error{"old refusal"};
      else if (outcome == 5) result.error = SessionCapRefusal();
      else if (outcome == 4) result.verification_required = urnet::Verification{};
      host.api.creates.at(0)(outcome == 3 ? std::nullopt : std::optional(result),
                              outcome == 2 ? std::optional<std::string>("old transport failure") : std::nullopt);
    };
  } else if (kind == 6) host.AuthLoginWithSso("synthetic-provider", "synthetic-token", done, host.signOutRun_.Epoch());
  else if (kind == 7) {
    host.walletAuthDone_ = done;
    host.AuthLoginWithWallet("synthetic-address", "synthetic-signature", "synthetic-message", WalletConnect::Provider::Solana, host.signOutRun_.Epoch());
  }
  return [&host, kind](int outcome) {
    urnet::AuthLoginResult result;
    if (outcome == 0) result.network = urnet::Network{"old-network"};
    else if (outcome == 1) result.error = urnet::Error{"old refusal"};
    else if (outcome == 5) result.error = SessionCapRefusal();
    const auto answer = kind == 4 ? host.api.verifies.at(0) : host.api.logins.at(0);
    answer(outcome == 3 ? std::nullopt : std::optional(result),
             outcome == 2 ? std::optional<std::string>("old transport failure") : std::nullopt);
  };
}

void TestDelayedAuthResponsesKeepTheirOriginalEpoch() {
  for (int kind = 0; kind < 8; ++kind) {
    for (int outcome = 0; outcome < 5; ++outcome) {
      SdkHost host;
      const auto answer = BeginAuth(host, kind);
      host.Logout();
      host.SignOutTail();
      host.SignIn("next-network");
      const auto events = host.authEvents.size();
      const auto reconciles = host.reconciles;
      int newerWalletAnswers = 0;
      host.walletAuthDone_ = [&](AuthResult) { ++newerWalletAnswers; };
      answer(outcome);
      const auto label = "auth entry " + std::to_string(kind) + " outcome " + std::to_string(outcome);
      Check(host.requests.size() == 1 && host.api.jwt == "next-network", label + " cannot begin an old registration under the next epoch");
      Check(host.authEvents.size() == events && host.authState_ == AuthState::LoggedIn && host.reconciles == reconciles,
            label + " publishes no old state or provider request");
      Check(host.local.clientJwt == "next-network-client", label + " leaves the next account stored");
      Check(host.answers.size() == 2 && std::count_if(host.answers.begin(), host.answers.end(),
              [](const AuthResult& result) {
                return !result.ok && !result.verification_required &&
                    (result.error.find("signed out") != std::string::npos || result.error == "superseded");
              }) == 1,
            label + " answers the old caller exactly once as cancelled");
      Check(!host.pendingWalletAuth_ && !host.pendingAuthJwt_, label + " retains no old identity for account creation");
      Check(newerWalletAnswers == 0 && static_cast<bool>(host.walletAuthDone_), label + " leaves the newer wallet caller alone");
    }
  }
}

void TestLogoutBetweenAuthCheckAndRegistrationCannotAdoptTheNewEpoch() {
  for (int kind = 0; kind < 7; ++kind) {
    SdkHost host;
    const auto answer = BeginAuth(host, kind);
    host.afterCurrentCheck = [&] {
      host.Logout();
      host.SignOutTail();
      host.SignIn("next-network");
    };
    answer(0);
    Check(host.requests.size() == 1 && host.local.clientJwt == "next-network-client" && host.api.jwt == "next-network",
          "auth entry " + std::to_string(kind) + " passes its original epoch through registration, even after its earlier check passed");
    Check(host.answers.size() == 2 && !host.answers.back().ok, "the invalidated auth attempt completes as cancelled");
  }
}

void TestAnOldAuthResponseCannotWaitBehindTheLogoutThatInvalidatedIt() {
  SdkHost host;
  const auto answer = BeginAuth(host, 0);
  host.Logout();
  answer(0);
  host.SignOutTail();
  Check(host.requests.empty() && host.local.clientJwt.empty(), "an old password response during the tail cannot queue itself to sign back in");
  Check(host.answers.size() == 1 && !host.answers.front().ok, "an old response during the tail is cancelled once");
}

void TestADeferredRegistrationKeepsItsEpochWhenTheTailReleasesIt() {
  SdkHost host;
  host.Logout();
  host.Start("first-deferred-network");
  host.signOutRun_.afterFinish = [&] {
    host.Logout();
    host.SignOutTail();
    host.SignIn("next-network");
  };
  host.SignOutTail();
  Check(host.requests.size() == 1 && host.api.jwt == "next-network", "a second logout invalidates an already released deferred registration");
  Check(host.answers.size() == 2 && !host.answers.back().ok, "the released but invalidated registration is cancelled once");
}

void TestPendingConfirmationsCannotReuseTokensFromBeforeLogout() {
  SdkHost host;
  host.pendingInstantJwt_ = "old-network";
  host.Logout();
  host.ConfirmInstantAccount([&](AuthResult result) { host.answers.push_back(result); });
  host.SignOutTail();
  Check(host.requests.empty() && host.local.clientJwt.empty(), "a confirmation during the tail preserves the held token's old epoch");
  Check(host.answers.size() == 1 && !host.answers.front().ok, "the old held token is cancelled once");
}

void TestInstantCreationCannotRetainAnOldTokenAfterLogout() {
  for (bool betweenChecks : {false, true}) {
    SdkHost host;
    std::vector<SdkHost::InstantAccount> answers;
    host.CreateInstantAccount([&](SdkHost::InstantAccount result) { answers.push_back(result); });
    const auto logoutAndSignIn = [&] { host.Logout(); host.SignOutTail(); host.SignIn("next-network"); };
    if (betweenChecks) host.afterCurrentCheck = logoutAndSignIn;
    else logoutAndSignIn();
    urnet::NetworkCreateResult result;
    result.network = urnet::OptionalNetwork{"old-network"};
    result.seedphrase = "synthetic phrase";
    host.api.creates.at(0)(result, {});
    Check(!host.pendingInstantJwt_, "instant creation cannot retain an old token after logout, including between its check and storage");
    Check(answers.size() == 1 && !answers.front().ok, "old instant creation answers once as cancelled");
  }
}

void TestCreationCannotReuseAnOldWalletOrSsoIdentityDuringLogout() {
  for (bool wallet : {false, true}) {
    SdkHost host;
    if (wallet) host.pendingWalletAuth_ = urnet::WalletAuthArgs{};
    else host.pendingAuthJwt_ = "synthetic-old-token";
    host.Logout();
    SdkHost::CreateNetworkParams params;
    params.useWalletAuth = wallet;
    params.useAuthJwt = !wallet;
    host.CreateNetwork(params, [&](AuthResult result) { host.answers.push_back(result); });
    Check(host.api.creates.empty(), "creation cannot dispatch under an identity retained before logout");
    Check(host.answers.size() == 1 && !host.answers.front().ok,
          "creation from an old retained identity is cancelled once");
    host.SignOutTail();
  }
}

void TestCurrentAuthResponsesStillCompleteAfterLogout() {
  for (int kind = 0; kind < 8; ++kind) {
    SdkHost host;
    host.Logout();
    host.SignOutTail();
    const auto answer = BeginAuth(host, kind);
    answer(0);
    Check(host.requests.size() == 1, "a fresh auth entry still reaches registration after logout");
    host.Answer(0, urnet::AuthNetworkClientResult{{}, "fresh-client"});
    Check(host.answers.size() == 1 && host.answers.front().ok && host.local.clientJwt == "fresh-client" &&
              host.authState_ == AuthState::LoggedIn && host.loggedIn_,
          "a fresh auth entry completes its own sign-in after logout");
  }
}

void TestHeldConfirmationsRememberTheEpochInWhichTheyWereCreated() {
  SdkHost host;
  host.Logout();
  host.SignOutTail();
  host.CreateInstantAccount([&](SdkHost::InstantAccount result) {
    Check(result.ok, "current instant account is held for confirmation");
  });
  urnet::NetworkCreateResult result;
  result.network = urnet::OptionalNetwork{"fresh-network"};
  result.seedphrase = "synthetic phrase";
  host.api.creates.at(0)(result, {});
  Check(host.pendingInstantEpoch_ == host.signOutRun_.Epoch(), "the instant account records its originating logout epoch");
  host.ConfirmInstantAccount([&](AuthResult answer) { host.answers.push_back(answer); });
  host.Answer(0, urnet::AuthNetworkClientResult{{}, "fresh-client"});
  Check(host.answers.size() == 1 && host.answers.front().ok, "a current held confirmation succeeds after an earlier logout");
}

void TestRetainedIdentitiesRememberTheirCreationEpoch() {
  for (int kind : {6, 7}) {
    SdkHost host;
    host.Logout();
    host.SignOutTail();
    const auto answer = BeginAuth(host, kind);
    answer(4);
    Check(kind == 6 ? (host.pendingAuthJwt_ && host.pendingAuthEpoch_ == host.signOutRun_.Epoch()) :
                     (host.pendingWalletAuth_ && host.pendingWalletEpoch_ == host.signOutRun_.Epoch()),
          "a retained SSO or wallet identity records its originating logout epoch");
  }
}

void TestAnOldBrowserOrWalletHandoffDoesNotStartAuth() {
  for (bool wallet : {false, true}) {
    SdkHost host;
    const auto epoch = host.signOutRun_.Epoch();
    host.Logout();
    host.SignOutTail();
    host.SignIn("next-network");
    const auto events = host.authEvents.size();
    if (wallet) host.AuthLoginWithWallet("synthetic-address", "synthetic-signature", "synthetic-message",
                                         WalletConnect::Provider::Solana, epoch);
    else host.AuthLoginWithSso("synthetic-provider", "synthetic-token", [&](AuthResult result) {
      Check(!result.ok, "old browser handoff is answered as cancelled");
    }, epoch);
    Check(host.api.logins.empty() && host.authEvents.size() == events, "an invalidated browser or wallet handoff cannot send an auth API call");
  }
}

void TestQueuedSignOutProgressReadsTheCurrentTail() {
  SdkHost host;
  AppController controller(host);
  host.Logout();
  const auto progress = host.onSignOutProgress_;
  host.onSignOutProgress_ = [&](bool running) {
    if (!running) controller.beforeEnqueue = [&] { host.Logout(); };
    progress(running);
  };
  host.SignOutTail();
  controller.Drain();
  Check(host.SigningOut() && controller.window_.view.signingOut,
        "an old false sign-out progress event cannot hide a second logout still running");
  Check(!controller.sidecar_.told.empty() && controller.sidecar_.told.back() == "begins",
        "nor open the sidecar of somebody who is signing out");
  host.onSignOutProgress_ = progress;
  host.SignOutTail();
  controller.Drain();
  Check(!controller.window_.view.signingOut, "the sign-out row settles after the current tail finishes");
  Check(controller.sidecar_.told.back() == "over", "and the sidecar hears that the sign-in is gone");
}
// The production tail must start server cleanup before either credential is
// erased. Duplicate local answers also exercise its exactly-once promise.
void TestCurrentServerCleanupDependencies() {
  SdkHost host;
  host.api.duplicateSignOutAnswer = true;
  host.api.onSignOut = [&] {
    Check(host.local.networkJwt == "initial-network" && host.local.clientJwt == "initial-client" &&
              host.api.jwt == "initial-network",
          "server cleanup starts before local and API credentials are cleared");
  };
  host.Logout();
  host.SignOutTail();
  Check(host.api.signOutRequests == 1, "the production tail invokes server sign-out exactly once");
  Check(host.local.networkJwt.empty() && host.local.clientJwt.empty() && host.api.jwt.empty(),
        "the production tail still clears local and API credentials after server cleanup");
  std::cout << "server-cleanup dependency checks passed\n";
}

// Failed installation must remove the ID returned by the registration, not a
// guessed JWT or a later account identity. No external API is contacted.
void TestCurrentAbandonedClientDependency() {
  SdkHost host;
  host.local.failClientWrite = true;
  host.Start("synthetic-network");
  urnet::AuthNetworkClientResult result;
  result.by_client_jwt = "synthetic-client-jwt";
  result.client_id = "synthetic-client-id";
  host.Answer(0, result);
  Check(host.api.removedClients.size() == 1, "failed registration removes its returned client ID");
  if (!host.api.removedClients.empty()) {
    Check(host.api.removedClients.front().clientId == result.client_id &&
              host.api.removedClients.front().networkJwt == "synthetic-network",
          "abandoned cleanup uses the exact response ID while its network credential is present");
  }
  Check(host.answers.size() == 1 && !host.answers.front().ok,
        "abandoned cleanup preserves the failed registration completion");
  host.RemoveAbandonedClientLocked({});
  host.RemoveAbandonedClientLocked(std::string{});
  Check(host.api.removedClients.size() == 1, "missing or empty client IDs never dispatch removal");
  std::cout << "abandoned-client dependency checks passed\n";
}

// A refusal the network's client limit made answers the sdk's decision as the
// sign-in page's token, not the server's message (which, with x402 on, used to
// be the payment terms), and keeps the sign-in for its device list's retry. A
// sign-in that goes through, and a sign-out, forget it; any other refusal keeps
// the server's message and keeps nothing.
void TestAClientLimitRefusalKeepsTheSignInForItsDeviceList() {
  SdkHost host;
  host.Start("held-network");
  urnet::AuthNetworkClientResult refused;
  refused.error = urnet::Error{"Your plan's concurrent client limit is reached.", {},
                               std::string(clientlimit::kPromptRemoveClient)};
  host.Answer(0, refused);
  Check(host.answers.size() == 1 && !host.answers.back().ok &&
            host.answers.back().error == clientlimit::kSignInRefusedRemoveClient,
        "a client limit refusal answers the sdk's decision, not the server's message");
  Check(host.refusedSignIn_ && host.refusedSignIn_->byJwt == "held-network" &&
            host.refusedSignIn_->epoch == host.signOutRun_.Epoch(),
        "the refused sign-in is kept with its token and epoch");
  // the device list freed a slot: the same sign-in again, which goes through
  host.Start("held-network");
  host.Answer(1, urnet::AuthNetworkClientResult{{}, "held-network-client"});
  Check(host.answers.size() == 2 && host.answers.back().ok,
        "the retry signs in");
  Check(!host.refusedSignIn_, "a sign-in that goes through forgets the refusal");

  SdkHost upgrade;
  upgrade.Start("free-network");
  urnet::AuthNetworkClientResult offered;
  offered.error = urnet::Error{"x402 terms", {}, std::string(clientlimit::kPromptUpgrade)};
  upgrade.Answer(0, offered);
  Check(upgrade.answers.size() == 1 &&
            upgrade.answers.back().error == clientlimit::kSignInRefusedUpgrade,
        "a refusal an upgrade lifts answers the upgrade's token");
  upgrade.Logout();
  upgrade.SignOutTail();
  Check(!upgrade.refusedSignIn_, "a sign-out forgets the refusal");

  SdkHost plain;
  plain.Start("plain-network");
  urnet::AuthNetworkClientResult refusal;
  refusal.error = urnet::Error{"some other refusal"};
  plain.Answer(0, refusal);
  Check(plain.answers.size() == 1 && plain.answers.back().error == "some other refusal" &&
            !plain.refusedSignIn_,
        "any other refusal keeps the server's message and keeps nothing");
}

// A refusal by the account's cap of active sessions answers its token in
// place of the sdk's English (SessionLimitNotice.h) from every sign-in route
// here (a password, an auth code, a recovery phrase, the account discovery, a
// verify code, a new network, Google or Apple, a wallet) and registers
// nothing; the registration after one answers the same token and, unlike the
// client limit's refusal, keeps nothing to run again: no device list frees a
// session. Nothing retries and nothing signs out.
void TestASessionCapRefusalAnswersItsToken() {
  for (int kind = 0; kind < 8; ++kind) {
    SdkHost host;
    const auto answer = BeginAuth(host, kind);
    answer(5);
    const std::string route = "sign-in route " + std::to_string(kind);
    Check(host.answers.size() == 1 && !host.answers.back().ok &&
              host.answers.back().error == sessionlimit::kSignInRefused,
          route + ": the session cap's refusal answers its token, not the sdk's English");
    Check(host.requests.empty(), route + ": the refused sign-in registers nothing");
    Check(host.api.signOutRequests == 0, route + ": the refusal signs nothing out");
  }

  SdkHost host;
  host.Start("capped-network");
  urnet::AuthNetworkClientResult refused;
  refused.error = SessionCapRefusal();
  host.Answer(0, refused);
  Check(host.answers.size() == 1 && !host.answers.back().ok &&
            host.answers.back().error == sessionlimit::kSignInRefused,
        "the session cap's refusal of the registration answers its token, not the sdk's English");
  Check(!host.refusedSignIn_, "and keeps no sign-in for a device list to run again");
  Check(host.requests.size() == 1, "and does not register again");
}

// A refused single sign-on shows the server's words (the sdk's
// SignInRefusalText and BrowserSignInRefusalText), and the app's own line only
// when there are none (owner 2026-12-06, Question 90): X's refusal of an
// account without a confirmed email says what to do, where "Error signing in
// with X" did not. Through the browser return the server refused (signing in
// and adding X), authLogin's refusal and the sign-up's. A code, an expired
// attempt, a back-out and an unconfigured api keep the app's lines, and the
// session cap's refusal stays its token. The strings are synthetic.
const std::string kNoEmailRefusal =
    "Your X account has no confirmed email address. Add one in X's settings and try again, or "
    "sign in another way.";

// What the person is shown for a Microsoft or X browser return that ended in
// `error` ("<code>: <message>", as Finish throws it): the sign-in's error, or
// the add sheet's when the attempt is the add sheet's.
std::string BrowserReturnShown(const std::string& provider, add_sign_in::SsoPurpose purpose,
                               const std::string& error) {
  SdkHost host;
  std::string shown = "<no answer>";
  host.walletAuthEpoch_ = host.signOutRun_.Epoch();
  host.walletAuthDone_ = [&shown](AuthResult result) { shown = result.error; };
  host.ssoAddDone_ = [&shown](std::string, std::string addError) { shown = addError; };
  SdkHost::SsoAttempt attempt;
  attempt.provider = provider;
  attempt.purpose = purpose;
  auto answer = std::make_shared<urnet::BrowserSignInAttempt>(urnet::BrowserSignInAttempt{"", error});
  if (provider == urnet::AuthJwtTypeX) {
    attempt.x = answer;
  } else {
    attempt.microsoft = answer;
  }
  host.ssoAttempt_ = attempt;
  host.HandleBrowserSignInReturn(provider, "urnetwork://oauth/" + provider + "?state=synthetic");
  return shown;
}

// What the person is shown for authLogin's refusal of `provider`'s token.
std::string AuthLoginShown(const std::string& provider, const urnet::Error& error) {
  SdkHost host;
  std::string shown = "<no answer>";
  host.AuthLoginWithSso(provider, "synthetic-token",
                        [&shown](AuthResult result) { shown = result.error; },
                        host.signOutRun_.Epoch());
  urnet::AuthLoginResult result;
  result.error = error;
  host.api.logins.at(0)(result, std::nullopt);
  return shown;
}

// What the person is shown for networkCreate's refusal of the sign-up of a
// new account with `provider`'s token.
std::string SsoSignUpShown(const std::string& provider, const urnet::Error& error) {
  SdkHost host;
  host.pendingAuthJwt_ = "synthetic-token";
  host.pendingAuthJwtType_ = provider;
  host.pendingAuthEpoch_ = host.signOutRun_.Epoch();
  SdkHost::CreateNetworkParams params;
  params.useAuthJwt = true;
  params.networkName = "synthetic-name";
  std::string shown = "<no answer>";
  host.CreateNetwork(params, [&shown](AuthResult result) { shown = result.error; });
  urnet::NetworkCreateResult result;
  result.error = error;
  host.api.creates.at(0)(result, std::nullopt);
  return shown;
}

void TestARefusedSignInShowsTheServersWords() {
  const auto signIn = add_sign_in::SsoPurpose::SignIn;
  const auto add = add_sign_in::SsoPurpose::Add;
  const auto check = [](const std::string& got, const std::string& want, const std::string& what) {
    Check(got == want, what + ": want \"" + want + "\", got \"" + got + "\"");
  };
  // the browser return the server refused
  check(BrowserReturnShown("x", signIn, "failed: " + kNoEmailRefusal), kNoEmailRefusal,
        "X's return refused for no confirmed email: the server's words");
  check(BrowserReturnShown("x", add, "failed: " + kNoEmailRefusal), kNoEmailRefusal,
        "adding X, its return refused for no confirmed email: the server's words");
  check(BrowserReturnShown("microsoft", signIn, "failed: Your Microsoft account is not allowed here."),
        "Your Microsoft account is not allowed here.", "Microsoft's return refused: the server's words");
  check(BrowserReturnShown("x", signIn, "failed: invalid_request"), "Error signing in with X",
        "X's return refused with a code: X's own line");
  check(BrowserReturnShown("x", add, "failed: invalid_request"), "Error signing in with X",
        "adding X, its return refused with a code: X's own line");
  check(BrowserReturnShown("x", signIn, "expired: the sign-in took too long; try again"),
        "Error signing in with X", "an expired X attempt: X's own line");
  check(BrowserReturnShown("x", signIn, "not_configured: Sign in with X is not available yet"),
        "Sign in with X isn't available yet. Try another way to sign in.",
        "an api without X's sign-in: the unavailable line");
  check(BrowserReturnShown("x", signIn, "cancelled: the sign-in was cancelled"), "",
        "a back-out on X's page: nothing");
  check(BrowserReturnShown("x", add, "cancelled: the sign-in was cancelled"),
        std::string(add_sign_in::kProviderCancelled), "adding X, a back-out: the quiet cancel");

  // authLogin's refusal of the identity token
  check(AuthLoginShown("x", urnet::Error{kNoEmailRefusal}), kNoEmailRefusal,
        "authLogin refused X's token: the server's words");
  check(AuthLoginShown("x", urnet::Error{"invalid_request"}), "Error signing in with X",
        "authLogin refused X's token with a code: X's own line");
  check(AuthLoginShown("google", urnet::Error{"401 invalid_grant"}), "There was an error logging in",
        "authLogin refused Google's token with a code: the sign-in screen's line");
  check(AuthLoginShown("x", SessionCapRefusal()), sessionlimit::kSignInRefused,
        "authLogin's session cap refusal stays its token");

  // the sign-up of a new account with the identity token
  check(SsoSignUpShown("x", urnet::Error{kNoEmailRefusal}), kNoEmailRefusal,
        "networkCreate refused X's sign-up: the server's words");
  check(SsoSignUpShown("x", urnet::Error{"invalid_request"}), "Error signing in with X",
        "networkCreate refused X's sign-up with a code: X's own line");
  check(SsoSignUpShown("x", SessionCapRefusal()), sessionlimit::kSignInRefused,
        "networkCreate's session cap refusal stays its token");
}

// What a failed sign-in's screen and the auth state relay are handed, through
// the production password, code, verify and recovery phrase bodies over the
// sdk's rule (SignInErrorText, owner 2026-12-08): the server's words for a
// refusal, nothing for a refusal by code or for a call that failed, so the
// screen shows its own line, and the call's raw words kept only for the log and
// the can't-reach check. These paths handed the screen and the relay the call's
// error as Go wrote it, and a bare code as it came.
struct FailedSignIn {
  std::string error;
  std::string refusalText;
  bool apiFailed = false;
  std::string relayed = "<no error relayed>";
  std::string verifyRefusalKind;
  std::string signInFailureKind;
};

template <class Start, class Answer>
FailedSignIn FailSignIn(Start start, Answer answer) {
  SdkHost host;
  FailedSignIn shown;
  host.onAuth_ = AuthCallback{[&shown](AuthState state, const std::string& error, std::uint64_t) {
    if (state == AuthState::Error) shown.relayed = error;
  }};
  start(host, [&shown](AuthResult result) {
    shown.error = result.error;
    shown.refusalText = result.refusalText;
    shown.apiFailed = result.apiFailed;
    shown.verifyRefusalKind = result.verifyRefusalKind;
    shown.signInFailureKind = result.signInFailureKind;
  });
  answer(host);
  return shown;
}

FailedSignIn PasswordSignInFailed(std::optional<urnet::Error> refusal, std::optional<std::string> callError) {
  return FailSignIn(
      [](SdkHost& host, std::function<void(AuthResult)> done) {
        host.LoginWithPassword("person@example.com", "synthetic-password", std::move(done));
      },
      [&](SdkHost& host) {
        if (callError) {
          host.api.passwords.at(0)(std::nullopt, callError);
          return;
        }
        urnet::AuthLoginWithPasswordResult result;
        result.error = refusal;
        host.api.passwords.at(0)(result, std::nullopt);
      });
}

FailedSignIn CodeSignInFailed(std::optional<urnet::Error> refusal, std::optional<std::string> callError) {
  return FailSignIn(
      [](SdkHost& host, std::function<void(AuthResult)> done) {
        host.LoginWithCode("synthetic-code", std::move(done));
      },
      [&](SdkHost& host) {
        if (callError) {
          host.api.codes.at(0)(std::nullopt, callError);
          return;
        }
        urnet::AuthCodeLoginResult result;
        result.error = refusal;
        host.api.codes.at(0)(result, std::nullopt);
      });
}

FailedSignIn VerifyFailed(std::optional<urnet::Error> refusal, std::optional<std::string> callError) {
  return FailSignIn(
      [](SdkHost& host, std::function<void(AuthResult)> done) {
        host.VerifyCode("person@example.com", "123456", std::move(done));
      },
      [&](SdkHost& host) {
        if (callError) {
          host.api.verifies.at(0)(std::nullopt, callError);
          return;
        }
        urnet::AuthVerifyResult result;
        result.error = refusal;
        host.api.verifies.at(0)(result, std::nullopt);
      });
}

FailedSignIn SeedphraseSignInFailed(std::optional<urnet::Error> refusal, std::optional<std::string> callError) {
  return FailSignIn(
      [](SdkHost& host, std::function<void(AuthResult)> done) {
        host.LoginWithSeedphrase("synthetic phrase", std::move(done));
      },
      [&](SdkHost& host) {
        if (callError) {
          host.api.logins.at(0)(std::nullopt, callError);
          return;
        }
        urnet::AuthLoginResult result;
        result.error = refusal;
        host.api.logins.at(0)(result, std::nullopt);
      });
}

void TestAFailedSignInShowsTheSdksWords() {
  const std::string offline =
      "Post \"https://api.example/auth/login-with-password\": dial tcp: lookup api.example: no such host";
  const std::string byStatus = "400 Bad Request: invalid_request";
  const std::string wrongPassword = "Invalid user or password.";
  const auto check = [](const FailedSignIn& got, const std::string& error, const std::string& words,
                        const std::string& relayed, const std::string& what) {
    Check(got.apiFailed, what + ": an api failure");
    Check(got.error == error, what + ": the raw error kept for the log, want \"" + error + "\", got \"" +
                                  got.error + "\"");
    Check(got.refusalText == words, what + ": the screen's words, want \"" + words + "\", got \"" +
                                        got.refusalText + "\"");
    Check(got.relayed == relayed, what + ": the relay's words, want \"" + relayed + "\", got \"" +
                                      got.relayed + "\"");
  };
  // the call failed: no words, on the screen or through the relay
  check(PasswordSignInFailed(std::nullopt, offline), offline, "", "",
        "a password sign-in offline shows the screen's own line");
  check(PasswordSignInFailed(std::nullopt, byStatus), byStatus, "", "",
        "a password sign-in refused by HTTP status shows the screen's own line");
  check(CodeSignInFailed(std::nullopt, offline), offline, "", "",
        "a code sign-in offline shows the screen's own line");
  check(SeedphraseSignInFailed(std::nullopt, offline), offline, "", "",
        "a recovery phrase sign-in offline shows the screen's own line");
  check(VerifyFailed(std::nullopt, offline), offline, "", "", "a verify offline shows the screen's own line");
  // the server refused: its words when a person can read them
  check(PasswordSignInFailed(urnet::Error{wrongPassword}, std::nullopt), wrongPassword, wrongPassword,
        wrongPassword, "a wrong password shows the server's words");
  check(PasswordSignInFailed(urnet::Error{"invalid_request"}, std::nullopt), "invalid_request", "", "",
        "a password sign-in refused with a bare code shows the screen's own line");
  check(CodeSignInFailed(urnet::Error{"This code has expired. Create a new one."}, std::nullopt),
        "This code has expired. Create a new one.", "This code has expired. Create a new one.",
        "This code has expired. Create a new one.", "a refused code shows the server's words");
  // the verify step words the sdk's kind, never the server's English
  const FailedSignIn verify = VerifyFailed(urnet::Error{"Invalid code."}, std::nullopt);
  Check(verify.verifyRefusalKind == urnet::VerifyRefusalKindCode, "a refused verify code is the code's kind");
  Check(VerifyFailed(std::nullopt, offline).verifyRefusalKind == urnet::VerifyRefusalKindFailed,
        "a verify failure the sdk reads no kind from is the failed kind");
  // a code that was not checked: the kind of the very error the callback was
  // handed (monitor alert 202), not one generic failure
  for (const char* kind : {urnet::VerifyRefusalKindTooManyTries, urnet::VerifyRefusalKindUnreachable,
                           urnet::VerifyRefusalKindBusy}) {
    Check(VerifyFailed(std::nullopt, "V:" + std::string(kind)).verifyRefusalKind == kind,
          "a verify call's error is read by the sdk for its kind: " + std::string(kind));
  }
  const FailedSignIn phrase = SeedphraseSignInFailed(urnet::Error{"server_error"}, std::nullopt);
  Check(phrase.apiFailed && phrase.refusalText.empty(),
        "a recovery phrase refused with a bare code shows the screen's own line");
  // the session cap stays its token, on the screen and through the relay
  check(PasswordSignInFailed(SessionCapRefusal(), std::nullopt), sessionlimit::kSignInRefused, "",
        sessionlimit::kSignInRefused, "a password sign-in at the session cap stays its token");
  // support inbox 10236: the api's attempt limit (a 429) read as the step's
  // generic line. A call that failed carries the sdk's sign-in kind of the
  // very error its callback was handed, which the step words (too many tries,
  // could not connect, busy); a refusal and an answer carry none
  for (const char* kind : {urnet::SignInFailureKindTooManyTries, urnet::SignInFailureKindUnreachable,
                           urnet::SignInFailureKindBusy}) {
    const std::string error = "K:" + std::string(kind);
    Check(PasswordSignInFailed(std::nullopt, error).signInFailureKind == kind,
          "a password sign-in's failed call carries its sign-in kind: " + std::string(kind));
    Check(CodeSignInFailed(std::nullopt, error).signInFailureKind == kind,
          "a code sign-in's failed call carries its sign-in kind: " + std::string(kind));
    Check(SeedphraseSignInFailed(std::nullopt, error).signInFailureKind == kind,
          "a recovery phrase sign-in's failed call carries its sign-in kind: " + std::string(kind));
  }
  Check(PasswordSignInFailed(std::nullopt, offline).signInFailureKind == urnet::SignInFailureKindFailed,
        "a failed call the sdk reads no kind from is the failed kind");
  Check(PasswordSignInFailed(urnet::Error{wrongPassword}, std::nullopt).signInFailureKind.empty(),
        "a refused password carries no sign-in kind");
}

// The ui's reads of the stored sign-in answer from what a read off the ui
// thread published (SdkHost::ReadStoredSignIn), so each change the app makes
// is read after it is stored and before the auth state it brings is published:
// the screen a LoggedIn brings up reads the account that signed in, and the
// one a LoggedOut brings up reads none. A credential write that fails halfway
// is read too, as what it left stored.
void TestTheStoredSignInIsReadBeforeTheUiIsTold() {
  SdkHost host;
  host.local.logout();
  host.loggedIn_ = false;
  host.authState_ = AuthState::LoggedOut;
  host.SignIn("new-network");
  Check(!host.storedSignInReads.empty() && host.storedSignInReads.back().networkJwt == "new-network",
        "a sign-in reads the stored sign-in once its credentials are stored");
  Check(!host.storedSignInReads.empty() && host.authEvents == std::vector<AuthState>{AuthState::LoggedIn} &&
            host.storedSignInReads.back().authEventsBefore == 0,
        "a sign-in reads the stored sign-in before its LoggedIn is published");

  const std::size_t reads = host.storedSignInReads.size();
  host.Logout();
  host.SignOutTail();
  Check(host.storedSignInReads.size() == reads + 1 && host.storedSignInReads.back().networkJwt.empty(),
        "a sign-out's tail reads the stored sign-in once its wipe is stored");
  Check(host.storedSignInReads.size() == reads + 1 && !host.authEvents.empty() &&
            host.authEvents.back() == AuthState::LoggedOut &&
            host.storedSignInReads.back().authEventsBefore == host.authEvents.size() - 1,
        "a sign-out's tail reads the stored sign-in before its LoggedOut is published");
  // the wipe took the saved settings too (StoredKillSwitch and its siblings)
  Check(host.storedSettingsReads.size() == 1 && !host.authEvents.empty() &&
            host.storedSettingsReads.back() == host.authEvents.size() - 1,
        "a sign-out's tail reads the stored settings once its wipe is stored, before its LoggedOut");

  SdkHost failed;
  failed.local.logout();
  failed.loggedIn_ = false;
  failed.authState_ = AuthState::LoggedOut;
  failed.local.failClientWrite = true;
  failed.SignIn("half-network");
  Check(!failed.storedSignInReads.empty() && failed.storedSignInReads.back().networkJwt == "half-network" &&
            failed.storedSignInReads.back().authEventsBefore == 0,
        "a credential write that fails halfway is read as it left the stored sign-in, before its Error");
}
// A sign-in whose client step failed keeps its network token, and the retry
// runs that step alone with it, on the same epoch (windows audit WIN-1: a
// create or verify run again is refused for the account it made).
void TestAFailedClientStepKeepsTheNetworkForItsRetry() {
  SdkHost host;
  host.local.logout();
  host.loggedIn_ = false;
  host.authState_ = AuthState::LoggedOut;
  host.Start("made-network");
  host.Answer(0, {}, "kind:outcome_unknown");
  Check(host.answers.size() == 1 && !host.answers.front().ok && host.answers.front().registrationPending,
        "a failed client step answers that a network waits for this device");
  Check(host.answers.front().failure.kind == urnw::apierror::kOutcomeUnknown,
        "with the sdk's kind of the call's err");
  Check(host.unregisteredSignIn_ && host.unregisteredSignIn_->byJwt == "made-network",
        "the network's token is kept for its client step");
  std::vector<AuthResult> retried;
  host.RetryRegistration([&](AuthResult result) { retried.push_back(result); });
  Check(host.requests.size() == 2 && host.requests[1].networkJwt == "made-network",
        "the retry is the client step alone, with the kept token");
  host.Answer(1, urnet::AuthNetworkClientResult{{}, "made-client"});
  Check(retried.size() == 1 && retried.front().ok && host.local.clientJwt == "made-client",
        "the retry signs this device in");
  Check(!host.unregisteredSignIn_, "a client step that went through keeps nothing");
  Check(host.api.creates.empty(), "nothing creates a network again");
}

// A code that ended the password from the sign-up says so in its answer, also
// where this device's client step then failed: the retry's answer doesn't know it.
void TestACodeThatEndedThePasswordSaysSo() {
  for (const bool retired : {false, true}) {
    SdkHost host;
    host.local.logout();
    host.loggedIn_ = false;
    host.authState_ = AuthState::LoggedOut;
    std::vector<AuthResult> answers;
    host.VerifyCode("person@example.com", "123456", [&](AuthResult result) { answers.push_back(result); });
    urnet::AuthVerifyResult verified;
    verified.network = urnet::Network{"made-network"};
    if (retired) verified.password_retired = true;
    host.api.verifies.at(0)(verified, std::nullopt);
    host.Answer(0, {}, "kind:outcome_unknown");
    Check(answers.size() == 1 && answers.front().registrationPending && answers.front().passwordRetired == retired,
          "the code's answer says whether the password ended");
  }
}

// A network asks for a new recovery phrase and signs out before its answer. The
// sign-in page shows it until another network signs in, also where that one's
// sign-in then fails or it signs out again: its person would read another
// account's phrase.
void TestANewPhraseIsNotShownAfterAnotherNetworksSignIn() {
  for (int since = 0; since < 5; ++since) {
    SdkHost host;
    host.SignIn("asking");
    host.NoteSignIn(host.StoredClaimsJwt());  // RegenerateSeedphrase
    const auto shown = [&] {
      return urnw::newaccount::ShowsNewPhrase("asking", host.LastSignInNetworkId());
    };
    Check(shown(), "a new phrase is shown to the network that asked for it");
    const auto before = host.signOutRun_.Epoch();
    host.Logout();
    if (since == 0) {
      host.Start("other");
      Check(host.requests.size() == 1 && !shown(),
            "not from the moment another network's sign-in is let in, though it waits for the sign-out");
    }
    host.SignOutTail();
    if (since != 0) Check(!host.IsLoggedIn() && shown(), "it is shown on the sign-in page after its sign-out");
    if (since == 0) {
      host.Answer(1, {}, "kind:outcome_unknown");
      Check(!host.IsLoggedIn() && !shown(), "nor on the sign-in page after that sign-in failed");
    } else if (since == 1) {
      host.SignIn("other");
      Check(host.IsLoggedIn() && !shown(), "not while another network is signed in");
      host.Logout();
      host.SignOutTail();
      Check(!host.IsLoggedIn() && !shown(), "nor on the sign-in page after that one's sign-out");
    } else if (since == 2) {
      host.Start("");
      Check(!shown(), "not after a sign-in whose token doesn't say who it is");
    } else if (since == 3) {
      host.Start("asking");
      host.Answer(1, {}, "kind:outcome_unknown");
      Check(shown(), "the same network's failed sign-in ends nothing");
    } else {
      host.RegisterNetworkClient("other", [](AuthResult) {}, before);
      Check(shown(), "a sign-in that a sign-out retired is no sign-in");
    }
  }
}

// The device's client stays on the disk, so it is asked for without the right to
// administer the account, and one that has it is not kept.
void TestTheDevicesClientAdministersNothing() {
  SdkHost host;
  host.local.logout();
  host.Start("made-network");
  Check(host.requests.size() == 1 && host.requests[0].adminRefused.value_or(false),
        "the client is asked for without the right to administer the account");
  urnet::AuthNetworkClientResult result;
  result.by_client_jwt = "administers-client";
  result.client_id = "administers-client-id";
  result.admin_refused = std::nullopt;
  host.Answer(0, result);
  Check(host.answers.size() == 1 && !host.answers.front().ok && host.local.clientJwt.empty(),
        "a client that administers the account is not kept");
  Check(host.api.removedClients.size() == 1 && host.api.removedClients.front().clientId == result.client_id,
        "and it is removed from the network");
}

// The account's sign-in on a device that stays signed in: whichever way the person
// signs in, the token goes to the account alone, and the device, its stored client, its
// api and the auth state stay as they are.
void TestAnAccountSignInLeavesTheDeviceAsItIs() {
  for (const int kind : {0, 1, 2, 3, 4}) {
    for (const std::string outcome : {"kept", "other_account"}) {
      const auto label = "account sign-in, entry " + std::to_string(kind) + ", " + outcome;
      SdkHost host;
      host.networkSpace_->outcome = outcome;
      std::vector<std::string> told;
      host.BeginAccountSignIn([&](std::string answer) { told.push_back(answer); });
      const auto answer = BeginAuth(host, kind);
      answer(0);
      Check(host.networkSpace_->accountSignIns == std::vector<std::string>{"old-network"},
            label + ": the token goes to the account");
      Check(told == std::vector<std::string>{outcome}, label + ": the page hears what became of it");
      Check(host.answers.size() == 1 && host.answers.front().ok == (outcome == "kept"), label + ": its caller too");
      Check(host.requests.empty() && host.authEvents.empty() && host.loggedIn_ &&
                host.authState_ == AuthState::LoggedIn && host.api.jwt == "initial-network" &&
                host.local.networkJwt == "initial-network" && host.local.clientJwt == "initial-client",
            label + ": the device stays signed in as it was");
    }
  }
}

// An answer that comes after the person closed the page, as from the browser, signs
// nothing in: not the account, and not the device anew.
void TestAnAccountSignInThatWasClosedChangesNothing() {
  for (const int kind : {0, 1, 2, 3, 4}) {
    for (const bool again : {false, true}) {
      const auto label = "closed account sign-in, entry " + std::to_string(kind);
      SdkHost host;
      std::vector<std::string> told;
      host.BeginAccountSignIn([&](std::string answer) { told.push_back(answer); });
      const auto answer = BeginAuth(host, kind);
      host.EndAccountSignIn();
      if (again) host.BeginAccountSignIn([&](std::string late) { told.push_back(late); });
      answer(0);
      Check(host.networkSpace_->accountSignIns.empty() && told.empty() && host.requests.empty() &&
                host.authEvents.empty() && host.loggedIn_ && host.local.clientJwt == "initial-client",
            label + ": nothing changes");
      Check(host.answers.size() == 1 && !host.answers.front().ok, label + ": its caller is answered");
    }
  }
}

// A create whose answer was lost keeps its request, and the resend sends it as
// it was sent; its answer ends it (windows audit WIN-3, owner decision 6).
void TestALostCreateIsResentAsItWasSent() {
  SdkHost host;
  host.local.logout();
  host.loggedIn_ = false;
  host.authState_ = AuthState::LoggedOut;
  SdkHost::CreateNetworkParams params;
  params.userAuth = "person@example.invalid";
  params.password = "synthetic-password";
  params.networkName = "synthetic-network";
  params.referralCode = "SYNTHETIC";
  host.CreateNetwork(params, [&](AuthResult result) { host.answers.push_back(result); });
  Check(host.api.creates.size() == 1, "the create is sent");
  host.api.creates.at(0)({}, std::string("kind:in_progress"));
  Check(host.answers.size() == 1 && host.answers.front().failure.kind == urnw::apierror::kInProgress,
        "a lost answer is answered with its kind");
  Check(host.keptSignUp_ && host.keptSignUp_->userAuth == "person@example.invalid",
        "the request is kept for its identity");
  host.ResendCreateNetwork([&](AuthResult result) { host.answers.push_back(result); });
  Check(host.api.createArgs.size() == 2 &&
            host.api.createArgs[1].user_auth == host.api.createArgs[0].user_auth &&
            host.api.createArgs[1].password == host.api.createArgs[0].password &&
            host.api.createArgs[1].network_name == host.api.createArgs[0].network_name &&
            host.api.createArgs[1].referral_code == host.api.createArgs[0].referral_code,
        "the resend is the request as it was sent");
  urnet::NetworkCreateResult made;
  made.network = urnet::OptionalNetwork{"made-network"};
  host.api.creates.at(1)(made, {});
  Check(!host.keptSignUp_, "an answer ends the kept request");
  Check(host.requests.size() == 1 && host.requests[0].networkJwt == "made-network",
        "the first copy's network signs this device in");
}

// A new account's network token is saved as soon as a sign-up answers it,
// before this device's client step, and an instant account's before its
// phrase shows, marked unconfirmed; the client step's success, the phrase's
// confirm and a sign-out each reach the record (owner decision 10).
void TestANewAccountsSignInIsSavedAsItIsCreated() {
  SdkHost host;
  host.local.logout();
  host.loggedIn_ = false;
  host.authState_ = AuthState::LoggedOut;
  SdkHost::CreateNetworkParams params;
  params.userAuth = "person@example.invalid";
  params.password = "synthetic-password";
  host.CreateNetwork(params, [&](AuthResult result) { host.answers.push_back(result); });
  urnet::NetworkCreateResult made;
  made.network = urnet::OptionalNetwork{"made-network"};
  host.api.creates.at(0)(made, {});
  Check(host.savedNewAccounts.size() == 1 && host.savedNewAccounts[0].byJwt == "made-network" &&
            !host.savedNewAccounts[0].phraseUnconfirmed && host.requests.size() == 1,
        "an email sign-up's token is saved, unmarked, before its client step");
  host.Answer(0, urnet::AuthNetworkClientResult{{}, "made-client"});
  Check(!host.newAccountEvents.empty() && host.newAccountEvents.back() == "signed in made-network",
        "the client step's success reaches the saved sign-in");

  std::vector<SdkHost::InstantAccount> instants;
  host.CreateInstantAccount([&](SdkHost::InstantAccount result) { instants.push_back(result); });
  urnet::NetworkCreateResult instant;
  instant.network = urnet::OptionalNetwork{"instant-network"};
  instant.seedphrase = "synthetic phrase";
  host.api.creates.at(1)(instant, {});
  Check(host.savedNewAccounts.size() == 2 && host.savedNewAccounts[1].byJwt == "instant-network" &&
            host.savedNewAccounts[1].phraseUnconfirmed && instants.size() == 1 && instants[0].ok,
        "an instant account's token is saved, its phrase marked unconfirmed, before the phrase shows");
  host.ConfirmInstantAccount([&](AuthResult result) { host.answers.push_back(result); });
  Check(host.newAccountEvents.back() == "phrase confirmed instant-network",
        "the phrase sheet's confirm reaches the saved sign-in");
  host.Logout();
  Check(host.newAccountEvents.back() == "cleared", "a sign-out clears the saved sign-in");
  host.SignOutTail();
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 2) {
    const std::string mode = argv[1];
    if (mode == "server-cleanup") TestCurrentServerCleanupDependencies();
    else if (mode == "abandoned-client") TestCurrentAbandonedClientDependency();
    else if (mode == "sign-in-refusal") TestARefusedSignInShowsTheServersWords();
    else if (mode == "sign-in-error-words") TestAFailedSignInShowsTheSdksWords();
    else { std::cerr << "unknown synthetic test mode\n"; return 2; }
    return failures ? 1 : 0;
  }
  TestCurrentServerCleanupDependencies();
  TestCurrentAbandonedClientDependency();
  TestAFailedSignInShowsTheSdksWords();
  TestAdmissionAndEpochAreOneDecision();
  TestEveryStaleCompletionLeavesTheNextAccountAlone();
  TestLogoutFinishesItsCredentialWriteBeforeReleasingSignIn();
  TestLogoutDuringPersistenceDoesNotRestoreSignedInState();
  TestQueuedOldAuthEventsDoNotReachTheNextAccount();
  TestFailedCredentialStorageDoesNotReportSuccessfulSignIn();
  TestDelayedAuthResponsesKeepTheirOriginalEpoch();
  TestLogoutBetweenAuthCheckAndRegistrationCannotAdoptTheNewEpoch();
  TestAnOldAuthResponseCannotWaitBehindTheLogoutThatInvalidatedIt();
  TestADeferredRegistrationKeepsItsEpochWhenTheTailReleasesIt();
  TestPendingConfirmationsCannotReuseTokensFromBeforeLogout();
  TestInstantCreationCannotRetainAnOldTokenAfterLogout();
  TestCreationCannotReuseAnOldWalletOrSsoIdentityDuringLogout();
  TestCurrentAuthResponsesStillCompleteAfterLogout();
  TestHeldConfirmationsRememberTheEpochInWhichTheyWereCreated();
  TestRetainedIdentitiesRememberTheirCreationEpoch();
  TestAnOldBrowserOrWalletHandoffDoesNotStartAuth();
  TestQueuedSignOutProgressReadsTheCurrentTail();
  TestAClientLimitRefusalKeepsTheSignInForItsDeviceList();
  TestASessionCapRefusalAnswersItsToken();
  TestTheStoredSignInIsReadBeforeTheUiIsTold();
  TestARefusedSignInShowsTheServersWords();
  TestAFailedClientStepKeepsTheNetworkForItsRetry();
  TestACodeThatEndedThePasswordSaysSo();
  TestANewPhraseIsNotShownAfterAnotherNetworksSignIn();
  TestTheDevicesClientAdministersNothing();
  TestAnAccountSignInLeavesTheDeviceAsItIs();
  TestAnAccountSignInThatWasClosedChangesNothing();
  TestALostCreateIsResentAsItWasSent();
  TestANewAccountsSignInIsSavedAsItIsCreated();
  std::cout << (checks - failures) << '/' << checks << " registration/logout checks passed\n";
  return failures ? 1 : 0;
}
