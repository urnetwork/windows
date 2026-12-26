// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/Unlock.h"

#include <chrono>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Core/StateWords.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar {

namespace xaml = winrt::Microsoft::UI::Xaml;
using pages::Loc;

UnlockAsk::UnlockAsk(std::function<void(settings::SecretPtr pass)> unlock, std::function<void()> changed)
    : unlock_(std::move(unlock)),
      changed_(std::move(changed)),
      pass_({.changed = changed_, .entered = [this] { Unlock(); }}) {}

UnlockAsk::~UnlockAsk() {
  if (timer_) timer_.Stop();
}

void UnlockAsk::WaitUntil(int64_t atMillis) {
  if (timer_) timer_.Stop();
  timer_ = nullptr;
  wait_ = {};
  const auto left = std::chrono::milliseconds(atMillis) - std::chrono::duration_cast<std::chrono::milliseconds>(
                                                              std::chrono::system_clock::now().time_since_epoch());
  if (atMillis <= 0 || left.count() <= 0) return;
  wait_ = Say("recovery_code_too_many", InSentence(bot::ClockText(atMillis)));
  timer_ = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
  timer_.IsRepeating(false);
  timer_.Interval(left);
  // it is stopped before this goes
  timer_.Tick([this](const auto&, const auto&) { changed_(); });
  timer_.Start();
}

bool UnlockAsk::CanUnlock() const { return !busy_ && wait_.empty() && (!passNeeded_ || !pass_.empty()); }

void UnlockAsk::Unlock() {
  if (CanUnlock()) unlock_(passNeeded_ ? pass_.Take() : nullptr);
}

void UnlockAsk::Add(std::vector<kit::Item>& items, const DesktopDaemon::View& daemon) {
  passNeeded_ = daemon.passNeeded;
  busy_ = !daemon.busyId.empty();
  WaitUntil(daemon.retryAtMillis);
  const char* errorKey = DaemonActionErrorKey(daemon.actionErrorId, daemon.inApp);
  // the wait is over: the next one may be tried
  const bool waited = 0 < daemon.retryAtMillis && wait_.empty();
  const kit::hstring error = !wait_.empty() ? wait_ : errorKey && !waited ? Loc(errorKey) : kit::hstring{};
  if (passNeeded_) {
    items.push_back(pass_.Of("unlock-pass", Loc("ur_unlock_pass"), error, kit::Tone::Danger, !busy_ && wait_.empty()));
  }
  items.push_back({.key = "unlock",
                   .part = kit::Actions{.actions = {{.label = Loc("ur_unlock"),
                                                     .run = [this] { Unlock(); },
                                                     .enabled = CanUnlock(),
                                                     .busy = busy_}},
                                        .primary = true}});
  if (!passNeeded_) AddSaid(items, "unlock-error", error, kit::Tone::Danger);
}

UnlockBar::UnlockBar(std::function<void(settings::SecretPtr pass)> unlock)
    : unlock_(std::move(unlock)), column_(kit::Column::MakeHead()) {
  constexpr double kEdge = 16;
  root_.Style(kit::StyleOf(L"KitPageStyle"));
  root_.Padding(xaml::ThicknessHelper::FromUniformLength(kEdge));
  root_.Children().Append(column_->root());
  root_.Visibility(xaml::Visibility::Collapsed);
}

void UnlockBar::Show(const DesktopDaemon::View& daemon, bool inSight) {
  // without a sidecar the page itself says it
  const bool locked = daemon.sidecar && daemon.actionId == kUnlock;
  root_.Visibility(locked && inSight ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
  if (locked) {
    daemon_ = daemon;
    if (!ask_) ask_ = std::make_shared<UnlockAsk>(unlock_, [this] { Draw(); });
    Draw();
  } else if (ask_) {
    column_->Show({});
    daemon_ = {};
    // the press that opened the keys may still be in its handler
    root_.DispatcherQueue().TryEnqueue([closed = std::exchange(ask_, nullptr)] {});
  }
}

void UnlockBar::Draw() {
  if (!ask_) return;
  std::vector<kit::Item> items;
  items.push_back({.key = "title", .part = kit::SectionTitle{.text = Loc("ur_unlock_title")}});
  // said aloud as it comes
  AddSaid(items, "why",
          Loc(daemon_.busyId == urnet::SidecarDaemonActionUnlockDialog ? "ur_unlock_dialog" : "ur_unlock_idle"),
          kit::Tone::Neutral);
  ask_->Add(items, daemon_);
  column_->Show(std::move(items));
}

}  // namespace urnw::sidecar
