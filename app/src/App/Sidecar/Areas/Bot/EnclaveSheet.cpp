// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/EnclaveSheet.h"

#include <string_view>
#include <utility>

namespace urnw::sidecar::bot {

namespace {

constexpr std::string_view kCathedral = "cathedral";

std::wstring ExactIn(int64_t nanoUsd) { return InSentence(kit::MoneyText(nanoUsd, kit::MoneyForm::Exact)); }

hstring PerHour(int64_t nanoUsd) { return Say("compute_tier_per_hour", ExactIn(nanoUsd)); }

hstring ClaimWords(const std::string& region) {
  return region.empty() ? hstring{} : Say("compute_holder_claim", InSentence(region));
}

// What whoever holds the machine could do.
hstring HolderWords(const std::string& provider) {
  return provider == kCathedral ? Loc("compute_holder_cathedral") : Loc("compute_holder_notice");
}

hstring CloudWords(const std::string& line) {
  if (line == urnet::SidecarComputeCloudChecked) return Loc("compute_cloud_checked");
  if (line == urnet::SidecarComputeCloudPartlyChecked) return Loc("compute_cloud_partly_checked");
  return Loc("cloud_region_holder");
}

hstring ErrorWords(const std::string& errorId) {
  if (errorId.empty()) return {};
  if (errorId == urnet::SidecarComputeErrorOfferChanged) return Loc("compute_pay_offer_changed");
  if (errorId == urnet::SidecarComputeErrorOffline) return Loc("compute_pay_offline");
  if (errorId == urnet::SidecarComputeErrorBusy) return Loc("compute_redeem_rate_limited");
  if (errorId == urnet::SidecarComputeErrorMayNotBuy) return Loc("compute_may_not_buy");
  if (errorId == urnet::SidecarComputeErrorSalesClosed) return Loc("compute_sales_closed");
  if (errorId == urnet::SidecarComputeErrorBalanceCap) return Loc("compute_redeem_balance_cap");
  if (errorId == urnet::SidecarComputeErrorDailyLimit) return Loc("compute_pay_daily_limit");
  if (errorId == urnet::SidecarComputeErrorTermsChanged) return Loc("compute_launch_changed");
  return Loc("compute_launch_failed");
}

// Why the button is off, "" where the sheet says it already.
hstring ReasonWords(const std::string& reason) {
  if (reason == urnet::SidecarComputeReasonMayNotBuy) return Loc("compute_may_not_buy");
  if (reason == urnet::SidecarComputeReasonSalesClosed) return Loc("compute_sales_closed");
  if (reason == urnet::SidecarComputeReasonNameNeeded) return Loc("compute_launch_name_needed");
  if (reason == urnet::SidecarComputeReasonChooseSeller) return Loc("compute_launch_seller");
  if (reason == urnet::SidecarComputeReasonDisclosure) return Loc("compute_launch_read_first");
  return {};
}

hstring ActWords(const std::string& act) {
  if (act == urnet::SidecarComputeActRetry) return Loc("retry");
  if (act == urnet::SidecarComputeActAcknowledge) return Loc("bot_run_understand");
  if (act == urnet::SidecarComputeActStart) return Loc("settings_calendar_start");
  return Loc("continue_txt");
}

}  // namespace

EnclaveSheet::EnclaveSheet(kit::FrameworkElement over, const ScreenContext& context, Holds holds)
    : over_(std::move(over)),
      context_(context),
      holds_(std::move(holds)),
      sheet_([this](const std::string&) { return Parts(); },
             [this](const std::string&) { Act([](const Controller& c) { c.dismiss(); }); }) {}

void EnclaveSheet::Open() {
  if (!holder_) {
    holder_ = &holds_(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          return sidecar.openComputePlansViewController(api);
        },
        [this](const Snapshot* snapshot) { Draw(snapshot); });
  }
  Act([](const Controller& c) { c.openEnclave(urnet::SidecarComputeSheetTask); });
}

void EnclaveSheet::Act(std::function<void(const Controller&)> act) {
  if (holder_) holder_->Act(std::move(act));
}

void EnclaveSheet::Draw(const Snapshot* snapshot) {
  shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
  const std::string sheet = shown_ ? shown_->sheet : std::string();
  if (!sheet.empty() && sheet != urnet::SidecarComputeSheetTask) {
    // the month to set aside is paid for on the balance's own page
    Leave({"T7", ""});
    return;
  }
  sheet_.Show(over_, context_, shown_ && shown_->launch ? sheet : std::string());
  TellDisclosure();
}

void EnclaveSheet::Leave(Route route) {
  shown_.reset();
  sheet_.Show(over_, context_, "");
  Act([](const Controller& c) { c.dismiss(); });
  context_.open(std::move(route));
}

// Only a disclosure whose text is on the screen can be accepted.
void EnclaveSheet::TellDisclosure() {
  const bool shows = shown_ && shown_->launch && shown_->launch->disclosure;
  if (!shows) {
    told_.clear();
    return;
  }
  const urnet::SidecarComputeDisclosure& disclosure = *shown_->launch->disclosure;
  const std::string showing = disclosure.id + "\n" + std::to_string(disclosure.version);
  if (std::exchange(told_, showing) == showing) return;
  Act([id = disclosure.id, version = disclosure.version](const Controller& c) { c.disclosureShown(id, version); });
}

SheetParts EnclaveSheet::Parts() {
  const urnet::SidecarComputeLaunch& launch = *shown_->launch;
  SheetParts sheet{.title = Loc("cloud_kind_agents_enclave")};
  if (launch.state == urnet::SidecarComputeLaunchStarted) {
    AddSaid(sheet.items, "started", Say("compute_launch_started", InSentence(launch.name)), kit::Tone::Good);
    return sheet;
  }
  const std::string read = launch.read ? launch.read->state : std::string(urnet::SidecarReadLoading);
  if (launch.terms) {
    AddTerms(sheet.items);
  } else if (read == urnet::SidecarReadLoading) {
    sheet.items.push_back({.key = "reading", .part = kit::Read{.view = {.body = ReadBody::Loading}}});
  } else if (read != urnet::SidecarReadContent && ValuesOf(shown_->sellers).empty()) {
    std::optional<kit::Action> retry;
    if (launch.read->can_retry) {
      retry = {.label = Loc("retry"), .run = [this] { Act([](const Controller& c) { c.refresh(); }); }};
    }
    sheet.items.push_back(MessageItem("unread", Loc("compute_launch_unread"), std::move(retry)));
    AddOwnCloud(sheet.items);
  } else {
    AddChoice(sheet.items);
  }
  AddSaid(sheet.items, "error", ErrorWords(launch.error_id), kit::Tone::Danger);
  AddButton(sheet);
  return sheet;
}

void EnclaveSheet::AddButton(SheetParts& sheet) {
  if (!shown_->button || shown_->button->act.empty()) return;
  const urnet::SidecarComputeButton& button = *shown_->button;
  const bool ready = button.state == urnet::SidecarComputeButtonReady;
  const bool busy =
      button.state == urnet::SidecarComputeButtonBusy || button.reason == urnet::SidecarComputeReasonLoading;
  if (!ready && !busy) {
    if (const hstring reason = ReasonWords(button.reason); !reason.empty()) {
      sheet.items.push_back({.key = "reason", .part = kit::Note{reason}});
    }
  }
  sheet.action = {.label = ActWords(button.act),
                  .run = [this, offer = button.offer_id] { Act([offer](const Controller& c) { c.proceed(offer); }); },
                  .enabled = ready,
                  .busy = busy};
  const urnet::SidecarComputeLaunch& launch = *shown_->launch;
  if (!launch.terms || button.act == urnet::SidecarComputeActRetry) return;
  // a price, and who can read what runs there: agreed to once it was in view
  sheet.action.agrees = true;
  const urnet::SidecarComputeLaunchTerms& terms = *launch.terms;
  sheet.asked = terms.name + "\n" + terms.shape + "\n" + terms.provider + "\n" + terms.label + "\n" +
                terms.region_claim + "\n" + std::to_string(terms.hour_nano_usd) + "\n" +
                (terms.reserve ? std::to_string(terms.reserve_nano_usd) : std::string("-"));
  if (const auto& text = launch.disclosure) sheet.asked += "\n" + text->id + "\n" + std::to_string(text->version);
}

void EnclaveSheet::AddChoice(std::vector<kit::Item>& items) {
  const urnet::SidecarComputeLaunch& launch = *shown_->launch;
  kit::Group enclaves;
  for (const auto& enclave : ValuesOf(shown_->enclaves)) {
    kit::Row row{.key = "enclave-" + enclave.enclave_id, .title = NameText(enclave.name), .whole = true};
    if (0 < enclave.reserved_until_millis) {
      row.supporting = Say("compute_tier_reserved", InSentence(DayText(enclave.reserved_until_millis)),
                           ExactIn(enclave.reserve_left_nano_usd));
    }
    if (enclave.running) {
      row.end = kit::End::Value(Loc("programs_section_running"));
    } else {
      row.end = kit::End::Choice(enclave.chosen);
      row.press = [this, id = enclave.chosen ? std::string() : enclave.enclave_id] {
        Act([id](const Controller& c) { c.chooseEnclave(id); });
      };
    }
    enclaves.rows.push_back(std::move(row));
  }
  items.push_back({.key = "enclaves", .part = std::move(enclaves)});
  if (launch.restart_id.empty()) {
    items.push_back({.key = "name",
                     .part = kit::Field{.label = Loc("compute_launch_name"),
                                        .text = winrt::to_hstring(launch.name),
                                        .edited = [this](std::string name) {
                                          Act([name](const Controller& c) { c.setEnclaveName(name); });
                                        }}});
    const std::vector<std::string>& shapes = ValuesOf(shown_->shapes);
    if (1 < shapes.size()) {
      kit::Choice machines{.name = Loc("compute_launch_machine"), .chosenKey = launch.shape};
      for (const std::string& shape : shapes) machines.options.push_back({shape, NameText(shape)});
      machines.chosen = [this](const std::string& shape) {
        Act([shape](const Controller& c) { c.setEnclaveShape(shape); });
      };
      items.push_back({.key = "machine-title", .part = kit::SectionTitle{Loc("compute_launch_machine")}});
      items.push_back({.key = "machine", .part = std::move(machines)});
    }
    if (0 < launch.shape_more_nano_usd) {
      items.push_back(
          {.key = "machine-more", .part = kit::Note{Say("compute_tier_more", ExactIn(launch.shape_more_nano_usd))}});
    }
  }
  AddSellers(items);
  if (0 < launch.reserve_nano_usd || !launch.provider.empty()) {
    kit::Row reserve{.key = "reserve", .title = Loc("compute_launch_reserve")};
    if (0 < launch.reserve_nano_usd) {
      reserve.supporting = Say("compute_tier_reserve", ExactIn(launch.reserve_nano_usd));
    }
    reserve.end = kit::End::Switch(launch.reserve, [this](bool on) {
      Act([on](const Controller& c) { c.setReserve(on); });
    });
    items.push_back({.key = "reserve", .part = kit::Group{{std::move(reserve)}}});
    items.push_back({.key = "reserve-returns", .part = kit::Note{Loc("compute_tier_return")}});
  }
}

void EnclaveSheet::AddSellers(std::vector<kit::Item>& items) {
  const urnet::SidecarComputeLaunch& launch = *shown_->launch;
  items.push_back(
      {.key = "sellers-title",
       .part = kit::SectionTitle{FactsLine({Loc("compute_launch_sellers"), NameText(launch.shape)})}});
  if (launch.layout == urnet::SidecarComputeLayoutLarge || !launch.search.empty()) {
    items.push_back({.key = "sellers-search",
                     .part = kit::Search{.name = Loc("compute_sellers_search"),
                                         .query = winrt::to_hstring(launch.search),
                                         .changed = [this](std::string words) {
                                           Act([words](const Controller& c) { c.searchSellers(words); });
                                         }}});
  }
  const std::vector<urnet::SidecarComputeSellerRow>& sellers = ValuesOf(shown_->sellers);
  if (sellers.empty()) items.push_back(MessageItem("sellers-none", Loc("compute_launch_no_sellers")));
  bool hasCloud = false;
  kit::Group group;
  for (const auto& seller : sellers) {
    const hstring more = seller.more_nano_usd == 0 ? hstring{} : Say("compute_tier_more", ExactIn(seller.more_nano_usd));
    // who runs it and what it costs is what the person chooses by
    kit::Row row{.key = "seller-" + seller.key, .whole = true};
    if (!seller.cloud.empty()) {
      hasCloud = true;
      row.title = FactsLine({NameText(seller.label), NameText(seller.cloud_holder)});
      row.supporting = FactsLine(
          {PerHour(seller.hour_nano_usd), more, ClaimWords(seller.region_claim), CloudWords(seller.cloud_line)});
      row.end = kit::End::Go();
      row.press = [this] { Leave({"CL1", ""}); };
    } else {
      row.title = NameText(seller.provider_name);
      row.supporting = FactsLine(
          {PerHour(seller.hour_nano_usd), more, ClaimWords(seller.region_claim), HolderWords(seller.provider)});
      row.end = kit::End::Choice(seller.chosen);
      row.press = [this, provider = seller.provider] {
        Act([provider](const Controller& c) { c.chooseSeller(provider); });
      };
    }
    group.rows.push_back(std::move(row));
  }
  items.push_back({.key = "sellers", .part = std::move(group)});
  if (static_cast<int64_t>(sellers.size()) < launch.seller_count) {
    kit::Action more{.label = Loc("compute_sellers_more"),
                     .run = [this] { Act([](const Controller& c) { c.moreSellers(); }); }};
    items.push_back({.key = "sellers-more", .part = kit::Actions{{std::move(more)}}});
  }
  if (!hasCloud) AddOwnCloud(items);
}

void EnclaveSheet::AddOwnCloud(std::vector<kit::Item>& items) {
  kit::Row cloud{.key = "own-cloud", .title = Loc("cloud_setup_entry"), .end = kit::End::Go()};
  cloud.press = [this] { Leave({"CL1", ""}); };
  items.push_back({.key = "cloud", .part = kit::Group{{std::move(cloud)}}});
}

void EnclaveSheet::AddTerms(std::vector<kit::Item>& items) {
  const urnet::SidecarComputeLaunch& launch = *shown_->launch;
  const urnet::SidecarComputeLaunchTerms& terms = *launch.terms;
  kit::Facts facts{{{Loc("compute_launch_name"), NameText(terms.name)},
                    {Loc("compute_launch_machine"), NameText(terms.shape)},
                    {Loc("compute_launch_sellers"),
                     FactsLine({NameText(terms.provider_name), NameText(terms.label),
                                terms.provider == kCathedral ? hstring{} : Loc("models_holder")})},
                    {Loc("compute_launch_price"), PerHour(terms.hour_nano_usd)}}};
  if (terms.reserve) {
    facts.facts.push_back(
        {Loc("compute_launch_reserve"), kit::MoneyText(terms.reserve_nano_usd, kit::MoneyForm::Exact)});
  }
  items.push_back({.key = "terms", .part = std::move(facts)});
  if (!terms.region_claim.empty()) items.push_back({.key = "claim", .part = kit::Note{ClaimWords(terms.region_claim)}});
  items.push_back({.key = "holder", .part = kit::Note{HolderWords(terms.provider)}});
  if (!launch.disclosure) return;
  const urnet::SidecarComputeDisclosure& disclosure = *launch.disclosure;
  items.push_back({.key = "disclosure",
                   .part = kit::SectionTitle{
                       Say("support_notice_version", InSentence(disclosure.id), CountIn(disclosure.version))}});
  // in the policy's own words, whole
  const auto line = [&items](const std::string& key, const std::string& text) {
    if (!text.empty()) items.push_back({.key = key, .part = kit::Words{NameText(text)}});
  };
  const auto list = [&](const std::string& key, const hstring& title, const std::vector<std::string>& lines) {
    if (lines.empty()) return;
    items.push_back({.key = key, .part = kit::SectionTitle{title}});
    for (size_t i = 0; i < lines.size(); ++i) line(key + "-" + std::to_string(i), lines[i]);
  };
  line("disclosure-label", disclosure.label);
  line("disclosure-asks", disclosure.asks);
  line("disclosure-summary", disclosure.summary);
  list("exposed", Loc("bot_run_exposed"), ValuesOf(disclosure.exposed_lines));
  list("private", Loc("bot_run_private"), ValuesOf(disclosure.private_lines));
}

}  // namespace urnw::sidecar::bot
