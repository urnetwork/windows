// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "HotspotProxySheet.h"

#include <chrono>
#include <string>
#include <string_view>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>

#include "Localization.h"
#include "Log.h"
#include "SettingsSheets.h"  // the row kit: MakeSheet / Row / ValueActionRow / Supporting / Lookup
#include "SheetFit.h"
#include "UrComponents.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace urnw::rows;

// NOTE on captures, as in VlessSheet.cpp: control handlers capture the sheet
// weakly and never the control they are registered on. Nothing here leaves the
// UI thread: the writes go to SdkHost, which returns at once.

namespace urnw {
namespace {

namespace automation = winrt::Microsoft::UI::Xaml::Automation;
namespace datatransfer = winrt::Windows::ApplicationModel::DataTransfer;
namespace peers = winrt::Microsoft::UI::Xaml::Automation::Peers;

// how long the sheet says Copied after a copy
constexpr std::chrono::milliseconds kCopiedFor{2000};

hstring H(std::string const& s) { return winrt::to_hstring(s); }
hstring Loc(std::string_view key) { return hstring{Localized(key)}; }

Visibility Shown(bool shown) { return shown ? Visibility::Visible : Visibility::Collapsed; }

// A live region is announced only when its peer raises LiveRegionChanged, and
// a peer exists only while assistive technology is asking (CryptoPayViews.cpp).
void Announce(FrameworkElement const& element) {
  if (auto peer = peers::FrameworkElementAutomationPeer::FromElement(element)) {
    peer.RaiseAutomationEvent(peers::AutomationEvents::LiveRegionChanged);
  }
}

}  // namespace

std::shared_ptr<HotspotProxySheet> HotspotProxySheet::Create(
    XamlRoot const& root, SdkHost& sdk, std::optional<urnet::HotspotProxyStatus> const& status) {
  auto sheet = std::shared_ptr<HotspotProxySheet>(new HotspotProxySheet(sdk));
  sheet->Build(root);
  sheet->Apply(status);
  return sheet;
}

void HotspotProxySheet::Build(XamlRoot const& root) {
  dialog_ = MakeSheet(root, Loc("hotspot_proxy"));

  StackPanel form;
  form.Spacing(12);
  // room for the scroll bar beside the rows
  form.Padding(ThicknessHelper::FromLengths(0, 0, 12, 0));

  shareToggle_ = ToggleSwitch();
  shareToggle_.Style(Lookup(L"UrSwitchToggleStyle"));
  Row(form, Loc("hotspot_proxy_share"), hstring{}, shareToggle_);
  shareToggle_.Toggled([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->OnToggled();
  });
  Supporting(form, Loc("hotspot_proxy_description_computer"));

  lineText_ = TextBlock();
  lineText_.FontSize(14);
  lineText_.TextWrapping(TextWrapping::Wrap);
  automation::AutomationProperties::SetLiveSetting(lineText_, peers::AutomationLiveSetting::Polite);
  form.Children().Append(lineText_);

  detailsPanel_ = StackPanel();
  detailsPanel_.Spacing(12);

  endpointsPanel_ = StackPanel();
  endpointsPanel_.Spacing(12);
  detailsPanel_.Children().Append(endpointsPanel_);

  // The credentials a shared device signs in with, read at the copy from the
  // view the sheet shows.
  credentialsPanel_ = StackPanel();
  credentialsPanel_.Spacing(12);
  Button usernameCopy{nullptr};
  usernameText_ =
      ValueActionRow(credentialsPanel_, Loc("hotspot_proxy_username"), Loc("copy"), usernameCopy);
  usernameCopy.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->Copy(self->view_.username);
  });
  Button passwordCopy{nullptr};
  passwordText_ = ValueActionRow(credentialsPanel_, Loc("password_label"), Loc("copy"), passwordCopy);
  passwordCopy.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->Copy(self->view_.password);
  });
  detailsPanel_.Children().Append(credentialsPanel_);

  // Every address as proxy urls with the credentials, for a device whose tools
  // take a url; shown only while the proxy listens.
  copyDetailsButton_ = Button();
  copyDetailsButton_.Content(winrt::box_value(Loc("hotspot_proxy_copy_details")));
  copyDetailsButton_.HorizontalAlignment(HorizontalAlignment::Stretch);
  copyDetailsButton_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->Copy(self->view_.connectionDetails);
  });
  detailsPanel_.Children().Append(copyDetailsButton_);

  newPasswordButton_ = Button();
  newPasswordButton_.Content(winrt::box_value(Loc("hotspot_proxy_new_password")));
  newPasswordButton_.HorizontalAlignment(HorizontalAlignment::Stretch);
  newPasswordButton_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->OnNewPassword();
  });
  detailsPanel_.Children().Append(newPasswordButton_);
  Supporting(detailsPanel_, Loc("hotspot_proxy_new_password_note"));
  form.Children().Append(detailsPanel_);

  ScrollViewer scroll;
  scroll.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
  scroll.HorizontalScrollBarVisibility(ScrollBarVisibility::Disabled);
  // the title and the command bar, and the Copied line under the rows
  scroll.MaxHeight(sheetfit::Height(root, 460, 96 + 32));
  scroll.Content(form);

  copiedText_ = TextBlock();
  copiedText_.FontSize(12);
  copiedText_.Visibility(Visibility::Collapsed);
  automation::AutomationProperties::SetLiveSetting(copiedText_, peers::AutomationLiveSetting::Polite);

  StackPanel content;
  content.MinWidth(sheetfit::Width(root, 420));
  content.Spacing(12);
  content.Children().Append(scroll);
  content.Children().Append(copiedText_);
  dialog_.Content(content);

  copiedTimer_ = dialog_.DispatcherQueue().CreateTimer();
  copiedTimer_.Interval(kCopiedFor);
  copiedTimer_.IsRepeating(false);
  copiedTimer_.Tick([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->ShowCopied(false);
  });
  // closed by any route: the timer stops with the sheet
  dialog_.Closed([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->copiedTimer_.Stop();
  });
}

void HotspotProxySheet::Apply(std::optional<urnet::HotspotProxyStatus> const& status) {
  const hotspotproxy::Line previousLine = view_.line;
  view_ = hotspotproxy::ViewFor(status);

  // Writing IsOn raises Toggled; only the owner's own change is a write.
  applying_ = true;
  shareToggle_.IsOn(view_.switchOn);
  applying_ = false;
  shareToggle_.IsEnabled(view_.switchEnabled);

  const std::string_view lineKey = hotspotproxy::LineKey(view_.line);
  kit::ApplySupportingText(lineText_, lineKey.empty() ? hstring{} : Loc(lineKey),
                           hotspotproxy::LineIsError(view_.line) ? kit::ValidationState::Invalid
                                                                 : kit::ValidationState::NotChecked);
  lineText_.Visibility(Shown(!lineKey.empty()));
  if (view_.line != previousLine && !lineKey.empty()) Announce(lineText_);

  detailsPanel_.Visibility(Shown(view_.detailsShown));
  // A status changes the addresses rarely, so their rows are built again.
  endpointsPanel_.Children().Clear();
  for (hotspotproxy::Endpoint const& endpoint : view_.endpoints) {
    AddAddressRow(Loc("hotspot_proxy_http"), endpoint.http);
    AddAddressRow(Loc("hotspot_proxy_socks"), endpoint.socks);
  }
  endpointsPanel_.Visibility(Shown(!view_.endpoints.empty()));
  credentialsPanel_.Visibility(Shown(view_.credentialsShown));
  usernameText_.Text(H(view_.username));
  passwordText_.Text(H(view_.password));
  copyDetailsButton_.Visibility(Shown(view_.copyDetailsShown));
  newPasswordButton_.IsEnabled(view_.newPasswordEnabled);
}

void HotspotProxySheet::AddAddressRow(hstring const& label, std::string const& address) {
  Button copyButton{nullptr};
  TextBlock value = ValueActionRow(endpointsPanel_, label, Loc("copy"), copyButton);
  value.Text(H(address));
  // the whole address where a narrow sheet trims it
  ToolTipService::SetToolTip(value, winrt::box_value(H(address)));
  copyButton.Click([weak = weak_from_this(), address](auto const&, auto const&) {
    if (auto self = weak.lock()) self->Copy(address);
  });
}

void HotspotProxySheet::OnToggled() {
  if (applying_) return;
  // Until the status the write brings back arrives, the switch shows the
  // owner's choice.
  sdk_.SetHotspotProxyEnabled(shareToggle_.IsOn());
}

void HotspotProxySheet::OnNewPassword() {
  if (!view_.newPasswordEnabled) return;
  // The new credentials come back as the next status, and the devices signed
  // in with the old ones are disconnected (the note under the button).
  sdk_.RegenerateHotspotProxyCredentials();
}

void HotspotProxySheet::Copy(std::string const& text) {
  if (text.empty()) return;
  try {
    datatransfer::DataPackage package;
    package.SetText(H(text));
    // Out of Clipboard History (Win+V, readable by anything that asks) and off
    // the cloud clipboard, as the seedphrase's and an API key's copies are: the
    // password and the connection details are the proxy's credentials. Both
    // flags are off by default; plain Clipboard::SetContent opts into both.
    datatransfer::ClipboardContentOptions options;
    options.IsAllowedInHistory(false);
    options.IsRoamable(false);
    if (!datatransfer::Clipboard::SetContentWithOptions(package, options)) {
      // not the fallback to the plain call: that is the leak this avoids
      LogError("hotspot proxy sheet: the clipboard refused a history-excluded copy");
      return;
    }
  } catch (winrt::hresult_error const&) {
    LogWarn("hotspot proxy sheet: the clipboard could not be written");
    return;
  }
  ShowCopied(true);
}

void HotspotProxySheet::ShowCopied(bool copied) {
  kit::ApplySupportingText(copiedText_, copied ? Loc("copied") : hstring{},
                           kit::ValidationState::Valid);
  copiedText_.Visibility(Shown(copied));
  copiedTimer_.Stop();
  if (!copied) return;
  copiedTimer_.Start();
  Announce(copiedText_);
}

}  // namespace urnw
