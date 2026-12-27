// Burner's home (B1): whether an indexer receives the mail, search, the Outbox while
// something waits in it, the inboxes, groups and categories with their unread counts,
// and a category's live codes. Before the first address it asks for one (B2), and Add
// inbox opens a sheet for another (B9).
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <utility>
#include <vector>

#include "Localization.h"
#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"
#include "Sidecar/Areas/Compute/PlanCards.h"
#include "Sidecar/Areas/Settings/RemovedDeletions.h"
#include "Sidecar/Shell/Plans.h"
#include "Strings.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

using Home = urnet::SidecarBurnerHomeViewController;
using HomeSnapshot = urnet::SidecarBurnerHomeSnapshot;
using Outbox = urnet::SidecarMailOutboxViewController;
using OutboxSnapshot = urnet::SidecarMailOutboxSnapshot;
using Records = urnet::SidecarMailRecordsViewController;
using RecordsSnapshot = urnet::SidecarMailRecordsSnapshot;
using InboxRow = urnet::SidecarBurnerInboxRow;
using CategoryRow = urnet::SidecarBurnerCategoryRow;
using LoginRow = urnet::SidecarMailLogin;

constexpr const wchar_t* kGlyphSearch = L"\xE721";
constexpr const wchar_t* kGlyphSettings = L"\xE713";

hstring InboxTitle(const InboxRow& row) {
  if (row.kind == urnet::SidecarMailInboxAll) return Loc("burner_all_inboxes");
  return row.name.empty() || row.name == row.address ? AddressText(row.address) : NameText(row.name);
}

hstring InboxNote(const InboxRow& row) {
  hstring what;
  if (!row.receives) {
    what = Loc("burner_not_receiving");
  } else if (row.kind == urnet::SidecarMailInboxMain) {
    what = Loc("burner_inbox_main");
  } else if (row.kind == urnet::SidecarMailInboxAgent) {
    what = Loc("burner_inbox_agent");
  } else if (row.kind == urnet::SidecarMailInboxAdmin) {
    what = Say("burner_inbox_admin", InSentence("postmaster@"), InSentence("abuse@"));
  }
  return FactsLine({row.name.empty() || row.name == row.address ? hstring{} : AddressText(row.address), what});
}

// What a login or a category's logins hold, never a value.
template <class Holder>
hstring HoldsText(const Holder& row) {
  std::vector<std::string> holds;
  if (row.has_password) holds.push_back(Narrow(Localized("password_label")));
  if (row.has_passkey) holds.push_back(Narrow(Localized("burner_category_passkey")));
  if (row.has_code) holds.push_back(Narrow(Localized("burner_code")));
  if (row.has_notes) holds.push_back(Narrow(Localized("burner_notes")));
  return winrt::to_hstring(NamesText(holds, 0));
}

kit::Row CategoryLine(const CategoryRow& row) {
  std::vector<std::string> sites;
  for (const std::string& site : ValuesOf(row.sites)) sites.push_back(winrt::to_string(NameText(site)));
  const std::string names = NamesText(sites, row.more_sites_count);
  return {.key = "category:" + row.key,
          .title = names.empty() ? AddressText(row.key) : winrt::to_hstring(names),
          .supporting = FactsLine({row.paused ? Loc("burner_paused") : hstring{},
                                row.address != row.key || !names.empty() ? AddressText(row.address) : hstring{},
                                HoldsText(row)}),
          .end = UnreadEnd(row.unread, false)};
}

// A login of its own on the home. What it opens is its page (B6).
kit::Row LoginLine(const LoginRow& row) {
  const LoginWords words = WordsOfLogin(row.name, row.username, row.address);
  return {.key = "login:" + row.key,
          .title = words.isAddress ? AddressText(words.title) : NameText(words.title),
          .supporting = FactsLine({NameText(words.under),
                                   row.group == urnet::SidecarMailLoginArchived ? Loc("burner_category_burned") : hstring{},
                                   HoldsText(row)}),
          .end = kit::End::Go()};
}

// Why nobody in the network can have an address (sdk, sidecar_mail_rules_older.go).
const char* MailRulesKey(const std::string& state) {
  if (state == urnet::SidecarMailRulesTurnOn) return "burner_rules_turn_on";
  if (state == urnet::SidecarMailRulesAskAdmin) return "burner_rules_ask_admin";
  if (state == urnet::SidecarMailRulesWait) return "burner_rules_wait";
  if (state == urnet::SidecarMailRulesPolicy) return "burner_rules_policy";
  // one this build does not know
  return "burner_unavailable";
}

// The home's own screens: the first of those beside it is the one its row opened.
bool IsHomes(const Route& route) {
  static constexpr const char* kOwn[] = {place::kAllInboxes, place::kInbox,   place::kGroup,  place::kCategory,
                                         place::kOutbox,     place::kIndexer, place::kSearch, place::kRecords};
  return std::any_of(std::begin(kOwn), std::end(kOwn), [&](const char* own) { return route.screen == own; });
}

class HomeScreen final : public ControllerScreen<Home, HomeSnapshot> {
 public:
  explicit HomeScreen(const ScreenContext& context) : ControllerScreen(context, Loc(InfoFor(Section::Burner).titleKey)) {
    LoadLook();
    page().SetAction(kit::Action{
        .label = Loc("burner_settings"), .run = [this] { Go({place::kRecords}); }, .glyph = kGlyphSettings});
    listening_ = context.plans->Listen([this] {
      if (drawn_) Redraw();
    });
  }

  void Connect() {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openBurnerHomeViewController(api); });
    Hold<Outbox, OutboxSnapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openMailOutboxViewController(api); },
        [this](const OutboxSnapshot* snapshot) { DrawOutbox(snapshot); });
    Hold<Records, RecordsSnapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openMailRecordsViewController(api); },
        [this](const RecordsSnapshot* snapshot) { DrawRecords(snapshot); });
    Hold<settings::RemovedDeletions, settings::RemovedDeletionsSnapshot>(
        settings::OpenRemovedDeletions,
        [this](const settings::RemovedDeletionsSnapshot* snapshot) { DrawDeletions(snapshot); });
  }

  void OnDetail(const std::optional<Route>& detail) override {
    if (detail && !IsHomes(*detail)) return;
    if (chosen_ == detail) return;
    chosen_ = detail;
    Redraw();
  }

  bool FocusRow(const Route& closed) override {
    // a row stands under its own key here, and not under what it opens
    const auto found = std::find_if(rowOf_.begin(), rowOf_.end(), [&](const auto& row) { return row.first == closed; });
    return found != rowOf_.end() && Screen::FocusRow({.screen = found->second, .argument = {}});
  }

  void OnShell() override { Redraw(); }
  void Draw(const HomeSnapshot* snapshot) override {
    drawn_ = snapshot != nullptr;
    if (snapshot) {
      held_ = *snapshot;
      // the lists come as what changed, and are held here
      inboxes_.Take(snapshot->inbox_list, snapshot->inboxes);
      groups_.Take(snapshot->group_list, snapshot->groups);
      categories_.Take(snapshot->category_list, snapshot->categories);
      burned_.Take(snapshot->burned_list, snapshot->burned);
      logins_.Take(snapshot->login_list, snapshot->logins);
    }
    if (writes_ != (snapshot && snapshot->can_write)) {
      writes_ = !writes_;
      page().SetFoot(writes_ ? std::vector<kit::Action>{{.label = Loc("burner_new_message"),
                                                        .run = [this] { Go({place::kCompose}); }}}
                             : std::vector<kit::Action>{});
    }
    Redraw();
    DrawNewInbox();
  }

  void DrawOutbox(const OutboxSnapshot* snapshot) {
    outboxCount_ = snapshot ? snapshot->count : 0;
    outboxState_ = snapshot ? snapshot->state : std::string();
    Redraw();
  }

  void DrawDeletions(const settings::RemovedDeletionsSnapshot* snapshot) {
    deletions_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    Redraw();
  }

  void DrawRecords(const RecordsSnapshot* snapshot) {
    needCount_ = snapshot ? snapshot->need_count : 0;
    // also in the place of a device that began it and is gone
    canTurnOn_ = snapshot &&
                 (snapshot->can_turn_on || (snapshot->unfinished && snapshot->unfinished->can_start_again));
    Redraw();
  }

 private:
  void Go(Route route) { context().open(std::move(route)); }
  bool Chosen(const Route& route) const { return chosen_ && *chosen_ == route; }

  // The row that opens `route`.
  kit::Row Opens(kit::Row row, const Route& route) {
    rowOf_.emplace_back(route, row.key);
    row.selected = Chosen(route);
    row.press = [this, route] { Go(route); };
    return row;
  }

  void Redraw() {
    // the form is also missing while nobody can tell yet whose the addresses are
    if (drawn_ && held_.can_add_inbox) {
      compute::UseFirstSuggestion(context(), urnet::SidecarComputeSuggestionBurner);
    }
    rowOf_.clear();
    std::vector<kit::Item> items;
    if (const std::string& warning = host().shell().warning_id; warning == urnet::SidecarShellWarningOnlyDevice) {
      AddOnlyDevice(items, warning, [this] { context().open({account::kRecoveryCode}); });
    }
    // a record that needs the person comes before the mail it may lose
    if (0 < needCount_) {
      items.push_back({.key = "records",
                       .part = kit::Attention{
                           .title = Say("burner_records_fix_count", std::wstring{CountText(needCount_)}),
                           .actions = {{.label = Loc("burner_records_fix"),
                                        .run = [this] { Go({place::kRecords}); }}}}});
    }
    ReadWords words;
    words.empty = Localized("burner_not_ready");
    words.failed = Localized("burner_unavailable");
    if (drawn_) words.unavailable = Localized("burner_unavailable");
    const ReadView view = ViewOf(drawn_ ? held_.read : std::nullopt, words);
    items.push_back({.key = "read",
                     .part = kit::Read{.view = view, .skeletonRowCount = 6, .retry = [this] { Refresh(); }}});
    if (view.body == ReadBody::Content) AddBody(items);
    Show(std::move(items));
  }

  void AddBody(std::vector<kit::Item>& items) {
    // logins and mail that a removed device had deleted wait for the person's answer
    const Route deletions{settings::kRemovedDeletions};
    if (std::optional<kit::Row> row = settings::RemovedDeletionsRow(deletions_, {})) {
      items.push_back({.key = row->key, .part = kit::Group{{Opens(std::move(*row), deletions)}}});
    }
    if (held_.body == urnet::SidecarBurnerHomeMail) {
      AddMail(items);
    } else if (held_.body == urnet::SidecarBurnerHomeElsewhere) {
      AddNotice(items);
      items.push_back({.key = "elsewhere",
                       .part = MailElsewhere(
                           held_.receiver, [this] { OpenPairing(context()); }, [this] { OpenStoreIndexer(context()); })});
    } else if (held_.body == urnet::SidecarBurnerHomeOff) {
      AddOff(items);
    } else {
      // one this build does not know is not drawn as an empty mailbox
      items.push_back(MessageItem("unknown", Loc("burner_unavailable")));
    }
  }

  void AddMail(std::vector<kit::Item>& items) {
    if (held_.receiver) items.push_back({.key = "receiver", .part = kit::Note{ReceiverText(*held_.receiver)}});
    if (held_.turned_off) {
      AddTurnedOff(items);
    } else if (0 < held_.starts_at_millis) {
      items.push_back({.key = "starts-at", .part = kit::Note{StartsAtText(held_.starts_at_millis)}});
    }
    AddNotice(items);
    if (held_.rules) AddMailRules(items, *held_.rules);
    if (held_.create) AddCreate(items, *held_.create);
    if (held_.storage_full) items.push_back(MessageItem("storage-full", Loc("burner_storage_full")));
    items.push_back({.key = "top", .part = kit::Group{TopRows()}});
    // with neither, nobody knows yet whether the person has an address
    if (held_.create || held_.can_add_inbox) {
      compute::AddFirstSuggestion(items, context(), urnet::SidecarComputeSuggestionBurner,
                                  [this] { FocusItem("create-name"); });
    }
    if (kit::TierFor(held_.category_count + held_.inbox_count + held_.group_count + held_.login_count) ==
        kit::Tier::Large) {
      AddFilter(items, "burner_filter_home");
    }
    AddInboxes(items);
    AddGroups(items);
    AddCategories(items);
    AddLogins(items);
  }

  // A cloud computer receives the network's mail: told until the person says Got it here, and
  // on the indexer's page for as long as there is one.
  void AddNotice(std::vector<kit::Item>& items) {
    if (!held_.indexer_notice) return;
    const std::string key = held_.indexer_notice->key;
    AddIndexerNotice(items, *held_.indexer_notice, {},
                     {{.label = Loc("got_it"),
                       .run = [this, key] { Act([key](const Home& home) { home.dismissIndexerNotice(key); }); }},
                      {.label = Loc("burner_indexer"), .run = [this] { Go({place::kIndexer}); }}});
  }

  // To the page that turns the mail on, for the one who may.
  std::optional<kit::Action> TurnsOn(const char* label) {
    if (!canTurnOn_) return std::nullopt;
    return kit::Action{.label = Loc(label), .run = [this] { Go({place::kRecords}); }};
  }

  // An Owner or Admin turned the mail off for the whole network: everybody hears it, and
  // who can't undo it hears who can. The addresses and the saved mail stay under it.
  void AddTurnedOff(std::vector<kit::Item>& items) {
    std::optional<kit::Action> turnOn = TurnsOn("burner_mail_turn_on_again");
    kit::Attention off{.title = Loc("burner_mail_turned_off")};
    if (const char* ask = TurnedOffAskKey(turnOn.has_value())) off.text = Loc(ask);
    if (turnOn) off.actions.push_back(std::move(*turnOn));
    items.push_back({.key = "off", .part = std::move(off)});
  }

  // Mail is off: that line, and under it the logins the person saved, which stay theirs
  // without any mail (owner decision 1159).
  void AddOff(std::vector<kit::Item>& items) {
    std::optional<kit::Action> turnOn = TurnsOn("burner_records_enable");
    if (held_.rules) {
      AddMailRules(items, *held_.rules);
    } else if (held_.turned_off) {
      AddTurnedOff(items);
    } else if (held_.logins_need_mail) {
      // there never was any, and so no place for a login either
      kit::Attention off{.title = Loc("burner_mail_off"), .text = Loc("burner_mail_off_gives")};
      if (turnOn) off.actions.push_back(std::move(*turnOn));
      items.push_back({.key = "off", .part = std::move(off)});
    } else {
      items.push_back(MessageItem("off", Loc("burner_mail_off"), std::move(turnOn)));
    }
    AddNotice(items);
    const kit::Tier tier = kit::TierFor(held_.login_count);
    if (tier == kit::Tier::Medium || tier == kit::Tier::Large) AddFilter(items, "burner_search_title");
    if (!held_.logins_error_id.empty()) {
      items.push_back({.key = "logins-title", .part = kit::SectionTitle{.text = Loc("burner_logins")}});
      AddLoginsUnread(items);
    }
    AddLogins(items);
    if (logins_.rows().empty() && 0 < held_.login_count) {
      items.push_back(MessageItem("no-match", Loc("bot_agents_no_match")));
    }
  }

  void AddFilter(std::vector<kit::Item>& items, const char* name) {
    items.push_back({.key = "filter",
                     .part = kit::Search{.name = Loc(name),
                                         .query = winrt::to_hstring(held_.query),
                                         .changed = [this](std::string query) {
                                           Act([query = std::move(query)](const Home& home) { home.search(query); });
                                         }}});
  }

  // The logins no category holds, and every one while mail is off.
  void AddLogins(std::vector<kit::Item>& items) {
    const bool adds = !held_.add_login_key.empty();
    if (logins_.rows().empty() && (0 < held_.login_count || !adds)) return;
    kit::SectionTitle title{.text = Loc("burner_logins")};
    if (adds) {
      title.action = kit::Action{.label = Loc("burner_category_add_site"), .run = [this, key = held_.add_login_key] {
                                   Go({place::kCategory, JoinParts({key, "add"})});
                                 }};
    }
    items.push_back({.key = "logins-title", .part = std::move(title)});
    std::vector<kit::Row> rows;
    for (const auto& row : logins_.rows()) rows.push_back(Opens(LoginLine(*row), {place::kCategory, row->page_key}));
    AddRows(items, "logins", std::move(rows));
    AddMore(items, "logins-more", logins_.end(), [this] { Act([](const Home& home) { home.loadMoreLogins(); }); });
  }

  // Why the saved logins are not here. One this device may not read is not read by trying
  // again.
  void AddLoginsUnread(std::vector<kit::Item>& items) {
    const bool mayRead = held_.logins_error_id != urnet::SidecarMailErrorNotConsented;
    items.push_back(MessageItem(
        "logins-failed", WordsOf(VaultKey(held_.logins_error_id)),
        mayRead ? std::optional<kit::Action>(kit::Action{.label = Loc("retry"), .run = [this] { Refresh(); }})
                : std::nullopt));
  }

  // In the place of Create your address, and of turning mail on: why nobody in this
  // network has an address yet, and who changes that.
  void AddMailRules(std::vector<kit::Item>& items, const urnet::SidecarMailRules& rules) {
    const bool turnsOn = rules.state_id == urnet::SidecarMailRulesTurnOn;
    items.push_back(MessageItem("mail-rules", Loc(MailRulesKey(rules.state_id))));
    if (!turnsOn) return;
    if (0 < rules.pausing_count || rules.pausing_more) {
      items.push_back({.key = "mail-rules-devices", .part = kit::Note{Loc("burner_rules_older_devices")}});
    }
    if (!rules.error_id.empty()) {
      const bool offline = rules.error_id == urnet::SidecarMailRulesErrorOffline;
      items.push_back(MessageItem("mail-rules-failed", Loc(offline ? "compute_pay_offline" : "burner_rules_failed")));
    }
    items.push_back({.key = "mail-rules-turn-on",
                     .part = kit::Actions{.actions = {{.label = Loc("burner_rules_turn_on_button"),
                                                       .run = [this] { Act([](const Home& home) { home.turnOnMailRules(); }); },
                                                       .enabled = rules.can_turn_on,
                                                       .busy = rules.turning_on}},
                                          .primary = true}});
  }

  // B2: the person's first address.
  void AddCreate(std::vector<kit::Item>& items, const urnet::SidecarAddressForm& form) {
    items.push_back({.key = "create-title", .part = kit::SectionTitle{.text = Loc("burner_create_title")}});
    items.push_back({.key = "create-line", .part = kit::Note{Loc("burner_create_line")}});
    address_.Add(items, "create-name", form);
    items.push_back({.key = "create",
                     .part = kit::Actions{.actions = {CreateAction(form, "burner_create_button", [this] { Create(); })},
                                          .primary = true}});
    if (held_.offers_send_when_approved) {
      items.push_back({.key = "create-approved", .part = kit::Group{{ApprovedRow()}}});
    }
  }

  void Create() {
    Act([](const Home& home) { home.createAddress(); });
  }

  kit::Row ApprovedRow() {
    return SendWhenApprovedRow(held_.send_when_approved, [this](bool on) {
      Act([on](const Home& home) { home.setSendWhenApproved(on); });
    });
  }

  std::vector<kit::Row> TopRows() {
    std::vector<kit::Row> rows;
    // before the first address there is nothing to search
    if (!held_.create && (!held_.rules || 0 < held_.inbox_count)) {
      rows.push_back(Opens({.key = "search", .title = Loc("burner_search_hint"), .glyph = kGlyphSearch}, {place::kSearch}));
    }
    // a message that waits for the person comes before their mail
    if (0 < outboxCount_) {
      rows.push_back(Opens({.key = "outbox",
                            .title = Loc("burner_outbox"),
                            .supporting = WordsOf(OutboxState(outboxState_).key),
                            .end = kit::End::Go(CountText(outboxCount_))},
                           {place::kOutbox}));
    }
    // Where no indexer stands mail waits for nobody, so the row says what to do. One
    // whose state is not known offers nothing but its page.
    const bool none = held_.indexer == urnet::SidecarMailIndexerNone;
    const bool loading = held_.indexer.empty() || held_.indexer == urnet::SidecarMailIndexerLoading;
    kit::Row indexer{.key = "indexer", .title = WordsOf(IndexerKey(held_.indexer))};
    if (none && held_.indexer_ask == urnet::SidecarBurnerAskAdmin) indexer.supporting = Loc("burner_indexer_ask");
    indexer.end = loading ? kit::End::Busy(Loc("loading"))
                  : none && held_.indexer_ask == urnet::SidecarBurnerAskSetUp
                      ? kit::End::Go(Loc("burner_indexer_set_up"))
                      : kit::End::Go();
    rows.push_back(Opens(std::move(indexer), {place::kIndexer}));
    return rows;
  }

  // A list that could not be read says so in its own place, and the others stay.
  void AddFailed(std::vector<kit::Item>& items, const std::string& key, const std::string& errorId) {
    if (errorId.empty()) return;
    items.push_back(
        MessageItem(key, Loc("load_failed"), kit::Action{.label = Loc("retry"), .run = [this] { Refresh(); }}));
  }

  void AddInboxes(std::vector<kit::Item>& items) {
    // before the first address the field above is where one is made
    if (inboxes_.rows().empty() && held_.inboxes_error_id.empty()) return;
    items.push_back({.key = "inboxes-title",
                     .part = kit::SectionTitle{
                         .text = Loc("burner_inboxes"),
                         .action = held_.can_add_inbox
                                       ? std::optional<kit::Action>(kit::Action{
                                             .label = Loc("burner_add_inbox"),
                                             .run = [this] { Act([](const Home& home) { home.openNewInbox(); }); }})
                                       : std::nullopt}});
    AddFailed(items, "inboxes-failed", held_.inboxes_error_id);
    std::vector<kit::Row> rows;
    for (const auto& row : inboxes_.rows()) {
      const Route route = row->kind == urnet::SidecarMailInboxAll ? Route{place::kAllInboxes}
                                                                  : Route{place::kInbox, row->address};
      rows.push_back(Opens({.key = "inbox:" + row->key,
                            .title = InboxTitle(*row),
                            .supporting = InboxNote(*row),
                            .end = UnreadEnd(row->unread, true)},
                           route));
    }
    AddRows(items, "inboxes", std::move(rows));
  }

  void AddGroups(std::vector<kit::Item>& items) {
    const bool first = held_.create.has_value();
    const bool none = held_.group_count == 0 && held_.groups_error_id.empty();
    // before the first address there is nobody to share one with yet
    if ((none && first) || (groups_.rows().empty() && !held_.query.empty())) return;
    items.push_back({.key = "groups-title",
                     .part = kit::SectionTitle{
                         .text = Loc("burner_groups"),
                         .action = first ? std::nullopt
                                         : std::optional<kit::Action>(kit::Action{
                                               .label = Loc("burner_new_group"),
                                               .run = [this] { Go({place::kNewGroup}); }})}});
    AddFailed(items, "groups-failed", held_.groups_error_id);
    if (none) items.push_back(MessageItem("groups-none", Loc("burner_groups_empty")));
    std::vector<kit::Row> rows;
    for (const auto& row : groups_.rows()) {
      rows.push_back(Opens({.key = "group:" + row->key,
                            .title = InboxTitle(*row),
                            .supporting = row->receives ? GroupPeople(*row) : InboxNote(*row),
                            .supportingLines = 1,
                            .end = UnreadEnd(row->unread, true)},
                           {place::kGroup, row->address}));
    }
    AddRows(items, "groups", std::move(rows));
  }

  void AddCategories(std::vector<kit::Item>& items) {
    if (categories_.rows().empty() && burned_.rows().empty() && !held_.query.empty()) return;
    items.push_back({.key = "categories-title",
                     .part = kit::SectionTitle{.text = Loc("burner_categories"),
                                               .action = kit::Action{.label = Loc("burner_new_category"),
                                                                     .run = [this] { Go({place::kNewCategory}); }}}});
    AddFailed(items, "categories-failed", held_.categories_error_id);
    if (!held_.logins_error_id.empty()) AddLoginsUnread(items);
    if (held_.category_count == 0 && held_.categories_error_id.empty()) {
      items.push_back(MessageItem("categories-none", Loc("burner_categories_empty")));
    }
    AddRows(items, "categories", CategoryRows(categories_, true));
    AddMore(items, "categories-more", categories_.end(),
            [this] { Act([](const Home& home) { home.loadMoreCategories(); }); });
    if (held_.burned_count <= 0) return;
    const std::wstring count{CountText(held_.burned_count)};
    const bool open = held_.burned_open;
    items.push_back(
        {.key = "burned",
         .part = kit::Group{{{.key = "burned-fold",
                              .title = SayCount("burner_burned", held_.burned_count, count),
                              .end = kit::End::Act({.label = Loc(open ? "bittensor_key_hide" : "burner_category_show"),
                                                    .run = [this, open] {
                                                      Act([open](const Home& home) { home.setBurnedOpen(!open); });
                                                    }})}}}});
    AddRows(items, "burned-rows", CategoryRows(burned_, false));
    AddMore(items, "burned-more", burned_.end(), [this] { Act([](const Home& home) { home.loadMoreBurned(); }); });
  }

  // The categories, and a live code right under its own.
  std::vector<kit::Row> CategoryRows(const HeldList<CategoryRow>& list, bool withCodes) {
    std::map<std::string, std::vector<const urnet::SidecarBurnerCode*>> live;
    if (withCodes) {
      for (const auto& code : ValuesOf(held_.codes)) live[code.category_key].push_back(&code);
    }
    std::vector<kit::Row> rows;
    for (const auto& row : list.rows()) {
      rows.push_back(Opens(CategoryLine(*row), {place::kCategory, row->key}));
      const auto own = live.find(row->key);
      if (own == live.end()) continue;
      for (size_t i = 0; i < own->second.size(); ++i) {
        const urnet::SidecarBurnerCode& code = *own->second[i];
        rows.push_back({// its place among its category's codes: a key is no place for a code
                        .key = "code:" + std::to_string(i) + ":" + row->key,
                        .title = NameText(code.code_text),
                        .code = true,
                        .end = kit::End::Act({.label = Loc("burner_copy_code"),
                                              .run = [this, value = winrt::to_hstring(code.code)] {
                                                Copy(value, true);
                                              }})});
      }
    }
    return rows;
  }

  static void AddRows(std::vector<kit::Item>& items, const std::string& key, std::vector<kit::Row> rows) {
    if (!rows.empty()) items.push_back({.key = key, .part = kit::Group{std::move(rows)}});
  }

  // ---- New inbox (B9): the address, what it is called, and whether All inboxes takes
  // its mail ----

  void DrawNewInbox() {
    if (!drawn_ || !held_.new_inbox) {
      sheet_.Close();
      return;
    }
    const urnet::SidecarNewInbox& inbox = *held_.new_inbox;
    sheet_.Show(root(), context(), Loc("burner_new_inbox"), NewInboxItems(inbox), NewInboxAction(inbox),
                [this] { Act([](const Home& home) { home.closeNewInbox(); }); });
  }

  std::vector<kit::Item> NewInboxItems(const urnet::SidecarNewInbox& inbox) {
    const urnet::SidecarAddressForm form = inbox.form.value_or(urnet::SidecarAddressForm{});
    // the inbox stands, and only its settings are sent again
    const bool made = !inbox.settings.empty();
    std::vector<kit::Item> items;
    if (!made) sheetAddress_.Add(items, "address", form);
    items.push_back({.key = "name",
                     .part = kit::Field{.label = Loc("burner_inbox_name"),
                                        .text = winrt::to_hstring(inbox.display_name),
                                        .enabled = !form.creating,
                                        .edited = [this](std::string name) {
                                          if (!held_.new_inbox) return;
                                          held_.new_inbox->display_name = std::move(name);
                                          SendSettings();
                                        }}});
    kit::Group settings{{{.key = "in-all",
                          .title = Loc("burner_inbox_in_all"),
                          .end = kit::End::Switch(inbox.in_all_inboxes,
                                                  [this](bool all) {
                                                    if (!held_.new_inbox) return;
                                                    held_.new_inbox->in_all_inboxes = all;
                                                    SendSettings();
                                                  }),
                          .enabled = !form.creating}}};
    if (!made && held_.offers_send_when_approved) settings.rows.push_back(ApprovedRow());
    items.push_back({.key = "settings", .part = std::move(settings)});
    if (inbox.settings == urnet::SidecarNewInboxSettingsFailed) {
      items.push_back(MessageItem("failed", Loc("burner_inbox_settings_failed")));
    }
    return items;
  }

  void SendSettings() {
    Act([name = held_.new_inbox->display_name, all = held_.new_inbox->in_all_inboxes](const Home& home) {
      home.setNewInboxSettings(name, all);
    });
  }

  kit::Action NewInboxAction(const urnet::SidecarNewInbox& inbox) {
    if (inbox.settings.empty()) {
      return CreateAction(inbox.form.value_or(urnet::SidecarAddressForm{}), "burner_create_inbox",
                          [this] { Act([](const Home& home) { home.createInbox(); }); });
    }
    return {.label = Loc("retry"),
            .run = [this] { Act([](const Home& home) { home.saveNewInboxSettings(); }); },
            .busy = inbox.settings == urnet::SidecarNewInboxSettingsSaving};
  }

  bool drawn_ = false;
  HomeSnapshot held_;
  HeldList<InboxRow> inboxes_;
  HeldList<InboxRow> groups_;
  HeldList<CategoryRow> categories_;
  HeldList<CategoryRow> burned_;
  HeldList<LoginRow> logins_;
  int64_t outboxCount_ = 0;
  std::string outboxState_;
  std::optional<settings::RemovedDeletionsSnapshot> deletions_;
  bool canTurnOn_ = false;
  int64_t needCount_ = 0;
  bool writes_ = false;
  std::optional<Route> chosen_;
  // the row that opens each route, for Back
  std::vector<std::pair<Route, std::string>> rowOf_;

  AddressField address_{{.edit = [this](std::string name) { Act([name](const Home& home) { home.editName(name); }); },
                         .checkAgain = [this] { Act([](const Home& home) { home.checkNameAgain(); }); },
                         .create = [this] { Create(); },
                         .redraw = [this] { Redraw(); }}};
  AddressField sheetAddress_{
      {.edit = [this](std::string name) { Act([name](const Home& home) { home.editNewInbox(name); }); },
       .checkAgain = [this] { Act([](const Home& home) { home.checkNewInboxAgain(); }); },
       .create = [this] { Act([](const Home& home) { home.createInbox(); }); },
       .redraw = [this] { DrawNewInbox(); }}};
  Plans::Listening listening_;
  SheetSlot sheet_;
};

}  // namespace

ScreenPtr MakeHome(const ScreenContext& context) {
  auto screen = std::make_shared<HomeScreen>(context);
  screen->Connect();
  return screen;
}

ScreenPtr PreviewHome(const ScreenContext& context, const std::string& home, const std::string& outbox,
                      const std::string& records) {
  auto screen = std::make_shared<HomeScreen>(context);
  if (const auto waiting = SnapshotOf<OutboxSnapshot>(outbox)) screen->DrawOutbox(&*waiting);
  if (const auto need = SnapshotOf<RecordsSnapshot>(records)) screen->DrawRecords(&*need);
  screen->ShowSample(SnapshotOf<HomeSnapshot>(home).value_or(HomeSnapshot{}));
  return screen;
}

}  // namespace urnw::sidecar::burner
