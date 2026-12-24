// How a dialog closes when it is dismissed, by Escape or by a click outside it
// (mmm/DESIGNSTYLE.md "Dialogs close with a click outside or Escape").
//
// WinUI brings Escape: a ContentDialog answers it with its Close button, or with
// Hide() when it has none. It brings no click outside. The area around the
// dialog is a layer of its own, in a popup under the dialog's, and
// CloseOnDismiss listens there. Which click counts is DialogDismissPolicy.h.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <any>
#include <functional>
#include <string>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.h>

namespace urnw::dismiss {

struct Dismissal {
  // what the click outside runs; the dialog's Hide() when unset, which its
  // Closing and Closed see as they see its Close button
  std::function<void()> close;
  // whether it may close now; always, when unset. Only a secret shown once, an
  // open card page or a request whose answer only the dialog shows says no,
  // and the visible button stays the way out.
  std::function<bool()> allowed;
  // a step back inside the dialog that Escape takes before it closes; a click
  // outside closes it at once
  std::function<bool()> stepBack;
};

// Closes the dialog on a click outside it, and holds Escape to `dismissal`.
// Every ContentDialog calls it once, as it is made
// (tests/dialog_dismiss_test.go finds one that does not).
void CloseOnDismiss(winrt::Microsoft::UI::Xaml::Controls::ContentDialog const& dialog,
                    Dismissal dismissal = {});

// The same for a layer of the window itself: `close` runs on Escape and on a
// click beside `card`. The keyboard focus moves to its `closeButton` while it
// shows, and back after it, but never out of an open dialog.
void CloseOnDismiss(winrt::Microsoft::UI::Xaml::FrameworkElement const& layer,
                    winrt::Microsoft::UI::Xaml::FrameworkElement const& card,
                    winrt::Microsoft::UI::Xaml::Controls::Control const& closeButton,
                    std::function<void()> close);

// Keeps what the user typed into `box` when the dialog is dismissed with the box
// on screen, and puts it back when the dialog opens again in this session as it
// opened then. The box must hold its text as the dialog opens: one that a read
// fills later takes the form below. Never for a password, a code, a key or card
// data.
void KeepDraft(winrt::Microsoft::UI::Xaml::Controls::ContentDialog const& dialog,
               std::string const& name,
               winrt::Microsoft::UI::Xaml::Controls::TextBox const& box);
// For an editor whose draft is more than one text, or goes over what a read
// brings after the dialog opened: `read` gives it as the dialog is dismissed
// (none when empty), and TakeDraft hands it out once, or none.
void KeepDraft(winrt::Microsoft::UI::Xaml::Controls::ContentDialog const& dialog,
               std::string const& name, std::function<std::any()> read);
std::any TakeDraft(std::string const& name);
// The account signed out: its drafts go with it.
void ForgetDrafts();

// The window came to the front.
void AppReturned();

}  // namespace urnw::dismiss
