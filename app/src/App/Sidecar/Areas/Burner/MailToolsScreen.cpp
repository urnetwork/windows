// Mail tools (B18): the senders an inbox could do without, the calendars its events can
// go to, and what is asked before they do. Without an inbox, which one.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"
#include "Sidecar/Areas/Burner/OutgoingRules.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

using Tools = urnet::SidecarMailToolsViewController;
using ToolsSnapshot = urnet::SidecarMailToolsSnapshot;
using Spam = urnet::SidecarMailSpamViewController;
using SpamSnapshot = urnet::SidecarMailSpamSnapshot;

class MailToolsScreen final : public ControllerScreen<Tools, ToolsSnapshot> {
 public:
  explicit MailToolsScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("burner_mail_tools")), chosen_(!route().argument.empty()) {}

  void Connect() {
    Open(
        [to = route().argument](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          Tools tools = sidecar.openMailToolsViewController(api);
          if (tools) tools.show(PartOf(to, 0), PartOf(to, 1));
          return tools;
        },
        // the person's cleanup may have ended on the page they come back from, and a rule
        // or forwarding been turned on or off
        [chosen = chosen_](const Tools& tools) {
          if (!chosen) return;
          tools.countCleanup();
          tools.countRules();
          tools.readForwarding();
        });
    // what reads new mail for spam, which its row says
    if (chosen_) {
      Hold<Spam, SpamSnapshot>(
          [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openMailSpamViewController(api); },
          [this](const SpamSnapshot* spam) { ShowSpam(spam); });
    }
  }

  // Also for a preview.
  void ShowSpam(const SpamSnapshot* spam) {
    spam_ = spam ? std::optional(*spam) : std::nullopt;
    Draw(shown_ ? &*shown_ : nullptr);
  }

  void Draw(const ToolsSnapshot* snapshot) override {
    if (snapshot != (shown_ ? &*shown_ : nullptr)) shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    if (!snapshot) {
      Show({ReadItem(nullptr, {})});
    } else if (chosen_) {
      DrawTools(*snapshot);
    } else {
      DrawInboxes(*snapshot);
    }
  }

 private:
  // ---- which inbox ----

  void DrawInboxes(const ToolsSnapshot& snapshot) {
    inboxes_.Take(snapshot.list, snapshot.inboxes);
    ReadWords words;
    words.empty = Localized("burner_unavailable");
    words.failed = Localized("load_failed");
    std::vector<kit::Item> items{ReadItem(&snapshot, words)};
    if (HasContent(snapshot)) {
      if (snapshot.can_search) {
        items.push_back({.key = "search",
                         .part = kit::Search{.name = Loc("burner_search_title"),
                                             .query = winrt::to_hstring(snapshot.query),
                                             .changed = [this](std::string query) {
                                               Act([query](const Tools& tools) { tools.search(query); });
                                             }}});
      }
      std::vector<kit::Row> rows;
      for (const auto& inbox : inboxes_.rows()) {
        const hstring name = NameText(inbox->name);
        const std::string to = JoinParts({inbox->address, inbox->group_repo_id});
        rows.push_back({.key = to,
                        .title = name.empty() ? AddressText(inbox->address) : name,
                        .supporting = name.empty() ? hstring{} : AddressText(inbox->address),
                        .end = kit::End::Go(),
                        .press = [this, to] { context().open({place::kMailTools, to}); }});
      }
      if (!rows.empty()) items.push_back({.key = "inboxes", .part = kit::Group{std::move(rows)}});
      AddMore(items, "more", inboxes_.end(), [this] { Act([](const Tools& tools) { tools.loadMore(); }); });
    }
    Show(std::move(items));
  }

  // ---- one inbox's ----

  void DrawTools(const ToolsSnapshot& snapshot) {
    const hstring name = NameText(snapshot.name.empty() ? snapshot.address : snapshot.name);
    if (!name.empty()) SetTitle(name);
    std::vector<kit::Item> items;
    if (snapshot.target == urnet::SidecarMailToolsUnavailable) {
      items.push_back(MessageItem("unavailable",
                                  Loc(snapshot.group_repo_id.empty() ? "burner_unavailable" : "burner_group_unavailable"),
                                  kit::Action{.label = Loc("retry"), .run = [this] { Refresh(); }}));
    } else if (snapshot.target != urnet::SidecarMailToolsAvailable) {
      items.push_back({.key = "checking", .part = kit::Note{Loc("burner_mail_tools_checking_access")}});
      items.push_back({.key = "read", .part = kit::Read{.skeletonRowCount = 3}});
    } else {
      if (snapshot.can_clean) AddSenders(items, snapshot);
      AddSpam(items);
      if (snapshot.can_forward) items.push_back(ForwardingItem(snapshot.forwarding_id));
      AddCalendars(items, snapshot);
    }
    Show(std::move(items));
  }

  void AddSenders(std::vector<kit::Item>& items, const ToolsSnapshot& snapshot) {
    std::vector<kit::Row> rows{WizardRow(snapshot),
                               {.key = place::kBlocked,
                                .title = Loc("burner_cleanup_history"),
                                .end = kit::End::Go(),
                                .press = [this] { context().open({place::kBlocked}); }}};
    if (snapshot.can_rule) {
      const int64_t on = snapshot.rules_on_count;
      rows.push_back({.key = place::kRules,
                      .title = Loc("burner_rules"),
                      .supporting = 0 < on ? SayCount("burner_rules_on", on, std::wstring{CountText(on)}) : hstring{},
                      .end = kit::End::Go(),
                      .press = [this] { context().open({place::kRules}); }});
    }
    rows.push_back({.key = "unsubscribe",
                    .title = Loc("approval_act_mail_unsubscribe"),
                    .supporting = Loc("burner_cleanup_from_list")});
    items.push_back({.key = "senders", .part = kit::Group{std::move(rows)}});
  }

  // The page Spam, with the model that reads new mail, where this device can read that.
  void AddSpam(std::vector<kit::Item>& items) {
    if (!spam_ || !spam_->read || spam_->read->state == urnet::SidecarReadUnavailable) return;
    const hstring chosen = !HasSpam()                 ? hstring{}
                           : spam_->chosen_name.empty() ? Loc("burner_spam_model_filter")
                                                        : NameText(spam_->chosen_name);
    items.push_back({.key = "spam",
                     .part = kit::Group{{{.key = place::kSpam,
                                          .title = Loc("burner_spam_title"),
                                          .end = kit::End::Go(chosen),
                                          .press = [this] { context().open({place::kSpam}); }}}}});
  }
  bool HasSpam() const { return spam_->read->state == urnet::SidecarReadContent; }

  // Block Wizard, with how many senders it would show.
  kit::Row WizardRow(const ToolsSnapshot& snapshot) {
    kit::Row row{.key = place::kCleanup, .title = Loc("burner_cleanup_title")};
    const std::string state = snapshot.cleanup_read ? snapshot.cleanup_read->state : urnet::SidecarReadLoading;
    if (state == urnet::SidecarReadContent) {
      row.title = Say("burner_cleanup_count", std::wstring{CountText(snapshot.cleanup_count)});
      row.end = kit::End::Go();
      row.press = [this] { context().open({place::kCleanup}); };
    } else if (state == urnet::SidecarReadLoading) {
      row.end = kit::End::Busy(Loc("burner_cleanup_title"));
    } else if (state == urnet::SidecarReadEmpty) {
      row.supporting = Loc("burner_cleanup_empty");
    } else {
      row.supporting = Loc("load_failed");
      row.end = kit::End::Act({.label = Loc("retry"), .run = [this] {
                                 Act([](const Tools& tools) { tools.countCleanup(); });
                               }});
    }
    return row;
  }

  // Where copies of new mail go, outside the network.
  kit::Item ForwardingItem(const std::string& stateId) {
    return {.key = "forwarding",
            .part = kit::Group{{{.key = place::kForwarding,
                                 .title = Loc("burner_forwarding"),
                                 .end = kit::End::Go(WordsOf(ForwardingKey(stateId))),
                                 .press = [this] { context().open({place::kForwarding}); }}}}};
  }

  // Where they are added, set up again and removed.
  void ToCalendars() { context().follow(Section::Account, {{"settings"}, {"calendars"}}); }

  void AddCalendars(std::vector<kit::Item>& items, const ToolsSnapshot& snapshot) {
    items.push_back({.key = "calendars-title", .part = kit::SectionTitle{.text = Loc("calendar_links_title")}});
    ReadWords words;
    words.empty = Localized("calendar_links_empty");
    words.failed = Localized("calendar_links_failed");
    words.notAllowed = Localized("calendar_links_refused");
    kit::Item read = PartReadItem("calendars-read", snapshot.calendar_read, words);
    auto& part = std::get<kit::Read>(read.part);
    part.skeletonRowCount = 1;
    part.inCard = true;
    if (snapshot.calendar_read && snapshot.calendar_read->state == urnet::SidecarReadEmpty) {
      part.action = kit::Action{.label = Loc("calendar_add"), .run = [this] { ToCalendars(); }};
    }
    items.push_back(std::move(read));
    std::vector<kit::Row> rows;
    for (const auto& calendar : ValuesOf(snapshot.calendars)) {
      const hstring label = NameText(calendar.label);
      const hstring own = NameText(calendar.calendar);
      rows.push_back({.key = "calendar:" + calendar.repo_id,
                      .title = label.empty() ? own : label,
                      .supporting = FactsLine({label.empty() ? hstring{} : own, AddressText(calendar.host),
                                               Loc(calendar.writable ? "calendar_links_writable"
                                                                     : "calendar_links_read_only"),
                                               calendar.default_ ? Loc("calendar_links_default") : hstring{}}),
                      .end = kit::End::Go(),
                      .press = [this] { ToCalendars(); }});
    }
    if (!rows.empty()) items.push_back({.key = "calendars", .part = kit::Group{std::move(rows)}});
    items.push_back({.key = "events",
                     .part = kit::Group{{{.key = "automatic_approvals",
                                          .title = Loc("burner_mail_tools_events"),
                                          .supporting = WordsOf(EventsModeKey(snapshot.events_mode_id)),
                                          .end = kit::End::Go(),
                                          .press = [this] {
                                            context().follow(Section::Account, {{"settings"}, {"automatic_approvals"}});
                                          }}}}});
  }

  const bool chosen_;
  std::optional<ToolsSnapshot> shown_;
  std::optional<SpamSnapshot> spam_;
  HeldList<urnet::SidecarMailToolsInbox> inboxes_;
};

}  // namespace

ScreenPtr MakeMailTools(const ScreenContext& context) {
  auto screen = std::make_shared<MailToolsScreen>(context);
  screen->Connect();
  return screen;
}

ScreenPtr PreviewMailTools(const ScreenContext& context, const std::string& tools) {
  return PreviewMailToolsWithSpam(context, tools, {});
}

ScreenPtr PreviewMailToolsWithSpam(const ScreenContext& context, const std::string& tools, const std::string& spam) {
  auto screen = std::make_shared<MailToolsScreen>(context);
  screen->ShowSample(SnapshotOf<ToolsSnapshot>(tools).value_or(ToolsSnapshot{}));
  if (const auto reads = SnapshotOf<SpamSnapshot>(spam)) screen->ShowSpam(&*reads);
  return screen;
}

}  // namespace urnw::sidecar::burner
