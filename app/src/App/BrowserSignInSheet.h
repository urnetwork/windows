// The "Sign in with browser" sheet: sign in at ur.io in the browser, where password
// managers and existing Google or Apple sessions work, then paste a one-time auth code
// from any signed-in device (Account -> Create auth code). One ContentDialog:
//
//   * "Open ur.io" opens the site in the browser and leaves the sheet open. The launcher's
//     answer is observed, and a browser that would not open is said under the button.
//   * The field holds a credential: a password box keeps it out of the UI Automation tree,
//     which any process on the machine can read, and it is emptied the moment it is
//     submitted or the sheet closes.
//   * "Sign in" closes the sheet on the code in the field. The page that hosts the sheet signs
//     in with it once the sheet is gone (LoginPage::ShowBrowserSignInSheet); the sheet itself
//     signs no one in.
//
// A hide to the tray closes every sheet (MainWindow::CloseSheetsForHide), this one with them,
// and a code left in the field is dropped.
//
// All methods run on the UI thread. The page that hosts the sheet holds its shared_ptr while
// it shows, under the single-sheet gate.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>
#include <string>

#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

namespace urnw {

class BrowserSignInSheet : public std::enable_shared_from_this<BrowserSignInSheet> {
 public:
  static std::shared_ptr<BrowserSignInSheet> Create(winrt::Microsoft::UI::Xaml::XamlRoot const& root);

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }

  // The code pasted into the field, when Sign in closed the sheet; "" otherwise.
  // The page that hosts the sheet signs in with it once the sheet is gone.
  std::string TakePastedCode();

 private:
  BrowserSignInSheet() = default;

  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  void ShowStartNote(winrt::hstring const& message);

  // The button: the site to sign in at, in the browser, with the launcher's answer observed.
  winrt::fire_and_forget OpenManualSignIn();
  void SubmitPastedCode();
  void OnClosed();

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button actionButton_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::PasswordBox pasteBox_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock startNote_{nullptr};

  // the dialog has closed: a launcher answer still on its way changes nothing
  bool closed_ = false;
  // the browser is being asked, so a second click waits
  bool starting_ = false;
  // the code Sign in closed the sheet on
  std::string pasted_;
};

}  // namespace urnw
