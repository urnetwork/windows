// Privacy (T40, T41): the secrets found in runs with what was decided about each, the
// ones the person saved, and this computer's approval key. No secret is on it, only its
// masked form.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <optional>

#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Programs/ProgramParts.h"
#include "Sidecar/Areas/Settings/ApprovalKeyPart.h"
#include "Sidecar/Areas/Settings/HarnessFiles.h"
#include "Sidecar/Areas/Settings/PrivacyReading.h"
#include "Sidecar/Areas/Settings/RecordErase.h"
#include "Sidecar/Areas/Settings/RedactionReach.h"
#include "Sidecar/Areas/Settings/SecretSave.h"
#include "Sidecar/Areas/Settings/Settings.h"

namespace urnw::sidecar::settings {
namespace {

using Reading = urnet::SidecarPrivacySnapshot;
using Found = urnet::SidecarPrivacyRow;
using Snapshot = PrivacySnapshot;
using Controller = PrivacyController;
using KeyController = urnet::SidecarPresenceKeyViewController;
using KeySnapshot = urnet::SidecarPresenceKeySnapshot;
using kit::hstring;

// Rows of the page that open one of its own pages, and are no secret.
constexpr const char* kFiles = "harness-files";
constexpr const char* kFlag = "flag-";

bool Asks(const Found& found) { return found.CanKeep || found.CanRedact; }

// The code of an attestation beside its words. Where nothing was attested the words say
// it all, and a level without words is its code already.
hstring EvidenceCode(const std::string& label) {
  const bool attested = label == "A2" || label == "A1" || label == "AP";
  return attested ? NameText(label) : hstring{};
}

class PrivacyScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit PrivacyScreen(const ScreenContext& context) : ControllerScreen(context, Loc("private_title")) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api&) {
      return Controller(sidecar.openPrivacyViewController());
    });
    keyHolder_ = &Hold<KeyController, KeySnapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openPresenceKeyViewController(api); },
        [this](const KeySnapshot* snapshot) { DrawKey(snapshot); });
  }

  // Back from the page of the recovery code: the key is offered without the question once
  // there is one.
  bool FocusRow(const Route& closed) override {
    if (closed.screen == account::kRecoveryCode) ActOnKey([](const KeyController& c) { c.refresh(); });
    return ControllerScreen::FocusRow(closed);
  }

  // For a preview.
  void OpenSample(const std::string& key) { OpenRow(key); }
  void ShowKeySample(const KeySnapshot& sample) { DrawKey(&sample); }
  void ShowSaveSample(const SecretSave::Snapshot& sample) { save_.ShowSample(sample); }
  void AskSample(const HarnessFilesAsked& asked) {
    asked_ = asked;
    ShowQuestion();
  }

 protected:
  void OnLeavingSidecar() override { save_.Close(); }
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional<Snapshot>(*snapshot) : std::nullopt;
    ShowList();
    ShowPage();
    ShowQuestion();
    // the controller drops what is looked for when it stops, and the field still says it
    if (Narrows()) Narrow();
  }

 private:
  void DrawKey(const KeySnapshot* snapshot) {
    key_ = snapshot ? std::optional<KeySnapshot>(*snapshot) : std::nullopt;
    ShowList();
  }

  void ShowList() {
    std::vector<kit::Item> items;
    if (!shown_) {
      items.push_back(MessageItem("unread", Loc("sidecar_state_unavailable"),
                                  kit::Action{.label = Loc("retry"), .run = [this] { Refresh(); }}));
    } else if (shown_->now.Busy) {
      items.push_back({.key = "reading", .part = kit::Read{.skeletonRowCount = 4}});
    } else {
      AddNotices(items);
      AddSearch(items);
      AddFound(items);
      AddSaved(items);
    }
    // always there: what it erases doesn't hang on what this page finds
    items.push_back({.key = kRecordErase,
                     .part = kit::Group{{{.key = kRecordErase,
                                          .title = Loc("record_erase_title"),
                                          .end = kit::End::Go(),
                                          .press = [this] { context().open({kRecordErase, ""}); }}}}});
    if (shown_ && !shown_->now.Busy && HasHarnessFiles(shown_->now)) {
      items.push_back({.key = "harness-files", .part = kit::Group{{HarnessFilesRow(shown_->now, [this] {
                         filesFrom_.clear();
                         OpenRow(kFiles);
                       })}}});
    }
    AddApprovalKey(items, key_ ? &*key_ : nullptr, KeyActs());
    if (shown_ && !shown_->now.Busy) AddFlags(items);
    Show(std::move(items));
  }

  ApprovalKeyActs KeyActs() {
    return {.refresh = [this] { ActOnKey([](const KeyController& c) { c.refresh(); }); },
            .dismissOutcome = [this] { ActOnKey([](const KeyController& c) { c.dismissOutcome(); }); },
            .add = [this] { Ask(AskToAddApprovalKey([this] { ActOnKey([](const KeyController& c) { c.add(); }); })); },
            .addWithoutCode =
                [this] {
                  Ask(AskToAddApprovalKey([this] { ActOnKey([](const KeyController& c) { c.addWithoutRecoveryCode(); }); }));
                },
            .makeCode = [this] { context().open({account::kRecoveryCode}); },
            .remove =
                [this](const std::string& key, const hstring& device) {
                  Ask(AskToRemoveApprovalKey(
                      device, [this, key] { ActOnKey([key](const KeyController& c) { c.remove(key); }); }));
                }};
  }
  void ActOnKey(std::function<void(const KeyController&)> action) {
    if (keyHolder_) keyHolder_->Act(std::move(action));
  }

  // What is still to be done, in full: an earlier copy is never said to be gone.
  void AddNotices(std::vector<kit::Item>& items) {
    const Reading& now = shown_->now;
    const auto add = [&items](bool shown, const char* part, const hstring& text) {
      if (shown) items.push_back({.key = part, .part = kit::Note{text}});
    };
    add(LeavesCommits(now.NoteId), "commits", Loc("private_commits"));
    add(now.DeviceOnly, "local", Loc("private_local"));
    size_t at = 0;
    for (const hstring& line : ReachLines(now)) {
      add(true, "reach", line);
      items.back().key += "-" + std::to_string(at++);
    }
    add(now.RewritePending, "copies-pending", Loc("private_copies"));
    add(now.RescanPending, "rescan", Loc("private_rescan"));
    add(now.TeamDeliveryPending, "team", Loc("private_team_pending"));
    // the Team is said to have been told only once every notice went out
    if (!now.TeamDeliveryPending && 0 < now.TeamNoticeCount) {
      add(true, "team-told", SayCount("private_team_told", now.TeamNoticeCount, bot::CountIn(now.TeamNoticeCount)));
    }
    if (0 < now.TeamFlagCount) {
      add(true, "team-flagged", SayCount("private_team_flagged", now.TeamFlagCount, bot::CountIn(now.TeamFlagCount)));
    }
  }

  bool Narrows() const { return !query_.empty() || !section_.empty(); }
  void Narrow() {
    Act([query = query_, section = section_](const Controller& c) {
      c.setSearch(query);
      c.setSection(section);
    });
  }

  // Over a long list, and for as long as something narrows it.
  void AddSearch(std::vector<kit::Item>& items) {
    if (!shown_->now.Split && !Narrows()) return;
    items.push_back({.key = "search",
                     .part = kit::Search{.name = Loc("burner_search_title"),
                                         .query = winrt::to_hstring(query_),
                                         .changed = [this](std::string query) {
                                           query_ = std::move(query);
                                           Narrow();
                                         }}});
  }

  // What was found, by where its decision stands: how many there are, whatever is looked for.
  void AddSections(std::vector<kit::Item>& items) {
    const Reading& now = shown_->now;
    if (!now.Split && section_.empty()) return;
    std::vector<kit::Filter> filters;
    const auto add = [this, &filters](const char* id, const char* words, int64_t count) {
      const bool on = section_ == id;
      if (0 < count || on) filters.push_back({id, Loc(words) + L" " + CountText(count), on});
    };
    add(urnet::SidecarPrivacySectionQuestions, "programs_group_needs_you", now.Questions);
    add(urnet::SidecarPrivacySectionDecided, "private_redacted", now.DecidedCount);
    add(urnet::SidecarPrivacySectionKept, "private_kept", now.KeptCount);
    if (filters.size() < 2 && section_.empty()) return;
    items.push_back({.key = "sections",
                     .part = kit::Filters{.filters = std::move(filters),
                                          .toggled = [this](const std::string& key, bool on) {
                                            // the one that is on goes off: all
                                            section_ = on ? key : std::string();
                                            Narrow();
                                          }}});
  }

  // A part that couldn't be read leaves the other.
  void AddFound(std::vector<kit::Item>& items) {
    const Reading& now = shown_->now;
    items.push_back({.key = "found-title", .part = kit::SectionTitle{Loc("private_redacted")}});
    const auto& found = ValuesOf(now.Entries);
    if (now.ListUnavailable) {
      items.push_back(MessageItem("found-none", Loc("sidecar_state_unavailable")));
      return;
    }
    AddSections(items);
    if (found.empty()) {
      const bool any = 0 < now.Questions + now.DecidedCount + now.KeptCount;
      items.push_back(MessageItem("found-none", any ? Loc("private_no_matches") : Loc("private_none")));
      return;
    }
    std::vector<kit::Row> rows;
    for (const Found& row : found) {
      rows.push_back({.key = row.Key,
                      .title = FactsLine({FoundName(row), NameText(row.Tail)}),
                      // by its last letters one is told from another
                      .whole = true,
                      .supporting = FactsLine({NameText(row.Place), NameText(row.Run), AgoText(row.FirstSeenMs)}),
                      .end = Asks(row) ? kit::End::Chip(Loc("other_device_review"), kit::Tone::Caution)
                                       : kit::End::Go(row.Kept ? Loc("private_kept") : hstring{}),
                      .press = [this, key = row.Key] { OpenRow(key); }});
    }
    items.push_back({.key = "found", .part = kit::Group{std::move(rows)}});
  }

  void AddSaved(std::vector<kit::Item>& items) {
    items.push_back({.key = "saved-title", .part = kit::SectionTitle{Loc("private_saved")}});
    const auto& saved = ValuesOf(shown_->now.Saved);
    if (shown_->now.SavedUnavailable || saved.empty()) {
      const char* none = 0 < shown_->now.SavedCount ? "private_no_matches" : "private_saved_none";
      items.push_back(
          MessageItem("saved-none", Loc(shown_->now.SavedUnavailable ? "sidecar_state_unavailable" : none)));
      AddSave(items);
      return;
    }
    std::vector<kit::Row> rows;
    for (const Found& row : saved) {
      rows.push_back({.key = row.Key,
                      .title = NameText(row.Label),
                      .supporting = NameText(row.Destination),
                      .end = kit::End::Go(),
                      .press = [this, key = row.Key] { OpenRow(key); }});
    }
    items.push_back({.key = "saved", .part = kit::Group{std::move(rows)}});
    AddSave(items);
  }
  void AddSave(std::vector<kit::Item>& items) {
    items.push_back(
        {.key = "save-secret",
         .part = kit::Actions{{{.label = Loc("private_save_title"), .run = [this] { save_.Open(); }, .plain = true}}}});
  }

  // The entries of the Team's record that hold a value which somebody redacted, and that this
  // person wrote or can erase.
  void AddFlags(std::vector<kit::Item>& items) {
    const auto& flags = ValuesOf(shown_->now.TeamFlags);
    if (flags.empty()) return;
    kit::Group rows;
    for (const auto& flag : flags) {
      rows.rows.push_back({.key = kFlag + flag.EntryId,
                           .title = Say("private_flag_entry", InSentence(flag.EntryId)),
                           .whole = true,
                           .supporting = FieldsOf(flag),
                           .end = kit::End::Go(),
                           .press = [this, key = kFlag + flag.EntryId] { OpenRow(key); }});
    }
    items.push_back({.key = "flags-title", .part = kit::SectionTitle{Loc("private_flags_title")}});
    items.push_back({.key = "flags", .part = std::move(rows)});
    if (const int64_t more = shown_->now.TeamFlagMoreCount; 0 < more) {
      items.push_back({.key = "flags-more", .part = kit::Note{SayCount("private_flags_more", more, bot::CountIn(more))}});
    }
  }
  static hstring FieldsOf(const urnet::SidecarPrivacyTeamFlag& flag) {
    std::vector<hstring> fields;
    for (const std::string& field : ValuesOf(flag.Fields)) fields.push_back(NameText(field));
    return fields.empty() ? hstring{} : Say("private_flag_fields", InSentence(bot::ListedText(fields)));
  }

  void OpenRow(const std::string& key) {
    open_ = key;
    ShowPage();
  }

  void ShowPage() {
    if (shown_ && open_ == kFiles && ShowFiles()) return;
    if (shown_ && !shown_->now.Busy && !open_.empty()) {
      const auto at = [this](const std::vector<Found>& rows) {
        return std::find_if(rows.begin(), rows.end(), [this](const Found& row) { return row.Key == open_; });
      };
      const auto& found = ValuesOf(shown_->now.Entries);
      if (const auto one = at(found); one != found.end()) return ShowOne(*one);
      const auto& saved = ValuesOf(shown_->now.Saved);
      if (const auto one = at(saved); one != saved.end()) return ShowSecret(*one);
      for (const auto& flag : ValuesOf(shown_->now.TeamFlags)) {
        if (kFlag + flag.EntryId == open_) return ShowFlag(flag);
      }
    }
    // while a decision is made the page reads again, and comes back to the same row
    if (!shown_ || !shown_->now.Busy) open_.clear();
    CloseInner();
  }

  void OpenOver(const hstring& title) {
    OpenInner(open_, title, [this] {
      open_.clear();
      ShowPage();
    });
  }

  // The files that harnesses keep. False once there is nothing to say of them, which takes
  // the page with it. While they are looked through the page stays.
  bool ShowFiles() {
    const bool busy = shown_->now.Busy || shown_->version == searched_;
    if (!busy && !HasHarnessFiles(shown_->now)) {
      open_ = std::exchange(filesFrom_, {});
      return false;
    }
    OpenInner(open_, Loc("private_files_title"), [this] {
      open_ = std::exchange(filesFrom_, {});
      ShowPage();
    });
    ShowInner(HarnessFilesItems(*shown_, busy,
                                {.search = [this] { Search(-1); },
                                 .ask =
                                     [this](const HarnessFilesAsked& asked) {
                                       asked_ = asked;
                                       ShowQuestion();
                                     }}));
    inner().SetFoot({});
    inner().SetMenu({});
    return true;
  }

  // `index`: the redacted value's own, or below 0 to go on.
  void Search(int64_t index) {
    searched_ = shown_->version;
    Act([version = shown_->version, index](const Controller& c) { c.searchStores(version, index); });
    ShowPage();
  }

  void ShowQuestion() {
    if (!shown_ || !StillAsks(*shown_, shown_->version == searched_, asked_)) asked_.reset();
    std::optional<SheetParts> sheet;
    if (asked_) {
      sheet = HarnessFilesQuestion(*shown_, *asked_, [this, asked = *asked_] {
        // once, and of the reading that was asked about
        if (!shown_ || !StillAsks(*shown_, false, asked_)) return;
        asked_.reset();
        question_.Close();
        Act([asked](const Controller& c) { c.redactStore(asked.version, asked.index, asked.all); });
      });
    }
    if (!sheet) {
      asked_.reset();
      question_.Close();
      return;
    }
    question_.Show(root(), context(), *std::move(sheet), [this] { asked_.reset(); });
  }

  // Erasing it has a page of its own, which says first what goes.
  void ShowFlag(const urnet::SidecarPrivacyTeamFlag& flag) {
    OpenOver(Loc("private_flags_title"));
    std::vector<kit::Item> items;
    items.push_back({.key = "entry", .part = kit::Words{NameText(flag.EntryId), kit::WordsUse::Code}});
    if (const hstring fields = FieldsOf(flag); !fields.empty()) items.push_back({.key = "fields", .part = kit::Note{fields}});
    if (flag.CanErase) {
      items.push_back({.key = "erase",
                       .part = kit::Actions{{{.label = Loc("record_erase_menu"),
                                              .run = [this, argument = EraseEntryArgument(flag.LogId, flag.EntryId)] {
                                                context().open({kRecordErase, argument});
                                              },
                                              .danger = true}}}});
    } else {
      items.push_back({.key = "others", .part = kit::Words{Loc("private_flag_others")}});
    }
    ShowInner(std::move(items));
    inner().SetFoot({});
    inner().SetMenu({});
  }

  // One that was found: where, who may have a copy, and the decision.
  void ShowOne(const Found& found) {
    OpenOver(FoundName(found));
    std::vector<kit::Item> items;
    if (found.Recommended) {
      items.push_back(
          {.key = "recommended", .part = kit::Note{Loc("private_recommended") + L": " + Loc("private_redact")}});
    }
    if (LeavesCommits(found.NoteId)) items.push_back({.key = "commits", .part = kit::Note{Loc("private_commits")}});
    kit::Facts facts;
    const auto add = [&facts](const hstring& label, const hstring& value) {
      if (!value.empty()) facts.facts.push_back({label, value});
    };
    add(Loc("private_ends_with"), NameText(found.Tail));
    add(Loc("private_context"), NameText(found.MaskedContext));
    add(Loc("private_found_in"), NameText(found.Place));
    add(Loc("bot_wait_holds_run"), NameText(found.Run));
    add(Loc("private_found_at"), AgoText(found.FirstSeenMs));
    if (!Asks(found)) {
      add(Loc("private_decision"), FactsLine({found.Kept ? Loc("private_kept") : Loc("private_redacted"),
                                              NameText(found.DecidedBy), AgoText(found.DecidedMs)}));
    }
    items.push_back({.key = "facts", .part = std::move(facts)});

    const auto& copies = ValuesOf(found.Caveats);
    std::vector<kit::Row> rows;
    for (size_t i = 0; i < copies.size(); ++i) {
      rows.push_back({.key = "copy-" + std::to_string(i),
                      .title = FactsLine({NameText(copies[i].Provider), NameText(copies[i].Model)}),
                      .supporting = FactsLine({EvidenceWords(copies[i].Label, true), EvidenceCode(copies[i].Label),
                                               AgoText(copies[i].AtMs)})});
    }
    if (!rows.empty()) {
      items.push_back({.key = "copies-title", .part = kit::SectionTitle{Loc("private_recipients")}});
      items.push_back({.key = "copies", .part = kit::Group{std::move(rows)}});
    }
    if (std::any_of(copies.begin(), copies.end(),
                    [](const urnet::SidecarPrivacyCaveat& copy) { return copy.Rotate || copy.Possible; })) {
      items.push_back({.key = "rotate", .part = kit::Note{Loc("private_sent")}});
    }
    if (found.CanSearchStores) {
      items.push_back({.key = "look", .part = kit::Actions{{{.label = Loc("private_files_look"),
                                                             .run = [this, key = found.Key, index = found.Index] {
                                                               filesFrom_ = key;
                                                               open_ = kFiles;
                                                               Search(index);
                                                             }}}}});
    }
    ShowInner(std::move(items));

    // the version goes with it, so a decision is of the reading the person saw, and the row's
    // own index: its place here is another one while something narrows the list
    const auto decide = [this, version = shown_->version, index = found.Index](bool keep, bool all) {
      return [this, version, index, keep, all] {
        Act([version, index, keep, all](const Controller& c) { c.decide(version, index, keep, all); });
      };
    };
    std::vector<kit::Action> foot;
    if (found.CanRedact) foot.push_back({.label = Loc("private_redact"), .run = decide(false, false)});
    if (found.CanKeep) foot.push_back({.label = Loc("private_keep"), .run = decide(true, false)});
    inner().SetFoot(std::move(foot));
    std::vector<kit::Action> menu;
    if (found.CanRedactAll) menu.push_back({.label = Loc("private_redact_all"), .run = decide(false, true)});
    inner().SetMenu(std::move(menu));
  }

  // One the person saved: where it is used, and erasing it.
  void ShowSecret(const Found& secret) {
    OpenOver(NameText(secret.Label));
    std::vector<kit::Item> items;
    items.push_back({.key = "facts", .part = kit::Facts{{{Loc("bridge_destination"), NameText(secret.Destination)}}}});
    items.push_back(
        {.key = "times",
         .part = kit::Note{FactsLine(
             {secret.FirstSeenMs != 0 ? Say("private_saved_at", InSentence(AgoText(secret.FirstSeenMs))) : hstring{},
              secret.LastUsedMs != 0 ? Say("private_used_at", InSentence(AgoText(secret.LastUsedMs))) : hstring{}})}});
    if (secret.CanErase) {
      const hstring name = NameText(secret.Label) + L"\n" + NameText(secret.Destination);
      items.push_back({.key = "erase",
                       .part = kit::Actions{{{.label = Loc("private_erase"),
                                              .run = [this, name, index = secret.Index, version = shown_->version] {
                                                AskErase(name, version, index);
                                              },
                                              .danger = true}}}});
    }
    ShowInner(std::move(items));
  }

  void AskErase(const hstring& name, int64_t version, int64_t index) {
    Ask({.title = Loc("private_erase_check"),
         .text = name,
         .action = {.label = Loc("private_erase"),
                    .run = [this, version, index] {
                      Act([version, index](const Controller& c) { c.erase(version, index); });
                    },
                    .danger = true}});
  }

  std::optional<Snapshot> shown_;
  std::optional<KeySnapshot> key_;
  ControllerHolder<KeyController, KeySnapshot>* keyHolder_ = nullptr;
  // the open one's key
  std::string open_;
  // the row that the harnesses' files were opened from, "" for the list
  std::string filesFrom_;
  // the reading that they were looked for on: the answer has another version
  int64_t searched_ = -1;
  std::optional<HarnessFilesAsked> asked_;
  SheetSlot question_;
  SecretSave save_{root(),
                   context(),
                   {.secret = [this](bool shows) { ShowsSecret(shows); },
                    .saved = [this] { Refresh(); },
                    .services = [this] { context().open({"connected_services", ""}); }}};
  // what is looked for, and a urnet::SidecarPrivacySection* for the found ones alone
  std::string query_;
  std::string section_;
};

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.version = snapshot.now.Version = 1;
  urnet::SidecarPrivacyRowList found;
  for (int i = 0; i < 4; ++i) {
    Found row;
    row.Key = "f" + std::to_string(i);
    row.Index = i;
    row.KindClass = i == 1 ? "rule" : "vendor";
    row.Kind = "GitHub token";
    row.Tail = "x7Qa";
    row.MaskedContext = "export GITHUB_TOKEN=\u2022\u2022\u2022\u2022";
    row.Place = "Terminal";
    row.Run = "fix-login";
    row.FirstSeenMs = 1'766'000'000'000;
    row.CanKeep = row.CanRedact = i < 2;
    row.CanRedactAll = i == 0;
    row.Recommended = i == 0;
    row.Kept = i == 2;
    row.DecidedBy = "sam-phone";
    row.DecidedMs = 1'766'000'100'000;
    if (i == 0) {
      // one that can read it, one in a TEE, and a level this build doesn't know
      urnet::SidecarPrivacyCaveatList sent;
      for (const char* label : {"none", "A2", "A7"}) {
        urnet::SidecarPrivacyCaveat copy;
        copy.Provider = "SayGM";
        copy.Model = "Qwen3.8 27B";
        copy.Label = label;
        copy.AtMs = 1'766'000'000'000;
        copy.Rotate = copy.Label == "none";
        sent.push_back(copy);
      }
      row.Caveats = std::move(sent);
    }
    found.push_back(row);
  }
  snapshot.now.Entries = std::move(found);
  Found saved;
  saved.Key = std::string("s0");
  saved.Label = "Registry password";
  saved.Destination = "registry.example.com";
  saved.FirstSeenMs = 1'766'000'000'000;
  saved.CanErase = true;
  snapshot.now.Saved = urnet::SidecarPrivacyRowList{saved};
  snapshot.now.RewritePending = true;
  return snapshot;
}

// Two places, the second one's address to be read twice, and a name that is taken.
SecretSave::Snapshot SampleSave() {
  SecretSave::Snapshot now;
  now.version = 1;
  now.read = SampleRead("content");
  urnet::SidecarSecretPlace first;
  first.key = "0";
  first.label = "acme on the registry";
  first.address = "https://registry.example.com";
  first.chosen = true;
  urnet::SidecarSecretPlace second;
  second.key = "1";
  second.label = "test server with a long name in the office";
  second.address = "http://registry.example:8080";
  second.address_flag = urnet::SidecarHumanInputAddressPlainHttp;
  now.places = urnet::SidecarSecretPlaceList{first, second};
  now.name = "Registry password";
  now.name_character_count = 64;
  return now;
}

void AddSaveSamples(Areas& areas) {
  const auto add = [&areas](const char* name, const SecretSave::Snapshot& sample) {
    areas.AddPreview(name, {.section = Section::Account, .detail = [sample](const ScreenContext& context) {
                              auto screen = std::make_shared<PrivacyScreen>(context);
                              screen->ShowSample(Sample());
                              screen->ShowSaveSample(sample);
                              return screen;
                            }});
  };
  SecretSave::Snapshot now = SampleSave();
  now.can_save = true;
  add("privacy-save", now);
  now.error_id = urnet::SidecarSecretSaveErrorUnsure;
  add("privacy-save-unsure", now);
  now.error_id.clear();
  now.can_save = false;
  now.name_error_id = urnet::SidecarSecretSaveNameTaken;
  add("privacy-save-taken", now);
  now.name_error_id.clear();
  now.saving = true;
  add("privacy-save-saving", now);
  SecretSave::Snapshot none;
  none.version = 1;
  none.read = SampleRead("empty");
  add("privacy-save-no-place", none);
}

}  // namespace

void AddPrivacy(Areas& areas) {
  areas.AddScreen("privacy", MakesScreen<PrivacyScreen>());
  const auto add = [&areas](const char* name, const Snapshot& sample, const std::string& open) {
    areas.AddPreview(name, {.section = Section::Account, .detail = [sample, open](const ScreenContext& context) {
                              auto screen = std::make_shared<PrivacyScreen>(context);
                              screen->ShowSample(sample);
                              if (!open.empty()) screen->OpenSample(open);
                              return screen;
                            }});
  };
  add("privacy", Sample(), "");
  add("privacy-found", Sample(), "f0");
  add("privacy-saved", Sample(), "s0");
  AddSaveSamples(areas);
  Snapshot none;
  none.version = none.now.Version = 1;
  none.now.SavedUnavailable = true;
  add("privacy-none", none, "");
  Snapshot many = Sample();
  many.now.Split = true;
  many.now.Questions = 2;
  many.now.DecidedCount = 37;
  many.now.KeptCount = 5;
  many.now.SavedCount = 1;
  add("privacy-long", many, "");
  // nothing of either list has what was looked for
  many.now.Entries.reset();
  many.now.Saved.reset();
  add("privacy-no-matches", many, "");
  // what a redaction left in the harnesses' own files, and in the Team's record
  Snapshot files = Sample();
  SampleHarnessFiles(files.now);
  files.now.Entries->at(3).StoresShown = files.now.Entries->at(3).CanSearchStores = true;
  files.now.Unreached = "unreached";
  files.now.ExportCount = 2;
  files.now.NeverLeft = true;
  files.now.TeamNoticeCount = 3;
  files.now.TeamFlagCount = 4;
  urnet::SidecarPrivacyTeamFlag mine;
  mine.EntryId = "0193f0a2-7c41-7d0e-9a51-2f6b8c1d3e4f";
  mine.Fields = urnet::StringList{"title", "body"};
  mine.CanErase = true;
  mine.LogId = "0193f0a2-0000-7000-8000-000000000001";
  urnet::SidecarPrivacyTeamFlag theirs = mine;
  theirs.EntryId = "0193f0a2-7c41-7d0e-9a51-2f6b8c1d3e50";
  theirs.CanErase = false;
  files.now.TeamFlags = urnet::SidecarPrivacyTeamFlagList{mine, theirs};
  files.now.TeamFlagMoreCount = 2;
  add("privacy-harness-files", files, kFiles);
  add("privacy-redacted", files, "f3");
  add("privacy-flag", files, kFlag + mine.EntryId);
  add("privacy-flag-others", files, kFlag + theirs.EntryId);
  Snapshot looking = Sample();
  looking.now.Busy = true;
  add("privacy-harness-files-looking", looking, kFiles);
  for (const bool all : {false, true}) {
    areas.AddPreview(all ? "privacy-harness-files-ask-all" : "privacy-harness-files-ask",
                     {.section = Section::Account, .detail = [files, all](const ScreenContext& context) {
                        auto screen = std::make_shared<PrivacyScreen>(context);
                        screen->ShowSample(files);
                        screen->OpenSample(kFiles);
                        screen->AskSample({files.version, 0, all});
                        return screen;
                      }});
  }
  const auto addKey = [&areas, none](const char* name, const KeySnapshot& key) {
    areas.AddPreview(name, {.section = Section::Account, .detail = [none, key](const ScreenContext& context) {
                              auto screen = std::make_shared<PrivacyScreen>(context);
                              screen->ShowSample(none);
                              screen->ShowKeySample(key);
                              return screen;
                            }});
  };
  KeySnapshot key;
  key.version = 1;
  key.state_id = urnet::SidecarPresenceKeyNone;
  key.can_add = true;
  addKey("privacy-key-none", key);
  key.asks_recovery_code = true;
  addKey("privacy-key-code-first", key);
  key.asks_recovery_code = false;
  key.can_add = false;
  key.changing_id = urnet::SidecarPresenceActAddKey;
  addKey("privacy-key-adding", key);
  key.changing_id.clear();
  key.state_id = urnet::SidecarPresenceKeyNoPasscode;
  addKey("privacy-key-no-hello", key);
  key.state_id = urnet::SidecarPresenceKeyLost;
  addKey("privacy-key-lost", key);
  key.state_id = urnet::SidecarPresenceKeyOk;
  key.can_remove = true;
  key.expires_at_millis = 1'797'000'000'000;
  key.outcome_id = urnet::SidecarPresenceKeyOutcomeNotConfirmed;
  key.outcome_presence_id = urnet::SidecarPresenceKeyRefused;
  urnet::SidecarPresenceKeyRow phone;
  phone.key = "a1";
  phone.device_name = "sam-phone";
  phone.expires_at_millis = 1'790'000'000'000;
  key.others = urnet::SidecarPresenceKeyRowList{phone};
  addKey("privacy-key", key);
}

}  // namespace urnw::sidecar::settings
