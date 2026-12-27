// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Burner/BrowserWatch.h"

#include <utility>

#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::burner {

kit::hstring BrowserAskTitle(const urnet::SidecarBrowser& browser) {
  return Say("browsers_ask_title", InSentence(browser.name));
}

BrowserWatch::BrowserWatch(SidecarHost& host, Callbacks callbacks)
    : host_(host),
      callbacks_(std::move(callbacks)),
      holder_(host.MakeLoops(), [this](const std::shared_ptr<const Snapshot>& snapshot) { Take(snapshot.get()); }) {}

void BrowserWatch::OnHost() {
  const std::shared_ptr<const Attached> attached = host_.attached();
  const std::optional<uint64_t> generation = attached ? std::optional(host_.generation()) : std::nullopt;
  if (generation == openedFor_) return;
  openedFor_ = generation;
  // another member's browsers are not this one's to answer
  Take(nullptr);
  if (!attached) {
    holder_.Close();
    return;
  }
  holder_.Open([attached] { return attached->sidecar.openBrowsersViewController(*attached->api); });
}

void BrowserWatch::Allow(const std::string& id) {
  holder_.Act([id](const Controller& controller) { controller.allow(id); });
}

void BrowserWatch::Refuse(const std::string& id) {
  holder_.Act([id](const Controller& controller) { controller.refuse(id); });
}

BrowserWatch::Listening BrowserWatch::Listen(std::function<void()> changed) {
  auto listening = std::make_shared<const std::function<void()>>(std::move(changed));
  listeners_.push_back(listening);
  return listening;
}

void BrowserWatch::Take(const Snapshot* snapshot) {
  waiting_.reset();
  if (snapshot && snapshot->waiting && !snapshot->waiting->empty()) waiting_ = snapshot->waiting->front();
  const std::string id = waiting_ ? waiting_->id : std::string{};
  if (id != told_) {
    if (!told_.empty()) callbacks_.withdraw();
    told_.clear();
    if (waiting_ && !callbacks_.inFront()) {
      told_ = id;
      callbacks_.show(std::wstring(BrowserAskTitle(*waiting_)));
    }
  }
  std::erase_if(listeners_, [](const auto& listener) { return listener.expired(); });
  const auto listeners = listeners_;
  for (const auto& listener : listeners) {
    if (const Listening living = listener.lock()) (*living)();
  }
}

}  // namespace urnw::sidecar::burner
