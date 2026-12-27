// Storage (DESIGN-UI.md ST2 on) and cloud setup (CL1 on), opened from Account's
// list and the migration bar.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Storage/RepositoryFolders.h"
#include "Sidecar/Areas/Storage/Storage.h"

namespace urnw::sidecar {

void AddStorage(Areas& areas) {
  storage::AddStorageHome(areas);
  storage::AddStorageMove(areas);
  storage::AddPairedDevices(areas);
  storage::AddOldVersions(areas);
  storage::AddStorageConflicts(areas);
  storage::AddTakeout(areas);
  storage::AddStorageJoin(areas);
  storage::AddStorageBringBack(areas);
  storage::AddStorageCopies(areas);
  storage::AddRepositoryFolders(areas);
}

}  // namespace urnw::sidecar
