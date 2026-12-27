// A case about a network's name (Names.h, N5): what it is about, what each side and the
// names team wrote, and what was decided. A side writes here while the case waits for it.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/Names.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Core/NameWords.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarNameCaseViewController;
using Snapshot = urnet::SidecarNameCaseSnapshot;
using Entry = urnet::SidecarNameCaseEntry;
using Decision = urnet::SidecarNameDecision;
using kit::hstring;
using pages::Loc;

// How few characters are left before their number shows.
constexpr int64_t kFewLeft = 200;

std::wstring DateIn(int64_t atMillis) { return InSentence(DayText(atMillis)); }
hstring WordsOr(const char* key) { return key ? Loc(key) : hstring{}; }

class NameCaseScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit NameCaseScreen(const ScreenContext& context) : ControllerScreen(context, Loc("name_cases")) {
    OpenWithoutSidecar([id = route().argument](const urnet::Api& api) {
      return api.openSidecarNameCaseViewController(id, "");
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    now_ = snapshot ? std::optional<Snapshot>(*snapshot) : std::nullopt;
    // what was sent stands among the entries now
    if (now_ && sent_ != now_->sent_version) {
      if (sent_ < now_->sent_version) {
        text_.clear();
        links_.clear();
        linksLeft_ = false;
        box_ = {};
        ++fill_;
      }
      sent_ = now_->sent_version;
    }
    Redraw();
  }

 private:
  void Redraw() {
    SetTitle(now_ && !now_->name.empty() ? Say("name_case_title", InSentence(now_->name)) : Loc("name_cases"));
    Show(Items());
  }

  std::vector<kit::Item> Items() {
    const Snapshot* now = now_ ? &*now_ : nullptr;
    std::vector<kit::Item> items;
    items.push_back(ReadItem(now, {.empty = std::wstring(Loc("name_case_none")),
                                   .failed = std::wstring(Loc("load_failed"))}));
    if (!now || !HasContent(*now)) return items;
    AddSaid(items, "error", NameErrorWords(now->error_id), kit::Tone::Danger);
    AddState(items, *now);
    AddEntries(items, *now);
    if (now->decision) AddDecision(items, "decision", Loc("name_case_decision"), *now->decision);
    if (now->appeal) {
      items.push_back({.key = "appeal-title", .part = kit::SectionTitle{Loc("name_case_appeal")}});
      if (const char* by = NameCaseByKey(now->appeal->by_id)) {
        items.push_back(NoteItem("appeal-by", FactsLine({Loc(by), DayText(now->appeal->time_millis)})));
      }
      if (!now->appeal->text.empty()) items.push_back(WordsItem("appeal-text", NameText(now->appeal->text)));
      if (now->appeal->decision) {
        AddDecision(items, "appeal-decision", Loc("name_case_decision"), *now->appeal->decision);
      }
    }
    AddTake(items, *now);
    AddWriting(items, *now);
    AddActs(items, *now);
    return items;
  }

  void AddState(std::vector<kit::Item>& items, const Snapshot& now) {
    if (const char* state = NameCaseStateKey(now.state_id, now.role_id)) {
      const int64_t by = now.state_id == urnet::SidecarNameCaseDeciding ? now.decide_by_millis : now.answer_by_millis;
      items.push_back(WordsItem("state", Say(state, DateIn(by))));
    }
    if (const char* ground = NameCaseGroundKey(now.ground_id)) {
      items.push_back(WordsItem("ground", Say(ground, InSentence(now.mark), InSentence(now.mark_office),
                                              InSentence(now.mark_number))));
    }
    if (!ValuesOf(now.links).empty()) {
      items.push_back({.key = "links-title", .part = kit::SectionTitle{Loc("name_case_links")}});
      AddNameLinks(items, "case-links", now.links);
    }
    if (!now.profile_token.empty()) {
      items.push_back({.key = "token", .part = kit::Group{{CopyRow("token", Loc("name_case_token_title"),
                                                                   NameText(now.profile_token),
                                                                   [this, text = now.profile_token] {
                                                                     Copy(NameText(text));
                                                                   })}}});
      items.push_back(NoteItem("token-line", Loc("name_case_token_line")));
    }
  }

  void AddEntries(std::vector<kit::Item>& items, const Snapshot& now) {
    if (now.size_id == "large") {
      items.push_back({.key = "search",
                       .part = kit::Search{.name = Loc("name_case_search"),
                                           .query = winrt::to_hstring(now.query),
                                           .changed = [this](std::string query) {
                                             Act([query = std::move(query)](const Controller& c) { c.setQuery(query); });
                                           }}});
      if (!now.query.empty() && ValuesOf(now.entries).empty()) {
        items.push_back(NoteItem("none-found", Say("search_none_found", InSentence(now.query))));
      }
    }
    for (const Entry& entry : ValuesOf(now.entries)) {
      const std::string key = "entry-" + entry.id;
      const char* stage = entry.starts_stage && now.size_id != "small" ? NameCaseStageKey(entry.stage_id) : nullptr;
      if (stage) items.push_back({.key = key + "-stage", .part = kit::SectionTitle{Loc(stage)}});
      const hstring by = FactsLine({WordsOr(NameCaseByKey(entry.by_id)), DateTimeText(entry.time_millis)});
      const hstring what = WordsOr(NameCaseEntryKey(entry.kind_id));
      items.push_back({.key = key, .part = kit::Group{{{.key = key,
                                                       .title = what.empty() ? by : what,
                                                       .whole = true,
                                                       .supporting = what.empty() ? hstring{} : by}}}});
      if (!entry.text.empty()) items.push_back(WordsItem(key + "-text", NameText(entry.text)));
      AddNameLinks(items, key + "-links", entry.links);
    }
  }

  static void AddDecision(std::vector<kit::Item>& items, const std::string& key, const hstring& title,
                          const Decision& decision) {
    items.push_back({.key = key + "-title", .part = kit::SectionTitle{title}});
    if (const char* outcome = NameCaseOutcomeKey(decision.outcome_id)) {
      items.push_back(WordsItem(key, Loc(outcome)));
    }
    if (!decision.reason.empty()) items.push_back(WordsItem(key + "-reason", NameText(decision.reason)));
    if (decision.move_at_millis != 0) {
      items.push_back(NoteItem(key + "-moves", Say("name_case_moves_on", DateIn(decision.move_at_millis))));
    }
  }

  void AddTake(std::vector<kit::Item>& items, const Snapshot& now) {
    if (now.take_by_millis == 0) return;
    if (!now.can_take) {
      items.push_back(
          WordsItem("take-by", Say("name_case_take_by", InSentence(now.name), DateIn(now.take_by_millis))));
      return;
    }
    const auto take = [this, name = now.name] {
      Ask({.title = Say("name_case_take_title", InSentence(name)),
           .text = Loc("name_case_take_line"),
           .action = {.label = Say("name_case_take", InSentence(name)),
                      .run = [this] { Act([](const Controller& c) { c.take(); }); }}});
    };
    items.push_back({.key = "take",
                     .part = kit::Actions{.actions = {{.label = Say("name_case_take", InSentence(now.name)),
                                                       .run = take,
                                                       .enabled = !now.working}},
                                          .primary = true}});
  }

  void AddWriting(std::vector<kit::Item>& items, const Snapshot& now) {
    if (now.writes_id.empty()) return;
    const bool appeal = now.writes_id == "appeal";
    const bool enabled = !now.working;
    const auto edited = [this] {
      Act([text = text_, links = links_, accepted = box_.accepted](const Controller& c) {
        c.setText(text, links, accepted);
      });
    };
    const bool inLinks = now.text_error_id == "link";
    const hstring wrong = inLinks ? hstring{} : NameErrorWords(now.text_error_id);
    items.push_back(
        {.key = "write-title", .part = kit::SectionTitle{Loc(appeal ? "name_case_appeal" : "name_case_answer")}});
    items.push_back(WordsItem("write-line", appeal ? Say("name_case_appeal_line", DateIn(now.appeal_by_millis))
                                                   : Loc("name_case_answer_line")));
    items.push_back({.key = "write",
                     .part = kit::Field{.label = Loc(appeal ? "name_case_appeal" : "name_case_answer"),
                                        .text = winrt::to_hstring(text_),
                                        .fill = fill_,
                                        .lines = 5,
                                        .enabled = enabled,
                                        .line = !wrong.empty()               ? wrong
                                                : now.left_over < kFewLeft ? CountText(now.left_over)
                                                                             : hstring{},
                                        .tone = wrong.empty() ? kit::Tone::Neutral : kit::Tone::Danger,
                                        .edited = [this, edited](std::string text) {
                                          text_ = std::move(text);
                                          edited();
                                        }}});
    items.push_back(NameLinksField(links_, fill_, enabled, inLinks && linksLeft_ ? now.text_error_id : std::string{},
                                   [this, edited](std::string links) {
                                     links_ = std::move(links);
                                     edited();
                                   },
                                   [this] {
                                     if (!std::exchange(linksLeft_, true)) Redraw();
                                   }));
    AddNameBox(items, box_, enabled, edited, [this] { Redraw(); });
    items.push_back({.key = "send",
                     .part = kit::Actions{
                         .actions = {{.label = Loc(appeal ? "name_case_send_appeal" : "name_case_send_answer"),
                                      .run =
                                          [this, writes = now.writes_id] {
                                            Act([writes](const Controller& c) { c.send(writes); });
                                          },
                                      .enabled = now.can_send && enabled,
                                      .busy = now.working}},
                         .primary = true}});
  }

  void AddActs(std::vector<kit::Item>& items, const Snapshot& now) {
    std::vector<kit::Action> acts;
    if (now.can_extend) {
      acts.push_back({.label = Loc("name_case_extend"),
                      .run = [this] { Act([](const Controller& c) { c.extend(); }); },
                      .enabled = !now.working});
    }
    if (now.can_withdraw) {
      acts.push_back({.label = Loc("name_case_withdraw"),
                      .run =
                          [this, name = now.name] {
                            Ask({.title = Say("name_case_withdraw_title", InSentence(name)),
                                 .text = Loc("name_case_withdraw_line"),
                                 .action = {.label = Loc("name_case_withdraw"), .run = [this] {
                                              Act([](const Controller& c) { c.withdraw(); });
                                            }, .danger = true}});
                          },
                      .danger = true,
                      .enabled = !now.working});
    }
    if (!acts.empty()) items.push_back({.key = "acts", .part = kit::Actions{std::move(acts)}});
  }

  std::optional<Snapshot> now_;
  // what the person writes; the snapshot has none of it
  std::string text_;
  std::string links_;
  // it is said what is wrong with them once the person has left them
  bool linksLeft_ = false;
  NameBox box_;
  int64_t fill_ = 1;
  int64_t sent_ = 0;
};

}  // namespace

void AddNameCase(Areas& areas) {
  areas.AddScreen(kNameCase, MakesScreen<NameCaseScreen>());

  const auto add = [&areas](const std::string& name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account, .detail = MakesSample<NameCaseScreen>(std::move(sample))});
  };
  constexpr int64_t kDay = 1'767'000'000'000;
  Snapshot sample;
  sample.read = SampleRead(urnet::SidecarReadContent);
  sample.id = "c1";
  sample.name = "northwind";
  sample.kind_id = "rights";
  sample.role_id = "holder";
  sample.state_id = "answering";
  sample.ground_id = "registered";
  sample.mark = "NORTHWIND";
  sample.mark_office = "EUIPO";
  sample.mark_number = "012345678";
  sample.links = urnet::StringList{"https://northwind.example/about"};
  sample.answer_by_millis = kDay;
  sample.size_id = "medium";
  sample.entries = urnet::SidecarNameCaseEntryList{{.id = "1",
                                                    .time_millis = kDay - 86'400'000,
                                                    .by_id = "other_side",
                                                    .kind_id = "opened",
                                                    .stage_id = "claim",
                                                    .starts_stage = true},
                                                   {.id = "2",
                                                    .time_millis = kDay - 80'000'000,
                                                    .by_id = "team",
                                                    .kind_id = "message",
                                                    .text = "Please link a page that shows how you use the name.",
                                                    .stage_id = "answer",
                                                    .starts_stage = true}};
  sample.writes_id = "answer";
  sample.left_over = 4'000;
  sample.can_extend = true;
  add("name-case", sample);
  sample.writes_id.clear();
  sample.can_extend = false;
  sample.role_id = "claimant";
  sample.state_id = "decided";
  sample.decision = urnet::SidecarNameDecision{
      .outcome_id = "upheld", .reason = "The mark is older than the name.", .time_millis = kDay, .move_at_millis = kDay};
  sample.take_by_millis = kDay;
  sample.can_take = true;
  add("name-case-decided", sample);
}

}  // namespace urnw::sidecar::account
