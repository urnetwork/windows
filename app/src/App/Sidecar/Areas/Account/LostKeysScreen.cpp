// A device that lost its keys for the network (S10): the pass they had or the person's
// recovery code opens what it kept, or it starts new, with what that costs and who then
// lets it in. No sidecar runs while they are lost, so the page's controller is the
// daemon's.
//
// The code and the pass are secrets. The fields have them until a press, and are empty
// after each try; a typing mistake is no try, and stays to be corrected.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <chrono>
#include <memory>
#include <optional>
#include <string_view>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Settings/SecretField.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarLostKeysViewController;
using Snapshot = urnet::SidecarLostKeysSnapshot;
using kit::hstring;
using pages::Loc;
using settings::SecretField;

// Who lets this device in once it started new. "" while that isn't known, and for a store
// that is this device's own.
hstring AdmitterWords(const Snapshot& now) {
  const std::string& by = now.admitter_id;
  const bool later = 0 < now.code_wait_seconds;
  hstring who;
  if (by == urnet::SidecarLostKeysAdmitterNobody) who = Loc("lost_keys_admit_nobody");
  if (by == urnet::SidecarLostKeysAdmitterDevice) who = Loc("lost_keys_admit_device");
  if (by == urnet::SidecarLostKeysAdmitterUnknown) who = Loc("lost_keys_admit_unknown");
  if (by == urnet::SidecarLostKeysAdmitterAdmin) {
    who = now.code_needed ? Loc("lost_keys_admit_admin_and_code") : Loc("lost_keys_admit_admin");
  }
  if (by == urnet::SidecarLostKeysAdmitterCode) return later ? Loc("lost_keys_admit_code_later") : Loc("lost_keys_admit_code");
  if (who.empty() || !now.code_admits) return who;
  return who + L" " + (later ? Loc("lost_keys_admit_or_code_later") : Loc("lost_keys_admit_or_code"));
}

// Why what was typed opened nothing.
hstring OpenErrorWords(std::string_view id, int64_t wordPosition) {
  if (id.empty()) return {};
  if (0 < wordPosition) return Say("recovery_code_word", wordPosition);
  if (id == urnet::SidecarCodeRecoveryWords) return Loc("recovery_code_length");
  if (id == urnet::SidecarCodeRecoveryChecksum) return Loc("recovery_code_checksum");
  if (id == urnet::SidecarCodeRecoveryUnlockWrongCode) return Loc("recovery_code_wrong");
  if (id == urnet::SidecarCodeLostKeysWrongPass) return Loc("take_back_wrong_pass");
  if (id == urnet::SidecarErrorOtherMember) return Loc("sidecar_state_other_sign_in");
  return Loc("lost_keys_open_failed");
}

hstring StartErrorWords(std::string_view id) {
  if (id == urnet::SidecarCodeStartOverChanged) return Loc("lost_keys_start_changed");
  if (id == urnet::SidecarCodeStartOverRevoked) return Loc("sidecar_state_revoked");
  if (id == urnet::SidecarErrorOtherMember) return Loc("sidecar_state_other_sign_in");
  return Loc("lost_keys_start_failed");
}

// After too many tries nothing is tried for a while, not the right one either.
hstring WaitWords(const Snapshot& now) {
  if (now.retry_after_seconds == 0) return {};
  const int64_t at = std::chrono::duration_cast<std::chrono::milliseconds>(
                         (std::chrono::system_clock::now() + std::chrono::seconds(now.retry_after_seconds)).time_since_epoch())
                         .count();
  return Say("recovery_code_too_many", InSentence(bot::ClockText(at)));
}

class LostKeysScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit LostKeysScreen(const ScreenContext& context) : ControllerScreen(context, Loc("lost_keys_title")) {
    ShowsWithoutSidecar();
  }

  void HideSecret() override { code_.Hide(); }

 protected:
  void Draw(const Snapshot* snapshot) override {
    if (snapshot && now_ && snapshot->try_count != now_->try_count) {
      pass_.Clear();
      code_.Clear();
    }
    now_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    if (snapshot) waits_ = WaitWords(*snapshot);
    DrawNow();
    // it worked, or the keys came back: what the page was opened from goes on
    if (now_ && !left_ &&
        (now_->state_id == urnet::SidecarLostKeysOpened || now_->state_id == urnet::SidecarLostKeysStarted ||
         (now_->read && now_->read->state == urnet::SidecarReadEmpty))) {
      left_ = true;
      this->context().back();
    }
  }

 private:
  void DrawNow() {
    ShowsSecret(code_.isShown());
    const Snapshot* now = now_ ? &*now_ : nullptr;
    std::vector<kit::Item> items;
    items.push_back(ReadItem(now, {.failed = std::wstring(Loc("lost_keys_text"))}));
    if (now && HasContent(*now)) {
      items.push_back({.key = "line", .part = kit::Words{Loc("lost_keys_text")}});
      if (now->has_pass_field) AddPass(items);
      if (now->has_code_field) AddCode(items);
      AddStart(items);
    }
    Show(std::move(items));
  }

  bool CanOpen(const SecretField& field) const { return now_ && now_->can_unlock && !field.empty(); }
  bool isOpening() const { return now_ && now_->state_id == urnet::SidecarLostKeysOpening; }

  void AddField(std::vector<kit::Item>& items, const std::string& key, SecretField& field, const hstring& label,
                const std::string& errorId, int64_t wordPosition, std::function<void()> open, bool primary) {
    // the wait is of every try, whichever used them up
    const hstring error = waits_.empty() ? OpenErrorWords(errorId, wordPosition) : waits_;
    items.push_back(field.Of(key, label, error, kit::Tone::Danger, now_->can_unlock && !isOpening()));
    items.push_back({.key = key + "-open",
                     .part = kit::Actions{.actions = {{.label = Loc("lost_keys_open"),
                                                       .run = std::move(open),
                                                       .enabled = CanOpen(field),
                                                       .busy = isOpening()}},
                                          .primary = primary}});
  }

  void AddPass(std::vector<kit::Item>& items) {
    AddField(items, "pass", pass_, Loc("old_passphrase"), now_->pass_error_id, 0, [this] { OpenWithPass(); }, true);
  }

  void AddCode(std::vector<kit::Item>& items) {
    items.push_back({.key = "code-help", .part = kit::Note{Loc("lost_keys_code_help")}});
    AddField(items, "code", code_, Loc("recovery_code"), now_->code_error_id, now_->code_word_position,
             [this] { OpenWithCode(); }, !now_->has_pass_field);
  }

  void AddStart(std::vector<kit::Item>& items) {
    const Snapshot& now = *now_;
    if (const hstring who = AdmitterWords(now); !who.empty()) items.push_back({.key = "who", .part = kit::Note{who}});
    if (now.offline) {
      items.push_back({.key = "offline", .part = kit::Note{Loc("lost_keys_no_connection")}});
    } else if (!now.start_error_id.empty()) {
      AddSaid(items, "start-error", StartErrorWords(now.start_error_id), kit::Tone::Danger);
    }
    // not offered where nobody could let the new device in
    if (now.admitter_id == urnet::SidecarLostKeysAdmitterNobody) return;
    items.push_back({.key = "start",
                     .part = kit::Actions{.actions = {{.label = Loc("lost_keys_start"),
                                                       .run = [this] { AskToStart(); },
                                                       .enabled = now.can_start_new,
                                                       .busy = now.state_id == urnet::SidecarLostKeysStarting,
                                                       .plain = true}}}});
  }

  // What it costs, and who lets the device in then.
  void AskToStart() {
    if (!now_ || !now_->can_start_new) return;
    hstring text = Loc("lost_keys_start_body");
    if (now_->can_come_back) {
      text = now_->has_pass_field ? Loc("lost_keys_start_back_pass") : Loc("lost_keys_start_back");
    }
    if (const hstring who = AdmitterWords(*now_); !who.empty()) text = text + L"\n\n" + who;
    Ask({.title = Loc("lost_keys_start_title"),
         .text = text,
         .action = {.label = Loc("lost_keys_start"),
                    .run = [this] { Act([](const Controller& c) { c.startNew(); }); },
                    .danger = true}});
  }

  void OpenWithPass() {
    if (!CanOpen(pass_)) return;
    Act([pass = pass_.Read()](const Controller& c) { c.unlockWithPass(pass->data(), pass->size()); });
  }
  void OpenWithCode() {
    if (!CanOpen(code_)) return;
    Act([words = code_.Read()](const Controller& c) { c.unlock(words->data(), words->size()); });
  }

  std::optional<Snapshot> now_;
  // when the next try is taken, "" for now
  hstring waits_;
  bool left_ = false;
  SecretField pass_{{.changed = [this] { DrawNow(); }, .entered = [this] { OpenWithPass(); }}};
  SecretField code_{{.changed = [this] { DrawNow(); }, .entered = [this] { OpenWithCode(); }, .canShow = true}};
};

// ---- to look at with no account ------------------------------------------------

// The fields are drawn empty: a preview has no code, not even an invented one.
Snapshot Sample(const char* admitter) {
  Snapshot now;
  now.version = 1;
  now.read = SampleRead(urnet::SidecarReadContent);
  now.state_id = urnet::SidecarLostKeysChoose;
  now.has_code_field = now.can_unlock = true;
  now.can_come_back = true;
  now.admitter_id = admitter;
  now.can_start_new = true;
  return now;
}

}  // namespace

// TODO(windows-missing): the route itself, once the sdk's SidecarDaemon opens the
// controller: a Sidecar has none to give while its keys are lost.
void AddLostKeys(Areas& areas) {
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account, .detail = MakesSample<LostKeysScreen>(std::move(sample))});
  };
  add("lost-keys", Sample(urnet::SidecarLostKeysAdmitterDevice));
  Snapshot pass = Sample(urnet::SidecarLostKeysAdmitterAdmin);
  pass.has_pass_field = true;
  pass.code_needed = true;
  pass.pass_error_id = urnet::SidecarCodeLostKeysWrongPass;
  add("lost-keys-pass", std::move(pass));
  Snapshot wrong = Sample(urnet::SidecarLostKeysAdmitterDevice);
  wrong.code_error_id = urnet::SidecarCodeRecoveryWords;
  wrong.code_word_position = 7;
  wrong.code_admits = true;
  wrong.code_wait_seconds = 72 * 60 * 60;
  add("lost-keys-code-wrong", std::move(wrong));
  Snapshot nobody = Sample(urnet::SidecarLostKeysAdmitterNobody);
  nobody.can_start_new = nobody.can_come_back = false;
  nobody.has_code_field = false;
  add("lost-keys-nobody", std::move(nobody));
  Snapshot offline = Sample("");
  offline.offline = true;
  offline.can_start_new = false;
  add("lost-keys-offline", std::move(offline));
}

}  // namespace urnw::sidecar::account
