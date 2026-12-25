// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/MigrationBar.h"

#include <algorithm>
#include <chrono>
#include <optional>

#include "PageContext.h"
#include "Sidecar/Shell/Words.h"
#include "Strings.h"

namespace urnw::sidecar {

namespace {

// "" for a kind this app has no words for, which then shows nothing.
kit::hstring LineOf(const urnet::SidecarShellBar& bar) {
  const std::wstring size = SizeInSentence(bar.byte_count);
  const std::wstring holder = InSentence(bar.holder_name);
  const std::wstring destination = InSentence(bar.destination_name);
  if (bar.kind_id == "waiting") {
    return SayCount("migration_bar_waiting", bar.repo_count, bar.repo_count, size, holder, destination);
  }
  if (bar.kind_id == "moving") {
    return Say("migration_bar_moving", destination, SizeInSentence(bar.moved_byte_count), size);
  }
  if (bar.kind_id == "skipped" && bar.skipped_repo_names && !bar.skipped_repo_names->empty()) {
    return Say("migration_bar_skipped", InSentence(bar.skipped_repo_names->front()), holder);
  }
  if (bar.kind_id == "countdown") {
    // part of a day is a day, as the sdk counts it for the balance's own notice
    constexpr int64_t kDayMillis = 24 * 60 * 60 * 1000;
    const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
    const int64_t days = std::max<int64_t>(1, (bar.ends_at_millis - now + kDayMillis - 1) / kDayMillis);
    return SayCount("compute_storage_delete_days", days, days);
  }
  return {};
}

const char* ActionKeyOf(std::string_view actionId) {
  if (actionId == "move") return "migration_bar_move";
  if (actionId == "open") return "migration_bar_open";
  if (actionId == "review") return "migration_bar_review";
  return nullptr;
}

}  // namespace

MigrationBar::MigrationBar(std::function<void(const std::string& screenId)> act) : act_(std::move(act)) {}

void MigrationBar::Show(const urnet::SidecarShellBar& bar) {
  line_.Say(LineOf(bar), bar.kind_id);
  if (actionId_ == bar.action_id) return;
  actionId_ = bar.action_id;
  const char* label = ActionKeyOf(bar.action_id);
  line_.SetAction(label ? std::optional(kit::Action{.label = pages::Loc(label),
                                                    .run = [act = act_, screenId = bar.screen_id] { act(screenId); }})
                        : std::nullopt);
}

}  // namespace urnw::sidecar
