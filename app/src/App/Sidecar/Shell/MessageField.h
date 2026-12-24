// The framed box a message is written in, one line that grows to six: Enter sends,
// Shift+Enter breaks the line, and Enter while an input method composes only settles
// the word. What stands round it, such as Send, is the screen's.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>

#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar {

class MessageField {
 public:
  struct Acts {
    // the person changed the text; not for a SetText
    std::function<void(std::string text)> edited;
    // Enter, in a field that has a text and can be written in
    std::function<void()> entered;
  };
  // `name` is what is written here, to a screen reader and as the placeholder, and
  // `automationId` stands after "sidecar.".
  MessageField(const kit::hstring& name, const kit::hstring& automationId, Acts acts);
  MessageField(const MessageField&) = delete;
  MessageField& operator=(const MessageField&) = delete;

  kit::FrameworkElement root() const { return frame_; }
  std::string Text() const;
  // Where the cursor is in it, in UTF-16 units.
  int32_t Cursor() const { return text_.SelectionStart(); }
  // The text is the controller's: of another draft, or sent. The cursor goes to its end.
  void SetText(const std::string& text);
  // The same with the cursor where the controller puts it.
  void SetText(const std::string& text, int32_t cursor);
  // What is written here. An empty field shows it, or `hint` where there is no room for it.
  void SetName(const kit::hstring& name, const kit::hstring& hint = {});
  // It shows its text and keeps the keyboard, which a disabled one would let go.
  void SetReadOnly(bool readOnly) { text_.IsReadOnly(readOnly); }
  // Its text in quiet ink: it can be read, and goes nowhere for now.
  void SetMuted(bool muted);
  void SetTabStop(bool stop) { text_.IsTabStop(stop); }
  void Focus() { text_.Focus(winrt::Microsoft::UI::Xaml::FocusState::Programmatic); }

 private:
  void OnText();
  void OnKey(const winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs& args);
  void ShowEdge(bool focused);
  // A handler that does nothing once this is gone: a text's change is told a turn
  // later.
  template <class Handler>
  auto Living(Handler handler) const {
    return [alive = std::weak_ptr<bool>(alive_), handler = std::move(handler)](const auto&... args) {
      if (alive.lock()) handler(args...);
    };
  }

  const std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
  const Acts acts_;
  winrt::Microsoft::UI::Xaml::Controls::Border frame_;
  winrt::Microsoft::UI::Xaml::Controls::TextBox text_;
  // an input method has words the person has not settled on
  bool composing_ = false;
  bool muted_ = false;
  // the text the controller has
  std::string told_;
};

}  // namespace urnw::sidecar
