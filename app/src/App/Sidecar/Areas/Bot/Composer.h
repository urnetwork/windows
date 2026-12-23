// The field a message to an agent is written in, and its Send (T1, T5, T9). While a
// message is on its way the field takes no text and Send turns; what else can be done
// with a run under way is in a menu beside it.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/MessageField.h"

namespace urnw::sidecar::bot {

class Composer {
 public:
  struct Acts {
    std::function<void(std::string text)> edited;
    std::function<void()> send;
  };
  struct State {
    // what is written here
    hstring name;
    // what an empty field shows instead, in a low window
    hstring hint;
    // what Send does now, beyond its word
    hstring sendName;
    bool canSend = false;
    bool sending = false;
    // nobody can take a message: the text can be read and copied, and there is no Send
    bool off = false;
    std::vector<kit::Action> more;
    hstring moreName;
  };

  Composer(const hstring& automationId, Acts acts);

  kit::FrameworkElement root() const { return line_; }
  void Show(State state);
  std::string Text() const { return field_.Text(); }
  // The text is the controller's.
  void SetText(const std::string& text) { field_.SetText(text); }
  // the cursor in UTF-16 units
  void SetText(const std::string& text, int32_t cursor) { field_.SetText(text, cursor); }
  int32_t Cursor() const { return field_.Cursor(); }
  void Focus() { field_.Focus(); }

 private:
  const Acts acts_;
  winrt::Microsoft::UI::Xaml::Controls::Grid line_;
  MessageField field_;
  winrt::Microsoft::UI::Xaml::Controls::Grid sendPlace_;
  winrt::Microsoft::UI::Xaml::Controls::Button send_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ProgressRing sending_;
  winrt::Microsoft::UI::Xaml::Controls::Border more_;
  // the menu that stands there: one that is open closes with its button
  std::wstring moreShown_;
};

}  // namespace urnw::sidecar::bot
