// The Team's plan (A4): what it adds, what it costs and what the person should know before
// they pay; and the seats of a Team that has it (TM1), changed only with the price in view.
// What is for sale here, at what price, and what a payment stands at are the controller's.
// No price is written in the app.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <winrt/Windows.Globalization.NumberFormatting.h>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamPlan.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Areas/Compute/PlanWords.h"
#include "Sidecar/Areas/Settings/AskedPage.h"
#include "Sidecar/Areas/Storage/Storage.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Plans.h"

namespace urnw::sidecar::account {
namespace {

using Snapshot = PlanSnapshot;
using Term = urnet::SidecarTeamPlanTerm;
using PlanNote = urnet::SidecarTeamPlanNote;
using Purchase = urnet::SidecarTeamPlanPurchase;
using Seats = urnet::SidecarTeamPlanSeats;
using SeatChange = urnet::SidecarTeamSeatChange;
using Subscription = urnet::SidecarTeamPlanSubscription;
using kit::hstring;
using pages::Loc;

constexpr int64_t kNanoOfCent = 10'000'000;

const urnet::SidecarComputeButton& ButtonOf(const Snapshot& now) {
  static const urnet::SidecarComputeButton none{};
  return now.button ? *now.button : none;
}

const Purchase& PurchaseOf(const Snapshot& now) {
  static const Purchase none{};
  return now.purchase ? *now.purchase : none;
}

const SeatChange& ChangeOf(const Snapshot& now) {
  static const SeatChange none{};
  return now.change ? *now.change : none;
}

const Term* ChosenTerm(const Snapshot& now) {
  const std::vector<Term>& terms = ValuesOf(now.terms);
  const auto chosen = std::find_if(terms.begin(), terms.end(), [](const Term& term) { return term.chosen; });
  return chosen == terms.end() ? nullptr : &*chosen;
}

hstring TermName(const std::string& id) {
  if (id == urnet::SidecarTeamTermMonth) return Loc("monthly");
  if (id == urnet::SidecarTeamTermYear) return Loc("yearly");
  return {};
}

// Who bills a plan and where it is changed or ended, "" for one paid in crypto, which has
// no such place.
hstring BilledBy(const std::string& market) {
  if (market == "stripe") return Loc("compute_monthly_stripe");
  if (market == "apple") return Loc("compute_monthly_app_store");
  if (market == "google") return Loc("compute_monthly_google_play");
  return {};
}

// The storage with URnetwork that all paid seats include together. "" for none, and where
// the service doesn't say.
hstring StorageIncluded(int64_t byteCount) {
  return byteCount <= 0 ? hstring{} : Say("team_storage_included", SizeInSentence(byteCount));
}

// What a card is charged: an amount in its currency's smallest unit. "" in a currency that
// Windows doesn't know: how many of the smallest make one isn't known then either.
hstring ChargeText(int64_t amount, std::string currency) {
  for (char& letter : currency) {
    if ('a' <= letter && letter <= 'z') letter -= 'a' - 'A';
  }
  if (currency == "USD") return kit::MoneyText(amount * kNanoOfCent, kit::MoneyForm::Balance);
  try {
    // it comes with the currency's own number of digits
    winrt::Windows::Globalization::NumberFormatting::CurrencyFormatter formatter(winrt::to_hstring(currency));
    formatter.IsGrouped(true);
    return formatter.FormatDouble(static_cast<double>(amount) / std::pow(10.0, formatter.FractionDigits()));
  } catch (const winrt::hresult_error&) {
    return {};
  }
}

// Why nothing is for sale here, "" where the page says it by itself.
hstring NotSoldWords(const std::string& reason) {
  if (reason == urnet::SidecarTeamReasonComingSoon) return Loc("coming_soon");
  if (reason == urnet::SidecarTeamReasonElsewhere) return Loc("compute_plan_change_there");
  if (reason == urnet::SidecarComputeReasonOwnStorage) return Loc("plan_own_storage");
  if (reason == urnet::SidecarComputeReasonNotSoldHere) return Loc("compute_plan_not_here");
  if (reason == urnet::SidecarComputeReasonBetaBuild) return Loc("compute_plan_test_build");
  return {};
}

// Why no seat can be added or removed, "" where the page's button sells them.
hstring SeatsOffWords(const std::string& reason) {
  if (reason == urnet::SidecarTeamReasonElsewhere) return Loc("compute_plan_change_there");
  if (reason == urnet::SidecarTeamReasonFixed) return Loc("team_plan_from_before");
  if (reason == urnet::SidecarTeamReasonPaymentDue) return Loc("team_plan_payment_due");
  if (reason == urnet::SidecarTeamReasonInStore) return Loc("team_plan_in_store");
  if (reason == urnet::SidecarTeamReasonLeast) return Loc("team_plan_least");
  if (reason == urnet::SidecarTeamReasonComingSoon) return Loc("coming_soon");
  if (reason == urnet::SidecarComputeReasonOwnStorage) return Loc("plan_own_storage");
  if (reason == urnet::SidecarTeamReasonUnread) return Loc("team_plan_failed");
  return {};
}

// Why a payment or a change of the seats did not go through. `inUse` and `least` are the
// numbers that its sentence may name.
hstring PlanError(const std::string& id, const std::string& message, int64_t inUse, int64_t least) {
  if (id == urnet::SidecarTeamPlanErrorOtherTeam) return Loc("team_plan_other_team");
  if (id == urnet::SidecarTeamPlanErrorInUse) return Say("team_seats_in_use", inUse);
  if (id == urnet::SidecarTeamPlanErrorTooFew) return Say("team_seats_too_few", least);
  if (id == urnet::SidecarTeamPlanErrorTooMany) return Loc("team_seats_too_many");
  if (id == urnet::SidecarTeamPlanErrorBusy) return Loc("team_seats_busy");
  if (id == urnet::SidecarTeamPlanErrorSeatsMoved || id == urnet::SidecarTeamPlanErrorQuoteOld) {
    return Loc("team_seats_changed");
  }
  if (id == urnet::SidecarTeamPlanErrorPayment) return Loc("team_seats_refused");
  if (const hstring words = compute::ErrorWords(id, {}); !words.empty()) return words;
  if (id == urnet::SidecarTeamErrorRole && message.empty()) return Loc("team_reason_role");
  return RefusalText(id, message);
}

// What is said of a payment, in a compute plan's words.
compute::PlanSays SaysOf(const Snapshot& now) {
  const Purchase& purchase = PurchaseOf(now);
  if (purchase.state_id == urnet::SidecarComputePurchaseDone) {
    return {.money = Say("compute_pay_on", InSentence(Loc("account_team")))};
  }
  urnet::SidecarComputePurchase same;
  same.state = purchase.state_id;
  same.money_moved = purchase.money_moved;
  same.error_id = purchase.error_id;
  compute::PlanSays says = compute::SaysOf(same);
  if (purchase.state_id == urnet::SidecarComputePurchaseFailed &&
      purchase.money_moved == urnet::SidecarComputeMoneyNo) {
    // the read after a refusal says how many seats it takes
    says.why = PlanError(purchase.error_id, purchase.error_message, now.seats ? now.seats->used : 0,
                         now.buy_seats_least);
  }
  return says;
}

hstring NoteWords(const PlanNote& note) {
  const bool priced = 0 < note.nano_usd;
  const std::wstring amount = priced ? compute::ExactIn(note.nano_usd) : std::wstring{};
  if (note.note_id == urnet::SidecarTeamNoteBecomesTeam) return Loc("team_plan_becomes_team");
  if (note.note_id == urnet::SidecarTeamNoteTransferStops) {
    return priced ? Say("team_plan_transfer_stops_month", amount) : Loc("team_plan_transfer_stops");
  }
  if (note.note_id == urnet::SidecarTeamNoteTransferBilled) return Say("team_plan_transfer_billed", amount);
  if (note.note_id == urnet::SidecarTeamNoteProEnds) {
    return priced ? Say("team_plan_pro_ends", amount) : Loc("team_plan_pro_ends_no_amount");
  }
  if (note.note_id == urnet::SidecarTeamNoteProGoesOn) return Say("team_plan_pro_goes_on", amount);
  if (note.note_id == urnet::SidecarTeamNoteProBeside) return Loc("team_plan_pro_beside");
  return {};
}

// Whether this app has words for all that is to be read before the payment.
bool SaysNotes(const Snapshot& now) {
  const std::vector<PlanNote>& notes = ValuesOf(now.notes);
  return std::all_of(notes.begin(), notes.end(), [](const PlanNote& note) { return !NoteWords(note).empty(); });
}

hstring ButtonText(const Snapshot& now) {
  const urnet::SidecarComputeButton& button = ButtonOf(now);
  const Term* term = ChosenTerm(now);
  // how much, and how often
  hstring price;
  if (button.nano_usd != 0) {
    price = term && term->term_id == urnet::SidecarTeamTermMonth
                ? compute::PerMonth(button.nano_usd)
                : FactsLine({compute::ExactText(button.nano_usd), TermName(term ? term->term_id : std::string())});
  }
  if (button.act == urnet::SidecarComputeActPlan) return FactsLine({Loc("team_plan_buy"), price});
  if (button.act == urnet::SidecarTeamActSeats) return FactsLine({Loc("team_seats_add"), price});
  if (button.act == urnet::SidecarComputeActCheck) return Loc("compute_pay_check");
  // it takes no money
  if (button.act == urnet::SidecarTeamActMove) return Loc("continue_txt");
  return compute::ButtonWords({}, button);
}

bool Buys(const urnet::SidecarComputeButton& button) {
  return button.act == urnet::SidecarComputeActPlan || button.act == urnet::SidecarTeamActSeats;
}

class TeamPlanScreen final : public ControllerScreen<PlanController, Snapshot> {
 public:
  explicit TeamPlanScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("team_billing")),
        body_(settings::AskedPage::Make([this](std::vector<kit::Action> foot) { page().SetFoot(std::move(foot)); })),
        guest_(context.plans->guest()) {
    SetBody(body_->root());
    listening_ = context.plans->Listen([this] { TellGuest(); });
    OpenWithoutSidecar(OpensPlan(context));
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    now_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    if (snapshot) {
      RunHandoffs(*snapshot);
      TellPaid(PurchaseOf(*snapshot));
    }
    DrawNow();
    AskChange(snapshot ? ChangeOf(*snapshot) : SeatChange{});
  }

  // Back from the move, which changes what can be bought.
  void OnSight(const Sight& sight) override {
    const bool came = sight.shown && !shown_;
    shown_ = sight.shown;
    if (came && moves_) Act([](const PlanController& c) { c.refresh(); });
  }

 private:
  void DrawNow() {
    const Snapshot* now = now_ ? &*now_ : nullptr;
    ReadWords words = TeamReadWords(now ? now->read : std::nullopt);
    words.failed = Loc("team_plan_failed");
    std::vector<kit::Item> items;
    items.push_back(ReadItem(now, words));
    settings::Asked asked;
    std::vector<kit::Action> foot;
    SetTitle(now && !now->team && HasContent(*now) ? Loc("team_plan_info") : Loc("team_billing"));
    if (now && HasContent(*now)) {
      if (now->plan_on && now->seats) {
        AddSeats(items, asked, foot, *now, *now->seats);
      } else {
        AddUpgrade(items, asked, *now);
      }
      if (!ButtonOf(*now).act.empty()) AddBuying(asked, foot, *now);
      if (now->manage_state == urnet::SidecarComputeActionFailed) {
        AddSaid(asked.said, "manage-failed", Loc("compute_manage_failed"), kit::Tone::Danger);
      }
    }
    body_->Show(std::move(items), std::move(asked), std::move(foot));
  }

  // ---- before there is a plan ----

  void AddUpgrade(std::vector<kit::Item>& items, settings::Asked& asked, const Snapshot& now) {
    const urnet::SidecarComputeButton& button = ButtonOf(now);
    // nothing about a team, which this network can't become yet, and no price
    const bool ownStorage = button.act.empty() && button.reason == urnet::SidecarComputeReasonOwnStorage;
    if (ownStorage) {
      items.push_back(MessageItem("own-storage", NotSoldWords(button.reason)));
      return;
    }
    if (now.team) {
      items.push_back(WordsItem("none", Loc("team_plan_none")));
    } else {
      items.push_back(WordsItem("features", Loc("team_create_features")));
      items.push_back(WordsItem("continuity", Loc("team_create_continuity")));
    }
    if (const hstring words = NotSoldWords(button.reason); button.act.empty() && !words.empty()) {
      items.push_back(MessageItem("not-sold", words));
    }
    AddOffer(items, now);
    AddUnsettled(items, PurchaseOf(now));
    AddNotes(items, asked, now);
  }

  // The press makes the network a team for good, so it waits until all of these were in
  // view.
  void AddNotes(std::vector<kit::Item>& items, settings::Asked& asked, const Snapshot& now) {
    for (const PlanNote& note : ValuesOf(now.notes)) {
      const hstring words = NoteWords(note);
      if (words.empty()) continue;
      const std::string key = "note-" + note.note_id + note.market;
      const bool personEnds =
          note.note_id == urnet::SidecarTeamNoteProGoesOn || note.note_id == urnet::SidecarTeamNoteProBeside;
      if (personEnds && !BilledBy(note.market).empty()) {
        items.push_back({.key = key, .part = kit::Group{{ManageRow(key, words, note.market)}}});
      } else {
        items.push_back(NoteItem(key, words));
      }
      if (Buys(ButtonOf(now))) asked.request += AskedBy(note) + "\n";
    }
  }

  // Who can help with a payment that took money and brought nothing, and paying a second
  // time where nobody can tell, which only the person asks for.
  void AddUnsettled(std::vector<kit::Item>& items, const Purchase& purchase) {
    const bool failed = purchase.state_id == urnet::SidecarComputePurchaseFailed;
    kit::Group group;
    if (purchase.money_moved == urnet::SidecarComputeMoneyYes && (failed || !purchase.error_id.empty())) {
      group.rows.push_back({.key = "support", .title = Loc("support"), .end = kit::End::Go(), .press = [this] {
                              context().follow(Section::Support, {});
                            }});
    }
    if (purchase.money_moved == urnet::SidecarComputeMoneyUnknown && failed) {
      // it buys nothing yet: the page sells again, with its own button
      group.rows.push_back({.key = "again",
                            .title = Loc("compute_pay_again"),
                            .whole = true,
                            .supporting = Loc("compute_pay_again_note"),
                            .end = kit::End::Go(),
                            .press = [this, id = purchase.purchase_id] {
                              Act([id](const PlanController& c) { c.payAgain(id); });
                            }});
    }
    if (!group.rows.empty()) items.push_back({.key = "unsettled", .part = std::move(group)});
  }

  // The terms and the seats to choose from, with what each costs. The button has the total.
  void AddOffer(std::vector<kit::Item>& items, const Snapshot& now) {
    const Term* chosen = ChosenTerm(now);
    if (!chosen) return;
    kit::Choice terms{.name = Loc("account_team"), .chosenKey = chosen->term_id};
    for (const Term& term : ValuesOf(now.terms)) {
      kit::Option option{.key = term.term_id, .label = TermName(term.term_id)};
      // where a store bills the first seats, only further ones are bought here
      if (0 < term.first_seats) {
        option.supporting =
            FactsLine({compute::ExactText(term.first_seats_nano_usd), Say("team_plan_first_seats", term.first_seats)});
      }
      terms.options.push_back(std::move(option));
    }
    terms.chosen = [this](const std::string& id) { Act([id](const PlanController& c) { c.chooseTerm(id); }); };
    items.push_back({.key = "terms", .part = std::move(terms)});
    if (now.buy_seats_least < now.buy_seats_most) {
      items.push_back(StepperItem("buy-seats", {.figure = CountText(now.buy_seats),
                                                .words = Loc("team_seats_title"),
                                                .canLess = now.buy_seats_least < now.buy_seats,
                                                .canMore = now.buy_seats < now.buy_seats_most,
                                                .step = [this](int direction) {
                                                  if (!now_) return;
                                                  Act([seats = now_->buy_seats + direction](const PlanController& c) {
                                                    c.setSeats(seats);
                                                  });
                                                }}));
    }
    items.push_back(
        {.key = "further",
         .part = kit::Facts{{{Loc("team_plan_further_seat"), compute::ExactText(chosen->seat_nano_usd)}}}});
    if (0 < now.seat_storage_byte_count) {
      const hstring all = StorageIncluded(now.storage_byte_count);
      const hstring beyond = Loc("plan_storage_beyond");
      items.push_back({.key = "storage",
                       .part = kit::Group{std::vector<kit::Row>{
                           {.key = "storage",
                            .title = Say("plan_storage_seat", SizeInSentence(now.seat_storage_byte_count)),
                            .whole = true,
                            .supporting = all.empty() ? beyond : all + L"\n" + beyond}}}});
    }
  }

  // What came of the payment and the button that goes on with it.
  void AddBuying(settings::Asked& asked, std::vector<kit::Action>& foot, const Snapshot& now) {
    const urnet::SidecarComputeButton& button = ButtonOf(now);
    const Purchase& purchase = PurchaseOf(now);
    const compute::PlanSays says = SaysOf(now);
    AddSaid(asked.said, "money", says.money, kit::Tone::Neutral);
    AddSaid(asked.said, "why", says.why, kit::Tone::Neutral);
    if (button.act == urnet::SidecarComputeActCheck && purchase.money_moved == urnet::SidecarComputeMoneyYes) {
      asked.said.push_back(NoteItem("charged", Loc("compute_pay_no_second_charge")));
    }
    if (button.sign_in_first) asked.said.push_back(NoteItem("guest", Loc("compute_pay_guest")));
    if (button.act == urnet::SidecarTeamActMove) {
      asked.said.push_back(WordsItem("storage-first", Loc("team_storage_first")));
    }
    if (!purchase.url.empty()) {
      asked.said.push_back({.key = "link",
                            .part = kit::Actions{{{.label = Loc("vless_copy_link"),
                                                   .run = [this, url = winrt::to_hstring(purchase.url)] { Copy(url); }}}}});
    }
    // nobody pays for what the page can't say
    const bool saysAll = !Buys(button) || SaysNotes(now);
    if (!saysAll) asked.said.push_back(WordsItem("not-shown", Loc("team_change_not_shown")));
    foot.push_back({.label = ButtonText(now),
                    .run = [this, offer = button.offer_id] {
                      Act([offer](const PlanController& c) { c.proceed(offer); });
                    },
                    .enabled = button.state == urnet::SidecarComputeButtonReady && saysAll,
                    .busy = button.state == urnet::SidecarComputeButtonBusy ||
                            button.reason == urnet::SidecarComputeReasonLoading,
                    .agrees = Buys(button) && !asked.request.empty()});
    if (purchase.state_id == urnet::SidecarComputePurchaseBrowser) {
      foot.push_back({.label = Loc("cancel"),
                      .run = [this] { Act([](const PlanController& c) { c.cancelPurchase(); }); }});
    }
  }

  // ---- the seats of a Team that has it ----

  void AddSeats(std::vector<kit::Item>& items, settings::Asked& asked, std::vector<kit::Action>& foot,
                const Snapshot& now, const Seats& seats) {
    if (ButtonOf(now).act.empty()) AddSaid(asked.said, "money", SaysOf(now).money, kit::Tone::Neutral);
    AddChanged(asked.said, ChangeOf(now), seats);
    kit::Row row{.key = "seats", .title = Say("team_seats_used", seats.used, seats.paid), .whole = true};
    const std::vector<Subscription>& subscriptions = ValuesOf(now.subscriptions);
    // the one whose next period has other seats
    const auto moves = std::find_if(subscriptions.begin(), subscriptions.end(), [](const Subscription& one) {
      return one.renews && one.next_seats != one.seats;
    });
    row.supporting =
        FactsLine({0 < seats.waiting_count ? Say("team_seats_waiting", seats.waiting_count) : hstring{},
                   seats.next != seats.paid && moves != subscriptions.end()
                       ? Say("team_seats_from", InSentence(DayText(moves->end_millis)), seats.next)
                       : hstring{}});
    if (const hstring storage = StorageIncluded(seats.storage_byte_count); !storage.empty()) {
      row.supporting = row.supporting.empty() ? storage : row.supporting + L"\n" + storage;
    }
    items.push_back({.key = "seats", .part = kit::Group{{std::move(row)}}});
    AddChange(items, foot, ChangeOf(now), seats);
    AddOffer(items, now);
    AddUnsettled(items, PurchaseOf(now));
    AddNotes(items, asked, now);
    AddWaiting(items, seats);
    // a plan that runs out and the one bought after it are both billed on ur.io
    for (size_t index = 0; index < subscriptions.size(); ++index) {
      const Subscription& subscription = subscriptions[index];
      kit::Group group;
      kit::Row term{.key = "term-" + subscription.market, .title = TermName(subscription.term_id)};
      if (0 < subscription.end_millis) {
        const std::wstring end = InSentence(DayText(subscription.end_millis));
        term.supporting = subscription.renews ? Say("site_sub_renews_on", end) : Say("site_sub_ends_on", end);
      }
      if (!term.title.empty()) group.rows.push_back(std::move(term));
      if (const hstring words = BilledBy(subscription.market); !words.empty()) {
        group.rows.push_back(ManageRow("billed-" + subscription.market, words, subscription.market));
      }
      if (!group.rows.empty()) items.push_back({.key = "plan-" + std::to_string(index), .part = std::move(group)});
    }
  }

  // More or fewer. A press asks what it costs, and changes nothing yet.
  void AddChange(std::vector<kit::Item>& items, std::vector<kit::Action>& foot, const SeatChange& change,
                 const Seats& seats) {
    const bool adds = seats.add_reason_id.empty();
    const bool removes = seats.remove_reason_id.empty();
    const bool checking = change.state_id == urnet::SidecarTeamStepChecking;
    if (adds || removes) {
      // what the person set, for as long as the seats are those they set it from
      if (std::exchange(setFrom_, seats.next) != seats.next) wanted_ = seats.next;
      const int64_t least = removes ? seats.least : seats.next;
      const int64_t most = adds ? seats.most : seats.next;
      wanted_ = std::max(least, std::min(wanted_, most));
      items.push_back(StepperItem("wanted", {.figure = CountText(wanted_),
                                             .words = Loc("team_seats_title"),
                                             .canLess = !checking && least < wanted_,
                                             .canMore = !checking && wanted_ < most,
                                             .step = [this](int direction) { StepWanted(direction); }}));
      foot.push_back({.label = wanted_ < seats.next ? Loc("team_seats_remove") : Loc("team_seats_add"),
                      .run = [this] { AskSeats(wanted_); },
                      .enabled = wanted_ != seats.next,
                      .busy = checking});
      if (adds && 0 < seats.waiting_count && seats.next < seats.needed_seats && seats.needed_seats <= seats.most) {
        foot.push_back({.label = Loc("team_seats_for_waiting"),
                        .run = [this, needed = seats.needed_seats] { AskSeats(needed); },
                        .enabled = !checking});
      }
    }
    std::vector<std::string> reasons{seats.add_reason_id};
    if (seats.remove_reason_id != seats.add_reason_id) reasons.push_back(seats.remove_reason_id);
    for (const std::string& reason : reasons) {
      const hstring words = SeatsOffWords(reason);
      if (words.empty()) continue;
      const std::string key = "off-" + reason;
      if (reason == urnet::SidecarTeamReasonPaymentDue) {
        items.push_back({.key = key, .part = kit::Group{{ManageRow(key, words, "stripe")}}});
      } else {
        items.push_back(NoteItem(key, words));
      }
    }
  }

  void StepWanted(int direction) {
    wanted_ += direction;
    // how the last one went was about other seats
    if (now_ && (ChangeOf(*now_).state_id == urnet::SidecarTeamStepDone ||
                 ChangeOf(*now_).state_id == urnet::SidecarTeamStepFailed)) {
      Act([](const PlanController& c) { c.cancelSeats(); });
    }
    DrawNow();
  }

  void AskSeats(int64_t seats) {
    Act([seats](const PlanController& c) { c.askSeats(seats); });
  }

  // Who joined while every seat was taken. They have no access yet.
  static void AddWaiting(std::vector<kit::Item>& items, const Seats& seats) {
    kit::Group group;
    for (const auto& person : ValuesOf(seats.waiting)) {
      group.rows.push_back({.key = "waits-" + person.member_id,
                            .title = PersonName(person.email),
                            .supporting = FactsLine({Say("team_seat_waiting_since", InSentence(DayText(person.wait_millis))),
                                                     PersonId(person.email, person.member_id)})});
    }
    if (group.rows.empty()) return;
    items.push_back({.key = "waiting-title", .part = kit::SectionTitle{Loc("team_seat_waiting")}});
    items.push_back({.key = "waiting", .part = std::move(group)});
  }

  // How the last change went, until the next one.
  static void AddChanged(std::vector<kit::Item>& said, const SeatChange& change, const Seats& seats) {
    if (change.state_id == urnet::SidecarTeamStepDone) {
      AddSaid(said, "changed",
              change.seats < change.from_seats
                  ? Say("team_seats_from", InSentence(DayText(change.renew_millis)), change.seats)
                  : Say("team_seats_now", change.seats),
              kit::Tone::Good);
    } else if (change.state_id == urnet::SidecarTeamStepFailed) {
      AddSaid(said, "changed",
              PlanError(change.error_id, change.error_message, seats.used,
                        0 < change.min_seats ? change.min_seats : seats.least),
              kit::Tone::Danger);
    }
  }

  // What the change that was asked for costs. The press makes exactly that one, or none,
  // and more seats are charged at once: it waits until the price was in view.
  void AskChange(const SeatChange& change) {
    const bool sending = change.state_id == urnet::SidecarTeamStepSending;
    if (!sending && change.state_id != urnet::SidecarTeamStepConfirm) {
      sheet_.Close();
      return;
    }
    const bool fewer = change.seats < change.from_seats;
    const hstring price = 0 < change.amount_now ? ChargeText(change.amount_now, change.currency) : hstring{};
    // an amount that can't be written is not agreed to
    const bool unsaid = 0 < change.amount_now && price.empty();
    const std::wstring renews = InSentence(DayText(change.renew_millis));
    SheetParts parts = ActParts(Say("team_seats_after", change.seats),
                                {.label = fewer            ? Loc("team_seats_remove")
                                          : price.empty() ? Loc("continue_txt")
                                                          : Say("team_seats_pay", InSentence(price)),
                                 .run = [this, quote = change.quote_id] {
                                   Act([quote](const PlanController& c) { c.confirmSeats(quote); });
                                 },
                                 .enabled = !unsaid,
                                 .busy = sending,
                                 .agrees = true});
    parts.asked = change.quote_id;
    if (unsaid) {
      parts.items.push_back(WordsItem("not-shown", Loc("team_change_not_shown")));
    } else if (fewer) {
      parts.items.push_back(WordsItem("next-seats", Say("team_seats_stay", renews)));
      if (0 < change.storage_byte_count) {
        const std::wstring size = SizeInSentence(change.storage_byte_count);
        parts.items.push_back(WordsItem("storage", Say("team_seats_storage_less", renews, size)));
      }
    } else {
      parts.items.push_back(WordsItem("now", price.empty() ? Loc("team_seats_no_charge")
                                                           : Say("team_seats_charge_now", InSentence(price))));
      parts.items.push_back(WordsItem("renewal", Say("team_seats_renewal", renews)));
      if (const hstring storage = StorageIncluded(change.storage_byte_count); !storage.empty()) {
        parts.items.push_back(WordsItem("storage", storage));
      }
    }
    sheet_.Show(root(), context(), std::move(parts),
                [this] { Act([](const PlanController& c) { c.cancelSeats(); }); });
  }

  // ---- what only the app can do ----

  // The page where a subscription is changed or ended. It ends nothing by itself.
  kit::Row ManageRow(const std::string& key, const hstring& words, const std::string& market) {
    return {.key = key, .title = words, .whole = true, .end = kit::End::Go(), .press = [this, market] {
              Act([market](const PlanController& c) { c.manageRenewal(market); });
            }};
  }

  // Each once: the controller gives a handoff to the first that takes it.
  void RunHandoffs(const Snapshot& now) {
    for (const auto& handoff : ValuesOf(now.handoffs)) {
      Query<bool>([id = handoff.handoff_id](const PlanController& c) { return c.takeHandoff(id); },
                  [this, handoff](const bool& taken) {
                    if (taken) Run(handoff);
                  });
    }
  }

  void Run(const urnet::SidecarComputeHandoff& handoff) {
    // the network's storage moves to our servers before anything is paid
    if (handoff.kind == urnet::SidecarTeamHandoffOpenMove) {
      Act([id = handoff.handoff_id, kind = handoff.kind](const PlanController& c) {
        c.handoffDone(id, kind, urnet::SidecarComputeOutcomeDone);
      });
      moves_ = true;
      context().open({"ST7", storage::kMoveForTeam});
      return;
    }
    context().plans->Do(handoff, [this, weak = weak_from_this(), id = handoff.handoff_id,
                                  kind = handoff.kind](const char* outcome) {
      if (!weak.lock()) return;
      Act([=](const PlanController& c) { c.handoffDone(id, kind, outcome); });
      // whether the network is still a guest's
      if (kind == urnet::SidecarComputeHandoffAddSignIn) context().plans->ReadAccount();
    });
  }

  void TellGuest() {
    const std::string& guest = context().plans->guest();
    if (std::exchange(guest_, guest) == guest) return;
    Act([guest](const PlanController& c) { c.setGuest(guest); });
  }

  // The rest of the app learns of a plan that was paid for.
  void TellPaid(const Purchase& purchase) {
    if (purchase.state_id != urnet::SidecarComputePurchaseDone) return;
    if (std::exchange(toldPaid_, purchase.purchase_id) == purchase.purchase_id) return;
    context().plans->ReadAccount();
  }

  std::optional<Snapshot> now_;
  const std::shared_ptr<settings::AskedPage> body_;
  // the seats the person set, and those they set it from
  int64_t wanted_ = 0;
  int64_t setFrom_ = -1;
  int64_t toldPaid_ = 0;
  std::string guest_;
  Plans::Listening listening_;
  bool shown_ = false;
  // the move's page was opened from here
  bool moves_ = false;
  // last, so it closes while what it draws still stands
  SheetSlot sheet_;
};

// ---- to look at with no account ------------------------------------------------

constexpr int64_t kSampleDollar = 1'000'000'000;
constexpr int64_t kSampleRenew = 1'800'000'000'000;
constexpr int64_t kSampleSeatStorage = 10'000'000'000;

// Amounts that are nobody's price.
Snapshot SampleOffer(const char* term) {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  const bool monthly = std::string(term) == urnet::SidecarTeamTermMonth;
  const auto add = [&](const char* id, int64_t dollars, int64_t further) {
    Term row;
    row.term_id = id;
    row.chosen = std::string(id) == term;
    row.first_seats = 3;
    row.first_seats_nano_usd = dollars * kSampleDollar;
    row.seat_nano_usd = further * kSampleDollar;
    row.nano_usd = (dollars + 2 * further) * kSampleDollar;
    if (!snapshot.terms) snapshot.terms.emplace();
    snapshot.terms->push_back(std::move(row));
  };
  add(urnet::SidecarTeamTermMonth, 33, 11);
  add(urnet::SidecarTeamTermYear, 330, 110);
  const auto note = [&](const char* id, int64_t dollars, const char* market) {
    PlanNote row;
    row.note_id = id;
    row.nano_usd = dollars * kSampleDollar;
    row.market = market;
    if (!snapshot.notes) snapshot.notes.emplace();
    snapshot.notes->push_back(std::move(row));
  };
  note(urnet::SidecarTeamNoteBecomesTeam, 0, "");
  note(monthly ? urnet::SidecarTeamNoteTransferBilled : urnet::SidecarTeamNoteTransferStops, 7, "");
  note(monthly ? urnet::SidecarTeamNoteProEnds : urnet::SidecarTeamNoteProGoesOn, 4, monthly ? "stripe" : "apple");
  snapshot.buy_seats = 5;
  snapshot.buy_seats_least = 3;
  snapshot.buy_seats_most = 100;
  snapshot.seat_storage_byte_count = kSampleSeatStorage;
  snapshot.storage_byte_count = snapshot.buy_seats * kSampleSeatStorage;
  snapshot.button = urnet::SidecarComputeButton{};
  snapshot.button->act = urnet::SidecarComputeActPlan;
  snapshot.button->state = urnet::SidecarComputeButtonReady;
  snapshot.button->nano_usd = (monthly ? 55 : 550) * kSampleDollar;
  return snapshot;
}

Snapshot SampleUnsold(const char* reason) {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.button = urnet::SidecarComputeButton{};
  snapshot.button->reason = reason;
  return snapshot;
}

Snapshot SamplePaying(const char* state, const char* error) {
  Snapshot snapshot = SampleOffer(urnet::SidecarTeamTermMonth);
  snapshot.purchase = Purchase{};
  snapshot.purchase->purchase_id = 1;
  snapshot.purchase->state_id = state;
  snapshot.purchase->money_moved = urnet::SidecarComputeMoneyNo;
  snapshot.purchase->error_id = error;
  if (std::string(state) == urnet::SidecarComputePurchaseBrowser) {
    snapshot.purchase->url = "https://ur.io/";
    snapshot.button->act = urnet::SidecarComputeActPage;
    snapshot.button->nano_usd = 0;
  }
  return snapshot;
}

Snapshot SampleSeats(int64_t waiting) {
  Snapshot snapshot = SampleUnsold(urnet::SidecarTeamReasonOn);
  snapshot.team = snapshot.plan_on = true;
  Subscription subscription;
  subscription.market = "stripe";
  subscription.term_id = urnet::SidecarTeamTermMonth;
  subscription.seats = 6;
  subscription.next_seats = 5;
  subscription.renews = true;
  subscription.end_millis = kSampleRenew;
  snapshot.subscriptions = urnet::SidecarTeamPlanSubscriptionList{std::move(subscription)};
  Seats seats;
  seats.paid = 6;
  seats.next = 5;
  seats.used = 0 < waiting ? 6 : 4;
  seats.least = 0 < waiting ? 5 : 4;
  seats.most = 500;
  seats.storage_byte_count = seats.paid * kSampleSeatStorage;
  seats.waiting_count = waiting;
  seats.needed_seats = seats.used + waiting;
  if (0 < waiting) {
    seats.remove_reason_id = urnet::SidecarTeamReasonLeast;
    urnet::SidecarTeamSeatWaitingList people;
    for (int64_t i = 0; i < waiting; ++i) {
      urnet::SidecarTeamSeatWaiting person;
      person.member_id = "0199a5c" + std::to_string(i) + "-7f22";
      // the last has no address that the service knows
      if (i + 1 < waiting) person.email = "kim" + std::to_string(i + 1) + "@northwind.example";
      person.wait_millis = 1'766'000'000'000 + i * 86'400'000;
      people.push_back(std::move(person));
    }
    seats.waiting = std::move(people);
  }
  snapshot.seats = std::move(seats);
  return snapshot;
}

Snapshot SampleChange(const char* step, int64_t seats, int64_t amount, const char* error = "") {
  Snapshot snapshot = SampleSeats(0);
  SeatChange change;
  change.state_id = step;
  change.seats = seats;
  change.from_seats = 5;
  change.amount_now = amount;
  change.currency = "usd";
  change.renew_millis = kSampleRenew;
  change.storage_byte_count = seats * kSampleSeatStorage;
  change.quote_id = "sample";
  change.error_id = error;
  snapshot.change = std::move(change);
  return snapshot;
}

}  // namespace

std::function<PlanController(const urnet::Api&)> OpensPlan(const ScreenContext& context) {
  return [guest = context.plans->guest()](const urnet::Api& api) -> PlanController {
    PlanController controller = api.openSidecarTeamPlanViewController();
    if (!controller) return {};
    controller.setBuild(urnet::ClientDistributionWindows, false);
    controller.setGuest(guest);
    return controller;
  };
}

void AddTeamPlan(Areas& areas) {
  areas.AddScreen(kTeamPlan, MakesScreen<TeamPlanScreen>());
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<TeamPlanScreen>(std::move(sample)),
                            .at = {{kTeam, ""}, {kTeamPlan, ""}}});
  };
  add("team-plan", SampleOffer(urnet::SidecarTeamTermMonth));
  add("team-plan-year", SampleOffer(urnet::SidecarTeamTermYear));
  add("team-plan-soon", SampleUnsold(urnet::SidecarTeamReasonComingSoon));
  add("team-plan-own-storage", SampleUnsold(urnet::SidecarComputeReasonOwnStorage));
  Snapshot move = SampleOffer(urnet::SidecarTeamTermMonth);
  move.button->act = urnet::SidecarTeamActMove;
  move.button->reason = urnet::SidecarComputeReasonOwnStorage;
  move.button->nano_usd = 0;
  // they come with the button that pays
  move.notes.reset();
  add("team-plan-move-first", std::move(move));
  Snapshot none = SampleOffer(urnet::SidecarTeamTermMonth);
  none.team = true;
  none.notes->erase(none.notes->begin());
  add("team-plan-none", std::move(none));
  Snapshot guest = SampleOffer(urnet::SidecarTeamTermMonth);
  guest.button->act = urnet::SidecarComputeActSignIn;
  guest.button->sign_in_first = true;
  add("team-plan-guest", std::move(guest));
  add("team-plan-browser", SamplePaying(urnet::SidecarComputePurchaseBrowser, ""));
  add("team-plan-refused", SamplePaying(urnet::SidecarComputePurchaseFailed, urnet::SidecarTeamPlanErrorOtherTeam));
  Snapshot unknown = SamplePaying(urnet::SidecarComputePurchaseFailed, "");
  unknown.purchase->money_moved = urnet::SidecarComputeMoneyUnknown;
  unknown.button->act = urnet::SidecarComputeActCheck;
  unknown.button->nano_usd = 0;
  add("team-plan-unknown", std::move(unknown));
  // a note of a later version
  Snapshot newer = SampleOffer(urnet::SidecarTeamTermYear);
  newer.notes->front().note_id = "newer";
  add("team-plan-newer", std::move(newer));
  add("team-seats", SampleSeats(0));
  add("team-seats-waiting", SampleSeats(3));
  Snapshot due = SampleSeats(0);
  due.payment_due = true;
  due.seats->add_reason_id = urnet::SidecarTeamReasonPaymentDue;
  add("team-seats-due", std::move(due));
  // the first seats are a store's, and further ones are bought here
  Snapshot store = SampleOffer(urnet::SidecarTeamTermMonth);
  Snapshot stored = SampleSeats(0);
  store.notes.reset();
  for (Term& term : *store.terms) term.first_seats = term.first_seats_nano_usd = 0;
  store.team = store.plan_on = true;
  store.seats = stored.seats;
  store.subscriptions = stored.subscriptions;
  store.subscriptions->front().market = "apple";
  store.seats->add_reason_id = urnet::SidecarTeamReasonCheckout;
  store.seats->remove_reason_id = urnet::SidecarTeamReasonInStore;
  store.button->act = urnet::SidecarTeamActSeats;
  store.buy_seats = store.buy_seats_least = 7;
  store.storage_byte_count = store.buy_seats * kSampleSeatStorage;
  add("team-seats-store", std::move(store));
  // ur.io ended the plan, and sells it again while its paid time runs out
  Snapshot ended = SampleOffer(urnet::SidecarTeamTermMonth);
  Snapshot paid = SampleSeats(0);
  ended.notes.reset();
  ended.team = ended.plan_on = true;
  ended.seats = paid.seats;
  ended.subscriptions = paid.subscriptions;
  ended.subscriptions->front().renews = false;
  ended.subscriptions->front().next_seats = ended.seats->next = 0;
  ended.seats->add_reason_id = ended.seats->remove_reason_id = urnet::SidecarTeamReasonCheckout;
  add("team-seats-ended", std::move(ended));
  add("team-seats-more", SampleChange(urnet::SidecarTeamStepConfirm, 8, 2'145));
  add("team-seats-fewer", SampleChange(urnet::SidecarTeamStepConfirm, 4, 0));
  add("team-seats-changed", SampleChange(urnet::SidecarTeamStepDone, 4, 0));
  add("team-seats-refused",
      SampleChange(urnet::SidecarTeamStepFailed, 8, 0, urnet::SidecarTeamPlanErrorPayment));
}

}  // namespace urnw::sidecar::account
