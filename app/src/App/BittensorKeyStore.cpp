// SPDX-License-Identifier: MPL-2.0
// the project compiles with /Yu"pch.h" (App.vcxproj), so every translation unit
// must include it first
#include "pch.h"

#include "BittensorKeyStore.h"

#include <wincrypt.h>

#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <string_view>
#include <system_error>

#include "BittensorKeyStoreFormat.h"
#include "Log.h"
#include "Paths.h"

namespace urnw {
namespace {

// %LOCALAPPDATA%\URnetwork\app\bittensor_key: this user's, on this machine, and
// beside the sdk's storage, which a sign-out clears, rather than in it.
std::filesystem::path StoreDir() {
  return StorageRoot(/*isService=*/false) / L"bittensor_key";
}

// A network's file, or nothing for an id the store refuses (FileStem).
std::optional<std::filesystem::path> FilePath(std::string const& networkId, std::wstring_view suffix) {
  const std::optional<std::string> stem = btkeystore::FileStem(networkId);
  if (!stem) return std::nullopt;
  // FileStem passes ASCII letters, digits and '-' only
  std::wstring name(stem->begin(), stem->end());
  name.append(suffix);
  return StoreDir() / name;
}

void Wipe(std::string& secret) {
  if (!secret.empty()) ::SecureZeroMemory(secret.data(), secret.size());
  secret.clear();
}

enum class Read { Ok, Missing, Failed };

Read ReadBytes(std::filesystem::path const& path, std::string& bytes) {
  HANDLE file = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    const DWORD error = ::GetLastError();
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? Read::Missing : Read::Failed;
  }
  LARGE_INTEGER size{};
  if (!::GetFileSizeEx(file, &size) || size.QuadPart < 0 ||
      static_cast<std::uint64_t>(size.QuadPart) > btkeystore::kMaxFileBytes) {
    ::CloseHandle(file);
    return Read::Failed;
  }
  bytes.assign(static_cast<size_t>(size.QuadPart), '\0');
  DWORD read = 0;
  const bool ok = bytes.empty() || (::ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()),
                                               &read, nullptr) &&
                                    read == bytes.size());
  ::CloseHandle(file);
  return ok ? Read::Ok : Read::Failed;
}

// Whether the app's folder answers, so a missing file in it is certainly no
// file: what has none yet is made new (a spot key), or sent again (a
// conversion), and a disk that is away must not look like that.
bool RootAnswers() {
  const DWORD attributes = ::GetFileAttributesW(StorageRoot(/*isService=*/false).c_str());
  return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

// Writes `bytes` whole beside `path` and moves them into place, so a crash
// leaves the old file or the new one, never half of one. `replace` false never
// replaces a file that is there: the move fails instead.
bool WriteBytes(std::filesystem::path const& path, std::string_view bytes, bool replace) {
  if (bytes.size() > std::numeric_limits<DWORD>::max()) return false;
  std::error_code ec;
  std::filesystem::create_directories(path.parent_path(), ec);
  std::filesystem::path temp = path;
  temp += L".tmp." + std::to_wstring(::GetCurrentProcessId());
  HANDLE file = ::CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return false;
  DWORD written = 0;
  const bool wrote = ::WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written,
                                 nullptr) &&
                     written == bytes.size();
  const bool flushed = wrote && ::FlushFileBuffers(file);
  ::CloseHandle(file);
  const DWORD flags = MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0);
  if (!flushed || !::MoveFileExW(temp.c_str(), path.c_str(), flags)) {
    ::DeleteFileW(temp.c_str());
    return false;
  }
  return true;
}

bool RemoveFile(std::filesystem::path const& path) {
  if (::DeleteFileW(path.c_str())) return true;
  const DWORD error = ::GetLastError();
  return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

DATA_BLOB BlobOf(std::string_view bytes) {
  DATA_BLOB blob{};
  blob.cbData = static_cast<DWORD>(bytes.size());
  blob.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(bytes.data()));
  return blob;
}

// DPAPI for the current user: never CRYPTPROTECT_LOCAL_MACHINE, which any user
// of the machine could unprotect. No prompt ever shows.
std::optional<std::string> Protect(std::string_view phrase, std::string const& entropyBytes,
                                   wchar_t const* description = btkeystore::kProtectDescription) {
  if (phrase.empty() || phrase.size() > std::numeric_limits<DWORD>::max()) return std::nullopt;
  DATA_BLOB input = BlobOf(phrase);
  DATA_BLOB entropy = BlobOf(entropyBytes);
  DATA_BLOB output{};
  if (!::CryptProtectData(&input, description, &entropy, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &output)) {
    return std::nullopt;
  }
  std::string protectedPhrase(reinterpret_cast<const char*>(output.pbData), output.cbData);
  ::LocalFree(output.pbData);
  return protectedPhrase;
}

std::optional<std::string> Unprotect(std::string_view protectedPhrase, std::string const& entropyBytes) {
  if (protectedPhrase.size() > std::numeric_limits<DWORD>::max()) return std::nullopt;
  DATA_BLOB input = BlobOf(protectedPhrase);
  DATA_BLOB entropy = BlobOf(entropyBytes);
  DATA_BLOB output{};
  if (!::CryptUnprotectData(&input, nullptr, &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN,
                            &output)) {
    return std::nullopt;
  }
  std::string phrase(reinterpret_cast<const char*>(output.pbData), output.cbData);
  ::SecureZeroMemory(output.pbData, output.cbData);
  ::LocalFree(output.pbData);
  return phrase;
}

std::string Unavailable() { return std::string(urnet::BittensorLocalKeyStoreUnavailable); }

// The spot key's seed in `path`: "" when there is certainly none, unavailable
// for anything else that isn't one, so no failure ever makes a second key.
std::string ReadSpot(std::filesystem::path const& path, std::string const& networkId) {
  std::string bytes;
  switch (ReadBytes(path, bytes)) {
    case Read::Missing:
      return RootAnswers() ? std::string() : Unavailable();
    case Read::Failed:
      return Unavailable();
    case Read::Ok:
      break;
  }
  const std::optional<std::string> protectedSeed = btkeystore::DecodeSpot(bytes);
  if (!protectedSeed) return Unavailable();
  std::optional<std::string> seed = Unprotect(*protectedSeed, btkeystore::SpotEntropy(networkId));
  if (!seed) return Unavailable();
  if (!btkeystore::SeedFits(*seed)) {
    Wipe(*seed);
    return Unavailable();
  }
  return std::move(*seed);
}

// ---- the sdk's calls -------------------------------------------------------------
//
// Plain functions with no state of their own: the store they reach lives as
// long as the process, so a closed flow's goroutine never calls into freed
// memory. An exception never crosses into the sdk.

std::string Text(const char* text) { return text ? std::string(text) : std::string(); }

bool AddKeyThunk(void*, const char* networkId, const char* mnemonic, const char* address) noexcept {
  std::string phrase;
  bool added = false;
  try {
    phrase = Text(mnemonic);
    added = BittensorKeyStore::Shared().AddKey(Text(networkId), phrase, Text(address));
  } catch (...) {
    added = false;
  }
  Wipe(phrase);
  return added;
}

bool DeleteKeyThunk(void*, const char* networkId) noexcept {
  try {
    return BittensorKeyStore::Shared().DeleteKey(Text(networkId));
  } catch (...) {
    return false;
  }
}

char* KeyAddressThunk(void*, const char* networkId) noexcept {
  try {
    return urnet_copy_string(BittensorKeyStore::Shared().KeyAddress(Text(networkId)).c_str());
  } catch (...) {
    return urnet_copy_string(urnet::BittensorLocalKeyStoreUnavailable);
  }
}

char* KeyPhraseThunk(void*, const char* networkId) noexcept {
  std::string phrase;
  char* copy = nullptr;
  try {
    phrase = BittensorKeyStore::Shared().KeyPhrase(Text(networkId));
    copy = urnet_copy_string(phrase.c_str());
  } catch (...) {
    copy = urnet_copy_string(urnet::BittensorLocalKeyStoreUnavailable);
  }
  Wipe(phrase);
  return copy;
}

char* ReadNoteThunk(void*, const char* networkId, const char* name) noexcept {
  try {
    return urnet_copy_string(BittensorKeyStore::Shared().ReadNote(Text(networkId), Text(name)).c_str());
  } catch (...) {
    // which note is not asked again: unavailable is the pending conversion's
    const bool pending = name != nullptr && btkeystore::kNotePendingConvert == name;
    return urnet_copy_string(pending ? urnet::BittensorLocalKeyStoreUnavailable : "");
  }
}

void WriteNoteThunk(void*, const char* networkId, const char* name, const char* value) noexcept {
  try {
    BittensorKeyStore::Shared().WriteNote(Text(networkId), Text(name), Text(value));
  } catch (...) {
  }
}

// The spot's two calls beside KeyPhraseThunk, which is its third unchanged.
char* HotkeySeedThunk(void*, const char* networkId) noexcept {
  std::string seed;
  char* copy = nullptr;
  try {
    seed = BittensorKeyStore::Shared().HotkeySeed(Text(networkId));
    copy = urnet_copy_string(seed.c_str());
  } catch (...) {
    copy = urnet_copy_string(urnet::BittensorLocalKeyStoreUnavailable);
  }
  Wipe(seed);
  return copy;
}

bool SaveHotkeySeedThunk(void*, const char* networkId, const char* seedHex) noexcept {
  std::string seed;
  bool saved = false;
  try {
    seed = Text(seedHex);
    saved = BittensorKeyStore::Shared().SaveHotkeySeed(Text(networkId), seed);
  } catch (...) {
    saved = false;
  }
  Wipe(seed);
  return saved;
}

// A listener the whole process has one of, for the flow and for each
// controller: never destroyed, for the store's reason.
struct ChangeHook {
  std::mutex mutex;
  std::function<void()> listener;

  void Set(std::function<void()> next) {
    std::lock_guard lock(mutex);
    listener = std::move(next);
  }
  void Fire() noexcept {
    try {
      std::function<void()> current;
      {
        std::lock_guard lock(mutex);
        current = listener;
      }
      if (current) current();
    } catch (...) {
    }
  }
};

ChangeHook& FlowHook() {
  static ChangeHook* hook = new ChangeHook();
  return *hook;
}

ChangeHook& ClaimHook() {
  static ChangeHook* hook = new ChangeHook();
  return *hook;
}

ChangeHook& ConvertHook() {
  static ChangeHook* hook = new ChangeHook();
  return *hook;
}

// The snapshot a change carries is left alone: whoever listens reads the
// current one, which is never older.
void FlowChangedThunk(void*) noexcept { FlowHook().Fire(); }
void ClaimChangedThunk(void*, const char*) noexcept { ClaimHook().Fire(); }
void ConvertChangedThunk(void*, const char*) noexcept { ConvertHook().Fire(); }

}  // namespace

BittensorKeyStore& BittensorKeyStore::Shared() {
  // never destroyed: the sdk may call into it from a goroutine at any time
  static BittensorKeyStore* store = new BittensorKeyStore();
  return *store;
}

bool BittensorKeyStore::AddKey(std::string const& networkId, std::string const& mnemonic,
                               std::string const& address) {
  const auto path = FilePath(networkId, L".key");
  if (!path || mnemonic.empty() || !btkeystore::AddressFits(address)) return false;
  std::lock_guard lock(mutex_);
  if (::GetFileAttributesW(path->c_str()) != INVALID_FILE_ATTRIBUTES) return false;  // never replaces
  const std::optional<std::string> protectedPhrase = Protect(mnemonic, btkeystore::Entropy(networkId));
  if (!protectedPhrase) {
    LogWarn("bittensor key: the store could not protect a new item");
    return false;
  }
  const std::optional<std::string> bytes = btkeystore::EncodeItem({address, *protectedPhrase});
  if (!bytes) return false;
  if (!WriteBytes(*path, *bytes, /*replace=*/false)) {
    LogWarn("bittensor key: the store could not write a new item");
    return false;
  }
  return true;
}

std::string BittensorKeyStore::KeyPhrase(std::string const& networkId) {
  const auto path = FilePath(networkId, L".key");
  if (!path) return Unavailable();
  std::lock_guard lock(mutex_);
  std::string bytes;
  switch (ReadBytes(*path, bytes)) {
    case Read::Missing:
      return std::string();
    case Read::Failed:
      return Unavailable();
    case Read::Ok:
      break;
  }
  const std::optional<btkeystore::Item> item = btkeystore::DecodeItem(bytes);
  if (!item) return Unavailable();
  std::optional<std::string> phrase = Unprotect(item->protectedPhrase, btkeystore::Entropy(networkId));
  if (!phrase || phrase->empty()) return Unavailable();
  return std::move(*phrase);
}

std::string BittensorKeyStore::KeyAddress(std::string const& networkId) {
  const auto path = FilePath(networkId, L".key");
  if (!path) return Unavailable();
  std::lock_guard lock(mutex_);
  std::string bytes;
  switch (ReadBytes(*path, bytes)) {
    case Read::Missing:
      return std::string();
    case Read::Failed:
      return Unavailable();
    case Read::Ok:
      break;
  }
  const std::optional<btkeystore::Item> item = btkeystore::DecodeItem(bytes);
  if (!item) return Unavailable();
  return item->address;
}

bool BittensorKeyStore::DeleteKey(std::string const& networkId) {
  const auto path = FilePath(networkId, L".key");
  if (!path) return false;
  std::lock_guard lock(mutex_);
  return RemoveFile(*path);
}

std::string BittensorKeyStore::HotkeySeed(std::string const& networkId) {
  const auto path = FilePath(networkId, btkeystore::kSpotSuffix);
  if (!path) return Unavailable();
  std::lock_guard lock(mutex_);
  return ReadSpot(*path, networkId);
}

bool BittensorKeyStore::SaveHotkeySeed(std::string const& networkId, std::string const& seedHex) {
  const auto path = FilePath(networkId, btkeystore::kSpotSuffix);
  if (!path || !btkeystore::SeedFits(seedHex)) return false;
  std::lock_guard lock(mutex_);
  std::string held = ReadSpot(*path, networkId);
  if (held.empty()) {
    const std::optional<std::string> protectedSeed =
        Protect(seedHex, btkeystore::SpotEntropy(networkId), btkeystore::kSpotProtectDescription);
    const std::optional<std::string> bytes =
        protectedSeed ? btkeystore::EncodeSpot(*protectedSeed) : std::nullopt;
    if (!bytes || !WriteBytes(*path, *bytes, /*replace=*/false)) {
      LogWarn("top200 spot: the store could not write a new key");
      return false;
    }
    held = ReadSpot(*path, networkId);
  }
  // written and read back, or there already: the same key, never another
  const bool saved = held == seedHex;
  Wipe(held);
  if (!saved) LogWarn("top200 spot: the store does not hold the key it was given");
  return saved;
}

bool BittensorKeyStore::DeleteHotkeySeed(std::string const& networkId) {
  const auto path = FilePath(networkId, btkeystore::kSpotSuffix);
  if (!path) return false;
  std::lock_guard lock(mutex_);
  return RemoveFile(*path);
}

std::string BittensorKeyStore::ReadNote(std::string const& networkId, std::string const& name) {
  // the pending conversion alone tells "can't read" from "none"
  const std::string unread = name == btkeystore::kNotePendingConvert ? Unavailable() : std::string();
  const auto path = FilePath(networkId, L".notes");
  if (!path) return unread;
  std::lock_guard lock(mutex_);
  std::string bytes;
  switch (ReadBytes(*path, bytes)) {
    case Read::Missing:
      return RootAnswers() ? std::string() : unread;
    case Read::Failed:
      return unread;
    case Read::Ok:
      break;
  }
  const btkeystore::Notes notes = btkeystore::DecodeNotes(bytes);
  const auto found = notes.find(name);
  return found == notes.end() ? std::string() : found->second;
}

void BittensorKeyStore::WriteNote(std::string const& networkId, std::string const& name,
                                  std::string const& value) {
  const auto path = FilePath(networkId, L".notes");
  if (!path) return;
  std::lock_guard lock(mutex_);
  std::string bytes;
  btkeystore::Notes notes;
  switch (ReadBytes(*path, bytes)) {
    case Read::Failed:
      // writing over notes that could not be read would drop the others
      LogWarn("bittensor key: the store could not read its notes; a note was not written");
      return;
    case Read::Ok:
      notes = btkeystore::DecodeNotes(bytes);
      break;
    case Read::Missing:
      break;
  }
  if (!btkeystore::WriteNote(notes, name, value)) return;
  if (notes.empty()) {
    RemoveFile(*path);
    return;
  }
  if (!WriteBytes(*path, btkeystore::EncodeNotes(notes), /*replace=*/true)) {
    LogWarn("bittensor key: the store could not write its notes");
  }
}

urnet::BittensorLocalKeyFlow NewBittensorKeyFlow(urnet::Api const* api, std::string const& networkId) {
  return urnet::BittensorLocalKeyFlow(urnet_new_bittensor_local_key_flow(
      api ? api->handle() : 0, networkId.c_str(), &AddKeyThunk, &DeleteKeyThunk, &KeyAddressThunk,
      &KeyPhraseThunk, &ReadNoteThunk, &WriteNoteThunk, nullptr));
}

void SetBittensorKeyFlowListener(std::function<void()> listener) { FlowHook().Set(std::move(listener)); }

urnet::Sub ListenToBittensorKeyFlow(urnet::BittensorLocalKeyFlow const& flow) {
  if (!flow) return urnet::Sub();
  return urnet::Sub(urnet_bittensor_local_key_flow_add_bittensor_local_key_flow_listener(
      flow.handle(), &FlowChangedThunk, nullptr));
}

urnet::SnFleetClaimViewController NewTop200ClaimController(urnet::NetworkSpace const& space) {
  return urnet::SnFleetClaimViewController(urnet_new_sn_fleet_claim_view_controller_for_network_space(
      space.handle(), &KeyPhraseThunk, &HotkeySeedThunk, &SaveHotkeySeedThunk, nullptr));
}

void SetTop200ClaimListener(std::function<void()> listener) { ClaimHook().Set(std::move(listener)); }

urnet::Sub ListenToTop200Claim(urnet::SnFleetClaimViewController const& controller) {
  if (!controller) return urnet::Sub();
  return urnet::Sub(urnet_sn_fleet_claim_view_controller_add_listener(controller.handle(),
                                                                      &ClaimChangedThunk, nullptr));
}

urnet::BittensorConvertViewController NewBittensorConvertController(urnet::NetworkSpace const& space) {
  return urnet::BittensorConvertViewController(
      urnet_new_bittensor_convert_view_controller_for_network_space(
          space.handle(), &AddKeyThunk, &DeleteKeyThunk, &KeyAddressThunk, &KeyPhraseThunk,
          &ReadNoteThunk, &WriteNoteThunk, nullptr));
}

void SetBittensorConvertListener(std::function<void()> listener) { ConvertHook().Set(std::move(listener)); }

urnet::Sub ListenToBittensorConvert(urnet::BittensorConvertViewController const& controller) {
  if (!controller) return urnet::Sub();
  return urnet::Sub(urnet_bittensor_convert_view_controller_add_listener(
      controller.handle(), &ConvertChangedThunk, nullptr));
}

bool BittensorKeyNeedsBackup(std::string const& networkId) {
  if (networkId.empty()) return false;
  try {
    urnet::BittensorLocalKeyFlow flow = NewBittensorKeyFlow(nullptr, networkId);
    if (!flow) return false;
    const bool needsBackup = flow.needsBackup();
    flow.close();
    return needsBackup;
  } catch (std::exception const& e) {
    LogWarn("bittensor key: the backup check failed: {}", e.what());
  }
  return false;
}

bool ForgetBittensorKey(std::string const& networkId) {
  if (networkId.empty()) return false;
  // the spot's key goes with the account whatever the payout key's answer
  const bool spotGone = BittensorKeyStore::Shared().DeleteHotkeySeed(networkId);
  if (!spotGone) LogWarn("top200 spot: the store could not remove the network's key");
  try {
    urnet::BittensorLocalKeyFlow flow = NewBittensorKeyFlow(nullptr, networkId);
    if (!flow) return false;
    const bool gone = flow.forgetNetwork();
    flow.close();
    return gone && spotGone;
  } catch (std::exception const& e) {
    LogWarn("bittensor key: forgetting the network's key failed: {}", e.what());
  }
  return false;
}

}  // namespace urnw
