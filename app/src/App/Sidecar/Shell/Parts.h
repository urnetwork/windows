// Parts of a sidecar screen over the kit's, which more than one area has: words in a
// tone that a screen reader hears, what stays in view under what scrolls, and the
// sheet a controller holds open.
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

#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/ReadThrough.h"

namespace urnw::sidecar {

// Said once to a screen reader, when it is free.
void Announce(const kit::FrameworkElement& element);

// The style of a quiet line of words in `tone`. It doesn't wrap by itself.
const wchar_t* ToneStyleKey(kit::Tone tone);

// Words in a tone, which a screen reader says when they change: what came of an act.
// Nothing for "".
void AddSaid(std::vector<kit::Item>& items, const std::string& key, const kit::hstring& text, kit::Tone tone);

// The line over rows that stay folded away until it is pressed, and again after.
kit::Row FoldRow(std::string key, const kit::hstring& title, bool open, std::function<void()> toggle);

// An amount set by a press at a time: fewer and more at its end, and under it what it is or
// comes to.
struct Stepper {
  kit::hstring figure;
  kit::hstring words;
  bool canLess = false;
  bool canMore = false;
  // -1 or 1. It is kept from the first drawing on, so it reads what stands now by itself.
  std::function<void(int direction)> step;
};
kit::Item StepperItem(std::string key, Stepper stepper);

// What scrolls, with something of the screen's own under it that stays in view: a
// notice, a message's actions. The screen's body.
class FootedBody {
 public:
  explicit FootedBody(const kit::FrameworkElement& scrolls);
  kit::FrameworkElement root() const { return root_; }
  // Null for none. `overButtons`: words about the page's buttons, which stand under it and
  // bring the room between.
  void SetFoot(const kit::FrameworkElement& foot, bool overButtons = false);

 private:
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  winrt::Microsoft::UI::Xaml::Controls::Border foot_;
};

// What one sheet shows, for a screen that has several.
struct SheetParts {
  kit::hstring title;
  std::vector<kit::Item> items;
  // the sheet's button; without a label it has none
  kit::Action action;
  // What a button that agrees agrees to, by its words: it waits until the end of them was
  // in view, and another text starts again (Shell/ReadThrough.h).
  std::string asked;
  // What stays in view over the buttons: a price's words, why the button is off, what came
  // of the press.
  std::vector<kit::Item> foot;
  // The words of what leaves the sheet, "" for Cancel, or Close where it has no button. The
  // button's own words where that leaves it: then there is no other.
  kit::hstring leave;
  // false while what it does can't be left
  bool canLeave = true;
  // It gives a key, a code or a link that nothing shows again: until SheetSlot::Taken, neither
  // Escape nor a click outside closes it. The words of `leave` always do.
  bool givesOnce = false;
};

// The sheet of a screen whose controller says what is open over it: a form, a step, a
// list. The snapshot that has it draws it, and the one that no longer has it closes it.
// The window shows one dialog at a time, and one that closes is still there for a
// moment: a sheet that follows another in the same slot waits for that. One that is
// drawn before its screen stands in the window waits for the screen.
class SheetSlot {
 public:
  SheetSlot() = default;
  ~SheetSlot() { Close(); }
  SheetSlot(const SheetSlot&) = delete;
  SheetSlot& operator=(const SheetSlot&) = delete;

  // Draws the sheet, and opens it where it is not open. An action without a label is no
  // button. `left` runs when the person closes it, or when it could not be shown, and
  // not after Close.
  void Show(const kit::FrameworkElement& over, const ScreenContext& context, SheetParts parts,
            std::function<void()> left);
  void Show(const kit::FrameworkElement& over, const ScreenContext& context, const kit::hstring& title,
            std::vector<kit::Item> items, kit::Action action, std::function<void()> left, std::string asked = {}) {
    SheetParts parts{.title = title};
    parts.items = std::move(items);
    parts.action = std::move(action);
    parts.asked = std::move(asked);
    Show(over, context, std::move(parts), std::move(left));
  }
  // What the open sheet gives this once was copied.
  void Taken();
  // `then` runs once it is gone, for a dialog that is not the slot's; at once where none
  // is open.
  void Close(std::function<void()> then = {});

 private:
  void Draw(SheetParts parts);
  // The button, off until what it agrees to was read.
  void SetAction(kit::Action action, const std::string& asked);
  void DrawAction();
  void Closed(int64_t number);
  void Left(int64_t number);
  void Gone();

  std::shared_ptr<kit::Sheet> sheet_;
  std::shared_ptr<kit::Column> column_;
  std::unique_ptr<ReadThrough> read_;
  std::shared_ptr<kit::Column> foot_;
  winrt::Microsoft::UI::Xaml::Controls::ScrollViewer footPlace_{nullptr};
  kit::Action action_;
  std::function<void()> left_;
  bool taken_ = false;
  // the last one is on its way out
  bool closing_ = false;
  std::function<void()> then_;
  // the sheet to open after it, or once the screen is there
  std::function<void()> next_;
  kit::FrameworkElement::Loaded_revoker loaded_;
  // which sheet it is, and that the slot is there, for a dialog that outlives it
  const std::shared_ptr<int64_t> number_ = std::make_shared<int64_t>(1);
};

}  // namespace urnw::sidecar
