// A message in a list: who it says it is from, what it is about, how it starts, and
// one line of what the receiver knows of it. A sign-in code in it copies on a press.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>

#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Kit/WindowedList.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::burner {

struct MailRowActs {
  std::function<void(const std::string& key)> open;
  // for a message in Spam; without it the row offers nothing
  std::function<void(const std::string& key)> notSpam;
  std::function<void(const hstring& code)> copyCode;
};

class MailRow {
 public:
  explicit MailRow(std::shared_ptr<const MailRowActs> acts);
  kit::FrameworkElement root() const { return root_; }
  // `day` is the one it stands under, which says how its time is written; "" for a
  // list without days.
  void Show(const urnet::SidecarMailRow& row, const std::string& day, kit::Place place, bool chosen);
  // Gives the row the keyboard's focus.
  bool Focus();

 private:
  const std::shared_ptr<const MailRowActs> acts_;
  // the message it shows now
  const std::shared_ptr<std::string> key_ = std::make_shared<std::string>();
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  winrt::Microsoft::UI::Xaml::Controls::Border line_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button open_;
  SenderCircle circle_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock sender_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::FontIcon flag_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock time_{nullptr};
  winrt::Microsoft::UI::Xaml::Shapes::Ellipse unread_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock subject_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock snippet_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock facts_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel actions_{nullptr};
  CodeChip code_;
  winrt::Microsoft::UI::Xaml::Controls::Button notSpam_{nullptr};
};

// A few messages on one card, for a page that is not a list of them. It is drawn again
// only where they changed.
class MailCard {
 public:
  explicit MailCard(MailRowActs acts) : acts_(std::make_shared<const MailRowActs>(std::move(acts))) {}
  // Adds the card, or nothing for no messages.
  void Add(std::vector<kit::Item>& items, const std::string& key,
           const std::vector<std::shared_ptr<const urnet::SidecarMailRow>>& rows);

 private:
  void Draw(const std::vector<std::shared_ptr<const urnet::SidecarMailRow>>& rows);

  const std::shared_ptr<const MailRowActs> acts_;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel list_{nullptr};
  std::vector<std::shared_ptr<MailRow>> views_;
  std::vector<std::pair<std::string, int64_t>> drawn_;
};

}  // namespace urnw::sidecar::burner
