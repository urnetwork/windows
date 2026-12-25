// Blocked senders (B25): what the person decided about each sender, with its way back.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <string>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

using BlockedMail = urnet::SidecarMailBlockedViewController;
using BlockedSnapshot = urnet::SidecarMailBlockedSnapshot;
using Decision = urnet::SidecarMailBlocked;

class BlockedScreen final : public ControllerScreen<BlockedMail, BlockedSnapshot> {
 public:
  explicit BlockedScreen(const ScreenContext& context) : ControllerScreen(context, Loc("burner_cleanup_history")) {}

  void Connect() {
    Open([filter = route().argument](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      BlockedMail blocked = sidecar.openMailBlockedViewController(api);
      if (blocked && !filter.empty()) blocked.show(filter);
      return blocked;
    });
  }

  void Draw(const BlockedSnapshot* snapshot) override {
    if (!snapshot) {
      opened_.clear();
      sheet_.Close();
      Show({ReadItem(nullptr, {})});
      return;
    }
    // every snapshot is taken, for its list is only what changed
    rows_.Take(snapshot->list, snapshot->rows);
    oldest_ = ValuesOf(snapshot->oldest);
    canChange_ = snapshot->can_change;
    ReadWords words;
    words.empty = Localized("burner_cleanup_empty");
    words.failed = Localized("load_failed");
    kit::Item read = ReadItem(snapshot, words);
    std::get<kit::Read>(read.part).skeletonRowCount = 6;
    std::vector<kit::Item> items{std::move(read)};
    if (HasContent(*snapshot)) AddDecisions(items, *snapshot);
    Show(std::move(items));
    DrawDecision();
  }

 private:
  void AddDecisions(std::vector<kit::Item>& items, const BlockedSnapshot& snapshot) {
    items.push_back({.key = "capacity",
                     .part = kit::Note{snapshot.full ? Loc("burner_cleanup_limit")
                                                     : Say("burner_cleanup_capacity",
                                                           std::wstring{CountText(snapshot.blocked_count)})}});
    std::vector<kit::Row> oldest;
    for (const Decision& decision : oldest_) oldest.push_back(RowOf(decision, "oldest:"));
    if (!oldest.empty()) items.push_back({.key = "oldest", .part = kit::Group{std::move(oldest)}});
    if (snapshot.can_search) {
      items.push_back({.key = "search",
                       .part = kit::Search{.name = Loc("burner_search_title"),
                                           .query = winrt::to_hstring(snapshot.query),
                                           .changed = [this](std::string query) {
                                             Act([query](const BlockedMail& mail) { mail.search(query); });
                                           }}});
      AddFilters(items, snapshot);
    }
    std::vector<kit::Row> rows;
    for (const auto& decision : rows_.rows()) rows.push_back(RowOf(*decision, "sender:"));
    if (!rows.empty()) items.push_back({.key = "rows", .part = kit::Group{std::move(rows)}});
    AddMore(items, "more", rows_.end(), [this] { Act([](const BlockedMail& mail) { mail.loadMore(); }); });
  }

  void AddFilters(std::vector<kit::Item>& items, const BlockedSnapshot& snapshot) {
    const auto counted = [](const char* key, int64_t count) { return Loc(key) + L" " + CountText(count); };
    // a filter's key is not "", which is that of all
    const auto filter = [&snapshot](const char* id, const hstring& label) {
      return kit::Filter{std::string("filter:") + id, label, snapshot.filter == id};
    };
    std::vector<kit::Filter> filters{
        filter(urnet::SidecarMailBlockedFilterAll, Loc("burner_all")),
        filter(urnet::SidecarMailBlockedFilterBlocked, counted("blocked", snapshot.blocked_count)),
        filter(urnet::SidecarMailBlockedFilterKept, counted("burner_cleanup_kept", snapshot.kept_count)),
        filter(urnet::SidecarMailBlockedFilterUnblocked, counted("burner_cleanup_unblocked", snapshot.unblocked_count))};
    if (0 < snapshot.rule_count) {
      filters.push_back(filter(urnet::SidecarMailBlockedFilterRule, counted("burner_rule_filter", snapshot.rule_count)));
    }
    items.push_back(
        {.key = "filters",
         .part = kit::Filters{
             .filters = std::move(filters),
             .toggled = [this](const std::string& key, bool on) {
               // the one that is on goes off: all
               const std::string id = on ? key.substr(key.find(':') + 1) : urnet::SidecarMailBlockedFilterAll;
               Act([id](const BlockedMail& mail) { mail.setFilter(id); });
             }}});
  }

  kit::Row RowOf(const Decision& decision, const char* card) {
    const bool running = IsRunning(decision.task);
    return {.key = card + decision.key,
            .title = AddressText(decision.name),
            .supporting = FactsLine({WordsOf(DecisionKey(decision.state)), RuleText(decision),
                                     WordsOf(UnsubscribeFailureKey(decision.failure_id)),
                                     ChangeTaskText(decision.task)}),
            .end = running ? kit::End::Busy(Loc("burner_cleanup_unblock")) : kit::End::Go(),
            .press = [this, key = decision.key] {
              opened_ = key;
              DrawDecision();
            }};
  }

  // The rule that decided it, "" for the person.
  static hstring RuleText(const Decision& decision) {
    const char* name = RuleNameKey(decision.rule_id);
    return name ? Say("burner_rule_by", InSentence(Loc(name))) : hstring{};
  }

  const Decision* Find(const std::string& key) const {
    for (const auto& decision : rows_.rows()) {
      if (decision->key == key) return decision.get();
    }
    for (const Decision& decision : oldest_) {
      if (decision.key == key) return &decision;
    }
    return nullptr;
  }

  // What was decided about one sender and, before a list is unblocked, that it may not
  // send again by itself.
  void DrawDecision() {
    const Decision* found = opened_.empty() ? nullptr : Find(opened_);
    if (!found) {
      CloseDecision();
      return;
    }
    const Decision decision = *found;
    std::vector<kit::Item> items;
    items.push_back({.key = "facts",
                     .part = kit::Note{FactsLine(
                         {WordsOf(SenderKindKey(decision.kind)), WordsOf(DecisionKey(decision.state)),
                          0 < decision.time_millis ? MailTime(decision.time_millis, {}) : hstring{}})}});
    if (!decision.failure_id.empty()) {
      items.push_back({.key = "failure", .part = kit::Note{WordsOf(UnsubscribeFailureKey(decision.failure_id))}});
    }
    if (const hstring rule = RuleText(decision); !rule.empty()) {
      items.push_back({.key = "rule", .part = kit::Note{rule}});
    }
    if (decision.kept) items.push_back({.key = "kept", .part = kit::Note{Loc("burner_rule_kept")}});
    if (decision.can_unblock && decision.kind == "list") {
      items.push_back({.key = "warning", .part = kit::Note{Loc("burner_cleanup_warning")}});
    }
    const bool running = IsRunning(decision.task);
    std::vector<kit::Action> ways;
    if (!decision.change_to.empty()) {
      ways.push_back({.label = WordsOf(ChoiceKey(decision.change_to)),
                      .run =
                          [this, to = JoinParts({decision.key, decision.change_to})] {
                            CloseDecision();
                            context().open({place::kChangeSender, to});
                          },
                      .enabled = canChange_ && !running});
    }
    if (!decision.unsubscribe_url.empty()) ways.push_back(PageAction("burner_cleanup_website", decision.unsubscribe_url));
    if (!decision.subscribe_url.empty() && (decision.can_unblock || decision.can_subscribe)) {
      ways.push_back(PageAction("burner_cleanup_subscribe", decision.subscribe_url));
    }
    if (!ways.empty()) items.push_back({.key = "ways", .part = kit::Actions{std::move(ways)}});
    kit::Action act;
    if (decision.can_unblock) {
      act = {.label = Loc("burner_cleanup_unblock"),
             .run =
                 [this, key = decision.key] {
                   CloseDecision();
                   Act([key](const BlockedMail& mail) { mail.unblock(key); });
                 },
             .enabled = canChange_ || running,
             .busy = running};
    } else if (decision.can_keep || decision.kept) {
      // nothing is blocked: the rules keep this list from now on, or may leave it again
      act = {.label = Loc(decision.kept ? "burner_rule_let" : "burner_rule_keep"),
             .run =
                 [this, key = decision.key, keep = !decision.kept] {
                   CloseDecision();
                   Act([key, keep](const BlockedMail& mail) { mail.keep(key, keep); });
                 },
             .enabled = canChange_ && !running};
    }
    sheet_.Show(root(), context(), AddressText(decision.name), std::move(items), std::move(act),
                [this] { opened_.clear(); });
  }

  // The list's own page, which is read before it is opened.
  kit::Action PageAction(const char* label, const std::string& url) {
    return {.label = Loc(label), .run = [this, url] {
              opened_.clear();
              sheet_.Close([this, url] {
                AskLink(context(), root().XamlRoot(), url, {}, [this](const hstring& text) { Copy(text); });
              });
            }};
  }

  void CloseDecision() {
    opened_.clear();
    sheet_.Close();
  }

  HeldList<Decision> rows_;
  std::vector<Decision> oldest_;
  bool canChange_ = false;
  // the sender whose sheet is open
  std::string opened_;
  SheetSlot sheet_;
};

}  // namespace

ScreenPtr MakeBlocked(const ScreenContext& context) {
  auto screen = std::make_shared<BlockedScreen>(context);
  screen->Connect();
  return screen;
}

ScreenPtr PreviewBlocked(const ScreenContext& context, const std::string& blocked) {
  auto screen = std::make_shared<BlockedScreen>(context);
  screen->ShowSample(SnapshotOf<BlockedSnapshot>(blocked).value_or(BlockedSnapshot{}));
  return screen;
}

}  // namespace urnw::sidecar::burner
