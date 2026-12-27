// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/ApprovalKeyPart.h"

#include <optional>
#include <utility>

#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::settings {
namespace {

using Snapshot = urnet::SidecarPresenceKeySnapshot;
using kit::hstring;
using pages::Loc;

hstring UntilText(int64_t atMillis) {
  return atMillis == 0 ? hstring{} : Say("approval_key_until", InSentence(DateTimeText(atMillis)));
}

// What came of the last change, or none where the row says it.
hstring OutcomeWords(const Snapshot& now) {
  if (now.outcome_id == urnet::SidecarPresenceKeyOutcomeNotConfirmed) {
    return ApprovalKeyWords(now.outcome_presence_id.empty() ? std::string(urnet::SidecarPresenceKeyRefused)
                                                            : now.outcome_presence_id);
  }
  if (now.outcome_id == urnet::SidecarPresenceKeyOutcomeRefused) return Loc("approval_outcome_refused");
  return {};
}

// Where this computer's key stands, with the one thing that helps.
void AddOwn(std::vector<kit::Item>& items, const Snapshot& now, const ApprovalKeyActs& acts) {
  const std::string& state = now.state_id;
  const bool isChanging = !now.changing_id.empty() && now.changing_key.empty();
  const auto addRow = [&](const hstring& title, const hstring& supporting, kit::End end) {
    kit::Group own;
    own.rows.push_back(
        {.key = "key-own", .title = title, .whole = true, .supporting = supporting, .end = std::move(end)});
    items.push_back({.key = "key", .part = std::move(own)});
  };
  if (state == urnet::SidecarPresenceKeyOk) {
    addRow(Loc("other_device_live"), UntilText(now.expires_at_millis),
           kit::End::Act({.label = Loc("approval_event_remove"),
                          .run = [remove = acts.remove] { remove({}, {}); },
                          .danger = true,
                          .enabled = now.can_remove || isChanging,
                          .busy = isChanging}));
    items.push_back({.key = "key-note", .part = kit::Note{Loc("approval_key_hello_lost")}});
  } else if (state == urnet::SidecarPresenceKeyNone && now.asks_recovery_code) {
    // their only device, and nothing else that lets them back in
    items.push_back({.key = "key", .part = kit::Words{Loc("approval_key_code_first")}});
    items.push_back(
        {.key = "key-acts",
         .part = kit::Actions{{{.label = Loc("approval_key_make_code"), .run = acts.makeCode},
                               {.label = Loc("approval_key_without_code"), .run = acts.addWithoutCode, .plain = true}}}});
  } else if (state == urnet::SidecarPresenceKeyNone) {
    addRow(Loc("private_add_key"), {},
           kit::End::Act({.label = Loc("add"),
                          .run = acts.add,
                          .enabled = now.can_add || isChanging,
                          .busy = isChanging}));
    items.push_back({.key = "key-note", .part = kit::Note{Loc("approval_key_none_hello")}});
  } else if (state == urnet::SidecarPresenceKeyAdding) {
    items.push_back(MessageItem("key", Loc("approval_key_adding")));
  } else if (state == urnet::SidecarPresenceKeyRemoving) {
    items.push_back(MessageItem("key", Loc("approval_key_removing")));
  } else if (state == urnet::SidecarPresenceKeyLost) {
    // only another device can mend it
    items.push_back(MessageItem("key", ApprovalKeyWords(state)));
    items.push_back({.key = "key-note", .part = kit::Note{Loc("approval_key_hello_lost")}});
  } else if (!state.empty()) {
    items.push_back(
        MessageItem("key", ApprovalKeyWords(state), kit::Action{.label = Loc("retry"), .run = acts.refresh}));
  }
}

void AddOthers(std::vector<kit::Item>& items, const Snapshot& now, const ApprovalKeyActs& acts) {
  kit::Group others;
  for (const urnet::SidecarPresenceKeyRow& other : ValuesOf(now.others)) {
    const hstring device = NameText(other.device_name);
    const bool isChanging = !now.changing_id.empty() && now.changing_key == other.key;
    kit::Row row{.key = "key-" + other.key,
                 .title = device.empty() ? Loc("approval_key_title") : device,
                 .whole = true,
                 .supporting = UntilText(other.expires_at_millis)};
    // it takes a key here to remove one there
    if (now.can_remove || isChanging) {
      row.end = kit::End::Act({.label = Loc("approval_event_remove"),
                               .run = [remove = acts.remove, key = other.key, device] { remove(key, device); },
                               .danger = true,
                               .busy = isChanging});
    }
    others.rows.push_back(std::move(row));
  }
  if (others.rows.empty()) return;
  items.push_back({.key = "keys-title", .part = kit::SectionTitle{Loc("other_device_title")}});
  items.push_back({.key = "keys", .part = std::move(others)});
}

}  // namespace

hstring ApprovalKeyWords(const std::string& reason) {
  if (reason == urnet::SidecarPresenceKeyNoPasscode) return Loc("approval_key_no_hello");
  if (reason == urnet::SidecarPresenceKeyUnsupported) return Loc("approval_key_unsupported");
  if (reason == urnet::SidecarPresenceKeyLockedOut) return Loc("approval_key_locked_out_computer");
  if (reason == urnet::SidecarPresenceKeyLost) return Loc("approval_key_lost");
  if (reason == urnet::SidecarPresenceKeyRefused) return Loc("approval_key_refused");
  return Loc("approval_key_failed");
}

void AddApprovalKey(std::vector<kit::Item>& items, const Snapshot* snapshot, const ApprovalKeyActs& acts) {
  if (!snapshot || (snapshot->read && snapshot->read->state != urnet::SidecarReadContent)) return;
  items.push_back({.key = "key-title", .part = kit::SectionTitle{Loc("approval_key_title")}});
  if (const hstring outcome = OutcomeWords(*snapshot); !outcome.empty()) {
    items.push_back(
        MessageItem("key-outcome", outcome, kit::Action{.label = Loc("got_it"), .run = acts.dismissOutcome}));
  }
  AddOwn(items, *snapshot, acts);
  AddOthers(items, *snapshot, acts);
}

kit::Question AskToAddApprovalKey(std::function<void()> add) {
  // with a key registered the network asks for it, so a lost one is said beforehand
  return {.title = Loc("private_add_key"),
          .text = Loc("approval_key_none_hello") + L"\n" + Loc("approval_key_add_hello") + L"\n" +
                  Loc("approval_key_hello_lost") + L" " + Loc("approval_key_only_computer"),
          .action = {.label = Loc("add"), .run = std::move(add)}};
}

kit::Question AskToRemoveApprovalKey(const hstring& device, std::function<void()> remove) {
  const hstring effect = Loc("approval_key_remove_body");
  return {.title = Loc("approval_key_remove"),
          .text = device.empty() ? effect : device + L"\n" + effect,
          .action = {.label = Loc("approval_event_remove"), .run = std::move(remove), .danger = true}};
}

}  // namespace urnw::sidecar::settings
