// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/MigrationBar.h"

#include <optional>

#include "PageContext.h"
#include "Sidecar/Areas/Storage/StorageLines.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/RelativeDay.h"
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
  if (bar.kind_id == "outside") return Say("migration_bar_outside", size);
  if (bar.kind_id == "skipped") {
    std::wstring names;
    for (const std::string& name : bar.skipped_repo_names.value_or(urnet::StringList{})) {
      if (!names.empty()) names += L", ";
      names += InSentence(name);
    }
    return Say("migration_bar_skipped", names, holder);
  }
  if (bar.kind_id == "countdown") {
    return Say("migration_bar_countdown", holder, std::wstring(RelativeDayText(bar.days_left)));
  }
  if (bar.kind_id == "plan_end" || bar.kind_id == "offer") {
    // that the plan ended, and what happens to the files; or how much can move to it, and from where
    std::wstring line;
    for (const urnet::SidecarStorageLine& each : ValuesOf(bar.lines)) {
      const kit::hstring words = storage::LineText(each);
      if (words.empty()) continue;
      if (!line.empty()) line += L"\n";
      line += words;
    }
    return kit::hstring{line};
  }
  if (bar.kind_id == "ends") return Say("migration_bar_ends", std::wstring(RelativeDayText(bar.days_left)));
  return {};
}

const char* ActionKeyOf(std::string_view actionId) {
  if (actionId == "move") return "migration_bar_move";
  if (actionId == "open") return "migration_bar_open";
  if (actionId == "review") return "migration_bar_review";
  return nullptr;
}

}  // namespace

MigrationBar::MigrationBar(Act act) : act_(std::move(act)) {}

void MigrationBar::Show(const urnet::SidecarShellBar& bar) {
  line_.Say(LineOf(bar), bar.kind_id);
  // the same word opens another page for another kind
  const std::string action = bar.kind_id + "/" + bar.action_id;
  if (action_ == action) return;
  action_ = action;
  const char* label = ActionKeyOf(bar.action_id);
  const bool ofOffer = bar.kind_id == "offer";
  line_.SetAction(label ? std::optional(kit::Action{.label = pages::Loc(label),
                                                    .run =
                                                        [act = act_, screenId = bar.screen_id, ofOffer] {
                                                          act(screenId, ofOffer);
                                                        }})
                        : std::nullopt);
}

}  // namespace urnw::sidecar
