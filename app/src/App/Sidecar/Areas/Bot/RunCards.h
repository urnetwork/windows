// What stands round a run's thread (T1): how far its work is, its deadline (T33), and
// what waits on the person: approvals, a delivery that didn't pass its review (T71),
// what the run asks for (T22, T23, T70) and its agents' questions (T32).
//
// What the person decides by is shown whole, before the buttons that decide it.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Core/KeyedViews.h"
#include "Sidecar/Shell/ReadThrough.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// The controllers' own functions, each called where its controller is held.
struct RunCardActs {
  std::function<void(std::function<void(const urnet::SidecarRunDeadlineViewController&)>)> deadline;
  std::function<void(std::function<void(const urnet::SidecarAgentApprovalsViewController&)>)> approvals;
  std::function<void(std::function<void(const urnet::SidecarDeliveriesViewController&)>)> deliveries;
  std::function<void(std::function<void(const urnet::SidecarRunRequestsViewController&)>)> requests;
  std::function<void(std::function<void(const urnet::SidecarRunQuestionsViewController&)>)> questions;
  // the run's details
  std::function<void()> details;
  // another time for the deadline
  std::function<void()> changeDue;
  // the whole of what is accepted, of the request `key`
  std::function<void(const std::string& key)> disclosure;
  // the whole request of a delivery, which its card may show in part
  std::function<void(const std::string& text)> request;
  // the connected services, with what an agent asked for chosen
  std::function<void(const urnet::SidecarRunRequestService& service)> connect;
  // the page of the person's provider key `key`
  std::function<void(const std::string& key)> providerKey;
  // the compute balance's page, where credit is added
  std::function<void()> credit;
};

// Which text of a field came from its controller and not from the person: a controller
// says back what was typed, and only one that it cleared or restored takes its place.
class TypedFields {
 public:
  struct Fill {
    hstring text;
    int64_t number = 0;
  };
  // `now` is a snapshot's.
  Fill Of(const std::string& key, const std::string& now);
  void Typed(const std::string& key, const std::string& text) { fields_[key].typed = text; }

 private:
  struct Field {
    std::string typed;
    std::string seen;
    int64_t number = 1;
  };
  std::map<std::string, Field> fields_;
};

// How far along the run is and whether anything works on it now (T26). The whole of it
// is the button that opens the plan.
class WorkBar : private Lives {
 public:
  explicit WorkBar(std::function<void()> open);
  kit::FrameworkElement root() const { return button_; }
  // Nothing for none. A run without a plan has one line and no bar, "Working · 12 files
  // read · 3 written", and nothing where it did nothing and does nothing. In a low window
  // only one line stands under the bar: what it does now, or else how far it is.
  void Show(const urnet::SidecarWorkStatus* status, bool low);

 private:
  winrt::Microsoft::UI::Xaml::Controls::Button button_;
  const std::shared_ptr<kit::Column> lines_ = kit::Column::MakeHead();
};

// How much room the deadline has: all it says, one row whose actions are in its menu, or
// that row with one line.
enum class DeadlineSize { Whole, Row, Line };

// The run's deadline with what the person can do about it, or for a run without one
// what it understood. Nothing where it has neither. It is Whole where it waits for the
// person, whatever the room.
void AddDeadline(std::vector<kit::Item>& items, const urnet::SidecarRunDeadlineSnapshot& deadline, bool running,
                 DeadlineSize size, const RunCardActs& acts);

// One thing that waits on the person: everything they decide by, and last what they can
// do about it.
struct WaitingCard {
  std::string key;
  hstring title;
  std::vector<kit::Item> items;
  // Stands right over the actions and never scrolls: nobody decides without having had it
  // in sight. In a low window its short form stands there, and it is with the text.
  hstring warning;
  hstring shortWarning;
  // why the last answer was not taken, there too
  hstring problem;
  // The title says only what the actions say, and goes where there is no room for it.
  bool plainTitle = false;
  // in a low window only its first action stands and the others are in its menu. Not for
  // a card whose actions are different answers
  bool folds = false;
  // In a low window what agrees stands after the text and not beside its first line: the
  // reasons come before it, and only what refuses is always in sight.
  bool yesAfter = false;
  // What is asked, where it can change under the same key: another request starts again
  // (decision 1155), and what came of the last answer doesn't make it one.
  std::string asked;
  // The item or the row that ends what is agreed to, as the recommended answer does with
  // others under it; "" for the end of the text.
  std::string lastAsked;
};

// Those cards one under another, each outlined. One that is still there keeps what is
// typed in it, and the focus. Where a card has less room than it needs, its text scrolls
// in it, its warning and its buttons stay, and what agrees waits for the end of the text.
class WaitingCards : private Lives {
 public:
  // `resized` runs when a card's text or its buttons take another height.
  explicit WaitingCards(std::function<void()> resized = {});
  kit::FrameworkElement root() const { return panel_; }
  void Show(const std::vector<WaitingCard>& cards);
  // Whether there is little height, for the cards that fold then.
  void SetLow(bool low);
  // The most a card may take. All it needs, until this is said.
  void SetRoom(double height);
  // What the first one takes with its warning, its buttons and this many lines of its text.
  // 0 for none.
  double least(int lines);

 private:
  struct Card {
    winrt::Microsoft::UI::Xaml::Controls::Border root;
    winrt::Microsoft::UI::Xaml::Controls::TextBlock title{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::ScrollViewer text;
    std::unique_ptr<ReadThrough> read;
    std::shared_ptr<kit::Column> parts;
    std::string lastAsked;
    // the warning and the problem
    winrt::Microsoft::UI::Xaml::Controls::TextBlock pinned{nullptr};
    std::shared_ptr<kit::Column> acts;
    // its text and its buttons as the card has them, before any waits
    std::vector<kit::Item> texts;
    std::vector<kit::Item> given;
  };
  std::shared_ptr<Card> Make();
  // Draws both, with what agrees off until the end of the text was in view.
  static void Draw(const Card& card);
  // its edge, what is pinned and its buttons
  static double Fixed(const Card& card);
  void ShowTitles();

  const std::function<void()> resized_;
  double room_ = std::numeric_limits<double>::infinity();
  winrt::Microsoft::UI::Xaml::Controls::StackPanel panel_;
  KeyedViews<std::shared_ptr<Card>> cards_;
  std::vector<WaitingCard> shown_;
  bool low_ = false;
};

WaitingCard ApprovalCard(const urnet::SidecarAgentApproval& approval, const RunCardActs& acts);
// One that this device may not decide: what is asked, and where to decide.
WaitingCard ApprovalElsewhereCard(const std::string& key, const urnet::SidecarThreadApprovalView& approval);
// A question that a session on another device asks. `answer` takes the answer as the sdk
// does (RespondUi's JSON). Without it, the card says where to answer.
struct DialogState {
  std::function<void(const std::string& requestId, const std::string& responseJson)> answer;
  // an answer to a dialog is on its way, to this one where `sending`
  bool idle = true;
  bool sending = false;
  // why the last answer was not taken, "" for none
  hstring problem;
  // what is typed in it, and what runs with each change of that
  std::string text;
  std::function<void(const std::string& requestId, const std::string& text)> edited;
  // opens the page of who can read the work, which any device can accept
  std::function<void()> tiers;
};
WaitingCard DialogCard(const urnet::SidecarThreadRow& row, const DialogState& state, TypedFields& fields);
// In a run `openRun` is null: it is the run.
WaitingCard DeliveryCard(const urnet::SidecarDelivery& delivery, const RunCardActs& acts,
                         std::function<void()> openRun = {});
WaitingCard RequestCard(const urnet::SidecarRunRequest& request, const RunCardActs& acts, TypedFields& fields);
// Whether the question still takes an answer; one that doesn't stands in the thread.
bool WaitsForAnswer(const urnet::SidecarRunQuestion& question);
// The parts of a question, each with its answers to choose from and a line for the
// person's own. `named`: the one part's question stands over them already.
struct QuestionActs {
  std::function<void(int64_t part, int64_t option, bool chosen)> choose;
  // "" takes the person's own words back
  std::function<void(int64_t part, const std::string& text)> other;
};
void AddQuestionParts(std::vector<kit::Item>& items, const std::string& key,
                      const std::vector<urnet::SidecarRunQuestionPart>& parts, bool named, bool enabled,
                      const QuestionActs& acts, TypedFields& fields);
WaitingCard QuestionCard(const urnet::SidecarRunQuestion& question, const RunCardActs& acts, TypedFields& fields);

}  // namespace urnw::sidecar::bot
