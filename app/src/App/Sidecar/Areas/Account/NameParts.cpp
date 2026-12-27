// What the pages of a network's name have in common (Names.h).
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "PageContext.h"
#include "Sidecar/Areas/Account/Names.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Core/NameWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Links.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::account {

using kit::hstring;
using pages::Loc;

namespace {

std::wstring DateIn(int64_t atMillis) { return InSentence(DayText(atMillis)); }

}  // namespace

Route ReportOf(const std::string& networkName, const char* place) {
  // a name has no space
  return {kNameReport, std::string(place) + " " + networkName};
}

kit::Action ReportNameAction(const ScreenContext& context, const std::string& networkName, const char* place) {
  return {.label = Loc("name_report"),
          .run = [open = context.open, route = ReportOf(networkName, place)] { open(route); }};
}

kit::Item NameClaimedItem(const urnet::SidecarNameNotice& notice, const ScreenContext& context) {
  const hstring when = notice.state_id == urnet::SidecarNameClaimWaiting
                           ? Say("name_notice_waiting", DateIn(notice.move_at_millis))
                           : Loc(notice.objected ? "name_notice_objected" : "name_notice_person");
  return {.key = "name-claimed",
          .part = kit::Attention{.title = Say("name_notice_title", InSentence(notice.name)),
                                 .text = when,
                                 .actions = {{.label = Loc("bot_thr_review"),
                                              .run = [open = context.open] { open({kName, ""}); }}}}};
}

hstring ChangedHands(int64_t changedAtMillis, const char* key) {
  return changedAtMillis == 0 ? hstring{} : Say(key, DateIn(changedAtMillis));
}

hstring NameErrorWords(const std::string& id, int64_t retryAtMillis) {
  const char* key = NameErrorKey(id);
  return key ? Say(key, DateIn(retryAtMillis)) : hstring{};
}

hstring NameReasonWords(const std::string& id, int64_t atMillis) {
  const char* key = NameReasonKey(id);
  return key ? Say(key, DateIn(atMillis)) : hstring{};
}

void AddNameBox(std::vector<kit::Item>& items, NameBox& box, bool enabled, std::function<void()> changed,
                std::function<void()> redraw) {
  // the caller's screen holds the box as long as it draws it
  NameBox* const held = &box;
  items.push_back({.key = "box",
                   .part = kit::Group{{{.key = "accept",
                                        .title = Loc("name_disclosure_accept"),
                                        .whole = true,
                                        .end = kit::End::Switch(box.accepted,
                                                                [held, changed](bool on) {
                                                                  held->accepted = on;
                                                                  changed();
                                                                }),
                                        .enabled = enabled},
                                       FoldRow("who-reads", Loc("name_disclosure_title"), box.open, [held, redraw] {
                                         held->open = !held->open;
                                         redraw();
                                       })}}});
  if (!box.open) return;
  static constexpr std::pair<const char*, const char*> kWords[] = {
      {"box-summary", "name_disclosure_summary"}, {"box-kept", "name_disclosure_kept"},
      {"box-agent", "name_disclosure_agent"},     {"box-person", "name_disclosure_person"},
      {"box-other", "name_disclosure_other_side"}, {"box-private", "name_disclosure_private"},
      {"box-law", "name_disclosure_law"},
  };
  for (const auto& [key, words] : kWords) items.push_back(WordsItem(key, Loc(words)));
}

kit::Item NameLinksField(const std::string& text, int64_t fill, bool enabled, const std::string& errorId,
                         std::function<void(std::string)> edited, std::function<void()> left) {
  const hstring wrong = NameErrorWords(errorId);
  return {.key = "links",
          .part = kit::Field{.label = Loc("name_links"),
                             .text = winrt::to_hstring(text),
                             .fill = fill,
                             .lines = 2,
                             .enabled = enabled,
                             .line = wrong.empty() ? Loc("name_links_line") : wrong,
                             .tone = wrong.empty() ? kit::Tone::Neutral : kit::Tone::Danger,
                             .exact = true,
                             .edited = std::move(edited),
                             .left = std::move(left)}};
}

void AddNameLinks(std::vector<kit::Item>& items, const std::string& key,
                  const std::optional<urnet::StringList>& links) {
  kit::Group group;
  for (const std::string& link : ValuesOf(links)) {
    group.rows.push_back({.key = key + "-" + std::to_string(group.rows.size()),
                          .title = NameText(link),
                          .whole = true,
                          .end = kit::End::Go(),
                          .press = [link] { OpenWritten(link); }});
  }
  if (!group.rows.empty()) items.push_back({.key = key, .part = std::move(group)});
}

}  // namespace urnw::sidecar::account
