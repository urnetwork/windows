// One line over every section, and the one thing to do about it. It takes no room while
// it says nothing, and nobody can dismiss it.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar {

class TopLine {
 public:
  TopLine();
  kit::FrameworkElement root() const { return root_; }
  // "" for none. Another kind of news is said once to a screen reader; its numbers move
  // without a word.
  void Say(const kit::hstring& line, std::string_view kindId);
  void SetAction(const std::optional<kit::Action>& action);

 private:
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock words_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Border action_;
  std::string kindId_;
};

}  // namespace urnw::sidecar
