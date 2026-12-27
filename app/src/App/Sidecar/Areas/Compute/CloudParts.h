// What the pages of a machine in the person's own cloud share: what it consists of there,
// what its delete left, the parts of its price, and the wait for AWS's console.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Areas/Compute/CloudWords.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::compute {

// Each thing that the machine has in `cloud`, with what costs money. Nothing without any.
void AddParts(std::vector<kit::Item>& items, const std::vector<urnet::SidecarCloudPart>& parts,
              const std::string& cloud);
// What a delete left in `cloud`, and whether the network still counts on the machine. It is
// part of the page, never a toast: one of them may go on costing money.
void AddLeft(std::vector<kit::Item>& items, const std::vector<urnet::SidecarCloudPart>& left,
             bool isIndexerLeft, const std::string& cloud);
// What makes up the price, each that costs anything.
void AddPriceParts(std::vector<kit::Item>& items, const urnet::SidecarCloudPrice& price);
// Of which day the cloud's prices are, "" where the sdk doesn't say.
hstring PriceDay(const urnet::SidecarCloudPrice& price, const std::string& cloud);

// AWS's console waits for the person. They come back by its link, which the system hands to
// the app, or the person does here. The link is a secret of a few minutes: it is in this
// field and nowhere else, and gone from it with the wait.
class ConsoleWait {
 public:
  // `taken` gets the link, `redraw` draws the page again, `focus` puts the keyboard into
  // the item of that key.
  ConsoleWait(std::function<void(const std::string& link)> taken, std::function<void()> redraw,
              std::function<void(const std::string& key)> focus);

  // `again` opens the console once more, none where the page can't.
  void AddTo(std::vector<kit::Item>& items, bool canHandIn, const std::string& errorId,
             std::optional<kit::Action> again);
  // Nothing waits any more.
  void End();
  // The field, open.
  void Open();

 private:
  void HandIn();

  const std::function<void(const std::string& link)> taken_;
  const std::function<void()> redraw_;
  const std::function<void(const std::string& key)> focus_;
  bool open_ = false;
  std::string typed_;
};

// For previews.
std::vector<urnet::SidecarCloudPart> SampleParts(const std::string& cloud);
std::vector<urnet::SidecarCloudPart> SampleLeft();

}  // namespace urnw::sidecar::compute
