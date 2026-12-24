// Edit inbox (B9): what the person calls an inbox of theirs, whether All inboxes takes
// its mail, and Delete address, which the sheet asks about first. The screen under it
// holds the controller.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <vector>

#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::burner {

using InboxEdit = urnet::SidecarMailInboxEditViewController;
using InboxEditSnapshot = urnet::SidecarMailInboxEditSnapshot;

class InboxEditSheet {
 public:
  struct Acts {
    std::function<void(std::function<void(const InboxEdit&)>)> act;
    // It went, and whether the inbox did too. Nothing is drawn until Open.
    std::function<void(bool deleted)> closed;
  };
  InboxEditSheet(const kit::FrameworkElement& over, const ScreenContext& context, Acts acts)
      : over_(over), context_(context), acts_(std::move(acts)) {}

  void Open();
  // Null where there is no controller to be had.
  void Draw(const InboxEditSnapshot* snapshot);

 private:
  enum class Shows { None, Fields, Question };

  void Redraw();
  void DrawFields();
  void DrawQuestion();
  void End(bool deleted);

  const kit::FrameworkElement over_;
  const ScreenContext context_;
  const Acts acts_;
  InboxEditSnapshot held_;
  // asked for, and asking whether to delete
  bool open_ = false;
  bool asks_ = false;
  Shows shows_ = Shows::None;
  SheetSlot sheet_;
};

}  // namespace urnw::sidecar::burner
