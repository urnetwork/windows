// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Burner/BrowserAsk.h"

#include <chrono>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Settings/ApprovalWords.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::burner {

using pages::Loc;
using winrt::Microsoft::UI::Dispatching::DispatcherQueue;

namespace {

constexpr std::chrono::milliseconds kTryAgainAfter{1'000};

}  // namespace

BrowserAsk::BrowserAsk(kit::FrameworkElement over, ScreenContext context, std::shared_ptr<BrowserWatch> watch)
    : over_(std::move(over)), context_(std::move(context)), watch_(std::move(watch)) {
  context_.show = [this, show = context_.show](const winrt::Microsoft::UI::Xaml::Controls::ContentDialog& dialog) {
    refused_ = !show(dialog);
    return !refused_;
  };
  retry_ = DispatcherQueue::GetForCurrentThread().CreateTimer();
  retry_.Interval(kTryAgainAfter);
  retry_.IsRepeating(false);
  retry_.Tick([this](const auto&, const auto&) { Draw(); });
  listening_ = watch_->Listen([this] { Draw(); });
  Draw();
}

BrowserAsk::~BrowserAsk() { retry_.Stop(); }

void BrowserAsk::Draw() {
  const urnet::SidecarBrowser* browser = watch_->waiting();
  const std::string id = browser ? browser->id : std::string{};
  if (std::exchange(asked_, id) != id) {
    // the last one goes without an answer
    retry_.Stop();
    slot_.Close();
  }
  if (!browser) return;
  const std::wstring code = InSentence(browser->code);
  const bool working = IsRunning(browser->task);
  SheetParts sheet{.title = BrowserAskTitle(*browser)};
  sheet.items.push_back({.key = "code", .part = kit::Words{NameText(browser->code), kit::WordsUse::Figure}});
  sheet.items.push_back({.key = "body", .part = kit::Words{Say("browsers_ask_body", code)}});
  if (browser->task) {
    const bool unlock =
        urnet::sidecarUnlockKindOf(browser->task->error_id) != urnet::SidecarUnlockKindNone;
    AddSaid(sheet.foot, "refused",
            unlock ? settings::NotUnlocked(browser->task->error_id) : ChangeTaskText(browser->task), kit::Tone::Caution);
  }
  sheet.action = {.label = Loc("browsers_allow"),
                  .run = [this, id] { watch_->Allow(id); },
                  .enabled = browser->can_act && !working,
                  .busy = working && browser->act == urnet::SidecarBrowserActAllow,
                  .plain = true,
                  .agrees = true};
  sheet.asked = id + "\n" + browser->name + "\n" + browser->code;
  sheet.leave = Loc("go_app_dont_allow");
  sheet.canLeave = !working;
  slot_.Show(over_, context_, std::move(sheet), [this] { Left(); });
}

void BrowserAsk::Left() {
  if (std::exchange(refused_, false)) {
    retry_.Start();
  } else if (!asked_.empty()) {
    watch_->Refuse(asked_);
  }
}

}  // namespace urnw::sidecar::burner
