// The sdk's kinds of a failed api call, as the app reads them (owner
// 2026-12-14: a call's failure is classified only through the sdk's
// ApiErrorKindFor, never by its text; no new result codes).
//
// urnet::apiErrorKindFor reads the kind from the Go error the C ABI handed
// out, which the bridge keeps for a while only (sdk API-FOR-APPS section 1;
// the windows audit's B-3). So a callback classifies its `err` as it runs, on
// the sdk's thread (ApiErrorKindSdk.h, apierror::FailureOf), and carries the
// kind and the server's wait to the UI thread as an ApiFailure, never the
// text. A string the app builds itself ("no result", "signed out while ...")
// has no kind: it reads as no failure here, and its screen words it as before.
//
// What a screen does with a kind (ReactionFor):
//   - outcome_unknown: the request may or may not have taken effect, and no
//     copy of it still runs. Re-check the state (the sdk's *AndRecheck helpers
//     where there is one); a state that can't tell says "couldn't confirm",
//     never a plain failure that invites a blind retry (owner decision 2).
//   - in_progress: the same, while a first copy may still run. Wait
//     (RetryGate), then re-check; no new attempt at once.
//   - not_sent: refused before anything was sent (no network credential).
//     Nothing ran: "sign in again".
//   - retry_shortly: the server couldn't take it now (503). Nothing ran:
//     "busy", and wait the server's Retry-After.
//   - failed: anything else, the screen's usual line.
//
// Header-only and SDK-free, so the presentation headers and their specs build
// on any host. ApiErrorKindSdk.h, which includes the generated wrapper, holds
// every value here equal to the sdk's at compile time, and
// tests/api_error_kind_test.go fails on a second copy of a kind's literal
// anywhere in the app or its harnesses.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace urnw::apierror {

// urnet::ApiErrorKind*; "" is no failure.
inline constexpr const char* kOutcomeUnknown = "outcome_unknown";
inline constexpr const char* kInProgress = "in_progress";
inline constexpr const char* kNotSent = "not_sent";
inline constexpr const char* kRetryShortly = "retry_shortly";
inline constexpr const char* kFailed = "failed";

// urnet::RecheckOutcome*: what a re-check helper answers. Its unknown outcome
// is the kind's value in the sdk too.
inline constexpr const char* kRecheckDone = "done";
inline constexpr const char* kRecheckNotDone = "not_done";
inline constexpr const char* kRecheckUnknown = kOutcomeUnknown;

// A call's failure as the UI thread gets it: the sdk's kind and the server's
// wait, never the call's text.
struct ApiFailure {
  // ApiErrorKind*, "" for no failure
  std::string kind;
  // the server's Retry-After, in milliseconds; 0 for none
  int64_t retryAfterMillis = 0;

  bool Failed() const { return !kind.empty(); }
};

// What a screen does about a kind.
enum class Reaction {
  None,             // no failure
  Recheck,          // outcome_unknown
  WaitThenRecheck,  // in_progress
  SignInAgain,      // not_sent
  Busy,             // retry_shortly
  Failed,           // failed, and a kind this build does not know
};

constexpr Reaction ReactionFor(std::string_view kind) {
  if (kind.empty()) return Reaction::None;
  if (kind == kOutcomeUnknown) return Reaction::Recheck;
  if (kind == kInProgress) return Reaction::WaitThenRecheck;
  if (kind == kNotSent) return Reaction::SignInAgain;
  if (kind == kRetryShortly) return Reaction::Busy;
  return Reaction::Failed;
}

// The request may have taken effect: say "couldn't confirm", never "failed".
constexpr bool MayHaveTakenEffect(std::string_view kind) {
  return kind == kOutcomeUnknown || kind == kInProgress;
}

// The lines every screen shares for a failure that ran nothing.
inline constexpr const char* kBusyKey = "api_error_busy";
inline constexpr const char* kSignInAgainKey = "api_error_sign_in_again";
// The line under a keyed call that runs long (KeyedCallProgress).
inline constexpr const char* kStillWorkingKey = "still_working";

// The shared line for a kind that ran nothing (busy, sign in again), else
// nullptr: the screen's own line.
constexpr const char* SharedKeyFor(std::string_view kind) {
  switch (ReactionFor(kind)) {
    case Reaction::Busy: return kBusyKey;
    case Reaction::SignInAgain: return kSignInAgainKey;
    default: return nullptr;
  }
}

struct RetryGateSettings {
  // How long a new attempt waits after in_progress, in milliseconds: the
  // first copy may still run, and a new attempt now would only meet it. Five
  // seconds, long enough for the server's hold of a key's first copy to
  // answer, short enough not to look stuck. Non-positive: no wait.
  int64_t inProgressWaitMillis = 0;
  // The least wait after retry_shortly, in milliseconds; the server's
  // Retry-After when it is longer. One second, what the server sends.
  // Non-positive: the server's wait alone.
  int64_t retryShortlyFloorMillis = 0;
};

inline RetryGateSettings DefaultRetryGateSettings() {
  return RetryGateSettings{.inProgressWaitMillis = 5000, .retryShortlyFloorMillis = 1000};
}

// Holds a screen's new attempt after a failure whose first copy may still run
// (in_progress) or that the server asked to wait out (retry_shortly). Any
// other failure, or none, opens it. The clock is passed in so a spec can step
// it; the app passes steady_clock::now(). UI thread only.
class RetryGate {
 public:
  using Clock = std::chrono::steady_clock;

  explicit RetryGate(RetryGateSettings settings = DefaultRetryGateSettings())
      : settings_(settings) {}

  void Note(const ApiFailure& failure, Clock::time_point now) {
    int64_t waitMillis = 0;
    if (failure.kind == kInProgress) {
      waitMillis = settings_.inProgressWaitMillis;
      if (failure.retryAfterMillis > waitMillis) waitMillis = failure.retryAfterMillis;
    } else if (failure.kind == kRetryShortly) {
      waitMillis = settings_.retryShortlyFloorMillis;
      if (failure.retryAfterMillis > waitMillis) waitMillis = failure.retryAfterMillis;
    }
    if (waitMillis > 0) {
      openAt_ = now + std::chrono::milliseconds(waitMillis);
    } else {
      openAt_.reset();
    }
  }

  void Clear() { openAt_.reset(); }

  int64_t RemainingMillis(Clock::time_point now) const {
    if (!openAt_ || *openAt_ <= now) return 0;
    return std::chrono::duration_cast<std::chrono::milliseconds>(*openAt_ - now).count();
  }

  bool IsOpen(Clock::time_point now) const { return RemainingMillis(now) == 0; }

 private:
  RetryGateSettings settings_;
  std::optional<Clock::time_point> openAt_;
};

struct KeyedCallProgressSettings {
  // How long a keyed call runs before its screen adds "Still working…", in
  // milliseconds. The sdk's keyed operation lasts up to a minute (sdk
  // API-FOR-APPS section 4), and the app puts no timer of its own on it
  // (owner decision 8: the sdk's deadline is the only cut-off, with "Still
  // working…" after about 10 s). Non-positive: at once.
  int64_t stillWorkingAfterMillis = 0;
};

inline KeyedCallProgressSettings DefaultKeyedCallProgressSettings() {
  return KeyedCallProgressSettings{.stillWorkingAfterMillis = 10000};
}

// Whether a keyed call that started at `startedAt` and still runs says
// "Still working…" at `now`.
inline bool ShowStillWorking(bool running, std::chrono::steady_clock::time_point startedAt,
                             std::chrono::steady_clock::time_point now,
                             KeyedCallProgressSettings const& settings) {
  if (!running) return false;
  const int64_t elapsed =
      std::chrono::duration_cast<std::chrono::milliseconds>(now - startedAt).count();
  return elapsed >= settings.stillWorkingAfterMillis;
}

}  // namespace urnw::apierror
