// A Finish (T36), a Drop (T37) or a Restore before it is made: what it does and what it
// takes away, every line of it, what it still needs of the person, and the one button
// that makes it. The button stays in view, and works only while all of the review is
// listed.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/RunCards.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/RowList.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// Asks something of the controller of what is left open, on its worker.
using AsksLeftOpen = std::function<void(std::function<void(const urnet::SidecarLeftOpenViewController&)>)>;

// "Finish", "Reply", "Fixed", "Drop", "Restore": what a decision is called for an item
// of a kind.
hstring LeftOpenVerb(const std::string& verb, const std::string& kind);

class LeftOpenReview {
 public:
  explicit LeftOpenReview(AsksLeftOpen ask);
  LeftOpenReview(const LeftOpenReview&) = delete;
  LeftOpenReview& operator=(const LeftOpenReview&) = delete;

  // The body of the page it stands on.
  kit::FrameworkElement root() const { return body_.root(); }
  void Show(const urnet::SidecarLeftOpenReview& review);
  // The page's button.
  kit::Action action() const;

 private:
  std::vector<kit::Item> Head();
  void AddNeeds(std::vector<kit::Item>& items);
  void AddSearch(std::vector<kit::Item>& items);

  const AsksLeftOpen ask_;
  urnet::SidecarLeftOpenReview review_;  // without its rows
  TypedFields fields_;
  RowList<urnet::SidecarLeftOpenEffect> effects_;
  FootedBody body_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock said_{nullptr};
};

}  // namespace urnw::sidecar::bot
