// The parts Support's screens share: a message of the conversation, and a line with
// what may be done about it.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Support/SupportWords.h"
#include "Sidecar/Kit/WindowedList.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::support {

// Merges Support.xaml into the app's resources, once. Before any part here is made.
void LoadLook();

// A picture for a button, with its name for a screen reader and the pointer.
winrt::Microsoft::UI::Xaml::Controls::Button MakeIconButton(const hstring& glyph, const hstring& name,
                                                            std::function<void()> run);

// Quiet words, and at their end what helps. Hidden while it has nothing to say.
class Line {
 public:
  explicit Line(const kit::Action& help = {}, const wchar_t* styleKey = L"KitDetailTextStyle");
  kit::FrameworkElement root() const { return root_; }
  // Said when the words change, where `says`.
  void Show(const hstring& text, bool helps = true, bool says = true);

 private:
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock text_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button help_{nullptr};
};

// Send beside a field, with a ring in its place while the message is on its way.
class SendButton {
 public:
  explicit SendButton(std::function<void()> run);
  kit::FrameworkElement root() const { return root_; }
  bool canSend() const { return canSend_; }
  void Show(bool canSend, bool sending);

 private:
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  winrt::Microsoft::UI::Xaml::Controls::Button send_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ProgressRing sending_;
  bool canSend_ = false;
};

// One message, and under the last of its item the item's number and status with what
// can be done.
class MessageRow final : public kit::WindowRow {
 public:
  struct Foot {
    hstring number;
    hstring status;
    kit::Tone tone = kit::Tone::Neutral;
    bool busy = false;
    std::vector<kit::Action> menu;
    hstring menuName;
  };
  // Draws the row at `at` with Set.
  using Draw = std::function<void(MessageRow& row, const kit::RowPlace& at)>;

  explicit MessageRow(Draw draw);
  kit::FrameworkElement root() const override { return root_; }
  void Show(const kit::RowPlace& at) override { draw_(*this, at); }
  bool Focus() override;
  hstring Name() const override { return name_; }

  // `day` stands over it, "" for none; `sent` are the lines for what came with it.
  void Set(const urnet::SidecarSupportRow& message, const hstring& day, const std::vector<hstring>& sent,
           const Foot& foot);

 private:
  void SetFoot(const Foot& foot);

  const Draw draw_;
  // whose the message is, its words and where its item stands
  hstring name_;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel root_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock day_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock sender_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Border bubble_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock text_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock sent_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel foot_;
  winrt::Microsoft::UI::Xaml::Controls::Button menu_{nullptr};
};

}  // namespace urnw::sidecar::support
