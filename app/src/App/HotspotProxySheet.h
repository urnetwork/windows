// The Hotspot proxy sheet (Settings > Connections > Hotspot proxy; sdk
// hotspot_proxy.go, PROXY-DEVICES.md): the devices on this computer's mobile
// hotspot or shared connection use URnetwork through an HTTP and a SOCKS5
// proxy that the service runs beside the session's device, as android's
// Hotspot proxy screen offers on a phone, and the sheet lists the devices
// using it, as a phone's hotspot screen does.
//
// Top to bottom, as on android: Share with hotspot devices, the description,
// the line that says what keeps the proxy from sharing, and while it is on:
// each address it listens on as an HTTP and a SOCKS5 proxy to copy, the user
// name and password to copy, Copy connection details while it listens, New
// password with its note; then Connected devices with their count and a row
// each (No devices connected for none), Data usage, Blocked devices with Allow
// and the note that a block is on the address, and Notify when a device joins.
// A device's row opens its page in the list's place (its name, address and
// host name, a name field with Rename, and Disconnect), and Disconnect asks
// first, in the page's place again: one ContentDialog shows at a time, and the
// sheet is one (ManageDevicesSheet's rule).
//
// It draws the snapshots of the sheet's ProxyViewController that SdkHost opens
// while it shows (Apply), and reads nothing itself; until the first one comes
// it shows the switch disabled and nothing under the description. Every write
// goes to SdkHost, which runs it on its write worker through the controller,
// and what it changes comes back as the next snapshot. Every decision short of
// drawing is HotspotProxyPresentation.h, which is pure and tested off Windows.
// Copies stay out of Clipboard History and off the cloud clipboard: the
// password and the connection details carry the proxy's credentials.
//
// The established sheet pattern (SettingsSheets.h): enable_shared_from_this, a
// static Create(root, ...), a ContentDialog on the brand sheet surface, weak
// captures in handlers, and the page holding the shared_ptr while it shows.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <winrt/Windows.Foundation.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "HotspotProxyPresentation.h"
#include "SdkHost.h"

namespace urnw {

class HotspotProxySheet : public std::enable_shared_from_this<HotspotProxySheet> {
 public:
  // Waits for its first snapshot: the caller asks SdkHost to open the
  // controller (SetProxyDevicesShown) once it holds the sheet.
  static std::shared_ptr<HotspotProxySheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, SdkHost& sdk);

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }

  // Draws a snapshot SdkHost pushed, nullopt with no session. UI thread.
  void Apply(std::optional<SdkHost::ProxyDevicesSnapshot> const& snapshot);

 private:
  explicit HotspotProxySheet(SdkHost& sdk) : sdk_(sdk) {}
  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  void BuildDevices(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& form);
  void BuildDevicePage(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& content);
  void BuildConfirmPage(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& content);
  // Everything, from view_, devices_ and flow_.
  void Render();
  void RenderDevices();
  // The connected rows: built again when the devices or their order change,
  // else their lines are written in place, so a usage push once a second keeps
  // the focus and the screen reader where they are.
  void RenderDeviceRows();
  void WriteDeviceRow(std::size_t index);
  void RenderBlockedRows();
  void RenderPages();
  // The blocked line and Open Settings, from the controller's warning.
  void RenderNotificationsBlocked();
  // A link's device has been drawn: the controller's focus is cleared.
  void FocusSeen();
  // One address row, its label and its host:port with Copy.
  void AddAddressRow(winrt::hstring const& label, std::string const& address);
  void OnToggled();
  void OnNewPassword();
  void OnNotifyToggled();
  void OnOpenDevice(std::string const& deviceId);
  void OnRename();
  void OnAskDisconnect();
  void OnConfirmDisconnect();
  void OnBack();
  void OnAllow(std::string const& deviceId);
  // Open Settings: Windows' notification settings (ms-settings:notifications),
  // where the owner lets the app's notifications show again.
  void OnNotificationSettings();
  // Puts `text` on the clipboard, out of Clipboard History and off the cloud
  // clipboard, and says Copied for a moment. A refused copy says nothing.
  void Copy(std::string const& text);
  void ShowCopied(bool copied);

  SdkHost& sdk_;
  // what the sheet shows, the copies read their text from it: until the first
  // snapshot comes, nothing under the description and the switch disabled
  hotspotproxy::View view_;
  hotspotproxy::Devices devices_;
  hotspotproxy::Flow flow_;
  // the device a join notification's link opened the sheet on, kept first
  // and marked while the sheet shows; "" for none
  std::string focusDeviceId_;
  // set while Render writes a switch, whose Toggled it raises
  bool applying_ = false;

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  // the list: everything but a device's pages, collapsed while one shows
  winrt::Microsoft::UI::Xaml::Controls::ScrollViewer listScroll_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch shareToggle_{nullptr};
  // what keeps the proxy from sharing, muted, or in the danger colour for a
  // listen that failed; collapsed while there is nothing to say
  winrt::Microsoft::UI::Xaml::Controls::TextBlock lineText_{nullptr};
  // everything under the line, collapsed while the proxy is off
  winrt::Microsoft::UI::Xaml::Controls::StackPanel detailsPanel_{nullptr};
  // the address rows, built again for a status that changes them
  winrt::Microsoft::UI::Xaml::Controls::StackPanel endpointsPanel_{nullptr};
  std::vector<std::pair<std::string, std::string>> drawnEndpoints_;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel credentialsPanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock usernameText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock passwordText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button copyDetailsButton_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button newPasswordButton_{nullptr};

  // ---- the devices (devices_) ----
  winrt::Microsoft::UI::Xaml::Controls::StackPanel devicesPanel_{nullptr};
  // beside Connected devices: the count, or N of 64 devices while full
  winrt::Microsoft::UI::Xaml::Controls::TextBlock countText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel deviceRowsPanel_{nullptr};
  // the rows drawn, in devices_.connected's order: each one's button and lines
  struct DrawnRow {
    std::string deviceId;
    winrt::Microsoft::UI::Xaml::Controls::Button button{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock name{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock detail{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock rate{nullptr};
  };
  std::vector<DrawnRow> drawnRows_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock emptyText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock usageText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel blockedPanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel blockedRowsPanel_{nullptr};
  std::vector<hotspotproxy::BlockedRow> drawnBlocked_;
  bool drawnBlockedEnabled_ = false;
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch notifyToggle_{nullptr};
  // under it while it is on and Windows blocks the app's notifications
  winrt::Microsoft::UI::Xaml::Controls::TextBlock notificationsBlockedText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button notificationSettingsButton_{nullptr};
  // How long each device has been connected, written again, and Windows'
  // answer for the app's notifications, reported again, while the sheet shows:
  // a device that moves no data brings no snapshot, and Windows tells no change
  // of its switches.
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer durationTimer_{nullptr};

  // ---- a device's page and its confirmation (flow_) ----
  winrt::Microsoft::UI::Xaml::Controls::StackPanel devicePage_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock pageName_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock pageAddress_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock pageHostName_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBox nameBox_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel confirmPage_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock confirmText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button confirmCancel_{nullptr};
  // the page drawn, so a snapshot that keeps it leaves its field as typed
  hotspotproxy::Flow drawnFlow_;

  // Copied, under the rows for a moment after a copy, and read out
  winrt::Microsoft::UI::Xaml::Controls::TextBlock copiedText_{nullptr};
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer copiedTimer_{nullptr};
};

}  // namespace urnw
