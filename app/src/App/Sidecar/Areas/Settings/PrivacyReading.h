// The sdk's privacy controller in the shape ControllerHolder reads, for the Privacy page
// (T40, T41) and for a run (T38, T39).
//
// UI thread only, but for Controller.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Shell/Words.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::settings {

// The controller gives its whole list at once and has no "since". A reading's version
// stands for all of it.
struct PrivacySnapshot {
  int64_t version = 0;
  urnet::SidecarPrivacySnapshot now;
};

class PrivacyController {
 public:
  PrivacyController() = default;
  explicit PrivacyController(urnet::SidecarPrivacyViewController controller) : controller_(std::move(controller)) {}
  explicit operator bool() const { return static_cast<bool>(controller_); }
  auto addListener(std::function<void()> heard) const { return controller_.addListener(std::move(heard)); }
  std::optional<PrivacySnapshot> getSnapshotSince(int64_t version) const {
    std::optional<urnet::SidecarPrivacySnapshot> now = controller_.getSnapshot();
    if (!now || now->Version <= version) return std::nullopt;
    const int64_t read = now->Version;
    return PrivacySnapshot{read, *std::move(now)};
  }
  void start() const { controller_.start(); }
  void stop() const { controller_.stop(); }
  void close() const { controller_.close(); }
  void refresh() const { controller_.refresh(); }
  // Both narrow a long list, and the last version stays good to act on.
  void setSearch(const std::string& text) const { controller_.setSearch(text); }
  void setSection(const std::string& sectionId) const { controller_.setSection(sectionId); }
  void decide(int64_t version, int64_t index, bool keep, bool all) const {
    controller_.decide(version, index, keep, all);
  }
  void erase(int64_t version, int64_t index) const { controller_.erase(version, index); }
  // Looks for a redacted value in the files that harnesses keep. Below 0 it goes on with the
  // last search.
  void searchStores(int64_t version, int64_t index) const { controller_.searchStores(version, index); }
  // Rewrites one of those files, or all of its harness's. Only a person's yes calls it.
  void redactStore(int64_t version, int64_t index, bool all) const { controller_.redactStore(version, index, all); }
  void preview(int64_t version, const uint8_t* value, int32_t byteCount) const {
    controller_.preview(version, value, byteCount);
  }
  void confirmPreview(int64_t version, bool confirm) const { controller_.confirmPreview(version, confirm); }

 private:
  urnet::SidecarPrivacyViewController controller_;
};

// A provider's format has a name; any other rule is this app's own.
inline kit::hstring FoundName(const urnet::SidecarPrivacyRow& found) {
  return found.KindClass == "vendor" && !found.Kind.empty() ? NameText(found.Kind) : pages::Loc("private_secret");
}

// Whether a redaction leaves commits as they are, which is said before it and after it (T39).
inline bool LeavesCommits(const std::string& noteId) { return noteId == urnet::SidecarPrivacyNoteCommits; }

}  // namespace urnw::sidecar::settings
