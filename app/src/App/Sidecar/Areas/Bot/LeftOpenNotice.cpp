// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/LeftOpenNotice.h"

#include <chrono>
#include <memory>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::bot {

using pages::Loc;
using winrt::Microsoft::UI::Dispatching::DispatcherQueue;

namespace {

// how long before one that Windows refused is asked for again
constexpr std::chrono::seconds kRest{8};

}  // namespace

kit::hstring LeftOpenNoticeWords(const urnet::SidecarLeftOpenNotice& notice) {
  return FactsLine({0 < notice.new_count ? SayCount("bot_thr_weekly_new", notice.new_count) : kit::hstring{},
                    0 < notice.waiting_count ? SayCount("bot_thr_weekly_waiting", notice.waiting_count)
                                             : kit::hstring{}});
}

LeftOpenNotice::LeftOpenNotice(SidecarHost& host, Callbacks callbacks)
    : host_(host),
      callbacks_(std::move(callbacks)),
      holder_(host.MakeLoops(), [this](const std::shared_ptr<const Snapshot>& snapshot) { Take(snapshot.get()); }) {
  rest_ = DispatcherQueue::GetForCurrentThread().CreateTimer();
  rest_.Interval(kRest);
  rest_.IsRepeating(false);
  rest_.Tick([this](const auto&, const auto&) {
    line_.Rested();
    Tell();
  });
}

LeftOpenNotice::~LeftOpenNotice() { rest_.Stop(); }

void LeftOpenNotice::OnHost() {
  const std::shared_ptr<const Attached> attached = host_.attached();
  const std::optional<uint64_t> generation = attached ? std::optional(host_.generation()) : std::nullopt;
  if (generation == openedFor_) return;
  openedFor_ = generation;
  // another member's is not told
  Take(nullptr);
  if (!attached) {
    holder_.Close();
    return;
  }
  holder_.Open([attached] { return attached->sidecar.openLeftOpenNoticeViewController(*attached->api); });
}

void LeftOpenNotice::Take(const Snapshot* snapshot) {
  notice_ = snapshot ? snapshot->notice : std::nullopt;
  std::vector<std::string> keys;
  if (notice_) keys.push_back(notice_->key);
  line_.Take(std::move(keys));
  Tell();
}

void LeftOpenNotice::Tell() {
  if (!notice_) return;
  // with the app's notifications off it stays for the Bot's row
  const bool asked = TellNext(
      line_, callbacks_.isPermitted(),
      [this](const std::string&) {
        return callbacks_.show(std::wstring(Loc("agent_prefs_digest")), std::wstring(LeftOpenNoticeWords(*notice_)));
      },
      [this](const std::string& key) { holder_.Act([key](const Controller& controller) { controller.told(key); }); });
  if (asked) rest_.Start();
}

}  // namespace urnw::sidecar::bot
