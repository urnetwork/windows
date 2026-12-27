// The head of the Bot's run (T1): the session, which opens the others, in the title's
// place, and under it the pills of its harness, model, agents, balance and what's left
// open. A window that is low has all of it on the title's line.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

class RunHead : private Lives {
 public:
  struct Ways {
    std::function<void()> sessions;
    std::function<void()> harnesses;
    std::function<void()> models;
    std::function<void()> plans;
    std::function<void()> agents;
    std::function<void()> balance;
    std::function<void()> leftOpen;
  };

  explicit RunHead(Ways ways);

  // The title's place in the page's bar.
  kit::FrameworkElement title() const { return title_; }
  // The line under it.
  kit::FrameworkElement line() const { return line_; }

  // Null while nothing is known of the run.
  void Show(const urnet::SidecarBotRunSnapshot* run, const urnet::SidecarLeftOpenSnapshot* leftOpen);
  // The room the page has: its width decides how the agents are said, and one that is
  // `low` has the pills beside the session, where both fit.
  void SetRoom(double width, bool low);

 private:
  struct Pill;
  std::shared_ptr<Pill> AddPill(const wchar_t* automationId, std::function<void()> press);
  void ShowAgents();
  void ShowLeftOpen();
  bool FitsWhole() const;
  void ShowEnds();
  void SetWidest();

  const Ways ways_;
  winrt::Microsoft::UI::Xaml::Controls::Grid title_;
  winrt::Microsoft::UI::Xaml::Controls::Button session_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock name_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock share_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Border line_;
  // the pills, which scroll where they don't fit, in the line or in the title, with a
  // fade over each end where they go on
  winrt::Microsoft::UI::Xaml::Controls::Grid pills_;
  winrt::Microsoft::UI::Xaml::Controls::Border before_;
  winrt::Microsoft::UI::Xaml::Controls::Border after_;
  winrt::Microsoft::UI::Xaml::Controls::ScrollViewer scroller_;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel row_;
  std::shared_ptr<Pill> harness_;
  std::shared_ptr<Pill> model_;
  // the person's own plan, while the model answers on it
  std::shared_ptr<Pill> plan_;
  std::shared_ptr<Pill> agents_;
  std::shared_ptr<Pill> balance_;
  std::shared_ptr<Pill> leftOpen_;
  // less than 0 where the number isn't known
  int64_t agentCount_ = -1;
  bool agentsWait_ = false;
  // what's left open, as a number and by what it waits for
  hstring leftOpenShort_;
  hstring leftOpenLong_;
  bool leftOpenWaits_ = false;
  bool wide_ = true;
  bool oneLine_ = false;
};

}  // namespace urnw::sidecar::bot
