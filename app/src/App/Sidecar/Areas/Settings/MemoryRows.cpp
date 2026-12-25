// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/MemoryRows.h"

#include "PageContext.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::settings {

using pages::Loc;

bool KnowsMemory(const urnet::SidecarMemorySnapshot& snapshot) {
  if (!snapshot.read || snapshot.no_vault) return false;
  return snapshot.read->state == urnet::SidecarReadContent || snapshot.read->state == urnet::SidecarReadEmpty;
}

kit::hstring MemoryProblem(const std::string& reason) {
  if (reason.empty()) return {};
  if (reason == urnet::SidecarMemoryChanged) return Loc("amp_memory_changed");
  if (reason == urnet::SidecarMemoryNotAllowed) return Loc("models_not_allowed");
  if (reason == urnet::SidecarMemoryOffline) return Loc("load_failed");
  if (reason == urnet::SidecarMemoryTextInvalid) return Loc("amp_text_invalid");
  return Loc("connected_apps_unconfirmed");
}

void MemoryRows::Draw(const Snapshot* snapshot) {
  shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
  // what is remembered is its page's to show
  if (shown_) shown_->rows.reset();
  redraw_();
}

void MemoryRows::AddTo(kit::Group& group) {
  if (!shown_ || !shown_->read || shown_->read->state == urnet::SidecarReadLoading) return;
  const kit::hstring title = Loc("amp_memory");
  const kit::hstring line = Loc("amp_memory_line");
  if (!KnowsMemory(*shown_)) {
    group.rows.push_back({.key = "memory",
                          .title = title,
                          .whole = true,
                          .supporting = line,
                          .end = kit::End::Go(),
                          .press = open_});
    return;
  }
  const kit::hstring problem = MemoryProblem(shown_->failed_reason);
  const auto change = [this](bool on) {
    if (holder_) holder_->Act([on](const Controller& c) { c.setEnabled(on); });
  };
  group.rows.push_back({.key = "memory-on",
                        .title = title,
                        .whole = true,
                        .supporting = problem.empty() ? line : problem,
                        .end = kit::End::Switch(shown_->enabled, change),
                        .enabled = shown_->can_act});
  group.rows.push_back(
      {.key = "memory", .title = Loc("amp_what_it_remembers"), .end = kit::End::Go(), .press = open_});
}

urnet::SidecarMemorySnapshot SampleMemory() {
  urnet::SidecarMemorySnapshot memory;
  memory.read = SampleRead(urnet::SidecarReadContent);
  memory.enabled = true;
  memory.can_act = true;
  return memory;
}

}  // namespace urnw::sidecar::settings
