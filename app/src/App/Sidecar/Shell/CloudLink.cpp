// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/CloudLink.h"

#include <exception>

#include "AuthLink.h"
#include "Sidecar/Host/SidecarHost.h"

namespace urnw::sidecar {

bool TakeCloudLink(const SidecarHost& host, const std::string& link) {
  if (!authlink::IsCloudLink(link) || !host.attached()) return false;
  try {
    return host.attached()->sidecar.cloudConsoleLink(link);
  } catch (const std::exception&) {
    // any program can send one, and what went wrong may name it
    return false;
  }
}

}  // namespace urnw::sidecar
