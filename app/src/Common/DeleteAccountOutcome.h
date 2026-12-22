// What a finished Api::networkDelete call means for the session.
//
// The server answers a refused deletion with HTTP 200 and an error in the
// result (a failed Stripe or Google Play cancellation, or an App Store
// subscription that still renews, with a message for the user). The account
// still exists then, so the app must stay signed in, keep the sheet open for a
// retry and say why. Only a result with no error and no transport error is a
// deletion; signing out after anything else strands the user outside an
// account that is still there.
//
// Pure, with no Windows or SDK headers, so tools/delete-account-tests.cpp runs
// it on any host with a C++20 compiler.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>
#include <string_view>

namespace urnw::account {

struct DeleteAccountOutcome {
  // the account is gone: sign out
  bool deleted = false;
  // the reason to show under the generic error, or empty
  std::string detail;
};

// The sdk's kind of a refused deletion, urnet::DeleteAccountErrorKindRefused
// (the caller asserts the two spellings agree, so this header stays free of the
// sdk's).
inline constexpr std::string_view kDeleteAccountErrorKindRefused = "refused";

// kind: the sdk's kind of the finished call (urnet::deleteAccountErrorKindFor).
// "" is a deletion. A refusal carries the server's message under the generic
// error. Any other kind (a failed call, an answer with no result) is the generic
// error alone, never the call's own error (owner 2026-12-08).
inline DeleteAccountOutcome DecideDeleteAccount(std::string const& kind,
                                                std::string const& serverMessage) {
  if (kind.empty()) return {true, std::string()};
  if (kind == kDeleteAccountErrorKindRefused) return {false, serverMessage};
  return {false, std::string()};
}

// The generic error, with the reason on its own line when there is one.
inline std::string DeleteAccountErrorText(std::string const& generic, std::string const& detail) {
  auto first = detail.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return generic;
  auto last = detail.find_last_not_of(" \t\r\n");
  return generic + "\n" + detail.substr(first, last - first + 1);
}

}  // namespace urnw::account
