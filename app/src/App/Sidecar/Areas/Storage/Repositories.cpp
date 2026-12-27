// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Storage/Repositories.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Core/LeftToRight.h"
#include "Sidecar/Core/RepositoryWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::storage {

using kit::hstring;
using pages::Loc;
using Repository = urnet::SidecarStorageRepository;

hstring RepositoryName(const Repository& repository) {
  return NameText(repository.name.empty() ? repository.key : repository.name);
}

namespace {

hstring RepositoryFacts(const Repository& repository) {
  if (repository.unfinished) {
    // on another device it may still be at it: nobody says that it failed there
    return repository.device_name.empty()
               ? Loc("storage_repository_unfinished")
               : Say("storage_repository_unfinished_device", InSentence(repository.device_name));
  }
  const char* access = RepositoryAccessKey(repository.access_id);
  return FactsLine({access ? Loc(access) : hstring{},
                    repository.for_team ? Loc("storage_repository_shown") : hstring{}});
}

kit::Row AddressRow(const Repository& repository, const std::function<void(const std::string& address)>& copy) {
  return {.key = "address-" + repository.key,
          .title = hstring{LeftToRightText(std::wstring_view(winrt::to_hstring(repository.address)))},
          .code = true,
          .whole = true,
          .spoken = FactsLine({Say("storage_repository_address", InSentence(RepositoryName(repository))),
                               NameText(repository.address)}),
          .end = kit::End::Act({.label = Loc("copy"),
                                .run = [copy, address = repository.address] { copy(address); }})};
}

}  // namespace

void AddRepository(kit::Group& group, const Repository& repository, const RepositoryActs& acts) {
  kit::Row row{.key = "repository-" + repository.key, .title = RepositoryName(repository), .supporting = RepositoryFacts(repository)};
  if (repository.unfinished && repository.device_name.empty() && !repository.name.empty() && acts.finish) {
    row.end = kit::End::Act({.label = Loc("bot_thr_finish"),
                             .run = [finish = acts.finish, name = repository.name] { finish(name); },
                             .enabled = !acts.making,
                             .busy = acts.making});
  } else if (!repository.unfinished && acts.open) {
    row.end = kit::End::Go();
    row.press = [open = acts.open, key = repository.key] { open(key); };
  }
  group.rows.push_back(std::move(row));
  // there is nothing to clone before it is finished
  if (!repository.unfinished && !repository.address.empty()) group.rows.push_back(AddressRow(repository, acts.copy));
}

void AddRepositoryAbout(std::vector<kit::Item>& items, const Repository& repository, const RepositoryActs& acts) {
  // whether the Team sees it is the page's own part
  if (const char* access = RepositoryAccessKey(repository.access_id)) {
    items.push_back({.key = "about", .part = kit::Note{Loc(access)}});
  }
  if (!repository.address.empty()) {
    items.push_back({.key = "address", .part = kit::Group{{AddressRow(repository, acts.copy)}}});
  }
  if (repository.can_keep_offline && acts.keepOffline) {
    const hstring label = Loc("storage_keep_offline");
    kit::Row row{.key = "offline", .title = label};
    row.end = acts.offlineWaits
                  ? kit::End::Busy(label)
                  : kit::End::Switch(repository.keeps_offline, [keep = acts.keepOffline, key = repository.key](bool on) {
                      keep(key, on);
                    });
    items.push_back({.key = "offline", .part = kit::Group{{std::move(row)}}});
    items.push_back({.key = "offline-note", .part = kit::Note{Loc("storage_keep_offline_note")}});
  }
}

hstring RepositoryAnswerWords(const urnet::SidecarStorageRepositoryAnswer& answer) {
  const char* refused = RepositoryRefusalKey(answer.refusal_id);
  return refused ? Loc(refused) : Say("storage_repository_made", InSentence(answer.name));
}

urnet::SidecarStorageRepositories SampleRepositories() {
  urnet::SidecarStorageRepositories sample;
  sample.read = SampleRead("content");
  sample.can_make = sample.has_team = true;
  Repository own;
  own.key = "1";
  own.name = "website";
  own.address = "ur://sam-home/id:019b2f4e-6c1a-7d30-8a51-3f0c9e27b614";
  own.folder_name = "website";
  own.own = own.for_team = true;
  own.access_id = urnet::SidecarStorageRepositoryWrites;
  own.can_keep_offline = own.keeps_offline = own.can_open_folders = true;
  Repository unfinished;
  unfinished.key = "2";
  unfinished.name = "notes";
  unfinished.own = unfinished.unfinished = true;
  Repository elsewhere = unfinished;
  elsewhere.key = "3";
  elsewhere.name = "a-repository-with-quite-a-long-name-of-its-own";
  elsewhere.device_name = "sam-laptop";
  Repository closed;
  closed.key = "b7c1e95a02d44f3e";
  closed.access_id = urnet::SidecarStorageRepositoryClosed;
  sample.rows = urnet::SidecarStorageRepositoryList{own, unfinished, elsewhere, closed};
  return sample;
}

}  // namespace urnw::sidecar::storage
