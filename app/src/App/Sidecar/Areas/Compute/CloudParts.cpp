// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Compute/CloudParts.h"

#include <string_view>
#include <utility>

#include "Sidecar/Areas/Bot/ModelWords.h"
#include "Sidecar/Core/CloudPartWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Links.h"

namespace urnw::sidecar::compute {

namespace {

using Items = std::vector<kit::Item>;
using Part = urnet::SidecarCloudPart;

constexpr char kLinkField[] = "console-link";

// the table is without the sdk, and may not come apart from it
static_assert(CloudPartWord(urnet::SidecarCloudPartVm) && CloudPartWord(urnet::SidecarCloudPartDisk) &&
              CloudPartWord(urnet::SidecarCloudPartBootDisk) && CloudPartWord(urnet::SidecarCloudPartAddress) &&
              CloudPartWord(urnet::SidecarCloudPartNetwork) && CloudPartWord(urnet::SidecarCloudPartAccess) &&
              CloudPartWord(urnet::SidecarCloudPartStack));
static_assert(!CloudPartBills(true, urnet::SidecarCloudPartGone) && CloudPartBills(true, urnet::SidecarCloudPartMaybe));
static_assert(std::string_view(CloudLeftWord(false, urnet::SidecarCloudPartMaybe)) !=
              CloudLeftWord(false, urnet::SidecarCloudPartThere));
static_assert(CloudRefusalOf(urnet::SidecarCloudErrorLeft) && CloudRefusalOf(urnet::SidecarCloudErrorNotReleased) &&
              CloudRefusalOf(urnet::SidecarCloudErrorConsoleLink));

// Its kind; for one that this app doesn't know, the cloud's own name of it.
kit::Row PartRow(const Part& part, const std::string& cloud, size_t at) {
  kit::Row row{.key = "part-" + std::to_string(at), .whole = true};
  const char* const word = CloudPartWord(part.kind_id);
  if (word) {
    row.title = Loc(word);
    row.supporting = NameText(part.name);
  } else {
    row.title = part.name.empty() ? CloudName(cloud) : NameText(part.name);
  }
  return row;
}

}  // namespace

void AddParts(Items& items, const std::vector<Part>& parts, const std::string& cloud) {
  if (parts.empty()) return;
  kit::Group group;
  for (const Part& part : parts) {
    kit::Row row = PartRow(part, cloud, group.rows.size());
    const hstring costs = CloudPartBills(part.costs, part.state_id) ? Loc("cloud_part_costs") : hstring{};
    if (!part.console_url.empty()) {
      row.end = kit::End::Go(costs);
      row.press = [url = part.console_url] { OpenLink(url); };
    } else if (!costs.empty()) {
      row.end = kit::End::Value(costs);
    }
    group.rows.push_back(std::move(row));
  }
  items.push_back(
      {.key = "parts-title", .part = kit::SectionTitle{Say("cloud_parts_title", InSentence(CloudName(cloud)))}});
  items.push_back({.key = "parts", .part = std::move(group)});
}

void AddLeft(Items& items, const std::vector<Part>& left, bool isIndexerLeft, const std::string& cloud) {
  if (!left.empty()) {
    const std::wstring name = InSentence(CloudName(cloud));
    kit::Group group;
    for (const Part& part : left) {
      kit::Row row = PartRow(part, cloud, group.rows.size());
      const hstring stays = Loc(CloudLeftWord(part.costs, part.state_id));
      // the name is a line of its own: the sentence under it isn't a fact beside it
      row.supporting = row.supporting.empty() ? stays : row.supporting + L"\n" + stays;
      if (part.costs) row.supportingTone = kit::Tone::Caution;
      if (!part.console_url.empty()) {
        row.end = kit::End::Act(
            {.label = Say("cloud_left_open", name), .run = [url = part.console_url] { OpenLink(url); }});
      }
      group.rows.push_back(std::move(row));
    }
    items.push_back({.key = "left-title", .part = kit::SectionTitle{Say("cloud_left_title", name)}});
    items.push_back({.key = "left", .part = std::move(group)});
  }
  if (isIndexerLeft) AddSaid(items, "left-indexer", Loc("cloud_left_indexer"), kit::Tone::Caution);
}

void AddPriceParts(Items& items, const urnet::SidecarCloudPrice& price) {
  kit::Facts facts;
  const auto add = [&facts](const hstring& name, int64_t micros) {
    if (0 < micros) facts.facts.push_back({name, Say("cloud_cost_month", InSentence(CloudMoney(micros)))});
  };
  add(Loc("cloud_part_vm"), price.machine_micros);
  add(Loc("cloud_disk"), price.disk_micros);
  add(Loc("cloud_price_boot_disk"), price.boot_disk_micros);
  add(Loc("cloud_price_address"), price.address_micros);
  if (!facts.facts.empty()) items.push_back({.key = "price-parts", .part = std::move(facts)});
}

hstring PriceDay(const urnet::SidecarCloudPrice& price, const std::string& cloud) {
  if (price.prices_date.empty()) return {};
  return Say("cloud_price_date", InSentence(CloudName(cloud)), InSentence(bot::ModelDayText(price.prices_date)));
}

// ---- AWS's console ----

ConsoleWait::ConsoleWait(std::function<void(const std::string& link)> taken, std::function<void()> redraw,
                         std::function<void(const std::string& key)> focus)
    : taken_(std::move(taken)), redraw_(std::move(redraw)), focus_(std::move(focus)) {}

void ConsoleWait::AddTo(Items& items, bool canHandIn, const std::string& errorId,
                        std::optional<kit::Action> again) {
  kit::Attention wait{.title = Loc("cloud_waits_console"), .text = Loc("cloud_waits_console_line")};
  if (again) wait.actions.push_back(std::move(*again));
  items.push_back({.key = "console", .part = std::move(wait)});
  if (!canHandIn) {
    End();
    return;
  }
  if (!open_) {
    kit::Action open{.label = Loc("cloud_link_hand_in"), .plain = true};
    open.run = [this] {
      Open();
      focus_(kLinkField);
    };
    items.push_back({.key = "console-hand-in", .part = kit::Actions{{std::move(open)}}});
    return;
  }
  kit::Field field{.label = Loc("cloud_link_field"), .exact = true};
  if (!errorId.empty()) {
    // the wrong one stays in the field, for the person to look at
    field.line = CloudErrorWords(errorId, "", urnet::SidecarCloudAmazon);
    field.tone = kit::Tone::Danger;
  }
  field.edited = [this](std::string text) {
    const bool wasEmpty = typed_.empty();
    typed_ = std::move(text);
    if (wasEmpty != typed_.empty()) redraw_();
  };
  field.entered = [this] { HandIn(); };
  items.push_back({.key = kLinkField, .part = std::move(field)});
  items.push_back({.key = "console-go",
                   .part = kit::Actions{{{.label = Loc("continue_txt"),
                                          .run = [this] { HandIn(); },
                                          .enabled = !typed_.empty()}}}});
}

void ConsoleWait::End() {
  open_ = false;
  typed_.clear();
}

void ConsoleWait::Open() {
  open_ = true;
  redraw_();
}

void ConsoleWait::HandIn() {
  if (!typed_.empty()) taken_(typed_);
}

// ---- previews ----

std::vector<Part> SampleParts(const std::string& cloud) {
  const bool isAmazon = cloud == urnet::SidecarCloudAmazon;
  const char* const there = urnet::SidecarCloudPartThere;
  const char* const page = "https://console.example.com/";
  std::vector<Part> parts = {
      {urnet::SidecarCloudPartVm, "ur-indexer-1", there, true, page},
      {urnet::SidecarCloudPartDisk, "ur-indexer-1-data", there, true, page},
      {urnet::SidecarCloudPartBootDisk, "ur-indexer-1", there, true, ""},
      {urnet::SidecarCloudPartAddress, "203.0.113.7", there, true, ""},
      {urnet::SidecarCloudPartNetwork, "ur-indexer-1-net", there, false, page},
      {urnet::SidecarCloudPartAccess, "ur-indexer-1-key", there, false, page},
  };
  if (isAmazon) parts.push_back({urnet::SidecarCloudPartStack, "ur-indexer-1", there, false, page});
  return parts;
}

std::vector<Part> SampleLeft() {
  const char* const page = "https://console.example.com/";
  return {{urnet::SidecarCloudPartDisk, "ur-indexer-1-data", urnet::SidecarCloudPartMaybe, true, page},
          {urnet::SidecarCloudPartNetwork, "ur-indexer-1-net", urnet::SidecarCloudPartMaybe, false, page},
          {urnet::SidecarCloudPartAccess, "ur-indexer-1-key", urnet::SidecarCloudPartThere, false, ""}};
}

}  // namespace urnw::sidecar::compute
