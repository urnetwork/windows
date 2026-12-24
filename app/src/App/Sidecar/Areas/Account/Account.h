// Account's sidecar pages, each added by its own file.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::account {

void AddConnectedApps(Areas& areas);
void AddDeletedNetwork(Areas& areas);
void AddLostKeys(Areas& areas);

}  // namespace urnw::sidecar::account
