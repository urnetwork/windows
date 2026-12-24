// A section's icon: a glyph of the icon font, or for Burner and Bot the drawing they have
// of their own (sidecar/DESIGN-ICON.md). A font has one strength for a whole glyph, and
// Burner's waiting faces stand back at 80%.
//
// The icon has one tint, its Foreground, by a style or from what it stands in, as a tab
// has it. The drawing goes by the real pixels it gets, and changes with the screen.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>
#include <optional>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.h>

#include "Sidecar/Core/Navigator.h"

namespace urnw::sidecar::kit {

class SectionIcon : public std::enable_shared_from_this<SectionIcon> {
 public:
  // `size` in device independent pixels.
  static std::shared_ptr<SectionIcon> Make(Section section, double size);
  ~SectionIcon();
  SectionIcon(const SectionIcon&) = delete;
  SectionIcon& operator=(const SectionIcon&) = delete;

  const winrt::Microsoft::UI::Xaml::Controls::IconElement& root() const { return root_; }
  void SetSize(double size);

 private:
  SectionIcon(Section section, double size) : section_(section), size_(size) {}

  void Build();
  // Into its place on the screen, and out of it.
  void Enter();
  void Leave();
  void Draw();

  const Section section_;
  double size_;
  winrt::Microsoft::UI::Xaml::Controls::IconElement root_{nullptr};
  // what is drawn, in the drawings' box; none for a glyph
  winrt::Microsoft::UI::Xaml::Controls::Canvas canvas_{nullptr};
  std::optional<bool> tiny_;
  winrt::Microsoft::UI::Xaml::XamlRoot screen_{nullptr};
  winrt::event_token screenChanged_{};
};

}  // namespace urnw::sidecar::kit
