// Signing in through a Team's own identity provider, as the sign-in screen has it: what
// each of the sdk's states shows, when the browser opens, and which of the person's own
// sign-ins is given to the Team's to be linked. Pure, with no WinRT or sdk header, so
// tools/team-sign-in-tests.cpp runs it on any host; TeamSignIn.cpp holds the names below to
// the sdk's as it compiles.
//
// It stands beside the person's own ways to sign in and never in their place: an address
// whose Team has no provider leaves the screen as it was.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace urnw::teamsignin {

// A Team that takes its provider's sign-in alone refuses every other one with this code
// (sdk TeamSsoRequiredErrorCode). SdkHost hands the screens the token in the place of the
// server's words. Never shown.
inline constexpr const char* kErrorCodeRequired = "team_sso_required";
inline constexpr const char* kRequired = "team-sign-in:required";
// The person's own sign-in, given to be linked, was none any more.
inline constexpr const char* kOwnEnded = "team-sign-in:own-ended";

inline bool Required(const std::optional<std::string>& code) { return code && *code == kErrorCodeRequired; }

// The store key for a token, or nullptr for any other error.
inline const char* TokenKey(std::string_view error) {
  if (error == kRequired) return "team_sso_required";
  if (error == kOwnEnded) return "team_sso_error_own_sign_in";
  return nullptr;
}

// The sdk's TeamLogin* states.
inline constexpr std::string_view kOffered = "offered";
inline constexpr std::string_view kOpening = "opening";
inline constexpr std::string_view kBrowser = "browser";
inline constexpr std::string_view kFinishing = "finishing";
inline constexpr std::string_view kLink = "link";
inline constexpr std::string_view kLinking = "linking";
inline constexpr std::string_view kPending = "pending";
inline constexpr std::string_view kDone = "done";
inline constexpr std::string_view kFailed = "failed";
// TeamLoginErrorOwnSignIn
inline constexpr std::string_view kOwnSignIn = "own_sign_in";

// The words for a TeamLoginError* value, nullptr where there is nothing to say.
inline const char* ErrorKey(std::string_view id) {
  if (id.empty() || id == "cancelled") return nullptr;
  if (id == "provider_unavailable" || id == "unreachable") return "team_sso_unavailable";
  if (id == "not_verified") return "team_sso_error_not_verified";
  if (id == "provider_gone") return "team_sso_error_provider_gone";
  if (id == "expired") return "team_sso_error_expired";
  if (id == kOwnSignIn) return "team_sso_error_own_sign_in";
  if (id == "other_account") return "team_sso_error_other_account";
  if (id == "other_address") return "team_sso_error_other_address";
  if (id == "no_access") return "team_sso_error_no_access";
  if (id == "busy") return "team_sso_error_busy";
  // the account's cap of active sessions, as every sign-in says it
  if (id == "session_limit_reached") return "sessions_limit_reached_sign_in";
  return "something_went_wrong";
}

enum class Shows {
  Nothing,
  // the button, and after a failure why
  Offer,
  // the button, busy
  Busy,
  // the provider's page is in the browser
  Browser,
  // the person signs in to their own account once, or makes one
  Link,
  // an admin of the Team lets them in first
  Waiting,
};

struct View {
  Shows shows = Shows::Nothing;
  // the address it was looked up for
  std::string email;
  // written by a person
  std::string team;
  // the store key of what went wrong, nullptr for nothing
  const char* errorKey = nullptr;
  // the browser didn't open
  bool notOpened = false;
  // The person's own sign-in, made here for the link, waits: for the link, and then for
  // them to read what came of it.
  bool ownWaits = false;
};

// UI thread only.
class Flow {
 public:
  struct Now {
    std::string state;
    std::string error;
    std::string email;
    std::string team;
    int64_t openId = 0;
  };
  // What a new snapshot asks of the app.
  struct Does {
    // open the page in the system's browser
    bool browse = false;
    // sign in with the Team's credential, which the sdk gives once
    bool take = false;
    // the person's own sign-in that waits is none any more
    bool dropOwn = false;
  };

  Does Hear(const Now& now) {
    const bool changed = now.state != now_.state;
    if (changed || now.error != now_.error) told_ = false;
    now_ = now;
    Does does;
    // once for each: a restored attempt's page is open already, and has none
    if (now.state == kBrowser && opened_ < now.openId) {
      opened_ = now.openId;
      notOpened_ = false;
      does.browse = true;
    }
    if (now.state != kBrowser) notOpened_ = false;
    does.take = changed && now.state == kDone;
    does.dropOwn = ownWaits_ && now.state == kFailed && now.error == kOwnSignIn;
    // the sign-in that ends there says why itself
    if (does.dropOwn) told_ = true;
    return does;
  }
  // Whether a sign-in of the person's own that they make on this screen is linked first.
  // One that came from outside, as by a code or a link, never is.
  bool TakesOwn() const { return !ownWaits_ && (now_.state == kLink || (now_.state == kFailed && now_.error == kOwnSignIn)); }
  // There the link is tried again from the browser on; in the state link it goes on by itself.
  bool OpensForOwn() const { return now_.state == kFailed; }
  void SetOwnWaits(bool waits) { ownWaits_ = waits; }
  bool ownWaits() const { return ownWaits_; }
  void SetNotOpened() { notOpened_ = now_.state == kBrowser; }
  // Another controller: its pages are counted from the start.
  void Reset() { *this = {}; }

  View view() const {
    View view{.email = now_.email, .team = now_.team, .notOpened = notOpened_, .ownWaits = ownWaits_};
    if (now_.state == kOffered) view.shows = Shows::Offer;
    if (now_.state == kOpening || now_.state == kFinishing || now_.state == kLinking || now_.state == kDone) {
      view.shows = Shows::Busy;
    }
    if (now_.state == kBrowser) view.shows = Shows::Browser;
    if (now_.state == kLink) view.shows = ownWaits_ ? Shows::Busy : Shows::Link;
    if (now_.state == kPending) view.shows = Shows::Waiting;
    if (now_.state == kFailed) {
      view.shows = Shows::Offer;
      view.errorKey = told_ ? nullptr : ErrorKey(now_.error);
    }
    return view;
  }

 private:
  Now now_;
  int64_t opened_ = 0;
  bool notOpened_ = false;
  bool ownWaits_ = false;
  bool told_ = false;
};

}  // namespace urnw::teamsignin
