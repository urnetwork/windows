// Whether this computer has any network, for the sdk's controllers that wait for one.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>

#include <winrt/Windows.Networking.Connectivity.h>

#include "Sidecar/Core/Posting.h"

namespace urnw::sidecar {

// Windows says that this computer has no network. Off the UI thread: it may wait.
bool HasNoNetwork();

// Calls `changed` on the UI thread whenever that may have changed, for as long as it is
// there. Made and dropped on the UI thread.
class NetworkWatch {
 public:
  NetworkWatch(Post main, std::function<void()> changed);

 private:
  // the one owner: a call that is on its way finds it gone
  const std::shared_ptr<const std::function<void()>> changed_;
  winrt::Windows::Networking::Connectivity::NetworkInformation::NetworkStatusChanged_revoker status_;
};

}  // namespace urnw::sidecar
