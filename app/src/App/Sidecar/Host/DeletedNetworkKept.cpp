// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Host/DeletedNetworkKept.h"

#include "Paths.h"

namespace urnw::sidecar {
namespace {

// {"id", "name"}, one value, so that the two always belong together; null once forgotten
constexpr const char* kPref = "deleted_network";

std::string TextAt(const nlohmann::json& kept, const char* name) {
  const auto at = kept.find(name);
  return at != kept.end() && at->is_string() ? at->get<std::string>() : std::string();
}

}  // namespace

DeletedNetwork KeptDeletedNetwork() {
  const nlohmann::json prefs = LoadAppPrefs();
  const auto kept = prefs.find(kPref);
  if (kept == prefs.end() || !kept->is_object()) return {};
  return {.id = TextAt(*kept, "id"), .name = TextAt(*kept, "name")};
}

void KeepDeletedNetwork(const DeletedNetwork& network) {
  if (!network.id.empty()) SaveAppPref(kPref, {{"id", network.id}, {"name", network.name}});
}

void ForgetDeletedNetwork() {
  if (!KeptDeletedNetwork().id.empty()) SaveAppPref(kPref, nullptr);
}

}  // namespace urnw::sidecar
