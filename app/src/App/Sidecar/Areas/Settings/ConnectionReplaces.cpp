// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/ConnectionReplaces.h"

#include <utility>

#include "Sidecar/Areas/Bot/ModelWords.h"
#include "Sidecar/Areas/Settings/Settings.h"
#include "Sidecar/Core/CalendarWords.h"
#include "Sidecar/Shell/Links.h"

namespace urnw::sidecar::settings {

using kit::hstring;

namespace {

bool IsConnection(const Replace& replace) { return replace.kind_id == urnet::SidecarReplaceConnection; }
bool IsCalendar(const Replace& replace, const char* form) {
  return replace.kind_id == urnet::SidecarReplaceCalendar && replace.form_id == form;
}

hstring DeviceNames(const Replace& replace) {
  std::vector<hstring> names;
  for (const std::string& name : ValuesOf(replace.device_names)) names.push_back(NameText(name));
  return names.empty() ? Loc("remote_harnesses_unnamed") : hstring{bot::NamesIn(names)};
}

void AddWords(std::vector<kit::Item>& items, const char* key, const hstring& text) {
  items.push_back({.key = key, .part = kit::Words{text}});
}

void AddConnection(std::vector<kit::Item>& items, const Replace& replace) {
  AddWords(items, "ends", ReplaceQuestion(replace));
  if (!replace.page_url.empty()) {
    items.push_back({.key = "page",
                     .part = kit::Group{{{.key = "page",
                                          .title = Loc("connections_provider_page"),
                                          .end = kit::End::Go(),
                                          .press = [url = replace.page_url] { OpenLink(url); }}}}});
  }
  if (!replace.can_replace) AddWords(items, "elsewhere", Loc("removed_access_elsewhere"));
}

}  // namespace

hstring ReplaceService(const Replace& replace) {
  return NameText(replace.service_name.empty() ? replace.service_id : replace.service_name);
}

ReadWords ReplacesWords() {
  const std::wstring failed{Loc("removed_access_failed")};
  return {.failed = failed, .unavailable = failed};
}

bool ShowsReplaces(const std::optional<urnet::SidecarReadState>& read) {
  return read && read->state != urnet::SidecarReadLoading && read->state != urnet::SidecarReadEmpty;
}

void AddReplaces(std::vector<kit::Item>& items, const std::optional<urnet::SidecarReadState>& read,
                 const std::vector<Replace>& replaces, kit::Item state, const std::string& busyKey,
                 std::function<void(const std::string& key)> open) {
  if (!ShowsReplaces(read)) return;
  items.push_back({.key = "replaces-title", .part = kit::SectionTitle{Loc("removed_access_title")}});
  if (read->state != urnet::SidecarReadContent) {
    items.push_back(std::move(state));
    return;
  }
  items.push_back({.key = "replaces-intro", .part = kit::Note{Loc("removed_access_intro")}});
  kit::Group group;
  for (const Replace& replace : replaces) {
    const hstring label = NameText(replace.label);
    group.rows.push_back({.key = "replace-" + replace.key,
                          .title = label,
                          .supporting = FactsLine({IsConnection(replace) ? ReplaceService(replace) : NameText(replace.host),
                                                   NameText(replace.account_name), DeviceNames(replace)}),
                          .end = replace.key == busyKey ? kit::End::Busy(label) : kit::End::Go(),
                          .press = [open, key = replace.key] { open(key); }});
  }
  if (!group.rows.empty()) items.push_back({.key = "replaces", .part = std::move(group)});
}

void AddReplacesRow(std::vector<kit::Item>& items, const std::optional<urnet::SidecarReadState>& read,
                    const std::vector<Replace>& replaces, kit::Item state, std::function<void()> open) {
  if (!ShowsReplaces(read)) return;
  if (read->state != urnet::SidecarReadContent) {
    items.push_back({.key = "replaces-title", .part = kit::SectionTitle{Loc("removed_access_title")}});
    items.push_back(std::move(state));
    return;
  }
  items.push_back({.key = "replaces",
                   .part = kit::Group{{{.key = "replaces",
                                        .title = Loc("removed_access_title"),
                                        .whole = true,
                                        .supporting = Loc("removed_access_intro"),
                                        .end = kit::End::Go(CountText(static_cast<int64_t>(replaces.size()))),
                                        .press = std::move(open)}}}});
}

void AddReplaceWords(std::vector<kit::Item>& items, const Replace& replace) {
  AddWords(items, "held", replace.held ? Loc("removed_access_held") : Loc("removed_access_maybe"));
  kit::Facts facts;
  if (IsConnection(replace)) facts.facts.push_back({Loc("connections_service"), ReplaceService(replace)});
  if (!replace.host.empty()) facts.facts.push_back({Loc("calendar_add_server"), NameText(replace.host)});
  if (!replace.account_name.empty()) facts.facts.push_back({Loc("account"), NameText(replace.account_name)});
  facts.facts.push_back({Loc("removed_access_devices"), DeviceNames(replace)});
  items.push_back({.key = "facts", .part = std::move(facts)});
  if (replace.lost_or_stolen) items.push_back({.key = "gone", .part = kit::Note{Loc("other_device_gone")}});
  if (replace.renewed) AddWords(items, "renewed", Loc("removed_access_renewed"));
  if (IsConnection(replace)) AddConnection(items, replace);
  if (replace.gone) AddWords(items, "removed", Loc("removed_access_gone"));
  if (IsCalendar(replace, urnet::SidecarCalendarFormCaldav)) {
    if (const char* reach = CalendarReachKey(replace.reach_id)) AddWords(items, "reach", Loc(reach));
  } else if (IsCalendar(replace, urnet::SidecarCalendarFormIcs)) {
    AddWords(items, "reach", Loc("removed_access_calendar_address"));
  }
  if (SetsAgain(replace)) AddWords(items, "again", Loc("removed_access_calendar_again"));
}

bool ReplacesHere(const Replace& replace) { return IsConnection(replace) && replace.can_replace; }

// A kind of calendar that this app doesn't know has no form here to set it up with.
bool SetsAgain(const Replace& replace) {
  return !replace.gone && (IsCalendar(replace, urnet::SidecarCalendarFormCaldav) ||
                           IsCalendar(replace, urnet::SidecarCalendarFormIcs));
}

hstring ReplaceQuestion(const Replace& replace) {
  const std::wstring service = InSentence(replace.service_name.empty() ? replace.service_id : replace.service_name);
  return replace.page_url.empty() ? Say("plans_replace_body", service) : Say("removed_access_page_first", service);
}

}  // namespace urnw::sidecar::settings
