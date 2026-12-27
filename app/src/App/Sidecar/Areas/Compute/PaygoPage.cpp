// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Compute/PaygoPage.h"

#include <optional>
#include <utility>

#include "Sidecar/Shell/Screen.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::compute {

namespace {

using pages::Loc;
using winrt::hstring;
using Controller = Plans::Controller;

hstring BalanceText(int64_t nanoUsd) { return kit::MoneyText(nanoUsd, kit::MoneyForm::Balance); }
std::wstring BalanceIn(int64_t nanoUsd) { return InSentence(BalanceText(nanoUsd)); }

hstring RefusedWords(PaygoRefused refused) {
  return refused == PaygoRefused::Card ? Loc("site_compute_paygo_refused_card")
                                       : Loc("site_compute_paygo_refused_changed");
}

// Why it wasn't turned on, or off.
hstring PaygoErrorWords(PaygoAskLook::Kind kind, const std::string& errorId) {
  if (errorId == urnet::SidecarComputeErrorOfferChanged) return Loc("compute_paygo_changed");
  if (errorId == urnet::SidecarComputeErrorMayNotBuy) return Loc("site_compute_paygo_role");
  if (errorId == urnet::SidecarComputeErrorSalesClosed) return Loc("site_compute_paygo_closed");
  if (errorId == urnet::SidecarComputeErrorInvoiceUnpaid) return Loc("site_compute_paygo_failed");
  if (errorId == urnet::SidecarComputeErrorGuest) return Loc("compute_pay_guest");
  if (errorId == urnet::SidecarComputeErrorSignInAgain) return Loc("api_error_sign_in_again");
  if (errorId == urnet::SidecarComputeErrorOffline) return Loc("compute_pay_offline");
  if (errorId == urnet::SidecarComputeErrorBusy) return Loc("compute_redeem_rate_limited");
  if (errorId == urnet::SidecarComputeErrorNoBrowser) return Loc("compute_manage_failed");
  const PaygoRefused refused = PaygoRefusedOf(errorId);
  if (refused != PaygoRefused::None) return RefusedWords(refused);
  return kind == PaygoAskLook::Kind::On ? Loc("compute_paygo_page_failed") : Loc("compute_paygo_off_failed");
}

// Why a limit isn't taken, with the amount that the reason is about.
hstring LimitWords(const PaygoAskLook& look) {
  switch (look.limitWhy) {
    case PaygoAskLook::LimitWhy::None: return {};
    case PaygoAskLook::LimitWhy::Amount: return Loc("compute_paygo_limit_amount");
    case PaygoAskLook::LimitWhy::Max: return Say("compute_paygo_limit_max", BalanceIn(look.limitNanoUsd));
    case PaygoAskLook::LimitWhy::Step: return Say("site_compute_paygo_blocks", BalanceIn(look.limitNanoUsd));
    case PaygoAskLook::LimitWhy::Added: return Say("compute_paygo_limit_added", BalanceIn(look.limitNanoUsd));
    case PaygoAskLook::LimitWhy::FirstInvoice: return Say("site_compute_paygo_first", BalanceIn(look.limitNanoUsd));
  }
  return {};
}

}  // namespace

PaygoSays PaygoStateSays(PaygoState state, int64_t blockNanoUsd, int64_t addedNanoUsd, int64_t capNanoUsd) {
  switch (state) {
    case PaygoState::None: return {};
    case PaygoState::On:
      return {Say("compute_paygo_state", BalanceIn(blockNanoUsd), BalanceIn(addedNanoUsd), BalanceIn(capNanoUsd))};
    case PaygoState::Off: return {Loc("off")};
    case PaygoState::Suspended: return {Loc("site_compute_paygo_failed"), kit::Tone::Danger};
  }
  return {};
}

const PaygoPage::Paygo* PaygoPage::shown() const {
  const Paygo* paygo = context_.plans->paygo();
  return paygo && paygo->open ? paygo : nullptr;
}

std::vector<kit::Item> PaygoPage::Items() {
  std::vector<kit::Item> items;
  const Paygo* paygo = shown();
  if (!paygo) return items;
  const auto act = [plans = context_.plans](std::function<void(const Controller&)> does) {
    return [plans, does = std::move(does)] { plans->Act(does); };
  };
  const std::wstring unread{Loc("compute_balance_unread")};
  const ReadWords words{.empty = unread, .failed = unread, .unavailable = unread};
  items.push_back({.key = "paygo-read",
                   .part = kit::Read{.view = ViewOfRead(paygo->read, words),
                                     .retry = act([](const Controller& c) { c.refresh(); })}});
  const PaygoLook look = PaygoLookOf(*paygo);
  if (look.state == PaygoState::None) return items;

  const PaygoSays says =
      PaygoStateSays(look.state, paygo->block_nano_usd, paygo->added_nano_usd, paygo->cap_nano_usd);
  AddSaid(items, "paygo-state", says.words, says.tone);
  if (look.refused != PaygoRefused::None) {
    AddSaid(items, "paygo-refused", RefusedWords(look.refused), kit::Tone::Danger);
  }
  // why, before the press that asks
  if (look.signsInFirst) items.push_back({.key = "paygo-sign-in", .part = kit::Note{Loc("compute_paygo_sign_in")}});
  const auto openBilling = act([](const Controller& c) { c.openBilling(); });
  if (look.paysInvoice) {
    kit::Action pay{.label = Loc("compute_paygo_pay"), .run = openBilling, .busy = look.billingBusy};
    items.push_back({.key = "paygo-pay", .part = kit::Actions{{std::move(pay)}, true}});
  }
  items.push_back(
      {.key = "paygo-rule", .part = kit::Note{Say("site_compute_paygo_rule", BalanceIn(paygo->block_nano_usd))}});
  const auto limit = [](const char* key, const hstring& title, int64_t nanoUsd) {
    return kit::Row{.key = key, .title = title, .whole = true, .end = kit::End::Value(BalanceText(nanoUsd))};
  };
  items.push_back(
      {.key = "paygo-limits",
       .part = kit::Group{{limit("paygo-threshold", Loc("site_compute_paygo_threshold"), paygo->threshold_nano_usd),
                           limit("paygo-bill", Loc("site_compute_paygo_bill"), paygo->bill_at_nano_usd),
                           limit("paygo-cap", Loc("site_compute_paygo_cap"), paygo->cap_nano_usd)}}});

  // what may be done here, each by its own field
  if (look.turnsOn) {
    // the same to change the limits while it is on
    kit::Action setUp{.label = Loc("site_compute_paygo_setup"), .run = [this] { Open(urnet::SidecarComputePaygoOn); }};
    items.push_back({.key = "paygo-set-up", .part = kit::Actions{{std::move(setUp)}, true}});
  }
  kit::Group changes;
  const auto goes = [](const char* key, const hstring& title, std::function<void()> press) {
    return kit::Row{
        .key = key, .title = title, .whole = true, .end = kit::End::Go(), .press = std::move(press)};
  };
  if (look.turnsOff) {
    changes.rows.push_back(goes("paygo-stop", Loc("site_compute_paygo_stop"),
                                [this] { Open(urnet::SidecarComputePaygoOff); }));
  }
  if (look.onWeb) {
    changes.rows.push_back(
        goes("paygo-web", Loc("compute_paygo_on_web"), act([](const Controller& c) { c.openPaygoWeb(); })));
  }
  if (!changes.rows.empty()) items.push_back({.key = "paygo-changes", .part = std::move(changes)});
  if (look.reason != PaygoLook::Reason::None) {
    const hstring why = look.reason == PaygoLook::Reason::Role ? Loc("site_compute_paygo_role")
                                                               : Loc("site_compute_paygo_closed");
    items.push_back({.key = "paygo-reason", .part = kit::Note{why}});
  }
  if (look.opensBilling) {
    kit::Row billing = goes("paygo-billing", Loc("compute_billing_open"), openBilling);
    if (look.billingBusy) {
      billing.end = kit::End::Busy(Loc("compute_billing_open"));
      billing.press = nullptr;
    }
    items.push_back({.key = "paygo-billing", .part = kit::Group{{std::move(billing)}}});
  }
  if (look.pageFailed != PaygoLook::PageFailed::None) {
    AddSaid(items, "paygo-page-failed",
            look.pageFailed == PaygoLook::PageFailed::NoCustomer ? Loc("compute_billing_none")
                                                                 : Loc("compute_manage_failed"),
            kit::Tone::Danger);
  }
  return items;
}

void PaygoPage::Open(const char* kind) {
  // the same one may be asked again right after it was closed
  ask_.Show(over_, context_, {});
  context_.plans->Act([kind](const Controller& c) { c.askPaygo(kind); });
}

void PaygoPage::DrawAsk() {
  const Paygo* paygo = shown();
  const PaygoAskLook look = paygo && paygo->ask ? PaygoAskLookOf(*paygo->ask) : PaygoAskLook{};
  // the page says now that it is on, or off
  if (look.ends) context_.plans->Act([](const Controller& c) { c.askPaygo(""); });
  const bool isOpen = look.kind != PaygoAskLook::Kind::None && !look.ends;
  ask_.Show(over_, context_, isOpen ? "paygo-" + paygo->ask->kind : std::string());
}

SheetParts PaygoPage::AskSheet() {
  const Paygo& paygo = *shown();
  const PaygoAskLook look = PaygoAskLookOf(*paygo.ask);
  const bool isOn = look.kind == PaygoAskLook::Kind::On;
  SheetParts sheet{.title = isOn ? Loc("compute_tier_paygo") : Loc("site_compute_paygo_stop")};
  if (look.said == PaygoAskLook::Said::Failed) {
    AddSaid(sheet.items, "paygo-said", PaygoErrorWords(look.kind, look.errorId), kit::Tone::Danger);
  } else if (look.said == PaygoAskLook::Said::Opened) {
    // the person may close that page: nothing is set up until the service says so
    AddSaid(sheet.items, "paygo-said", Loc("compute_paygo_opened"), kit::Tone::Info);
  } else if (look.said == PaygoAskLook::Said::Unknown) {
    AddSaid(sheet.items, "paygo-said", Loc("compute_paygo_off_unknown"), kit::Tone::Caution);
  }
  const auto send = [plans = context_.plans, revision = look.revision] {
    plans->Act([revision](const Controller& c) { c.sendPaygo(revision); });
  };
  // the sdk takes nothing back while it sends
  sheet.canLeave = !look.busy;
  if (isOn) {
    AddForm(sheet, look, paygo);
    sheet.action = {.label = Loc("site_compute_paygo_setup"),
                    .run = send,
                    .enabled = look.canSend(),
                    .busy = look.busy};
    return sheet;
  }
  sheet.items.push_back({.key = "paygo-owed", .part = kit::Words{Loc("site_compute_paygo_owed")}});
  const bool isAgain = look.said == PaygoAskLook::Said::Unknown;
  sheet.action = {.label = isAgain ? Loc("try_again") : Loc("turn_off"),
                  .run = send,
                  .danger = !isAgain,
                  .enabled = look.canSend(),
                  .busy = look.busy};
  return sheet;
}

void PaygoPage::AddForm(SheetParts& sheet, const PaygoAskLook& look, const Paygo& paygo) {
  const auto field = [&](const char* key, const hstring& label, const std::string& text, PaygoAskLook::Limit limit,
                         const char* limitId) {
    kit::Field typed{.label = label,
                     .text = winrt::to_hstring(text),
                     // as the form opens, and then the text is the person's: the sdk follows it.
                     // Once it is sent, the fields have what was sent, not what was typed too
                     // late to go with it
                     .fill = look.busy ? 2 : 1,
                     .enabled = !look.busy};
    if (look.limit == limit) {
      typed.line = LimitWords(look);
      typed.tone = kit::Tone::Danger;
    }
    typed.edited = [plans = context_.plans, limitId](std::string text) {
      plans->Act([limitId, text = std::move(text)](const Controller& c) { c.setPaygoLimit(limitId, text); });
    };
    sheet.items.push_back({.key = key, .part = std::move(typed)});
  };
  const Ask& ask = *paygo.ask;
  using Limit = PaygoAskLook::Limit;
  field("paygo-threshold-field", Loc("site_compute_paygo_threshold"), ask.threshold_text, Limit::Threshold,
        urnet::SidecarComputePaygoThreshold);
  field("paygo-bill-field", Loc("site_compute_paygo_bill"), ask.bill_at_text, Limit::BillAt,
        urnet::SidecarComputePaygoBillAt);
  field("paygo-cap-field", Loc("site_compute_paygo_cap"), ask.cap_text, Limit::Cap, urnet::SidecarComputePaygoCap);
  sheet.items.push_back(
      {.key = "paygo-blocks", .part = kit::Note{Say("site_compute_paygo_blocks", BalanceIn(paygo.block_nano_usd))}});
}

}  // namespace urnw::sidecar::compute
