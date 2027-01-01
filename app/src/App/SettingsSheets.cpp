// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "SettingsSheets.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Globalization.DateTimeFormatting.h>
#include <winrt/Windows.Storage.Streams.h>

#include "AddSignIn.h"
#include "ApiErrorKindSdk.h"  // a call's failure by the sdk's kind, never its text
#include "AppController.h"
#include "AuthCodeSheetStatus.h"
#include "BittensorWalletFlow.h"
#include "CallFailureWords.h"
#include "DialogDismiss.h"
#include "SignInMethodChange.h"  // an added sign-in method that did not go through
#include "DeleteAccountOutcome.h"
#include "Localization.h"
#include "ConnectionRegion.h"      // LocationDisplayName: a country in the app's language
#include "ConnectionRegionSheet.h"  // RegionDisplayName: a country's name in the reader's language
#include "LocationFeed.h"  // TrimLocationQuery
#include "Log.h"
#include "PageContext.h"
#include "BittensorKeyStore.h"  // the one-tap key's warning, and its removal with the account
#include "ReleaseNotes.h"
#include "SessionLimitNotice.h"  // the session cap's refusal of a verification's session
#include "SheetFit.h"  // sheetfit: sheets clamp to the window at open time
#include "StatsFormat.h"  // FormatLocalDate: a subscription's renewal day
#include "SubscriptionBalance.h"
#include "Sidecar/Areas/Account/AccountSignIns.h"
#include "Sidecar/Areas/Account/TeamLeaveWords.h"
#include "Sidecar/Shell/Words.h"
#include "Strings.h"
#include "Theme.h"  // every sheet takes the app's theme (MakeSheet)
#include "UrColors.h"
#include "UrComponents.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Windows::Foundation;

// NOTE on captures: control event handlers capture the owning sheet weakly, and
// SDK callbacks capture the dialog's DispatcherQueue plus a weak_from_this and
// marshal before touching anything (StatsSheets.cpp / AuthSheets.cpp set the
// pattern). The window holds the sheet's shared_ptr while the dialog is
// showing, so lock() succeeds throughout an interaction and returns null
// afterwards instead of running into a freed sheet.

namespace urnw {
namespace {

hstring H(std::string const& s) { return winrt::to_hstring(s); }
hstring Loc(std::string_view key) { return hstring{Localized(key)}; }

std::string Trim(std::string const& s) {
  const auto b = s.find_first_not_of(" \t\r\n");
  if (b == std::string::npos) return {};
  return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
}

// The two error channels every Api call has, the call's own `err` and the
// server's refusal, as one string for a sheet whose flow carries its failure
// as words (GuestConversion.h, AddSignIn.h): "" when the call succeeded, else
// the words to show (CallFailureWords.h), in the reader's language, with
// `screenKey` the sheet's own line. Collapsing them here keeps each call site
// from forgetting the refusal, the channel that carries every interesting
// refusal (an invalid referral code, a name already taken). The call's own
// failure is read by its kind here, on the sdk's thread, as the callback
// runs; its text goes to the log, never to the screen (owner decision 5).
template <typename Result>
std::string CallFailureMessage(std::optional<Result> const& result,
                               std::optional<std::string> const& err,
                               std::string_view screenKey) {
  if (err) LogWarn("settings: a call failed: {}", *err);
  const callwords::Words words =
      callwords::WordsFor(callwords::AnswerOf(result, err, apierror::FailureOf(err)));
  if (!words.failed) return std::string();
  if (!words.text.empty()) return words.text;
  return Narrow(Localized(callwords::KeyOr(words, screenKey)));
}

static_assert(callwords::kVerifyCodeRefused == urnet::VerifyRefusalKindCode &&
                  callwords::kVerifyTooManyTries == urnet::VerifyRefusalKindTooManyTries &&
                  callwords::kVerifyUnreachable == urnet::VerifyRefusalKindUnreachable &&
                  callwords::kVerifyBusy == urnet::VerifyRefusalKindBusy,
              "the app's verify refusal kinds are the sdk's");

// What a sheet that adds an email or phone to this account says when its code
// did not verify: a refused code, or why the code was not checked, by the
// sdk's kind, never the server's words or the call's. "" when it verified.
// Read on the sdk's thread, as the callback runs.
std::string AddedSignInVerifyMessage(std::optional<urnet::AuthVerifyResult> const& result,
                                     std::optional<std::string> const& err) {
  if (err) LogWarn("settings: a verify failed: {}", *err);
  const bool refused = result && result->error;
  if (!err && result && !refused) return std::string();
  const std::string kind = urnet::verifyRefusalKindForError(
      err, result.has_value(),
      refused ? result->error->code.value_or(std::string()) : std::string(),
      refused ? callwords::MessageOf(result->error->message) : std::string());
  return Narrow(Localized(callwords::VerifyKeyFor(kind)));
}

}  // namespace

// ---- the row kit ----------------------------------------------------------

namespace rows {

// ---- pane mode (R4) --------------------------------------------------------
// See the note in SettingsSheets.h. UI thread only, set around a section build.
bool g_paneMode = false;

void SetPaneMode(bool on) { g_paneMode = on; }
bool PaneMode() { return g_paneMode; }

Style Lookup(std::wstring_view key) {
  auto app = Application::Current();
  if (!app) return nullptr;
  auto res = app.Resources();
  auto boxed = winrt::box_value(hstring{key});
  if (!res.HasKey(boxed)) return nullptr;
  return res.Lookup(boxed).try_as<Style>();
}

StackPanel Card(Panel const& host, double spacing) {
  if (g_paneMode) {
    // A pane has no islands in it: the group's rows go straight into the pane's
    // column, separated by their own hairlines. Spacing 0 for the same reason -
    // a gap between two rows is the card model's separator.
    StackPanel plain;
    host.Children().Append(plain);
    return plain;
  }
  Border card;
  card.Style(Lookup(L"UrCardStyle"));
  StackPanel inner;
  inner.Spacing(spacing);
  card.Child(inner);
  host.Children().Append(card);
  return inner;
}

void Heading(Panel const& host, hstring const& text, hstring const& glyph) {
  if (g_paneMode) {
    // The 28px group strip. The glyph is dropped: a pane group header is chrome
    // naming a column, and the R3 vocabulary deliberately does not put marks in
    // it (Home's twelve group headers carry none).
    host.Children().Append(kit::MakePaneGroupHeader(text).root);
    return;
  }
  TextBlock block;
  block.Text(text);
  block.FontSize(20);
  block.VerticalAlignment(VerticalAlignment::Center);
  auto app = Application::Current();
  if (app) {
    auto boxed = winrt::box_value(hstring{L"UrHeadingFontFamily"});
    if (app.Resources().HasKey(boxed)) {
      if (auto family = app.Resources().Lookup(boxed).try_as<Media::FontFamily>()) {
        block.FontFamily(family);
      }
    }
  }
  if (glyph.empty()) {
    host.Children().Append(block);
    return;
  }
  StackPanel row;
  row.Orientation(Orientation::Horizontal);
  row.Spacing(8);
  FontIcon icon;
  // the one icon font: Segoe Fluent Icons, falling back to Segoe MDL2 Assets
  // on Windows 10, which lacks it (kit::kIconFontFamily)
  icon.FontFamily(Media::FontFamily(kit::kIconFontFamily));
  icon.Glyph(glyph);
  icon.FontSize(16);
  icon.Foreground(urnw::colors::MutedBrush());
  icon.VerticalAlignment(VerticalAlignment::Center);
  Automation::AutomationProperties::SetAccessibilityView(
      icon, Automation::Peers::AccessibilityView::Raw);
  row.Children().Append(icon);
  row.Children().Append(block);
  host.Children().Append(row);
}

TextBlock Supporting(Panel const& host, hstring const& text) {
  TextBlock block;
  block.Text(text);
  block.FontSize(12);
  block.TextWrapping(TextWrapping::Wrap);
  block.Foreground(colors::MutedBrush());
  if (g_paneMode) {
    // Prose, not a list row: it is allowed to wrap and therefore to be taller
    // than 44, but it still carries the row hairline and the pane's 12px inset
    // so it does not read as text floating between two rows.
    Border box;
    box.Padding(ThicknessHelper::FromLengths(urnw::kit::kPaneInset, 8, urnw::kit::kPaneInset, 8));
    box.BorderBrush(colors::BorderBrush());
    box.BorderThickness(ThicknessHelper::FromLengths(0, 0, 0, 1));
    box.Child(block);
    host.Children().Append(box);
    return block;
  }
  host.Children().Append(block);
  return block;
}

// Accessibility for a row's trailing control. Its own content is a VERB
// ("Copy", "Save"), which does not say what it acts on - the UIA tree showed two
// bare "Copy" buttons with nothing to tell them apart.
//
// FullDescription, NOT LabeledBy. LabeledBy REPLACES the name, which cost more
// than it bought: on a ValueRow the trailing element IS the value TextBlock, so
// its name became the row label and the device spec, the version and every
// field's state became unreadable to a screen reader. FullDescription appends
// instead, so the button keeps "Copy" and gains "Client ID", and a value
// TextBlock is never touched at all.
//
// Shared by the card row and the pane row (R4) so the two cannot drift.
void DescribeTrailing(FrameworkElement const& trailing, hstring const& label) {
  auto describe = [&label](FrameworkElement const& element) {
    // A TextBlock's name is its text, which is exactly what a screen-reader
    // user needs to hear - never touch it. That was the ValueRow regression.
    if (!element.try_as<Control>()) return;
    if (element.try_as<ToggleSwitch>()) {
      // A UrSwitchToggleStyle switch has empty On/Off content, so it has NO
      // name of its own - FullDescription supplements a name that is not there,
      // and the toggle vanished from the tree as an unnamed control. Verified
      // live: "Send me product updates" had no TogglePattern target to drive.
      // It needs the label AS its name.
      Automation::AutomationProperties::SetName(element, label);
      return;
    }
    // Buttons carry a VERB. FullDescription appends the object without
    // destroying the verb, which is what LabeledBy did.
    Automation::AutomationProperties::SetFullDescription(element, label);
  };
  describe(trailing);
  if (auto panel = trailing.try_as<Panel>()) {
    // ValueActionRow's trailing is a value + button stack: describe the button,
    // leave the value readable.
    for (auto const& child : panel.Children()) {
      if (auto element = child.try_as<FrameworkElement>()) describe(element);
    }
  }
}

Grid Row(Panel const& host, hstring const& label, hstring const& note,
         FrameworkElement const& trailing) {
  return Row(host, IconElement{nullptr}, label, note, trailing);
}

Grid Row(Panel const& host, IconElement const& leading, hstring const& label,
         hstring const& note, FrameworkElement const& trailing) {
  if (g_paneMode) {
    auto pane = kit::MakePaneTwoLineRow(leading, label, note);
    if (!note.empty()) {
      // what a setting does is read whole: its row grows with the lines, where a list's rows keep one height
      pane.note.TextWrapping(TextWrapping::Wrap);
      pane.note.TextTrimming(TextTrimming::None);
      pane.root.MinHeight(pane.root.Height());
      pane.root.Height(std::numeric_limits<double>::quiet_NaN());
      pane.root.Padding(ThicknessHelper::FromLengths(kit::kPaneInset, 4, kit::kPaneInset, 4));
    }
    if (trailing) {
      trailing.VerticalAlignment(VerticalAlignment::Center);
      DescribeTrailing(trailing, label);
      pane.trailing.Children().Append(trailing);
    }
    host.Children().Append(pane.root);
    // the grid with the row's columns, as a card's row gives (ValueActionRow widens
    // the last one); pane.trailing has no columns
    return pane.root.Child().as<Grid>();
  }
  Grid row;
  // the mark, when there is one, is a column of its own ahead of the label
  int32_t first = 0;
  if (leading) {
    ColumnDefinition mark;
    mark.Width(GridLength{0, GridUnitType::Auto});
    row.ColumnDefinitions().Append(mark);
    leading.VerticalAlignment(VerticalAlignment::Center);
    row.Children().Append(leading);
    first = 1;
  }
  ColumnDefinition left, right;
  left.Width(GridLength{1, GridUnitType::Star});
  right.Width(GridLength{0, GridUnitType::Auto});
  row.ColumnDefinitions().Append(left);
  row.ColumnDefinitions().Append(right);
  row.ColumnSpacing(12);

  StackPanel text;
  text.VerticalAlignment(VerticalAlignment::Center);
  text.Spacing(4);
  TextBlock labelBlock;
  labelBlock.Text(label);
  labelBlock.FontSize(14);
  labelBlock.TextWrapping(TextWrapping::Wrap);
  text.Children().Append(labelBlock);
  if (!note.empty()) {
    TextBlock noteBlock;
    noteBlock.Text(note);
    noteBlock.FontSize(12);
    noteBlock.TextWrapping(TextWrapping::Wrap);
    noteBlock.Foreground(colors::MutedBrush());
    text.Children().Append(noteBlock);
  }
  Grid::SetColumn(text, first);
  row.Children().Append(text);

  if (trailing) {
    Grid::SetColumn(trailing, first + 1);
    trailing.VerticalAlignment(VerticalAlignment::Center);
    DescribeTrailing(trailing, label);
    row.Children().Append(trailing);
  }
  host.Children().Append(row);
  return row;
}

ToggleSwitch ToggleRow(Panel const& host, hstring const& label, hstring const& note) {
  ToggleSwitch toggle;
  toggle.Style(Lookup(L"UrSwitchToggleStyle"));
  Row(host, label, note, toggle);
  return toggle;
}

Button ButtonRow(Panel const& host, hstring const& label, hstring const& note,
                 hstring const& action, bool danger) {
  return ButtonRow(host, IconElement{nullptr}, label, note, action, danger);
}

Button ButtonRow(Panel const& host, IconElement const& leading, hstring const& label,
                 hstring const& note, hstring const& action, bool danger) {
  Button button;
  button.Content(winrt::box_value(action));
  if (danger) button.Foreground(colors::DangerBrush());
  Row(host, leading, label, note, button);
  return button;
}

TextBlock ValueRow(Panel const& host, hstring const& label) {
  TextBlock value;
  value.FontSize(14);
  value.Foreground(colors::MutedBrush());
  value.TextTrimming(TextTrimming::CharacterEllipsis);
  // wide enough for the longest FieldState line, not just for a value
  value.MaxWidth(260);
  Row(host, label, hstring{}, value);
  return value;
}

TextBlock ValueActionRow(Panel const& host, hstring const& label, hstring const& action,
                         Button& outButton) {
  return ValueActionRow(host, IconElement{nullptr}, label, action, outButton);
}

TextBlock ValueActionRow(Panel const& host, IconElement const& leading, hstring const& label,
                         hstring const& action, Button& outButton) {
  Grid trailing;
  ColumnDefinition words, act;
  words.Width(GridLength{1, GridUnitType::Star});
  act.Width(GridLength{0, GridUnitType::Auto});
  trailing.ColumnDefinitions().Append(words);
  trailing.ColumnDefinitions().Append(act);
  trailing.ColumnSpacing(12);

  TextBlock value;
  value.FontSize(14);
  value.Foreground(colors::MutedBrush());
  value.TextTrimming(TextTrimming::CharacterEllipsis);
  value.HorizontalAlignment(HorizontalAlignment::Right);
  value.VerticalAlignment(VerticalAlignment::Center);
  trailing.Children().Append(value);

  outButton = Button();
  outButton.Content(winrt::box_value(action));
  Grid::SetColumn(outButton, 1);
  trailing.Children().Append(outButton);

  // half the row is theirs: in an Auto column nothing would ever give way
  auto columns = Row(host, leading, label, hstring{}, trailing).ColumnDefinitions();
  columns.GetAt(columns.Size() - 1).Width(GridLength{1, GridUnitType::Star});
  return value;
}

Button NavRow(Panel const& host, hstring const& label, TextBlock& outValue) {
  return NavRow(host, IconElement{nullptr}, label, outValue);
}

Button NavRow(Panel const& host, IconElement const& leading, hstring const& label,
              TextBlock& outValue) {
  if (g_paneMode) {
    auto pane = kit::MakePaneTwoLineRowButton(leading, label);
    outValue = pane.value;
    host.Children().Append(pane.root);
    return pane.root;
  }
  Button button;
  button.Style(Lookup(L"UrCardRowButtonStyle"));
  button.HorizontalAlignment(HorizontalAlignment::Stretch);
  button.HorizontalContentAlignment(HorizontalAlignment::Stretch);
  // N8: UrCardRowButtonStyle pads 12px, Row starts at 0, so a NavRow and a Row
  // in the SAME card were visibly out of line. Negative margin of the same 12
  // puts the content back on Row's left edge while leaving the hover/pressed
  // surface full-bleed, which is what a tappable row should look like.
  button.Margin(ThicknessHelper::FromLengths(-12, 0, -12, 0));

  Grid content;
  // the mark, when there is one, is a column of its own ahead of the label
  int32_t first = 0;
  if (leading) {
    ColumnDefinition mark;
    mark.Width(GridLength{0, GridUnitType::Auto});
    content.ColumnDefinitions().Append(mark);
    leading.VerticalAlignment(VerticalAlignment::Center);
    content.Children().Append(leading);
    first = 1;
  }
  ColumnDefinition c0, c1, c2;
  c0.Width(GridLength{1, GridUnitType::Star});
  c1.Width(GridLength{0, GridUnitType::Auto});
  c2.Width(GridLength{0, GridUnitType::Auto});
  content.ColumnDefinitions().Append(c0);
  content.ColumnDefinitions().Append(c1);
  content.ColumnDefinitions().Append(c2);
  content.ColumnSpacing(8);

  TextBlock labelBlock;
  labelBlock.Text(label);
  labelBlock.FontSize(14);
  labelBlock.VerticalAlignment(VerticalAlignment::Center);
  Grid::SetColumn(labelBlock, first);
  content.Children().Append(labelBlock);

  outValue = TextBlock();
  outValue.FontSize(14);
  outValue.Foreground(colors::MutedBrush());
  outValue.VerticalAlignment(VerticalAlignment::Center);
  outValue.TextTrimming(TextTrimming::CharacterEllipsis);
  outValue.MaxWidth(200);
  Grid::SetColumn(outValue, first + 1);
  content.Children().Append(outValue);

  FontIcon chevron;
  chevron.Glyph(L"\uE76C");  // ChevronRight, as the markup rows use
  chevron.FontSize(12);
  chevron.VerticalAlignment(VerticalAlignment::Center);
  // a row's arrow: the readable faint text (UrChevronIconStyle)
  chevron.Foreground(colors::FaintBrush());
  Grid::SetColumn(chevron, first + 2);
  content.Children().Append(chevron);

  button.Content(content);
  // A Button whose Content is a Grid has NO accessible name - it was absent
  // from the UIA tree as a button entirely, so a screen-reader user could not
  // reach Referral network, Blocked locations, Provider Identities or Manage
  // Subscription at all. Name it with the label it already shows.
  Automation::AutomationProperties::SetName(button, label);
  // ...and take the label and the chevron OUT of the tree, or the button's name
  // is read and then its own child repeats it. Per-element, not a subtree
  // sweep: outValue must stay readable, it is the row's data.
  Automation::AutomationProperties::SetAccessibilityView(
      labelBlock, Automation::Peers::AccessibilityView::Raw);
  Automation::AutomationProperties::SetAccessibilityView(
      chevron, Automation::Peers::AccessibilityView::Raw);
  host.Children().Append(button);
  return button;
}

void StatusLine(Panel const& host, TextBlock const& line) {
  Border box;
  box.Padding(ThicknessHelper::FromLengths(urnw::kit::kPaneInset, 8, urnw::kit::kPaneInset, 8));
  box.BorderBrush(colors::BorderBrush());
  box.BorderThickness(ThicknessHelper::FromLengths(0, 0, 0, 1));
  box.Child(line);
  auto apply = [box](TextBlock const& text) {
    box.Visibility(text.Text().empty() ? Visibility::Collapsed : Visibility::Visible);
  };
  apply(line);
  line.RegisterPropertyChangedCallback(
      TextBlock::TextProperty(),
      [apply](DependencyObject const& sender, DependencyProperty const&) {
        apply(sender.as<TextBlock>());
      });
  host.Children().Append(box);
}

void ApplyFieldState(TextBlock const& value, FieldState state, hstring const& loadedText) {
  if (!value) return;
  switch (state) {
    case FieldState::Loaded:
      value.Text(loadedText);
      value.Foreground(colors::MutedBrush());
      return;
    case FieldState::Loading:
      value.Text(Loc("loading"));
      value.Foreground(colors::FaintBrush());
      return;
    case FieldState::Empty:
      value.Text(Loc("none"));
      value.Foreground(colors::FaintBrush());
      return;
    case FieldState::NoSession:
      value.Text(Loc("please_login_to_urnetwork"));
      value.Foreground(colors::FaintBrush());
      return;
    case FieldState::NoDevice:
      // signed in, but the device controls are not attached yet
      value.Text(Loc("site_app_device_attaching"));
      value.Foreground(colors::FaintBrush());
      return;
    case FieldState::Failed:
      value.Text(Loc("something_went_wrong"));
      value.Foreground(colors::DangerBrush());
      return;
  }
}

void Divider(Panel const& host) {
  // Every pane row already ends in a hairline; a second one here draws a 2px
  // rule under one row in a list of otherwise identical rows.
  if (g_paneMode) return;
  Border line;
  line.Height(1);
  line.Background(colors::BorderBrush());
  host.Children().Append(line);
}

void CopyToClipboard(std::string const& text) {
  winrt::Windows::ApplicationModel::DataTransfer::DataPackage package;
  package.SetText(H(text));
  winrt::Windows::ApplicationModel::DataTransfer::Clipboard::SetContent(package);
}

// The royal-welcome panel: the crowned frog in gold plus confirmation copy
// (the referral king-frog moment, matching the ur.io referral panel and the
// android/apple sheets).
StackPanel MakeRoyalWelcomePanel(double minWidth) {
  StackPanel panel;
  panel.Spacing(12);
  panel.MinWidth(minWidth);

  Image frog;
  winrt::Microsoft::UI::Xaml::Media::Imaging::BitmapImage bitmap{
      winrt::Windows::Foundation::Uri{L"ms-appx:///Assets/ReferralFrog.png"}};
  frog.Source(bitmap);
  frog.Width(108);
  frog.Height(108);
  frog.HorizontalAlignment(HorizontalAlignment::Center);
  panel.Children().Append(frog);

  TextBlock title;
  title.Text(Loc("referral_royal_welcome"));
  title.FontSize(24);
  title.TextWrapping(TextWrapping::Wrap);
  title.TextAlignment(TextAlignment::Center);
  title.Foreground(colors::ReferralGoldLightBrush());
  panel.Children().Append(title);

  // what each side gets, from the sdk's referral snapshot (a link shows this,
  // so there is one): this network the referred bonus, the friend the bonus
  // per referral
  const std::optional<urnet::ReferralSnapshot> referral = urnw::pages::Balance().Referral();
  TextBlock detail;
  detail.Text(hstring{urnw::Format("referral_royal_welcome_bonuses",
                                   referral ? referral->referred_bonus_gib_per_day : 0,
                                   referral ? referral->bonus_gib_per_day : 0)});
  detail.TextWrapping(TextWrapping::Wrap);
  detail.TextAlignment(TextAlignment::Center);
  panel.Children().Append(detail);

  return panel;
}

ContentDialog MakeSheet(XamlRoot const& root, hstring const& title,
                        dismiss::Dismissal dismissal) {
  ContentDialog dialog;
  dialog.XamlRoot(root);
  dialog.Title(winrt::box_value(title));
  dialog.CloseButtonText(Loc("close"));
  dialog.Background(colors::SheetBrush());
  // a dialog is hosted outside the window's tree: it takes the theme itself
  theme::Track(dialog);
  dismiss::CloseOnDismiss(dialog, std::move(dismissal));
  return dialog;
}

}  // namespace rows

using namespace rows;

// ---- DeviceNameSheet -------------------------------------------------------

std::shared_ptr<DeviceNameSheet> DeviceNameSheet::Create(
    XamlRoot const& root, SdkHost& sdk, std::string const& current,
    std::function<void(std::string)> onSaved) {
  auto sheet = std::shared_ptr<DeviceNameSheet>(new DeviceNameSheet(sdk, std::move(onSaved)));
  sheet->Build(root, current);
  return sheet;
}

void DeviceNameSheet::Build(XamlRoot const& root, std::string const& current) {
  dialog_ = MakeSheet(root, Loc("edit_device_name"));
  dialog_.PrimaryButtonText(Loc("save"));
  dialog_.CloseButtonText(Loc("cancel"));
  dialog_.DefaultButton(ContentDialogButton::Primary);

  StackPanel content;
  content.MinWidth(360);
  content.Spacing(8);

  nameBox_ = TextBox();
  nameBox_.Style(Lookup(L"UrTextInputStyle"));
  nameBox_.Header(winrt::box_value(Loc("device_name")));
  nameBox_.Text(H(current));
  content.Children().Append(nameBox_);

  errorText_ = TextBlock();
  errorText_.FontSize(12);
  errorText_.TextWrapping(TextWrapping::Wrap);
  errorText_.Foreground(colors::DangerBrush());
  errorText_.Visibility(Visibility::Collapsed);
  content.Children().Append(errorText_);

  dialog_.Content(content);
  dialog_.PrimaryButtonClick(
      [weak = weak_from_this()](auto const&, ContentDialogButtonClickEventArgs const& args) {
        args.Cancel(true);  // Submit decides whether the sheet closes
        if (auto self = weak.lock()) self->Submit();
      });

  if (!sdk_.IsLoggedIn()) {
    nameBox_.IsEnabled(false);
    dialog_.IsPrimaryButtonEnabled(false);
    ApplyFieldState(errorText_, FieldState::NoSession);
    errorText_.Visibility(Visibility::Visible);
  }
}

void DeviceNameSheet::Submit() {
  if (saving_ || !sdk_.IsLoggedIn()) return;
  const std::string name = Trim(Narrow(nameBox_.Text().c_str()));
  if (name.empty()) return;  // the save button is the affordance; an empty name is a no-op

  saving_ = true;
  dialog_.IsPrimaryButtonEnabled(false);
  errorText_.Visibility(Visibility::Collapsed);

  urnet::DeviceSetNameArgs args;
  args.device_name = name;
  // device_id stays unset: the server names the client this JWT was issued to,
  // which is the row's meaning ("this device"). iOS passes the id it resolved
  // from getNetworkClients; we do the same when we could resolve one, and the
  // settings page passes it in through `current` only for display.
  auto queue = dialog_.DispatcherQueue();
  auto weak = weak_from_this();
  sdk_.api().deviceSetName(
      args, [queue, weak, name](std::optional<urnet::DeviceSetNameResult> result,
                                std::optional<std::string> err) {
        const std::string error = CallFailureMessage(result, err, "error_updating_device_name");
        queue.TryEnqueue([weak, error, name] {
          if (auto self = weak.lock()) self->ApplyResult(error.empty(), error, name);
        });
      });
}

void DeviceNameSheet::ApplyResult(bool ok, std::string const& error, std::string const& name) {
  saving_ = false;
  dialog_.IsPrimaryButtonEnabled(true);
  if (ok) {
    if (onSaved_) onSaved_(name);
    dialog_.Hide();
    return;
  }
  // the server's refusal as it wrote it, or the line for the call's failure
  // (CallFailureMessage), else the shipped "error updating the device name"
  errorText_.Text(error.empty() ? Loc("error_updating_device_name") : H(error));
  errorText_.Visibility(Visibility::Visible);
}

// ---- AuthCodeSheet ---------------------------------------------------------

std::shared_ptr<AuthCodeSheet> AuthCodeSheet::Create(XamlRoot const& root, SdkHost& sdk) {
  auto sheet = std::shared_ptr<AuthCodeSheet>(new AuthCodeSheet(sdk));
  sheet->Build(root);
  return sheet;
}

void AuthCodeSheet::Build(XamlRoot const& root) {
  dialog_ = MakeSheet(root, Loc("auth_code_create"));

  StackPanel content;
  content.MinWidth(380);
  content.Spacing(12);

  Supporting(content, Loc("created_auth_codes_expire_after_5_minutes"));

  StackPanel actionRow;
  actionRow.Orientation(Orientation::Horizontal);
  actionRow.Spacing(8);
  createButton_ = Button();
  createButton_.Content(winrt::box_value(Loc("site_app_create_auth_code")));
  createButton_.Style(Lookup(L"UrPrimaryButtonStyle"));
  createButton_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->Create();
  });
  actionRow.Children().Append(createButton_);
  ring_ = ProgressRing();
  ring_.Width(16);
  ring_.Height(16);
  ring_.IsActive(false);
  ring_.Visibility(Visibility::Collapsed);
  ring_.VerticalAlignment(VerticalAlignment::Center);
  actionRow.Children().Append(ring_);
  content.Children().Append(actionRow);
  // "Still working" under Create while the create runs long
  content.Children().Append(stillWorking_.Line());

  // The code itself, revealed only after a successful create.
  codePanel_ = StackPanel();
  codePanel_.Spacing(8);
  codePanel_.Visibility(Visibility::Collapsed);
  codeText_ = TextBlock();
  codeText_.FontSize(14);
  codeText_.FontFamily(Media::FontFamily(L"Consolas"));
  codeText_.TextWrapping(TextWrapping::Wrap);
  codeText_.IsTextSelectionEnabled(true);
  codePanel_.Children().Append(codeText_);
  Button copyButton;
  copyButton.Content(winrt::box_value(Loc("copy_auth_code")));
  copyButton.HorizontalAlignment(HorizontalAlignment::Left);
  copyButton.Click([weak = weak_from_this()](auto const&, auto const&) {
    auto self = weak.lock();
    if (!self || self->code_.empty()) return;
    // the WHOLE code, not the abbreviated form on screen (apple AuthCodeCreate)
    CopyToClipboard(self->code_);
    self->statusText_.Text(Loc("site_app_copied"));
    self->statusText_.Foreground(colors::MutedBrush());
    self->statusText_.Visibility(Visibility::Visible);
  });
  codePanel_.Children().Append(copyButton);
  content.Children().Append(codePanel_);

  // One line carrying "created" / "copied" / the failure. iOS has no failure
  // surface here at all  -  createAuthCode() only prints  -  so a rejected create
  // is invisible there. It is not here.
  statusText_ = TextBlock();
  statusText_.FontSize(12);
  statusText_.TextWrapping(TextWrapping::Wrap);
  statusText_.Visibility(Visibility::Collapsed);
  content.Children().Append(statusText_);

  dialog_.Content(content);

  // With no session the create would 401 and, before this, did so silently:
  // the button was live, the click produced nothing at all.
  if (!sdk_.IsLoggedIn()) {
    createButton_.IsEnabled(false);
    ApplyFieldState(statusText_, FieldState::NoSession);
    statusText_.Visibility(Visibility::Visible);
  }
}

void AuthCodeSheet::Create() {
  if (creating_ || !sdk_.IsLoggedIn()) return;
  creating_ = true;
  createButton_.IsEnabled(false);
  ring_.IsActive(true);
  ring_.Visibility(Visibility::Visible);
  statusText_.Visibility(Visibility::Collapsed);
  // the create is keyed: the sdk retries it for up to a minute, and the
  // sheet says it is still working after a while (owner decision 8)
  stillWorking_.Start();

  urnet::AuthCodeCreateArgs args;
  args.duration_minutes = 5;  // matches the "expire after 5 minutes" caption
  args.uses = 1;

  auto queue = dialog_.DispatcherQueue();
  auto weak = weak_from_this();
  sdk_.api().authCodeCreate(args, [queue, weak](std::optional<urnet::AuthCodeCreateResult> result,
                                                std::optional<std::string> err) {
    // The limit is its own field on the error, and its own shipped string: "you
    // asked too often" is a different situation from "the call failed".
    const bool limitExceeded = result && result->error &&
                               result->error->auth_code_limit_exceeded.value_or(false);
    const std::string code =
        result && result->auth_code ? *result->auth_code : std::string();
    // the call's own failure by the sdk's kind, read here as the callback
    // runs; its text is the log's, never the sheet's (owner decision 5)
    if (err) LogWarn("auth code: the create failed: {}", *err);
    const callwords::Words status = authcode::StatusFor(
        callwords::AnswerOf(result, err, apierror::FailureOf(err)), limitExceeded, !code.empty());
    queue.TryEnqueue([weak, code, status] {
      if (auto self = weak.lock()) self->ApplyResult(code, status);
    });
  });
}

void AuthCodeSheet::ApplyResult(std::string const& code, callwords::Words const& status) {
  creating_ = false;
  createButton_.IsEnabled(true);
  ring_.IsActive(false);
  ring_.Visibility(Visibility::Collapsed);
  stillWorking_.Stop();

  if (status.failed) {
    statusText_.Text(status.text.empty() ? Loc(callwords::KeyOr(status, authcode::kScreenKey))
                                         : H(status.text));
    statusText_.Foreground(colors::DangerBrush());
    statusText_.Visibility(Visibility::Visible);
    return;
  }

  code_ = code;
  // Abbreviated on screen (first 6 ... last 6), whole on copy  -  apple's
  // AuthCodeCreate confirmation dialog shows exactly this shape, so a shoulder
  // surfer near the screen does not get a usable credential.
  std::string shown = code_;
  if (code_.size() > 14) {
    shown = code_.substr(0, 6) + "..." + code_.substr(code_.size() - 6);
  }
  codeText_.Text(H(shown));
  codePanel_.Visibility(Visibility::Visible);
  statusText_.Text(Loc("auth_code_created"));
  statusText_.Foreground(colors::MutedBrush());
  statusText_.Visibility(Visibility::Visible);
}

namespace {

// The SDK side of the conversion. Every answer is marshalled onto the dialog's
// queue; one that arrives after the sheet is gone is dropped by `alive_`.
class SdkGuestConversionSession : public GuestConversionSession {
 public:
  // `balance` is null for Settings' AddAuthSheet: that network was never a
  // guest, so there is no guest state to lift after the add.
  SdkGuestConversionSession(SdkHost& sdk, SubscriptionBalanceStore* balance,
                            winrt::Microsoft::UI::Dispatching::DispatcherQueue queue)
      : sdk_(sdk), balance_(balance), queue_(std::move(queue)) {}
  ~SdkGuestConversionSession() override { *alive_ = false; }

  void AddSignIn(std::string const& userAuth, std::string const& password,
                 std::function<void(std::string error)> done) override {
    urnet::AddAuthArgs args;
    args.user_auth = userAuth;
    args.password = password;
    sdk_.api().addAuth(args, [queue = queue_, alive = alive_, done = std::move(done)](
                                 std::optional<urnet::AddAuthResult> result,
                                 std::optional<std::string> err) {
      std::string error = CallFailureMessage(result, err, "something_went_wrong");
      queue.TryEnqueue([alive, done, error] {
        if (*alive) done(error);
      });
    });
  }

  void RefreshJwt() override {
    if (balance_) sdk_.RefreshJwt();
  }

  void RefreshBalance() override {
    if (balance_) balance_->Refresh();
  }

  void SendCode(std::string const& userAuth,
                std::function<void(VerifySendNotice notice)> done) override {
    sdk_.ResendVerifyCode(userAuth, [queue = queue_, alive = alive_,
                                     done = std::move(done)](VerifySendNotice notice) {
      queue.TryEnqueue([alive, done, notice] {
        if (*alive) done(notice);
      });
    });
  }

  // authVerify without SdkHost::VerifyCode's sign-in: the returned jwt is for
  // this same network, and the session already holds one. The server still
  // mints a session for it, so the account's session cap can refuse it: this
  // signed-in device then says so with its own way to free one
  // (sessions_limit_reached), not the sdk's English. Any other failure has the
  // verify step's line (AddedSignInVerifyMessage).
  void VerifyCode(std::string const& userAuth, std::string const& code,
                  std::function<void(std::string error)> done) override {
    urnet::AuthVerifyArgs args;
    args.user_auth = userAuth;
    args.verify_code = code;
    sdk_.api().authVerify(args, [queue = queue_, alive = alive_, done = std::move(done)](
                                    std::optional<urnet::AuthVerifyResult> result,
                                    std::optional<std::string> err) {
      std::string error = result && result->error && urnw::sessionlimit::LimitReached(result->error->code)
                              ? Narrow(Localized("sessions_limit_reached"))
                              : AddedSignInVerifyMessage(result, err);
      queue.TryEnqueue([alive, done, error] {
        if (*alive) done(error);
      });
    });
  }

 private:
  SdkHost& sdk_;
  SubscriptionBalanceStore* balance_;
  winrt::Microsoft::UI::Dispatching::DispatcherQueue queue_;
  std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

// The SDK side of adding Google, Apple, Microsoft, X or a wallet (AddSignIn.h).
// SdkHost produces the credential under an add-owned flow; this posts it to addAuth on
// the current network. Nothing here signs in, refreshes or replaces the jwt.
// Every answer is marshalled onto the dialog's queue; one that arrives after
// the sheet is gone is dropped by `alive_`.
class SdkAddSignInSession : public add_sign_in::AddSignInSession {
 public:
  SdkAddSignInSession(SdkHost& sdk, winrt::Microsoft::UI::Dispatching::DispatcherQueue queue)
      : sdk_(sdk), queue_(std::move(queue)) {}
  ~SdkAddSignInSession() override { *alive_ = false; }

  void ProviderToken(std::string_view provider,
                     std::function<void(std::string, std::string)> done) override {
    sdk_.SsoTokenForAdd(std::string(provider), [queue = queue_, alive = alive_, done = std::move(done)](
                                                   std::string idToken, std::string error) {
      queue.TryEnqueue([alive, done, idToken, error] {
        if (*alive) done(idToken, error);
      });
    });
  }

  void SignWallet(add_sign_in::WalletChain chain, std::string_view walletId,
                  std::function<void(add_sign_in::WalletSignature, std::string)> done) override {
    auto answer = [queue = queue_, alive = alive_, done = std::move(done)](
                      std::string address, std::string signature, std::string message,
                      std::string error) {
      queue.TryEnqueue([alive, done, address, signature, message, error] {
        if (*alive) done(add_sign_in::WalletSignature{address, signature, message}, error);
      });
    };
    if (chain == add_sign_in::WalletChain::Solana) {
      const auto provider = walletId == add_sign_in::kSolanaSolflare
                                ? WalletConnect::Provider::Solflare
                                : WalletConnect::Provider::Phantom;
      sdk_.SignSolanaForAdd(provider, std::move(answer));
      return;
    }
    sdk_.SignBittensorForAdd(std::string(walletId), std::move(answer));
  }

  void AddAuth(add_sign_in::AddAuthBody const& body,
               std::function<void(std::string)> done) override {
    urnet::AddAuthArgs args;
    args.user_auth = body.user_auth;
    args.password = body.password;
    args.auth_jwt = body.auth_jwt;
    args.auth_jwt_type = body.auth_jwt_type;
    if (body.wallet_auth) {
      urnet::WalletAuthArgs wallet;
      wallet.blockchain = body.wallet_auth->blockchain;
      wallet.wallet_address = body.wallet_auth->address;
      wallet.wallet_signature = body.wallet_auth->signature;
      wallet.wallet_message = body.wallet_auth->message;
      args.wallet_auth = wallet;
    }
    // the auth type the method is listed as, for the list's re-read
    const std::string authType = signinmethod::AuthTypeOfAdd(
        body.auth_jwt_type.value_or(std::string()),
        body.wallet_auth ? body.wallet_auth->blockchain : std::string());
    // the identity token and the signature are credentials; nothing logs args
    sdk_.api().addAuth(args, [queue = queue_, alive = alive_, done = std::move(done), sdk = &sdk_,
                              authType](std::optional<urnet::AddAuthResult> result,
                                        std::optional<std::string> err) {
      // the change's failure, read here: the refusal's words, the call's kind
      // (SignInMethodChange.h), never the call's text
      signinmethod::Failure failure;
      if (result && result->error) {
        failure.refused = true;
        failure.refusalMessage = callwords::MessageOf(result->error->message);
        failure.refusalWords = urnet::signInRefusalText(failure.refusalMessage);
      } else if (err || !result) {
        if (err) LogWarn("settings: adding a sign-in method failed: {}", *err);
        failure.kind = err ? apierror::FailureOf(err).kind : std::string(apierror::kFailed);
        failure.callText = err.value_or(std::string());
      }
      std::string error;
      if (failure.refused || !failure.kind.empty()) {
        const signinmethod::Words words =
            signinmethod::WordsFor(signinmethod::Change::Add, failure);
        if (words.recheck && sdk->apiReady()) {
          // the call may have added it: the list read again tells, and only
          // a list without it says it couldn't confirm (SignInMethodChange.h)
          sdk->api().getNetworkUser([queue, alive, done, authType](
                                        std::optional<urnet::GetNetworkUserResult> user,
                                        std::optional<std::string> userErr) {
            const bool read = !userErr && user && !user->error && user->network_user;
            bool listed = false;
            if (read && !authType.empty()) {
              auto const& networkUser = *user->network_user;
              listed = networkUser.auth_type == authType;
              if (networkUser.auth_types) {
                for (auto const& type : *networkUser.auth_types) listed = listed || type == authType;
              }
            }
            const signinmethod::Words reread =
                signinmethod::WordsAfterReread(signinmethod::Change::Add, read, listed);
            const std::string line = reread.key ? Narrow(Localized(reread.key)) : std::string();
            queue.TryEnqueue([alive, done, line] {
              if (*alive) done(line);
            });
          });
          return;
        }
        error = !words.text.empty() ? words.text
                                    : Narrow(Localized(words.key ? words.key : "something_went_wrong"));
      }
      queue.TryEnqueue([alive, done, error] {
        if (*alive) done(error);
      });
    });
  }

  void Cancel() override { sdk_.CancelAddSignIn(); }

  std::string RefusalText(std::string const& message) override {
    return urnet::signInRefusalText(message);
  }

 private:
  SdkHost& sdk_;
  winrt::Microsoft::UI::Dispatching::DispatcherQueue queue_;
  std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};


// The last code send's outcome under the code field: a sent code muted, a
// failure or a counting-down rate limit as an error, nothing for none.
void ShowSendNotice(TextBlock const& text, std::optional<VerifySendNotice> const& notice) {
  if (!notice) {
    text.Text(hstring{});
    return;
  }
  hstring message;
  switch (notice->kind) {
    case VerifySendNoticeKind::Sent:
    case VerifySendNoticeKind::SendFailed:
      message = Loc(VerifySendNoticeKey(*notice));
      break;
    case VerifySendNoticeKind::RateLimited:
      message = hstring{Plural(VerifySendNoticeKey(*notice), notice->minutes)};
      break;
    case VerifySendNoticeKind::ServerMessage:
      message = H(notice->message);
      break;
  }
  text.Text(message);
  text.Foreground(notice->kind == VerifySendNoticeKind::Sent ? colors::MutedBrush()
                                                             : colors::DangerBrush());
}

// A one-second repeating timer that re-renders while a rate limit counts down
// (RunCooldownTimer starts and stops it).
winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer MakeCooldownTimer(
    winrt::Microsoft::UI::Dispatching::DispatcherQueue const& queue, std::function<void()> render) {
  auto timer = queue.CreateTimer();
  timer.Interval(std::chrono::seconds(1));
  timer.IsRepeating(true);
  timer.Tick([render = std::move(render)](auto const&, auto const&) { render(); });
  return timer;
}

void RunCooldownTimer(winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer const& timer,
                      GuestConversion const& conversion) {
  if (!timer) return;
  if (conversion.CoolingDown()) {
    if (!timer.IsRunning()) timer.Start();
  } else if (timer.IsRunning()) {
    timer.Stop();
  }
}

// An email change refusal (urnet::AuthEmailChangeError's code and message) in
// this app's words: each code the sdk names has its line, and a code this
// build does not know shows the server's message.
hstring EmailChangeErrorText(std::string const& code, std::string const& message) {
  static constexpr struct {
    const char* code;
    const char* text;
  } kLines[] = {
      {urnet::AuthEmailChangeErrorCodeOwnerOnly, "email_change_sign_in_required"},
      {urnet::AuthEmailChangeErrorCodeNoEmail, "email_change_no_email"},
      {urnet::AuthEmailChangeErrorCodeEmailUnverified, "email_change_email_unverified"},
      {urnet::AuthEmailChangeErrorCodeInvalidEmail, "email_change_invalid_email"},
      {urnet::AuthEmailChangeErrorCodeSameEmail, "email_change_same_email"},
      {urnet::AuthEmailChangeErrorCodeEmailInUse, "email_change_email_in_use"},
      {urnet::AuthEmailChangeErrorCodeRateLimited, "account_too_many_tries"},
      {urnet::AuthEmailChangeErrorCodeSendFailed, "account_code_send_failed"},
      {urnet::AuthEmailChangeErrorCodeNoChange, "email_change_expired"},
      {urnet::AuthEmailChangeErrorCodeCodeInvalid, "account_code_invalid"},
      {urnet::AuthEmailChangeErrorCodeTooManyTries, "email_change_too_many_tries"},
  };
  for (auto const& line : kLines) {
    if (code == line.code) return Loc(line.text);
  }
  return message.empty() ? Loc("something_went_wrong") : H(message);
}

// A field for an emailed confirmation code (the email change's two, the payout
// wallet disconnect's), with the numeric keyboard where there is one; its
// sheet gives it its label.
TextBox MakeCodeBox() {
  TextBox box;
  box.Style(Lookup(L"UrTextInputStyle"));
  winrt::Microsoft::UI::Xaml::Input::InputScope scope;
  winrt::Microsoft::UI::Xaml::Input::InputScopeName number;
  number.NameValue(winrt::Microsoft::UI::Xaml::Input::InputScopeNameValue::Number);
  scope.Names().Append(number);
  box.InputScope(scope);
  return box;
}

// A payout wallet disconnect refusal (urnet::SnWalletDisconnectError's code
// and message) in this app's words. no_wallet is not one: the sheet closes and
// the card reads the wallet again. owner_only and a code this build does not
// know show the server's message.
hstring WalletDisconnectErrorText(std::string const& code, std::string const& message) {
  static constexpr struct {
    const char* code;
    const char* text;
  } kLines[] = {
      {urnet::SnWalletDisconnectErrorCodeConsentInForce, "wallet_disconnect_consent_in_force"},
      {urnet::SnWalletDisconnectErrorCodeEmailRequired, "wallet_disconnect_email_required"},
      {urnet::SnWalletDisconnectErrorCodeRateLimited, "account_too_many_tries"},
      {urnet::SnWalletDisconnectErrorCodeSendFailed, "account_code_send_failed"},
      {urnet::SnWalletDisconnectErrorCodeCodeInvalid, "account_code_invalid"},
      {urnet::SnWalletDisconnectErrorCodeCodeExpired, "account_code_expired"},
  };
  for (auto const& line : kLines) {
    if (code == line.code) return Loc(line.text);
  }
  return message.empty() ? Loc("something_went_wrong") : H(message);
}

}  // namespace

// ---- AddAuthSheet ----------------------------------------------------------

std::shared_ptr<AddAuthSheet> AddAuthSheet::Create(XamlRoot const& root, SdkHost& sdk,
                                                   std::function<void()> onChanged) {
  auto sheet = std::shared_ptr<AddAuthSheet>(new AddAuthSheet(sdk, std::move(onChanged)));
  sheet->Build(root);
  return sheet;
}

AddAuthSheet::~AddAuthSheet() {
  if (cooldownTimer_) cooldownTimer_.Stop();
  // a browser or wallet step still open is answered and dropped
  if (add_ && add_->Busy()) add_->Cancel();
  // the flows go first: they drop their answers before the sessions go
  add_.reset();
  addSession_.reset();
  conversion_.reset();
  session_.reset();
}

void AddAuthSheet::Build(XamlRoot const& root) {
  dialog_ = MakeSheet(root, Loc("add_a_sign_in_method"));
  dialog_.CloseButtonText(Loc("cancel"));
  dialog_.DefaultButton(ContentDialogButton::Primary);
  session_ = std::make_unique<SdkGuestConversionSession>(sdk_, nullptr, dialog_.DispatcherQueue());
  conversion_ = std::make_unique<GuestConversion>(*session_);
  addSession_ = std::make_unique<SdkAddSignInSession>(sdk_, dialog_.DispatcherQueue());
  add_ = std::make_unique<add_sign_in::AddSignInFlow>(*addSession_);

  StackPanel content;
  content.MinWidth(380);
  content.Spacing(12);

  // ---- the method: the same options and order as every app and ur.io ----
  // The options are RenderMethods': the single sign-on stack's providers, then
  // a wallet and an email (add_sign_in::kMethods are every one of them).
  methodPicker_ = RadioButtons();
  methodPicker_.Header(winrt::box_value(Loc("method")));
  // Up to six options do not fit one row of radio buttons (each at least 120
  // wide) in the sheet. Two columns, filled down: the providers, then a wallet
  // and an email.
  methodPicker_.MaxColumns(2);
  methodPicker_.SelectionChanged([weak = weak_from_this()](IInspectable const&,
                                                           SelectionChangedEventArgs const&) {
    auto self = weak.lock();
    if (!self) return;
    const int index = self->methodPicker_.SelectedIndex();
    if (index < 0 || static_cast<int>(self->methods_.size()) <= index) return;
    self->SelectMethod(self->methods_[index]);
  });
  content.Children().Append(methodPicker_);

  // ---- Google / Apple / Microsoft / X: the provider's web flow in the browser ----
  providerPanel_ = StackPanel();
  providerPanel_.Spacing(12);
  providerHint_ = Supporting(providerPanel_, hstring{});
  // the sign-in screen's single sign-on button for each provider (SsoButton.h),
  // of the one look they share; Render shows the selected method's
  for (sso::Provider provider : sso::kProviders) {
    kit::SsoButton button(provider);
    button.Root().Click([weak = weak_from_this()](auto const&, auto const&) {
      auto self = weak.lock();
      if (!self || !self->sdk_.IsLoggedIn()) return;
      self->browserHint_ = hstring{};
      self->add_->StartProvider(self->method_);
    });
    button.Root().Visibility(Visibility::Collapsed);
    providerPanel_.Children().Append(button.Root());
    providerButtons_.push_back(button);
  }
  content.Children().Append(providerPanel_);

  // ---- a wallet: Solana (Phantom / Solflare) or Bittensor (the chooser) ----
  walletPanel_ = StackPanel();
  walletPanel_.Spacing(8);
  for (int c = 0; c < add_sign_in::kWalletChainCount; ++c) {
    const add_sign_in::WalletChain chain = add_sign_in::kWalletChains[c];
    TextBlock heading;
    heading.Text(Loc(std::string(add_sign_in::WalletChainLabelKey(chain))));
    walletPanel_.Children().Append(heading);
    Supporting(walletPanel_, Loc(std::string(add_sign_in::WalletChainHintKey(chain))));
    // Solana: the login page's two wallets; Bittensor: the shared chooser's
    std::vector<std::pair<std::string, hstring>> wallets;
    if (chain == add_sign_in::WalletChain::Solana) {
      wallets.emplace_back(std::string(add_sign_in::kSolanaPhantom), Loc("phantom"));
      wallets.emplace_back(std::string(add_sign_in::kSolanaSolflare), Loc("solflare"));
    } else {
      for (int i = 0; i < bittensor::kChooserWalletCount; ++i) {
        const std::string walletId(bittensor::kChooserWallets[i]);
        wallets.emplace_back(walletId, H(urnet::bittensorWalletDisplayName(walletId)));
      }
    }
    for (auto const& [walletId, name] : wallets) {
      StackPanel label;
      TextBlock nameText;
      nameText.Text(name);
      label.Children().Append(nameText);
      const std::string hintKey =
          chain == add_sign_in::WalletChain::Bittensor ? bittensor::ChooserHintKey(walletId) : std::string();
      if (!hintKey.empty()) {
        TextBlock hint;
        hint.Text(Loc(hintKey));
        hint.Opacity(0.7);
        hint.FontSize(12);
        hint.TextWrapping(TextWrapping::Wrap);
        label.Children().Append(hint);
      }
      Button button;
      button.HorizontalAlignment(HorizontalAlignment::Stretch);
      button.HorizontalContentAlignment(HorizontalAlignment::Left);
      button.Content(label);
      button.Click([weak = weak_from_this(), chain, walletId = walletId](auto const&, auto const&) {
        if (auto self = weak.lock()) self->StartWallet(chain, walletId);
      });
      walletButtons_.push_back(button);
      walletPanel_.Children().Append(button);
    }
  }
  content.Children().Append(walletPanel_);

  statusText_ = TextBlock();
  statusText_.FontSize(12);
  statusText_.TextWrapping(TextWrapping::Wrap);
  statusText_.Foreground(colors::MutedBrush());
  content.Children().Append(statusText_);

  // ---- email or phone: the sign-in to add ----
  signInPanel_ = StackPanel();
  signInPanel_.Spacing(12);
  authBox_ = TextBox();
  authBox_.Style(Lookup(L"UrTextInputStyle"));
  authBox_.Header(winrt::box_value(Loc("your_email")));
  authBox_.TextChanged([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->Render();
  });
  dismiss::KeepDraft(dialog_, "add-sign-in", authBox_);
  signInPanel_.Children().Append(authBox_);
  passwordBox_ = PasswordBox();
  passwordBox_.Style(Lookup(L"UrPasswordInputStyle"));
  passwordBox_.Header(winrt::box_value(Loc("password_label")));
  passwordBox_.PasswordChanged([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->Render();
  });
  signInPanel_.Children().Append(passwordBox_);
  Supporting(signInPanel_, Loc("password_must_be_at_least_12_characters_long"));
  content.Children().Append(signInPanel_);

  // ---- page 2: verify the added email or phone ----
  codePanel_ = StackPanel();
  codePanel_.Spacing(12);
  Supporting(codePanel_, Loc("verify_explanation"));
  codeBox_ = TextBox();
  codeBox_.Style(Lookup(L"UrTextInputStyle"));
  codeBox_.Header(winrt::box_value(Loc("verify_input_label")));
  codeBox_.TextChanged([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->Render();
  });
  codePanel_.Children().Append(codeBox_);
  noticeText_ = TextBlock();
  noticeText_.FontSize(12);
  noticeText_.TextWrapping(TextWrapping::Wrap);
  codePanel_.Children().Append(noticeText_);
  content.Children().Append(codePanel_);

  errorText_ = TextBlock();
  errorText_.FontSize(12);
  errorText_.TextWrapping(TextWrapping::Wrap);
  errorText_.Foreground(colors::DangerBrush());
  errorText_.Visibility(Visibility::Collapsed);
  content.Children().Append(errorText_);

  ScrollViewer scroller;
  scroller.Content(content);
  dialog_.Content(scroller);
  dialog_.PrimaryButtonClick(
      [weak = weak_from_this()](auto const&, ContentDialogButtonClickEventArgs const& args) {
        args.Cancel(true);  // the flow closes the dialog once the code is verified
        auto self = weak.lock();
        if (!self) return;
        if (self->conversion_->Step() == GuestConversionStep::EnterSignIn) {
          // only the email method has the Add button
          if (self->method_ != add_sign_in::Method::Email || !self->sdk_.IsLoggedIn()) return;
          self->conversion_->SubmitSignIn(Narrow(self->authBox_.Text().c_str()),
                                          Narrow(self->passwordBox_.Password().c_str()),
              urnet::passwordLongEnough(Narrow(self->passwordBox_.Password().c_str())));
        } else {
          self->conversion_->SubmitCode(Narrow(self->codeBox_.Text().c_str()));
        }
      });
  dialog_.SecondaryButtonClick(
      [weak = weak_from_this()](auto const&, ContentDialogButtonClickEventArgs const& args) {
        args.Cancel(true);
        if (auto self = weak.lock()) self->conversion_->Resend();
      });
  cooldownTimer_ = MakeCooldownTimer(dialog_.DispatcherQueue(), [weak = weak_from_this()] {
    if (auto self = weak.lock()) self->Render();
  });
  conversion_->on_changed = [weak = weak_from_this()] {
    if (auto self = weak.lock()) self->Render();
  };
  add_->on_changed = [weak = weak_from_this()] {
    auto self = weak.lock();
    if (!self) return;
    // the browser or the wallet answered: its status line is done
    if (!self->add_->Busy()) self->browserHint_ = hstring{};
    self->Render();
  };
  // the sign-on stack is the sdk's default, as on the sign-in screen: the
  // sheet asks the api nothing when it opens
  RenderMethods();
  Render();
}

void AddAuthSheet::RenderMethods() {
  std::vector<add_sign_in::Method> methods =
      add_sign_in::SheetMethods(SdkHost::SignInStack());
  if (methods == methods_) return;
  methods_ = std::move(methods);
  // A provider the stack does not list is not offered: a step of it still
  // open is abandoned, and the sheet is back on its default method.
  if (std::find(methods_.begin(), methods_.end(), method_) == methods_.end()) {
    if (add_->Busy()) add_->Cancel();
    browserHint_ = hstring{};
    method_ = add_sign_in::kDefaultMethod;
  }
  methodPicker_.Items().Clear();
  int selected = 0;
  for (size_t i = 0; i < methods_.size(); ++i) {
    methodPicker_.Items().Append(
        winrt::box_value(Loc(std::string(add_sign_in::MethodLabelKey(methods_[i])))));
    if (methods_[i] == method_) selected = static_cast<int>(i);
  }
  methodPicker_.SelectedIndex(selected);
}

void AddAuthSheet::SelectMethod(add_sign_in::Method method) {
  if (method == method_) return;
  // a browser or wallet step for the previous method is abandoned
  if (add_->Busy()) add_->Cancel();
  browserHint_ = hstring{};
  method_ = method;
  Render();
}

void AddAuthSheet::StartWallet(add_sign_in::WalletChain chain, std::string const& walletId) {
  if (!sdk_.IsLoggedIn() || add_->Busy()) return;
  // Talisman and TAO.com ask for the extension's approval, WalletConnect for a
  // scan; a Solana wallet continues in the browser too
  browserHint_ = hstring{};
  if (chain == add_sign_in::WalletChain::Bittensor) {
    const std::string hintKey = bittensor::BrowserHintKey(walletId);
    if (hintKey == "bittensor_continue_in_browser") {
      browserHint_ = hstring{
          Format("bittensor_continue_in_browser", Widen(urnet::bittensorWalletDisplayName(walletId)))};
    } else if (!hintKey.empty()) {
      browserHint_ = Loc(hintKey);
    }
  }
  add_->StartWallet(chain, walletId);
}

void AddAuthSheet::Render() {
  // Google, Apple, Microsoft, X and a wallet are added once addAuth accepts
  // them (no code); an email or phone once its code is verified
  const GuestConversionStep step =
      add_->Added() ? GuestConversionStep::Done : conversion_->Step();
  const bool busy = conversion_->Busy() || add_->Busy();
  const bool signIn =
      step == GuestConversionStep::EnterSignIn || step == GuestConversionStep::AddingSignIn;
  const bool email = method_ == add_sign_in::Method::Email;
  const bool provider = !add_sign_in::SsoProvider(method_).empty();
  const bool wallet = method_ == add_sign_in::Method::Wallet;
  if (step == GuestConversionStep::Done) {
    // added only now that the code was accepted, or addAuth took the credential
    if (done_) return;
    done_ = true;
    if (cooldownTimer_) cooldownTimer_.Stop();
    addedMessageKey_ = std::string(add_sign_in::AddedMessageKey(add_->Added() ? *add_->Added() : method_));
    if (onChanged_) onChanged_();
    dialog_.Hide();
    return;
  }
  methodPicker_.Visibility(signIn ? Visibility::Visible : Visibility::Collapsed);
  // the method can change while a browser step waits (it is abandoned), not
  // while an email is being added
  methodPicker_.IsEnabled(!conversion_->Busy());
  signInPanel_.Visibility(signIn && email ? Visibility::Visible : Visibility::Collapsed);
  codePanel_.Visibility(signIn ? Visibility::Collapsed : Visibility::Visible);
  providerPanel_.Visibility(signIn && provider ? Visibility::Visible : Visibility::Collapsed);
  walletPanel_.Visibility(signIn && wallet ? Visibility::Visible : Visibility::Collapsed);
  if (provider) {
    providerHint_.Text(Loc(std::string(add_sign_in::MethodHintKey(method_))));
  }
  // the selected provider's button, with its spinner while its step is in
  // flight (the browser is open, or addAuth is on its way)
  const std::optional<sso::Provider> selectedProvider = add_sign_in::ProviderOf(method_);
  for (auto& button : providerButtons_) {
    const bool shown = selectedProvider == button.provider();
    button.Root().Visibility(shown ? Visibility::Visible : Visibility::Collapsed);
    button.Root().IsEnabled(!busy && sdk_.IsLoggedIn());
    button.SetInFlight(shown && add_->Busy());
  }
  for (auto const& button : walletButtons_) button.IsEnabled(!busy && sdk_.IsLoggedIn());
  const bool showHint = signIn && !email && add_->Busy() && !browserHint_.empty();
  statusText_.Text(showHint ? browserHint_ : hstring{});
  statusText_.Visibility(showHint ? Visibility::Visible : Visibility::Collapsed);

  if (signIn && !sdk_.IsLoggedIn()) {
    // Adding a sign-in method to no account is not a thing; say so rather than
    // offering a form whose submit would 401 in silence.
    ApplyFieldState(errorText_, FieldState::NoSession);
    errorText_.Visibility(Visibility::Visible);
  } else {
    hstring error;
    if (email || !signIn) {
      error = H(conversion_->Error());
    } else if (!add_->Error().empty()) {
      error = H(add_->Error());
    } else if (!add_->ErrorKey().empty()) {
      error = Loc(add_->ErrorKey());
    }
    errorText_.Foreground(colors::DangerBrush());
    errorText_.Text(error);
    errorText_.Visibility(error.empty() ? Visibility::Collapsed : Visibility::Visible);
  }
  if (signIn) {
    // apple AddAuthSheet formValid for the email leg: an auth AND a 12-char
    // password. The server is the real validator; this only gates the button.
    // The providers and the wallets have their own buttons and no Add.
    dialog_.PrimaryButtonText(email ? Loc("add") : hstring{});
    dialog_.SecondaryButtonText(hstring{});
    authBox_.IsEnabled(!busy && sdk_.IsLoggedIn());
    passwordBox_.IsEnabled(!busy && sdk_.IsLoggedIn());
    dialog_.IsPrimaryButtonEnabled(
        email && !busy && sdk_.IsLoggedIn() &&
        GuestConversion::CanSubmitSignIn(Narrow(authBox_.Text().c_str()),
                                         urnet::passwordLongEnough(Narrow(passwordBox_.Password().c_str()))));
    return;
  }
  dialog_.PrimaryButtonText(Loc("verify"));
  dialog_.SecondaryButtonText(Loc("resend_verify_code"));
  dialog_.IsSecondaryButtonEnabled(conversion_->CanResend());
  dialog_.IsPrimaryButtonEnabled(
      !busy && !GuestConversion::Trim(Narrow(codeBox_.Text().c_str())).empty());
  ShowSendNotice(noticeText_, conversion_->ShownNotice());
  RunCooldownTimer(cooldownTimer_, *conversion_);
}

// ---- EmailChangeSheet ------------------------------------------------------

namespace {

static_assert(std::string_view(urnet::AuthEmailChangeErrorCodeNoChange) == emailchange::kNoChangeCode);

// The email change's calls for its flow (EmailChangeFlow.h). Both keyed calls
// go through the sdk's re-check helpers, which read the change's state when
// the answer was lost and always answer a re-check, with the call's own
// failure as its kind (owner 2026-12-14: classified only by the sdk, never by
// text). Each answer is read on the sdk's thread and handed to the flow on the
// dialog's, so nothing here holds the sheet, and no call's text goes with it.
class SdkEmailChangeSession : public emailchange::EmailChangeSession {
 public:
  SdkEmailChangeSession(SdkHost& sdk, winrt::Microsoft::UI::Dispatching::DispatcherQueue queue)
      : sdk_(sdk), queue_(std::move(queue)) {}

  void Send(std::string const& newEmail,
            std::function<void(emailchange::SendAnswer)> done) override {
    urnet::AuthEmailChangeArgs args;
    args.new_email = newEmail;
    sdk_.api().authEmailChangeAndRecheck(args, [queue = queue_, done = std::move(done)](
                                                   std::optional<urnet::AuthEmailChangeRecheck> recheck,
                                                   std::optional<std::string> err) {
      emailchange::SendAnswer answer;
      if (!recheck) {
        // the helper always answers a re-check; without one nothing is known
        // to have run
        answer.outcome = apierror::kRecheckNotDone;
        answer.failure = apierror::FailureOf(err);
      } else {
        answer.outcome = apierror::StringOf(recheck->outcome);
        answer.failure = apierror::FailureOfRecheck(*recheck);
        if (recheck->result) {
          auto const& result = *recheck->result;
          answer.hasResult = true;
          if (result.error) {
            answer.errorCode = result.error->code;
            answer.errorMessage = result.error->message;
          }
          answer.currentEmail = result.current_email.value_or(std::string());
          answer.newEmail = result.new_email.value_or(std::string());
        }
      }
      if (answer.failure.Failed()) {
        LogWarn("email change: the request ended {} ({})", answer.failure.kind, answer.outcome);
      }
      queue.TryEnqueue([done, answer] { done(answer); });
    });
  }

  void Confirm(std::string const& currentCode, std::string const& newCode,
               std::string const& newEmail,
               std::function<void(emailchange::ConfirmAnswer)> done) override {
    // only the codes still to be entered; the sdk normalizes them
    urnet::AuthEmailChangeConfirmArgs args;
    if (!currentCode.empty()) args.current_code = currentCode;
    if (!newCode.empty()) args.new_code = newCode;
    // `newEmail` tells a change that completed from one that ended, when the
    // answer was lost
    sdk_.api().authEmailChangeConfirmAndRecheck(
        args, newEmail,
        [queue = queue_, done = std::move(done)](
            std::optional<urnet::AuthEmailChangeConfirmRecheck> recheck,
            std::optional<std::string> err) {
          emailchange::ConfirmAnswer answer;
          if (!recheck) {
            answer.outcome = apierror::kRecheckNotDone;
            answer.failure = apierror::FailureOf(err);
          } else {
            answer.outcome = apierror::StringOf(recheck->outcome);
            answer.failure = apierror::FailureOfRecheck(*recheck);
            if (recheck->result) {
              auto const& result = *recheck->result;
              answer.hasResult = true;
              answer.complete = result.complete;
              answer.email = result.email.value_or(std::string());
              answer.othersSignedOut = result.other_sessions_signed_out.value_or(false);
              answer.currentConfirmed = result.current_confirmed;
              answer.newConfirmed = result.new_confirmed;
              if (result.error) {
                answer.errorCode = result.error->code;
                answer.errorMessage = result.error->message;
              }
              answer.endsRequest = urnet::authEmailChangeErrorEndsRequest(result.error);
            }
          }
          if (answer.failure.Failed()) {
            LogWarn("email change: the confirm ended {} ({})", answer.failure.kind, answer.outcome);
          }
          queue.TryEnqueue([done, answer] { done(answer); });
        });
  }

  void ReadEmail(std::function<void(std::string)> done) override {
    if (!sdk_.IsLoggedIn() || !sdk_.apiReady()) {
      queue_.TryEnqueue([done = std::move(done)] { done(std::string()); });
      return;
    }
    sdk_.api().getNetworkUser([queue = queue_, done = std::move(done)](
                                  std::optional<urnet::GetNetworkUserResult> result,
                                  std::optional<std::string> err) {
      std::string email;
      if (err || !result || result->error || !result->network_user) {
        LogWarn("email change: the account's email could not be read");
      } else {
        // a throw must not leave the sdk's callback
        try {
          email = urnet::networkUserEmailSignIn(result->network_user);
        } catch (const std::exception& e) {
          LogWarn("email change: the account's email could not be read: {}", e.what());
        }
      }
      queue.TryEnqueue([done, email] { done(email); });
    });
  }

  void Cancel() override {
    if (!sdk_.IsLoggedIn() || !sdk_.apiReady()) return;
    sdk_.api().authEmailChangeCancel(
        [](std::optional<urnet::AuthEmailChangeCancelResult> result,
           std::optional<std::string> err) {
          if (err) {
            LogWarn("email change: the cancel did not reach the server: {}", *err);
          } else if (result && result->error) {
            LogInfo("email change: the cancel answered {}", result->error->code);
          }
        });
  }

 private:
  SdkHost& sdk_;
  winrt::Microsoft::UI::Dispatching::DispatcherQueue queue_;
};

// The flow's line in this app's words: its key, or the server's refusal
// (EmailChangeErrorText).
hstring EmailChangeLineText(emailchange::Line const& line) {
  if (line.refusal) return EmailChangeErrorText(line.refusalCode, line.refusalMessage);
  return line.key ? Loc(line.key) : hstring{};
}

}  // namespace

EmailChangeSheet::~EmailChangeSheet() {
  if (holdTimer_) holdTimer_.Stop();
}

std::shared_ptr<EmailChangeSheet> EmailChangeSheet::Create(XamlRoot const& root, SdkHost& sdk,
                                                           std::function<void()> onChanged) {
  auto sheet = std::shared_ptr<EmailChangeSheet>(new EmailChangeSheet(sdk, std::move(onChanged)));
  sheet->Build(root);
  return sheet;
}

void EmailChangeSheet::Build(XamlRoot const& root) {
  dialog_ = MakeSheet(root, Loc("email_change_title"));
  dialog_.DefaultButton(ContentDialogButton::Primary);
  flow_ = emailchange::EmailChangeFlow::Create(
      std::make_shared<SdkEmailChangeSession>(sdk_, dialog_.DispatcherQueue()), onChanged_,
      [weak = weak_from_this()] {
        if (auto self = weak.lock()) self->Render();
      });

  StackPanel content;
  content.MinWidth(380);
  content.Spacing(12);

  // ---- step 1: the new address ----
  newEmailPanel_ = StackPanel();
  newEmailPanel_.Spacing(12);
  Supporting(newEmailPanel_, Loc("email_change_body"));
  emailBox_ = TextBox();
  emailBox_.Style(Lookup(L"UrTextInputStyle"));
  emailBox_.Header(winrt::box_value(Loc("email_change_new_email")));
  {
    winrt::Microsoft::UI::Xaml::Input::InputScope scope;
    winrt::Microsoft::UI::Xaml::Input::InputScopeName email;
    email.NameValue(winrt::Microsoft::UI::Xaml::Input::InputScopeNameValue::EmailSmtpAddress);
    scope.Names().Append(email);
    emailBox_.InputScope(scope);
  }
  emailBox_.TextChanged([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->Render();
  });
  dismiss::KeepDraft(dialog_, "email-change", emailBox_);
  newEmailPanel_.Children().Append(emailBox_);
  content.Children().Append(newEmailPanel_);

  // ---- step 2: a code from each address ----
  codesPanel_ = StackPanel();
  codesPanel_.Spacing(12);
  codesSentText_ = Supporting(codesPanel_, hstring{});
  currentCodeBox_ = MakeCodeBox();
  currentCodeBox_.TextChanged([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->Render();
  });
  codesPanel_.Children().Append(currentCodeBox_);
  newCodeBox_ = MakeCodeBox();
  newCodeBox_.TextChanged([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->Render();
  });
  codesPanel_.Children().Append(newCodeBox_);
  content.Children().Append(codesPanel_);

  // ---- done ----
  donePanel_ = StackPanel();
  donePanel_.Spacing(8);
  doneText_ = TextBlock();
  doneText_.FontSize(14);
  doneText_.TextWrapping(TextWrapping::Wrap);
  donePanel_.Children().Append(doneText_);
  othersText_ = Supporting(donePanel_, hstring{});
  content.Children().Append(donePanel_);

  errorText_ = TextBlock();
  errorText_.FontSize(12);
  errorText_.TextWrapping(TextWrapping::Wrap);
  errorText_.Foreground(colors::DangerBrush());
  errorText_.Visibility(Visibility::Collapsed);
  content.Children().Append(errorText_);
  // "Still working" under the line while a step's call runs long
  content.Children().Append(stillWorking_.Line());

  ScrollViewer scroller;
  scroller.Content(content);
  dialog_.Content(scroller);
  dialog_.PrimaryButtonClick(
      [weak = weak_from_this()](auto const&, ContentDialogButtonClickEventArgs const& args) {
        args.Cancel(true);  // every step runs in this one dialog
        auto self = weak.lock();
        if (!self) return;
        if (self->flow_->step() == emailchange::Step::NewEmail) {
          self->SendCodes();
        } else if (self->flow_->step() == emailchange::Step::Codes) {
          self->Confirm();
        }
      });
  // Closing it at the codes step (Cancel, Esc), or after a request whose
  // outcome is unknown, ends the waiting change, so its codes stop working; a
  // call in flight keeps going, and its answer decides (EmailChangeFlow::Close).
  // Nothing waits on the cancel's answer: a change that ended already answers
  // no_change.
  dialog_.Closing([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) {
      self->stillWorking_.Stop();
      self->flow_->Close();
    }
  });
  Render();
}

void EmailChangeSheet::SendCodes() {
  if (!flow_->CanSend()) return;
  const std::string email = Trim(Narrow(emailBox_.Text().c_str()));
  if (email.empty()) return;
  // the sdk's check of the address, before anything is sent
  if (!urnet::validateEmailChangeAddress(email).empty()) {
    flow_->ShowLine(emailchange::kInvalidEmailKey);
    Render();
    return;
  }
  // the sdk sends the change with the network credential and fails before
  // sending without one
  if (!sdk_.IsLoggedIn() || !sdk_.apiReady() || !sdk_.api().hasNetworkCredential()) {
    flow_->ShowLine(emailchange::kSignInRequiredKey);
    Render();
    return;
  }
  flow_->Send(email);
  // the request is keyed: the sdk retries it for up to a minute, and the sheet
  // says it is still working after a while (owner decision 8); Render stops
  // the line on its answer
  if (flow_->Busy()) stillWorking_.Start();
  Render();
}

void EmailChangeSheet::Confirm() {
  if (!flow_->CanConfirm()) return;
  if (!sdk_.IsLoggedIn() || !sdk_.apiReady() || !sdk_.api().hasNetworkCredential()) {
    flow_->ShowLine(emailchange::kSignInRequiredKey);
    Render();
    return;
  }
  // the flow sends only the codes still to be entered
  flow_->Confirm(Trim(Narrow(currentCodeBox_.Text().c_str())),
                 Trim(Narrow(newCodeBox_.Text().c_str())));
  // keyed too, the same line (owner decision 8)
  if (flow_->Busy()) stillWorking_.Start();
  Render();
}

void EmailChangeSheet::Render() {
  const emailchange::Step step = flow_->step();
  const bool busy = flow_->Busy();
  // the call answered: no "Still working"
  if (!busy) stillWorking_.Stop();
  const bool newEmail = step == emailchange::Step::NewEmail;
  const bool codes = step == emailchange::Step::Codes;
  // a new codes step, or back to the address: the code fields start empty
  if (renderedCodes_ != flow_->CodesGeneration()) {
    renderedCodes_ = flow_->CodesGeneration();
    currentCodeBox_.Text(hstring{});
    newCodeBox_.Text(hstring{});
    if (codes) currentCodeBox_.Focus(FocusState::Programmatic);
  }
  newEmailPanel_.Visibility(newEmail ? Visibility::Visible : Visibility::Collapsed);
  codesPanel_.Visibility(codes ? Visibility::Visible : Visibility::Collapsed);
  donePanel_.Visibility(step == emailchange::Step::Done ? Visibility::Visible : Visibility::Collapsed);
  emailBox_.IsEnabled(!busy);
  // each code field names the address its code went to; a confirmed one is done
  auto codeHeader = [](std::string const& address, bool confirmed) {
    std::wstring text = Format("email_change_code_sent_to", Widen(address));
    if (confirmed) text += L" ✓";
    return winrt::box_value(hstring{text});
  };
  currentCodeBox_.Header(codeHeader(flow_->CurrentEmail(), flow_->CurrentConfirmed()));
  newCodeBox_.Header(codeHeader(flow_->NewEmail(), flow_->NewConfirmed()));
  currentCodeBox_.IsEnabled(!busy && !flow_->CurrentConfirmed());
  newCodeBox_.IsEnabled(!busy && !flow_->NewConfirmed());
  codesSentText_.Text(hstring{Format("email_change_codes_sent", Widen(flow_->CurrentEmail()),
                                     Widen(flow_->NewEmail()))});
  doneText_.Text(hstring{Format("email_change_done", Widen(flow_->Email()))});
  othersText_.Text(
      Loc(flow_->OthersSignedOut() ? "email_change_others_signed_out" : "email_change_others_hint"));
  const hstring error = EmailChangeLineText(flow_->line());
  errorText_.Text(error);
  errorText_.Visibility(error.empty() ? Visibility::Collapsed : Visibility::Visible);
  // a call the flow holds (a first copy may still run, or the server is busy)
  // may go once its wait passes: draw the buttons again then
  if (const int64_t hold = flow_->HoldMillis(); hold > 0) {
    if (!holdTimer_) {
      holdTimer_ = dialog_.DispatcherQueue().CreateTimer();
      holdTimer_.IsRepeating(false);
      holdTimer_.Tick([weak = weak_from_this()](auto const&, auto const&) {
        if (auto self = weak.lock()) self->Render();
      });
    }
    holdTimer_.Interval(std::chrono::milliseconds(hold));
    holdTimer_.Start();
  }
  if (newEmail) {
    dialog_.PrimaryButtonText(Loc("email_change_send_codes"));
    dialog_.IsPrimaryButtonEnabled(flow_->CanSend() &&
                                   !Trim(Narrow(emailBox_.Text().c_str())).empty());
    dialog_.CloseButtonText(Loc("cancel"));
    dialog_.DefaultButton(ContentDialogButton::Primary);
  } else if (codes) {
    const bool ready =
        (flow_->CurrentConfirmed() || !Trim(Narrow(currentCodeBox_.Text().c_str())).empty()) &&
        (flow_->NewConfirmed() || !Trim(Narrow(newCodeBox_.Text().c_str())).empty());
    dialog_.PrimaryButtonText(Loc("email_change"));
    dialog_.IsPrimaryButtonEnabled(flow_->CanConfirm() && ready);
    dialog_.CloseButtonText(Loc("cancel"));
    dialog_.DefaultButton(ContentDialogButton::Primary);
  } else {
    // done: nothing left to send
    dialog_.PrimaryButtonText(hstring{});
    dialog_.CloseButtonText(Loc("done"));
    dialog_.DefaultButton(ContentDialogButton::Close);
  }
}

// ---- WalletDisconnectSheet -------------------------------------------------

namespace {

// The payout wallet disconnect's calls for its flow (WalletDisconnectFlow.h).
// The disconnect goes through the sdk's re-check helper, which reads the
// wallet when its answer was lost; the code request, which has none, carries
// its failure's kind (apierror::FailureOf). Each answer is read on the sdk's
// thread and handed to the flow on the dialog's, so nothing here holds the
// sheet, and no call's text goes with it (owner 2026-12-14).
class SdkWalletDisconnectSession : public walletdisconnect::WalletDisconnectSession {
 public:
  SdkWalletDisconnectSession(SdkHost& sdk, winrt::Microsoft::UI::Dispatching::DispatcherQueue queue)
      : sdk_(sdk), queue_(std::move(queue)) {}

  void SendCode(std::function<void(walletdisconnect::CodeAnswer)> done) override {
    sdk_.api().snWalletDisconnectCode([queue = queue_, done = std::move(done)](
                                          std::optional<urnet::SnWalletDisconnectCodeResult> result,
                                          std::optional<std::string> err) {
      walletdisconnect::CodeAnswer answer;
      // the kind, read here on the sdk's thread while the bridge keeps the error
      answer.failure = apierror::FailureOf(err);
      if (err || !result) {
        LogWarn("wallet disconnect: the code request failed ({})", answer.failure.kind);
      } else {
        answer.hasResult = true;
        if (result->error) {
          answer.errorCode = result->error->code;
          answer.errorMessage = result->error->message;
          answer.noWallet = result->error->code == urnet::SnWalletDisconnectErrorCodeNoWallet;
        }
        // the masked sign-in addresses the code went to
        for (auto const& address : result->sent_to.value_or(urnet::StringList{})) {
          if (!answer.sentTo.empty()) answer.sentTo += ", ";
          answer.sentTo += address;
        }
      }
      queue.TryEnqueue([done, answer] { done(answer); });
    });
  }

  void Disconnect(std::string const& code,
                  std::function<void(walletdisconnect::DisconnectAnswer)> done) override {
    // the sdk normalizes the code as it sends it, and reads the wallet when
    // the answer was lost: a wallet gone is a disconnect
    sdk_.api().snWalletDisconnectAndRecheck(code, [queue = queue_, done = std::move(done)](
                                                      std::optional<urnet::SnWalletDisconnectRecheck> recheck,
                                                      std::optional<std::string> err) {
      walletdisconnect::DisconnectAnswer answer;
      if (!recheck) {
        // the helper always answers a re-check; without one nothing is known
        // to have run
        answer.outcome = apierror::kRecheckNotDone;
        answer.failure = apierror::FailureOf(err);
      } else {
        answer.outcome = apierror::StringOf(recheck->outcome);
        answer.failure = apierror::FailureOfRecheck(*recheck);
        if (recheck->result) {
          auto const& result = *recheck->result;
          answer.hasResult = true;
          answer.disconnected = result.disconnected;
          if (result.error) {
            answer.errorCode = result.error->code;
            answer.errorMessage = result.error->message;
            answer.noWallet = result.error->code == urnet::SnWalletDisconnectErrorCodeNoWallet;
            answer.codeExpired = result.error->code == urnet::SnWalletDisconnectErrorCodeCodeExpired;
          }
        }
      }
      if (answer.failure.Failed()) {
        LogWarn("wallet disconnect: the disconnect ended {} ({})", answer.failure.kind, answer.outcome);
      }
      queue.TryEnqueue([done, answer] { done(answer); });
    });
  }

  void ReadDisconnectable(std::function<void(std::optional<bool>)> done) override {
    sdk_.api().snGetWallet([queue = queue_, done = std::move(done)](
                               std::optional<urnet::SnGetWalletResult> result,
                               std::optional<std::string> err) {
      std::optional<bool> disconnectable;
      if (!err && result) {
        // the sdk's reading of the wallet; a throw must not leave the callback
        try {
          disconnectable = urnet::snWalletDisconnectable(result);
        } catch (std::exception const& e) {
          LogWarn("wallet disconnect: the wallet read could not be judged: {}", e.what());
        }
      }
      queue.TryEnqueue([done, disconnectable] { done(disconnectable); });
    });
  }

 private:
  SdkHost& sdk_;
  winrt::Microsoft::UI::Dispatching::DispatcherQueue queue_;
};

// The flow's line in this app's words: its key, or the server's refusal
// (WalletDisconnectErrorText).
hstring WalletDisconnectLineText(walletdisconnect::Line const& line) {
  if (line.refusal) return WalletDisconnectErrorText(line.refusalCode, line.refusalMessage);
  return line.key ? Loc(line.key) : hstring{};
}

}  // namespace

WalletDisconnectSheet::~WalletDisconnectSheet() {
  if (holdTimer_) holdTimer_.Stop();
}

std::shared_ptr<WalletDisconnectSheet> WalletDisconnectSheet::Create(
    XamlRoot const& root, SdkHost& sdk, std::function<void(Outcome)> onLateOutcome) {
  auto sheet = std::shared_ptr<WalletDisconnectSheet>(
      new WalletDisconnectSheet(sdk, std::move(onLateOutcome)));
  sheet->Build(root);
  return sheet;
}

void WalletDisconnectSheet::Build(XamlRoot const& root) {
  dialog_ = MakeSheet(root, Loc("wallet_disconnect_title"));
  dialog_.CloseButtonText(Loc("cancel"));
  flow_ = walletdisconnect::WalletDisconnectFlow::Create(
      std::make_shared<SdkWalletDisconnectSession>(sdk_, dialog_.DispatcherQueue()),
      [weak = weak_from_this(), onLate = onLateOutcome_](walletdisconnect::Outcome outcome,
                                                         bool afterClose) {
        // a disconnect that answered after the dialog closed: the page reads
        // the wallet again now (owner decision 8)
        if (afterClose) {
          if (onLate) onLate(outcome);
          return;
        }
        // the wallet is gone, or there was none: the card reads it again
        // once the dialog has closed (Result)
        if (auto self = weak.lock()) self->dialog_.Hide();
      },
      [weak = weak_from_this()] {
        if (auto self = weak.lock()) self->Render();
      });

  StackPanel content;
  content.MinWidth(380);
  content.Spacing(12);

  // what having no payout wallet means, said plainly before anything is sent,
  // and still there while the code is entered
  TextBlock body;
  body.Text(Loc("wallet_disconnect_body"));
  body.FontSize(14);
  body.TextWrapping(TextWrapping::Wrap);
  content.Children().Append(body);

  // ---- the code the server emailed ----
  codePanel_ = StackPanel();
  codePanel_.Spacing(12);
  sentText_ = Supporting(codePanel_, hstring{});
  codeBox_ = MakeCodeBox();
  codeBox_.Header(winrt::box_value(Loc("code")));
  codeBox_.TextChanged([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->Render();
  });
  codePanel_.Children().Append(codeBox_);
  content.Children().Append(codePanel_);

  errorText_ = TextBlock();
  errorText_.FontSize(12);
  errorText_.TextWrapping(TextWrapping::Wrap);
  errorText_.Foreground(colors::DangerBrush());
  errorText_.Visibility(Visibility::Collapsed);
  content.Children().Append(errorText_);
  // "Still working" under the line while the code request or the disconnect
  // runs long
  content.Children().Append(stillWorking_.Line());

  ScrollViewer scroller;
  scroller.Content(content);
  dialog_.Content(scroller);
  dialog_.PrimaryButtonClick(
      [weak = weak_from_this()](auto const&, ContentDialogButtonClickEventArgs const& args) {
        args.Cancel(true);  // both steps run in this one dialog
        auto self = weak.lock();
        if (!self) return;
        if (self->flow_->step() == walletdisconnect::Step::Code) {
          self->Disconnect();
        } else {
          self->SendCode();
        }
      });
  // the code step's Send a new code, while a code that may come had its wait
  dialog_.SecondaryButtonClick(
      [weak = weak_from_this()](auto const&, ContentDialogButtonClickEventArgs const& args) {
        args.Cancel(true);
        if (auto self = weak.lock()) self->SendCode();
      });
  dialog_.Closing([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) {
      self->stillWorking_.Stop();
      self->flow_->Close();
    }
  });
  Render();
}

void WalletDisconnectSheet::SendCode() {
  if (!flow_->CanSendCode()) return;
  if (!sdk_.IsLoggedIn() || !sdk_.apiReady()) {
    flow_->ShowLine(walletdisconnect::kSomethingWentWrongKey);
    Render();
    return;
  }
  // the sdk sends the request with the network credential and fails before
  // sending without one: sign in again, as Change email says
  if (!sdk_.api().hasNetworkCredential()) {
    flow_->ShowLine(apierror::kSignInAgainKey);
    Render();
    return;
  }
  flow_->SendCode();
  // the request is keyed: the sdk retries it for up to a minute, and the sheet
  // says it is still working after a while (owner decision 8); Render stops
  // the line on its answer
  if (flow_->Busy()) stillWorking_.Start();
  Render();
}

void WalletDisconnectSheet::Disconnect() {
  if (!flow_->CanDisconnect()) return;
  const std::string typed = Trim(Narrow(codeBox_.Text().c_str()));
  if (typed.empty()) return;
  if (!sdk_.IsLoggedIn() || !sdk_.apiReady()) {
    flow_->ShowLine(walletdisconnect::kSomethingWentWrongKey);
    Render();
    return;
  }
  if (!sdk_.api().hasNetworkCredential()) {
    flow_->ShowLine(apierror::kSignInAgainKey);
    Render();
    return;
  }
  flow_->Disconnect(typed);
  // keyed too, the same line (owner decision 8)
  if (flow_->Busy()) stillWorking_.Start();
  Render();
}

void WalletDisconnectSheet::Render() {
  const bool codeStep = flow_->step() == walletdisconnect::Step::Code;
  const bool busy = flow_->Busy();
  // the call answered: no "Still working"
  if (!busy) stillWorking_.Stop();
  // a new code step, or back to Email me a code: the code field starts empty
  if (renderedCode_ != flow_->CodeGeneration()) {
    renderedCode_ = flow_->CodeGeneration();
    codeBox_.Text(hstring{});
    if (codeStep) codeBox_.Focus(FocusState::Programmatic);
  }
  codePanel_.Visibility(codeStep ? Visibility::Visible : Visibility::Collapsed);
  // a code step that opened without knowing a code was sent names no
  // addresses: its line says a code may come
  sentText_.Text(hstring{Format("wallet_disconnect_code_sent", Widen(flow_->SentTo()))});
  sentText_.Visibility(flow_->CodeUnconfirmed() ? Visibility::Collapsed : Visibility::Visible);
  codeBox_.IsEnabled(!busy);
  const hstring error = WalletDisconnectLineText(flow_->line());
  errorText_.Text(error);
  errorText_.Visibility(error.empty() ? Visibility::Collapsed : Visibility::Visible);
  // a call the flow holds, or a new code, may go once its wait passes: draw
  // the buttons again then
  if (const int64_t wait = flow_->NextUnlockMillis(); wait > 0) {
    if (!holdTimer_) {
      holdTimer_ = dialog_.DispatcherQueue().CreateTimer();
      holdTimer_.IsRepeating(false);
      holdTimer_.Tick([weak = weak_from_this()](auto const&, auto const&) {
        if (auto self = weak.lock()) self->Render();
      });
    }
    holdTimer_.Interval(std::chrono::milliseconds(wait));
    holdTimer_.Start();
  }
  if (codeStep) {
    dialog_.PrimaryButtonText(Loc("wallet_disconnect"));
    dialog_.IsPrimaryButtonEnabled(flow_->CanDisconnect() &&
                                   !Trim(Narrow(codeBox_.Text().c_str())).empty());
    // a new code only while the one asked for may not come
    dialog_.SecondaryButtonText(flow_->CodeUnconfirmed() ? Loc(walletdisconnect::kSendAgainKey)
                                                         : hstring{});
    dialog_.IsSecondaryButtonEnabled(flow_->CanSendCode());
    // destructive: Enter does not disconnect
    dialog_.DefaultButton(ContentDialogButton::Close);
  } else {
    dialog_.PrimaryButtonText(Loc("wallet_disconnect_send_code"));
    dialog_.IsPrimaryButtonEnabled(flow_->CanSendCode());
    dialog_.SecondaryButtonText(hstring{});
    dialog_.DefaultButton(ContentDialogButton::Primary);
  }
}

// ---- GuestConversionSheet --------------------------------------------------


std::shared_ptr<GuestConversionSheet> GuestConversionSheet::Create(
    XamlRoot const& root, SdkHost& sdk, SubscriptionBalanceStore& balance,
    std::function<void()> onDone, std::string const& codeUserAuth) {
  auto sheet =
      std::shared_ptr<GuestConversionSheet>(new GuestConversionSheet(sdk, std::move(onDone)));
  sheet->Build(root, balance);
  sheet->conversion_->ResumeCode(codeUserAuth);
  return sheet;
}

GuestConversionSheet::~GuestConversionSheet() {
  if (cooldownTimer_) cooldownTimer_.Stop();
  // the conversion goes first: it drops its answers before the session goes
  conversion_.reset();
  session_.reset();
}

void GuestConversionSheet::Build(XamlRoot const& root, SubscriptionBalanceStore& balance) {
  dialog_ = MakeSheet(root, Loc("create_an_account"));
  dialog_.CloseButtonText(Loc("cancel"));
  dialog_.DefaultButton(ContentDialogButton::Primary);
  session_ = std::make_unique<SdkGuestConversionSession>(sdk_, &balance, dialog_.DispatcherQueue());
  conversion_ = std::make_unique<GuestConversion>(*session_);

  StackPanel content;
  content.MinWidth(380);
  content.Spacing(12);

  // ---- page 1: the sign-in to add ----
  signInPanel_ = StackPanel();
  signInPanel_.Spacing(12);
  Supporting(signInPanel_, Loc("guest_convert_explanation"));
  authBox_ = TextBox();
  authBox_.Style(Lookup(L"UrTextInputStyle"));
  authBox_.Header(winrt::box_value(Loc("your_email")));
  authBox_.TextChanged([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->Render();
  });
  dismiss::KeepDraft(dialog_, "guest-conversion", authBox_);
  signInPanel_.Children().Append(authBox_);
  passwordBox_ = PasswordBox();
  passwordBox_.Style(Lookup(L"UrPasswordInputStyle"));
  passwordBox_.Header(winrt::box_value(Loc("password_label")));
  passwordBox_.PasswordChanged([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->Render();
  });
  signInPanel_.Children().Append(passwordBox_);
  Supporting(signInPanel_, Loc("password_must_be_at_least_12_characters_long"));
  content.Children().Append(signInPanel_);

  // ---- page 2: verify the added sign-in ----
  codePanel_ = StackPanel();
  codePanel_.Spacing(12);
  Supporting(codePanel_, Loc("verify_explanation"));
  codeBox_ = TextBox();
  codeBox_.Style(Lookup(L"UrTextInputStyle"));
  codeBox_.Header(winrt::box_value(Loc("verify_input_label")));
  codeBox_.TextChanged([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->Render();
  });
  codePanel_.Children().Append(codeBox_);
  noticeText_ = TextBlock();
  noticeText_.FontSize(12);
  noticeText_.TextWrapping(TextWrapping::Wrap);
  codePanel_.Children().Append(noticeText_);
  content.Children().Append(codePanel_);

  errorText_ = TextBlock();
  errorText_.FontSize(12);
  errorText_.TextWrapping(TextWrapping::Wrap);
  errorText_.Foreground(colors::DangerBrush());
  content.Children().Append(errorText_);

  dialog_.Content(content);
  dialog_.PrimaryButtonClick(
      [weak = weak_from_this()](auto const&, ContentDialogButtonClickEventArgs const& args) {
        args.Cancel(true);  // the conversion closes the dialog when it is done
        auto self = weak.lock();
        if (!self) return;
        if (self->conversion_->Step() == GuestConversionStep::EnterSignIn) {
          self->conversion_->SubmitSignIn(Narrow(self->authBox_.Text().c_str()),
                                          Narrow(self->passwordBox_.Password().c_str()),
              urnet::passwordLongEnough(Narrow(self->passwordBox_.Password().c_str())));
        } else {
          self->conversion_->SubmitCode(Narrow(self->codeBox_.Text().c_str()));
        }
      });
  dialog_.SecondaryButtonClick(
      [weak = weak_from_this()](auto const&, ContentDialogButtonClickEventArgs const& args) {
        args.Cancel(true);
        if (auto self = weak.lock()) self->conversion_->Resend();
      });
  cooldownTimer_ = MakeCooldownTimer(dialog_.DispatcherQueue(), [weak = weak_from_this()] {
    if (auto self = weak.lock()) self->Render();
  });
  conversion_->on_changed = [weak = weak_from_this()] {
    if (auto self = weak.lock()) self->Render();
  };
  Render();
}

void GuestConversionSheet::Render() {
  const GuestConversionStep step = conversion_->Step();
  const bool busy = conversion_->Busy();
  const bool signIn =
      step == GuestConversionStep::EnterSignIn || step == GuestConversionStep::AddingSignIn;
  signInPanel_.Visibility(signIn ? Visibility::Visible : Visibility::Collapsed);
  codePanel_.Visibility(signIn ? Visibility::Collapsed : Visibility::Visible);
  errorText_.Text(H(conversion_->Error()));
  errorText_.Visibility(conversion_->Error().empty() ? Visibility::Collapsed
                                                     : Visibility::Visible);
  if (step == GuestConversionStep::Done) {
    if (done_) return;
    done_ = true;
    if (cooldownTimer_) cooldownTimer_.Stop();
    if (onDone_) onDone_();
    dialog_.Hide();
    return;
  }
  if (signIn) {
    dialog_.PrimaryButtonText(Loc("add"));
    dialog_.SecondaryButtonText(hstring{});
    authBox_.IsEnabled(!busy);
    passwordBox_.IsEnabled(!busy);
    dialog_.IsPrimaryButtonEnabled(
        !busy && sdk_.IsLoggedIn() &&
        GuestConversion::CanSubmitSignIn(Narrow(authBox_.Text().c_str()),
                                         urnet::passwordLongEnough(Narrow(passwordBox_.Password().c_str()))));
    return;
  }
  dialog_.PrimaryButtonText(Loc("verify"));
  dialog_.SecondaryButtonText(Loc("resend_verify_code"));
  dialog_.IsSecondaryButtonEnabled(conversion_->CanResend());
  dialog_.IsPrimaryButtonEnabled(
      !busy && !GuestConversion::Trim(Narrow(codeBox_.Text().c_str())).empty());
  ShowSendNotice(noticeText_, conversion_->ShownNotice());
  RunCooldownTimer(cooldownTimer_, *conversion_);
}

// ---- ReferralNetworkSheet --------------------------------------------------

std::shared_ptr<ReferralNetworkSheet> ReferralNetworkSheet::Create(XamlRoot const& root,
                                                                   SdkHost& sdk) {
  auto sheet = std::shared_ptr<ReferralNetworkSheet>(new ReferralNetworkSheet(sdk));
  sheet->Build(root);
  sheet->Load();
  return sheet;
}

void ReferralNetworkSheet::Build(XamlRoot const& root) {
  dialog_ = MakeSheet(root, Loc("update_referral_network"));
  dialog_.PrimaryButtonText(Loc("update"));
  dialog_.IsPrimaryButtonEnabled(false);

  StackPanel content;
  content.MinWidth(sheetfit::Width(root, 400));
  content.Spacing(12);

  // What it is now, before offering to change it.
  StackPanel currentBlock;
  currentBlock.Spacing(4);
  TextBlock currentLabel;
  currentLabel.Text(Loc("current_referral_network"));
  currentLabel.Style(Lookup(L"UrLabelStyle"));
  currentBlock.Children().Append(currentLabel);
  currentText_ = TextBlock();
  currentText_.FontSize(14);
  currentText_.Text(Loc("loading"));
  currentBlock.Children().Append(currentText_);
  content.Children().Append(currentBlock);

  codeBox_ = TextBox();
  codeBox_.Style(Lookup(L"UrTextInputStyle"));
  codeBox_.Header(winrt::box_value(Loc("enter_network_referral_code")));
  codeBox_.TextChanged([weak = weak_from_this()](auto const&, auto const&) {
    auto self = weak.lock();
    if (!self) return;
    self->ApplyGate();
    if (self->sdk_.IsLoggedIn()) self->errorText_.Visibility(Visibility::Collapsed);
  });
  dismiss::KeepDraft(dialog_, "referral-network", codeBox_);
  content.Children().Append(codeBox_);

  // Unlink lives below the update field and only appears when there is
  // something to unlink.
  unlinkButton_ = Button();
  unlinkButton_.Content(winrt::box_value(Loc("unlink_referral_network")));
  unlinkButton_.Foreground(colors::DangerBrush());
  unlinkButton_.HorizontalAlignment(HorizontalAlignment::Left);
  unlinkButton_.Visibility(Visibility::Collapsed);
  unlinkButton_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->ArmUnlink();
  });
  content.Children().Append(unlinkButton_);

  errorText_ = TextBlock();
  errorText_.FontSize(12);
  errorText_.TextWrapping(TextWrapping::Wrap);
  errorText_.Foreground(colors::DangerBrush());
  errorText_.Visibility(Visibility::Collapsed);
  content.Children().Append(errorText_);

  dialog_.Content(content);
  dialog_.PrimaryButtonClick(
      [weak = weak_from_this()](auto const&, ContentDialogButtonClickEventArgs const& args) {
        args.Cancel(true);
        auto self = weak.lock();
        if (!self) return;
        // In confirm mode the primary IS the destructive commit; otherwise it
        // is the ordinary update.
        if (self->unlinkArmed_) self->Unlink();
        else self->Submit();
      });

  if (!sdk_.IsLoggedIn()) {
    codeBox_.IsEnabled(false);
    unlinkButton_.IsEnabled(false);
    ApplyFieldState(errorText_, FieldState::NoSession);
    errorText_.Visibility(Visibility::Visible);
  }
}

void ReferralNetworkSheet::Load() {
  // apiReady() is set at SDK INIT, not at login - it is not a session check.
  // The controller looks the referral network up (a lookup already out
  // answers this one); its answer lands through OnReferral.
  if (sdk_.IsLoggedIn()) urnw::pages::Balance().RefreshReferralNetwork();
  ApplyCurrent();
}

void ReferralNetworkSheet::OnReferral() {
  // the royal welcome took the sheet over until it closes
  if (!dialog_ || royalTimer_) return;
  ApplyCurrent();
  ApplyGate();
}

void ReferralNetworkSheet::ApplyCurrent() {
  FieldState state = FieldState::NoSession;
  std::string name;
  if (sdk_.IsLoggedIn()) {
    const std::optional<urnet::ReferralSnapshot> referral = urnw::pages::Balance().Referral();
    const std::string network = referral ? referral->referral_network_state : std::string();
    if (network == urnet::ReferralNetworkStateLinked) {
      state = FieldState::Loaded;
      name = referral->referral_network_name;
    } else if (network == urnet::ReferralNetworkStateNone) {
      state = FieldState::Empty;
    } else if (network == urnet::ReferralNetworkStateFailed) {
      // "You have no referral network" and "we could not find out" are
      // different answers, and unlink must only appear for the first: offering
      // to unlink something we failed to read is a destructive act on a guess.
      state = FieldState::Failed;
    } else {
      state = FieldState::Loading;
    }
  }
  if (currentState_ == state && currentName_ == name) return;
  currentState_ = state;
  currentName_ = name;
  ApplyFieldState(currentText_, state, H(name));
  unlinkButton_.Visibility(currentName_.empty() ? Visibility::Collapsed : Visibility::Visible);
  if (unlinkArmed_) DisarmUnlink();
  unlinkButton_.Content(winrt::box_value(Loc("unlink_referral_network")));
}

void ReferralNetworkSheet::ApplyGate() {
  if (royalTimer_) return;  // the royal welcome took the sheet over
  const bool updating = Updating();
  if (unlinkArmed_) {
    dialog_.IsPrimaryButtonEnabled(!updating);
    return;
  }
  // the sdk's complete code (6 characters once trimmed and upper-cased), and a
  // session: without one the button armed with no token, and pressing it
  // produced no request and no message whatsoever
  dialog_.IsPrimaryButtonEnabled(urnet::referralCodeComplete(Narrow(codeBox_.Text().c_str())) &&
                                 !updating && sdk_.IsLoggedIn());
}

bool ReferralNetworkSheet::Updating() const {
  const std::optional<urnet::ReferralSnapshot> referral = urnw::pages::Balance().Referral();
  return referral && referral->referral_network_updating;
}

void ReferralNetworkSheet::ApplyOutcome(std::string const& outcome) {
  if (outcome == urnet::ReferralNetworkUpdateOutcomeLinked) {
    codeBox_.Text(L"");
    // linking a referral network is the royal-welcome moment; the sheet
    // dismisses itself after the beat (the sdk reads the network again)
    ShowRoyalWelcome();
    return;
  }
  if (outcome == urnet::ReferralNetworkUpdateOutcomeUnlinked) {
    errorText_.Visibility(Visibility::Collapsed);
    return;
  }
  // a code no network has (or this network's own), a used-up code, or no
  // verdict at all: a request that failed is never worded as an invalid code
  if (outcome == urnet::ReferralNetworkUpdateOutcomeInvalid) {
    ShowError(Loc("invalid_referral_code_please_try_again"));
  } else if (outcome == urnet::ReferralNetworkUpdateOutcomeCapped) {
    ShowError(Loc("referral_code_capped"));
  } else {
    ShowError(Loc("something_went_wrong"));
  }
}

void ReferralNetworkSheet::Submit() {
  if (!sdk_.IsLoggedIn()) return;
  // the sdk trims and upper-cases the code, and refuses an incomplete one or a
  // second change while one is in flight (false, and no answer)
  auto weak = weak_from_this();
  const bool sent = urnw::pages::Balance().UpdateReferralNetwork(
      Narrow(codeBox_.Text().c_str()), [weak](std::string const& outcome) {
        if (auto self = weak.lock()) self->ApplyOutcome(outcome);
      });
  if (sent) errorText_.Visibility(Visibility::Collapsed);
}

void ReferralNetworkSheet::ShowRoyalWelcome() {
  dialog_.Title(winrt::box_value(hstring{}));
  dialog_.PrimaryButtonText(hstring{});
  dialog_.IsPrimaryButtonEnabled(false);
  // the welcome swaps into the same dialog, so it obeys the sheet's clamped
  // width too -- read off the live root (sheetfit), not re-fixed at 400
  dialog_.Content(MakeRoyalWelcomePanel(sheetfit::Width(dialog_.XamlRoot(), 400)));

  royalTimer_ = dialog_.DispatcherQueue().CreateTimer();
  royalTimer_.Interval(std::chrono::milliseconds(2000));
  royalTimer_.IsRepeating(false);
  royalTimer_.Tick([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) {
      if (self->royalTimer_) self->royalTimer_.Stop();
      self->dialog_.Hide();
    }
  });
  royalTimer_.Start();
}

// Arm the confirm. A ContentDialog cannot open a second ContentDialog, so the
// confirmation cannot be the modal apple uses - but it must still be a separate
// deliberate act on a DIFFERENT control, or a double-click arms and commits in
// one gesture. So arming switches the SHEET into confirm mode: the warning that
// names what is being forfeited, the primary relabelled to the destructive
// action, and the dialog's own close button as the explicit Cancel.
void ReferralNetworkSheet::ArmUnlink() {
  if (Updating() || currentName_.empty() || unlinkArmed_) return;
  unlinkArmed_ = true;
  ShowError(hstring{urnw::Format("when_unlinking_your_referral_network_you_will_no",
                                 urnw::Widen(currentName_))});
  errorText_.Foreground(colors::DangerBrush());
  // The update field has nothing to do with the pending decision.
  codeBox_.IsEnabled(false);
  unlinkButton_.IsEnabled(false);
  dialog_.PrimaryButtonText(Loc("unlink_referral_network"));
  dialog_.IsPrimaryButtonEnabled(true);
  dialog_.DefaultButton(ContentDialogButton::Close);  // Enter must not commit
}

void ReferralNetworkSheet::DisarmUnlink() {
  unlinkArmed_ = false;
  errorText_.Visibility(Visibility::Collapsed);
  codeBox_.IsEnabled(sdk_.IsLoggedIn());
  unlinkButton_.IsEnabled(true);
  dialog_.PrimaryButtonText(Loc("update"));
  dialog_.DefaultButton(ContentDialogButton::None);
  ApplyGate();
}

void ReferralNetworkSheet::Unlink() {
  if (currentName_.empty() || !unlinkArmed_ || !sdk_.IsLoggedIn()) return;
  // the sdk unlinks only a linked network, one change at a time (false, and
  // no answer, otherwise); the snapshot's in-flight change disables the
  // commit meanwhile
  auto weak = weak_from_this();
  urnw::pages::Balance().UnlinkReferralNetwork([weak](std::string const& outcome) {
    auto self = weak.lock();
    if (!self) return;
    self->DisarmUnlink();  // back to the normal sheet either way
    self->ApplyOutcome(outcome);
  });
}

void ReferralNetworkSheet::ShowError(hstring const& message) {
  errorText_.Text(message);
  errorText_.Foreground(colors::DangerBrush());
  errorText_.Visibility(Visibility::Visible);
}

// ---- BlockedLocationsSheet -------------------------------------------------

std::shared_ptr<BlockedLocationsSheet> BlockedLocationsSheet::Create(XamlRoot const& root,
                                                                     SdkHost& sdk) {
  auto sheet = std::shared_ptr<BlockedLocationsSheet>(new BlockedLocationsSheet(sdk));
  sheet->Build(root);
  sheet->Open();
  return sheet;
}

BlockedLocationsSheet::~BlockedLocationsSheet() {
  controllerSub_.reset();
  if (controller_) controller_->close();
}

void BlockedLocationsSheet::Build(XamlRoot const& root) {
  dialog_ = MakeSheet(root, Loc("blocked_locations"));

  StackPanel content;
  content.MinWidth(sheetfit::Width(root, 420));
  content.Spacing(12);

  // What is blocked now.
  blockedPanel_ = StackPanel();
  blockedPanel_.Spacing(4);
  content.Children().Append(blockedPanel_);
  blockedEmpty_ = TextBlock();
  blockedEmpty_.Text(Loc("no_blocked_locations"));
  blockedEmpty_.FontSize(12);
  blockedEmpty_.Foreground(colors::FaintBrush());
  content.Children().Append(blockedEmpty_);

  Divider(content);

  // Add: the countries the sdk offers, matched by the search.
  TextBlock addLabel;
  addLabel.Text(Loc("select_country_to_block"));
  addLabel.Style(Lookup(L"UrLabelStyle"));
  content.Children().Append(addLabel);

  search_ = TextBox();
  search_.Style(Lookup(L"UrTextInputStyle"));
  search_.PlaceholderText(Loc("search_placeholder"));
  search_.TextChanged([weak = weak_from_this()](auto const&, auto const&) {
    auto self = weak.lock();
    if (!self || !self->controller_) return;
    self->controller_->setCandidateQuery(Narrow(self->search_.Text().c_str()));
  });
  content.Children().Append(search_);

  ScrollViewer scroll;
  scroll.MaxHeight(sheetfit::Height(root, 240));
  scroll.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
  countryPanel_ = StackPanel();
  countryPanel_.Spacing(4);
  scroll.Content(countryPanel_);
  content.Children().Append(scroll);

  // A failed add or remove: the sdk names it, and the sheet says it here.
  errorText_ = TextBlock();
  errorText_.FontSize(12);
  errorText_.TextWrapping(TextWrapping::Wrap);
  errorText_.Foreground(colors::DangerBrush());
  errorText_.Visibility(Visibility::Collapsed);
  content.Children().Append(errorText_);

  dialog_.Content(content);
}

void BlockedLocationsSheet::Open() {
  // apiReady() is NOT a session check - it is api_.has_value(), set at SDK
  // INIT, not at login (Startup.h says so about the preview switch, and this
  // sheet proved it: opened with no session it fired a real unauthenticated
  // request at production and rendered the 401 as "No blocked locations").
  if (!sdk_.IsLoggedIn()) {
    noSession_ = true;
    RenderBlocked();
    RenderCountries();
    return;
  }
  controller_ = sdk_.api().openBlockedLocationsViewController();
  auto queue = dialog_.DispatcherQueue();
  auto weak = weak_from_this();
  // On an sdk thread, or this one inside an action: the snapshot is read
  // back on the UI thread.
  controllerSub_.emplace(controller_->addBlockedLocationsListener([queue, weak] {
    queue.TryEnqueue([weak] {
      if (auto self = weak.lock()) self->Publish();
    });
  }));
  controller_->start();
  Publish();
}

void BlockedLocationsSheet::Publish() {
  if (!controller_) return;
  static std::atomic<bool> logged{false};
  snapshot_ = ReadSdkList(logged, "blocked locations getSnapshot",
                          [&] { return controller_->getSnapshot(); });
  if (snapshot_) {
    // the sdk's error, said once here
    if (snapshot_->Error == urnet::BlockedLocationsErrorBlockFailed) {
      ShowError(Loc("blocked_location_could_not_be_added_please_try"));
      controller_->clearError();
    } else if (snapshot_->Error == urnet::BlockedLocationsErrorUnblockFailed) {
      ShowError(Loc("blocked_location_could_not_be_removed_please_try"));
      controller_->clearError();
    }
  }
  RenderBlocked();
  RenderCountries();
}

void BlockedLocationsSheet::RenderBlocked() {
  blockedPanel_.Children().Clear();
  std::vector<urnet::BlockedLocation> blocked;
  if (snapshot_ && snapshot_->BlockedLocations) blocked = *snapshot_->BlockedLocations;
  // Four outcomes, four different lines. "No blocked locations" is reserved
  // for the one case where the server actually said so.
  rows::FieldState state = rows::FieldState::Loading;
  if (noSession_) {
    state = rows::FieldState::NoSession;
  } else if (snapshot_ && snapshot_->BlockedState == urnet::BlockedLocationsStateFailed) {
    state = rows::FieldState::Failed;
  } else if (snapshot_ && snapshot_->BlockedState == urnet::BlockedLocationsStateLoaded) {
    state = blocked.empty() ? rows::FieldState::Empty : rows::FieldState::Loaded;
  }
  if (state != rows::FieldState::Loaded || blocked.empty()) {
    blockedEmpty_.Visibility(Visibility::Visible);
    ApplyFieldState(blockedEmpty_, state);
    if (state == rows::FieldState::Empty) {
      // the shipped, specific empty line beats the generic "None"
      blockedEmpty_.Text(Loc("no_blocked_locations"));
    }
    if (blocked.empty()) return;
  } else {
    blockedEmpty_.Visibility(Visibility::Collapsed);
  }
  for (auto const& location : blocked) {
    Button remove;
    remove.Content(winrt::box_value(Loc("remove")));
    remove.Foreground(colors::DangerBrush());
    remove.IsEnabled(location.location_id.has_value() && !snapshot_->Processing);
    remove.Click([weak = weak_from_this(), location](auto const&, auto const&) {
      auto self = weak.lock();
      if (!self || !self->controller_) return;
      self->errorText_.Visibility(Visibility::Collapsed);
      self->controller_->unblock(location);
    });
    Row(blockedPanel_, H(location.location_name), hstring{}, remove);
  }
}

void BlockedLocationsSheet::RenderCountries() {
  countryPanel_.Children().Clear();
  if (snapshot_ && snapshot_->Candidates) {
    for (auto const& country : *snapshot_->Candidates) {
      Button row;
      row.Style(Lookup(L"UrCardRowButtonStyle"));
      row.HorizontalAlignment(HorizontalAlignment::Stretch);
      row.HorizontalContentAlignment(HorizontalAlignment::Left);
      row.Content(winrt::box_value(H(country.name.value_or(std::string()))));
      row.IsEnabled(!snapshot_->Processing);
      row.Click([weak = weak_from_this(), country](auto const&, auto const&) {
        auto self = weak.lock();
        if (!self || !self->controller_) return;
        self->errorText_.Visibility(Visibility::Collapsed);
        self->controller_->block(country);
      });
      countryPanel_.Children().Append(row);
    }
  }
  // What the candidate list says, the sdk's: loading, failed, or no country
  // matching the search. "No session" is this sheet's own.
  TextBlock note;
  note.FontSize(12);
  note.TextWrapping(TextWrapping::Wrap);
  if (noSession_) {
    ApplyFieldState(note, rows::FieldState::NoSession);
  } else if (!snapshot_ || snapshot_->CandidatesNotice == urnet::LocationsFeedNoticeLoading) {
    ApplyFieldState(note, rows::FieldState::Loading);
  } else if (snapshot_->CandidatesNotice == urnet::LocationsFeedNoticeFailed) {
    ApplyFieldState(note, rows::FieldState::Failed);
  } else if (snapshot_->CandidatesNotice == urnet::LocationsFeedNoticeNoResults) {
    note.Text(Loc("no_locations_found"));
    note.Foreground(colors::FaintBrush());
  } else {
    return;
  }
  countryPanel_.Children().Append(note);
}

void BlockedLocationsSheet::ShowError(hstring const& message) {
  errorText_.Text(message);
  errorText_.Visibility(Visibility::Visible);
}

// ---- ExcludedExitLocationsSheet --------------------------------------------

std::shared_ptr<ExcludedExitLocationsSheet> ExcludedExitLocationsSheet::Create(
    XamlRoot const& root, SdkHost& sdk) {
  auto sheet = std::shared_ptr<ExcludedExitLocationsSheet>(new ExcludedExitLocationsSheet(sdk));
  sheet->Build(root);
  sheet->RenderExcluded();
  sheet->RenderResults();
  return sheet;
}

void ExcludedExitLocationsSheet::Build(XamlRoot const& root) {
  dialog_ = MakeSheet(root, Loc("excluded_exit_locations"));

  StackPanel content;
  content.MinWidth(sheetfit::Width(root, 420));
  content.Spacing(12);

  TextBlock description;
  description.Text(Loc("excluded_exit_locations_description"));
  description.FontSize(12);
  description.TextWrapping(TextWrapping::Wrap);
  description.Foreground(colors::MutedBrush());
  content.Children().Append(description);

  excludedPanel_ = StackPanel();
  excludedPanel_.Spacing(4);
  content.Children().Append(excludedPanel_);
  excludedEmpty_ = TextBlock();
  excludedEmpty_.Text(Loc("no_excluded_exit_locations"));
  excludedEmpty_.FontSize(12);
  excludedEmpty_.TextWrapping(TextWrapping::Wrap);
  excludedEmpty_.Foreground(colors::FaintBrush());
  content.Children().Append(excludedEmpty_);

  Divider(content);

  search_ = TextBox();
  search_.Style(Lookup(L"UrTextInputStyle"));
  search_.PlaceholderText(Loc("search_exit_locations_placeholder"));
  // a placeholder is not an accessible name
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(
      search_, Loc("search_exit_locations_placeholder"));
  searchTimer_ = dialog_.DispatcherQueue().CreateTimer();
  searchTimer_.Interval(std::chrono::milliseconds(300));
  searchTimer_.IsRepeating(false);
  searchTimer_.Tick([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->Search();
  });
  search_.TextChanged([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) {
      self->searchTimer_.Stop();
      self->searchTimer_.Start();
    }
  });
  content.Children().Append(search_);

  ScrollViewer scroll;
  scroll.MaxHeight(sheetfit::Height(root, 240));
  scroll.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
  resultPanel_ = StackPanel();
  resultPanel_.Spacing(4);
  scroll.Content(resultPanel_);
  content.Children().Append(scroll);

  dialog_.Content(content);
}

namespace {

// The name an excluded place's row shows, as the location list names it: a
// country in the app's language, the server's name for a region or a city.
hstring ExcludedLocationName(urnet::ConnectLocation const& location) {
  const bool isCountry =
      location.location_type && *location.location_type == urnet::LocationTypeCountry;
  return hstring{connection_region::LocationDisplayName(
      isCountry, location.country_code.value_or(std::string()),
      Widen(location.name.value_or(std::string())), RegionDisplayName)};
}

// The country a region or a city is in, in the app's language, empty for a
// country: there is a Georgia of each kind.
hstring ExcludedLocationNote(urnet::ConnectLocation const& location) {
  if (location.location_type && *location.location_type == urnet::LocationTypeCountry) return {};
  return hstring{connection_region::LocationDisplayName(
      true, location.country_code.value_or(std::string()),
      Widen(location.country.value_or(std::string())), RegionDisplayName)};
}

}  // namespace

void ExcludedExitLocationsSheet::RenderExcluded() {
  excludedPanel_.Children().Clear();
  const auto excluded = sdk_.ExcludedExitLocations();
  excludedEmpty_.Visibility(excluded.empty() ? Visibility::Visible : Visibility::Collapsed);
  for (auto const& location : excluded) {
    Button remove;
    remove.Content(winrt::box_value(Loc("remove")));
    remove.Foreground(colors::DangerBrush());
    remove.Click([weak = weak_from_this(), location](auto const&, auto const&) {
      if (auto self = weak.lock()) self->SetExcluded(location, false);
    });
    Row(excludedPanel_, ExcludedLocationName(location), ExcludedLocationNote(location),
        remove);
  }
}

void ExcludedExitLocationsSheet::RenderResults() {
  resultPanel_.Children().Clear();
  const auto excluded = sdk_.ExcludedExitLocations();
  for (auto const& location : results_) {
    if (!urnet::canExcludeExitLocation(location)) continue;
    const bool already =
        std::any_of(excluded.begin(), excluded.end(), [&](urnet::ConnectLocation const& kept) {
          return IsLocationSelected(kept, location);
        });
    if (already) continue;
    Button exclude;
    exclude.Content(winrt::box_value(Loc("exclude_exit_location")));
    exclude.Click([weak = weak_from_this(), location](auto const&, auto const&) {
      if (auto self = weak.lock()) self->SetExcluded(location, true);
    });
    Row(resultPanel_, ExcludedLocationName(location), ExcludedLocationNote(location),
        exclude);
  }
}

void ExcludedExitLocationsSheet::Search() {
  const std::string query = TrimLocationQuery(Narrow(search_.Text().c_str()));
  const uint64_t sequence = ++searchSequence_;
  if (query.empty()) {
    results_.clear();
    RenderResults();
    return;
  }
  urnet::FindLocationsArgs args;
  args.query = query;
  auto queue = dialog_.DispatcherQueue();
  auto weak = weak_from_this();
  sdk_.api().findProviderLocations(
      args, [queue, weak, sequence, query](std::optional<urnet::FindLocationsResult> result,
                                           std::optional<std::string> err) {
        std::vector<urnet::ConnectLocation> places;
        if (result && !err) {
          if (auto filtered = urnet::getFilteredLocationsFromResult(result, query)) {
            for (auto const* list : {&filtered->BestMatches, &filtered->Countries,
                                     &filtered->Regions, &filtered->Cities}) {
              if (*list) places.insert(places.end(), (*list)->begin(), (*list)->end());
            }
          }
        } else {
          LogWarn("settings: findProviderLocations failed: {}",
                  err ? *err : std::string("no result"));
        }
        queue.TryEnqueue([weak, sequence, places = std::move(places)]() mutable {
          auto self = weak.lock();
          if (!self || self->searchSequence_ != sequence) return;
          self->results_ = std::move(places);
          self->RenderResults();
        });
      });
}

void ExcludedExitLocationsSheet::SetExcluded(urnet::ConnectLocation const& location,
                                             bool excluded) {
  // The sdk keeps the list in a file it writes under its auth lock: off this
  // thread (SdkHost::SetExcludedExitLocation), and the sheet redraws when the
  // read after the write lands, back on this thread.
  auto queue = dialog_.DispatcherQueue();
  std::weak_ptr<ExcludedExitLocationsSheet> weak = weak_from_this();
  sdk_.SetExcludedExitLocation(location, excluded, [queue, weak] {
    queue.TryEnqueue([weak] {
      if (auto self = weak.lock()) {
        self->RenderExcluded();
        self->RenderResults();
      }
    });
  });
}

// ---- PostQuantumIdentitySheet ----------------------------------------------

std::shared_ptr<PostQuantumIdentitySheet> PostQuantumIdentitySheet::Create(XamlRoot const& root,
                                                                           SdkHost& sdk) {
  auto sheet = std::shared_ptr<PostQuantumIdentitySheet>(new PostQuantumIdentitySheet(sdk));
  sheet->Build(root);
  sheet->Load();
  return sheet;
}

void PostQuantumIdentitySheet::Build(XamlRoot const& root) {
  dialog_ = MakeSheet(root, Loc("post_quantum_identity"));

  StackPanel content;
  content.MinWidth(sheetfit::Width(root, 420));
  content.Spacing(12);

  identicon_ = Image();
  identicon_.Width(80);
  identicon_.Height(80);
  identicon_.HorizontalAlignment(HorizontalAlignment::Center);
  identicon_.Visibility(Visibility::Collapsed);
  content.Children().Append(identicon_);

  hashText_ = TextBlock();
  hashText_.FontSize(13);
  hashText_.FontFamily(Media::FontFamily(L"Consolas"));
  hashText_.TextWrapping(TextWrapping::Wrap);
  hashText_.HorizontalAlignment(HorizontalAlignment::Center);
  hashText_.TextAlignment(TextAlignment::Center);
  hashText_.IsTextSelectionEnabled(true);
  content.Children().Append(hashText_);

  copyHash_ = Button();
  copyHash_.Content(winrt::box_value(Loc("copy")));
  copyHash_.HorizontalAlignment(HorizontalAlignment::Center);
  // Nothing has been read yet, so there is nothing to copy. An enabled Copy
  // over an empty hash is an affordance that lies about what it will do.
  copyHash_.IsEnabled(false);
  copyHash_.Click([weak = weak_from_this()](auto const&, auto const&) {
    auto self = weak.lock();
    if (!self || self->hash_.empty()) return;
    CopyToClipboard(self->hash_);  // the raw hash, never the grouped display form
    self->statusText_.Text(Loc("identity_key_hash_copied"));
    self->statusText_.Foreground(colors::MutedBrush());
    self->statusText_.Visibility(Visibility::Visible);
  });
  content.Children().Append(copyHash_);

  Supporting(content, Loc("post_quantum_identity_explanation"));
  Divider(content);

  TextBlock providersLabel;
  providersLabel.Text(Loc("provider_identities"));
  providersLabel.Style(Lookup(L"UrLabelStyle"));
  content.Children().Append(providersLabel);

  ScrollViewer scroll;
  scroll.MaxHeight(sheetfit::Height(root, 200));
  scroll.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
  providerPanel_ = StackPanel();
  providerPanel_.Spacing(8);
  scroll.Content(providerPanel_);
  content.Children().Append(scroll);

  statusText_ = TextBlock();
  statusText_.FontSize(12);
  statusText_.TextWrapping(TextWrapping::Wrap);
  statusText_.Foreground(colors::FaintBrush());
  content.Children().Append(statusText_);

  dialog_.Content(content);
}

// N3: the controller's reads are DeviceRemote calls, i.e. synchronous RPCs to
// the service, and they used to run on the UI thread BEFORE ShowAsync - so a
// wedged or slow service froze the whole app with no dialog on screen to
// explain it. The dialog shows first and the reads happen on a background
// thread, the first time and again on each change the controller tells.
winrt::fire_and_forget PostQuantumIdentitySheet::Load() {
  // The session's controller (SdkHost::PostQuantumIdentityController), held
  // for the whole read. With none, say so: an empty provider list would
  // otherwise read as "no peer has an identity", which is a claim about the
  // network rather than about this app.
  const auto controller = sdk_.PostQuantumIdentityController();
  if (!controller) {
    // Say it where the hash would be, not only under the provider list, and
    // leave Copy disabled - there is nothing to put on the clipboard.
    const FieldState state =
        sdk_.IsLoggedIn() ? FieldState::NoDevice : FieldState::NoSession;
    ApplyFieldState(hashText_, state);
    ApplyFieldState(statusText_, state);
    co_return;
  }
  auto weak = weak_from_this();
  auto queue = dialog_.DispatcherQueue();
  if (!identitySub_) {
    // Live: each change of the identities reads the sheet again. The listener
    // fires on an sdk thread, so it only queues the read for the UI thread.
    identitySub_.emplace(controller->addPostQuantumIdentityListener([queue, weak] {
      queue.TryEnqueue([weak] {
        if (auto self = weak.lock()) self->Load();
      });
    }));
  }
  if (!loaded_) {
    ApplyFieldState(hashText_, FieldState::Loading);
    ApplyFieldState(statusText_, FieldState::Loading);
  }

  std::optional<ProviderIdentityRow> own;
  std::vector<uint8_t> ownIdenticonPng;
  std::vector<ProviderIdentityRow> providers;
  bool failed = false;

  co_await winrt::resume_background();
  try {
    // the sdk's rows, with the canonical hash and the forms it is shown in
    if (const auto row = controller->getOwnIdentity()) own = IdentityRowOf(*row);
    // The identicon, rendered by the controller on its own goroutine at 2x
    // the display size, as apple does, so it stays crisp: the first ask
    // queues the render, which tells the listener once it is ready, and the
    // next Load carries the png. Never rendered on the UI thread (factury
    // crash/android A22).
    if (own && !own->key.empty()) ownIdenticonPng = controller->getIdenticonPng(own->key, 160);
    providers = ReadProviderIdentityRows(controller->getProviderIdentityRows());
  } catch (const std::exception& e) {
    LogWarn("settings: post quantum identity read failed: {}", e.what());
    failed = true;
  } catch (...) {
    LogWarn("settings: post quantum identity read failed");
    failed = true;
  }
  // Back to the UI thread the way every other callback in this file does it -
  // there is no resume_foreground overload for Microsoft.UI.Dispatching.
  queue.TryEnqueue([weak, failed, own, ownIdenticonPng, providers] {
    // The sheet may have been dismissed while the RPCs were in flight.
    if (auto self = weak.lock()) self->ApplyIdentity(failed, own, ownIdenticonPng, providers);
  });
}

void PostQuantumIdentitySheet::ApplyIdentity(bool failed,
                                             std::optional<ProviderIdentityRow> const& own,
                                             std::vector<uint8_t> const& ownIdenticonPng,
                                             std::vector<ProviderIdentityRow> const& providers) {
  if (failed) {
    // a later read that fails keeps what an earlier one showed
    if (!loaded_) {
      ApplyFieldState(hashText_, FieldState::Failed);
      ApplyFieldState(statusText_, FieldState::Failed);
    }
    return;
  }
  loaded_ = true;

  // This device's hash, in every group as the sdk forms it (GroupedHash);
  // Copy takes the canonical hash, never a grouped form.
  hash_ = own ? own->hash : std::string();
  if (hash_.empty()) {
    ApplyFieldState(hashText_, FieldState::Empty);
    copyHash_.IsEnabled(false);
  } else {
    ApplyFieldState(hashText_, FieldState::Loaded, H(own->groupedHash));
    copyHash_.IsEnabled(true);
  }

  // The identicon is the point of the panel: it is byte-identical on every
  // platform for the same key, so two people can compare glyphs out of band.
  // The controller's png (Load), decoded only when the key changed; until the
  // controller has rendered it the identicon stays hidden.
  if (own && !ownIdenticonPng.empty() && own->hash != identiconHash_) {
    identiconHash_ = own->hash;
    SetIdenticon(ownIdenticonPng);
  }

  // Each provider: its client id, and its canonical hash as a row shows it
  // (the sdk's DisplayHash), never its raw public key. The controller also
  // tells a rendered identicon, and a read lists the same providers in another
  // order: the rows stay as they are for both.
  if (drawnProviders_ && SameProviderIdentityRows(providers, *drawnProviders_)) return;
  drawnProviders_ = providers;
  providerPanel_.Children().Clear();
  for (auto const& identity : providers) {
    StackPanel row;
    row.Spacing(4);
    TextBlock client;
    client.Text(H(identity.clientId));
    client.FontSize(12);
    client.FontFamily(Media::FontFamily(L"Consolas"));
    client.TextTrimming(TextTrimming::CharacterEllipsis);
    row.Children().Append(client);
    TextBlock hashLine;
    hashLine.Text(H(identity.displayHash));
    hashLine.FontSize(11);
    hashLine.FontFamily(Media::FontFamily(L"Consolas"));
    hashLine.Foreground(colors::FaintBrush());
    hashLine.TextTrimming(TextTrimming::CharacterEllipsis);
    row.Children().Append(hashLine);
    providerPanel_.Children().Append(row);
  }
  statusText_.Text(hstring{urnw::Plural("connected_provider_count",
                                        static_cast<int64_t>(providers.size()))});
  statusText_.Foreground(colors::FaintBrush());
}

// Feeding PNG bytes to a BitmapImage means an IRandomAccessStream, and every
// step of that is async. Doing it with blocking .get() calls would be a
// synchronous wait on the UI thread — the STA-blocking-wait C++/WinRT asserts
// on — so this is a coroutine that starts on the UI thread and resumes there.
winrt::fire_and_forget PostQuantumIdentitySheet::SetIdenticon(std::vector<uint8_t> png) {
  auto weak = weak_from_this();
  try {
    winrt::Windows::Storage::Streams::InMemoryRandomAccessStream stream;
    winrt::Windows::Storage::Streams::DataWriter writer{stream};
    writer.WriteBytes(winrt::array_view<const uint8_t>(png.data(), png.data() + png.size()));
    co_await writer.StoreAsync();
    co_await writer.FlushAsync();
    writer.DetachStream();
    stream.Seek(0);

    Media::Imaging::BitmapImage bitmap;
    co_await bitmap.SetSourceAsync(stream);
    // The sheet may have been dismissed while the decode was in flight.
    if (auto self = weak.lock()) {
      self->identicon_.Source(bitmap);
      self->identicon_.Visibility(Visibility::Visible);
    }
  } catch (const std::exception& e) {
    LogWarn("settings: identicon decode failed: {}", e.what());
  } catch (...) {
    LogWarn("settings: identicon decode failed");
  }
}

// ---- DeleteAccountSheet ----------------------------------------------------

namespace {

// The delete-account warning's line for one store's subscription (the sdk's
// SubscriptionStore*: the App Store, Google Play or Stripe), which takes the
// day it renews.
std::wstring DeleteAccountSubscriptionLine(std::string const& store, std::wstring const& date) {
  if (store == urnet::SubscriptionStoreApple) {
    return Format("delete_account_subscription_app_store", date);
  }
  if (store == urnet::SubscriptionStoreGoogle) {
    return Format("delete_account_subscription_google_play", date);
  }
  return Format("delete_account_subscription_stripe", date);
}

}  // namespace

std::shared_ptr<DeleteAccountSheet> DeleteAccountSheet::Create(XamlRoot const& root,
                                                               SdkHost& sdk, bool canTakeOut) {
  auto sheet = std::shared_ptr<DeleteAccountSheet>(new DeleteAccountSheet(sdk));
  sheet->canTakeOut_ = canTakeOut;
  sheet->Build(root);
  sheet->OpenSignIns();
  sheet->LoadNetworkName();  // the gate arms only on a fresh read
  sheet->OpenSubscriptions();  // the subscriptions' warning comes before the confirmation
  return sheet;
}

DeleteAccountSheet::~DeleteAccountSheet() { CloseSubscriptions(); }

// The sdk's AccountDeletionViewController on the session's Api, which checks
// the network's subscriptions (start). Without a session nothing can be
// checked, so the sheet shows the general caution, as for a failed check.
void DeleteAccountSheet::OpenSubscriptions() {
  urnet::AccountDeletionSnapshot failed{};
  failed.check_failed = true;
  // where the network keeps its mail and files isn't known then either
  failed.storage = urnet::AccountDeletionStorageEither;
  // nor whether this sign-in is the person's own: no copy is offered
  failed.other_network = true;
  if (!sdk_.IsLoggedIn() || !sdk_.apiReady()) {
    ApplySubscriptions(failed);
    return;
  }
  try {
    deletionVc_.emplace(sdk_.api().openAccountDeletionViewController());
  } catch (std::exception const& e) {
    LogError("settings: could not open the account deletion controller: {}", e.what());
    deletionVc_.reset();
    ApplySubscriptions(failed);
    return;
  }
  auto queue = dialog_.DispatcherQueue();
  auto weak = weak_from_this();
  // the SDK calls from its own thread; the snapshot is drawn on the UI thread
  deletionSub_.emplace(deletionVc_->addAccountDeletionListener(
      [queue, weak](std::optional<urnet::AccountDeletionSnapshot> snapshot) {
        if (!snapshot) return;
        queue.TryEnqueue([weak, snapshot = std::move(*snapshot)] {
          if (auto self = weak.lock()) self->ApplySubscriptions(snapshot);
        });
      }));
  // the state now, checking until the controller says otherwise: the listener
  // hears only the changes after it was added
  urnet::AccountDeletionSnapshot checking{};
  checking.checking = true;
  ApplySubscriptions(deletionVc_->getSnapshot().value_or(checking));
  deletionVc_->start();
}

void DeleteAccountSheet::CloseSubscriptions() {
  deletionSub_.reset();  // unsubscribes
  if (deletionVc_) {
    try {
      deletionVc_->close();
    } catch (std::exception const& e) {
      LogWarn("settings: closing the account deletion controller failed: {}", e.what());
    }
  }
  deletionVc_.reset();
}

// The sign-ins at other companies are on this person's devices alone, so nothing can end
// one once the account is gone: the deletion ends them first, or the person says to go on
// without.
void DeleteAccountSheet::OpenSignIns() {
  signIns_ = sidecar::account::AccountSignInsPart::Make(
      App().sidecarHost(),
      [weak = weak_from_this()] {
        if (auto self = weak.lock()) self->UpdateGate();
      },
      [weak = weak_from_this()] {
        if (auto self = weak.lock()) self->Submit(true);
      });
  signInsPlace_.Child(signIns_->root());
}

// What the deletion takes for good, and that an exported copy doesn't outlive the
// account. Nothing for a network with no sidecar, and while it is read.
void DeleteAccountSheet::ApplyStorage(urnet::AccountDeletionSnapshot const& snapshot) {
  storagePanel_.Children().Clear();
  const bool lost = !snapshot.checking && snapshot.storage != urnet::AccountDeletionStorageNone;
  storagePanel_.Visibility(lost ? Visibility::Visible : Visibility::Collapsed);
  if (!lost) return;
  const auto add = [this](hstring const& words) {
    TextBlock line;
    line.Text(words);
    line.FontSize(14);
    line.TextWrapping(TextWrapping::Wrap);
    storagePanel_.Children().Append(line);
  };
  // a place this app doesn't know reads as either
  add(snapshot.storage == urnet::AccountDeletionStorageHosted       ? Loc("delete_account_storage_hosted")
      : snapshot.storage == urnet::AccountDeletionStorageOwnDevices ? Loc("delete_account_storage_own_devices")
                                                                    : Loc("delete_account_storage_either"));
  add(Loc("delete_account_take_out_first"));
  // the deletion takes the person's own network, and a copy made here would be of the Team.
  // Without the controller nobody read whose sign-in this is: no copy, and no word of a Team
  if (snapshot.other_network) {
    if (deletionVc_) add(Loc("takeout_before_delete_personal"));
    return;
  }
  if (!canTakeOut_) return;
  // a copy that opens without us (DESIGN-UI.md ST21). The deletion waits for none.
  HyperlinkButton takeOut;
  takeOut.Content(winrt::box_value(Loc("takeout_before_delete")));
  takeOut.Padding(Thickness{0, 0, 0, 0});
  takeOut.Click([weak = weak_from_this()](auto const&, auto const&) {
    auto self = weak.lock();
    if (!self || self->deleting_) return;
    self->takeOutChosen_ = true;
    self->dialog_.Hide();
  });
  storagePanel_.Children().Append(takeOut);
}

// The Teams that can't do without the person yet (owner decision 1446): what to do in each
// first, and the way there. It is told, and the deletion stays the person's own.
void DeleteAccountSheet::ApplyTeams(urnet::AccountDeletionSnapshot const& snapshot) {
  teamsPanel_.Children().Clear();
  const auto add = [this](hstring const& words) {
    TextBlock line;
    line.Text(words);
    line.FontSize(14);
    line.TextWrapping(TextWrapping::Wrap);
    teamsPanel_.Children().Append(line);
  };
  if (!snapshot.checking && snapshot.teams) {
    for (auto const& team : *snapshot.teams) {
      // a person wrote the name
      const hstring name = urnw::sidecar::NameText(team.name);
      add(urnw::sidecar::Say(urnw::sidecar::account::DeletionTeamKey(team.reason_id), urnw::sidecar::InSentence(name)));
      HyperlinkButton open;
      open.Content(winrt::box_value(Loc("widget_open")));
      // which of them, for a screen reader
      winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(
          open, urnw::sidecar::FactsLine({Loc("widget_open"), name}));
      open.Padding(Thickness{0, 0, 0, 0});
      open.Click([weak = weak_from_this(), id = team.network_id](auto const&, auto const&) {
        auto self = weak.lock();
        if (!self || self->deleting_) return;
        self->teamChosen_ = id;
        self->dialog_.Hide();
      });
      teamsPanel_.Children().Append(open);
    }
  }
  if (!snapshot.checking && snapshot.teams_unread) add(Loc("delete_account_teams_unread"));
  teamsPanel_.Visibility(teamsPanel_.Children().Size() == 0 ? Visibility::Collapsed : Visibility::Visible);
}

// Draws the controller's snapshot: "checking" while the primary waits, the
// general caution when the check failed, and each subscription's lines with
// its Cancel subscription link.
void DeleteAccountSheet::ApplySubscriptions(urnet::AccountDeletionSnapshot const& snapshot) {
  checking_ = snapshot.checking;
  ApplyStorage(snapshot);
  ApplyTeams(snapshot);
  subscriptionPanel_.Children().Clear();
  if (snapshot.checking) {
    TextBlock line;
    line.Text(Loc("delete_account_subscriptions_checking"));
    line.FontSize(14);
    line.TextWrapping(TextWrapping::Wrap);
    line.Foreground(colors::MutedBrush());
    subscriptionPanel_.Children().Append(line);
  } else if (snapshot.check_failed) {
    TextBlock caution;
    caution.Text(Loc("delete_account_subscriptions_check_failed"));
    caution.FontSize(14);
    caution.TextWrapping(TextWrapping::Wrap);
    caution.Foreground(colors::DangerBrush());
    subscriptionPanel_.Children().Append(caution);
  } else if (snapshot.show_warning && snapshot.subscriptions) {
    for (auto const& subscription : *snapshot.subscriptions) {
      const std::wstring date = 0 < subscription.period_end_time
                                    ? Widen(FormatLocalDate(subscription.period_end_time))
                                    : std::wstring(L"\u2014");
      TextBlock line;
      line.Text(hstring{DeleteAccountSubscriptionLine(subscription.store, date)});
      line.FontSize(14);
      line.TextWrapping(TextWrapping::Wrap);
      subscriptionPanel_.Children().Append(line);
      // whether deleting the account cancels it, the sdk's deletion_cancels
      TextBlock effect;
      effect.Text(subscription.deletion_cancels ? Loc("delete_account_subscription_cancelled")
                                                : Loc("delete_account_subscription_not_cancelled"));
      effect.FontSize(12);
      effect.TextWrapping(TextWrapping::Wrap);
      effect.Foreground(subscription.deletion_cancels ? colors::MutedBrush() : colors::DangerBrush());
      subscriptionPanel_.Children().Append(effect);
      HyperlinkButton cancelPage;
      cancelPage.Content(winrt::box_value(Loc("site_sub_cancel")));
      cancelPage.Padding(Thickness{0, 0, 0, 0});
      cancelPage.Click([weak = weak_from_this(), store = subscription.store](auto const&, auto const&) {
        if (auto self = weak.lock()) self->OpenCancelPage(store);
      });
      subscriptionPanel_.Children().Append(cancelPage);
    }
  }
  UpdateGate();
}

// The page that cancels the store's subscription, the controller's CancelPage,
// launched at once: a Stripe billing portal link expires minutes after it is
// made. It carries a session, so it is never logged.
void DeleteAccountSheet::OpenCancelPage(std::string store) {
  if (!deletionVc_ || openingPage_) return;
  openingPage_ = true;
  pageError_.Visibility(Visibility::Collapsed);
  auto queue = dialog_.DispatcherQueue();
  auto weak = weak_from_this();
  deletionVc_->cancelPage(store, [queue, weak](std::string url, std::string errorId) {
    // no page: "" with the error's id (AccountDeletionCancelPageErrorFailed)
    if (errorId != urnet::AccountDeletionCancelPageErrorNone) url.clear();
    // the line for a page that did not open: sign in again when the network
    // credential stops the portal (the server rejected it, or the api no
    // longer holds it; owner 2026-12-17), else the portal's own line
    const std::string failureKey = errorId == urnet::AccountDeletionCancelPageErrorSignInAgain
                                       ? std::string(apierror::kSignInAgainKey)
                                       : std::string("subscription_portal_open_failed");
    queue.TryEnqueue([weak, url, failureKey] {
      if (auto self = weak.lock()) self->LaunchCancelPage(url, failureKey);
    });
  });
}

winrt::fire_and_forget DeleteAccountSheet::LaunchCancelPage(std::string url, std::string failureKey) {
  auto self = shared_from_this();  // keep the sheet alive across the launch
  // Await the launcher's verdict: a launch that failed must not look like a
  // page that opened (SettingsPage's LaunchCustomerPortal).
  bool launched = false;
  if (!url.empty()) {
    try {
      launched = co_await winrt::Windows::System::Launcher::LaunchUriAsync(
          winrt::Windows::Foundation::Uri(winrt::to_hstring(url)));
    } catch (winrt::hresult_error const& e) {
      LogWarn("settings: the cancel page launch failed: {}", Narrow(std::wstring{e.message()}));
      launched = false;
    } catch (...) {
      launched = false;
    }
  }
  openingPage_ = false;
  if (launched) co_return;
  // a page that was made but did not launch reads the portal's own line
  pageError_.Text(Loc(url.empty() ? failureKey : std::string("subscription_portal_open_failed")));
  pageError_.Visibility(Visibility::Visible);
}

// Read the network name of the session that is current RIGHT NOW. Nothing is
// passed in and nothing cached is trusted: see the header for why.
void DeleteAccountSheet::LoadNetworkName() {
  if (!sdk_.IsLoggedIn()) {
    ApplyName(FieldState::NoSession, {});
    return;
  }
  ApplyName(FieldState::Loading, {});
  auto queue = dialog_.DispatcherQueue();
  auto weak = weak_from_this();
  sdk_.api().getNetworkUser([queue, weak](std::optional<urnet::GetNetworkUserResult> result,
                                          std::optional<std::string> err) {
    std::string error;
    if (result && result->error) error = result->error->message;
    else if (err) error = *err;
    const bool failed = !error.empty() || !result || !result->network_user;
    if (failed) LogWarn("settings: delete-account name read failed: {}", error);
    std::string name;
    if (!failed) name = result->network_user->network_name;
    queue.TryEnqueue([weak, failed, name] {
      auto self = weak.lock();
      if (!self) return;
      // A failed read leaves the gate closed. Refusing to offer the action is
      // the only safe answer when we cannot say WHICH network would go.
      self->ApplyName(failed || name.empty() ? FieldState::Failed : FieldState::Loaded, name);
    });
  });
}

void DeleteAccountSheet::ApplyName(rows::FieldState state, std::string const& name) {
  networkName_ = state == FieldState::Loaded ? name : std::string();
  ApplyFieldState(nameText_, state, H(name));
  // The placeholder is the name to type, so it must never show a stale one.
  confirmBox_.PlaceholderText(H(networkName_));
  confirmBox_.IsEnabled(!networkName_.empty());
  UpdateGate();
}

// The single place the primary is allowed to become enabled. Fails closed on an
// empty networkName_, which is the state after any failure and before any read.
void DeleteAccountSheet::UpdateGate() {
  const std::string typed = Trim(Narrow(confirmBox_.Text().c_str()));
  // the subscriptions' warning comes before the confirmation
  const bool armed = !deleting_ && !checking_ && !networkName_.empty() && typed == networkName_;
  dialog_.IsPrimaryButtonEnabled(armed && signIns_ && signIns_->CanDelete());
  if (signIns_) signIns_->SetArmed(armed);
}

void DeleteAccountSheet::Build(XamlRoot const& root) {
  dialog_ = MakeSheet(root, Loc("are_you_sure_delete_account"));
  dialog_.PrimaryButtonText(Loc("delete_account_2"));
  dialog_.CloseButtonText(Loc("cancel"));
  // Cancel is the default so that Enter cannot destroy a network, and the
  // primary starts disabled: nothing about this dialog should be one keystroke.
  dialog_.DefaultButton(ContentDialogButton::Close);
  dialog_.IsPrimaryButtonEnabled(false);

  StackPanel content;
  content.MinWidth(sheetfit::Width(root, 400));
  content.Spacing(12);

  TextBlock warning;
  warning.Text(Loc("site_app_delete_warning"));
  warning.FontSize(14);
  warning.TextWrapping(TextWrapping::Wrap);
  warning.Foreground(colors::DangerBrush());
  content.Children().Append(warning);

  // what is lost for good comes right under the question
  storagePanel_ = StackPanel();
  storagePanel_.Spacing(8);
  storagePanel_.Visibility(Visibility::Collapsed);
  content.Children().Append(storagePanel_);

  // then the Teams that still need the person (ApplyTeams)
  teamsPanel_ = StackPanel();
  teamsPanel_.Spacing(8);
  teamsPanel_.Visibility(Visibility::Collapsed);
  content.Children().Append(teamsPanel_);

  // then what is signed in at other companies with this account (OpenSignIns)
  signInsPlace_ = Border();
  content.Children().Append(signInsPlace_);

  // the store subscriptions that will bill the network again, the sdk's
  // (ApplySubscriptions), and a cancel page that did not open
  subscriptionPanel_ = StackPanel();
  subscriptionPanel_.Spacing(8);
  content.Children().Append(subscriptionPanel_);
  pageError_ = TextBlock();
  pageError_.FontSize(12);
  pageError_.TextWrapping(TextWrapping::Wrap);
  pageError_.Foreground(colors::DangerBrush());
  pageError_.Visibility(Visibility::Collapsed);
  content.Children().Append(pageError_);

  // The network's one-tap Bittensor key goes with the account, and URnetwork
  // can't get it back: while its phrase isn't known to be saved, the sheet says
  // so and offers Back up first (the Key screen) in place of going on.
  if (auto jwt = sdk_.ParsedJwt(); jwt && jwt->NetworkId) networkId_ = *jwt->NetworkId;
  if (BittensorKeyNeedsBackup(networkId_)) {
    TextBlock keyWarning;
    keyWarning.Text(Loc("bittensor_key_delete_account_message_2"));
    keyWarning.FontSize(14);
    keyWarning.TextWrapping(TextWrapping::Wrap);
    content.Children().Append(keyWarning);
    dialog_.SecondaryButtonText(Loc("bittensor_key_back_up_first"));
    dialog_.SecondaryButtonClick([weak = weak_from_this()](auto const&, auto const&) {
      if (auto self = weak.lock()) self->backUpFirstChosen_ = true;
    });
  }

  // WHICH network is about to go. Shown as its own line rather than only as a
  // placeholder, because the name is the whole basis of the decision and a
  // placeholder disappears the moment the user starts typing.
  nameText_ = TextBlock();
  nameText_.FontSize(14);
  nameText_.TextWrapping(TextWrapping::Wrap);
  content.Children().Append(nameText_);

  // The typed-name gate. Api::networkDelete takes no arguments and cannot be
  // undone, so this is the only thing between a mis-click and a destroyed
  // network. iOS ships a one-tap destructive confirmation here; this is
  // deliberately stricter, and it spends a string the store already carries.
  confirmBox_ = TextBox();
  confirmBox_.Style(Lookup(L"UrTextInputStyle"));
  confirmBox_.Header(winrt::box_value(Loc("site_app_delete_confirm")));
  confirmBox_.IsEnabled(false);  // until a fresh name lands
  confirmBox_.TextChanged([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->UpdateGate();
  });
  content.Children().Append(confirmBox_);

  errorText_ = TextBlock();
  errorText_.FontSize(12);
  errorText_.TextWrapping(TextWrapping::Wrap);
  errorText_.Foreground(colors::DangerBrush());
  errorText_.Visibility(Visibility::Collapsed);
  content.Children().Append(errorText_);

  dialog_.Content(content);
  dialog_.PrimaryButtonClick(
      [weak = weak_from_this()](auto const&, ContentDialogButtonClickEventArgs const& args) {
        args.Cancel(true);
        if (auto self = weak.lock()) self->Submit();
      });
}

void DeleteAccountSheet::Submit(bool anyway) {
  if (deleting_ || checking_ || !signIns_ || !sdk_.IsLoggedIn()) return;
  const std::string typed = Trim(Narrow(confirmBox_.Text().c_str()));
  if (networkName_.empty() || typed != networkName_) return;  // belt and braces
  deleting_ = true;
  UpdateGate();
  errorText_.Visibility(Visibility::Collapsed);
  signIns_->End(anyway, [weak = weak_from_this()](bool mayDelete) {
    auto self = weak.lock();
    if (!self) return;
    if (mayDelete) return self->Delete();
    // the list says what stands, and waits for the person
    self->deleting_ = false;
    self->UpdateGate();
  });
}

void DeleteAccountSheet::Delete() {
  // The deletion takes whoever is signed in. Another network's name was never typed here, so
  // the question closes where that changed while the sign-ins ended.
  const auto jwt = sdk_.ParsedJwt();
  if (!sdk_.IsLoggedIn() || (jwt && jwt->NetworkId ? *jwt->NetworkId : std::string()) != networkId_) {
    dialog_.Hide();
    return;
  }
  auto queue = dialog_.DispatcherQueue();
  auto weak = weak_from_this();
  sdk_.api().networkDelete([queue, weak](
                               std::optional<urnet::NetworkDeleteResult> result,
                               std::optional<std::string> err) {
    // A refused deletion is a result with an error (HTTP 200): the account
    // still exists, so only a result with no error signs out.
    const bool serverError = result && result->error.has_value();
    // the sdk's kind of the outcome: a failed call shows the generic line
    // alone, never the call's own error
    static_assert(account::kDeleteAccountErrorKindRefused ==
                  urnet::DeleteAccountErrorKindRefused);
    const auto outcome = account::DecideDeleteAccount(
        urnet::deleteAccountErrorKindFor(err.value_or(std::string()), result.has_value(),
                                         serverError),
        serverError ? result->error->message : std::string());
    const bool ok = outcome.deleted;
    const std::string detail = outcome.detail;
    queue.TryEnqueue([weak, ok, detail] {
      auto self = weak.lock();
      if (ok) {
        // What this computer kept of the account goes now, and then the app signs out: the
        // shared host heard the same answer (Sidecar/Host/SidecarHost.h), whether or not
        // this sheet still stands.
        if (self) self->dialog_.Hide();
        return;
      }
      if (!self) return;
      self->deleting_ = false;
      // Still signed in: the sheet stays open with the primary enabled for a retry.
      self->UpdateGate();
      self->errorText_.Text(H(account::DeleteAccountErrorText(
          winrt::to_string(Loc("error_deleting_account")), detail)));
      self->errorText_.Visibility(Visibility::Visible);
    });
  });
}

// ---- ReleaseNotesSheet -----------------------------------------------------

namespace {

// The running exe's folder, which holds Assets; empty when it cannot be read.
// CryptoPayViews.cpp's ExeDir, for the same reason: the app is unpackaged, so
// what App.vcxproj copies to $(OutDir)Assets sits beside the exe and there is
// no package install folder to ask for it.
std::filesystem::path ExeDir() {
  std::wstring path(MAX_PATH, L'\0');
  for (;;) {
    const DWORD n = ::GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (n == 0) return {};
    if (n < path.size()) {
      path.resize(n);
      return std::filesystem::path(std::move(path)).parent_path();
    }
    if (path.size() >= 0x8000) return {};  // beyond the NT path limit: give up
    path.resize(path.size() * 2);
  }
}

// The note's day in the reader's medium date format ("Nov 19, 2026": the
// abbreviated month, DateTimeFormatter's nearest to a medium style), or as the
// file spells it when it is not a day the formatter can write. A calendar day,
// not an instant: midnight UTC of the day, formatted in UTC, so no time zone
// moves it to the day before or after.
std::wstring NoteDate(std::string const& date) {
  const auto day = releasenotes::ParseDay(date);
  if (!day) return Widen(date);
  try {
    winrt::Windows::Globalization::DateTimeFormatting::DateTimeFormatter formatter(
        L"month.abbreviated day year");
    const std::chrono::sys_seconds midnight{
        std::chrono::seconds{releasenotes::EpochDays(*day) * 86'400}};
    return std::wstring{formatter.Format(winrt::clock::from_sys(midnight), L"UTC")};
  } catch (...) {
    return Widen(date);
  }
}

// A line of the note's own text, which is data from the store's note rather
// than a key: 14pt, wrapping.
TextBlock NoteLine(std::string const& text) {
  TextBlock line;
  line.Text(H(text));
  line.FontSize(14);
  line.TextWrapping(TextWrapping::Wrap);
  return line;
}

}  // namespace

releasenotes::Note const* ReleaseNotesSheet::Bundled() {
  // Read on first use, the About pane's first build: a small file on a local
  // disk, read on the UI thread as CryptoPayViews reads the coin marks. The UI
  // language is fixed for the process (PrimaryLanguage), so one read serves
  // every row and every opening after it.
  static const std::optional<releasenotes::Note> note = []() -> std::optional<releasenotes::Note> {
    try {
      const std::filesystem::path dir = ExeDir();
      if (dir.empty()) return std::nullopt;
      std::ifstream in(dir / L"Assets" / L"ReleaseNotes.json", std::ios::binary);
      if (!in) {
        LogWarn("settings: the bundled release note is missing");
        return std::nullopt;
      }
      std::ostringstream body;
      body << in.rdbuf();
      auto parsed = releasenotes::Parse(body.str(), PrimaryLanguage());
      if (!parsed) LogWarn("settings: the bundled release note is not the note's shape");
      return parsed;
    } catch (const std::exception& e) {
      LogWarn("settings: reading the bundled release note failed: {}", e.what());
    } catch (...) {
      LogWarn("settings: reading the bundled release note failed");
    }
    return std::nullopt;
  }();
  return note ? &*note : nullptr;
}

std::shared_ptr<ReleaseNotesSheet> ReleaseNotesSheet::Create(XamlRoot const& root,
                                                             releasenotes::Note const& note,
                                                             std::string const& version) {
  auto sheet = std::shared_ptr<ReleaseNotesSheet>(new ReleaseNotesSheet());
  sheet->Build(root, note, version);
  return sheet;
}

void ReleaseNotesSheet::Build(XamlRoot const& root, releasenotes::Note const& note,
                              std::string const& version) {
  dialog_ = MakeSheet(root, Loc("release_notes"));
  dialog_.DefaultButton(ContentDialogButton::Close);

  StackPanel content;
  content.MinWidth(sheetfit::Width(root, 420));
  content.Spacing(12);
  // The note reads in its own language's direction, whatever the UI's: the
  // English fallback left to right in an Arabic or Hebrew UI. The sheet's
  // title and its Close button are the UI's.
  content.FlowDirection(releasenotes::IsRightToLeft(note.locale) ? FlowDirection::RightToLeft
                                                                  : FlowDirection::LeftToRight);

  TextBlock title = NoteLine(note.title);
  title.FontSize(20);
  Automation::AutomationProperties::SetHeadingLevel(
      title, Automation::Peers::AutomationHeadingLevel::Level2);
  content.Children().Append(title);

  // The running build's version, exactly as the App version row that opened
  // the sheet shows it, with the note's date (MetaLine; owner 2026-11-19). The
  // note's own version is not shown.
  const std::wstring day = note.date.empty() ? std::wstring() : NoteDate(note.date);
  const std::wstring meta = releasenotes::MetaLine(Widen(version), day);
  if (!meta.empty()) Supporting(content, hstring{meta});

  if (!note.intro.empty()) content.Children().Append(NoteLine(note.intro));

  for (auto const& section : note.sections) {
    StackPanel group;
    group.Spacing(8);
    if (!section.heading.empty()) {
      TextBlock heading = NoteLine(section.heading);
      Automation::AutomationProperties::SetHeadingLevel(
          heading, Automation::Peers::AutomationHeadingLevel::Level3);
      group.Children().Append(heading);
    }
    for (auto const& item : section.items) {
      Grid row;
      row.ColumnSpacing(8);
      ColumnDefinition mark, words;
      mark.Width(GridLength{0, GridUnitType::Auto});
      words.Width(GridLength{1, GridUnitType::Star});
      row.ColumnDefinitions().Append(mark);
      row.ColumnDefinitions().Append(words);
      TextBlock dot;
      dot.Text(L"\u2022");
      dot.FontSize(14);
      // the list's shape, not a word for a screen reader to say before each item
      Automation::AutomationProperties::SetAccessibilityView(
          dot, Automation::Peers::AccessibilityView::Raw);
      row.Children().Append(dot);
      TextBlock line = NoteLine(item);
      Grid::SetColumn(line, 1);
      row.Children().Append(line);
      group.Children().Append(row);
    }
    content.Children().Append(group);
  }

  // A note can outgrow the window, and a ContentDialog clips its content rather
  // than scrolling it (SheetFit.h): the body scrolls within a clamped height.
  ScrollViewer scroll;
  scroll.MaxHeight(sheetfit::Height(root, 520));
  scroll.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
  scroll.Content(content);
  dialog_.Content(scroll);
}

}  // namespace urnw
