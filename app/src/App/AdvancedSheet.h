// The Advanced editor (owner, 2026-12-07; AdvancedEditor.dc.html), opened from
// the connect pane's Advanced row. It reads one thing, the sdk's
// AdvancedSettingsViewController (SdkHost::OpenAdvancedSettings; owner,
// 2026-12-08: "Yes, one view controller"): every setting with its bounds, the
// carriers, Fixed IP's backup and whether it applies, the exit filter status,
// and the speed check with its button and its rows as they draw. The editor
// draws the controller's snapshot and calls its actions; it decides nothing.
// Sections, in the mock's order:
//
//   Providers          the fewest and the most providers, two steppers in the
//                      sdk's bounds, and what each mode keeps of them
//   Exit type (Pro)    residential exits only and unique IP; a network that is
//                      not Pro is offered the existing upgrade flow instead.
//                      While Unique IP is on, New address gives this device
//                      another exit no other device in the network uses
//   Speed check        Test connected providers, the last test's rows
//                      (latency, speed, slow ones marked), Remove slow
//                      providers
//   Mobile carrier     Any or a carrier the providers report, as the controller
//                      asked for them while the page shows (a page of its
//                      own: loading, or failed with Try again)
//   Excluded locations the Settings list, which the page opens in its own sheet
//   Fixed IP backup    None or a place Fixed IP falls back to (a page of its
//                      own, the places the sdk allows); in every mode, its
//                      row greyed while Fixed IP is off (owner, 2026-12-08)
//   (each row picks and is greyed as the sdk says, CarrierEnabled and
//   FixedIpBackupEnabled, with the note its reason names under it: "Not used
//   while Unique IP is on." or "Works with Fixed IP on."; the backup's note,
//   while it picks, is the section's)
//   Nearby locations   its switch alone, with no title, over what it does; in
//                      every mode (owner, 2026-12-29). Off, the line under it
//                      says when the chosen place has no provider
//   Post Quantum       its switch alone, with no title, wherever the sdk says
//   Encryption         the row is
//   Reset to defaults, and Done
//
// One ContentDialog shows at a time, so a sub-list that is a sheet of its own
// (the excluded locations, the upgrade flow) closes this one and says what for
// (Next); the page opens it, and opens this editor again after the excluded
// locations. The carrier and the backup lists are pages inside this dialog.
//
// UI thread only; the controller's snapshots arrive through the page, which
// marshals.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "SdkHost.h"

namespace urnw {

class AdvancedSheet : public std::enable_shared_from_this<AdvancedSheet> {
 public:
  // what the editor asks of the page that opened it
  struct Actions {
    // whether the network is Pro: the exit type is
    std::function<bool()> isPro;
  };
  // what the editor closed for
  enum class Next { Nothing, ExcludedLocations, GetPro };

  static std::shared_ptr<AdvancedSheet> Create(winrt::Microsoft::UI::Xaml::XamlRoot const& root,
                                               SdkHost& sdk, Actions actions);
  // gone while the carrier picker showed: carriers are not wanted
  ~AdvancedSheet();

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }
  Next NextAfterClose() const { return next_; }
  // the Pro feature the upgrade flow is for (URNET_PAYWALL_FEATURE_*, or "")
  std::string const& NextFeature() const { return nextFeature_; }

  // The controller's snapshot, on the UI thread: the one read at its open,
  // then each change; an empty one (not Loaded) when it closed.
  void ApplySnapshot(urnet::AdvancedSettingsSnapshot snapshot);

 private:
  AdvancedSheet(SdkHost& sdk, Actions actions) : sdk_(sdk), actions_(std::move(actions)) {}
  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  winrt::Microsoft::UI::Xaml::FrameworkElement BuildEditor();
  winrt::Microsoft::UI::Xaml::FrameworkElement BuildProviders();
  winrt::Microsoft::UI::Xaml::FrameworkElement BuildExitType();
  winrt::Microsoft::UI::Xaml::FrameworkElement BuildSpeedCheck();
  winrt::Microsoft::UI::Xaml::FrameworkElement BuildCarrier();
  winrt::Microsoft::UI::Xaml::FrameworkElement BuildExcluded();
  winrt::Microsoft::UI::Xaml::FrameworkElement BuildBackup();
  winrt::Microsoft::UI::Xaml::FrameworkElement BuildNearbyLocations();
  winrt::Microsoft::UI::Xaml::FrameworkElement BuildPostQuantum();
  // the pages inside the dialog: the editor, the carriers, the backup places
  void ShowEditor();
  // the carrier picker: the controller asks for carriers while it shows
  // (SdkHost::SetAdvancedCarriersWanted)
  void ShowCarriers();
  void ShowBackups();
  void RenderCarriers();
  void SearchBackups();
  void RenderBackups();
  // the editor's controls from snapshot_, with no write
  void Render();
  // The speed check's rows (owner, 2026-12-07: "a list of all the providers,
  // and status updates in real time as the checks are running"): one per
  // provider in the sdk's order, kept across snapshots by its provider so a
  // row updates in place and never moves, drawn as the sdk's row says, and its
  // remove button.
  void RenderSpeedCheck();
  struct SpeedRow {
    // the provider's ClientId, or "" for a row the sdk gave none
    std::string clientId;
    winrt::Microsoft::UI::Xaml::Controls::Grid root{nullptr};
    // the provider's place, and under it the metrics line: "42 ms · 24 Mbps"
    winrt::Microsoft::UI::Xaml::Controls::TextBlock place{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock metrics{nullptr};
    // the row's one indicator, at its right edge, as the sdk's says: the ring,
    // filling or spinning, or the dash; else its box empty
    winrt::Microsoft::UI::Xaml::Controls::ProgressRing ring{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock dash{nullptr};
    // trailing-most
    winrt::Microsoft::UI::Xaml::Controls::Button remove{nullptr};
  };
  SpeedRow MakeSpeedRow(std::string const& clientId);
  static void UpdateSpeedRow(SpeedRow const& row, urnet::AdvancedSpeedRow const& result);
  // closes the editor for `next`
  void CloseFor(Next next, std::string feature = {});
  // a Pro setting the user turned on: the upgrade flow for a network that is
  // not Pro, else the write
  void OnProSetting(bool on, bool residential);

  SdkHost& sdk_;
  Actions actions_;
  Next next_ = Next::Nothing;
  std::string nextFeature_;
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  // the page the dialog shows
  winrt::Microsoft::UI::Xaml::Controls::Grid host_{nullptr};
  winrt::Microsoft::UI::Xaml::FrameworkElement editor_{nullptr};

  // the controller's newest snapshot: empty (not Loaded) until its first
  urnet::AdvancedSettingsSnapshot snapshot_;
  // a setting's control set from snapshot_, not by the user: no write
  bool applying_ = false;

  winrt::Microsoft::UI::Xaml::Controls::TextBlock minValue_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock maxValue_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button minFewer_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button minMore_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button maxFewer_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button maxMore_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch residential_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch uniqueIp_{nullptr};
  // New address and the line under it, there while Unique IP is on
  winrt::Microsoft::UI::Xaml::Controls::StackPanel newAddressBox_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button newAddress_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock newAddressNote_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock statusText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::HyperlinkButton statusGetPro_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button testButton_{nullptr};
  // the button's two labels, Test and Stop testing, in one cell: the one not
  // shown is clear, so the button keeps its size whichever it reads
  winrt::Microsoft::UI::Xaml::Controls::TextBlock testLabel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock stopLabel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel speedRows_{nullptr};
  // the rows shown, in the order shown
  std::vector<SpeedRow> speedRowList_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock speedEmpty_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::HyperlinkButton removeSlow_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button carrierRow_{nullptr};
  // why the carrier row is greyed, as the sdk's reason says; collapsed with none
  winrt::Microsoft::UI::Xaml::Controls::TextBlock carrierReason_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock carrierValue_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock carrierNote_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock excludedValue_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button backupRow_{nullptr};
  // the reason the backup row is greyed, or the section's note
  winrt::Microsoft::UI::Xaml::Controls::TextBlock backupNote_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock backupValue_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch nearbyLocations_{nullptr};
  // off, and the chosen place has no provider; collapsed otherwise
  winrt::Microsoft::UI::Xaml::Controls::TextBlock nearbyStatus_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel postQuantumSection_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch postQuantum_{nullptr};

  // the carriers page
  winrt::Microsoft::UI::Xaml::Controls::StackPanel carrierRows_{nullptr};

  // the backup page
  winrt::Microsoft::UI::Xaml::Controls::TextBox backupSearch_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel backupRows_{nullptr};
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer backupTimer_{nullptr};
  std::vector<urnet::ConnectLocation> backups_;
  uint64_t backupSequence_ = 0;
};

}  // namespace urnw
