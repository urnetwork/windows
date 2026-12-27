// What the app works out for itself of Windows' passkey questions (PasskeyPlugin.h). Which
// passkey, whom to ask and what becomes of it are the sdk's.
//
// Header-only and WinRT-free: tools/sidecar-passkey-plugin-tests.cpp runs it.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace urnw::sidecar::burner::passkeys {

// Where Windows' own passkeys stand with Burner.
enum class Standing {
  // not looked at yet
  Unknown,
  // this Windows has no such question for an app
  Old,
  // Windows knows nothing of this app's package, or didn't take it
  Refused,
  // the person hasn't turned Burner on in Windows' settings
  Off,
  On,
};

// Ids cross to the sdk and back in lower-case hex.
inline std::string Hex(const uint8_t* bytes, size_t count) {
  constexpr char kDigits[] = "0123456789abcdef";
  std::string text;
  text.reserve(2 * count);
  for (size_t i = 0; bytes && i < count; ++i) {
    text.push_back(kDigits[bytes[i] >> 4]);
    text.push_back(kDigits[bytes[i] & 0xf]);
  }
  return text;
}

inline std::optional<std::vector<uint8_t>> Unhex(std::string_view text) {
  if (text.size() % 2 != 0) return std::nullopt;
  const auto digit = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
  };
  std::vector<uint8_t> bytes;
  bytes.reserve(text.size() / 2);
  for (size_t i = 0; i < text.size(); i += 2) {
    const int high = digit(text[i]), low = digit(text[i + 1]);
    if (high < 0 || low < 0) return std::nullopt;
    bytes.push_back(static_cast<uint8_t>(high << 4 | low));
  }
  return bytes;
}

// What Windows is told of an outcome of the sdk's (SidecarWindowsPasskey*), as an HRESULT. The
// numbers are winerror.h's; webauthn.h names what a site hears of each.
inline constexpr uint32_t kAnswered = 0;
inline constexpr uint32_t kUserCancelled = 0x80090036;    // NTE_USER_CANCELLED
inline constexpr uint32_t kAlreadyThere = 0x8009000F;     // NTE_EXISTS
inline constexpr uint32_t kNotFound = 0x80090011;         // NTE_NOT_FOUND
inline constexpr uint32_t kNotSupported = 0x80090029;     // NTE_NOT_SUPPORTED
inline constexpr uint32_t kBusy = 0x800700AA;             // HRESULT_FROM_WIN32(ERROR_BUSY)
inline constexpr uint32_t kNotWindows = 0x80090006;       // NTE_BAD_SIGNATURE
inline constexpr uint32_t kFailed = 0x80004005;           // E_FAIL

inline uint32_t ResultOf(std::string_view outcome) {
  if (outcome == "done") return kAnswered;
  if (outcome == "cancelled") return kUserCancelled;
  if (outcome == "held") return kAlreadyThere;
  if (outcome == "none") return kNotFound;
  if (outcome == "unsupported") return kNotSupported;
  if (outcome == "busy") return kBusy;
  return kFailed;
}

// An account's name on the dialog's button, where & would mark a letter and a second line is a
// note under the first.
inline std::wstring ButtonWords(std::wstring_view name) {
  std::wstring words;
  for (const wchar_t c : name) {
    if (c == L'&') words.push_back(c);
    words.push_back(c == L'\n' || c == L'\r' ? L' ' : c);
  }
  return words;
}

// The accounts that one dialog asks about: Windows' dialog of commands has no list that scrolls,
// so more of them take another.
struct AccountPage {
  size_t first = 0;
  size_t count = 0;
  bool more = false;
};
inline constexpr size_t kAccountsOnPage = 6;

inline AccountPage PageOf(size_t first, size_t count) {
  if (first >= count) first = 0;
  AccountPage page{.first = first, .count = std::min(kAccountsOnPage, count - first)};
  page.more = count > kAccountsOnPage;
  return page;
}

}  // namespace urnw::sidecar::burner::passkeys
