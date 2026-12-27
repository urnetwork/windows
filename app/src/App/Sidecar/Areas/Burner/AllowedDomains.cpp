// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Burner/AllowedDomains.h"

#include <utility>

#include "PageContext.h"
#include "Strings.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

constexpr std::array<int64_t, 3> kDays{urnet::SidecarMailAllowDay, urnet::SidecarMailAllowWeek,
                                       urnet::SidecarMailAllowMonth};

hstring AllowedTaskText(const AllowedDomain& domain) {
  return TaskText(domain.task, AllowedRefusalKey, "burner_group_write_unknown");
}

hstring UntilText(int64_t endMillis) { return Say("burner_allowed_until", InSentence(DateTimeText(endMillis))); }

bool Acts(const AllowedDomain& domain, const char* act) { return domain.act == act && IsRunning(domain.task); }

}  // namespace

ReadWords AllowedWords() { return {.failed = Localized("load_failed"), .unavailable = Localized("load_failed")}; }

void AddAllowedDomains(std::vector<kit::Item>& items, const AllowedSnapshot& now, kit::Item state,
                       std::function<void(const std::string& domain)> end) {
  if (!now.read || now.read->state == urnet::SidecarReadLoading || now.read->state == urnet::SidecarReadEmpty) return;
  items.push_back({.key = "allowed-title", .part = kit::SectionTitle{Loc("burner_allowed_domains")}});
  if (now.read->state != urnet::SidecarReadContent) {
    items.push_back(std::move(state));
    return;
  }
  items.push_back({.key = "allowed-note", .part = kit::Note{Loc("burner_allowed_domains_note")}});
  kit::Group group;
  for (const AllowedDomain& domain : ValuesOf(now.domains)) {
    const hstring label = Loc("burner_allowed_end");
    kit::Row row{.key = "allowed:" + domain.domain,
                 .title = AddressText(domain.domain),
                 .supporting = FactsLine({domain.end_millis == 0 ? Loc("burner_allowed_no_end") : UntilText(domain.end_millis),
                                          AllowedTaskText(domain)})};
    if (Acts(domain, urnet::SidecarMailAllowedActEnd)) {
      row.end = kit::End::Busy(label);
    } else {
      row.end = kit::End::Act(
          {.label = label, .run = [end, name = domain.domain] { end(name); }, .enabled = domain.can_end});
    }
    group.rows.push_back(std::move(row));
  }
  if (!group.rows.empty()) items.push_back({.key = "allowed", .part = std::move(group)});
}

bool IsAllowed(const std::optional<AllowedSnapshot>& now, const std::string& domain) {
  if (!now) return false;
  for (const AllowedDomain& allowed : ValuesOf(now->domains)) {
    if (allowed.allowed && IsSameDomain(allowed.domain, domain)) return true;
  }
  return false;
}

AllowDomainSheet::Ends EndsOf(const AllowedMail& mail) {
  AllowDomainSheet::Ends ends{};
  for (size_t i = 0; i < kDays.size(); ++i) ends[i] = mail.endMillis(kDays[i]);
  return ends;
}

void AllowDomainSheet::Open(const std::string& domain) {
  domain_ = domain;
  days_ = urnet::SidecarMailAllowWeek;
}

void AllowDomainSheet::Draw(const kit::FrameworkElement& over, const ScreenContext& context,
                            const std::optional<AllowedSnapshot>& now,
                            std::function<void(const std::string& domain, int64_t days)> allow) {
  const AllowedDomain* shown = now && now->shown && IsSameDomain(now->shown->domain, domain_) ? &*now->shown : nullptr;
  // allowed: the message's own page has what comes next
  if (shown && shown->allowed) domain_.clear();
  if (domain_.empty()) {
    redraw_ = {};
    slot_.Close();
    return;
  }
  redraw_ = [this, over, context, now, allow] { Draw(over, context, now, allow); };
  SheetParts parts{.title = Say("burner_allow_domain", InSentence(domain_))};
  parts.items.push_back({.key = "means", .part = kit::Words{Say("burner_allow_domain_body", InSentence(domain_))}});
  kit::Choice choice{.name = Loc("expires"), .chosenKey = std::to_string(days_)};
  int64_t end = 0;
  for (size_t i = 0; i < kDays.size(); ++i) {
    choice.options.push_back({std::to_string(kDays[i]), SayCount("days_count", kDays[i], kDays[i]), {}});
    if (kDays[i] == days_) end = ends_[i];
  }
  choice.chosen = [this](const std::string& days) {
    days_ = std::stoll(days);
    if (const auto redraw = redraw_) redraw();
  };
  parts.items.push_back({.key = "days", .part = std::move(choice)});
  if (0 < end) parts.items.push_back({.key = "until", .part = kit::Note{UntilText(end)}});
  if (shown) {
    AddSaid(parts.foot, "said", AllowedTaskText(*shown),
            IsWaiting(shown->task) ? kit::Tone::Caution : kit::Tone::Danger);
  }
  parts.asked = domain_;
  parts.action = {.label = Say("burner_allow_domain", InSentence(domain_)),
                  .run = [this, allow] { allow(domain_, days_); },
                  .enabled = shown && shown->can_allow,
                  .busy = shown && Acts(*shown, urnet::SidecarMailAllowedActAllow),
                  .agrees = true};
  slot_.Show(over, context, std::move(parts), [this] {
    domain_.clear();
    redraw_ = {};
  });
}

}  // namespace urnw::sidecar::burner
