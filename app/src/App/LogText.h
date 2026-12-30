// What the log keeps of a text the app did not write: the sdk's, a server's, a
// wallet's or a sign-in provider's. Such a text can name the account, and a person
// sends the log with their feedback, so it keeps the cause and not the account.
//   * LogText keeps the words and shortens every address, key and hash.
//   * LogCode keeps a provider's error code and nothing of a sentence, which can
//     name the account by its email.
// A screen still shows the text as it came.
//
// Pure and header-only, like AuthLink.h: tools/log-text-tests.cpp runs it on any
// host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace urnw {

// `text` with each run of 32 or more letters and digits as "...". A Solana address
// has at least 32; coldkeys, 0x addresses, keys and hashes have more.
inline std::string LogText(std::string_view text) {
  constexpr std::size_t kAddressChars = 32;
  const auto letterOrDigit = [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
  };
  std::string out;
  std::size_t at = 0;
  while (at < text.size()) {
    std::size_t end = at;
    while (end < text.size() && letterOrDigit(text[end])) ++end;
    if (end == at) {
      out += text[at++];
      continue;
    }
    if (end - at < kAddressChars) {
      out += text.substr(at, end - at);
    } else {
      out += "...";
    }
    at = end;
  }
  return out;
}

// The error of a provider's return: its code as it came ("access_denied",
// "not_configured": lowercase words joined by underscores, as OAuth writes them),
// or "text not logged".
inline std::string LogCode(std::string_view error) {
  constexpr std::size_t kMaxCodeChars = 64;
  bool code = error.size() <= kMaxCodeChars && error.find('_') != std::string_view::npos;
  for (const char c : error) code = code && ((c >= 'a' && c <= 'z') || c == '_');
  return code ? std::string(error) : std::string("text not logged");
}

}  // namespace urnw
