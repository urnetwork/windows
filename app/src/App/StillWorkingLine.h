// "Still working…" beside a keyed call's busy control, once the call has run
// KeyedCallProgressSettings' while (owner decision 8: the sdk retries a keyed
// call for up to a minute and its deadline is the only cut-off; the app puts
// no timer of its own on the call, and says "Still working…" after about
// 10 s). The sign-up steps draw theirs from their page's tick
// (LoginPage::RenderSignUpProgress); every other screen that starts a keyed
// call keeps one of these.
//
// The screen places the line (Line(): the markup's, or one built here), calls
// Start() as its call starts and Stop() on the call's answer or as its sheet
// closes; a sheet that goes when its dialog closes stops it by going. The
// line shows only while a call runs and once apierror::ShowStillWorking says
// it has run the while. Nothing here ends, repeats or cancels a call, or
// knows one: its one timer only draws the line.
//
// The timer's tick holds the line's state weakly, and the owner's going stops
// the timer, so a tick never reaches a screen that is gone. UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <utility>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "ApiErrorKind.h"
#include "Localization.h"
#include "UrColors.h"

namespace urnw {

// One screen's line, for the keyed calls it starts one at a time.
class StillWorkingLine {
 public:
  // A line of its own, built by the first Line(), for a sheet built in code.
  StillWorkingLine() : StillWorkingLine(winrt::Microsoft::UI::Xaml::Controls::TextBlock{nullptr}) {}

  // The markup's `line`, collapsed until it shows; nullptr for one of its own.
  explicit StillWorkingLine(winrt::Microsoft::UI::Xaml::Controls::TextBlock line,
                            apierror::KeyedCallProgressSettings settings =
                                apierror::DefaultKeyedCallProgressSettings())
      : state_(std::make_shared<State>()) {
    state_->line = std::move(line);
    state_->settings = settings;
  }

  // the owner is going: no tick after it
  ~StillWorkingLine() {
    if (state_->timer) state_->timer.Stop();
  }

  StillWorkingLine(StillWorkingLine const&) = delete;
  StillWorkingLine& operator=(StillWorkingLine const&) = delete;

  // The line, for the screen to place under or beside its busy control: the
  // markup's, or, on the first call, a muted 12pt one that wraps, collapsed
  // until it shows.
  winrt::Microsoft::UI::Xaml::Controls::TextBlock Line() {
    if (!state_->line) {
      winrt::Microsoft::UI::Xaml::Controls::TextBlock line;
      line.FontSize(12);
      line.TextWrapping(winrt::Microsoft::UI::Xaml::TextWrapping::Wrap);
      line.Foreground(colors::MutedBrush());
      line.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
      state_->line = line;
    }
    return state_->line;
  }

  // The keyed call starts: the line shows once it has run the while. A call
  // already running keeps its start.
  void Start() {
    if (state_->startedAt) return;
    state_->startedAt = std::chrono::steady_clock::now();
    Draw(state_);
  }

  // The call answered, or its sheet is closing: the line goes, and so does the
  // timer. Nothing runs, nothing shows.
  void Stop() {
    state_->startedAt.reset();
    if (state_->timer) state_->timer.Stop();
    Show(*state_, false);
  }

 private:
  // What the timer's tick reaches, through a weak hold.
  struct State {
    winrt::Microsoft::UI::Xaml::Controls::TextBlock line{nullptr};
    winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer timer{nullptr};
    apierror::KeyedCallProgressSettings settings = apierror::DefaultKeyedCallProgressSettings();
    // when the running call started; none while no call runs
    std::optional<std::chrono::steady_clock::time_point> startedAt;
  };

  // The line, once the running call has run the while; until then the timer
  // waits out the rest of it, again if it ticks a little early.
  static void Draw(std::shared_ptr<State> const& state) {
    if (!state->startedAt || !state->line) return;
    const auto now = std::chrono::steady_clock::now();
    if (apierror::ShowStillWorking(true, *state->startedAt, now, state->settings)) {
      Show(*state, true);
      return;
    }
    if (!state->timer) {
      state->timer = state->line.DispatcherQueue().CreateTimer();
      state->timer.IsRepeating(false);
      state->timer.Tick([weak = std::weak_ptr<State>(state)](auto const&, auto const&) {
        if (auto locked = weak.lock()) Draw(locked);
      });
    }
    const auto due =
        *state->startedAt + std::chrono::milliseconds(state->settings.stillWorkingAfterMillis);
    state->timer.Interval(std::chrono::ceil<std::chrono::milliseconds>(due - now));
    state->timer.Start();
  }

  // "Still working…", or nothing and no room taken
  static void Show(State& state, bool shown) {
    if (!state.line) return;
    state.line.Text(shown ? winrt::hstring{Localized(apierror::kStillWorkingKey)}
                          : winrt::hstring{});
    state.line.Visibility(shown ? winrt::Microsoft::UI::Xaml::Visibility::Visible
                                : winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
  }

  std::shared_ptr<State> state_;
};

}  // namespace urnw
