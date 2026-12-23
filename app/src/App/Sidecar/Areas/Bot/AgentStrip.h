// The agents over their feed (T5), side by side, those that need someone first: each
// with its state and where it runs. It scrolls sideways and holds the agents the
// controller has in its window, more of them as either end comes near.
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

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Core/KeyedViews.h"
#include "Sidecar/Core/ListWindow.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

class AgentStrip : private Lives {
 public:
  struct Asks {
    std::function<void(const std::string& name)> open;
    std::function<void()> loadMore;
    std::function<void()> loadPrevious;
    std::function<void(bool atStart)> atStart;
  };
  explicit AgentStrip(Asks asks);
  kit::FrameworkElement root() const { return scroller_; }
  void Show(const std::optional<urnet::SidecarListWindow>& list,
            const std::optional<urnet::SidecarFeedAgentList>& agents);
  bool empty() const { return agents_.rows().empty(); }
  // Gives the agent's button the keyboard's focus; false where it is not here.
  bool Focus(const std::string& name);

 private:
  struct AgentView {
    winrt::Microsoft::UI::Xaml::Controls::Button button;
    winrt::Microsoft::UI::Xaml::Controls::Border dot;
    winrt::Microsoft::UI::Xaml::Controls::TextBlock name{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock facts{nullptr};
    // the row it shows
    const void* row = nullptr;
  };
  std::shared_ptr<AgentView> Make(const std::string& name);
  static void Draw(AgentView& view, const urnet::SidecarFeedAgent& agent);
  void Ask();

  const Asks asks_;
  winrt::Microsoft::UI::Xaml::Controls::ScrollViewer scroller_;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel row_;
  ListWindow<urnet::SidecarFeedAgent> agents_;
  KeyedViews<std::shared_ptr<AgentView>> views_;
  // the list's older rows are the strip's next ones
  bool hasOlder_ = false;
  bool hasNewer_ = false;
  bool atStart_ = true;
};

}  // namespace urnw::sidecar::bot
