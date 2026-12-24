// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "BrowserSignInSheet.h"

#include <string>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Windows.System.h>

#include "DialogDismiss.h"
#include "Localization.h"
#include "Log.h"
#include "PageContext.h"
#include "SheetFit.h"  // sheetfit: sheets clamp to the window at open time
#include "Strings.h"
#include "Theme.h"
#include "UrColors.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace urnw::pages;

// NOTE on captures: control event handlers capture the owning sheet weakly (see
// StatsSheets.cpp). The page that hosts the sheet holds its shared_ptr while the dialog is
// showing, so lock() always succeeds during interaction; the launcher's answer, which can
// arrive after the sheet has closed, finds out from closed_.

namespace urnw {
namespace {

// The button opens the site to sign in at.
constexpr const wchar_t* kManualSignInUrl = L"https://ur.io";

// The launcher's own verdict, observed. Defined at the end of the file.
winrt::Windows::Foundation::IAsyncOperation<bool> LaunchInBrowser(hstring url);

// ---- the strings --------------------------------------------------------------
// Every one of these is a key the localization store tags windows; the English beside an Adv
// lookup is the store's.

hstring TitleText() { return Adv("adv_browser_sign_in_title", L"Browser sign-in"); }

hstring ActionText() { return Adv("adv_open_ur_io", L"Open ur.io"); }

hstring BodyText() {
  return Adv("adv_browser_sign_in_body",
             L"Sign in at ur.io in your browser — your password manager and existing "
             L"Google or Apple sessions work there. Then paste a one-time auth code "
             L"from any signed-in device (Account → Create auth code).");
}

// ---- small builders -----------------------------------------------------------

// An app or system style by key, or null: the sheets' own idiom (AuthSheets.cpp), which finds the
// keys of the merged dictionaries too.
Style StyleNamed(std::wstring_view key) {
  auto app = Application::Current();
  if (!app) return nullptr;
  return app.Resources().TryLookup(winrt::box_value(hstring{key})).try_as<Style>();
}

TextBlock MakeText(hstring const& text, double fontSize,
                   winrt::Microsoft::UI::Xaml::Media::Brush const& brush) {
  TextBlock block;
  block.Text(text);
  block.FontSize(fontSize);
  block.Foreground(brush);
  block.TextWrapping(TextWrapping::Wrap);
  return block;
}

}  // namespace

// ---- BrowserSignInSheet -------------------------------------------------------

std::shared_ptr<BrowserSignInSheet> BrowserSignInSheet::Create(XamlRoot const& root) {
  auto sheet = std::shared_ptr<BrowserSignInSheet>(new BrowserSignInSheet());
  sheet->Build(root);
  return sheet;
}

void BrowserSignInSheet::Build(XamlRoot const& root) {
  dialog_ = ContentDialog();
  dialog_.XamlRoot(root);
  dialog_.Background(colors::SheetBrush());
  theme::Track(dialog_);
  dismiss::CloseOnDismiss(dialog_);
  dialog_.Title(winrt::box_value(TitleText()));

  StackPanel content;
  content.MinWidth(sheetfit::Width(root, 400));
  content.Spacing(12);

  // wrapped, muted, small - NetworkServerSheet's description is the reference
  content.Children().Append(MakeText(BodyText(), 12, colors::MutedBrush()));

  // The button opens the site to sign in at and leaves the sheet open: the code the browser
  // session produces is pasted into the field below, which has to still be there.
  actionButton_ = Button();
  actionButton_.Content(winrt::box_value(ActionText()));
  actionButton_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->OpenManualSignIn();
  });
  content.Children().Append(actionButton_);

  startNote_ = MakeText(hstring{}, 12, colors::DangerBrush());
  startNote_.Visibility(Visibility::Collapsed);
  content.Children().Append(startNote_);

  // The field holds a credential: a password box keeps it out of the UI Automation tree, which
  // any process on the machine can read, and it is emptied the moment it is submitted or left.
  pasteBox_ = PasswordBox();
  pasteBox_.PlaceholderText(Loc("auth_code"));
  Automation::AutomationProperties::SetName(pasteBox_, Loc("auth_code"));
  pasteBox_.PasswordRevealMode(PasswordRevealMode::Hidden);
  if (auto style = StyleNamed(L"UrPasswordInputStyle")) pasteBox_.Style(style);
  content.Children().Append(pasteBox_);

  ScrollViewer scroll;
  scroll.Content(content);
  scroll.MaxHeight(sheetfit::Height(root, 560));
  dialog_.Content(scroll);

  // NOT auth_code_login_button_text ("Log in with Auth Code"): the command bar splits its width
  // evenly between the buttons it shows (the trap NetworkServerSheet's comment records), and
  // "Sign in" fits anywhere. Enter in the field submits the code.
  dialog_.SecondaryButtonText(Loc("sign_in"));
  dialog_.CloseButtonText(Loc("cancel"));
  dialog_.DefaultButton(ContentDialogButton::Secondary);
  // Sign in closes the sheet on the code in its field: the page that hosts the sheet signs in once
  // it is gone, as it has always done.
  dialog_.SecondaryButtonClick(
      [weak = weak_from_this()](auto const&, ContentDialogButtonClickEventArgs const&) {
        if (auto self = weak.lock()) self->SubmitPastedCode();
      });
  // the sheet opens on its field, as it always has
  dialog_.Opened([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->pasteBox_.Focus(FocusState::Programmatic);
  });
  dialog_.Closed([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->OnClosed();
  });
}

void BrowserSignInSheet::ShowStartNote(hstring const& message) {
  startNote_.Text(message);
  startNote_.Visibility(Visibility::Visible);
}

std::string BrowserSignInSheet::TakePastedCode() {
  std::string code = std::move(pasted_);
  pasted_.clear();
  return code;
}

winrt::fire_and_forget BrowserSignInSheet::OpenManualSignIn() {
  auto self = shared_from_this();  // the sheet outlives its own wait for the launcher
  if (starting_ || closed_) co_return;
  starting_ = true;
  // Nobody awaits this coroutine, and an exception that leaves one ends the app: whatever the sheet
  // cannot be told (a window that is going away) is dropped with a line in the log.
  try {
    actionButton_.IsEnabled(false);
    const bool launched = co_await LaunchInBrowser(hstring{kManualSignInUrl});
    starting_ = false;
    if (closed_) co_return;
    actionButton_.IsEnabled(true);
    if (launched) {
      startNote_.Visibility(Visibility::Collapsed);
      co_return;
    }
    LogWarn("browser sign-in sheet: the browser could not be opened");
    ShowStartNote(Loc("sso_browser_open_failed"));
  } catch (...) {
    starting_ = false;
    LogWarn("browser sign-in sheet: the sheet could not be updated");
  }
}

void BrowserSignInSheet::SubmitPastedCode() {
  pasted_ = Narrow(pasteBox_.Password().c_str());
  pasteBox_.Password(L"");
}

void BrowserSignInSheet::OnClosed() {
  closed_ = true;
  pasteBox_.Password(L"");
}

// ---- the launcher ---------------------------------------------------------------

namespace {

winrt::Windows::Foundation::IAsyncOperation<bool> LaunchInBrowser(hstring url) {
  bool launched = false;
  try {
    launched = co_await winrt::Windows::System::Launcher::LaunchUriAsync(
        winrt::Windows::Foundation::Uri(url));
  } catch (...) {
    // the caller says that the browser did not open
    launched = false;
  }
  co_return launched;
}

}  // namespace

}  // namespace urnw
