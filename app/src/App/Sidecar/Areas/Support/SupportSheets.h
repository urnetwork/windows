// What Support's sheets hold: its notice (S3), what to add to a message (S2) with the
// support bundle whole, what the person's agents may do, the erasure of the person's
// own record of an item they deleted, and the question before what looks like a secret
// goes. Each draws a snapshot, and the screen shows one of them at a time (SheetSlot).
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Sidecar/Areas/Support/SupportLogText.h"
#include "Sidecar/Areas/Support/SupportWords.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::support {

using Snapshot = urnet::SidecarSupportSnapshot;
using Controller = urnet::SidecarSupportViewController;
// Asks something of the controller, on its worker.
using Asks = std::function<void(std::function<void(const Controller&)>)>;

// The notice whole: who reads what is sent, what could be exposed and what stays
// private, in the policy's own words and their language. Until the person has said
// they understand it, it asks; later it only shows.
SheetParts NoticeSheet(const Snapshot& snapshot, const Asks& ask);

// What the sheet of attachments shows in the place of its list.
struct AttachView {
  // pictures are being copied in
  bool picking = false;
  // one of the last couldn't be
  bool pickFailed = false;
  // the picture shown whole, by its key; "" for none
  std::string picture;
  std::function<void()> pick;
  std::function<void(const std::string& key)> showPicture;
};
// This computer's logs, exactly as they would go: read before they are added. Each opening
// has a `number` of its own, since the text of an earlier one is over.
SheetParts DeviceLogsSheet(const urnet::SidecarSupportDeviceLogs& logs, int number, LogPartReader read,
                           const Asks& ask);

// Pictures the person picks, the support bundle and this computer's logs. Each can be seen first, and
// nothing goes unless it is switched on.
SheetParts AttachSheet(const Snapshot& snapshot, const AttachView& view, const Asks& ask);

// What the person's agents may do here, and whether failures are reported by themselves
// (DESIGN-COMPUTE.md 28.6). `automatic` is null until that is known.
SheetParts AgentsSheet(const Snapshot& snapshot, const Asks& ask,
                       const std::optional<urnet::SidecarSupportAutomaticSnapshot>& automatic,
                       std::function<void(bool on)> setAutomatic);

SheetParts ErasureSheet(const urnet::SidecarSupportErasure& erasure, const Asks& ask);

// The scan found what looks like a secret: it names the file and never the words, and
// sends only on the person's yes.
SheetParts SecretSheet(const Snapshot& snapshot, const Asks& ask);

}  // namespace urnw::sidecar::support
