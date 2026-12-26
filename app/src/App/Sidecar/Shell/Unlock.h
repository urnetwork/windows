// The person opens this computer's keys, where they are: one button and, only where
// nothing else opens them, a hidden field for the passphrase they once set. It stands in
// the content's place while there is no sidecar (HostStateItems, Shell/Screen.h), and as
// a card over the page where the keys were locked under it: the page stays as it is, with
// what was typed in it.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <vector>

#include "Sidecar/Areas/Settings/SecretField.h"
#include "Sidecar/Host/SidecarHost.h"
#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar {

class UnlockAsk {
 public:
  // `unlock` gets what was typed, or null where the button does it alone. `changed`: the
  // first letter came or the last went, and it is to be drawn again.
  UnlockAsk(std::function<void(settings::SecretPtr pass)> unlock, std::function<void()> changed);
  // The field where there is one, the button, and why the keys stayed locked.
  void Add(std::vector<kit::Item>& items, const DesktopDaemon::View& daemon);
  ~UnlockAsk();

 private:
  bool CanUnlock() const;
  void Unlock();
  // Until the next passphrase is taken: nothing else says when that time has come.
  void WaitUntil(int64_t atMillis);

  const std::function<void(settings::SecretPtr pass)> unlock_;
  const std::function<void()> changed_;
  bool passNeeded_ = false;
  bool busy_ = false;
  // when the next passphrase is taken, "" for now
  kit::hstring wait_;
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer timer_{nullptr};
  // emptied by each try
  settings::SecretField pass_;
};

class UnlockBar {
 public:
  explicit UnlockBar(std::function<void(settings::SecretPtr pass)> unlock);
  kit::FrameworkElement root() const { return root_; }
  // `inSight`: one of the sidecar's pages is open, and not one of the app's own.
  void Show(const DesktopDaemon::View& daemon, bool inSight);

 private:
  void Draw();

  const std::function<void(settings::SecretPtr pass)> unlock_;
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  const std::shared_ptr<kit::Column> column_;
  DesktopDaemon::View daemon_;
  // only while the keys are locked, so nothing that was typed is left after it
  std::shared_ptr<UnlockAsk> ask_;
};

}  // namespace urnw::sidecar
