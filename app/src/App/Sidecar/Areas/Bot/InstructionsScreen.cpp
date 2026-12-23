// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/InstructionsScreen.h"

#include <mutex>
#include <optional>
#include <utility>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarAgentInstructionsViewController;
using Snapshot = urnet::SidecarAgentInstructionsSnapshot;

constexpr int kFieldLines = 10;

// The draft, and the revision of the text it began from, for the next controller: one is
// opened anew when the daemon comes back. Written on the UI thread, read on the worker.
class KeptDraft {
 public:
  void Set(std::optional<std::pair<std::string, std::string>> draft) {
    std::scoped_lock lock(lock_);
    draft_ = std::move(draft);
  }
  std::optional<std::pair<std::string, std::string>> Get() const {
    std::scoped_lock lock(lock_);
    return draft_;
  }

 private:
  mutable std::mutex lock_;
  std::optional<std::pair<std::string, std::string>> draft_;
};

class InstructionsScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit InstructionsScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("agent_prefs_instructions")) {
    LoadLook();
  }

  void OpenController() {
    Open([kept = kept_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      Controller controller = sidecar.openAgentInstructionsViewController(api);
      if (!controller) return controller;
      if (const auto draft = kept->Get()) controller.restoreDraft(draft->first, draft->second);
      return controller;
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    std::vector<kit::Item> items{ReadItem(snapshot, Words())};
    if (!snapshot || !snapshot->instructions) {
      page().SetFoot({});
      Show(std::move(items));
      return;
    }
    const urnet::SidecarAgentInstructions& now = *snapshot->instructions;
    Take(now);
    items.push_back({.key = "explanation", .part = kit::Note{Loc("agent_prefs_explanation")}});
    items.push_back(
        {.key = "text",
         .part = kit::Field{.label = Loc("agent_prefs_instructions"),
                            .text = winrt::to_hstring(typed_),
                            .fill = fill_,
                            .lines = kFieldLines,
                            .enabled = now.can_edit,
                            .line = FactsLine({Say("agent_prefs_byte_count", CountIn(now.byte_count), CountIn(now.max_byte_count)),
                                               ChangedWords(now.changed_millis)}),
                            .tone = now.max_byte_count < now.byte_count ? kit::Tone::Danger : kit::Tone::Neutral,
                            .edited = [this](std::string text) { OnTyped(std::move(text)); }}});
    const hstring failure =
        snapshot->failed_reason.empty() ? hstring{} : NothingDoneWords(OutcomeOf(snapshot->failed_reason));
    AddSaid(items, "failed", failure, kit::Tone::Danger);
    if (now.has_newer) {
      // what a save would replace, whole, for the person to take from
      if (failure.empty()) AddSaid(items, "newer-came", Loc("bot_thr_changed"), kit::Tone::Caution);
      items.push_back({.key = "newer", .part = kit::Words{NameText(now.text), kit::WordsUse::Code}});
    }
    Show(std::move(items));
    if (!now.has_draft) {
      page().SetFoot({});
      return;
    }
    page().SetFoot({{.label = Loc("save"),
                     .run = [this, revision = now.revision] {
                       Act([revision](const Controller& c) { c.save(revision); });
                     },
                     .enabled = now.can_save,
                     .busy = snapshot->is_saving},
                    {.label = Loc("cancel"), .run = [this] { Discard(); }, .enabled = !snapshot->is_saving}});
  }

 private:
  static ReadWords Words() {
    const std::wstring unread{Loc("agent_prefs_unavailable")};
    return {.empty = unread, .failed = unread};
  }
  static hstring ChangedWords(int64_t millis) {
    return millis <= 0 ? hstring{} : Loc("agent_prefs_changed") + L" " + AgoText(millis);
  }
  // The reasons of a save are those of a decision, but for the one of no answer.
  static std::string OutcomeOf(const std::string& reason) {
    return reason == urnet::SidecarAgentInstructionsUnsure ? urnet::SidecarLeftOpenOutcomeUnknown : reason;
  }

  // The field keeps what is typed, however far a snapshot is behind it. The text of the
  // controller takes its place at first, when the person gave the draft up, and when the
  // text in force changed under a field nobody typed in.
  void Take(const urnet::SidecarAgentInstructions& now) {
    const bool untouched = fill_ == 0 || typed_ == inForce_;
    const bool givenUp = discarding_ && !now.has_draft;
    if (untouched || givenUp) {
      if (fill_ == 0 || typed_ != now.draft) {
        typed_ = now.draft;
        ++fill_;
      }
      discarding_ = false;
    }
    if (!now.has_draft) {
      inForce_ = now.text;
      revision_ = now.revision;
    }
    Keep();
  }
  void OnTyped(std::string text) {
    typed_ = std::move(text);
    discarding_ = false;
    Keep();
    Act([text = typed_](const Controller& c) { c.setDraft(text); });
  }
  void Discard() {
    discarding_ = true;
    kept_->Set(std::nullopt);
    Act([](const Controller& c) { c.discardDraft(); });
  }
  void Keep() {
    kept_->Set(typed_ == inForce_ || discarding_ ? std::nullopt
                                                 : std::optional(std::pair(typed_, revision_)));
  }

  std::string typed_;
  // the text that was in force when nothing was typed yet, and its revision
  std::string inForce_;
  std::string revision_;
  int64_t fill_ = 0;
  bool discarding_ = false;
  const std::shared_ptr<KeptDraft> kept_ = std::make_shared<KeptDraft>();
};

// ---- previews ------------------------------------------------------------------

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.version = 1;
  snapshot.read = SampleRead(urnet::SidecarReadContent);
  urnet::SidecarAgentInstructions now;
  now.text = now.draft =
      "Write tests first. Say what you did in one paragraph, without lists.\n\nNever push to main: open a pull "
      "request and name me as its reviewer.";
  now.revision = "r1";
  now.changed_millis = 1'765'000'000'000;
  now.byte_count = static_cast<int64_t>(now.text.size());
  now.max_byte_count = 8192;
  now.can_edit = true;
  snapshot.instructions = now;
  return snapshot;
}

}  // namespace

void AddInstructions(Areas& areas) {
  areas.AddScreen("T34", [](const ScreenContext& context) {
    auto screen = std::make_shared<InstructionsScreen>(context);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, const Snapshot& sample) {
    AddBotPreview(areas, name, {}, MakesSample<InstructionsScreen>(sample));
  };
  add("bot.instructions", Sample());
  Snapshot newer = Sample();
  newer.instructions->draft += "\n\nAsk before you add a dependency.";
  newer.instructions->has_draft = newer.instructions->has_newer = newer.instructions->can_save = true;
  newer.failed_reason = urnet::SidecarAgentInstructionsChanged;
  newer.instructions->byte_count += 34;
  add("bot.instructions-newer", newer);
  Snapshot failed;
  failed.version = 1;
  failed.read = SampleRead(urnet::SidecarReadFailed, "none", true);
  add("bot.instructions-failed", failed);
}

}  // namespace urnw::sidecar::bot
