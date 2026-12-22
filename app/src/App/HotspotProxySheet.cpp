// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "HotspotProxySheet.h"

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.System.h>

#include "Localization.h"
#include "Log.h"
#include "SettingsSheets.h"  // the row kit: MakeSheet / Row / ValueActionRow / ValueRow / Supporting / Lookup
#include "SheetFit.h"
#include "StatsFormat.h"  // FormatByteCountCompact, FormatByteRate, FormatLocalCount
#include "Strings.h"
#include "UrColors.h"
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
namespace media = winrt::Microsoft::UI::Xaml::Media;
namespace peers = winrt::Microsoft::UI::Xaml::Automation::Peers;

// how long the sheet says Copied after a copy
constexpr std::chrono::milliseconds kCopiedFor{2000};
// How often the rows' connected times are written again while the sheet shows:
// a row counts seconds through its first minute, and a device that moves no
// data brings no snapshot to write them.
constexpr std::chrono::milliseconds kDurationTick{5000};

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

// A device's name, host name or address as the sheet draws it: external text,
// since a device names itself to the hotspot, filtered as the window filters a
// network's name. The name field keeps the owner's label as typed.
std::string Display(std::string const& text) { return kit::SanitizeExternalDisplayText(text); }

int64_t NowUnixMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

TextBlock MakeText(hstring const& text, double fontSize, media::Brush const& brush) {
  TextBlock line;
  line.Text(text);
  line.FontSize(fontSize);
  if (brush) line.Foreground(brush);
  line.TextWrapping(TextWrapping::Wrap);
  return line;
}

// "↑ 1.2 KiB ↓ 34 KiB": up from the device, down to it
std::wstring UpDown(std::string const& up, std::string const& down) {
  return L"↑ " + Widen(up) + L" ↓ " + Widen(down);
}

// How long a device has been connected, in the store's compact words; empty
// with no join time.
std::wstring ConnectedText(int64_t firstSeenMillis, int64_t nowMillis) {
  const hotspotproxy::Duration duration = hotspotproxy::ConnectedFor(firstSeenMillis, nowMillis);
  const std::string_view durationKey = hotspotproxy::DurationKey(duration.unit);
  switch (duration.unit) {
    case hotspotproxy::DurationUnit::None:
      return {};
    case hotspotproxy::DurationUnit::Seconds:
      return Format(durationKey, duration.seconds);
    case hotspotproxy::DurationUnit::Minutes:
      return Format(durationKey, duration.minutes);
    case hotspotproxy::DurationUnit::Hours:
      return Format(durationKey, duration.hours, duration.minutes);
  }
  return {};
}

// Under a device's name: its address, how long it has been connected, and what
// it moved since.
std::wstring DetailText(hotspotproxy::DeviceRow const& row, int64_t nowMillis) {
  std::wstring text = Widen(row.address);
  const std::wstring connected = ConnectedText(row.firstSeenMillis, nowMillis);
  if (!connected.empty()) text += L" · " + connected;
  text += L" · " + UpDown(FormatByteCountCompact(row.bytesUp), FormatByteCountCompact(row.bytesDown));
  return text;
}

// On the right of a device's row while it moves data: its rate.
std::wstring RateText(hotspotproxy::DeviceRow const& row) {
  if (!row.rateShown) return {};
  return UpDown(FormatByteRate(row.rateUp), FormatByteRate(row.rateDown));
}

}  // namespace

std::shared_ptr<HotspotProxySheet> HotspotProxySheet::Create(XamlRoot const& root, SdkHost& sdk) {
  auto sheet = std::shared_ptr<HotspotProxySheet>(new HotspotProxySheet(sdk));
  sheet->Build(root);
  // waiting for the first snapshot: the switch disabled, nothing under the
  // description
  sheet->Render();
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

  BuildDevices(form);

  listScroll_ = ScrollViewer();
  listScroll_.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
  listScroll_.HorizontalScrollBarVisibility(ScrollBarVisibility::Disabled);
  // the title and the command bar, and the Copied line under the rows
  listScroll_.MaxHeight(sheetfit::Height(root, 560, 96 + 32));
  listScroll_.Content(form);

  copiedText_ = TextBlock();
  copiedText_.FontSize(12);
  copiedText_.Visibility(Visibility::Collapsed);
  automation::AutomationProperties::SetLiveSetting(copiedText_, peers::AutomationLiveSetting::Polite);

  StackPanel content;
  content.MinWidth(sheetfit::Width(root, 420));
  content.Spacing(12);
  content.Children().Append(listScroll_);
  BuildDevicePage(content);
  BuildConfirmPage(content);
  content.Children().Append(copiedText_);
  dialog_.Content(content);

  copiedTimer_ = dialog_.DispatcherQueue().CreateTimer();
  copiedTimer_.Interval(kCopiedFor);
  copiedTimer_.IsRepeating(false);
  copiedTimer_.Tick([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->ShowCopied(false);
  });
  durationTimer_ = dialog_.DispatcherQueue().CreateTimer();
  durationTimer_.Interval(kDurationTick);
  durationTimer_.IsRepeating(true);
  durationTimer_.Tick([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock(); self && self->devices_.shown) {
      self->RenderDeviceRows();
      // Windows' answer again: the controller decides the warning, and its
      // change comes back as the next snapshot
      self->sdk_.ReportHotspotProxyNotificationsAllowed();
    }
  });
  durationTimer_.Start();
  // closed by any route: the timers stop with the sheet
  dialog_.Closed([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) {
      self->copiedTimer_.Stop();
      self->durationTimer_.Stop();
    }
  });
}

void HotspotProxySheet::BuildDevices(StackPanel const& form) {
  devicesPanel_ = StackPanel();
  devicesPanel_.Spacing(12);

  // Connected devices, with their count on the right
  countText_ = TextBlock();
  countText_.FontSize(14);
  countText_.Foreground(colors::MutedBrush());
  Row(devicesPanel_, Loc("hotspot_proxy_connected_devices"), hstring{}, countText_);
  deviceRowsPanel_ = StackPanel();
  deviceRowsPanel_.Spacing(4);
  devicesPanel_.Children().Append(deviceRowsPanel_);
  emptyText_ = MakeText(Loc("hotspot_proxy_no_devices"), 14, colors::MutedBrush());
  devicesPanel_.Children().Append(emptyText_);

  // the session's total, the devices that left included
  usageText_ = ValueRow(devicesPanel_, Loc("hotspot_proxy_data_usage"));

  blockedPanel_ = StackPanel();
  blockedPanel_.Spacing(8);
  TextBlock blockedHeading = MakeText(Loc("hotspot_proxy_blocked_devices"), 14, colors::TextBrush());
  blockedHeading.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
  automation::AutomationProperties::SetHeadingLevel(blockedHeading, peers::AutomationHeadingLevel::Level2);
  blockedPanel_.Children().Append(blockedHeading);
  blockedRowsPanel_ = StackPanel();
  blockedRowsPanel_.Spacing(4);
  blockedPanel_.Children().Append(blockedRowsPanel_);
  // a block is on the address: one the hotspot gives another is not blocked
  Supporting(blockedPanel_, Loc("hotspot_proxy_blocked_note"));
  devicesPanel_.Children().Append(blockedPanel_);

  notifyToggle_ = ToggleSwitch();
  notifyToggle_.Style(Lookup(L"UrSwitchToggleStyle"));
  Row(devicesPanel_, Loc("hotspot_proxy_notify_on_join"), hstring{}, notifyToggle_);
  notifyToggle_.Toggled([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->OnNotifyToggled();
  });
  Supporting(devicesPanel_, Loc("hotspot_proxy_notify_on_join_help"));
  // Windows blocks the app's notifications: the joins will not show, and the
  // way to its settings, where the owner turns them back on
  notificationsBlockedText_ =
      MakeText(Loc("hotspot_proxy_notifications_blocked"), 12, colors::MutedBrush());
  notificationsBlockedText_.Visibility(Visibility::Collapsed);
  automation::AutomationProperties::SetLiveSetting(notificationsBlockedText_,
                                                   peers::AutomationLiveSetting::Polite);
  devicesPanel_.Children().Append(notificationsBlockedText_);
  notificationSettingsButton_ = Button();
  notificationSettingsButton_.Content(winrt::box_value(Loc("hotspot_proxy_open_notification_settings")));
  notificationSettingsButton_.Visibility(Visibility::Collapsed);
  notificationSettingsButton_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->OnNotificationSettings();
  });
  devicesPanel_.Children().Append(notificationSettingsButton_);

  form.Children().Append(devicesPanel_);
}

void HotspotProxySheet::BuildDevicePage(StackPanel const& content) {
  devicePage_ = StackPanel();
  devicePage_.Spacing(12);
  devicePage_.Visibility(Visibility::Collapsed);
  pageName_ = MakeText(hstring{}, 16, colors::TextBrush());
  automation::AutomationProperties::SetHeadingLevel(pageName_, peers::AutomationHeadingLevel::Level2);
  devicePage_.Children().Append(pageName_);
  pageAddress_ = MakeText(hstring{}, 13, colors::MutedBrush());
  devicePage_.Children().Append(pageAddress_);
  pageHostName_ = MakeText(hstring{}, 13, colors::MutedBrush());
  devicePage_.Children().Append(pageHostName_);

  // the owner's name for the device; empty returns to its host name or address
  nameBox_ = TextBox();
  automation::AutomationProperties::SetName(nameBox_, Loc("hotspot_proxy_rename_device"));
  nameBox_.KeyDown([weak = weak_from_this()](auto const&, Input::KeyRoutedEventArgs const& args) {
    if (args.Key() != winrt::Windows::System::VirtualKey::Enter) return;
    args.Handled(true);
    if (auto self = weak.lock()) self->OnRename();
  });
  devicePage_.Children().Append(nameBox_);

  StackPanel answers;
  answers.Orientation(Orientation::Horizontal);
  answers.Spacing(8);
  Button rename;
  rename.Content(winrt::box_value(Loc("hotspot_proxy_rename_device")));
  // the page's answer: WinUI's accent button, where the theme has it
  if (auto accent = Application::Current().Resources().TryLookup(winrt::box_value(L"AccentButtonStyle"))
                        .try_as<Style>()) {
    rename.Style(accent);
  }
  rename.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->OnRename();
  });
  answers.Children().Append(rename);
  Button disconnect;
  disconnect.Content(winrt::box_value(Loc("hotspot_proxy_disconnect")));
  disconnect.Foreground(colors::DangerBrush());
  disconnect.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->OnAskDisconnect();
  });
  answers.Children().Append(disconnect);
  Button cancel;
  cancel.Content(winrt::box_value(Loc("cancel")));
  cancel.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->OnBack();
  });
  answers.Children().Append(cancel);
  devicePage_.Children().Append(answers);
  content.Children().Append(devicePage_);
}

void HotspotProxySheet::BuildConfirmPage(StackPanel const& content) {
  confirmPage_ = StackPanel();
  confirmPage_.Spacing(12);
  confirmPage_.Visibility(Visibility::Collapsed);
  confirmText_ = MakeText(hstring{}, 14, colors::TextBrush());
  automation::AutomationProperties::SetLiveSetting(confirmText_, peers::AutomationLiveSetting::Assertive);
  confirmPage_.Children().Append(confirmText_);
  StackPanel answers;
  answers.Orientation(Orientation::Horizontal);
  answers.Spacing(8);
  Button disconnect;
  disconnect.Content(winrt::box_value(Loc("hotspot_proxy_disconnect")));
  disconnect.Foreground(colors::DangerBrush());
  disconnect.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->OnConfirmDisconnect();
  });
  answers.Children().Append(disconnect);
  confirmCancel_ = Button();
  confirmCancel_.Content(winrt::box_value(Loc("cancel")));
  confirmCancel_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->OnBack();
  });
  answers.Children().Append(confirmCancel_);
  confirmPage_.Children().Append(answers);
  content.Children().Append(confirmPage_);
}

void HotspotProxySheet::Apply(std::optional<SdkHost::ProxyDevicesSnapshot> const& snapshot) {
  const hotspotproxy::Line previousLine = view_.line;
  // A join notification's link opened the sheet on a device: that device
  // first and marked. The focus is the controller's, which keeps it for the
  // showing that showed it and clears it itself (sdk ProxyViewController), so
  // the sheet draws the snapshot's; only a NEW focus brings the list back from
  // a device's pages.
  const std::string focusDeviceId = snapshot ? snapshot->focusDeviceId : std::string();
  if (!focusDeviceId.empty() && focusDeviceId != focusDeviceId_) flow_ = hotspotproxy::Flow{};
  focusDeviceId_ = focusDeviceId;
  if (snapshot) {
    view_ = hotspotproxy::ViewFor(std::optional<urnet::HotspotProxyStatus>(snapshot->status));
    devices_ = hotspotproxy::DevicesFor(snapshot->status, snapshot->devices, focusDeviceId_,
                                        snapshot->notificationsBlocked);
  } else {
    view_ = hotspotproxy::ViewFor<urnet::HotspotProxyStatus>(std::nullopt);
    devices_ = hotspotproxy::Devices{};
  }
  // a page whose device left, or that can no longer act, closes
  flow_ = hotspotproxy::Follow(flow_, devices_);
  Render();
  if (view_.line != previousLine && !hotspotproxy::LineKey(view_.line).empty()) Announce(lineText_);
}

void HotspotProxySheet::Render() {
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

  detailsPanel_.Visibility(Shown(view_.detailsShown));
  // the addresses change rarely: their rows are built again only then, so a
  // usage push leaves their Copy buttons and the focus alone
  std::vector<std::pair<std::string, std::string>> endpoints;
  for (hotspotproxy::Endpoint const& endpoint : view_.endpoints) {
    endpoints.emplace_back(endpoint.http, endpoint.socks);
  }
  if (endpoints != drawnEndpoints_) {
    drawnEndpoints_ = endpoints;
    endpointsPanel_.Children().Clear();
    for (hotspotproxy::Endpoint const& endpoint : view_.endpoints) {
      AddAddressRow(Loc("hotspot_proxy_http"), endpoint.http);
      AddAddressRow(Loc("hotspot_proxy_socks"), endpoint.socks);
    }
  }
  endpointsPanel_.Visibility(Shown(!view_.endpoints.empty()));
  credentialsPanel_.Visibility(Shown(view_.credentialsShown));
  usernameText_.Text(H(view_.username));
  passwordText_.Text(H(view_.password));
  copyDetailsButton_.Visibility(Shown(view_.copyDetailsShown));
  newPasswordButton_.IsEnabled(view_.newPasswordEnabled);

  RenderDevices();
  RenderPages();
}

void HotspotProxySheet::RenderDevices() {
  devicesPanel_.Visibility(Shown(devices_.shown));
  hotspotproxy::Count const& count = devices_.count;
  countText_.Text(count.full ? hstring{Format("hotspot_proxy_device_count_full", count.count, count.max)}
                             : H(FormatLocalCount(count.count)));
  RenderDeviceRows();
  emptyText_.Visibility(Shown(devices_.emptyShown));
  usageText_.Text(hstring{UpDown(FormatByteCountCompact(devices_.totalBytesUp),
                                 FormatByteCountCompact(devices_.totalBytesDown))});
  blockedPanel_.Visibility(Shown(devices_.blockedShown));
  RenderBlockedRows();
  applying_ = true;
  notifyToggle_.IsOn(devices_.notifyOn);
  applying_ = false;
  notifyToggle_.IsEnabled(devices_.notifyEnabled);
  RenderNotificationsBlocked();
}

void HotspotProxySheet::RenderNotificationsBlocked() {
  // the controller's warning (GetNotificationsBlocked), from Windows' answer
  // SdkHost reports to it
  const bool shown = devices_.notificationsBlockedShown;
  const Visibility visibility = Shown(shown);
  if (notificationsBlockedText_.Visibility() == visibility) return;
  notificationsBlockedText_.Visibility(visibility);
  notificationSettingsButton_.Visibility(visibility);
  if (shown) Announce(notificationsBlockedText_);
}

void HotspotProxySheet::RenderDeviceRows() {
  const std::vector<hotspotproxy::DeviceRow>& rows = devices_.connected;
  bool same = rows.size() == drawnRows_.size();
  for (std::size_t i = 0; same && i < rows.size(); ++i) same = rows[i].deviceId == drawnRows_[i].deviceId;
  if (!same) {
    deviceRowsPanel_.Children().Clear();
    drawnRows_.clear();
    for (hotspotproxy::DeviceRow const& row : rows) {
      DrawnRow drawn;
      drawn.deviceId = row.deviceId;
      drawn.button = Button();
      drawn.button.HorizontalAlignment(HorizontalAlignment::Stretch);
      drawn.button.HorizontalContentAlignment(HorizontalAlignment::Stretch);
      drawn.button.Padding(ThicknessHelper::FromLengths(12, 8, 12, 8));
      Grid grid;
      ColumnDefinition grow;
      grow.Width(GridLength{1, GridUnitType::Star});
      ColumnDefinition fit;
      fit.Width(GridLengthHelper::Auto());
      grid.ColumnDefinitions().Append(grow);
      grid.ColumnDefinitions().Append(fit);
      grid.ColumnSpacing(12);
      StackPanel lines;
      lines.Spacing(2);
      drawn.name = MakeText(hstring{}, 14, colors::TextBrush());
      drawn.name.TextWrapping(TextWrapping::NoWrap);
      drawn.name.TextTrimming(TextTrimming::CharacterEllipsis);
      lines.Children().Append(drawn.name);
      drawn.detail = MakeText(hstring{}, 12, colors::MutedBrush());
      lines.Children().Append(drawn.detail);
      Grid::SetColumn(lines, 0);
      grid.Children().Append(lines);
      drawn.rate = MakeText(hstring{}, 12, colors::MutedBrush());
      drawn.rate.TextWrapping(TextWrapping::NoWrap);
      drawn.rate.VerticalAlignment(VerticalAlignment::Center);
      Grid::SetColumn(drawn.rate, 1);
      grid.Children().Append(drawn.rate);
      drawn.button.Content(grid);
      drawn.button.Click([weak = weak_from_this(), deviceId = row.deviceId](auto const&, auto const&) {
        if (auto self = weak.lock()) self->OnOpenDevice(deviceId);
      });
      deviceRowsPanel_.Children().Append(drawn.button);
      drawnRows_.push_back(std::move(drawn));
    }
  }
  for (std::size_t i = 0; i < rows.size(); ++i) WriteDeviceRow(i);
}

void HotspotProxySheet::WriteDeviceRow(std::size_t index) {
  hotspotproxy::DeviceRow const& row = devices_.connected[index];
  DrawnRow& drawn = drawnRows_[index];
  const hstring name = H(Display(row.name));
  const std::wstring detail = DetailText(row, NowUnixMillis());
  const std::wstring rate = RateText(row);
  drawn.name.Text(name);
  drawn.detail.Text(detail);
  drawn.rate.Text(rate);
  drawn.rate.Visibility(Shown(row.rateShown));
  // the page opens only while the proxy can act on it
  drawn.button.IsEnabled(devices_.actionsEnabled);
  // the device a join notification's link opened the sheet on: marked with
  // the accent border; the others keep the button's own
  if (row.focused) {
    drawn.button.BorderBrush(colors::AccentBrush());
    drawn.button.BorderThickness(ThicknessHelper::FromUniformLength(2));
  } else {
    drawn.button.ClearValue(Control::BorderBrushProperty());
    drawn.button.ClearValue(Control::BorderThicknessProperty());
  }
  // Named by what does not move: a usage push once a second would have a
  // screen reader read a focused row again each time. The usage is the row's
  // own text, read inside it.
  automation::AutomationProperties::SetName(drawn.button,
                                            hstring{std::wstring(name) + L", " + Widen(row.address)});
}

void HotspotProxySheet::RenderBlockedRows() {
  if (devices_.blocked == drawnBlocked_ && devices_.actionsEnabled == drawnBlockedEnabled_) return;
  drawnBlocked_ = devices_.blocked;
  drawnBlockedEnabled_ = devices_.actionsEnabled;
  blockedRowsPanel_.Children().Clear();
  for (hotspotproxy::BlockedRow const& row : devices_.blocked) {
    Grid line;
    ColumnDefinition grow;
    grow.Width(GridLength{1, GridUnitType::Star});
    ColumnDefinition fit;
    fit.Width(GridLengthHelper::Auto());
    line.ColumnDefinitions().Append(grow);
    line.ColumnDefinitions().Append(fit);
    line.ColumnSpacing(12);
    line.Padding(ThicknessHelper::FromLengths(0, 4, 0, 4));
    StackPanel lines;
    lines.Spacing(2);
    const hstring name = H(Display(row.name));
    TextBlock nameText = MakeText(name, 14, colors::TextBrush());
    nameText.TextWrapping(TextWrapping::NoWrap);
    nameText.TextTrimming(TextTrimming::CharacterEllipsis);
    lines.Children().Append(nameText);
    lines.Children().Append(MakeText(H(row.address), 12, colors::MutedBrush()));
    Grid::SetColumn(lines, 0);
    line.Children().Append(lines);
    Button allow;
    allow.Content(winrt::box_value(Loc("hotspot_proxy_allow")));
    allow.VerticalAlignment(VerticalAlignment::Center);
    allow.IsEnabled(devices_.actionsEnabled);
    // the verb, then the device it allows
    automation::AutomationProperties::SetName(allow, hstring{std::wstring(Loc("hotspot_proxy_allow")) + L". " + std::wstring(name)});
    allow.Click([weak = weak_from_this(), deviceId = row.deviceId](auto const&, auto const&) {
      if (auto self = weak.lock()) self->OnAllow(deviceId);
    });
    Grid::SetColumn(allow, 1);
    line.Children().Append(allow);
    blockedRowsPanel_.Children().Append(line);
  }
}

void HotspotProxySheet::RenderPages() {
  listScroll_.Visibility(Shown(flow_.page == hotspotproxy::Page::List));
  devicePage_.Visibility(Shown(flow_.page == hotspotproxy::Page::Device));
  confirmPage_.Visibility(Shown(flow_.page == hotspotproxy::Page::Confirm));
  const hotspotproxy::Flow previous = drawnFlow_;
  drawnFlow_ = flow_;
  const hotspotproxy::DeviceRow* row = hotspotproxy::RowOf(devices_, flow_.deviceId);
  if (flow_.page == hotspotproxy::Page::Device && row) {
    // the name as the page opened; the lines follow the device
    pageName_.Text(H(Display(flow_.name)));
    pageAddress_.Text(H(row->address));
    const std::string hostName = hotspotproxy::HostNameLine(*row);
    pageHostName_.Text(H(Display(hostName)));
    pageHostName_.Visibility(Shown(!hostName.empty()));
    nameBox_.PlaceholderText(H(Display(hotspotproxy::NamePlaceholder(*row))));
  }
  if (flow_ == previous) return;
  switch (flow_.page) {
    case hotspotproxy::Page::List:
      break;
    case hotspotproxy::Page::Device:
      // opened from the list, the field starts with the label; back from the
      // confirmation, it keeps what was typed
      if (previous.page == hotspotproxy::Page::List || previous.deviceId != flow_.deviceId) {
        nameBox_.Text(H(row ? row->label : std::string()));
      }
      nameBox_.Focus(FocusState::Programmatic);
      break;
    case hotspotproxy::Page::Confirm:
      confirmText_.Text(hstring{Format("hotspot_proxy_disconnect_confirm", Widen(Display(flow_.name)))});
      // the safe answer first
      confirmCancel_.Focus(FocusState::Programmatic);
      Announce(confirmText_);
      break;
  }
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
  // Until the snapshot the write brings back arrives, the switch shows the
  // owner's choice.
  sdk_.SetHotspotProxyEnabled(shareToggle_.IsOn());
}

void HotspotProxySheet::OnNewPassword() {
  if (!view_.newPasswordEnabled) return;
  // The new credentials come back as the next snapshot, and the devices signed
  // in with the old ones are disconnected (the note under the button).
  sdk_.RegenerateHotspotProxyCredentials();
}

void HotspotProxySheet::OnNotifyToggled() {
  if (applying_) return;
  // No prompt on Windows: the system's notification settings for the app
  // decide whether the tray's notification shows.
  sdk_.SetHotspotProxyNotifyOnJoin(notifyToggle_.IsOn());
}

void HotspotProxySheet::OnOpenDevice(std::string const& deviceId) {
  const hotspotproxy::DeviceRow* row = hotspotproxy::RowOf(devices_, deviceId);
  if (!row) return;
  flow_ = hotspotproxy::OpenDevice(flow_, *row, devices_.actionsEnabled);
  RenderPages();
}

void HotspotProxySheet::OnRename() {
  const hotspotproxy::Answer answer = hotspotproxy::Rename(flow_, Narrow(nameBox_.Text()));
  flow_ = answer.flow;
  // the sdk trims and cuts the name, and an empty one removes the label; the
  // row's new name comes back with the next snapshot
  if (!answer.deviceId.empty()) sdk_.SetHotspotProxyDeviceLabel(answer.deviceId, answer.label);
  RenderPages();
}

void HotspotProxySheet::OnAskDisconnect() {
  flow_ = hotspotproxy::AskDisconnect(flow_);
  RenderPages();
}

void HotspotProxySheet::OnConfirmDisconnect() {
  const hotspotproxy::Answer answer = hotspotproxy::ConfirmDisconnect(flow_);
  flow_ = answer.flow;
  // The one write that disconnects, and only from the confirmation: the device's
  // connections close and its address is blocked until Allow, and it comes back
  // under Blocked devices with the next snapshot.
  if (!answer.deviceId.empty()) sdk_.DisconnectHotspotProxyDevice(answer.deviceId);
  RenderPages();
}

void HotspotProxySheet::OnBack() {
  flow_ = hotspotproxy::Back(flow_);
  RenderPages();
}

void HotspotProxySheet::OnAllow(std::string const& deviceId) {
  if (!devices_.actionsEnabled) return;
  sdk_.AllowHotspotProxyDevice(deviceId);
}

void HotspotProxySheet::OnNotificationSettings() {
  // The general page: an unpackaged app has no page of its own to open, and
  // its switch is on that page's list of senders. The sheet reads the answer
  // again at its next tick.
  winrt::Windows::System::Launcher::LaunchUriAsync(
      winrt::Windows::Foundation::Uri(L"ms-settings:notifications"));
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
