// Saving a private value in the app, as `ur secrets add` does: the sheet over Privacy, with
// the services that it can be saved for, its name and one hidden field. What may be saved,
// and what came of it, is the sdk's to say (sidecar_secret_save_view_controller.go).
//
// The value is in the field until Save is pressed, then on its way to the sdk, and nowhere
// else. It is redacted for good on this device before it is saved, and each run that uses it
// is confirmed apart.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <optional>

#include "Sidecar/Areas/Settings/SecretField.h"
#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Host/SidecarHost.h"
#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::settings {

class SecretSave {
 public:
  using Controller = urnet::SidecarSecretSaveViewController;
  using Snapshot = urnet::SidecarSecretSaveSnapshot;

  struct Acts {
    // The sheet came up or went: the window is left out of captures while it is there.
    std::function<void(bool shows)> secret;
    // It is saved, and the sheet is gone.
    std::function<void()> saved;
    // To the connected services, once the sheet is gone.
    std::function<void()> services;
  };

  SecretSave(kit::FrameworkElement over, const ScreenContext& context, Acts acts);
  SecretSave(const SecretSave&) = delete;
  SecretSave& operator=(const SecretSave&) = delete;

  void Open();
  // What was typed goes with it. A save that is on its way goes on.
  void Close(std::function<void()> then = {});
  // A preview's, with no controller behind it.
  void ShowSample(const Snapshot& sample);

 private:
  void Take(const Snapshot* now);
  void Begin();
  void End();
  void Draw();
  SheetParts Parts();
  void AddPlaces(std::vector<kit::Item>& items);
  void AddName(std::vector<kit::Item>& items);
  bool CanSave() const;
  void Save();

  const kit::FrameworkElement over_;
  const ScreenContext context_;
  const Acts acts_;
  std::optional<Snapshot> now_;
  bool open_ = false;
  // a new one each time the sheet opens
  std::unique_ptr<SecretField> field_;
  // the rest close before what they draw with
  SheetSlot slot_;
  ControllerHolder<Controller, Snapshot> holder_;
};

}  // namespace urnw::sidecar::settings
