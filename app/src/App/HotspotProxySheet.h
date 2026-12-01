// The Hotspot proxy sheet (Settings > Connections > Hotspot proxy; sdk
// hotspot_proxy.go): the devices on this computer's mobile hotspot or shared
// connection use URnetwork through an HTTP and a SOCKS5 proxy that the service
// runs beside the session's device, as android's Hotspot proxy screen offers
// on a phone.
//
// Top to bottom, as on android: Share with hotspot devices, the description,
// the line that says what keeps the proxy from sharing, and while it is on:
// each address it listens on as an HTTP and a SOCKS5 proxy to copy, the user
// name and password to copy, Copy connection details while it listens, and
// New password with its note.
//
// It draws the status the page hands it, the last one SdkHost pushed, and each
// one pushed while it shows (Apply); it reads nothing itself. The switch and
// New password hand their writes to SdkHost, which runs them off the UI
// thread, and what they change comes back as the next status. Every decision
// short of drawing is HotspotProxyPresentation.h, which is pure and tested off
// Windows. Copies stay out of Clipboard History and off the cloud clipboard:
// the password and the connection details carry the proxy's credentials.
//
// The established sheet pattern (SettingsSheets.h): enable_shared_from_this, a
// static Create(root, ...), a ContentDialog on the brand sheet surface, weak
// captures in handlers, and the page holding the shared_ptr while it shows.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>
#include <optional>
#include <string>

#include <winrt/Windows.Foundation.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "HotspotProxyPresentation.h"
#include "SdkHost.h"

namespace urnw {

class HotspotProxySheet : public std::enable_shared_from_this<HotspotProxySheet> {
 public:
  // `status` is the last one SdkHost pushed, nullopt with no session.
  static std::shared_ptr<HotspotProxySheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, SdkHost& sdk,
      std::optional<urnet::HotspotProxyStatus> const& status);

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }

  // Draws a status SdkHost pushed. UI thread.
  void Apply(std::optional<urnet::HotspotProxyStatus> const& status);

 private:
  explicit HotspotProxySheet(SdkHost& sdk) : sdk_(sdk) {}
  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  // One address row, its label and its host:port with Copy.
  void AddAddressRow(winrt::hstring const& label, std::string const& address);
  void OnToggled();
  void OnNewPassword();
  // Puts `text` on the clipboard, out of Clipboard History and off the cloud
  // clipboard, and says Copied for a moment. A refused copy says nothing.
  void Copy(std::string const& text);
  void ShowCopied(bool copied);

  SdkHost& sdk_;
  // what the sheet shows: the copies read their text from it
  hotspotproxy::View view_;
  // set while Apply writes the switch, whose Toggled it raises
  bool applying_ = false;

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch shareToggle_{nullptr};
  // what keeps the proxy from sharing, muted, or in the danger colour for a
  // listen that failed; collapsed while there is nothing to say
  winrt::Microsoft::UI::Xaml::Controls::TextBlock lineText_{nullptr};
  // everything under the line, collapsed while the proxy is off
  winrt::Microsoft::UI::Xaml::Controls::StackPanel detailsPanel_{nullptr};
  // the address rows, built again for each status
  winrt::Microsoft::UI::Xaml::Controls::StackPanel endpointsPanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel credentialsPanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock usernameText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock passwordText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button copyDetailsButton_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button newPasswordButton_{nullptr};
  // Copied, under the rows for a moment after a copy, and read out
  winrt::Microsoft::UI::Xaml::Controls::TextBlock copiedText_{nullptr};
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer copiedTimer_{nullptr};
};

}  // namespace urnw
