// A repository's "Rules for folders" (owner decisions 1593, 1595): who can change files in
// which folders. It opens from the repository's page in Storage and from the Team's.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>

#include "Sidecar/Shell/Screen.h"

namespace urnw::sidecar::storage {

inline constexpr const char* kRepositoryFolders = "repository_folders";
void AddRepositoryFolders(Areas& areas);

// The row that opens it, for the repository of that key and name.
kit::Item RepositoryFoldersItem(const ScreenContext& context, const std::string& key, const std::string& name);

}  // namespace urnw::sidecar::storage
