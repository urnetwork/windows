// The compute balance's bar, which stands under every transfer balance's bar (UsageBar.h)
// and is that one once more, in dollars: what was used, what is set aside and what is
// available, with the key of the three and one line that names it and says what is left.
// Where the plan includes storage the bar begins with it, in bytes, since it is used
// before any of the balance. All of it is one button that opens the compute balance's
// page (T7), which begins with the same bar (ComputeParts).
//
//   bar_ = compute::ComputeBar::Make(host.compute(), {.barHeight = 12}, [this] { ... });
//   page.Children().Append(bar_->root());
//
// It draws the app's one snapshot (Host/ComputeBalance.h) and follows it. Where the sdk
// says that nothing is shown it is collapsed, and what `onShown` stands for with it. Until
// the amount comes everything but the amount is there, so nothing moves then.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <optional>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Core/ComputeBarLook.h"
#include "Sidecar/Host/ComputeBalance.h"

namespace urnw::sidecar::compute {

// "3.2 GB of 10 GB": what is stored of what the plan includes, as Storage writes sizes.
winrt::hstring StoredOfIncluded(const ComputeBarLook& look);

// The bar with its key.
class ComputeParts {
 public:
  struct Place {
    double barHeight = 32;
    // between the bar and its key
    double gap = 8;
    // between the parts of the key
    double keyGap = 16;
    // a screen reader hears of it here: not in a button, which says it itself
    bool speaks = false;
  };

  explicit ComputeParts(const Place& place);

  winrt::Microsoft::UI::Xaml::Controls::StackPanel root() const { return root_; }
  void Draw(const ComputeBarLook& look);
  // What it says, with the balance's name first.
  static winrt::hstring Spoken(const ComputeBarLook& look);

 private:
  winrt::Microsoft::UI::Xaml::Controls::StackPanel root_;
  winrt::Microsoft::UI::Xaml::Controls::Grid bar_;
  winrt::Microsoft::UI::Xaml::Controls::Grid storageKey_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock storage_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock spoken_{nullptr};
};

class ComputeBar {
 public:
  // As the transfer balance's bar over it stands.
  struct Place {
    double barHeight = 32;
    // between the bar and its key
    double gap = 8;
    // between the parts of the key
    double keyGap = 16;
    // around it, inside the button: a page with no inset of its own for a pressed row
    // gives this as a margin back
    double insetX = 12;
    double insetY = 10;
    bool outset = false;
  };

  static std::shared_ptr<ComputeBar> Make(ComputeBalance& balance, const Place& place, std::function<void()> open,
                                          std::function<void(bool shown)> onShown = {});
  ComputeBar(const ComputeBar&) = delete;
  ComputeBar& operator=(const ComputeBar&) = delete;

  winrt::Microsoft::UI::Xaml::Controls::Button root() const { return root_; }
  // The keyboard is on it again after its page. False where it isn't shown any more.
  bool Focus() const;

 private:
  ComputeBar(ComputeBalance& balance, const Place& place, std::function<void()> open,
             std::function<void(bool shown)> onShown);

  // The first time that it shows: until then nothing of the kit is read.
  void Build();
  void Draw();
  void DrawWords(const ComputeBarLook& look);
  void Press();

  ComputeBalance& balance_;
  const Place place_;
  const std::function<void()> open_;
  const std::function<void(bool)> onShown_;
  std::optional<ComputeBarLook> drawn_;
  winrt::Microsoft::UI::Xaml::Controls::Button root_;
  std::unique_ptr<ComputeParts> parts_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock amount_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button::Click_revoker clicked_;
  ComputeBalance::Listening listening_;
};

}  // namespace urnw::sidecar::compute
