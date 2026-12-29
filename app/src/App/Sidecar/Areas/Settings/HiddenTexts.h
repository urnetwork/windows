// "Erased conversations to check" (DESIGN-UI D-UI-102): parts of the person's
// conversations that a removed device erased. Nobody can tell whether the person wanted
// that, so they are hidden and not deleted, and the person is asked once for each of those
// devices. The page has them all, and Other devices and the list of sessions lead there.
// "Review" on a hidden message of a thread asks about that message alone, in a sheet.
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

#include "PageContext.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::settings {

using HiddenTexts = urnet::SidecarHiddenTextsViewController;
using HiddenTextsSnapshot = urnet::SidecarHiddenTextsSnapshot;

// The page's route.
inline constexpr const char* kHiddenTexts = "hidden_texts";

// Every hidden text.
HiddenTexts OpenHiddenTexts(const urnet::Sidecar& sidecar, const urnet::Api& api);
// The row that leads to the page, only while something waits for the person's answer.
std::optional<kit::Row> HiddenTextsRow(const std::optional<HiddenTextsSnapshot>& now, std::function<void()> open);
// The same on Other devices, which also says where it couldn't be read.
void AddHiddenTextsRow(std::vector<kit::Item>& items, const std::optional<HiddenTextsSnapshot>& now,
                       std::function<void()> open, std::function<void()> retry);

// The sheet of one hidden message, which a thread opens with the row's entry ids.
class HiddenTextsSheet {
 public:
  using Holder = ControllerHolder<HiddenTexts, HiddenTextsSnapshot>;
  // Holds a controller for the screen, from the first message on.
  using Holds = std::function<Holder&(
      std::function<HiddenTexts(const urnet::Sidecar&, const urnet::Api&)> open,
      std::function<void(const HiddenTextsSnapshot*)> draw)>;
  // Puts a question of the screen's over it.
  using Asks = std::function<winrt::weak_ref<winrt::Microsoft::UI::Xaml::Controls::ContentDialog>(kit::Question)>;

  // `answered` runs once the message was erased or shown again: the thread reads itself
  // again.
  HiddenTextsSheet(kit::FrameworkElement over, const ScreenContext& context, Holds holds, Asks asks,
                   std::function<void()> answered);

  void Open(const std::string& entryIds);
  // A preview's sheet, with no controller behind it.
  void ShowSample(const HiddenTextsSnapshot& sample);

 private:
  void Draw(const HiddenTextsSnapshot* snapshot);
  void ShowSheet();
  void AskToErase(const std::string& key, const std::string& review);
  void Act(std::function<void(const HiddenTexts&)> act);

  const kit::FrameworkElement over_;
  const ScreenContext context_;
  const Holds holds_;
  const Asks asks_;
  const std::function<void()> answered_;
  // of the message that is asked about, which the controller opens with
  const std::shared_ptr<bot::KeptText> entryIds_ = std::make_shared<bot::KeptText>();
  Holder* holder_ = nullptr;
  std::optional<HiddenTextsSnapshot> shown_;
  bool open_ = false;
  // the question has the sheet's place
  bool asking_ = false;
  const std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
  // last, so it closes while what it draws still stands
  SheetSlot sheet_;
};

// ---- to look at with no account ----
HiddenTextsSnapshot SampleHiddenTexts();

}  // namespace urnw::sidecar::settings
