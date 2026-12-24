// A section's icon: a glyph of the icon font, or for Burner and Bot the drawing they have
// of their own (sidecar/DESIGN-ICON.md). A font has one strength for a whole glyph, and
// Burner's waiting faces stand back at 80%.
//
// The icon has one tint, its Foreground, by a style or from what it stands in, as a tab
// has it. The drawing goes by the real pixels it gets, and changes with the screen.
//
// While the work goes on that it stands for, Bot's spiral turns and fades at its edges, and
// Burner's next face comes to the top. The compositor turns a finished picture of the
// spiral, so the app does nothing for it. The wheel is drawn anew while a face moves. Where
// the system lets nothing move, Bot stands in its faded picture and Burner stays as it is.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <array>
#include <chrono>
#include <memory>
#include <optional>

#include <winrt/Microsoft.UI.Composition.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Windows.UI.ViewManagement.h>

#include "Sidecar/Core/Navigator.h"
#include "Sidecar/Core/SectionMotion.h"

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
  // Whether its work goes on. Nothing for a glyph.
  void SetWorking(bool working);

 private:
  using Clock = std::chrono::steady_clock;
  // A face of the wheel: the ring or dot that waits, and the solid head.
  struct Face {
    winrt::Microsoft::UI::Xaml::Media::CompositeTransform place{nullptr};
    winrt::Microsoft::UI::Xaml::UIElement waiting{nullptr};
    winrt::Microsoft::UI::Xaml::UIElement lit{nullptr};
  };

  SectionIcon(Section section, double size) : section_(section), size_(size) {}

  void Build();
  // Into its place on the screen, and out of it.
  void Enter();
  void Leave();
  void Draw();
  double Now() const { return std::chrono::duration<double>(Clock::now() - start_).count(); }

  // As the work and the system's animations have it, from where the drawing is now.
  void Move();
  void Turn(double now);
  void ShowBusy(bool busy, bool fades);
  void MakeBusy();
  void Tint();
  void MakeWheel();
  void PlaceFaces();
  // The wheel's next picture, and when the one after it is due.
  void Roll();
  void WaitForFace();
  void StopRolling();

  const Section section_;
  double size_;
  winrt::Microsoft::UI::Xaml::Controls::IconElement root_{nullptr};
  // what is drawn, in the drawings' box; none for a glyph
  winrt::Microsoft::UI::Xaml::Controls::Canvas canvas_{nullptr};
  // in it, one in the other: the steady turn, what a start and a stop differ from it, and
  // the still drawing. Only their visuals move, turn and fade, never the elements.
  winrt::Microsoft::UI::Xaml::Controls::Canvas turning_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Canvas still_{nullptr};
  winrt::Microsoft::UI::Composition::Visual spinningVisual_{nullptr};
  winrt::Microsoft::UI::Composition::Visual turningVisual_{nullptr};
  winrt::Microsoft::UI::Composition::Visual stillVisual_{nullptr};
  std::optional<bool> tiny_;
  winrt::Microsoft::UI::Xaml::XamlRoot screen_{nullptr};
  winrt::event_token screenChanged_{};

  bool working_ = false;
  const Clock::time_point start_ = Clock::now();
  winrt::Windows::UI::ViewManagement::UISettings system_{nullptr};
  winrt::event_token animationsChanged_{};
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer timer_{nullptr};

  // Bot
  SpiralClock spiral_;
  winrt::Microsoft::UI::Composition::SpriteVisual busy_{nullptr};
  winrt::Microsoft::UI::Composition::CompositionColorBrush tint_{nullptr};
  // the icon's own path, whose fill follows the icon's tint
  winrt::Microsoft::UI::Xaml::Shapes::Path tinted_{nullptr};
  int64_t tintChanged_ = 0;

  // Burner, once it has moved
  WheelClock wheel_;
  std::array<Face, kFaceCount> faces_;
  bool hasWheel_ = false;
  winrt::event_token rendering_{};
  std::optional<Clock::time_point> rolledAt_;
};

}  // namespace urnw::sidecar::kit
