// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Compute/EnclaveBody.h"

#include <optional>
#include <utility>

#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Bot/TierParts.h"
#include "Sidecar/Areas/Compute/PlanWords.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::compute {

namespace {

using Launch = urnet::SidecarComputeLaunch;
using Controller = Plans::Controller;

void AddOwnCloud(std::vector<kit::Item>& items, const EnclaveLink& link) {
  kit::Row cloud{.key = "own-cloud", .title = Loc("cloud_setup_entry"), .end = kit::End::Go()};
  cloud.press = link.openCloud;
  items.push_back({.key = "cloud", .part = kit::Group{{std::move(cloud)}}});
}

// What runs is not what is being started, so each has its heading.
void AddEnclaves(std::vector<kit::Item>& items, const Plans::Snapshot& now, const EnclaveLink& link) {
  kit::Group running;
  kit::Group stopped;
  for (const auto& enclave : ValuesOf(now.enclaves)) {
    kit::Row row{.key = "enclave-" + enclave.enclave_id, .title = NameText(enclave.name), .whole = true};
    row.pill = bot::TierPill(enclave.tier_id);
    row.supporting = bot::RowLines(
        {enclave.reserved_until_millis <= 0
             ? hstring{}
             : Say("compute_tier_reserved", InSentence(DayText(enclave.reserved_until_millis)),
                   ExactIn(enclave.reserve_left_nano_usd)),
         enclave.tier_off ? Loc("model_tiers_enclave_off") : hstring{}});
    if (enclave.running) {
      running.rows.push_back(std::move(row));
      continue;
    }
    row.end = kit::End::Choice(enclave.chosen);
    row.press = [act = link.act, id = enclave.chosen ? std::string() : enclave.enclave_id] {
      act([id](const Controller& c) { c.chooseEnclave(id); });
    };
    stopped.rows.push_back(std::move(row));
  }
  if (!running.rows.empty()) {
    items.push_back({.key = "running-title", .part = kit::SectionTitle{Loc("compute_launch_already_running")}});
    items.push_back({.key = "running", .part = std::move(running)});
  }
  if (!stopped.rows.empty()) {
    items.push_back({.key = "stopped-title", .part = kit::SectionTitle{Loc("compute_launch_start_again")}});
    items.push_back({.key = "stopped", .part = std::move(stopped)});
  }
}

void AddNew(std::vector<kit::Item>& items, const Plans::Snapshot& now, const EnclaveLink& link) {
  const Launch& launch = *now.launch;
  items.push_back({.key = "name",
                   .part = kit::Field{.label = Loc("compute_launch_name"),
                                      .text = winrt::to_hstring(launch.name),
                                      .edited = [act = link.act](std::string name) {
                                        act([name](const Controller& c) { c.setEnclaveName(name); });
                                      }}});
  const std::vector<std::string>& shapes = ValuesOf(now.shapes);
  if (1 < shapes.size()) {
    kit::Choice machines{.name = Loc("compute_launch_machine"), .chosenKey = launch.shape};
    for (const std::string& shape : shapes) machines.options.push_back({shape, NameText(shape)});
    machines.chosen = [act = link.act](const std::string& shape) {
      act([shape](const Controller& c) { c.setEnclaveShape(shape); });
    };
    items.push_back({.key = "machine-title", .part = kit::SectionTitle{Loc("compute_launch_machine")}});
    items.push_back({.key = "machine", .part = std::move(machines)});
  }
  if (0 < launch.shape_more_nano_usd) {
    items.push_back(
        {.key = "machine-more", .part = kit::Note{Say("compute_tier_more", ExactIn(launch.shape_more_nano_usd))}});
  }
}

// Who runs it and what it costs is what the person chooses by.
kit::Row SellerRow(const urnet::SidecarComputeSellerRow& seller, const EnclaveLink& link) {
  const hstring more =
      seller.more_nano_usd == 0 ? hstring{} : Say("compute_tier_more", ExactIn(seller.more_nano_usd));
  const bool isCloud = !seller.cloud.empty();
  kit::Row row{.key = "seller-" + seller.key, .whole = true, .pill = bot::TierPill(seller.tier_id)};
  row.supporting = FactsLine({PerHour(seller.hour_nano_usd), more, ClaimWords(seller.region_claim),
                              isCloud ? CloudWords(seller.cloud_line) : HolderWords(seller.provider),
                              seller.tier_off ? Loc("model_tiers_model_off") : hstring{}});
  row.enabled = !seller.tier_off;
  if (isCloud) {
    row.title = FactsLine({NameText(seller.label), NameText(seller.cloud_holder)});
    row.end = kit::End::Go();
    row.press = link.openCloud;
  } else {
    row.title = NameText(seller.provider_name);
    row.end = kit::End::Choice(seller.chosen);
    row.press = [act = link.act, provider = seller.provider] {
      act([provider](const Controller& c) { c.chooseSeller(provider); });
    };
  }
  return row;
}

void AddSellers(std::vector<kit::Item>& items, const Plans::Snapshot& now, const EnclaveLink& link) {
  const Launch& launch = *now.launch;
  items.push_back({.key = "sellers-title",
                   .part = kit::SectionTitle{FactsLine({Loc("compute_launch_sellers"), NameText(launch.shape)})}});
  if (launch.layout == urnet::SidecarComputeLayoutLarge || !launch.search.empty()) {
    items.push_back({.key = "sellers-search",
                     .part = kit::Search{.name = Loc("compute_sellers_search"),
                                         .query = winrt::to_hstring(launch.search),
                                         .changed = [act = link.act](std::string words) {
                                           act([words](const Controller& c) { c.searchSellers(words); });
                                         }}});
  }
  const std::vector<urnet::SidecarComputeSellerRow>& sellers = ValuesOf(now.sellers);
  if (sellers.empty()) {
    // no reason where there are some, and the search finds none of them
    const hstring why = ReasonWords(launch.sellers_reason);
    items.push_back(MessageItem("sellers-none", why.empty() ? Loc("compute_launch_no_sellers") : why));
  }
  bool hasCloud = false;
  kit::Group group;
  for (const auto& seller : sellers) {
    hasCloud |= !seller.cloud.empty();
    group.rows.push_back(SellerRow(seller, link));
  }
  items.push_back({.key = "sellers", .part = std::move(group)});
  if (static_cast<int64_t>(sellers.size()) < launch.seller_count) {
    kit::Action more{.label = Loc("compute_sellers_more"),
                     .run = [act = link.act] { act([](const Controller& c) { c.moreSellers(); }); }};
    items.push_back({.key = "sellers-more", .part = kit::Actions{{std::move(more)}}});
  }
  if (!hasCloud && (launch.role != "indexer" || launch.sellers_reason != urnet::SidecarComputeReasonNoRoom)) {
    AddOwnCloud(items, link);
  }
}

void AddReserve(std::vector<kit::Item>& items, const Launch& launch, const EnclaveLink& link) {
  if (launch.reserve_nano_usd <= 0 && launch.provider.empty()) return;
  kit::Row reserve{.key = "reserve", .title = Loc("compute_launch_reserve")};
  if (0 < launch.reserve_nano_usd) {
    reserve.supporting = Say("compute_tier_reserve", ExactIn(launch.reserve_nano_usd));
  }
  reserve.end = kit::End::Switch(launch.reserve, [act = link.act](bool on) {
    act([on](const Controller& c) { c.setReserve(on); });
  });
  items.push_back({.key = "reserve", .part = kit::Group{{std::move(reserve)}}});
  items.push_back({.key = "reserve-returns", .part = kit::Note{Loc("compute_tier_return")}});
}

// The terms the device answered. What the person decides by is in the page's own colour,
// and no quiet note.
void AddTerms(std::vector<kit::Item>& items, const Launch& launch) {
  const urnet::SidecarComputeLaunchTerms& terms = *launch.terms;
  const bool isCathedral = terms.provider == kCathedral;
  const hstring runs = FactsLine({NameText(terms.provider_name), bot::LabelWithout(terms.tier_id, terms.label),
                                  isCathedral ? hstring{} : Loc("models_holder")});
  kit::Facts facts{{{Loc("compute_launch_name"), NameText(terms.name)},
                    {Loc("compute_launch_machine"), NameText(terms.shape)},
                    {.label = Loc("compute_launch_sellers"), .value = runs, .pill = bot::TierPill(terms.tier_id)},
                    {Loc("compute_launch_price"), PerHour(terms.hour_nano_usd)}}};
  if (terms.reserve) facts.facts.push_back({Loc("compute_launch_reserve"), ExactText(terms.reserve_nano_usd)});
  items.push_back({.key = "terms", .part = std::move(facts)});
  if (!terms.region_claim.empty()) items.push_back({.key = "claim", .part = kit::Note{ClaimWords(terms.region_claim)}});
  items.push_back({.key = "holder", .part = kit::Words{HolderWords(terms.provider)}});
  if (terms.mail_readers == urnet::SidecarMailReadersCathedral) {
    // the last above the button, which waits until it was in view
    items.push_back({.key = "readers",
                     .part = kit::Attention{.title = Loc("burner_indexer_readers_cathedral"),
                                            .text = Loc("burner_indexer_receives_now")}});
  } else if (terms.role == "indexer" && !isCathedral) {
    items.push_back({.key = "holder-mail", .part = kit::Words{Loc("compute_holder_indexer")}});
  }
}

}  // namespace

void AddEnclave(std::vector<kit::Item>& items, const Plans::Snapshot& now, const EnclaveLink& link) {
  const Launch& launch = *now.launch;
  if (launch.state == urnet::SidecarComputeLaunchStarted) return;
  if (const hstring why = EnclaveWhyWords(link.why); !why.empty()) {
    items.push_back({.key = "why", .part = kit::Note{why}});
  }
  if (launch.terms) {
    AddTerms(items, launch);
    return;
  }
  const std::string read = launch.read ? launch.read->state : std::string(urnet::SidecarReadLoading);
  if (read == urnet::SidecarReadLoading) {
    items.push_back({.key = "reading", .part = kit::Read{.view = {.body = ReadBody::Loading}}});
    return;
  }
  if (read != urnet::SidecarReadContent && ValuesOf(now.sellers).empty()) {
    std::optional<kit::Action> retry;
    if (launch.read->can_retry) {
      retry = {.label = Loc("retry"), .run = [act = link.act] { act([](const Controller& c) { c.refresh(); }); }};
    }
    items.push_back(MessageItem("unread", Loc("compute_launch_unread"), std::move(retry)));
    // whether a cloud of one's own gets the network's mail isn't known then
    if (launch.role != "indexer") AddOwnCloud(items, link);
    return;
  }
  AddEnclaves(items, now, link);
  if (launch.restart_id.empty()) AddNew(items, now, link);
  AddSellers(items, now, link);
  AddReserve(items, launch, link);
}

std::string TermsKey(const Launch& launch) {
  std::string key;
  if (const auto& terms = launch.terms) {
    key = terms->provider + "\n" + terms->label + "\n" + terms->tier_id + "\n" + terms->region_claim + "\n" +
          terms->mail_readers;
  }
  return key;
}

}  // namespace urnw::sidecar::compute
