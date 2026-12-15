// A new account's sign-in, as the app keeps it today: not at all. The token a
// sign-up answered lives only in the sign-up's callback, and in SdkHost's
// memory while this device's client step runs again, so a restart before the
// client step went through, or before a recovery-phrase account's phrase was
// confirmed as saved, loses the account; nothing offers Finish signing in or
// Show recovery phrase. The record's format, which the next change writes
// DPAPI-protected (owner decision 10), is here already.
//
// SDK-free and WinRT-free: tools/new-account-sign-in-tests.cpp runs it on any
// host. Every decision is a function of the record and what the caller
// knows; nothing here reads a clock or a file.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "ApiErrorKind.h"

namespace urnw::newaccount {

// the shared store keys (owner decision 9)
inline constexpr const char* kFinishSigningInKey = "finish_signing_in";
inline constexpr const char* kFinishSigningInNoticeKey = "finish_signing_in_notice";
inline constexpr const char* kClientOutcomeUnknownKey = "login_client_outcome_unknown";
inline constexpr const char* kClientFailedKey = "create_network_client_failed";
inline constexpr const char* kPhraseUnconfirmedKey = "seedphrase_unconfirmed";
inline constexpr const char* kShowPhraseKey = "seedphrase_show";
inline constexpr const char* kShowPhraseWarningKey = "seedphrase_show_warning";
inline constexpr const char* kRegenerateFailedKey = "seedphrase_regenerate_failed";
inline constexpr const char* kRegenerateOutcomeUnknownKey = "seedphrase_regenerate_outcome_unknown";

// The file's first line: its format, before the DPAPI blob.
inline constexpr std::string_view kFileMagic = "URNETNEW1\n";

struct Record {
  // the network space the account is in (its host name)
  std::string hostName;
  // the account's network, its token's network_id claim; "" if unreadable
  std::string networkId;
  // the network token; "" once this device's client step went through
  std::string byJwt;
  // a recovery-phrase account whose phrase is not yet confirmed as saved
  bool phraseUnconfirmed = false;

  bool operator==(Record const&) const = default;
};

namespace detail {
inline bool OneLine(std::string_view value) {
  return value.find('\n') == std::string_view::npos && value.find('\r') == std::string_view::npos;
}
}  // namespace detail

// The record's plaintext, which SdkHost protects before it writes it: one
// field a line. "" for a record that can't be written (a value with a line
// break, or no host).
inline std::string Serialize(Record const& record) {
  if (record.hostName.empty() || !detail::OneLine(record.hostName) ||
      !detail::OneLine(record.networkId) || !detail::OneLine(record.byJwt)) {
    return std::string();
  }
  std::string out = "host=" + record.hostName + "\n";
  out += "network=" + record.networkId + "\n";
  out += "jwt=" + record.byJwt + "\n";
  out += std::string("phrase_unconfirmed=") + (record.phraseUnconfirmed ? "1" : "0") + "\n";
  return out;
}

// The record of Serialize's plaintext, or none for anything else: a missing
// or repeated field, an unknown one, or a record with nothing to keep.
inline std::optional<Record> Parse(std::string_view text) {
  Record record;
  bool host = false, network = false, jwt = false, phrase = false;
  while (!text.empty()) {
    const auto end = text.find('\n');
    if (end == std::string_view::npos) return std::nullopt;
    const std::string_view line = text.substr(0, end);
    text.remove_prefix(end + 1);
    const auto equals = line.find('=');
    if (equals == std::string_view::npos) return std::nullopt;
    const std::string_view name = line.substr(0, equals);
    const std::string value(line.substr(equals + 1));
    bool* seen = nullptr;
    if (name == "host") {
      seen = &host;
      record.hostName = value;
    } else if (name == "network") {
      seen = &network;
      record.networkId = value;
    } else if (name == "jwt") {
      seen = &jwt;
      record.byJwt = value;
    } else if (name == "phrase_unconfirmed") {
      seen = &phrase;
      if (value != "0" && value != "1") return std::nullopt;
      record.phraseUnconfirmed = value == "1";
    } else {
      return std::nullopt;
    }
    if (*seen) return std::nullopt;
    *seen = true;
  }
  if (!host || !network || !jwt || !phrase || record.hostName.empty()) return std::nullopt;
  if (record.byJwt.empty() && !record.phraseUnconfirmed) return std::nullopt;
  return record;
}

// A sign-up in the space `hostName` answered the network `networkId` with
// `byJwt`: saved at once, a recovery-phrase account's phrase marked
// unconfirmed. It replaces any record before it.
inline std::optional<Record> AfterCreated(std::optional<Record> const& current,
                                          std::string const& hostName,
                                          std::string const& networkId, std::string const& byJwt,
                                          bool phraseUnconfirmed) {
  (void)current;
  (void)hostName;
  (void)networkId;
  (void)byJwt;
  (void)phraseUnconfirmed;
  return std::nullopt;
}

// This device's client step went through for the network `networkId`: the
// token is no longer needed, and the mark stays for its account. Another
// account's sign-in drops the record.
inline std::optional<Record> AfterSignedIn(std::optional<Record> current,
                                           std::string_view networkId) {
  (void)current;
  (void)networkId;
  return std::nullopt;
}

// The account `networkId`'s phrase was confirmed as saved: the mark goes.
inline std::optional<Record> AfterPhraseConfirmed(std::optional<Record> current,
                                                  std::string_view networkId) {
  (void)current;
  (void)networkId;
  return std::nullopt;
}

// What the app offers for a record.
struct Offer {
  // the sign-in page: Finish signing in, which runs the client step alone
  bool finishSigningIn = false;
  // signed in: Show recovery phrase, through the regenerate flow
  bool showPhrase = false;

  bool operator==(Offer const&) const = default;
};

// In the space `hostName`, with a device client stored (`clientStored`, the
// app signed in) or not, signed in to `signedInNetworkId`.
inline Offer OfferFor(std::optional<Record> const& record, std::string_view hostName,
                      bool clientStored, std::string_view signedInNetworkId) {
  (void)record;
  (void)hostName;
  (void)clientStored;
  (void)signedInNetworkId;
  return Offer{};
}

// The sign-in page's Finish signing in, from what SdkHost holds: a token whose
// client step never went through (a saved one, or this run's), while not
// signed in.
inline bool OffersFinishSigningIn(bool hasUnregisteredSignIn, bool loggedIn) {
  (void)hasUnregisteredSignIn;
  (void)loggedIn;
  return false;
}

// The line after Finish signing in failed, by the sdk's kind of the client
// step's failure; "" for the page's words for its answer (a refusal's, with
// kClientFailedKey for none).
inline const char* FinishLineKey(std::string_view kind) {
  (void)kind;
  return "";
}

// The line after Show recovery phrase's regenerate failed, by its kind: an
// unknown outcome may have replaced the phrase, so it offers a new one again;
// nothing ran for busy and sign in again; anything else failed, and the
// phrase saved before still works.
inline const char* RegenerateLineKey(std::string_view kind) {
  (void)kind;
  return kRegenerateFailedKey;
}

}  // namespace urnw::newaccount
