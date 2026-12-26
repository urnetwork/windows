// Pay as you go, over T7 (DESIGN-COMPUTE 48.9): credit that is added by itself when the
// balance runs low, and billed to the card. The page, the form that turns it on or changes
// its limits, and the question that turns it off. All of it is the plans' controller's
// (Shell/Plans.h), which says what this build and this member may do; the page keeps
// nothing of it.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Core/PaygoLook.h"
#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Plans.h"

namespace urnw::sidecar::compute {

// How pay as you go stands, in T7's row and on its page; what is wrong with it in the
// danger's color. "" for a state without words.
struct PaygoSays {
  kit::hstring words;
  kit::Tone tone = kit::Tone::Neutral;
};
PaygoSays PaygoStateSays(PaygoState state, int64_t blockNanoUsd, int64_t addedNanoUsd, int64_t capNanoUsd);

class PaygoPage {
 public:
  using Paygo = urnet::SidecarComputePaygo;

  PaygoPage(kit::FrameworkElement over, const ScreenContext& context) : over_(std::move(over)), context_(context) {}

  // Null while it isn't open.
  const Paygo* shown() const;
  // The page from top to bottom.
  std::vector<kit::Item> Items();
  // The form or the question over it, for as long as the controller has one.
  void DrawAsk();

 private:
  using Ask = urnet::SidecarComputePaygoAsk;

  void Open(const char* kind);
  SheetParts AskSheet();
  void AddForm(SheetParts& sheet, const PaygoAskLook& look, const Paygo& paygo);

  const kit::FrameworkElement over_;
  const ScreenContext context_;
  // last, so it closes while what it draws still stands
  bot::OneSheet ask_{[this](const std::string&) { return AskSheet(); },
                     [this](const std::string&) {
                       context_.plans->Act([](const Plans::Controller& c) { c.askPaygo(""); });
                     }};
};

}  // namespace urnw::sidecar::compute
