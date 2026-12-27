// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/SessionAccess.h"

#include <utility>

#include "Sidecar/Areas/Account/SharedSessionWords.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamRepositoryWords.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Core/SharedSessionWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::bot {

using Access = urnet::SidecarTeamAgentAccess;
using Answer = urnet::SidecarTeamAgentWaitingAnswer;
using Page = urnet::SidecarTeamAgentPage;

namespace {

const Page* PageOf(const AccessSnapshot* now, const std::string& name) {
  return now && now->page && now->page->name == name ? &*now->page : nullptr;
}

// The person, or where the network has no address for them, their device.
hstring WhoText(const std::string& personName, const std::string& deviceName) {
  return personName.empty() && !deviceName.empty() ? NameText(deviceName) : account::PersonName(personName);
}

// The whole answer, to the letter as it would go out. Neither button is the page's own, and
// nothing goes by itself.
void AddAnswer(std::vector<kit::Item>& items, const Answer& answer, const ActOnAccess& act) {
  const std::string key = "answer-" + answer.id;
  const std::wstring person = account::TeammateIn(answer.person_name, {});
  const bool working = answer.is_sending || answer.is_keeping;
  kit::Attention card{.title = Say("agent_access_answer_ready", InSentence(answer.agent_name), person),
                      .text = Paragraphs({Loc("agent_access_task"), account::QuotedText(answer.task_text)}),
                      .command = winrt::to_hstring(answer.text),
                      .equal = true};
  card.actions.push_back({.label = Loc("agent_access_answer_keep"),
                          .run = [act, id = answer.id] {
                            act([id](const AccessController& c) { c.keepAnswer(id); });
                          },
                          .enabled = !working,
                          .busy = answer.is_keeping});
  const char* blocked = SessionAnswerBlockedKey(answer.blocked_id);
  // one that can't be sent leaves only the other
  if (answer.blocked_id.empty()) {
    card.actions.push_back({.label = Say("agent_access_answer_send", person),
                            .run = [act, id = answer.id] {
                              act([id](const AccessController& c) { c.sendAnswer(id); });
                            },
                            .enabled = answer.can_send && !working,
                            .busy = answer.is_sending});
  }
  items.push_back({.key = key, .part = std::move(card)});
  if (blocked) {
    AddSaid(items, key + "-blocked", Loc(blocked), kit::Tone::Caution);
  } else if (answer.until_millis != 0) {
    items.push_back(account::NoteItem(
        key + "-until", Say("agent_access_answer_until", InSentence(DateTimeText(answer.until_millis)))));
  }
}

kit::Row AccessRow(const Access& access, const ActOnAccess& act) {
  std::vector<hstring> lines{
      FactsLine({account::SessionLevelText(access.level_id), account::AccessEndText(access.until_millis)})};
  if (access.level_id == urnet::SidecarAgentLevelPrompt) {
    lines.push_back(Say("agent_access_spent_of", InSentence(access.spent_text), InSentence(access.limit_text)));
  }
  if (access.is_working) lines.push_back(Loc("agent_access_works_for_them"));
  return {.key = "access-" + access.key,
          .title = WhoText(access.person_name, access.device_name),
          .whole = true,
          .supporting = RowLines(lines),
          // it stays until the sdk says that it ended
          .end = kit::End::Act({.label = Loc("repo_access_end"),
                                .run = [act, key = access.key] {
                                  act([key](const AccessController& c) { c.askEnd(key); });
                                },
                                .danger = true,
                                .enabled = !access.is_ending,
                                .busy = access.is_ending})};
}

// The switch, or why it isn't there: nothing where the sdk has no reason to say.
void AddShown(std::vector<kit::Item>& items, const Page& page, const ActOnAccess& act) {
  const auto title = [&items] {
    items.push_back({.key = "access-title", .part = kit::SectionTitle{Loc("approval_field_access")}});
  };
  if (!page.can_show) {
    if (page.show_reason_id == urnet::SidecarAgentShowClosed) {
      title();
      items.push_back(account::WordsItem("access-cant-show", Loc("agent_access_rules_closed")));
    }
    return;
  }
  const hstring name = Loc("agent_access_for_team");
  kit::Row row{.key = "shown",
               .title = name,
               .whole = true,
               .supporting = Loc(page.shown ? "agent_access_for_team_on" : "agent_access_for_team_off")};
  row.end = page.is_changing ? kit::End::Busy(name) : kit::End::Switch(page.shown, [act](bool on) {
    act([on](const AccessController& c) { c.setShown(on); });
  });
  title();
  items.push_back({.key = "access-shown", .part = kit::Group{{std::move(row)}}});
  if (!page.is_copied) return;
  // Another maker's harness: the Team works on a copy, which showing it makes. That stands whole
  // under the switch before it is turned on.
  std::vector<hstring> copy{Say("agent_access_copy_yours", account::HarnessIn(page.harness_name))};
  if (!page.folder.empty()) {
    copy.push_back(Say("agent_access_copy_folder", InSentence(page.folder)));
  } else if (!page.shown) {
    // while it is shown, the number of copied files says what there is: the session may be over
    copy.push_back(Loc("agent_access_copy_no_folder"));
  }
  items.push_back(account::NoteItem("access-copy", RowLines(copy)));
  if (!page.shown) return;
  std::vector<hstring> copied{Say("agent_access_copy_files", page.copied_file_count)};
  if (0 < page.left_out_file_count) copied.push_back(Say("agent_access_copy_left_out", page.left_out_file_count));
  items.push_back(account::NoteItem("access-copied", RowLines(copied)));
}

}  // namespace

void AddSessionAnswers(std::vector<kit::Item>& items, const AccessSnapshot* now, const std::string& name,
                       const ActOnAccess& act) {
  const Page* page = PageOf(now, name);
  if (!page) return;
  account::AddSharedSessionNotice(items, now->notice,
                                  [act] { act([](const AccessController& c) { c.dismissNotice(); }); });
  if (page->read_id != urnet::SidecarReadContent || !page->can_manage) return;
  for (const Answer& answer : ValuesOf(page->answers)) AddAnswer(items, answer, act);
}

void AddSessionAccess(std::vector<kit::Item>& items, const AccessSnapshot* now, const std::string& name,
                      const ActOnAccess& act) {
  const Page* page = PageOf(now, name);
  if (!page) return;
  if (page->read_id == urnet::SidecarReadLoading) {
    items.push_back({.key = "access-reading", .part = kit::Read{.skeletonRowCount = 1}});
    return;
  }
  if (page->read_id != urnet::SidecarReadContent) return;
  if (!page->can_manage) {
    // it runs on another device of the person, where all of this is done
    if (page->answered_on_name.empty()) return;
    items.push_back({.key = "access-title", .part = kit::SectionTitle{Loc("approval_field_access")}});
    items.push_back({.key = "access-elsewhere",
                     .part = kit::Group{{{.key = "elsewhere",
                                          .title = Loc("agent_access_for_team"),
                                          .whole = true,
                                          .supporting = Say("repo_access_error_elsewhere",
                                                            InSentence(NameText(page->answered_on_name)))}}}});
    return;
  }
  AddShown(items, *page, act);
  // also where the Team can't see it: what was given can always end
  items.push_back({.key = "who-title", .part = kit::SectionTitle{Loc("repo_access_who")}});
  kit::Group people;
  for (const Access& access : ValuesOf(page->access)) people.rows.push_back(AccessRow(access, act));
  if (people.rows.empty()) {
    items.push_back(account::NoteItem("nobody", Loc("repo_access_nobody")));
  } else {
    items.push_back({.key = "who", .part = std::move(people)});
  }
}

void ShowSessionAccessEnd(SheetSlot& slot, const kit::FrameworkElement& over, const ScreenContext& context,
                          const AccessSnapshot* now, const std::string& name, const ActOnAccess& act) {
  const Page* page = PageOf(now, name);
  if (!page || page->read_id != urnet::SidecarReadContent || !page->can_manage || !now->end || now->end->is_own_access) {
    slot.Close();
    return;
  }
  SheetParts parts{
      .title = Say("agent_access_end_title", account::TeammateIn(now->end->person_name, now->end->device_name))};
  parts.items.push_back(account::WordsItem("line", Loc("agent_access_end_line")));
  parts.action = {.label = Loc("repo_access_end"),
                  .run = [act, id = now->end->id] { act([id](const AccessController& c) { c.confirmEnd(id); }); },
                  .danger = true};
  slot.Show(over, context, std::move(parts), [act] { act([](const AccessController& c) { c.cancelEnd(); }); });
}

AccessSnapshot SampleSessionAccess(const std::string& name) {
  constexpr int64_t kUntil = 1'798'300'000'000;
  AccessSnapshot sample;
  sample.read = SampleRead(urnet::SidecarReadContent);
  Page page;
  page.name = name;
  page.agent_id = "019b5a11-7c1e";
  page.harness_name = "URnetwork";
  page.read_id = urnet::SidecarReadContent;
  page.can_manage = page.can_show = page.shown = true;
  Access works;
  works.key = "1";
  works.person_name = "somebody.with-a-very-long-address@design.northwind.example";
  works.device_name = "render-server";
  works.level_id = urnet::SidecarAgentLevelPrompt;
  works.until_millis = kUntil;
  works.spent_text = "$2.35";
  works.limit_text = "$10";
  works.is_working = true;
  Access looks;
  looks.key = "2";
  looks.device_name = "office-desktop";
  looks.level_id = urnet::SidecarAgentLevelLook;
  looks.until_millis = kUntil;
  page.access = urnet::SidecarTeamAgentAccessList{works, looks};
  sample.page = std::move(page);
  return sample;
}

AccessSnapshot SampleSessionAnswer(const std::string& name) {
  AccessSnapshot sample = SampleSessionAccess(name);
  Answer answer;
  answer.id = "a1";
  answer.agent_name = name;
  answer.person_name = "sam@northwind.example";
  answer.task_text = "Why does the build make the first picture twice?";
  answer.text =
      "The picture on the first page is made twice, once for each size.\n\nI changed build/pictures.go so that the "
      "small one is cut from the large one. The whole build takes 40 seconds less.";
  answer.until_millis = 1'798'300'000'000;
  answer.can_send = true;
  sample.page->answers = urnet::SidecarTeamAgentWaitingAnswerList{answer};
  return sample;
}

}  // namespace urnw::sidecar::bot
