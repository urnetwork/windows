// The Block Wizard (B23), its summary (B24), one sender from a message (B26), and one
// decision of Blocked senders changed. Nothing is blocked before the person confirms the
// summary.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Windows.System.h>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;

using Cleanup = urnet::SidecarMailCleanupViewController;
using CleanupSnapshot = urnet::SidecarMailCleanupSnapshot;
using Card = urnet::SidecarMailCleanupCard;

class CleanupScreen final : public ControllerScreen<Cleanup, CleanupSnapshot> {
 public:
  explicit CleanupScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc(context.route.screen == place::kBlockSender ? "burner_cleanup_sender"
                                                                                  : "burner_cleanup_title")),
        single_(route().screen == place::kBlockSender) {
    if (!single_) {
      page().SetMenu(
          {{.label = Loc("burner_cleanup_history"), .run = [this] { this->context().open({place::kBlocked}); }}});
    }
  }

  void Connect() {
    Open([to = route()](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      Cleanup cleanup = sidecar.openMailCleanupViewController(api);
      if (!cleanup) return cleanup;
      if (to.screen == place::kBlockSender) {
        cleanup.showSender(to.argument);
      } else if (to.screen == place::kChangeSender) {
        cleanup.showChange(PartOf(to.argument, 0), PartOf(to.argument, 1));
      } else {
        cleanup.showCleanup(to.argument == "spam");
      }
      return cleanup;
    });
    // a swipe's two answers, and the way back, from the keyboard
    root().KeyDown([weak = weak_from_this()](const auto&, const xaml::Input::KeyRoutedEventArgs& args) {
      const auto self = std::static_pointer_cast<CleanupScreen>(weak.lock());
      if (self && self->OnKey(args.Key())) args.Handled(true);
    });
  }

  void Draw(const CleanupSnapshot* snapshot) override {
    if (!snapshot) {
      page().SetAction({});
      page().SetFoot({});
      Show({ReadItem(nullptr, {})});
      return;
    }
    held_ = *snapshot;
    // of one sender: they are decided already, or a cleanup is not finished
    ReadWords words;
    words.empty = Localized(single_ ? "burner_cleanup_history" : "burner_cleanup_empty");
    words.failed = Localized("load_failed");
    std::vector<kit::Item> items;
    AddSaid(items, "said", ChangeTaskText(held_.task), kit::Tone::Caution);
    items.push_back(ReadItem(snapshot, words));
    page().SetAction({});
    std::vector<kit::Action> foot;
    if (HasContent(held_)) {
      const Card* card = CardNow();
      if (card) {
        AddCard(items, *card);
        foot = CardActions(*card);
      } else if (held_.page == urnet::SidecarMailCleanupPageSummary) {
        AddSummary(items);
        foot = SummaryActions();
      } else if (held_.page == urnet::SidecarMailCleanupPageDone) {
        items.push_back(MessageItem(
            "done", Say("burner_cleanup_cleaned", std::wstring{CountText(held_.blocked_count)}),
            kit::Action{.label = Loc("burner_cleanup_history"),
                        .run = [this] { context().open({place::kBlocked}); }}));
        if (0 < held_.left_count) {
          foot.push_back({.label = Loc("burner_cleanup_more"),
                          .run = [this] { Act([](const Cleanup& cleanup) { cleanup.more(); }); }});
        }
        foot.push_back({.label = Loc("done"), .run = context().back});
      } else {
        items.push_back(MessageItem("none", winrt::hstring{words.empty}));
      }
    }
    page().SetFoot(std::move(foot));
    Show(std::move(items));
  }

 private:
  bool IsOne() const { return held_.page == urnet::SidecarMailCleanupPageCard; }
  bool IsBusy() const { return held_.saving || IsRunning(held_.task); }
  // The card that shows, one of the wizard's or the message's sender.
  const Card* CardNow() const {
    if (!IsOne() && held_.page != urnet::SidecarMailCleanupPageSender) return nullptr;
    const auto& cards = ValuesOf(held_.cards);
    if (held_.index < 0 || static_cast<int64_t>(cards.size()) <= held_.index) return nullptr;
    return &cards[static_cast<size_t>(held_.index)];
  }

  // ---- one sender ----

  void AddCard(std::vector<kit::Item>& items, const Card& card) {
    const hstring name = AddressText(card.name);
    if (single_) {
      items.push_back({.key = "question",
                       .part = kit::Words{Say("burner_cleanup_question", InSentence(card.name)),
                                          kit::WordsUse::Heading}});
    } else {
      AddProgress(items, name);
    }
    if (!card.key.empty() && held_.failed_key == card.key) {
      items.push_back(MessageItem("unsaved", Loc("burner_group_write_unknown")));
    }
    // what the sender is known by, where it is not its name
    const std::string id = card.key.substr(card.key.find(':') + 1);
    const hstring kind = WordsOf(SenderKindKey(card.kind));
    std::vector<hstring> reasons;
    for (const std::string& reason : ValuesOf(card.reason_ids)) {
      const hstring words = WordsOf(SenderReasonKey(reason));
      // what the line over it says already is not said again
      if (words != kind && std::find(reasons.begin(), reasons.end(), words) == reasons.end()) reasons.push_back(words);
    }
    std::vector<kit::Row> rows{{.key = "sender",
                                .title = name,
                                .supporting = FactsLine({id == card.name ? hstring{} : AddressText(id),
                                                         kind,
                                                         card.verified ? Loc("burner_cleanup_verified") : hstring{}})},
                               {.key = "stats",
                                .title = Say("burner_cleanup_stats", std::wstring{CountText(card.message_count)},
                                             std::wstring{CountText(card.opened_count)}),
                                .supporting = FactsLine(reasons)}};
    // whether its list is asked to stop, unless the reasons have just said why not
    const hstring why = WordsOf(UnsubscribeWhyKey(card.why_id));
    if (std::find(reasons.begin(), reasons.end(), why) == reasons.end()) rows.push_back({.key = "why", .title = why});
    // a few of its subjects, a line each
    std::wstring subjects;
    for (const std::string& subject : ValuesOf(card.subjects)) {
      if (!subjects.empty()) subjects += L"\n";
      subjects += WrittenText(subject);
    }
    if (!subjects.empty()) rows.push_back({.key = "subjects", .title = hstring{subjects}, .whole = true});
    items.push_back({.key = "sender", .part = kit::Group{std::move(rows)}});
    if (single_) items.push_back({.key = "refusal", .part = kit::Note{Loc("burner_cleanup_refusal")}});
    AddBack(items);
  }

  // "3 of 12": a screen reader hears whom the next choice is about.
  void AddProgress(std::vector<kit::Item>& items, const hstring& name) {
    const hstring words =
        FactsLine({Say("burner_cleanup_progress", std::wstring{CountText(held_.index + 1)},
                       std::wstring{CountText(static_cast<int64_t>(ValuesOf(held_.cards).size()))}),
                   held_.resumed ? Loc("burner_cleanup_resume") : hstring{}});
    items.push_back({.key = "progress",
                     .part = kit::Custom{.make = [] { return kit::MakeText(L"KitDetailTextStyle"); },
                                         .update = [words, name](const kit::FrameworkElement& element) {
                                           const auto line = element.as<xaml::Controls::TextBlock>();
                                           if (line.Text() == words) return;
                                           line.Text(words);
                                           xaml::Automation::AutomationProperties::SetName(line,
                                                                                           FactsLine({name, words}));
                                           Announce(line);
                                         }}});
  }

  // The card before this one, where there is one.
  void AddBack(std::vector<kit::Item>& items) {
    if (!held_.can_back) return;
    items.push_back({.key = "back",
                     .part = kit::Actions{{{.label = Loc("back"),
                                            .run = [this] { Act([](const Cleanup& cleanup) { cleanup.back(); }); },
                                            .enabled = !IsBusy()}}}});
  }

  // Keep and the main choice under the card, and Later in the bar.
  std::vector<kit::Action> CardActions(const Card& card) {
    const bool busy = IsBusy();
    if (!IsOne()) {
      return {{.label = WordsOf(ChoiceKey(card.primary)),
               .run = [this, key = card.key] { Act([key](const Cleanup& cleanup) { cleanup.blockSender(key); }); },
               .enabled = !held_.saving || IsRunning(held_.task),
               .busy = IsRunning(held_.task)},
              {.label = Loc("cancel"), .run = context().back}};
    }
    const auto choose = [this, busy, key = card.key](const std::string& choice) {
      return kit::Action{.label = WordsOf(ChoiceKey(choice)),
                         .run = [this, key, choice] { Choose(key, choice); },
                         .enabled = !busy};
    };
    page().SetAction(choose(urnet::SidecarMailCleanupLater));
    return {choose(card.primary), choose(urnet::SidecarMailCleanupKeep)};
  }

  void Choose(const std::string& key, const std::string& choice) {
    Act([key, choice](const Cleanup& cleanup) { cleanup.choose(key, choice); });
  }

  bool OnKey(winrt::Windows::System::VirtualKey key) {
    using winrt::Windows::System::VirtualKey;
    const Card* card = CardNow();
    if (!card || !IsOne() || IsBusy()) return false;
    if (key == VirtualKey::Right) {
      Choose(card->key, urnet::SidecarMailCleanupKeep);
    } else if (key == VirtualKey::Left) {
      Choose(card->key, card->primary);
    } else if (key == VirtualKey::Back && held_.can_back) {
      Act([](const Cleanup& cleanup) { cleanup.back(); });
    } else {
      return false;
    }
    return true;
  }

  // ---- every choice, before anything is blocked ----

  void AddSummary(std::vector<kit::Item>& items) {
    items.push_back({.key = "counts",
                     .part = kit::Words{Say("burner_cleanup_summary", std::wstring{CountText(held_.blocked_count)},
                                            std::wstring{CountText(held_.kept_count)},
                                            std::wstring{CountText(held_.later_count)})}});
    if (0 < held_.unsubscribing_count) {
      items.push_back({.key = "background",
                       .part = kit::Note{Say("burner_cleanup_background",
                                             std::wstring{CountText(held_.unsubscribing_count)})}});
    }
    items.push_back({.key = "refusal", .part = kit::Note{Loc("burner_cleanup_refusal")}});
    std::vector<kit::Row> rows;
    for (const Card& card : ValuesOf(held_.cards)) {
      rows.push_back({.key = "choice:" + card.key,
                      .title = AddressText(card.name),
                      .end = kit::End::Go(WordsOf(ChoiceKey(card.choice))),
                      .press = [this, key = card.key] {
                        Act([key](const Cleanup& cleanup) { cleanup.editCard(key); });
                      }});
    }
    if (!rows.empty()) items.push_back({.key = "choices", .part = kit::Group{std::move(rows)}});
    AddBack(items);
  }

  std::vector<kit::Action> SummaryActions() {
    const bool running = IsRunning(held_.task);
    return {{.label = Loc("done"),
             .run = [this, review = held_.review] { Act([review](const Cleanup& cleanup) { cleanup.finish(review); }); },
             .enabled = running || (held_.can_finish && !held_.saving),
             .busy = running}};
  }

  const bool single_;
  CleanupSnapshot held_;
};

}  // namespace

ScreenPtr MakeCleanup(const ScreenContext& context) {
  auto screen = std::make_shared<CleanupScreen>(context);
  screen->Connect();
  return screen;
}

ScreenPtr PreviewCleanup(const ScreenContext& context, const std::string& cleanup) {
  auto screen = std::make_shared<CleanupScreen>(context);
  screen->ShowSample(SnapshotOf<CleanupSnapshot>(cleanup).value_or(CleanupSnapshot{}));
  return screen;
}

}  // namespace urnw::sidecar::burner
