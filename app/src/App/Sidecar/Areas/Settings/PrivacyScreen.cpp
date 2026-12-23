// Privacy (T40, T41): the secrets found in runs with what was decided about each, and
// the ones the person saved. No secret is on it, only its masked form.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <optional>

#include "Sidecar/Areas/Settings/Settings.h"

namespace urnw::sidecar::settings {
namespace {

using Reading = urnet::SidecarPrivacySnapshot;
using Found = urnet::SidecarPrivacyRow;
using kit::hstring;

// The controller gives its whole list at once and has no "since": this gives it the
// shape ControllerHolder reads. A reading's version stands for all of it.
struct Snapshot {
  int64_t version = 0;
  Reading now;
};

class Controller {
 public:
  explicit Controller(urnet::SidecarPrivacyViewController controller) : controller_(std::move(controller)) {}
  explicit operator bool() const { return static_cast<bool>(controller_); }
  auto addListener(std::function<void()> heard) const { return controller_.addListener(std::move(heard)); }
  std::optional<Snapshot> getSnapshotSince(int64_t version) const {
    std::optional<Reading> now = controller_.getSnapshot();
    if (!now || now->Version <= version) return std::nullopt;
    const int64_t read = now->Version;
    return Snapshot{read, *std::move(now)};
  }
  void start() const { controller_.start(); }
  void stop() const { controller_.stop(); }
  void close() const { controller_.close(); }
  void refresh() const { controller_.refresh(); }
  void decide(int64_t version, int64_t index, bool keep, bool all) const {
    controller_.decide(version, index, keep, all);
  }
  void erase(int64_t version, int64_t index) const { controller_.erase(version, index); }

 private:
  urnet::SidecarPrivacyViewController controller_;
};

// A provider's format has a name; any other rule is this app's own.
hstring FoundName(const Found& found) {
  return found.KindClass == "vendor" && !found.Kind.empty() ? winrt::to_hstring(found.Kind) : Loc("private_secret");
}

bool Asks(const Found& found) { return found.CanKeep || found.CanRedact; }

class PrivacyScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit PrivacyScreen(const ScreenContext& context) : ControllerScreen(context, Loc("private_title")) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api&) {
      return Controller(sidecar.openPrivacyViewController());
    });
  }

  // For a preview.
  void OpenSample(const std::string& key) { OpenRow(key); }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional<Snapshot>(*snapshot) : std::nullopt;
    std::vector<kit::Item> items;
    if (!shown_) {
      items.push_back(MessageItem("unread", Loc("sidecar_state_unavailable"),
                                  kit::Action{.label = Loc("retry"), .run = [this] { Refresh(); }}));
    } else if (shown_->now.Busy) {
      items.push_back({.key = "reading", .part = kit::Read{.skeletonRowCount = 4}});
    } else {
      AddNotices(items);
      AddFound(items);
      AddSaved(items);
    }
    Show(std::move(items));
    ShowPage();
  }

 private:
  // What is still to be done, in full: an earlier copy is never said to be gone.
  void AddNotices(std::vector<kit::Item>& items) {
    const Reading& now = shown_->now;
    const auto add = [&items](bool shown, const char* key, const hstring& text) {
      if (shown) items.push_back({.key = key, .part = kit::Note{text}});
    };
    add(now.DeviceOnly, "local", Loc("private_local"));
    add(now.RewritePending, "copies-pending", Loc("private_copies"));
    add(now.RescanPending, "rescan", Loc("private_rescan"));
    add(now.TeamDeliveryPending, "team", Loc("private_team_pending"));
  }

  // A part that couldn't be read leaves the other.
  void AddFound(std::vector<kit::Item>& items) {
    items.push_back({.key = "found-title", .part = kit::SectionTitle{Loc("private_redacted")}});
    const auto& found = ValuesOf(shown_->now.Entries);
    if (shown_->now.ListUnavailable || found.empty()) {
      items.push_back(MessageItem(
          "found-none", shown_->now.ListUnavailable ? Loc("sidecar_state_unavailable") : Loc("private_none")));
      return;
    }
    std::vector<kit::Row> rows;
    for (const Found& row : found) {
      rows.push_back({.key = row.Key,
                      .title = FactsLine({FoundName(row), NameText(row.Tail)}),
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
      items.push_back(MessageItem(
          "saved-none", shown_->now.SavedUnavailable ? Loc("sidecar_state_unavailable") : Loc("private_saved_none")));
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
  }

  void OpenRow(const std::string& key) {
    open_ = key;
    ShowPage();
  }

  void ShowPage() {
    if (shown_ && !shown_->now.Busy && !open_.empty()) {
      const auto at = [this](const std::vector<Found>& rows) {
        return std::find_if(rows.begin(), rows.end(), [this](const Found& row) { return row.Key == open_; });
      };
      const auto& found = ValuesOf(shown_->now.Entries);
      if (const auto one = at(found); one != found.end()) return ShowOne(*one, one - found.begin());
      const auto& saved = ValuesOf(shown_->now.Saved);
      if (const auto one = at(saved); one != saved.end()) return ShowSecret(*one, one - saved.begin());
    }
    // while a decision is made the page reads again, and comes back to the same row
    if (!shown_ || !shown_->now.Busy) open_.clear();
    page().SetMenu({});
    page().SetFoot({});
    CloseInner();
  }

  void OpenOver(const hstring& title) {
    OpenInner(title, [this] {
      open_.clear();
      ShowPage();
    });
  }

  // One that was found: where, who may have a copy, and the decision.
  void ShowOne(const Found& found, int64_t index) {
    OpenOver(FoundName(found));
    std::vector<kit::Item> items;
    if (found.Recommended) {
      items.push_back(
          {.key = "recommended", .part = kit::Note{Loc("private_recommended") + L": " + Loc("private_redact")}});
    }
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
                      .title = FactsLine({NameText(copies[i].Provider), NameText(copies[i].Model),
                                          NameText(copies[i].Label)}),
                      .supporting = AgoText(copies[i].AtMs)});
    }
    if (!rows.empty()) {
      items.push_back({.key = "copies-title", .part = kit::SectionTitle{Loc("private_recipients")}});
      items.push_back({.key = "copies", .part = kit::Group{std::move(rows)}});
    }
    if (std::any_of(copies.begin(), copies.end(),
                    [](const urnet::SidecarPrivacyCaveat& copy) { return copy.Rotate || copy.Possible; })) {
      items.push_back({.key = "rotate", .part = kit::Note{Loc("private_sent")}});
    }
    ShowInner(std::move(items));

    // the version goes with it, so a decision is of the reading the person saw
    const auto decide = [this, version = shown_->version, index](bool keep, bool all) {
      return [this, version, index, keep, all] {
        Act([version, index, keep, all](const Controller& c) { c.decide(version, index, keep, all); });
      };
    };
    std::vector<kit::Action> foot;
    if (found.CanRedact) foot.push_back({.label = Loc("private_redact"), .run = decide(false, false)});
    if (found.CanKeep) foot.push_back({.label = Loc("private_keep"), .run = decide(true, false)});
    page().SetFoot(std::move(foot));
    std::vector<kit::Action> menu;
    if (found.CanRedactAll) menu.push_back({.label = Loc("private_redact_all"), .run = decide(false, true)});
    page().SetMenu(std::move(menu));
  }

  // One the person saved: where it is used, and erasing it.
  void ShowSecret(const Found& secret, int64_t index) {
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
                                              .run = [this, name, index, version = shown_->version] {
                                                AskErase(name, version, index);
                                              },
                                              .danger = true}}}});
    }
    ShowInner(std::move(items));
    page().SetFoot({});
    page().SetMenu({});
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
  // the open one's key
  std::string open_;
};

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.version = snapshot.now.Version = 1;
  urnet::SidecarPrivacyRowList found;
  for (int i = 0; i < 4; ++i) {
    Found row;
    row.Key = "f" + std::to_string(i);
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
      urnet::SidecarPrivacyCaveat sent;
      sent.Provider = "SayGM";
      sent.Model = "no TEE";
      sent.AtMs = 1'766'000'000'000;
      sent.Rotate = true;
      row.Caveats = urnet::SidecarPrivacyCaveatList{sent};
    }
    found.push_back(row);
  }
  snapshot.now.Entries = std::move(found);
  Found saved;
  saved.Key = "s0";
  saved.Label = "Registry password";
  saved.Destination = "registry.example.com";
  saved.FirstSeenMs = 1'766'000'000'000;
  saved.CanErase = true;
  snapshot.now.Saved = urnet::SidecarPrivacyRowList{saved};
  snapshot.now.RewritePending = true;
  return snapshot;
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
  Snapshot none;
  none.version = none.now.Version = 1;
  none.now.SavedUnavailable = true;
  add("privacy-none", none, "");
}

}  // namespace urnw::sidecar::settings
