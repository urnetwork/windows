// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/ProgramNotices.h"

#include <algorithm>
#include <chrono>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::bot {

using pages::Loc;
using winrt::Microsoft::UI::Dispatching::DispatcherQueue;

namespace {

// how long one has the screen before the next
constexpr std::chrono::seconds kRest{8};

// reasons that the sdk of the first notices has no names for
constexpr std::string_view kScheduleFailed = "schedule_failed";
constexpr std::string_view kSchedulePaused = "schedule_paused";

kit::hstring EndWords(const std::string& reason) {
  if (reason == urnet::SidecarProgramNoticeDone) return Loc("program_status_completed");
  if (reason == urnet::SidecarProgramNoticeStopped) return Loc("program_status_stopped");
  if (reason == kScheduleFailed) return Loc("programs_schedule_notice_failed");
  if (reason == kSchedulePaused) return Loc("programs_schedule_notice_paused");
  return Loc("program_status_failed");
}

}  // namespace

ProgramNotices::ProgramNotices(SidecarHost& host, Callbacks callbacks)
    : host_(host),
      callbacks_(std::move(callbacks)),
      holder_(host.MakeLoops(), [this](const std::shared_ptr<const Snapshot>& snapshot) { Take(snapshot.get()); }) {
  rest_ = DispatcherQueue::GetForCurrentThread().CreateTimer();
  rest_.Interval(kRest);
  rest_.IsRepeating(false);
  rest_.Tick([this](const auto&, const auto&) {
    line_.Rested();
    TellNext();
  });
}

ProgramNotices::~ProgramNotices() { rest_.Stop(); }

void ProgramNotices::OnHost() {
  const std::shared_ptr<const Attached> attached = host_.attached();
  const std::optional<uint64_t> generation = attached ? std::optional(host_.generation()) : std::nullopt;
  if (generation == openedFor_) return;
  openedFor_ = generation;
  // another member's are not told, and what the last one was told is over
  Take(nullptr);
  if (!attached) {
    holder_.Close();
    return;
  }
  holder_.Open([attached] { return attached->sidecar.openProgramNoticesViewController(*attached->api); });
}

void ProgramNotices::Take(const Snapshot* snapshot) {
  now_ = snapshot ? *snapshot : Snapshot{};
  std::vector<std::string> keys;
  for (const auto& notice : ValuesOf(now_.notices)) keys.push_back(notice.key);
  line_.Take(std::move(keys));
  TellNext();
}

void ProgramNotices::TellNext() {
  const std::string key = line_.Next();
  if (key.empty()) return;
  const auto told = [this](const std::string& each) {
    holder_.Act([each](const Controller& controller) { controller.told(each); });
  };
  if (!callbacks_.isPermitted()) {
    // with the app's notifications off there is nothing to wait for
    for (const auto& notice : ValuesOf(now_.notices)) told(notice.key);
    return;
  }
  const auto& notices = ValuesOf(now_.notices);
  const auto next = std::ranges::find(notices, key, &urnet::SidecarProgramNotice::key);
  if (next == notices.end()) return;
  const kit::hstring name = locked_ || next->name.empty() ? Loc("bot_programs_title") : NameText(next->name);
  const bool shown = callbacks_.show(std::wstring(name), std::wstring(EndWords(next->reason)), next->program_id);
  line_.Asked(key, shown);
  rest_.Start();
  if (shown) told(key);
}

}  // namespace urnw::sidecar::bot
