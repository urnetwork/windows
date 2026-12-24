// A program's agents drawn where the sdk lays them out (T14): a solid line for a launch,
// a dashed one for messages. A box says what the agent's row says and opens the agent; a
// fold draws more of those it holds. A screen reader hears a box's lines with the box.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Core/KeyedViews.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// What an agent is and where it runs, as its row and its box say it.
hstring AgentFacts(const urnet::SidecarProgramNode& agent);
// Whom the agent launches and sends messages, a fact for each.
std::vector<hstring> EdgeWords(const std::vector<urnet::SidecarProgramEdge>& edges, const std::string& from);

class ProgramGraph : private Lives {
 public:
  struct Acts {
    // how many boxes fit side by side, which the sdk lays them out by
    std::function<void(int64_t count)> columns;
    std::function<void(const std::string& name)> unfold;
    std::function<void(const std::string& name)> open;
  };
  ProgramGraph(kit::Surface surface, Acts acts);

  kit::FrameworkElement root() const { return root_; }
  void Show(const std::optional<urnet::SidecarProgramGraph>& graph,
            const std::vector<urnet::SidecarProgramNode>& agents, const std::vector<urnet::SidecarProgramEdge>& edges);
  // Gives an agent's box the keyboard's focus; false where it is not drawn.
  bool Focus(const std::string& name);

 private:
  struct Box {
    winrt::Microsoft::UI::Xaml::Controls::Button button;
    winrt::Microsoft::UI::Xaml::Controls::TextBlock name{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock facts{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Grid state;
    winrt::Microsoft::UI::Xaml::Controls::Border dot;
    winrt::Microsoft::UI::Xaml::Controls::TextBlock word{nullptr};
  };
  std::shared_ptr<Box> Make(const std::string& name, bool folded);
  // `dot` without a value for no state to tell.
  void Draw(Box& box, const hstring& name, const hstring& facts, std::optional<kit::Dot> dot, const hstring& word,
            const std::vector<hstring>& lines);
  void Lay();
  void DrawLines(double cell, double row);

  const kit::Surface surface_;
  const Acts acts_;
  std::optional<urnet::SidecarProgramGraph> graph_;
  int64_t columns_ = 0;
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  // until the first drawing comes
  winrt::Microsoft::UI::Xaml::Controls::Border outline_;
  winrt::Microsoft::UI::Xaml::Controls::Canvas canvas_;
  winrt::Microsoft::UI::Xaml::Controls::Canvas lines_;
  winrt::Microsoft::UI::Xaml::Controls::Canvas boxes_;
  KeyedViews<std::shared_ptr<Box>> views_;
};

}  // namespace urnw::sidecar::bot
