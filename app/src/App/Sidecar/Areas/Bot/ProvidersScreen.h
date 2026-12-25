// The companies that serve the network's models (DESIGN-UI.md T60): which are in use,
// paused or stopped, and for each its calls that went past a budget and what is decided
// of it.
//
// The route "T60": "" for the list, or a company's key.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Areas.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

void AddProviders(Areas& areas);

using ProviderAct = std::function<void(std::function<void(const urnet::SidecarModelProvidersViewController&)> act)>;

// What the compute balance's page (T7) shows of them: a card for each that waits for an
// answer, a row for one that charged past a budget since its last, and a row to them all.
class ProviderCards {
 public:
  ProviderCards(kit::FrameworkElement over, const ScreenContext& context, ProviderAct act);

  // Null for none.
  void Draw(const urnet::SidecarModelProvidersSnapshot* snapshot);
  void Add(std::vector<kit::Item>& items) const;

 private:
  const kit::FrameworkElement over_;
  const ScreenContext context_;
  const ProviderAct act_;
  std::optional<urnet::SidecarModelProvidersSnapshot> shown_;
  // last, so it closes while what it draws still stands
  OneSheet review_;
};

// The title and the text of Windows' notification for one of the sdk's notices.
std::pair<kit::hstring, kit::hstring> ProviderNoticeWords(const urnet::SidecarModelProviderNotice& notice);

// For a preview.
urnet::SidecarModelProvidersSnapshot SampleProviders();

}  // namespace urnw::sidecar::bot
