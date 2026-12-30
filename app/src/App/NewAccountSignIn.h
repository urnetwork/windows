// A new account's sign-in, saved as soon as the account is made (owner
// decision 10): the network token a sign-up answered, kept before this
// device's client step and, for a recovery-phrase account, before its phrase
// is confirmed as saved, so neither a failed client step nor a restart loses
// the account.
//
// - SdkHost writes the record, DPAPI-protected, beside the RPC session's
//   (Paths.h NewAccountSignInFile), when a sign-up answers a network: an
//   instant account's create marks its phrase unconfirmed; a create or a
//   verify of an email, phone, single sign-on or wallet sign-up does not. The
//   phrase itself is never in it.
// - The token goes once this device's client step went through; the mark
//   stays until the phrase is confirmed: the instant sheet's confirm, or the
//   confirm of a phrase made again by Show recovery phrase (regenerate).
// - A sign-out, a network switch or another account's sign-in drops it.
// - With a saved token and no device client (after a restart, or a client
//   step that failed) the sign-in page offers Finish signing in, which runs
//   the client step alone (SdkHost::RetryRegistration). Signed in to an
//   account whose phrase is unconfirmed, the home column offers Show recovery
//   phrase, which warns, makes a new phrase (regenerateSeedphrase) and shows it
//   once.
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
  if (hostName.empty() || byJwt.empty()) return std::nullopt;
  return Record{.hostName = hostName,
                .networkId = networkId,
                .byJwt = byJwt,
                .phraseUnconfirmed = phraseUnconfirmed};
}

// This device's client step went through for the network `networkId`: the
// token is no longer needed, and the mark stays for its account. Another
// account's sign-in drops the record.
inline std::optional<Record> AfterSignedIn(std::optional<Record> current,
                                           std::string_view networkId) {
  if (!current) return std::nullopt;
  if (networkId.empty() || current->networkId != networkId) return std::nullopt;
  current->byJwt.clear();
  return current->phraseUnconfirmed ? current : std::nullopt;
}

// The account `networkId`'s phrase was confirmed as saved: the mark goes.
inline std::optional<Record> AfterPhraseConfirmed(std::optional<Record> current,
                                                  std::string_view networkId) {
  if (!current) return std::nullopt;
  if (networkId.empty() || current->networkId != networkId) return current;
  current->phraseUnconfirmed = false;
  if (current->byJwt.empty()) return std::nullopt;
  return current;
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
  if (!record || record->hostName != hostName) return Offer{};
  Offer offer;
  offer.finishSigningIn = !clientStored && !record->byJwt.empty();
  offer.showPhrase = clientStored && record->phraseUnconfirmed && !record->networkId.empty() &&
                     record->networkId == signedInNetworkId;
  return offer;
}

// The sign-in page's Finish signing in, from what SdkHost holds: a token whose
// client step never went through (a saved one, or this run's), while not
// signed in.
inline bool OffersFinishSigningIn(bool hasUnregisteredSignIn, bool loggedIn) {
  return hasUnregisteredSignIn && !loggedIn;
}

// The line after Finish signing in failed, by the sdk's kind of the client
// step's failure; "" for the page's words for its answer (a refusal's, with
// kClientFailedKey for none).
inline const char* FinishLineKey(std::string_view kind) {
  if (apierror::MayHaveTakenEffect(kind)) return kClientOutcomeUnknownKey;
  if (const char* shared = apierror::SharedKeyFor(kind)) return shared;
  if (kind == apierror::kFailed) return kClientFailedKey;
  return "";
}

// The line after Show recovery phrase's regenerate failed, by its kind: an
// unknown outcome may have replaced the phrase, so it offers a new one again;
// nothing ran for busy and sign in again; anything else failed, and the
// phrase saved before still works.
inline const char* RegenerateLineKey(std::string_view kind) {
  if (apierror::MayHaveTakenEffect(kind)) return kRegenerateOutcomeUnknownKey;
  if (const char* shared = apierror::SharedKeyFor(kind)) return shared;
  return kRegenerateFailedKey;
}

// Where Show recovery phrase's new phrase is shown when it comes. The server
// ended the old phrase as it made this one, so nobody else has it, and a
// sign-out in between leaves it as the only way back in: it is shown on the
// sign-in page too. It isn't shown once another network has signed in, whose
// person would take it for their own and could read another account's: not while
// that one is signed in, nor on the sign-in page after its own sign-out or a
// sign-in of it that failed. So `lastNetworkId` is the network that signed in
// last (SdkHost::LastSignInNetworkId), "" for one whose token doesn't say.
inline bool ShowsNewPhrase(std::string_view askedNetworkId, std::string_view lastNetworkId) {
  return lastNetworkId == askedNetworkId;
}

// After Show recovery phrase's regenerate failed with `kind`: whether the
// account is read again before Show recovery phrase is offered again. An
// unknown outcome may have made a new phrase that was never shown, so the
// account is read first (the shared catalog's
// seedphrase_regenerate_outcome_unknown flow); nothing else changed it.
constexpr bool RereadBeforeOfferingAgain(std::string_view kind) {
  return apierror::MayHaveTakenEffect(kind);
}

// Whether Finish signing in, for a kept sign-in whose account is new
// (`newAccount`: the saved record's token), goes on to the onboarding flow
// once it signs in, as the sign-up it finishes would have. An existing
// account's kept sign-in (a sign-in whose client step failed) never does.
constexpr bool OnboardsAfterFinish(bool newAccount) { return newAccount; }

// Whether a verify that answered a network saves its token as a new
// account's sign-in: a verify after a sign-up (`newAccount`) does; one of an
// existing unverified account does not, as it is no new account and its
// password signs it in again.
constexpr bool SavesOnVerify(bool newAccount) { return newAccount; }

}  // namespace urnw::newaccount
