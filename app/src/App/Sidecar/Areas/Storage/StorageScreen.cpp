// ST3 with ST2, ST4 and ST5: where the network's data lives, this device's part of
// it and its cap, and a sealed copy in a folder of the person's.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <optional>

#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/GoApps/GoCompilerRow.h"
#include "Sidecar/Areas/Storage/LeftStorage.h"
#include "Sidecar/Areas/Storage/Repositories.h"
#include "Sidecar/Areas/Storage/RepositoryAccess.h"
#include "Sidecar/Areas/Storage/RepositoryFolders.h"
#include "Sidecar/Areas/Storage/Storage.h"
#include "Sidecar/Areas/Storage/StorageBrought.h"
#include "Sidecar/Areas/Storage/StorageEnclave.h"
#include "Sidecar/Areas/Storage/StorageLines.h"
#include "Sidecar/Core/StorageBringWords.h"
#include "Sidecar/Core/RepositoryWords.h"
#include "Sidecar/Shell/Pickers.h"

namespace urnw::sidecar::storage {
namespace {

using Controller = urnet::SidecarStorageViewController;
using Snapshot = urnet::SidecarStorageSnapshot;
using CopyController = urnet::SidecarTakeoutViewController;
using CopySnapshot = urnet::SidecarTakeoutSnapshot;
using kit::hstring;

bool IsStore(const urnet::SidecarStoragePart& part) { return part.id == urnet::SidecarStoragePartStore; }

hstring CapWords(int64_t byteCount) {
  if (byteCount == urnet::SidecarStorageCapUsual) return Loc("storage_cache_default");
  return byteCount == 0 ? Loc("storage_cap_none") : Say("storage_cap_of", SizeInSentence(byteCount));
}

hstring WhereTitle(const urnet::SidecarStorageWhere& where) {
  if (where.id == urnet::SidecarStorageWhereHosted) return Loc("storage_hosted");
  if (where.id == urnet::SidecarStorageWhereIsland) return Loc("storage_on_this_device");
  if (where.id == urnet::SidecarStorageWhereIndexer) return Say("storage_on_indexer", InSentence(where.holder_name));
  if (where.id == urnet::SidecarStorageWhereCloudVm) return NameText(where.holder_name);
  return Loc("storage_on_enclave");
}

// ST2: "12 changes waiting for nas", or that nas is away. What holds them all up stands in
// nas's place where the person can do something about it.
hstring SyncLine(const urnet::SidecarStorageSync& sync) {
  const std::wstring holder = InSentence(sync.holder_name);
  if (sync.waits_id == urnet::SidecarStorageWaitsFull) {
    return SayCount("unsaved_waits_full", sync.queued_count, sync.queued_count);
  }
  if (sync.waits_id == urnet::SidecarStorageWaitsLocked) {
    return SayCount("unsaved_waits_locked", sync.queued_count, sync.queued_count);
  }
  if (sync.state_id != urnet::SidecarStorageSyncOffline) {
    return SayCount("storage_sync_waiting_for_holder", sync.queued_count, sync.queued_count, holder);
  }
  if (sync.queued_count == 0) return Say("storage_sync_offline", holder);
  return SayCount("storage_sync_offline_waiting", sync.queued_count, holder, sync.queued_count);
}

constexpr const char* kOneRepository = "repository";

// The key in RepositoryArgument, "" for another argument.
std::string OneOf(const std::string& argument) {
  const std::vector<std::string> ids = bot::IdsOf(argument);
  return ids.size() == 2 && ids[0] == kOneRepository ? ids[1] : std::string();
}

hstring WhereNote(const Snapshot& storage) {
  const auto& where = *storage.where;
  hstring machine;
  if (where.id == urnet::SidecarStorageWhereCloudVm) {
    const std::wstring holder = InSentence(where.holder_name);
    const std::wstring account = InSentence(where.account_name);
    machine = where.cloud_id == urnet::SidecarStorageCloudAws ? Say("storage_on_cloud_vm_aws", holder, account)
                                                              : Say("storage_on_cloud_vm_gcp", holder, account);
  }
  return FactsLine({machine, storage.sync ? SyncLine(*storage.sync) : hstring{}});
}

// What the place means for the person's data: who else sees what of it, and until
// when it is there.
std::vector<hstring> About(const Snapshot& storage) {
  const auto& where = *storage.where;
  const bool aws = where.cloud_id == urnet::SidecarStorageCloudAws;
  std::vector<hstring> lines;
  if (storage.joined_after_start_over) lines.push_back(Say("storage_start_joined", InSentence(where.holder_name)));
  if (where.id == urnet::SidecarStorageWhereHosted) {
    lines.push_back(Say("storage_hosted_line"));
  } else if (where.id == urnet::SidecarStorageWhereIsland) {
    lines.push_back(Loc("storage_where_devices_only"));
  } else if (where.id == urnet::SidecarStorageWhereCloudVm) {
    lines.push_back(aws ? Say("storage_cloud_vm_memory_aws") : Say("storage_cloud_vm_memory_gcp"));
  } else if (where.id == urnet::SidecarStorageWhereProviderEnclave) {
    const std::wstring provider = InSentence(where.provider_name);
    lines.push_back(Say("storage_enclave_provider", provider));
  } else if (where.id == urnet::SidecarStorageWhereCloudEnclave) {
    const std::wstring account = InSentence(where.account_name);
    lines.push_back(aws ? Say("storage_enclave_cloud_aws", account) : Say("storage_enclave_cloud_gcp", account));
  }
  const int64_t ends = where.ends_at_millis != 0 ? where.ends_at_millis : where.grace_ends_at_millis;
  if (ends != 0) lines.push_back(Say("storage_ends_on", InSentence(DayText(ends))));
  if (storage.can_pair) lines.push_back(Loc("storage_devices_own"));
  return lines;
}

// This device changes over to the network's store: until it has, its reads and saves fail
// and none is lost.
hstring MovingWords(const urnet::SidecarStorageMoving& moving) {
  if (moving.state_id == urnet::SidecarStorageMovingWaits) {
    return Say("storage_moving_waits", InSentence(moving.holder_name));
  }
  if (moving.state_id == urnet::SidecarStorageMovingWaitsUnnamed) return Loc("storage_moving_waits_unnamed");
  if (moving.state_id == urnet::SidecarStorageMovingFinishes) return Loc("storage_finishing_writes");
  return Loc("storage_moving");
}

// Why the storage on this device isn't open.
hstring NotOpenWords(const std::string& reason) {
  if (reason == urnet::SidecarStorageNotOpenUnsupported) return Loc("storage_not_open_unsupported");
  if (reason == urnet::SidecarStorageNotOpenHeld) return Loc("storage_not_open_held");
  if (reason == urnet::SidecarStorageNotOpenDiskFull) return Loc("storage_not_open_disk_full");
  if (reason == urnet::SidecarStorageNotOpenUnreachable) return Loc("storage_not_open_unreachable");
  return Loc("storage_not_open_failed");
}

hstring WaitsLine(const Snapshot& storage) {
  if (storage.export_waits_for_name.empty()) return {};
  return Say("storage_export_waits", InSentence(storage.export_waits_for_name));
}

hstring ExportLine(const Snapshot& storage) {
  const std::string state = storage.export_ ? storage.export_->state_id : std::string();
  if (state == urnet::SidecarStorageExportRunning) {
    return Say("storage_exporting", SizeInSentence(storage.export_->byte_count));
  }
  if (state == urnet::SidecarStorageExportFailed) return Loc("storage_export_stopped");
  return WaitsLine(storage);
}

hstring EffectLine(bool store, const std::string& effect) {
  if (effect == urnet::SidecarStorageCapRefuses) return Loc("storage_cap_refuses");
  if (effect == urnet::SidecarStorageCapLetsGo) return Loc("storage_cap_lets_go");
  return store ? Loc("storage_cap_store_note") : Loc("storage_cap_cache_note");
}

class StorageScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  // Repository is the page for a new one, One that of one that is there
  enum class Page { Home, Cap, Export, Repository, One };

  explicit StorageScreen(const ScreenContext& context) : ControllerScreen(context, Loc("account_storage")) {
    ShowsAfterRemoval();
    // out of the network there is no sidecar: the daemon gives the page its own
    signedOut_ = host().daemon().signedOutStorage;
    if (signedOut_) {
      OpenFromDaemon([openApi = host().ApiOpener()](const urnet::SidecarDaemon& daemon) {
        const urnet::Api api = openApi();
        return api ? daemon.openSignedOutStorageViewController(api) : Controller{};
      });
    } else {
      Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openStorageViewController(api); });
    }
    compiler_.SetHolder(&Hold<bot::GoCompilerRow::Controller, bot::GoCompilerRow::Snapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openGoCompilerViewController(api); },
        [this](const bot::GoCompilerRow::Snapshot* snapshot) { compiler_.Draw(snapshot); }));
    Hold<CopyController, CopySnapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTakeoutViewController(api); },
        [this](const CopySnapshot* copy) { ShowCopy(copy ? std::optional(*copy) : std::nullopt); });
    left_ = &HoldFromDaemon<KeptController, KeptSnapshot>(
        [](const urnet::SidecarDaemon& daemon) { return daemon.openKeptStorageViewController(); },
        [this](const KeptSnapshot* kept) { ShowLeft(kept ? std::optional(*kept) : std::nullopt); });
    enclaveHolder_ = &Hold<EnclaveController, EnclaveSnapshot>(
        OpenEnclave, [this](const EnclaveSnapshot* now) { ShowEnclave(now ? std::optional(*now) : std::nullopt); });
  }

  // How the enclave that has the storage stands, where one does.
  void ShowEnclave(std::optional<EnclaveSnapshot> enclave) {
    enclave_ = std::move(enclave);
    DrawHome();
    holderAsk_.Draw(root(), context(), enclave_ ? &*enclave_ : nullptr, enclaveHolder_);
  }

  // How the readable copy stands, for its row.
  void ShowCopy(std::optional<CopySnapshot> copy) {
    copy_ = std::move(copy);
    DrawHome();
  }

  // What an earlier sign-in, the old device or another person left here.
  void ShowLeft(std::optional<KeptSnapshot> kept) {
    kept_ = std::move(kept);
    DrawHome();
  }

  void ShowCompiler(const bot::GoCompilerRow::Snapshot& sample) { compiler_.Draw(&sample); }

  // A preview's name, sent.
  void SampleRepository(const std::string& name) { repositoryName_ = repositorySent_ = name; }
  // The page of the repository that `access` is of.
  void SampleOne(const AccessSnapshot& access) {
    sampleOne_ = true;
    access_ = access;
    one_ = access.page->key;
    Go(Page::One);
  }

  void Go(Page page) {
    page_ = page;
    if (page == Page::Cap && shown_ && shown_->part) chosen_ = shown_->part->cap_byte_count;
    DrawHome();
    ShowPage();
  }

 protected:
  void OnShell() override { DrawHome(); }
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional<Snapshot>(*snapshot) : std::nullopt;
    // the storage is gone, the person signed out, or this computer is in the network again
    if (signedOut_ && shown_ && shown_->read && shown_->read->state == urnet::SidecarReadNotAllowed) {
      signedOut_ = false;
      context().back();
      return;
    }
    if (opensExport_ && shown_ && HasContent(*shown_)) {
      opensExport_ = false;
      page_ = Page::Export;
    }
    // what the open page was of is no longer there
    if (page_ == Page::Cap && !(shown_ && shown_->part)) page_ = Page::Home;
    if (page_ == Page::Export && !(shown_ && shown_->can_export)) page_ = Page::Home;
    if (page_ == Page::Repository) {
      const auto* repositories = shown_ && shown_->repositories ? &*shown_->repositories : nullptr;
      // the one that was asked for here is made: the list has it, and says so
      const auto* answer = repositories ? AnswerHere(*repositories) : nullptr;
      if (answer && answer->refusal_id.empty()) CloseRepository();
    }
    if (page_ == Page::One && !One()) CloseOne();
    // another page led here to make one: once, when this device is known to be able to
    if (opensNew_ && shown_ && shown_->repositories && shown_->repositories->can_make) {
      opensNew_ = false;
      OpenRepository({});
      return;
    }
    // or to one repository: once, when the list has it
    if (!opensOne_.empty() && shown_ && shown_->repositories) {
      const std::string key = opensOne_;
      const auto& rows = ValuesOf(shown_->repositories->rows);
      const bool there = std::any_of(rows.begin(), rows.end(), [&key](const auto& row) { return row.key == key && !row.unfinished; });
      const auto& read = shown_->repositories->read;
      if (there || (read && read->state == urnet::SidecarReadContent)) opensOne_.clear();
      if (there) {
        cameForOne_ = true;
        OpenOne(key);
        return;
      }
    }
    DrawHome();
    ShowPage();
  }

 private:
  void AddActNotice(std::vector<kit::Item>& items) {
    if (!shown_) return;
    AddNotice(items, shown_->notice_id, shown_->notice_text,
              [this] { Act([](const Controller& c) { c.dismissNotice(); }); });
  }

  kit::Item Unread(const char* part, const hstring& words) {
    kit::Item item = MessageItem(part, words);
    auto& read = std::get<kit::Read>(item.part);
    read.view.canRetry = true;
    read.retry = [this] { Refresh(); };
    return item;
  }

  void DrawHome() {
    std::vector<kit::Item> items;
    // over the page's own read, which can fail for this very reason
    AddEnclave(items, enclave_ ? &*enclave_ : nullptr,
               EnclaveActsOf(enclaveHolder_, [this] { context().open({"ST7", kMoveToDevice}); },
                             [this](const std::string& key) { context().open({"CL10", key}); }));
    if (shown_) AddPlanEnd(items, shown_->plan_end, context());
    // on the open page, where there is one
    if (page_ == Page::Home) AddActNotice(items);
    AddOnlyDevice(items, host().shell().warning_id, [this] { context().open({account::kRecoveryCode}); },
                  [this] { context().open({"other_devices", ""}); });
    // it is tried again by itself
    if (shown_ && !shown_->not_open_id.empty()) {
      items.push_back(MessageItem("not-open", NotOpenWords(shown_->not_open_id)));
    }
    const std::wstring failed{Loc("storage_unread")};
    items.push_back(ReadItem(shown_ ? &*shown_ : nullptr, {.empty = failed, .failed = failed}));
    // what is left here is there also while the network's own storage can't be read
    if (!shown_ || !HasContent(*shown_)) {
      // a device that was signed out says so, and exports, whatever else can't be read
      if (shown_) {
        AddApart(items, *shown_);
        if (shown_->can_export) items.push_back({.key = "export-alone", .part = kit::Group{{ExportRow(*shown_)}}});
      }
      // so is the way to take out what can be read
      if (copy_ && !copy_->state_id.empty()) {
        items.push_back({.key = "takeout-alone", .part = kit::Group{{TakeoutRow()}}});
      }
      AddLeft(items);
      Show(std::move(items));
      return;
    }
    const Snapshot& storage = *shown_;
    if (storage.moving) items.push_back(MessageItem("moving", MovingWords(*storage.moving)));
    if (storage.keys_missing) {
      items.push_back({.key = "attention", .part = kit::Attention{.title = Loc("sidecar_state_keystore_lost")}});
    } else if (!storage.full_holder_name.empty()) {
      kit::Attention full{.title = Say("storage_full_on_holder", InSentence(storage.full_holder_name)),
                          .text = Loc("storage_full_body")};
      if (storage.part && IsStore(*storage.part)) {
        full.actions.push_back({.label = Loc("storage_cap_change"), .run = [this] { Go(Page::Cap); }});
      }
      items.push_back({.key = "attention", .part = std::move(full)});
    }
    if (!ValuesOf(storage.unread_part_ids).empty()) {
      items.push_back(Unread("part-unread", Loc("storage_part_unread")));
    }
    if (storage.where) {
      items.push_back({.key = "where",
                       .part = kit::Group{{{.key = "where-row",
                                            .title = WhereTitle(*storage.where),
                                            .supporting = WhereNote(storage)}}}});
      const std::vector<hstring> about = About(storage);
      for (size_t i = 0; i < about.size(); ++i) {
        items.push_back({.key = "about-" + std::to_string(i), .part = kit::Note{about[i]}});
      }
      // this device has files of its own beside it
      if (!storage.join_state_id.empty()) {
        items.push_back({.key = "join",
                         .part = kit::Group{{{.key = kStorageJoin,
                                              .title = Loc("storage_join_title"),
                                              .whole = true,
                                              .supporting = JoinLine({storage.join_state_id, storage.join_holder_kind_id,
                                                                      storage.join_holder_name}),
                                              .end = kit::End::Go(),
                                              .press = [this] { context().open({kStorageJoin, ""}); }}}}});
      }
      if (0 < storage.included_byte_count) {
        items.push_back({.key = "included",
                         .part = kit::Note{Say("storage_included", SizeInSentence(storage.hosted_byte_count),
                                               SizeInSentence(storage.included_byte_count))}});
      }
    } else if (storage.where_not_known) {
      items.push_back(MessageItem("where-not-known", Loc("storage_where_not_known")));
    } else {
      items.push_back(Unread("where-unread", Loc("storage_unread")));
    }
    AddApart(items, storage);
    // out of the network: the export, and no row to another page, which would refuse
    if (storage.apart_id == urnet::SidecarStorageApartSignedOut) {
      if (storage.can_export) items.push_back({.key = "export-alone", .part = kit::Group{{ExportRow(storage)}}});
      Show(std::move(items));
      return;
    }
    if (storage.part) {
      items.push_back({.key = "part-title", .part = kit::SectionTitle{Loc("manage_devices_this_device")}});
      items.push_back({.key = "part", .part = kit::Group{{PartRow(storage)}}});
    }
    // what is on this device alone
    if (0 < storage.conflict_count) {
      items.push_back({.key = "unsent",
                       .part = kit::Group{{{.key = kStorageConflicts,
                                            .title = SayCount("unsent_row", storage.conflict_count, storage.conflict_count),
                                            .whole = true,
                                            .end = kit::End::Go(),
                                            .press = [this] { context().open({kStorageConflicts, ""}); }}}}});
    }
    items.push_back({.key = "old-versions",
                     .part = kit::Group{{{.key = kOldVersions,
                                          .title = Loc("old_versions_title"),
                                          .supporting = Loc("old_versions_row_line"),
                                          .end = kit::End::Go(),
                                          .press = [this] { context().open({kOldVersions, ""}); }}}}});
    compiler_.AddTo(items);
    if (storage.repositories) AddRepositories(items, *storage.repositories);
    items.push_back({.key = "more", .part = kit::Group{MoreRows(storage)}});
    AddLeft(items);
    Show(std::move(items));
  }

  // ---- the git repositories ----

  RepositoryActs ActsOfRepositories(const urnet::SidecarStorageRepositories& repositories) {
    RepositoryActs acts{.copy = [this](const std::string& address) { Copy(winrt::to_hstring(address)); },
                        .making = repositories.making};
    if (repositories.can_make) acts.finish = [this](const std::string& name) { FinishRepository(name); };
    acts.open = [this](const std::string& key) { OpenOne(key); };
    acts.keepOffline = [this](const std::string& key, bool keep) {
      Act([key, keep](const Controller& c) { c.setRepositoryKeptOffline(key, keep); });
    };
    acts.offlineWaits = shown_ && shown_->act_id == urnet::SidecarStorageActOffline;
    return acts;
  }

  void AddRepositories(std::vector<kit::Item>& items, const urnet::SidecarStorageRepositories& repositories) {
    items.push_back({.key = "repositories-title", .part = kit::SectionTitle{Loc("storage_repositories")}});
    // on the open page, where there is one
    if (repositories.answer && page_ != Page::Repository) AddRepositoryAnswer(items, *repositories.answer);
    // a read of its own: the rest of the page doesn't wait for it
    items.push_back(PartReadItem("repositories", repositories.read,
                                 {.empty = std::wstring(Loc("storage_repositories_none")),
                                  .failed = std::wstring(Loc("storage_repositories_failed"))}));
    kit::Group group;
    const RepositoryActs acts = ActsOfRepositories(repositories);
    for (const auto& repository : ValuesOf(repositories.rows)) AddRepository(group, repository, acts);
    if (repositories.can_make) {
      kit::Row row{.key = "new-repository",
                   .title = Loc("storage_repository_new"),
                   .end = kit::End::Go(),
                   .press = [this] { OpenRepository({}); }};
      if (repositories.making) row.end = kit::End::Busy(Loc("storage_repository_making"));
      group.rows.push_back(std::move(row));
    }
    if (!group.rows.empty()) items.push_back({.key = "repository-rows", .part = std::move(group)});
  }

  void AddRepositoryAnswer(std::vector<kit::Item>& items, const urnet::SidecarStorageRepositoryAnswer& answer) {
    kit::Action act{.label = Loc("dismiss"), .run = [this] { DismissRepository(); }};
    if (answer.refusal_id == urnet::SidecarRepositoryRefusedUnfinished) {
      act = {.label = Loc("bot_thr_finish"), .run = [this, name = answer.name] { FinishRepository(name); }};
    }
    items.push_back(MessageItem("repository-answer", RepositoryAnswerWords(answer), std::move(act)));
  }

  // What came of the one that the open page sent.
  const urnet::SidecarStorageRepositoryAnswer* AnswerHere(const urnet::SidecarStorageRepositories& repositories) const {
    if (repositories.making || !repositories.answer || repositorySent_.empty()) return nullptr;
    return repositories.answer->name == repositorySent_ ? &*repositories.answer : nullptr;
  }

  // The page for a new one, or for one of this name that was cut short.
  void OpenRepository(const std::string& name) {
    // what came of the last one is read
    if (shown_ && shown_->repositories && shown_->repositories->answer) DismissRepository();
    CloseRepository();
    repositoryBegins_ = repositoryName_ = name;
    Go(Page::Repository);
  }

  // The finished one whose page is open, null where it is gone.
  const urnet::SidecarStorageRepository* One() const {
    if (!shown_ || !shown_->repositories) return nullptr;
    for (const auto& repository : ValuesOf(shown_->repositories->rows)) {
      if (repository.key == one_ && !repository.unfinished) return &repository;
    }
    return nullptr;
  }

  // Who has access is read once a page is open, never for the list.
  void OpenOne(const std::string& key) {
    one_ = key;
    if (!accessHolder_) {
      accessHolder_ = &Hold<AccessController, AccessSnapshot>(
          [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTeamProjectsViewController(api); },
          [this](const AccessSnapshot* now) {
            access_ = now ? std::optional(*now) : std::nullopt;
            ReadOne();
            if (page_ == Page::One) ShowPage();
          });
    }
    ReadOne();
    Go(Page::One);
  }
  void CloseOne() {
    page_ = Page::Home;
    one_.clear();
    ReadOne();
  }

  // Tells the controller which page is open, by the name that the page shows. A new one, as
  // after the sidecar was attached anew, has none open.
  void ReadOne() {
    if (sampleOne_ || !access_) return;
    const auto* one = One();
    const std::string key = one ? one->key : std::string();
    const std::string name = one ? one->name : std::string();
    const std::string open = access_->page ? access_->page->key : std::string();
    if (open == key && read_ == name) return;
    read_ = name;
    ActOnOne([key, name](const AccessController& c) { c.openPage(key, name); });
  }
  void ActOnOne(std::function<void(const AccessController&)> act) {
    if (accessHolder_) accessHolder_->Act(std::move(act));
  }

  void ShowOne(const urnet::SidecarStorageRepository& one) {
    const ActOnAccess act = [this](std::function<void(const AccessController&)> run) { ActOnOne(std::move(run)); };
    const AccessSnapshot* now = access_ ? &*access_ : nullptr;
    std::vector<kit::Item> items;
    AddActNotice(items);
    AddRepositoryAbout(items, one, ActsOfRepositories(*shown_->repositories));
    if (one.can_open_folders) items.push_back(RepositoryFoldersItem(context(), one.key, one.name));
    AddRepositoryAccess(items, now, one.key, one.name, act);
    ShowInner(std::move(items));
    inner().SetFoot({});
    ShowAccessEnd(end_, root(), context(), now, one.key, one.name, act);
  }

  // Where a Team could see it the person chooses that again: nothing holds what they chose.
  void FinishRepository(const std::string& name) {
    if (shown_ && shown_->repositories && shown_->repositories->has_team) {
      OpenRepository(name);
    } else {
      MakeRepository(name, false);
    }
  }

  void DismissRepository() {
    Act([](const Controller& c) { c.dismissRepositoryAnswer(); });
  }
  // It goes on when the page closes.
  void MakeRepository(const std::string& name, bool forTeam) {
    Act([name, forTeam](const Controller& c) { c.makeRepository(name, forTeam); });
  }

  void CloseRepository() {
    page_ = Page::Home;
    repositoryBegins_.clear();
    repositoryName_.clear();
    repositorySent_.clear();
    ++repositoryFill_;
    repositoryForTeam_ = false;
  }

  void ShowRepository(const urnet::SidecarStorageRepositories& repositories) {
    const auto* answer = AnswerHere(repositories);
    const bool making = repositories.making;
    const std::string name = RepositoryNameOf(repositoryName_);
    const auto make = [this] {
      const auto* now = shown_ && shown_->repositories ? &*shown_->repositories : nullptr;
      const std::string name = RepositoryNameOf(repositoryName_);
      if (!now || now->making || !now->can_make || name.empty()) return;
      repositorySent_ = name;
      MakeRepository(name, now->has_team && repositoryForTeam_);
    };
    std::vector<kit::Item> items;
    items.push_back({.key = "repository-name",
                     .part = kit::Field{.label = Loc("name_label"),
                                        .text = winrt::to_hstring(repositoryName_),
                                        .fill = repositoryFill_,
                                        .enabled = !making,
                                        .line = answer ? RepositoryAnswerWords(*answer) : Loc("storage_repository_name_note"),
                                        .tone = answer ? kit::Tone::Danger : kit::Tone::Neutral,
                                        .edited =
                                            [this](std::string name) {
                                              repositoryName_ = std::move(name);
                                              ShowPage();
                                            },
                                        .entered = make}});
    // the one that has the name
    if (answer && answer->repository) {
      kit::Group group;
      AddRepository(group, *answer->repository, ActsOfRepositories(repositories));
      items.push_back({.key = "repository-there", .part = std::move(group)});
    }
    if (repositories.has_team) {
      items.push_back({.key = "repository-team",
                       .part = kit::Group{{{.key = "for-team",
                                            .title = Loc("storage_repository_for_team"),
                                            .whole = true,
                                            .supporting = Loc("storage_repository_for_team_note"),
                                            .end = kit::End::Switch(repositoryForTeam_,
                                                                    [this](bool on) {
                                                                      repositoryForTeam_ = on;
                                                                      ShowPage();
                                                                    }),
                                            .enabled = !making}}}});
    }
    ShowInner(std::move(items));
    // the name of one that is begun goes on with it
    const bool finishes = !name.empty() && (name == repositoryBegins_ ||
                                            (answer && name == repositorySent_ &&
                                             answer->refusal_id == urnet::SidecarRepositoryRefusedUnfinished));
    inner().SetFoot({{.label = Loc(finishes ? "bot_thr_finish" : "create"),
                      .run = make,
                      .enabled = !name.empty() && repositories.can_make,
                      .busy = making}});
  }

  void AddLeft(std::vector<kit::Item>& items) {
    AddLeftStorage(items, kept_,
                   {.ask = [this](const KeptStorage& storage) { AskToDelete(storage); },
                    .use = [this](const std::string& id) { context().open({account::kTakeBack, id}); }});
  }

  void AskToDelete(const KeptStorage& storage) {
    Ask(LeftStorageQuestion(storage, [this, key = storage.key] {
      if (left_) left_->Act([key](const KeptController& c) { c.delete_(key); });
    }));
  }

  kit::Row PartRow(const Snapshot& storage) {
    const urnet::SidecarStoragePart& part = *storage.part;
    const bool store = IsStore(part);
    kit::Row row{.key = part.id,
                 .title = store ? Loc("storage_part_store") : Loc("storage_part_cache"),
                 .supporting = store && part.disk_byte_count != 0
                                   ? Say("storage_size_and_room", SizeInSentence(part.used_byte_count),
                                         SizeInSentence(part.disk_free_byte_count))
                                   : SizeText(part.used_byte_count),
                 .end = kit::End::Go(CapWords(part.cap_byte_count)),
                 .press = [this] { Go(Page::Cap); }};
    if (storage.act_id == urnet::SidecarStorageActCap) row.end = kit::End::Busy(Loc("storage_cap"));
    return row;
  }

  // The storage's way to a device of the person's.
  kit::Row MoveRow(const char* words, const char* argument) {
    return {.key = argument, .title = Loc(words), .end = kit::End::Go(),
            .press = [this, argument] { context().open({"ST7", argument}); }};
  }

  std::vector<kit::Row> MoreRows(const Snapshot& storage) {
    std::vector<kit::Row> rows;
    if (storage.can_move_to_hosted) {
      rows.push_back({.key = "ST7",
                      .title = Loc("storage_move_to_urnetwork"),
                      .end = kit::End::Go(),
                      .press = [this] { context().open({"ST7", kMoveForPro}); }});
    }
    if (storage.can_move_home) rows.push_back(MoveRow("storage_home_row", kMoveHome));
    if (storage.can_move_to_device) rows.push_back(MoveRow("storage_device_row", kMoveToDevice));
    if (storage.can_pair) {
      rows.push_back(
          {.key = "ST18",
           .title = Loc("storage_pair_title"),
           .end = kit::End::Go(storage.paired_count == 0 ? hstring{} : CountText(storage.paired_count)),
           .press = [this] { context().open({"ST18", ""}); }});
    }
    if (storage.can_keep_copies) {
      rows.push_back({.key = kStorageCopies,
                      .title = Loc("storage_copy_title"),
                      .supporting = storage.copy_count == 0
                                        ? Loc("storage_copy_none")
                                        : SayCount("storage_copy_count", storage.copy_count, storage.copy_count),
                      .end = kit::End::Go(),
                      .press = [this] { context().open({kStorageCopies, ""}); }});
    }
    if (storage.can_choose_indexer) {
      const std::string holder = storage.where ? storage.where->holder_name : std::string();
      rows.push_back({.key = "indexer",
                      .title = Loc("storage_indexer"),
                      .end = kit::End::Go(holder.empty() ? Loc("none") : NameText(holder)),
                      // Burner's, where an indexer is set up
                      .press = [this] { context().follow(Section::Burner, {{"B10", ""}}); }});
    }
    if (storage.can_export) rows.push_back(ExportRow(storage));
    if (storage.can_bring_back) {
      rows.push_back({.key = kStorageBringBack,
                      .title = Loc("storage_back_title"),
                      .end = kit::End::Go(),
                      .press = [this] { context().open({kStorageBringBack, ""}); }});
    }
    rows.push_back(TakeoutRow());
    return rows;
  }

  kit::Row ExportRow(const Snapshot& storage) {
    return {.key = "export",
            .title = Loc("programs_export"),
            .supporting = ExportLine(storage),
            .end = kit::End::Go(),
            .press = [this] { Go(Page::Export); }};
  }

  // Below where the data lives: why this device goes on apart, and what couldn't come.
  static void AddApart(std::vector<kit::Item>& items, const Snapshot& storage) {
    const char* key = StorageApartKey(storage.apart_id);
    if (!key) return;
    items.push_back({.key = "apart", .part = kit::Note{Loc(key)}});
    if (storage.apart_id != urnet::SidecarStorageApartSomeLeft) return;
    kit::Group group;
    for (const std::string& name : ValuesOf(storage.apart_names)) {
      group.rows.push_back(
          {.key = "apart-" + std::to_string(group.rows.size()), .title = NameText(name), .whole = true});
    }
    if (0 < storage.apart_more_count) {
      group.rows.push_back({.key = "apart-more",
                            .title = SayCount("storage_copy_take_over_missing_more", storage.apart_more_count,
                                              bot::CountIn(storage.apart_more_count)),
                            .whole = true});
    }
    if (!group.rows.empty()) items.push_back({.key = "apart-names", .part = std::move(group)});
  }

  // On every plan, also one that has ended.
  kit::Row TakeoutRow() {
    return {.key = kTakeout,
            .title = Loc("takeout_title"),
            .supporting = TakeoutLine(copy_),
            .end = kit::End::Go(),
            .press = [this] { context().open({kTakeout, ""}); }};
  }

  // The page over the first, or none, as the last snapshot has it.
  void ShowPage() {
    const auto* one = page_ == Page::One ? One() : nullptr;
    if (!one) end_.Close();
    if (page_ == Page::Home || !shown_ || (page_ == Page::One && !one)) {
      CloseInner();
    } else if (one) {
      OpenInner("repository-" + one->key, RepositoryName(*one), [this] {
        // back to the page that led here
        if (cameForOne_) {
          context().back();
          return;
        }
        CloseOne();
        Go(Page::Home);
      });
      ShowOne(*one);
    } else if (page_ == Page::Cap) {
      OpenInner(shown_->part->id, Loc("storage_cap"), [this] { Go(Page::Home); });
      ShowCap();
    } else if (page_ == Page::Repository) {
      OpenInner("new-repository", Loc("storage_repository_new"), [this] {
        const bool refused = shown_ && shown_->repositories && AnswerHere(*shown_->repositories);
        CloseRepository();
        // it was read here
        if (refused) DismissRepository();
        Go(Page::Home);
      });
      if (shown_->repositories) ShowRepository(*shown_->repositories);
    } else {
      OpenInner("export", Loc("programs_export"), [this] { Go(Page::Home); });
      ShowExport();
    }
  }

  // ST4: no cap or a size, with what follows from one below what is used.
  void ShowCap() {
    const urnet::SidecarStoragePart& part = *shown_->part;
    if (capWas_ != part.cap_byte_count) {
      // the choice is of the cap it was made over
      capWas_ = part.cap_byte_count;
      chosen_ = part.cap_byte_count;
    }
    DrawCap();
    Query<std::string>([size = chosen_](const Controller& c) { return c.getCapEffect(size); },
                       [this, size = chosen_](const std::string& effect) {
                         if (page_ != Page::Cap || size != chosen_ || !shown_ || !shown_->part) return;
                         if (effectOf_ == size && effect_ == effect) return;
                         effectOf_ = size;
                         effect_ = effect;
                         DrawCap();
                       });
  }

  void DrawCap() {
    const urnet::SidecarStoragePart& part = *shown_->part;
    const bool saving = shown_->act_id == urnet::SidecarStorageActCap;
    std::vector<kit::Item> items;
    AddActNotice(items);
    items.push_back({.key = "used", .part = kit::Note{Say("storage_used_now", SizeInSentence(part.used_byte_count))}});
    std::vector<kit::Row> rows;
    std::vector<int64_t> sizes = ValuesOf(part.cap_choices);
    // no size, but the one that the device gives it by itself
    if (part.has_usual_cap) sizes.insert(sizes.begin(), urnet::SidecarStorageCapUsual);
    for (const int64_t size : sizes) {
      rows.push_back({.key = "cap-" + std::to_string(size),
                      .title = size == urnet::SidecarStorageCapUsual ? Loc("storage_cache_default")
                               : size == 0                           ? Loc("storage_cap_none")
                                                                     : SizeText(size),
                      .end = kit::End::Choice(size == chosen_),
                      .enabled = !saving,
                      .press = [this, size] {
                        chosen_ = size;
                        ShowPage();
                      }});
    }
    items.push_back({.key = "sizes", .part = kit::Group{std::move(rows)}});
    items.push_back({.key = "effect",
                     .part = kit::Note{EffectLine(IsStore(part), effectOf_ == chosen_ ? effect_ : std::string())}});
    ShowInner(std::move(items));
    inner().SetFoot({{.label = Loc("save"),
               .run = [this, partId = part.id] {
                 Act([partId, size = chosen_](const Controller& c) { c.saveCap(partId, size); });
               },
               .enabled = chosen_ != part.cap_byte_count,
               .busy = saving}});
  }

  // ST5: a sealed copy of the store in a folder the person chose.
  void ShowExport() {
    std::vector<kit::Item> items;
    AddActNotice(items);
    items.push_back({.key = "about", .part = kit::Note{Loc("storage_export_about")}});
    const hstring waits = WaitsLine(*shown_);
    if (!waits.empty()) items.push_back({.key = "waits", .part = kit::Note{waits}});
    const std::string state = shown_->export_ ? shown_->export_->state_id : std::string();
    const bool running = state == urnet::SidecarStorageExportRunning;
    if (running) {
      items.push_back({.key = "progress",
                       .part = kit::ProgressLines{.progress = kit::ProgressOfCount(0, 0, 0),
                                                  .words = SizeText(shown_->export_->byte_count),
                                                  .activity = Loc("storage_export_copying")}});
      items.push_back({.key = "open", .part = kit::Note{Loc("storage_export_open_app")}});
    } else if (state == urnet::SidecarStorageExportDone) {
      items.push_back({.key = "progress",
                       .part = kit::ProgressLines{
                           .progress = kit::ProgressOfCount(1, 0, 1),
                           .words = Say("storage_export_done", SizeInSentence(shown_->export_->byte_count))}});
      AddLeftOut(items, shown_->export_->left_out_count);
    } else if (state == urnet::SidecarStorageExportFailed) {
      const std::string& why = shown_->export_->error_text;
      items.push_back(MessageItem("stopped", why.empty() ? Loc("storage_export_stopped") : winrt::to_hstring(why)));
    }
    ShowInner(std::move(items));
    if (running) {
      inner().SetFoot({});
    } else if (state == urnet::SidecarStorageExportFailed) {
      inner().SetFoot({{.label = Loc("templates_resume"),
                 .run = [this] { Act([](const Controller& c) { c.resumeExport(); }); }}});
    } else {
      inner().SetFoot({{.label = Loc("storage_export_choose"), .run = [this] { ChooseFolder(); }, .enabled = waits.empty()}});
    }
  }

  void ChooseFolder() {
    PickFolder([this, weak = weak_from_this()](std::string path) {
      if (!weak.lock()) return;
      Act([path = std::move(path)](const Controller& c) { c.startExport(path); });
    });
  }

  bot::GoCompilerRow compiler_{[this] { DrawHome(); }};
  // the daemon's page for a computer that is out of the network
  bool signedOut_ = false;
  std::optional<Snapshot> shown_;
  std::optional<CopySnapshot> copy_;
  std::optional<KeptSnapshot> kept_;
  ControllerHolder<KeptController, KeptSnapshot>* left_ = nullptr;
  std::optional<EnclaveSnapshot> enclave_;
  EnclaveHolder* enclaveHolder_ = nullptr;
  Page page_ = Page::Home;
  // opened for the export (kStorageExport): once, as soon as it is known whether there is one
  bool opensExport_ = route().argument == kStorageExport;
  int64_t chosen_ = 0;
  std::optional<int64_t> capWas_;
  // the new repository as it is typed, the name that it began with and the one that was
  // sent, and whether the Team sees it: not unless it is said
  std::string repositoryName_;
  std::string repositoryBegins_;
  std::string repositorySent_;
  int64_t repositoryFill_ = 0;
  bool repositoryForTeam_ = false;
  bool opensNew_ = route().argument == kNewRepository;
  // the last answer to what a size does, and the size it is of
  std::string effect_;
  std::optional<int64_t> effectOf_;
  // the repository whose page is open, who has access to it, and the name that was last told
  std::string one_;
  std::string opensOne_ = OneOf(route().argument);
  bool cameForOne_ = false;
  std::string read_;
  std::optional<AccessSnapshot> access_;
  ControllerHolder<AccessController, AccessSnapshot>* accessHolder_ = nullptr;
  bool sampleOne_ = false;
  // last, so it closes while what it draws still stands
  SheetSlot end_;
  EnclaveHolderAsk holderAsk_;
};

// ---- previews ------------------------------------------------------------------

Snapshot Sample(const char* where) {
  Snapshot storage;
  storage.read = SampleRead("content");
  storage.where = urnet::SidecarStorageWhere{};
  storage.where->id = where;
  storage.where->holder_name = "nas";
  storage.part = urnet::SidecarStoragePart{};
  storage.part->id = urnet::SidecarStoragePartStore;
  storage.part->used_byte_count = 12'400'000'000;
  storage.part->cap_byte_count = 50'000'000'000;
  storage.part->cap_choices = urnet::Int64List{0,
                                               1'000'000'000,
                                               2'000'000'000,
                                               5'000'000'000,
                                               10'000'000'000,
                                               20'000'000'000,
                                               50'000'000'000,
                                               100'000'000'000,
                                               200'000'000'000,
                                               500'000'000'000};
  storage.part->disk_byte_count = 512'000'000'000;
  storage.part->disk_free_byte_count = 201'000'000'000;
  storage.can_export = true;
  storage.can_choose_indexer = true;
  return storage;
}

Areas::Factory InnerSample(Snapshot sample, StorageScreen::Page page) {
  return [sample = std::move(sample), page](const ScreenContext& context) {
    auto screen = std::make_shared<StorageScreen>(context);
    screen->ShowSample(sample);
    screen->Go(page);
    return screen;
  };
}

// The card of a plan that ended, and the ways to a device of the person's.
void AddPlanEndSamples(Areas& areas) {
  const auto end = [&areas](const char* name, const char* state, int64_t daysLeft) {
    Snapshot ended = Sample(urnet::SidecarStorageWhereHosted);
    ended.plan_end = SamplePlanEnd(state, daysLeft);
    ended.can_move_home = ended.can_move_to_device = !ValuesOf(ended.plan_end->buttons).empty();
    areas.AddPreview(name, {.section = Section::Account, .detail = MakesSample<StorageScreen>(ended)});
  };
  end("storage-end-60", urnet::SidecarStoragePlanEndKept, 60);
  end("storage-end-3", urnet::SidecarStoragePlanEndKept, 3);
  end("storage-end-today", urnet::SidecarStoragePlanEndKept, 0);
  end("storage-end-held", urnet::SidecarStoragePlanEndHeld, 0);
  end("storage-end-moving", urnet::SidecarStoragePlanEndMoving, 0);
  end("storage-end-deleted", urnet::SidecarStoragePlanEndDeleted, 0);
  // the line over the sections
  Areas::Preview over{.section = Section::Account, .open = "account"};
  over.shell.open = true;
  over.shell.bar = urnet::SidecarShellBar{};
  over.shell.bar->kind_id = "plan_end";
  over.shell.bar->action_id = "open";
  over.shell.bar->screen_id = "storage";
  over.shell.bar->lines =
      std::vector<SaidLine>{SampleLine("storage_end_title", urnet::SidecarStorageLineToneTitle),
                            SampleLine("storage_end_kept", urnet::SidecarStorageLineToneCaution)};
  areas.AddPreview("storage-end-bar", std::move(over));
}

// The enclave that has the storage: locked, with nothing to read under it; starting; and to
// be left by a day, alone and under another line.
void AddEnclaveSamples(Areas& areas) {
  const auto add = [&areas](const char* name, const Snapshot& storage, const EnclaveSnapshot& enclave) {
    areas.AddPreview(name, {.section = Section::Account, .detail = [storage, enclave](const ScreenContext& context) {
                              auto screen = std::make_shared<StorageScreen>(context);
                              screen->ShowSample(storage);
                              screen->ShowEnclave(enclave);
                              return screen;
                            }});
  };
  Snapshot unread;
  unread.read = SampleRead("failed", "none", true);
  EnclaveSnapshot locked = SampleEnclave(urnet::SidecarStorageEnclaveLocked);
  locked.also_move_out = true;
  add("storage-enclave-locked", unread, locked);
  locked.also_move_out = locked.can_unlock = false;
  locked.needs_sign_in = true;
  locked.error_id = urnet::SidecarCloudErrorSignIn;
  add("storage-enclave-sign-in", unread, locked);
  add("storage-enclave-opening", unread, SampleEnclave(urnet::SidecarStorageEnclaveOpening));
  add("storage-enclave-ending", Sample(urnet::SidecarStorageWhereIndexer), SampleEnclave(urnet::SidecarStorageEnclaveEnding));
  add("storage-enclave-move-out", Sample(urnet::SidecarStorageWhereIndexer), SampleEnclave(urnet::SidecarStorageEnclaveMoveOut));
  add("storage-enclave-ended", unread, SampleEnclave(urnet::SidecarStorageEnclaveEnded));
}

void AddSamples(Areas& areas) {
  const auto add = [&areas](const char* name, Areas::Factory made) {
    areas.AddPreview(name, {.section = Section::Account, .detail = std::move(made)});
  };
  Snapshot island = Sample(urnet::SidecarStorageWhereIsland);
  island.can_pair = true;
  island.paired_count = 2;
  add("storage", MakesSample<StorageScreen>(island));
  Snapshot pro = island;
  pro.can_move_to_hosted = true;
  add("storage-pro", MakesSample<StorageScreen>(pro));
  AddPlanEndSamples(areas);
  AddEnclaveSamples(areas);
  Snapshot included = Sample(urnet::SidecarStorageWhereHosted);
  included.hosted_byte_count = 3'200'000'000;
  included.included_byte_count = 10'000'000'000;
  add("storage-included", MakesSample<StorageScreen>(included));
  Snapshot joined = island;
  joined.joined_after_start_over = true;
  add("storage-joined", MakesSample<StorageScreen>(joined));
  add("storage-compiler", [island](const ScreenContext& context) {
    auto screen = std::make_shared<StorageScreen>(context);
    bot::GoCompilerRow::Snapshot compiler;
    compiler.kept_byte_count = 179'000'000;
    compiler.can_remove = true;
    compiler.error_id = urnet::SidecarGoAppErrorNotAllowed;
    screen->ShowCompiler(compiler);
    screen->ShowSample(island);
    return screen;
  });
  add("storage-left", [island](const ScreenContext& context) {
    auto screen = std::make_shared<StorageScreen>(context);
    screen->ShowSample(island);
    screen->ShowLeft(SampleLeftStorage());
    return screen;
  });

  Snapshot indexer = Sample(urnet::SidecarStorageWhereIndexer);
  indexer.part->id = urnet::SidecarStoragePartCache;
  indexer.part->cap_byte_count = 0;
  indexer.sync = urnet::SidecarStorageSync{urnet::SidecarStorageSyncOffline, "nas", 12};
  indexer.full_holder_name = "nas";
  indexer.moving = urnet::SidecarStorageMoving{urnet::SidecarStorageMovingWaits, "nas"};
  indexer.can_export = false;
  indexer.read = SampleRead("content", "offline", true);
  add("storage-indexer", MakesSample<StorageScreen>(indexer));
  indexer.sync->state_id = urnet::SidecarStorageSyncWaiting;
  indexer.sync->waits_id = urnet::SidecarStorageWaitsFull;
  indexer.conflict_count = 3;
  add("storage-waits", MakesSample<StorageScreen>(indexer));

  Snapshot cloud = Sample(urnet::SidecarStorageWhereCloudVm);
  cloud.where->account_name = "side-project-4417";
  cloud.where->cloud_id = urnet::SidecarStorageCloudGoogle;
  cloud.where->grace_ends_at_millis = 1'799'000'000'000;
  cloud.full_holder_name = "nas";
  cloud.notice_id = "refused";
  cloud.unread_part_ids = urnet::StringList{"cache"};
  add("storage-cloud", MakesSample<StorageScreen>(cloud));

  Snapshot starting;
  starting.read = SampleRead("content", "offline", true);
  starting.part = island.part;
  starting.where_not_known = true;
  add("storage-starting", MakesSample<StorageScreen>(starting));
  Snapshot apart = island;
  apart.join_state_id = urnet::SidecarStorageJoinDeclined;
  apart.can_bring_back = apart.can_keep_copies = true;
  add("storage-apart", MakesSample<StorageScreen>(apart));
  Snapshot signedOut = island;
  signedOut.apart_id = urnet::SidecarStorageApartSignedOut;
  signedOut.can_export = true;
  add("storage-signed-out", MakesSample<StorageScreen>(signedOut));
  Snapshot someLeft = island;
  someLeft.apart_id = urnet::SidecarStorageApartSomeLeft;
  someLeft.apart_names = urnet::StringList{"field-notes", "reports"};
  someLeft.apart_more_count = 2;
  add("storage-some-left", MakesSample<StorageScreen>(someLeft));
  Snapshot held = starting;
  held.not_open_id = urnet::SidecarStorageNotOpenHeld;
  add("storage-not-open", MakesSample<StorageScreen>(held));
  Snapshot loading;
  loading.read = SampleRead("loading");
  add("storage-loading", MakesSample<StorageScreen>(loading));
  Snapshot failed;
  failed.read = SampleRead("failed", "none", true);
  add("storage-failed", MakesSample<StorageScreen>(failed));

  add("storage-cap", InnerSample(island, StorageScreen::Page::Cap));
  Snapshot git = included;
  git.repositories = SampleRepositories();
  add("storage-repositories", MakesSample<StorageScreen>(git));
  Snapshot making = git;
  making.repositories->making = true;
  add("storage-repositories-making", MakesSample<StorageScreen>(making));
  Snapshot empty = git;
  empty.repositories->rows.reset();
  empty.repositories->read = SampleRead("empty");
  add("storage-repositories-none", MakesSample<StorageScreen>(empty));
  add("storage-repository-new", InnerSample(git, StorageScreen::Page::Repository));
  Snapshot taken = git;
  taken.repositories->answer = urnet::SidecarStorageRepositoryAnswer{
      "website", urnet::SidecarRepositoryRefusedTaken, false, git.repositories->rows->at(0)};
  add("storage-repository-taken", [taken](const ScreenContext& context) {
    auto screen = std::make_shared<StorageScreen>(context);
    screen->SampleRepository("website");
    screen->ShowSample(taken);
    screen->Go(StorageScreen::Page::Repository);
    return screen;
  });
  const auto addOne = [&add, &git](const char* name, const AccessSnapshot& access) {
    add(name, [git, access](const ScreenContext& context) {
      auto screen = std::make_shared<StorageScreen>(context);
      screen->ShowSample(git);
      screen->SampleOne(access);
      return screen;
    });
  };
  AccessSnapshot one = SampleAccess(git.repositories->rows->front().key);
  addOne("storage-repository", one);
  one.page->end = urnet::SidecarTeamProjectEnd{};
  one.page->end->id = 1;
  one.page->end->access = one.page->access->front();
  addOne("storage-repository-end", one);
  one.page->end.reset();
  one.notice = urnet::SidecarTeamProjectNotice{};
  one.notice->act_id = urnet::SidecarTeamProjectActEnd;
  one.notice->error_id = urnet::SidecarTeamProjectErrorUnsure;
  addOne("storage-repository-unsure", one);
  one.notice.reset();
  one.page->shown = false;
  one.page->access.reset();
  addOne("storage-repository-off", one);
  one.page->can_manage = one.page->can_show = false;
  one.page->answered_on_name = "office-desktop";
  addOne("storage-repository-elsewhere", one);
  Snapshot running = island;
  running.export_ = urnet::SidecarStorageExport{};
  running.export_->state_id = urnet::SidecarStorageExportRunning;
  running.export_->byte_count = 3'100'000'000;
  add("storage-export", InnerSample(running, StorageScreen::Page::Export));
  running.export_->state_id = urnet::SidecarStorageExportFailed;
  add("storage-export-stopped", InnerSample(running, StorageScreen::Page::Export));
}

}  // namespace

std::string RepositoryArgument(const std::string& key) {
  return key.empty() ? std::string() : bot::ArgumentOf({kOneRepository, key});
}

void AddStorageHome(Areas& areas) {
  areas.AddScreen("ST3", MakesScreen<StorageScreen>());
  AddSamples(areas);
}

}  // namespace urnw::sidecar::storage
