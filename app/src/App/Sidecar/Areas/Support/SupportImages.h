// The pictures the person adds to a message to support: each decoded and encoded
// again into a directory of the app's own, so what goes is the picture they see and
// nothing else of the file, neither its name nor where it was taken. A PNG, which
// keeps a screen's text sharp, or a JPEG where the PNG is past the bound.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Support/SupportRules.h"
#include "Sidecar/Core/ControllerHolder.h"

namespace urnw::sidecar::support {

// A copy as it goes with the message. Both in utf-8.
struct PickedImage {
  std::string name;
  std::string path;
};

class SupportImages : public std::enable_shared_from_this<SupportImages> {
 public:
  // The copies are under this user's own app data.
  static std::shared_ptr<SupportImages> Make();

  // "" where there is no place for the copies.
  const std::string& directory() const { return directory_; }
  // Copies the files off the UI thread. `then` gets the copies and how many files
  // were no picture, or couldn't be made small enough, on the UI thread.
  void CopyIn(std::vector<std::wstring> paths, Post main,
              std::function<void(std::vector<PickedImage> picked, size_t failedCount)> then);
  // Deletes the copies but `named` and those just made, which a message may name a
  // moment later. Off the UI thread, and it may overlap CopyIn.
  void Sweep(std::set<std::string> named);

 private:
  explicit SupportImages(std::string directory) : directory_(std::move(directory)) {}

  const std::string directory_;
  const ImageSettings settings_;
  std::mutex mutex_;
  // since the start
  std::set<std::string> copied_;
};

// The copy at `path` in an Image, decoded for a box of `size` a side.
winrt::Microsoft::UI::Xaml::Controls::Image MakePicture(const std::string& path, int size);

}  // namespace urnw::sidecar::support
