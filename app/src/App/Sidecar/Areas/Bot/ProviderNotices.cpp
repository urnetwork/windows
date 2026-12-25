// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/ProviderNotices.h"

#include <algorithm>
#include <chrono>
#include <memory>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/ProvidersScreen.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

using winrt::Microsoft::UI::Dispatching::DispatcherQueue;

namespace {

// how long one has the screen before the next
constexpr std::chrono::seconds kRest{8};

}  // namespace

ProviderNotices::ProviderNotices(SidecarHost& host, Callbacks callbacks)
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

ProviderNotices::~ProviderNotices() { rest_.Stop(); }

void ProviderNotices::OnHost() {
  const std::shared_ptr<const Attached> attached = host_.attached();
  const std::optional<uint64_t> generation = attached ? std::optional(host_.generation()) : std::nullopt;
  if (generation == openedFor_) return;
  openedFor_ = generation;
  // another member's are not told
  Take(nullptr);
  if (!attached) {
    holder_.Close();
    return;
  }
  holder_.Open([attached] { return attached->sidecar.openModelProvidersViewController(*attached->api); });
}

void ProviderNotices::SetLocked(bool locked) {
  locked_ = locked;
  TellNext();
}

void ProviderNotices::Take(const Snapshot* snapshot) {
  notices_ = snapshot ? ValuesOf(snapshot->notices) : urnet::SidecarModelProviderNoticeList{};
  std::vector<std::string> keys;
  for (const auto& notice : notices_) keys.push_back(notice.key);
  // answered meanwhile, here or on another device, or another member's
  if (!shown_.empty() && std::ranges::find(keys, shown_) == keys.end()) {
    shown_.clear();
    callbacks_.withdraw();
  }
  line_.Take(std::move(keys));
  TellNext();
}

void ProviderNotices::TellNext() {
  if (locked_ || !callbacks_.isPermitted()) return;
  const std::string key = line_.Next();
  const auto next = std::ranges::find(notices_, key, &urnet::SidecarModelProviderNotice::key);
  if (key.empty() || next == notices_.end()) return;
  const auto [title, text] = ProviderNoticeWords(*next);
  const bool shown = callbacks_.show(std::wstring(title), std::wstring(text), next->provider);
  if (shown) shown_ = key;
  line_.Asked(key, shown);
  rest_.Start();
}

}  // namespace urnw::sidecar::bot
