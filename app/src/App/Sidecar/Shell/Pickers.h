// The system's own windows for choosing a folder, files or a new file's place, for a sidecar screen: from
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
// Where a new file goes: `name` without its `extension`, which begins with a dot, and
// `kind`, what such a file is called. The system makes an empty file there.
void PickNewFile(const std::wstring& name, const std::wstring& extension, const std::wstring& kind,
                 std::function<void(std::wstring path)> then);

}  // namespace urnw::sidecar
