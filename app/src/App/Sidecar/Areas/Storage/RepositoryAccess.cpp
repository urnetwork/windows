// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Storage/RepositoryAccess.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamRepositoryWords.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::storage {

using kit::hstring;
using pages::Loc;
using Access = urnet::SidecarTeamProjectAccess;
using Page = urnet::SidecarTeamProjectPage;

namespace {

const Page* PageOf(const AccessSnapshot* now, const std::string& key) {
  return now && now->page && now->page->key == key ? &*now->page : nullptr;
}

// The person, or where the network has no address for them, their device.
hstring WhoText(const Access& access) {
  return access.person_name.empty() && !access.device_name.empty() ? NameText(access.device_name)
                                                                   : account::PersonName(access.person_name);
}

kit::Row AccessRow(const Access& access, const ActOnAccess& act) {
  return {.key = "access-" + access.key,
          .title = WhoText(access),
          .whole = true,
          .supporting = FactsLine({account::SharedAccessText(access.access_id), account::AccessEndText(access.until_millis),
                                   access.one_device ? account::OneDeviceText(access.device_name) : hstring{}}),
          // it stays until the sdk says that it ended
          .end = kit::End::Act({.label = Loc("repo_access_end"),
                                .run = [act, key = access.key] {
                                  act([key](const AccessController& c) { c.askEnd(key); });
                                },
                                .danger = true,
                                .enabled = !access.is_ending,
                                .busy = access.is_ending})};
}

}  // namespace

void AddRepositoryAccess(std::vector<kit::Item>& items, const AccessSnapshot* now, const std::string& key,
                         const std::string& name, const ActOnAccess& act) {
  const Page* page = PageOf(now, key);
  if (!page) return;
  if (page->read_id == urnet::SidecarReadLoading) {
    items.push_back({.key = "access-title", .part = kit::SectionTitle{Loc("approval_field_access")}});
    items.push_back({.key = "access-reading", .part = kit::Read{.skeletonRowCount = 1}});
    return;
  }
  if (page->read_id != urnet::SidecarReadContent) return;
  account::AddTeamRepositoryNotice(items, now->notice,
                                   [act] { act([](const AccessController& c) { c.dismissNotice(); }); });
  if (!page->can_manage) {
    // one device alone answers for it, also where that is another one of the person's
    const hstring where = account::AnsweredOnText(page->answered_on_name);
    if (where.empty()) return;
    items.push_back({.key = "access-title", .part = kit::SectionTitle{Loc("approval_field_access")}});
    items.push_back(account::WordsItem("access-elsewhere", where));
    return;
  }
  if (page->can_show) {
    const hstring title = Loc("storage_repository_for_team");
    kit::Row row{.key = "shown",
                 .title = title,
                 .whole = true,
                 .supporting = page->shown ? Loc("storage_repository_for_team_note") : Loc("repo_access_show_note"),
                 // the Team reads the name: without one there is nothing to show
                 .enabled = page->shown || !name.empty()};
    row.end = page->is_changing ? kit::End::Busy(title) : kit::End::Switch(page->shown, [act](bool on) {
      act([on](const AccessController& c) { c.setShown(on); });
    });
    items.push_back({.key = "access-title", .part = kit::SectionTitle{Loc("approval_field_access")}});
    items.push_back({.key = "access-shown", .part = kit::Group{{std::move(row)}}});
  }
  // also where the Team can't see it: what was given can always end
  items.push_back({.key = "who-title", .part = kit::SectionTitle{Loc("repo_access_who")}});
  kit::Group people;
  for (const Access& access : ValuesOf(page->access)) people.rows.push_back(AccessRow(access, act));
  if (people.rows.empty()) {
    items.push_back({.key = "nobody", .part = kit::Note{Loc("repo_access_nobody")}});
  } else {
    items.push_back({.key = "who", .part = std::move(people)});
  }
}

void ShowAccessEnd(SheetSlot& slot, const kit::FrameworkElement& over, const ScreenContext& context,
                   const AccessSnapshot* now, const std::string& key, const std::string& name, const ActOnAccess& act) {
  const Page* page = PageOf(now, key);
  if (!page || page->read_id != urnet::SidecarReadContent || !page->can_manage || !page->end || !page->end->access) {
    slot.Close();
    return;
  }
  SheetParts parts{.title = Say("repo_access_end_title", InSentence(WhoText(*page->end->access)), InSentence(name))};
  parts.items.push_back(account::WordsItem("line", Loc("repo_access_end_line")));
  parts.action = {.label = Loc("repo_access_end"),
                  .run = [act, id = page->end->id] { act([id](const AccessController& c) { c.confirmEnd(id); }); },
                  .danger = true};
  slot.Show(over, context, std::move(parts), [act] { act([](const AccessController& c) { c.cancelEnd(); }); });
}

AccessSnapshot SampleAccess(const std::string& key) {
  constexpr int64_t kUntil = 1'798'300'000'000;
  AccessSnapshot sample;
  sample.read = SampleRead("content");
  Page page;
  page.key = key;
  page.read_id = urnet::SidecarReadContent;
  page.can_manage = page.can_show = page.shown = true;
  urnet::SidecarTeamProjectAccessList people;
  const auto add = [&people](const char* id, const char* person, const char* access, int64_t until, bool oneDevice) {
    Access each;
    each.key = id;
    each.person_name = person;
    each.device_name = "dana-laptop";
    each.access_id = access;
    each.until_millis = until;
    each.one_device = oneDevice;
    people.push_back(std::move(each));
  };
  add("1", "dana@northwind.example", urnet::SidecarAccessReader, kUntil, false);
  add("2", "somebody.with-a-very-long-address@design.northwind.example", urnet::SidecarAccessWriter, kUntil, true);
  add("3", "", urnet::SidecarAccessReader, 0, false);
  page.access = std::move(people);
  sample.page = std::move(page);
  return sample;
}

}  // namespace urnw::sidecar::storage
