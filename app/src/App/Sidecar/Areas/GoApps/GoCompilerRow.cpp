// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/GoApps/GoCompilerRow.h"

#include <utility>

#include "Sidecar/Areas/GoApps/GoAppWords.h"

namespace urnw::sidecar::bot {

void GoCompilerRow::Draw(const Snapshot* snapshot) {
  shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
  redraw_();
}

void GoCompilerRow::AddTo(std::vector<kit::Item>& items) {
  if (!shown_ || shown_->kept_byte_count == 0) return;
  const kit::Action remove{.label = Loc("remove"),
                           .run =
                               [this] {
                                 if (holder_) holder_->Act([](const Controller& c) { c.remove(); });
                               },
                           .danger = true,
                           .enabled = shown_->can_remove};
  // Remove asks nothing first: the next build puts it back
  items.push_back({.key = "go-compiler",
                   .part = kit::Group{{{.key = "go-compiler",
                                        .title = Loc("go_app_compiler"),
                                        .supporting = SizeText(shown_->kept_byte_count),
                                        .end = shown_->removing ? kit::End::Busy(remove.label) : kit::End::Act(remove)}}}});
  AddSaid(items, "go-compiler-problem", GoCompilerProblemWords(*shown_), kit::Tone::Danger);
  items.push_back({.key = "go-compiler-note", .part = kit::Note{Loc("go_app_compiler_note")}});
}

}  // namespace urnw::sidecar::bot
