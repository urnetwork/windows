// The system's own windows for choosing a folder or files, for a sidecar screen: from
// a press, while the app's window is the active one.
// `then` gets what was chosen on the UI thread, and nothing calls it where the
// person closed the window or the system could not show it.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>
#include <vector>

namespace urnw::sidecar {

struct PickedFile {
  // utf-8
  std::string name;
  std::wstring path;
};

// `then` gets the folder's path, in utf-8.
void PickFolder(std::function<void(std::string path)> then);
void PickFiles(std::function<void(std::vector<PickedFile>)> then);

}  // namespace urnw::sidecar
