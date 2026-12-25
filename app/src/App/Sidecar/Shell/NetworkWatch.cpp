// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/NetworkWatch.h"

#include <utility>

namespace urnw::sidecar {

using winrt::Windows::Networking::Connectivity::NetworkInformation;

bool HasNoNetwork() { return !NetworkInformation::GetInternetConnectionProfile(); }

NetworkWatch::NetworkWatch(Post main, std::function<void()> changed)
    : changed_(std::make_shared<const std::function<void()>>(std::move(changed))),
      // told on a thread of Windows' own
      status_(NetworkInformation::NetworkStatusChanged(
          winrt::auto_revoke, [main = std::move(main), weak = std::weak_ptr(changed_)](const auto&) {
            main([weak] {
              if (const auto call = weak.lock()) (*call)();
            });
          })) {}

}  // namespace urnw::sidecar
