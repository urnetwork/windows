// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/LeftOpenScreen.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <optional>
#include <utility>
#include <variant>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/GitScreen.h"
#include "Sidecar/Areas/Bot/LeftOpenReview.h"
#include "Sidecar/Areas/Bot/RunCards.h"
#include "Sidecar/Areas/Bot/RunSheets.h"
#include "Sidecar/Areas/Bot/SwitchSheet.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarLeftOpenViewController;
using Snapshot = urnet::SidecarLeftOpenSnapshot;
using Row = urnet::SidecarLeftOpenRow;
using Item = urnet::SidecarLeftOpenItem;
using Effect = urnet::SidecarLeftOpenEffect;
using Deliveries = urnet::SidecarDeliveriesSnapshot;
using Git = urnet::SidecarGitSnapshot;
using Kept = urnet::SidecarKeptSnapshot;

// the page of one that is looked up, before its row is known
constexpr char kOpening[] = "opening";
constexpr char kReview[] = "\nreview";
constexpr char kWaiting[] = "waiting";
constexpr char kKept[] = "kept";
// the core's names in closed_by
constexpr char kClosedTakenBack[] = "taken_back";
constexpr char kClosedStarted[] = "started";

// What it is besides open; "" for that.
hstring StateWords(const Row& row) {
  if (row.state == urnet::SidecarLeftOpenStateFinishing) return Loc("bot_thr_finishing");
  if (row.state == urnet::SidecarLeftOpenStateGone) return Loc("bot_thr_lost");
  return {};
}

// How a waiting action that the person dropped ended: its request was taken back, or it
// had started before the drop came. Until the device it waits on says which, that this
// isn't confirmed. "" for all else.
hstring EndWords(const Row& row) {
  if (row.drop_unconfirmed) return Loc("bot_thr_drop_unconfirmed");
  if (row.state == urnet::SidecarLeftOpenStateDropped && row.closed_by == kClosedTakenBack) {
    return Loc("bot_thr_drop_taken");
  }
  if (row.state == urnet::SidecarLeftOpenStateFinished && row.closed_by == kClosedStarted) {
    return Loc("bot_thr_drop_late");
  }
  return {};
}

hstring GroupName(const urnet::SidecarLeftOpenGroup& group) {
  if (group.kind == urnet::SidecarLeftOpenWaiting) return Loc("bot_thr_waiting");
  if (group.kind == urnet::SidecarLeftOpenOthers) return Loc("bot_thr_others");
  if (group.kind == urnet::SidecarLeftOpenClosed) return Loc("bot_thr_closed");
  if (group.kind == urnet::SidecarLeftOpenDropped) return Loc("bot_thr_dropped");
  if (group.kind == urnet::SidecarLeftOpenBacklog) return Say("bot_thr_backlog", InSentence(group.repository));
  return group.repository.empty() ? Loc("plan_other") : NameText(group.repository);
}

hstring CountedName(const urnet::SidecarLeftOpenGroup& group, int64_t count) {
  return Say("bot_sessions_group_count", InSentence(GroupName(group)), CountIn(count));
}

// Its title is a sentence, where work has a name.
bool IsSentence(const Row& row) {
  return row.kind == urnet::SidecarLeftOpenQuestion || row.kind == urnet::SidecarLeftOpenProblem;
}

hstring ReportsWords(int64_t count) { return CountOf("bot_thr_run_reports", count); }

hstring OwnDevice(const std::string& name) { return name.empty() ? hstring{} : DeviceName(name); }

// What came of a decision whose review closed.
hstring OutcomeWords(const urnet::SidecarLeftOpenOutcome& outcome) {
  if (outcome.outcome_id != urnet::SidecarLeftOpenOutcomeDone) {
    return FactsLine({NameText(outcome.title), NothingDoneWords(outcome.outcome_id)});
  }
  const std::wstring title = InSentence(outcome.title);
  if (outcome.verb == urnet::SidecarLeftOpenDrop) return Say("bot_thr_done_drop", title);
  if (outcome.verb == urnet::SidecarLeftOpenRestore) return Say("bot_thr_done_restore", title);
  return Say("bot_thr_done_finish", title);
}

class LeftOpenScreen final : public ListScreen<Controller, Snapshot, Row> {
 public:
  explicit LeftOpenScreen(const ScreenContext& context, std::shared_ptr<RunLink> link = std::make_shared<RunLink>())
      : ListScreen(context, Loc("bot_thr_title"), Loc("something_went_wrong"),
                   {.row = [this](const Row& row) { return RowOf(row); },
                    .group = [](const Row& row) { return row.group_key; },
                    .title = [this](const Row& row) { return TitleOf(row.group_key); }},
                   {.atNewest = [this](bool at) { Act([at](const Controller& c) { c.setAtNewest(at); }); }}),
        finishAll_(page()),
        opener_(root(), context, std::move(link), [this](auto open, auto draw) -> RunOpener::Holder& {
          return Hold<urnet::SidecarSessionsViewController, urnet::SidecarSessionsSnapshot>(std::move(open),
                                                                                           std::move(draw));
        }) {
    LoadLook();
  }

  void OpenControllers() {
    Open(
        [query = query_, linked = std::make_shared<std::atomic<bool>>(false),
         argument = route().argument](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          Controller controller = sidecar.openLeftOpenViewController(api);
          if (!controller) return controller;
          // a new one is told what the page holds
          if (const std::string words = query->Get(); !words.empty()) controller.search("", words);
          // the thing of the link, once: the person can go back from it to the list
          const std::vector<std::string> link = IdsOf(argument);
          if (link.size() < 2 || linked->exchange(true)) return controller;
          if (link.size() == 2) {
            controller.openProblem(link[0], link[1]);
          } else {
            controller.openWork(link[0], link[1], link[2]);
          }
          return controller;
        },
        // the list is looked at, and not the run's line of it alone
        [](const Controller& controller) { controller.setLooking(true); });
    deliveriesHolder_ = &Hold<urnet::SidecarDeliveriesViewController, Deliveries>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openDeliveriesViewController(api); },
        [this](const Deliveries* snapshot) {
          deliveries_ = snapshot ? std::optional(*snapshot) : std::nullopt;
          ShowList(nullptr, Head());
        });
    Hold<urnet::SidecarGitViewController, Git>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openGitViewController(api); },
        [this](const Git* snapshot) {
          asksPerson_ = snapshot && snapshot->ask_person_id == urnet::SidecarGitAskPersonCommit;
          ShowList(nullptr, Head());
        });
    Hold<urnet::SidecarKeptViewController, Kept>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openKeptViewController(api); },
        [this](const Kept* snapshot) {
          TakeKept(snapshot);
          ShowList(nullptr, Head());
        });
  }

  // A preview with what else waits: the name for commits, and the unsaved work.
  void ShowWithWaits(const Snapshot& sample, const Kept& kept) {
    asksPerson_ = true;
    TakeKept(&kept);
    ShowSample(sample);
  }

  bool FocusRow(const Route& closed) override { return opener_.Return() || ListScreen::FocusRow(closed); }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    // the list holds the rows
    if (shown_) shown_->rows.reset();
    const bool all = shown_ && !Narrowed() && 1 < shown_->finish_count;
    finishAll_.Show(all ? kit::Action{.label = Say("bot_sessions_group_count", std::wstring(Loc("bot_thr_all")),
                                                   CountIn(shown_->finish_count)),
                                      .run = [this] { Act([](const Controller& c) { c.finishAll(""); }); }}
                        : kit::Action{});
    ShowList(snapshot, Head());
    ShowDetail();
  }

  // The review of a thing marks the thing's row.
  void Mark(const std::string& rowKey) override {
    const size_t end = rowKey.find('\n');
    ListScreen::Mark(end == std::string::npos ? rowKey : rowKey.substr(0, end));
  }

 private:
  static ReadWords Words(const Snapshot* now) {
    return {.empty = now ? std::wstring(LeftOpenWords(*now, false)) : std::wstring(),
            .failed = std::wstring(Loc("something_went_wrong")),
            .unavailable = std::wstring(Loc("sidecar_state_unavailable")),
            .notAllowed = std::wstring(Loc("sidecar_state_unavailable"))};
  }
  bool Narrowed() const { return !shown_->query.empty() || !shown_->group_key.empty(); }

  // ---- the list ----

  std::vector<kit::Item> Head() {
    std::vector<kit::Item> items;
    if (!shown_) return {ReadItem(nullptr, Words(nullptr))};
    const Snapshot& now = *shown_;
    if (now.outcome) {
      AddSaid(items, "outcome", OutcomeWords(*now.outcome),
              now.outcome->outcome_id == urnet::SidecarLeftOpenOutcomeDone ? kit::Tone::Good : kit::Tone::Danger);
    }
    AddDeliveries(items);
    AddWaits(items);
    if (HasContent(now)) {
      AddSearch(items);
      if (now.no_match) items.push_back(MessageItem("no-match", Loc("bot_agents_no_match")));
      AddBatches(items);
    }
    // what a run would send is left too, and the sdk's word doesn't cover it
    const bool holds = std::ranges::any_of(items, [](const kit::Item& item) { return item.key == kWaiting; });
    // that unsaved work is left, its own row says
    const bool said = std::ranges::any_of(items, [](const kit::Item& item) { return item.key == kKept; });
    kit::Item read = ReadItem(&now, Words((holds && now.nothing_left) || (said && OnlyKeptWork(now)) ? nullptr : &now));
    // nothing to check, and nobody knows whether something else is left: only that the
    // read is old, where it is
    if (ReadView& view = std::get<kit::Read>(read.part).view; view.body == ReadBody::Message && view.message.empty()) {
      view.body = ReadBody::Content;
    }
    items.push_back(std::move(read));
    return items;
  }

  // What a run would send though its review failed waits on the person too.
  void AddDeliveries(std::vector<kit::Item>& items) {
    std::vector<WaitingCard> cards;
    if (deliveries_ && !Narrowed()) {
      for (const auto& delivery : ValuesOf(deliveries_->deliveries)) {
        cards.push_back(DeliveryCard(delivery, acts_, [this, run = delivery.run_id] {
          opener_.Open(run, winrt::to_string(Loc("delivery_review_failed")));
        }));
      }
    }
    waiting_.Show(cards);
    if (cards.empty()) return;
    items.push_back({.key = kWaiting,
                     .part = kit::Custom{.make = [this] { return waiting_.root(); },
                                         .update = [](const kit::FrameworkElement&) {}}});
  }

  void TakeKept(const Kept* snapshot) {
    keptCount_ = snapshot ? snapshot->count : 0;
    keptFailed_ = snapshot && snapshot->read && snapshot->read->state == urnet::SidecarReadFailed;
  }

  // What waits beside the list and isn't counted in it: an agent's commit that needs the
  // person's name, and the folders whose work is on this computer only. Folders that
  // couldn't be read aren't none.
  void AddWaits(std::vector<kit::Item>& items) {
    if (Narrowed()) return;
    if (asksPerson_) {
      items.push_back({.key = "git-person",
                       .part = kit::Attention{.title = Loc("git_person_wait"),
                                              .text = Loc("git_person_wait_note"),
                                              .actions = {{.label = Loc("git_person_choose"), .run = [this] {
                                                             context().open({"T78", kGitPerson});
                                                           }}}}});
    }
    if (keptCount_ == 0 && !keptFailed_) return;
    items.push_back({.key = kKept,
                     .part = kit::Group{{{.key = "to-kept",
                                          .title = Loc("kept_title"),
                                          .supporting = keptFailed_ ? Loc("load_failed") : hstring{},
                                          .end = kit::End::Go(keptCount_ == 0 ? hstring{} : CountText(keptCount_)),
                                          .press = [this] { context().open({"T85", ""}); }}}}});
  }

  void AddSearch(std::vector<kit::Item>& items) {
    const Snapshot& now = *shown_;
    if (!now.can_search) return;
    items.push_back({.key = "search",
                     .part = kit::Search{.name = Loc("bot_thr_search"),
                                         .query = winrt::to_hstring(now.query),
                                         .changed = [this](std::string words) {
                                           query_->Set(words);
                                           Act([group = shown_->group_key, words](const Controller& c) {
                                             c.search(group, words);
                                           });
                                         }}});
    kit::Filters groups;
    for (const auto& group : ValuesOf(now.groups)) {
      groups.filters.push_back({group.key, CountedName(group, group.row_count), group.key == now.group_key});
    }
    groups.toggled = [this](const std::string& group, bool on) {
      Act([group = on ? group : std::string(), words = shown_->query](const Controller& c) { c.search(group, words); });
    };
    items.push_back({.key = "groups", .part = std::move(groups)});
  }

  // What can be done with a whole group at once, which is reviewed first. It takes all of
  // the group, so it is offered only while all of it is listed; the only group's is the
  // page's own.
  void AddBatches(std::vector<kit::Item>& items) {
    const Snapshot& now = *shown_;
    if (Narrowed()) return;
    kit::Group batches;
    for (const auto& group : ValuesOf(now.groups)) {
      kit::Action action;
      int64_t count = group.finish_count;
      if (group.can_drop_all) {
        count = group.row_count;
        action = {.label = Loc("bot_thr_drop"),
                  .run = [this, key = group.key] { Act([key](const Controller& c) { c.dropAll(key); }); }};
      } else if (1 < group.finish_count && group.finish_count < now.finish_count) {
        action = {.label = Loc("bot_thr_all"),
                  .run = [this, key = group.key] { Act([key](const Controller& c) { c.finishAll(key); }); }};
      } else {
        continue;
      }
      batches.rows.push_back(
          {.key = "batch-" + group.key, .title = CountedName(group, count), .end = kit::End::Act(std::move(action))});
    }
    if (!batches.rows.empty()) items.push_back({.key = "batches", .part = std::move(batches)});
  }

  hstring TitleOf(const std::string& groupKey) const {
    if (shown_) {
      for (const auto& group : ValuesOf(shown_->groups)) {
        if (group.key == groupKey) return CountedName(group, group.row_count);
      }
    }
    return {};
  }

  // One thing: its words, where it is, and since when it waits on the person.
  kit::Row RowOf(const Row& row) {
    kit::End end = kit::End::Go();
    if (row.amber && 0 < row.since_millis) {
      end = kit::End::Go(kit::Dot::Caution, AgoText(row.since_millis));
    } else if (0 < row.closed_millis) {
      end = kit::End::Go(AgoText(row.closed_millis));
    } else if (0 < row.since_millis) {
      end = kit::End::Go(AgoText(row.since_millis));
    }
    return {.key = row.key,
            .title = NameText(row.title),
            .titleLines = IsSentence(row) ? 2 : 0,
            .supporting = FactsLine({row.untrusted ? Loc("bot_thr_untrusted") : hstring{}, StateWords(row),
                                     EndWords(row),
                                     row.kind == urnet::SidecarLeftOpenProblem ? ReportsWords(row.run_count) : hstring{},
                                     NameText(row.branch), OwnDevice(row.device_name), NameText(row.from_name)}),
            .end = std::move(end),
            .press = [this, key = row.key] { Act([key](const Controller& c) { c.openItem(key); }); }};
  }

  // ---- one thing, and its review ----

  void ShowDetail() {
    const auto back = [this] { Act([](const Controller& c) { c.back(); }); };
    if (shown_ && shown_->review) {
      const urnet::SidecarLeftOpenReview& review = *shown_->review;
      if (!review_) {
        review_ = std::make_unique<LeftOpenReview>(
            [this](std::function<void(const Controller&)> act) { Act(std::move(act)); },
            [this] {
              if (review_) inner().SetFoot(review_->actions());
            });
      }
      OpenInner(review.item_key + kReview, LeftOpenVerb(review.verb, review.kind), back, review_->root());
      review_->Show(review);
      inner().SetFoot(review_->actions());
      return;
    }
    if (!shown_ || (!shown_->item && !shown_->opening && !shown_->gone)) {
      CloseInner();
      review_.reset();
      return;
    }
    const std::string key = shown_->item && shown_->item->row ? shown_->item->row->key : kOpening;
    OpenInner(key, Loc("bot_thr_title"), back);
    review_.reset();
    ShowInner(ItemParts());
  }

  std::vector<kit::Item> ItemParts() {
    if (!shown_->item || !shown_->item->row) {
      inner().SetFoot({});
      if (!shown_->opening) return {MessageItem("gone", Loc("bot_thr_gone"))};
      if (shown_->read && shown_->read->state == urnet::SidecarReadFailed) {
        return {MessageItem("failed", Loc("something_went_wrong"),
                            kit::Action{.label = Loc("retry"), .run = [this] { Refresh(); }})};
      }
      return {{.key = "opening", .part = kit::Read{.skeletonRowCount = 4}}};
    }
    const Item& item = *shown_->item;
    const Row& row = *item.row;
    std::vector<kit::Item> items;
    if (row.untrusted) AddSaid(items, "untrusted", Loc("bot_thr_untrusted"), kit::Tone::Caution);
    items.push_back({.key = "title", .part = kit::Words{NameText(row.title), kit::WordsUse::Heading}});
    items.push_back({.key = "facts", .part = FactsOf(item)});
    AddActions(items, row);
    if (row.kind == urnet::SidecarLeftOpenProblem && !ValuesOf(item.run_ids).empty()) {
      items.push_back({.key = "runs-title", .part = kit::SectionTitle{ReportsWords(row.run_count)}});
      kit::Group runs;
      for (const std::string& run : ValuesOf(item.run_ids)) {
        const hstring name = SessionName({}, run);
        runs.rows.push_back({.key = "run-" + run, .title = name, .end = kit::End::Go(), .press = [this, run, name] {
                               opener_.Open(run, winrt::to_string(name));
                             }});
      }
      items.push_back({.key = "runs", .part = std::move(runs)});
    }
    kit::Group paths;
    for (const std::string& path : ValuesOf(item.paths)) {
      paths.rows.push_back({.key = "path-" + path, .title = PathText(path), .whole = true});
    }
    if (!paths.rows.empty()) items.push_back({.key = "paths", .part = std::move(paths)});
    return items;
  }

  static kit::Facts FactsOf(const Item& item) {
    const Row& row = *item.row;
    kit::Facts facts;
    const auto add = [&facts](const hstring& label, const hstring& value) {
      if (!value.empty()) facts.facts.push_back({label, value});
    };
    add(Loc("bot_thr_why"), NameText(item.why));
    const bool open = row.closed_millis <= 0;
    add(Loc("next"), FactsLine({StateWords(row), open ? EndWords(row) : hstring{}, NameText(item.next)}));
    add(Loc("bot_thr_goes_on"), NameText(item.standing));
    if (0 < row.closed_millis) {
      const hstring end = EndWords(row);
      add(Loc("bot_agents_closed"), FactsLine({end.empty() ? NameText(item.closed) : end, AgoText(row.closed_millis)}));
    }
    if (row.can_restore) {
      add(Loc("bot_thr_restore"), Say("bot_thr_until", InSentence(DayText(row.restore_until_millis))));
    }
    add(Loc("programs_repository"), NameText(row.repository));
    add(Loc("templates_branch"), NameText(row.branch));
    add(Loc("bot_thr_folder"), PathText(item.worktree));
    add(Loc("device"), OwnDevice(row.device_name));
    add(Loc("bot_sessions_switch_from"), NameText(row.from_name));
    add(Loc("bot_thr_waiting"), AgoText(row.since_millis));
    return facts;
  }

  // What can be done with it is only what its fields say.
  void AddActions(std::vector<kit::Item>& items, const Row& row) {
    const std::string key = row.key;
    const std::string revision = row.revision;
    const auto act = [this, key, revision](void (Controller::*decide)(const std::string&, const std::string&) const) {
      return [this, key, revision, decide] {
        Act([key, revision, decide](const Controller& c) { (c.*decide)(key, revision); });
      };
    };
    std::vector<kit::Action> foot;
    if (row.page_id == urnet::SidecarLeftOpenPagePrivacy) {
      foot.push_back({.label = Loc("bot_thr_privacy"), .run = [this] { context().open({"privacy", ""}); }});
    } else if (row.page_id == urnet::SidecarLeftOpenPageEditor) {
      // one that is still the person's own draft of one file
      const std::vector<std::string>& paths = ValuesOf(shown_->item->paths);
      if (!row.untrusted && paths.size() == 1) {
        foot.push_back({.label = Loc("bot_thr_editor"),
                        .run = [this, argument = ArgumentOf({row.agent_id, paths.front(), key})] {
                          context().open({"T44", argument});
                        }});
      }
    } else if (row.can_restore) {
      foot.push_back({.label = Loc("bot_thr_restore"), .run = act(&Controller::restore)});
    } else if (row.can_finish) {
      foot.push_back({.label = LeftOpenVerb(urnet::SidecarLeftOpenFinish, row.kind), .run = act(&Controller::finish)});
    }
    if (row.can_drop) foot.push_back({.label = Loc("bot_thr_drop"), .run = act(&Controller::drop)});
    if (row.can_recommend) {
      items.push_back({.key = "recommended",
                       .part = kit::Actions{{{.label = Loc("bot_thr_recommended"),
                                              .run = act(&Controller::finishRecommended)}}}});
    }
    if (foot.empty() && !row.can_recommend && row.closed_millis <= 0) {
      items.push_back(MessageItem("held", Loc("sidecar_state_unavailable")));
    }
    inner().SetFoot(std::move(foot));
  }

  std::optional<Snapshot> shown_;  // without its rows
  std::optional<Deliveries> deliveries_;
  ControllerHolder<urnet::SidecarDeliveriesViewController, Deliveries>* deliveriesHolder_ = nullptr;
  const RunCardActs acts_{.deliveries = [this](std::function<void(const urnet::SidecarDeliveriesViewController&)> act) {
    if (deliveriesHolder_) deliveriesHolder_->Act(std::move(act));
  },
                         .request = [this](const std::string& text) {
                           request_.Show(root(), context(), RequestSheet(text), [] {});
                         }};
  bool asksPerson_ = false;
  int64_t keptCount_ = 0;
  bool keptFailed_ = false;
  const std::shared_ptr<KeptText> query_ = std::make_shared<KeptText>();
  PageAct finishAll_;
  WaitingCards waiting_;
  SheetSlot request_;
  std::unique_ptr<LeftOpenReview> review_;
  RunOpener opener_;
};

// ---- previews ------------------------------------------------------------------

int64_t Ago(int64_t hours) {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  return std::chrono::duration_cast<std::chrono::milliseconds>(now).count() - hours * 3'600'000;
}

Row SampleRow(const char* id, const char* group, const char* kind, const char* title, int64_t hours) {
  Row row;
  row.key = row.revision = id;
  row.version = 1;
  row.group_key = group;
  row.kind = kind;
  row.state = urnet::SidecarLeftOpenStateOpen;
  row.title = title;
  row.since_millis = Ago(hours);
  row.can_drop = true;
  return row;
}

urnet::SidecarLeftOpenGroup SampleGroup(const char* id, const char* kind, const char* repository, int64_t rows,
                                        int64_t finishes) {
  urnet::SidecarLeftOpenGroup group;
  group.key = id;
  group.kind = kind;
  group.repository = repository;
  group.row_count = rows;
  group.finish_count = finishes;
  return group;
}

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  Row question = SampleRow("q1", "waiting", urnet::SidecarLeftOpenQuestion,
                           "Should the refresh keep the old token valid for a minute?", 71);
  question.amber = question.can_recommend = question.can_finish = true;
  question.from_name = "fix-login";
  Row secret = SampleRow("q2", "waiting", urnet::SidecarLeftOpenQuestion, "2 new secrets in run fix-login", 3);
  secret.page_id = urnet::SidecarLeftOpenPagePrivacy;
  secret.can_drop = false;
  Row branch = SampleRow("w1", "login", urnet::SidecarLeftOpenWork, "Fix the login test under clock skew", 26);
  branch.branch = "fix-login";
  branch.device_name = "Dana's laptop";
  branch.can_finish = true;
  Row stash = SampleRow("w2", "login", urnet::SidecarLeftOpenWork, "Half of the limiter's rewrite", 50);
  stash.branch = "limiter-fix";
  stash.device_name = "Workstation";
  stash.can_finish = true;
  Row problem = SampleRow("p1", "login", urnet::SidecarLeftOpenProblem, "The integration tests need a newer database", 90);
  problem.run_count = 4;
  problem.can_finish = true;
  Row dropped = SampleRow("d1", "dropped", urnet::SidecarLeftOpenWork, "Try another cache", 0);
  dropped.since_millis = 0;
  dropped.closed_millis = Ago(40);
  dropped.restore_until_millis = Ago(-600);
  dropped.can_drop = false;
  dropped.can_restore = true;
  dropped.state = urnet::SidecarLeftOpenStateDropped;
  // actions that waited for an approval, dropped in time, too late, and on a device that
  // hasn't answered yet
  Row taken = SampleRow("d2", "dropped", urnet::SidecarLeftOpenQuestion, "Remove the old releases from web-1", 0);
  taken.since_millis = 0;
  taken.closed_millis = Ago(5);
  taken.can_drop = false;
  taken.state = urnet::SidecarLeftOpenStateDropped;
  taken.closed_by = kClosedTakenBack;
  Row late = taken;
  late.key = late.revision = "c1";
  late.group_key = "closed";
  late.title = "Restart the limiter on web-2";
  late.state = urnet::SidecarLeftOpenStateFinished;
  late.closed_by = kClosedStarted;
  Row unconfirmed = taken;
  unconfirmed.key = unconfirmed.revision = "d3";
  unconfirmed.title = "Send the notes to the list";
  unconfirmed.device_name = "Workstation";
  unconfirmed.closed_by = "dropped";
  unconfirmed.drop_unconfirmed = true;
  snapshot.groups = {SampleGroup("waiting", urnet::SidecarLeftOpenWaiting, "", 2, 0),
                     SampleGroup("login", urnet::SidecarLeftOpenRepository, "acme/login", 3, 2),
                     SampleGroup("closed", urnet::SidecarLeftOpenClosed, "", 1, 0),
                     SampleGroup("dropped", urnet::SidecarLeftOpenDropped, "", 3, 0)};
  snapshot.open_count = 5;
  snapshot.finish_count = 2;
  SampleRows(snapshot.list, snapshot.rows,
             urnet::SidecarLeftOpenRowList{question, secret, branch, stash, problem, late, unconfirmed, taken,
                                           dropped});
  return snapshot;
}

Snapshot SampleItem() {
  Snapshot snapshot = Sample();
  Item item;
  item.row = (*snapshot.rows)[2];
  item.row->repository = "acme/login";
  item.row->from_name = "build1";
  item.why = "The branch was never merged";
  item.next = "Merge it, or open a pull request";
  item.worktree = "C:\\Users\\dana\\work\\login-fix";
  item.paths = {"session/refresh.go", "session/refresh_test.go"};
  snapshot.item = item;
  return snapshot;
}

Effect SampleEffect(int64_t number, const char* kind, const char* text) {
  Effect effect;
  effect.key = "e" + std::to_string(number);
  effect.version = 1;
  effect.kind = kind;
  effect.text = text;
  return effect;
}

urnet::SidecarLeftOpenReview SampleReview(const char* verb) {
  urnet::SidecarLeftOpenReview review;
  review.version = 1;
  review.read = SampleRead(urnet::SidecarReadContent);
  review.verb = verb;
  review.item_key = "w1";
  review.kind = urnet::SidecarLeftOpenWork;
  review.title = "Fix the login test under clock skew";
  review.can_confirm = true;
  return review;
}

Snapshot SampleFinish() {
  Snapshot snapshot = SampleItem();
  urnet::SidecarLeftOpenReview review = SampleReview(urnet::SidecarLeftOpenFinish);
  Effect step = SampleEffect(1, urnet::SidecarLeftOpenEffectStep, "");
  step.step.emplace();
  step.step->repository = "acme/login";
  step.step->branch = "fix-login";
  step.step->target = "main";
  step.step->remote = "origin";
  step.step->practice = urnet::SidecarLeftOpenPracticeMerge;
  step.step->destination = "git@code.example.com:acme/login.git";
  step.step->update = step.step->conflict = true;
  step.step->where = "Dana's laptop";
  // both longer than a row
  Effect file = SampleEffect(2, urnet::SidecarLeftOpenEffectCommitFile,
                             "services/login/internal/session/testdata/recorded-responses/clock_skew_refresh_test.go");
  file.change = "unstaged";
  review.rows.reset();
  SampleRows(review.list, review.rows,
             urnet::SidecarLeftOpenEffectList{
                 step, file,
                 SampleEffect(3, urnet::SidecarLeftOpenEffectCheck,
                              "go test ./session ./auth ./store -count=1 -race -timeout 10m && golangci-lint run ./..."),
                 SampleEffect(4, urnet::SidecarLeftOpenEffectCommand,
                              "rm -rf /srv/web/releases/2.9.4 /srv/web/releases/3.0.0")});
  review.step_count = review.conflict_count = review.commit_file_count = 1;
  review.can_set_practice = review.can_set_always = true;
  review.practice = urnet::SidecarLeftOpenPracticeMerge;
  snapshot.review = review;
  return snapshot;
}

Snapshot SampleDrop() {
  Snapshot snapshot = SampleItem();
  urnet::SidecarLeftOpenReview review = SampleReview(urnet::SidecarLeftOpenDrop);
  Effect loss = SampleEffect(1, urnet::SidecarLeftOpenEffectLoss, "");
  loss.loss.emplace();
  loss.loss->title = "Fix the login test under clock skew";
  loss.loss->repository = "acme/login";
  loss.loss->branch = "fix-login";
  loss.loss->worktree = "C:\\Users\\dana\\work\\login-fix";
  loss.loss->device_name = "Dana's laptop";
  loss.loss->archive_bytes = 48'000;
  loss.loss->restore_until_millis = Ago(-720);
  Effect ignored = SampleEffect(2, urnet::SidecarLeftOpenEffectIgnoredFile, "testdata/recorded-responses.bin");
  ignored.byte_count = 12'400'000;
  SampleRows(review.list, review.rows,
             urnet::SidecarLeftOpenEffectList{
                 loss, ignored, SampleEffect(3, urnet::SidecarLeftOpenEffectCommit, "8f3c2a1 Use the monotonic clock")});
  review.loss_count = review.ignored_count = review.commit_count = 1;
  review.ignored_bytes = 12'400'000;
  urnet::SidecarLeftOpenNote archived;
  archived.id = "archived";
  archived.count = 30;
  archived.text = "Dana's laptop";
  review.notes = {archived};
  review.can_set_close_pull = true;
  snapshot.review = review;
  return snapshot;
}

Snapshot SampleAnswer() {
  Snapshot snapshot = Sample();
  urnet::SidecarLeftOpenReview review = SampleReview(urnet::SidecarLeftOpenFinish);
  review.item_key = "q1";
  review.kind = urnet::SidecarLeftOpenQuestion;
  review.title = "Should the refresh keep the old token valid for a minute?";
  review.need_id = urnet::SidecarLeftOpenNeedAnswers;
  review.blocked_id = "answer";
  review.can_confirm = false;
  urnet::SidecarRunQuestionPart part;
  part.question = review.title;
  urnet::SidecarRunQuestionOption keep;
  keep.option = 0;
  keep.label = "Yes, for a minute, so that a request that is already on its way with the old token isn't refused";
  keep.recommended = true;
  urnet::SidecarRunQuestionOption refuse;
  refuse.option = 1;
  refuse.label = "No, refuse it at once";
  refuse.description = "A person with a slow connection may be signed out";
  part.options = {keep, refuse};
  urnet::SidecarRunQuestion question;
  question.key = "q1";
  question.parts = {part};
  review.question = question;
  snapshot.review = review;
  return snapshot;
}

Snapshot SampleState(const char* state) {
  Snapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead(state, "none", state == std::string_view(urnet::SidecarReadFailed));
  return snapshot;
}

}  // namespace

void AddLeftOpen(Areas& areas, std::shared_ptr<RunLink> link) {
  areas.AddScreen("T35", [link](const ScreenContext& context) {
    auto screen = std::make_shared<LeftOpenScreen>(context, link);
    screen->OpenControllers();
    return screen;
  });
  const auto add = [&areas](const char* name, const Snapshot& sample) {
    AddBotPreview(areas, name, {}, MakesSample<LeftOpenScreen>(sample));
  };
  add("bot.left", Sample());
  AddBotPreview(areas, "bot.left-waits", {}, [](const ScreenContext& context) {
    auto screen = std::make_shared<LeftOpenScreen>(context);
    Kept kept;
    kept.read = SampleRead(urnet::SidecarReadContent);
    kept.count = 3;
    screen->ShowWithWaits(SampleState(urnet::SidecarReadEmpty), kept);
    return screen;
  });
  AddBotPreview(areas, "bot.left-kept", {}, [](const ScreenContext& context) {
    auto screen = std::make_shared<LeftOpenScreen>(context);
    Kept kept;
    kept.read = SampleRead(urnet::SidecarReadContent);
    kept.count = 3;
    Snapshot left = SampleState(urnet::SidecarReadEmpty);
    left.kept_id = urnet::SidecarLeftOpenKeptWork;
    screen->ShowWithWaits(left, kept);
    return screen;
  });
  add("bot.left-item", SampleItem());
  add("bot.left-finish", SampleFinish());
  add("bot.left-drop", SampleDrop());
  add("bot.left-answer", SampleAnswer());
  Snapshot none = SampleState(urnet::SidecarReadEmpty);
  none.kept_id = urnet::SidecarLeftOpenKeptNone;
  none.nothing_left = true;
  add("bot.left-none", none);
  // nobody knows whether something else is left
  Snapshot unsure = SampleState(urnet::SidecarReadEmpty);
  add("bot.left-none-new", unsure);
  unsure.read = SampleRead(urnet::SidecarReadEmpty, urnet::SidecarStaleOffline);
  add("bot.left-none-offline", unsure);
  unsure.kept_id = urnet::SidecarLeftOpenKeptUnread;
  add("bot.left-none-unread", unsure);
  add("bot.left-failed", SampleState(urnet::SidecarReadFailed));
  Snapshot done = Sample();
  urnet::SidecarLeftOpenOutcome outcome;
  outcome.number = 1;
  outcome.outcome_id = urnet::SidecarLeftOpenOutcomeUnknown;
  outcome.verb = urnet::SidecarLeftOpenFinish;
  outcome.title = "Fix the login test under clock skew";
  done.outcome = outcome;
  add("bot.left-unsure", done);
}

}  // namespace urnw::sidecar::bot
