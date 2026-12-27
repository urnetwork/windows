// The files that Claude Code, Codex and others keep themselves and that still hold a value
// that was redacted (T39): what stands in each, and redacting there too. That rewrites
// another program's file for good, so each yes is one of a question, of the reading that the
// person saw. A path is another program's text: plain, and never a link.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "Sidecar/Areas/Settings/PrivacyReading.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::settings {

// What a yes would redact in, of one reading.
struct HarnessFilesAsked {
  int64_t version = 0;
  int64_t index = 0;
  // in all files of its tool that can be
  bool all = false;
};

struct HarnessFilesActs {
  // looks on, or once more
  std::function<void()> search;
  // opens the question. Nothing is redacted by it
  std::function<void(const HarnessFilesAsked&)> ask;
};

// Whether there is anything to say of them, and the row that leads to them.
bool HasHarnessFiles(const urnet::SidecarPrivacySnapshot& now);
kit::Row HarnessFilesRow(const urnet::SidecarPrivacySnapshot& now, std::function<void()> open);

// All of them. `busy`: something is on its way, so the files stay and their buttons wait.
std::vector<kit::Item> HarnessFilesItems(const PrivacySnapshot& snapshot, bool busy, const HarnessFilesActs& acts);

// Whether the question is still of what stands there now: the file may be another one once
// the reading moved on.
bool StillAsks(const PrivacySnapshot& snapshot, bool busy, const std::optional<HarnessFilesAsked>& asked);
// The question, whose yes runs `redact`. Nullopt where there is nothing to ask of.
std::optional<SheetParts> HarnessFilesQuestion(const PrivacySnapshot& snapshot, const HarnessFilesAsked& asked,
                                               std::function<void()> redact);

// To look at with no account.
void SampleHarnessFiles(urnet::SidecarPrivacySnapshot& now);

}  // namespace urnw::sidecar::settings
