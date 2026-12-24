// Who may touch what the service keeps under %ProgramData%\URnetwork: SYSTEM
// and Administrators, and no one else.
//
// The service keeps its device identity there (client_key_seed.bin, the
// provide certificate and its private key), the sdk's storage for the
// account's network space, the kill switch's preference, the route marker
// and its logs. A folder created under %ProgramData% inherits that folder's
// access list, which lets every user of the machine read what is in it and
// create files and folders inside it. So at every privileged start, before
// the log is opened (wmain), the service gives %ProgramData%\URnetwork and
// everything under it the descriptors below: owned by Administrators, a
// protected access list, full control for SYSTEM and Administrators only. A
// link found in the tree (a junction or a symbolic link, which the service
// never makes) is removed, never followed, so nothing the service writes can
// be sent elsewhere; each object is changed through its own handle, opened on
// the object itself.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace urnw::storagesecurity {

// %ProgramData%\URnetwork, its service folder and every folder below them.
inline constexpr wchar_t kFolderSddl[] = L"O:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)";
// Every file below them.
inline constexpr wchar_t kFileSddl[] = L"O:BAD:P(A;;FA;;;SY)(A;;FA;;;BA)";

// Gives `programData`\URnetwork and everything under it the descriptors
// above, creating the URnetwork and service folders with them when missing
// and removing any link in the tree. Only from a process running as SYSTEM or
// an elevated administrator, before anything opens a file there. Returns what
// it did and what failed, for the log once it is open; it never stops the
// service, which is no worse off for a step that failed.
std::vector<std::string> HardenServiceStorage(const std::filesystem::path& programData);

}  // namespace urnw::storagesecurity
