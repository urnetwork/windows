// The connected services, opened with what somebody came for.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>

#include "Sidecar/Areas/Bot/BotParts.h"

namespace urnw::sidecar::settings {

// The route "connected_services" for a service that an agent asked for: with the features
// `featureIds` chosen, or at the connection named `connection` where it wants more of one.
inline std::string ConnectionsArgument(const std::string& serviceId, const std::string& featureIds,
                                       const std::string& connection) {
  return connection.empty() ? bot::ArgumentOf({"service", serviceId, featureIds})
                            : bot::ArgumentOf({"connection", connection});
}

}  // namespace urnw::sidecar::settings
