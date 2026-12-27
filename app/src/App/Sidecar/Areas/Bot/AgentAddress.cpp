// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/AgentAddress.h"

#include <string>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"

namespace urnw::sidecar::bot {

using pages::Loc;

namespace {

bool Runs(const AddressSnapshot& now, const char* taskKind) {
  return burner::IsRunning(now.task) && now.task_kind == taskKind;
}

// One that isn't made is refused as any other new address is.
kit::hstring TaskWords(const AddressSnapshot& now) {
  if (now.task_kind != urnet::SidecarAgentMailAddressTaskCreate) return burner::ChangeTaskText(now.task);
  return burner::TaskText(
      now.task, [](std::string_view errorId) { return burner::AddressResult("refused", errorId).key; },
      "burner_group_write_unknown");
}

void AskToCreate(const std::string& address, const AgentAddressActs& acts) {
  const std::wstring shown = InSentence(address);
  acts.ask({.title = Say("burner_agent_address_create_ask", shown),
            .text = Loc("burner_agent_address_line"),
            .action = {.label = Say("burner_agent_address_create", shown),
                       .run = [act = acts.act] { act([](const AddressController& c) { c.create(); }); }}});
}

void AskToDelete(const std::string& address, const AgentAddressActs& acts) {
  acts.ask({.title = Say("burner_agent_address_delete_ask", InSentence(address)),
            .text = Loc("burner_agent_address_delete_line"),
            .action = {.label = Loc("burner_agent_address_delete"),
                       .run = [act = acts.act] { act([](const AddressController& c) { c.delete_(); }); },
                       .danger = true}});
}

}  // namespace

void AddAgentAddress(std::vector<kit::Item>& items, const AddressSnapshot& now, bool ended,
                     const AgentAddressActs& acts) {
  const bool own = now.state_id == urnet::SidecarAgentMailAddressOwn;
  const bool none = now.state_id == urnet::SidecarAgentMailAddressNone;
  kit::Row row{.key = "agent-address", .whole = true};
  if (own) {
    row.title = burner::AddressText(now.address);
    row.end = kit::End::Act(
        {.label = Loc("copy"), .run = [copy = acts.copy, address = now.address] { copy(winrt::to_hstring(address)); }});
  } else if (ended) {
    return;
  } else if (none) {
    row.title = Loc("burner_agent_address_none");
  } else if (now.state_id == urnet::SidecarAgentMailAddressTaken) {
    row.title = Say("burner_agent_address_taken", InSentence(now.address));
  } else if (now.state_id == urnet::SidecarAgentMailAddressRefused) {
    row.title = Loc("burner_agent_address_refused");
  } else {
    return;
  }
  items.push_back({.key = "agent-address-title", .part = kit::SectionTitle{Loc("burner_agent_address")}});
  items.push_back({.key = "agent-address", .part = kit::Group{{std::move(row)}}});
  if (none) items.push_back({.key = "agent-address-line", .part = kit::Note{Loc("burner_agent_address_line")}});
  AddSaid(items, "agent-address-said", TaskWords(now), kit::Tone::Caution);
  const bool creating = Runs(now, urnet::SidecarAgentMailAddressTaskCreate);
  const bool deleting = Runs(now, urnet::SidecarAgentMailAddressTaskDelete);
  if (none && (now.can_create || creating)) {
    items.push_back({.key = "agent-address-create",
                     .part = kit::Actions{{{.label = Say("burner_agent_address_create", InSentence(now.address)),
                                            .run = [address = now.address, acts] { AskToCreate(address, acts); },
                                            .busy = creating}}}});
  }
  if (own && (now.can_delete || deleting)) {
    items.push_back({.key = "agent-address-delete",
                     .part = kit::Actions{{{.label = Loc("burner_agent_address_delete"),
                                            .run = [address = now.address, acts] { AskToDelete(address, acts); },
                                            .danger = true,
                                            .busy = deleting}}}});
  }
}

AddressSnapshot SampleAgentAddress(const char* stateId) {
  AddressSnapshot now;
  now.version = 1;
  now.read = SampleRead(urnet::SidecarReadContent);
  now.state_id = stateId;
  if (now.state_id != urnet::SidecarAgentMailAddressRefused) now.address = "build1@lee.ur.xyz";
  now.can_create = now.state_id == urnet::SidecarAgentMailAddressNone;
  now.can_delete = now.state_id == urnet::SidecarAgentMailAddressOwn;
  return now;
}

}  // namespace urnw::sidecar::bot
