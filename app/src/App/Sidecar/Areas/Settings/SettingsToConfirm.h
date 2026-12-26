// The person's settings that wait for them since a device was removed (owner decision 1452):
// what that device may have loosened holds at its stricter value until they confirm it. The
// sdk says what waits and writes the answer; here is how one of them is drawn, on its page
// and in a run that waits for them, and who hears how many there are.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Sdk.h"
#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Host/SidecarHost.h"
#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar::settings {

// The page's route.
inline constexpr const char* kSettingsToConfirm = "settings_to_confirm";

// The setting's name as its own page has it.
kit::hstring SettingName(const std::string& key);
kit::hstring SettingValueWords(const std::string& key, const urnet::SidecarSettingValue& value);
// Why it waits. "" for a reason this app doesn't know.
kit::hstring SettingReasonWords(const urnet::SidecarSettingToConfirm& setting);
// The removed device by its name, else as one that was removed.
kit::hstring RemovedDevice(const std::string& name);
// The settings that a run waits for, each with its value and why.
void AddSettingsToConfirm(std::vector<kit::Item>& items, const std::string& key,
                          const std::vector<urnet::SidecarSettingToConfirm>& settings);

// How many wait, for the pages that lead to them: Needs you, Settings and the Bot. The shell
// has the one of the window.
class SettingsWaiting {
 public:
  using Controller = urnet::SidecarSettingsToConfirmViewController;
  using Snapshot = urnet::SidecarSettingsToConfirmSnapshot;
  using Listening = std::shared_ptr<const std::function<void()>>;

  explicit SettingsWaiting(SidecarHost& host);
  SettingsWaiting(const SettingsWaiting&) = delete;
  SettingsWaiting& operator=(const SettingsWaiting&) = delete;

  // The host's state or its sidecar changed.
  void OnHost();
  // A preview's, in the controller's place.
  void ShowSample(Snapshot sample);

  int64_t count() const;
  // the page has something to show, if only what is not used any more
  bool any() const;
  // agents call no model until the person answered
  bool modelsWait() const;
  // Runs at each change while what comes back lives.
  Listening Listen(std::function<void()> changed);

 private:
  void Take(const Snapshot* snapshot);

  SidecarHost& host_;
  std::optional<Snapshot> shown_;
  bool sample_ = false;
  std::vector<std::weak_ptr<const std::function<void()>>> listeners_;
  // the sidecar the controller was opened on
  std::optional<uint64_t> openedFor_;
  // last, so it closes before what its callback uses
  ControllerHolder<Controller, Snapshot> holder_;
};

// The row that leads to the page, while something waits. `supporting`: what else it says.
void AddSettingsWaiting(std::vector<kit::Item>& items, const SettingsWaiting* waiting, std::function<void()> open,
                        kit::hstring supporting = {});

// ---- to look at with no account ----
SettingsWaiting::Snapshot SampleSettingsToConfirm();

}  // namespace urnw::sidecar::settings
