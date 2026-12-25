// Rules (Mail tools > Rules): what a model on this device does with the person's mail by
// itself. A rule is turned on from the page that shows what it would do today.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <string>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

using Rules = urnet::SidecarMailRulesViewController;
using RulesSnapshot = urnet::SidecarMailRulesSnapshot;
using Rule = urnet::SidecarMailRule;
using Preview = urnet::SidecarMailRulePreview;
using Sender = urnet::SidecarMailRuleSender;

std::wstring Count(int64_t count) { return std::wstring{CountText(count)}; }

// Why the rule doesn't run on this device, "" where it does. It stands on a rule that is
// on too, which then runs on the person's other devices.
hstring NotHereText(const Rule& rule) {
  if (rule.not_here_id.empty() || rule.not_here_id == urnet::SidecarMailRuleModelUnread) return {};
  if (rule.on) return Loc("burner_rule_no_model_on");
  // the row that downloads one says it
  if (rule.not_here_id == urnet::SidecarMailRuleModelNotReady) return {};
  return Loc("burner_rule_no_model");
}

class RulesScreen final : public ControllerScreen<Rules, RulesSnapshot> {
 public:
  explicit RulesScreen(const ScreenContext& context) : ControllerScreen(context, Loc("burner_rules")) {}

  void Connect() {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openMailRulesViewController(api); });
  }

  void Draw(const RulesSnapshot* snapshot) override {
    if (!snapshot) {
      senders_ = {};
      CloseInner();
      Show({ReadItem(nullptr, {})});
      return;
    }
    ReadWords words;
    words.empty = words.failed = Localized("load_failed");
    std::vector<kit::Item> items;
    if (!snapshot->preview) AddError(items, *snapshot);
    items.push_back(ReadItem(snapshot, words));
    if (HasContent(*snapshot)) {
      for (const Rule& rule : ValuesOf(snapshot->rules)) AddRule(items, rule);
    }
    Show(std::move(items));
    DrawPreview(*snapshot);
  }

 private:
  // One rule: its switch, what it did, and under it what it does and never does.
  void AddRule(std::vector<kit::Item>& items, const Rule& rule) {
    const char* name = RuleNameKey(rule.id);
    if (!name) return;
    const std::string key = "rule:" + rule.id;
    kit::Row row{.key = rule.id, .title = Loc(name), .whole = true};
    if (rule.on) {
      row.supporting = FactsLine(
          {rule.today_count == 0 ? hstring{} : SayCount("burner_rule_today", rule.today_count, Count(rule.today_count)),
           rule.last_run_millis == 0 ? hstring{}
                                     : Say("burner_rule_last_run", InSentence(AgoText(rule.last_run_millis)))});
    }
    row.end = rule.working ? kit::End::Busy(row.title) : kit::End::Switch(rule.on, [this, id = rule.id](bool on) {
      // turned on from its preview, with the lists that it would leave
      Act([id, on](const Rules& rules) { on ? rules.preview(id) : rules.turnOff(id); });
    });
    row.enabled = rule.on ? rule.can_turn_off : rule.can_turn_on;
    std::vector<kit::Row> rows{std::move(row)};
    if (!rule.on && rule.can_turn_on) {
      // the lists it would leave, as the switch shows them
      rows.push_back({.key = key + ":lists",
                      .title = Loc("burner_rule_see_lists"),
                      .end = kit::End::Go(),
                      .press = [this, id = rule.id] { Act([id](const Rules& rules) { rules.preview(id); }); }});
    }
    if (0 < rule.done_count) {
      rows.push_back({.key = key + ":done",
                      .title = SayCount("burner_rule_done", rule.done_count, Count(rule.done_count)),
                      .end = kit::End::Go(),
                      .press = [this] { context().open({place::kBlocked, urnet::SidecarMailBlockedFilterRule}); }});
    }
    if (rule.can_get_model) {
      rows.push_back({.key = key + ":model",
                      .title = Loc("burner_rule_get_model"),
                      .end = kit::End::Go(),
                      .press = [this] { context().follow(Section::Account, {{"settings"}, {"models"}}); }});
    }
    items.push_back({.key = key, .part = kit::Group{std::move(rows)}});
    const auto note = [&items, &key](const char* part, const hstring& words) {
      if (!words.empty()) items.push_back({.key = key + part, .part = kit::Note{words}});
    };
    if (rule.not_here_id == urnet::SidecarMailRuleModelUnread) {
      items.push_back(MessageItem(key + ":unread", Loc("burner_rule_model_unread"),
                                  kit::Action{.label = Loc("try_again"), .run = [this] { Refresh(); }}));
    }
    note(":here", NotHereText(rule));
    note(":does", Say("burner_rule_unopened_lists_line", Count(rule.message_min_count), Count(rule.window_days),
                      Count(rule.day_max_count)));
    note(":private", Loc("burner_rule_private"));
    note(":never", Loc("burner_rule_never"));
  }

  // The lists it would leave, each with a switch that keeps it for good, and the one
  // press that turns the rule on.
  void DrawPreview(const RulesSnapshot& snapshot) {
    if (!snapshot.preview) {
      senders_ = {};
      CloseInner();
      return;
    }
    const Preview& preview = *snapshot.preview;
    // every snapshot is taken, for its list is only what changed
    senders_.Take(preview.list, preview.rows);
    OpenInner(preview.rule_id, Loc("burner_rule_preview_title"),
              [this] { Act([](const Rules& rules) { rules.cancelPreview(); }); });
    std::vector<kit::Item> items;
    AddError(items, snapshot);
    items.push_back({.key = "line", .part = kit::Note{Loc("burner_rule_preview_line")}});
    if (preview.checked_count < preview.to_check_count) {
      items.push_back({.key = "checking",
                       .part = kit::Note{Say("burner_rule_checking", Count(preview.checked_count),
                                             Count(preview.to_check_count))}});
    }
    ReadWords words;
    words.empty = Localized("burner_rule_none_today");
    words.failed = Localized("load_failed");
    kit::Item read = PartReadItem("preview-read", preview.read, words);
    std::get<kit::Read>(read.part).skeletonRowCount = 5;
    items.push_back(std::move(read));
    std::vector<kit::Row> rows;
    for (const auto& sender : senders_.rows()) rows.push_back(SenderRow(*sender, !preview.working));
    if (!rows.empty()) {
      items.push_back({.key = "lists", .part = kit::Group{std::move(rows)}});
      AddMore(items, "more", senders_.end(), [this] { Act([](const Rules& rules) { rules.loadMore(); }); });
    }
    if (0 < preview.today_count) {
      items.push_back({.key = "today",
                       .part = kit::Note{SayCount("burner_rule_today", preview.today_count, Count(preview.today_count))}});
    }
    items.push_back({.key = "after", .part = kit::Note{Loc("burner_rule_after")}});
    ShowInner(std::move(items));
    inner().SetFoot({{.label = preview.leave_count == 0 ? Loc("turn_on")
                                                       : SayCount("burner_rule_turn_on_count", preview.leave_count,
                                                                  Count(preview.leave_count)),
                      .run =
                          [this, id = preview.rule_id, version = preview.version] {
                            Act([id, version](const Rules& rules) { rules.turnOn(id, version); });
                          },
                      .enabled = preview.can_turn_on,
                      .busy = preview.working}});
  }

  kit::Row SenderRow(const Sender& sender, bool enabled) {
    const hstring name = NameText(sender.name);
    const hstring address = AddressText(sender.address);
    const hstring mail = SayCount("burner_rule_sender_line", sender.message_count, Count(sender.message_count),
                                  InSentence(DayText(sender.last_millis)));
    const hstring title = name.empty() ? address : name;
    return {.key = "list:" + sender.key,
            .title = title,
            // what the switch does, for one who hears it
            .spoken = FactsLine({title, Loc("burner_rule_leave")}),
            .supporting = name.empty() || address.empty() ? mail : address + L"\n" + mail,
            .end = kit::End::Switch(sender.leave,
                                    [this, key = sender.key](bool leave) {
                                      Act([key, leave](const Rules& rules) { rules.leave(key, leave); });
                                    }),
            .enabled = enabled};
  }

  // Why the last act was not done, until the person has read it.
  void AddError(std::vector<kit::Item>& items, const RulesSnapshot& snapshot) {
    if (snapshot.error_id.empty()) return;
    const bool changed = snapshot.error_id == urnet::SidecarMailRuleErrorChanged;
    items.push_back(bot::NoticeItem("error", Loc(changed ? "burner_rule_changed" : "burner_rule_failed"),
                                    kit::Tone::Caution, [this] { Act([](const Rules& rules) { rules.clearError(); }); }));
  }

  HeldList<Sender> senders_;
};

}  // namespace

ScreenPtr MakeRules(const ScreenContext& context) {
  auto screen = std::make_shared<RulesScreen>(context);
  screen->Connect();
  return screen;
}

ScreenPtr PreviewRules(const ScreenContext& context, const std::string& rules) {
  auto screen = std::make_shared<RulesScreen>(context);
  screen->ShowSample(SnapshotOf<RulesSnapshot>(rules).value_or(RulesSnapshot{}));
  return screen;
}

}  // namespace urnw::sidecar::burner
