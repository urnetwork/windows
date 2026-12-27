// Spam (Mail tools > Spam): the model that reads new mail for spam beside the filter, and
// who is told of what the person marks as spam. Both are the same on all of the person's
// devices. A model off this device is asked about first, with who can read the mail.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/TierParts.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

using Spam = urnet::SidecarMailSpamViewController;
using SpamSnapshot = urnet::SidecarMailSpamSnapshot;
using Choice = urnet::SidecarMailSpamChoice;

constexpr const char* kDisclosures = "disclosures";

hstring ChoiceName(const Choice& choice) {
  const char* key = SpamChoiceKey(choice.kind_id);
  // the device's own has its model's name beside it, any other goes by that alone
  if (!key) return NameText(choice.model_name);
  return FactsLine({Loc(key), NameText(choice.model_name)});
}

// Who can read what the model gets, "" for the filter.
hstring ChoiceLine(const Choice& choice) {
  const SpamLine line = SpamChoiceLine(choice.kind_id);
  if (!line.key) return {};
  return line.names ? Say(line.key, InSentence(choice.provider_name)) : Loc(line.key);
}

class SpamScreen final : public ControllerScreen<Spam, SpamSnapshot> {
 public:
  explicit SpamScreen(const ScreenContext& context) : ControllerScreen(context, Loc("burner_spam_title")) {}

  void Connect() {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openMailSpamViewController(api); });
  }

  // For a preview: the question about the choice with this id.
  void AskSample(const std::string& id) {
    asks_ = id;
    DrawAsk();
  }

  void Draw(const SpamSnapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    ReadWords words;
    words.empty = words.failed = Localized("load_failed");
    std::vector<kit::Item> items;
    if (snapshot) AddError(items, *snapshot);
    items.push_back(ReadItem(snapshot, words));
    if (snapshot && HasContent(*snapshot)) {
      AddChoices(items, *snapshot);
      AddReports(items, *snapshot);
    }
    Show(std::move(items));
    DrawAsk();
  }

  // Back from the disclosure that stood in the way: the model that the person asked for is
  // asked for again. One that they didn't accept there is refused as before.
  bool FocusRow(const Route& closed) override {
    if (closed.screen == kDisclosures && waits_) Choose(*std::exchange(waits_, std::nullopt));
    return Screen::FocusRow(closed);
  }

 private:
  void Choose(const std::string& id) {
    Act([id](const Spam& spam) { spam.choose(id); });
  }

  const Choice* Find(const std::string& id) const {
    if (!shown_) return nullptr;
    for (const Choice& choice : ValuesOf(shown_->choices)) {
      if (choice.id == id) return &choice;
    }
    return nullptr;
  }

  void AddChoices(std::vector<kit::Item>& items, const SpamSnapshot& snapshot) {
    kit::Group group;
    for (const Choice& choice : ValuesOf(snapshot.choices)) {
      const hstring name = ChoiceName(choice);
      kit::Row row{.key = choice.key,
                   .title = name,
                   .whole = true,
                   .pill = bot::TierPill(choice.tier_id),
                   .supporting = bot::RowLines({ChoiceLine(choice), WordsOf(SpamWhyKey(choice.not_here_id))}),
                   .end = choice.working ? kit::End::Busy(name) : kit::End::Choice(choice.selected),
                   .enabled = choice.can_choose || choice.selected || choice.working};
      if (choice.can_choose) {
        row.press = [this, id = choice.id, asks = SpamChoiceAsks(choice.kind_id)] {
          if (!asks) return Choose(id);
          asks_ = id;
          DrawAsk();
        };
      }
      group.rows.push_back(std::move(row));
      if (!snapshot.refused_id.empty() && snapshot.refused_model_id == choice.id) {
        group.rows.push_back(RefusedRow(snapshot));
      }
      if (choice.can_get_model) {
        group.rows.push_back({.key = choice.key + ":model",
                              .title = Loc("burner_rule_get_model"),
                              .end = kit::End::Go(),
                              .press = [this] { context().follow(Section::Account, {{"settings"}, {"models"}}); }});
      }
    }
    items.push_back({.key = "model-title", .part = kit::SectionTitle{.text = Loc("burner_spam_model")}});
    items.push_back({.key = "model-line", .part = kit::Note{Loc("burner_spam_model_line")}});
    if (!group.rows.empty()) items.push_back({.key = "models", .part = std::move(group)});
  }

  // Under the model that was asked for: why it wasn't chosen. Who can read the mail is read
  // and accepted where the app's disclosures are.
  kit::Row RefusedRow(const SpamSnapshot& snapshot) {
    const hstring why = WordsOf(SpamWhyKey(snapshot.refused_id));
    kit::Row row{.key = "refused", .title = why, .whole = true};
    if (snapshot.refused_id == urnet::SidecarMailSpamDisclosure && !snapshot.disclosure_id.empty()) {
      row.end = kit::End::Go();
      row.press = [this, model = snapshot.refused_model_id, id = snapshot.disclosure_id] {
        waits_ = model;
        context().open({kDisclosures, id});
      };
    } else {
      row.end = kit::End::Act(
          {.label = Loc("dismiss"), .run = [this] { Act([](const Spam& spam) { spam.clearError(); }); }});
    }
    return row;
  }

  // Before a model off this device gets any mail: who can read it, what it gets, and what
  // pays for it. The button waits until all of that was in view.
  void DrawAsk() {
    const Choice* choice = asks_ ? Find(*asks_) : nullptr;
    if (!choice || !choice->can_choose) {
      asks_.reset();
      ask_.Close();
      return;
    }
    const hstring reads = ChoiceLine(*choice);
    SheetParts parts{.title = Say("burner_spam_model_ask_title", InSentence(choice->model_name))};
    if (!reads.empty()) parts.items.push_back({.key = "reads", .part = kit::Words{reads}});
    parts.items.push_back({.key = "line", .part = kit::Words{Loc("burner_spam_model_ask_line")}});
    parts.action = {.label = Loc("burner_spam_model_use"),
                    .run =
                        [this, id = choice->id] {
                          asks_.reset();
                          Choose(id);
                          ask_.Close();
                        },
                    .agrees = true};
    parts.asked = choice->id + "\n" + winrt::to_string(reads);
    ask_.Show(root(), context(), std::move(parts), [this] { asks_.reset(); });
  }

  // Whom the person's reports of spam may tell: URnetwork where the message came through
  // it, and the sender's provider. What a report sends always stands whole under its switch.
  void AddReports(std::vector<kit::Item>& items, const SpamSnapshot& snapshot) {
    if (!snapshot.has_reports) return;
    items.push_back({.key = "report",
                     .part = kit::Group{{{.key = "report",
                                          .title = Loc("burner_spam_report"),
                                          .whole = true,
                                          .end = kit::End::Switch(snapshot.reports, [this](bool on) { Report(on); }),
                                          .enabled = snapshot.can_set_reports}}}});
    items.push_back({.key = "report-notice", .part = kit::Note{Loc("burner_spam_report_notice")}});
    if (snapshot.reports_wait) {
      items.push_back({.key = "report-wait", .part = kit::Note{Loc("burner_spam_report_wait")}});
      items.push_back({.key = "report-agree",
                       .part = kit::Actions{.actions = {{.label = Loc("burner_spam_report_agree"),
                                                         .run = [this] { Report(true); },
                                                         .enabled = snapshot.can_set_reports}}}});
    }
    items.push_back({.key = "report-provider",
                     .part = kit::Group{{{.key = "report-provider",
                                          .title = Loc("burner_spam_report_provider"),
                                          .whole = true,
                                          .supporting = Loc("burner_spam_report_provider_line"),
                                          .end = kit::End::Switch(snapshot.provider_reports,
                                                                  [this](bool on) {
                                                                    Act([on](const Spam& spam) {
                                                                      spam.setProviderReports(on);
                                                                    });
                                                                  }),
                                          .enabled = snapshot.can_set_reports}}}});
    items.push_back({.key = "report-tap", .part = kit::Note{Loc("burner_spam_report_tap")}});
  }
  void Report(bool on) {
    Act([on](const Spam& spam) { spam.setReports(on); });
  }

  // Why the last act was not done, until the person has read it.
  void AddError(std::vector<kit::Item>& items, const SpamSnapshot& snapshot) {
    if (snapshot.error_id.empty()) return;
    const bool offline = snapshot.error_id == urnet::SidecarMailSpamErrorOffline;
    items.push_back(bot::NoticeItem("error", Loc(offline ? "burner_spam_offline" : "burner_spam_failed"),
                                    kit::Tone::Caution, [this] { Act([](const Spam& spam) { spam.clearError(); }); }));
  }

  std::optional<SpamSnapshot> shown_;
  // the choice that is asked about
  std::optional<std::string> asks_;
  // the one that waits for its disclosure, while that is open
  std::optional<std::string> waits_;
  // last, so it closes while what it draws still stands
  SheetSlot ask_;
};

}  // namespace

ScreenPtr MakeSpam(const ScreenContext& context) {
  auto screen = std::make_shared<SpamScreen>(context);
  screen->Connect();
  return screen;
}

ScreenPtr PreviewSpam(const ScreenContext& context, const std::string& spam, const std::string& asks) {
  auto screen = std::make_shared<SpamScreen>(context);
  screen->ShowSample(SnapshotOf<SpamSnapshot>(spam).value_or(SpamSnapshot{}));
  if (!asks.empty()) screen->AskSample(asks);
  return screen;
}

}  // namespace urnw::sidecar::burner
