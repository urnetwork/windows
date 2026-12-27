// The files of a message that waits for its approval. Each is opened here, whole, before the
// approval is signed: the sdk is told once it stands drawn before the person, and signs nothing
// before that (owner decision 1623). A file that this computer can't show keeps the approval off.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::settings {

class ApprovalFiles {
 public:
  using File = std::shared_ptr<const urnet::SidecarApprovalFile>;
  // Reads one file off the UI thread, and answers on it: null where it couldn't be read.
  using Read = std::function<void(const std::string& approval, int64_t index, std::function<void(const File&)> then)>;

  struct Acts {
    Read read;
    // opens the sheet with a file, and closes it
    std::function<void(SheetParts sheet)> show;
    std::function<void()> close;
    // the person has the file in front of them: said of each once it was drawn, never before
    std::function<void(const std::string& approval, int64_t index)> drawn;
    // the rows or what they allow are others now
    std::function<void()> changed;
  };
  explicit ApprovalFiles(Acts acts) : acts_(std::move(acts)) {}

  // Their rows, for the request that shows. Nothing where it has none.
  void Add(std::vector<kit::Item>& items, const urnet::SidecarApprovalDetail& detail);
  // The request is no longer shown.
  void Leave();
  // Whether the approval waits: one of them is being opened, or can't be shown here.
  bool holds() const { return reading_ || !failed_.empty(); }

 private:
  void Open(int64_t index);
  void Show(int64_t index, const File& file, const winrt::Microsoft::UI::Xaml::Media::Imaging::BitmapImage& picture);
  // Says that the file is drawn, from the frame after `part` was laid out in the window.
  void SayDrawn(const kit::FrameworkElement& part, int64_t index);
  void Opened(int64_t index, bool shown);

  const Acts acts_;
  std::string approval_;
  std::set<int64_t> opened_;
  std::set<int64_t> failed_;
  std::optional<int64_t> reading_;
  // the frames until a file that was opened stands drawn
  winrt::Microsoft::UI::Xaml::Media::CompositionTarget::Rendering_revoker frames_;
  // that this is there, for a picture that is still being read
  const std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

}  // namespace urnw::sidecar::settings
