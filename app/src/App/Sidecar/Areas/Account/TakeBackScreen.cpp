// The way back to an old device that is kept here, as after a start over with lost keys
// (owner decisions 1175 and 1245): this computer uses that device's storage again, and
// what it has stored since stays here too. Its route's argument names the old device; with
// none, whichever the pass or the code opens.
//
// It opens from the daemon, since the newer device may still wait to be let in. The code
// and the pass are secrets, as on the page of lost keys.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <memory>
#include <optional>
#include <string_view>

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/LostKeysWords.h"
#include "Sidecar/Areas/Settings/SecretField.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarTakeBackViewController;
using Snapshot = urnet::SidecarTakeBackSnapshot;
using kit::hstring;
using pages::Loc;
using settings::SecretField;

// What stands in the way, or why a try changed nothing.
hstring ErrorWords(std::string_view id, int64_t wordPosition) {
  if (id == urnet::SidecarCodeTakeBackNothingKept || id == urnet::SidecarCodeTakeBackAdmitted) {
    return Loc("take_back_admitted");
  }
  if (id == urnet::SidecarCodeTakeBackUnchecked) return Loc("take_back_unchecked");
  if (id == urnet::SidecarCodeTakeBackMachines) return Loc("take_back_machines");
  if (id == urnet::SidecarCodeTakeBackShared) return Loc("take_back_shared");
  if (id == urnet::SidecarCodeTakeBackRevoked) return Loc("take_back_revoked");
  return KeyOpenErrorWords(id, wordPosition);
}

class TakeBackScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit TakeBackScreen(const ScreenContext& context) : ControllerScreen(context, Loc("take_back_title")) {
    ShowsWithoutSidecar();
  }

  void OpenControllers() {
    OpenFromDaemon([](const urnet::SidecarDaemon& daemon) { return daemon.openTakeBackViewController(); },
                   [old = route().argument](const Controller& controller) { controller.choose(old); });
  }

  void HideSecret() override { code_.Hide(); }

 protected:
  void Draw(const Snapshot* snapshot) override {
    if (snapshot && now_ && snapshot->try_count != now_->try_count) {
      pass_.Clear();
      code_.Clear();
    }
    now_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    if (snapshot) waits_ = KeyWaitWords(snapshot->retry_after_seconds);
    DrawNow();
    // the old device is back, or there was none to go back to
    if (now_ && !left_ &&
        (now_->state_id == urnet::SidecarTakeBackReturned ||
         (now_->read && now_->read->state == urnet::SidecarReadEmpty && now_->error_id.empty()))) {
      left_ = true;
      this->context().back();
    }
  }

 private:
  void DrawNow() {
    ShowsSecret(code_.isShown());
    const Snapshot* now = now_ ? &*now_ : nullptr;
    // one that opens by itself was only set aside, and is no old device to its person
    SetTitle(now && now->needs_nothing ? Loc("storage_use") : Loc("take_back_title"));
    std::vector<kit::Item> items;
    // where the last try found nothing kept any more, why stands in the page's place
    items.push_back(ReadItem(now, {.empty = std::wstring(now ? ErrorWords(now->error_id, 0) : hstring{}),
                                   .failed = std::wstring(Loc("load_failed"))}));
    if (now && HasContent(*now)) {
      if (now->refusal_id.empty()) {
        AddWay(items);
      } else {
        AddRefusal(items);
      }
    }
    Show(std::move(items));
  }

  // No code is asked for that would do nothing.
  void AddRefusal(std::vector<kit::Item>& items) {
    items.push_back({.key = "refused", .part = kit::Words{ErrorWords(now_->refusal_id, 0)}});
    if (now_->refusal_id == urnet::SidecarCodeTakeBackAdmitted) return;
    items.push_back({.key = "again",
                     .part = kit::Actions{.actions = {{.label = Loc("try_again"), .run = [this] {
                                                         Act([](const Controller& c) { c.refresh(); });
                                                       }}}}});
  }

  void AddWay(std::vector<kit::Item>& items) {
    const Snapshot& now = *now_;
    if (!now.needs_nothing) items.push_back({.key = "opens", .part = kit::Words{Loc("take_back_opens")}});
    if (now.stays_since) {
      items.push_back({.key = "stays",
                       .part = kit::Words{Say("take_back_stays", std::wstring{DateTimeText(now.started_at_millis)})}});
    }
    if (now.needs_nothing) {
      if (!now.error_id.empty()) AddSaid(items, "error", ErrorWords(now.error_id, 0), kit::Tone::Danger);
      items.push_back({.key = "use",
                       .part = kit::Actions{.actions = {{.label = Button(),
                                                         .run = [this] { Act([](const Controller& c) { c.takeBack(); }); },
                                                         .enabled = now.can_take_back,
                                                         .busy = isReturning()}},
                                            .primary = true}});
      return;
    }
    // the last try was with one of them, and what it says of a pass is the pass's
    const bool ofPass = now.has_pass_field && (!now.has_code_field || now.error_id == urnet::SidecarCodeTakeBackWrongPass);
    if (now.has_pass_field) {
      AddField(items, "pass", pass_, Loc("old_passphrase"), ofPass, [this] { UsePass(); }, true);
    }
    if (now.has_code_field) {
      AddField(items, "code", code_, Loc("recovery_code"), !ofPass, [this] { UseCode(); }, !now.has_pass_field);
    }
  }

  void AddField(std::vector<kit::Item>& items, const std::string& key, SecretField& field, const hstring& label,
                bool hasError, std::function<void()> use, bool primary) {
    const Snapshot& now = *now_;
    // the wait is of every try, whichever used them up
    const hstring error = !waits_.empty() ? waits_ : hasError ? ErrorWords(now.error_id, now.code_word_position) : hstring{};
    items.push_back(field.Of(key, label, error, kit::Tone::Danger, now.can_take_back));
    items.push_back({.key = key + "-use",
                     .part = kit::Actions{.actions = {{.label = Button(),
                                                       .run = std::move(use),
                                                       .enabled = CanUse(field),
                                                       .busy = isReturning()}},
                                          .primary = primary}});
  }

  // Where two storages are here, the act is to choose one of them.
  hstring Button() const { return now_->stays_since || now_->needs_nothing ? Loc("storage_use") : Loc("take_back_title"); }
  bool CanUse(const SecretField& field) const { return now_ && now_->can_take_back && !field.empty(); }
  bool isReturning() const { return now_ && now_->state_id == urnet::SidecarTakeBackReturning; }

  void UsePass() {
    if (!CanUse(pass_)) return;
    Act([pass = pass_.Read()](const Controller& c) { c.takeBackWithPass(pass->data(), pass->size()); });
  }
  void UseCode() {
    if (!CanUse(code_)) return;
    Act([words = code_.Read()](const Controller& c) { c.takeBackWithCode(words->data(), words->size()); });
  }

  std::optional<Snapshot> now_;
  // when the next try is taken, "" for now
  hstring waits_;
  bool left_ = false;
  SecretField pass_{{.changed = [this] { DrawNow(); }, .entered = [this] { UsePass(); }}};
  SecretField code_{{.changed = [this] { DrawNow(); }, .entered = [this] { UseCode(); }, .canShow = true}};
};

// ---- to look at with no account ------------------------------------------------

// The fields are drawn empty: a preview has no code, not even an invented one.
Snapshot Sample() {
  Snapshot now;
  now.version = 1;
  now.read = SampleRead(urnet::SidecarReadContent);
  now.state_id = urnet::SidecarTakeBackChoose;
  now.started_at_millis = 1'766'577'180'000;
  now.can_take_back = true;
  return now;
}

}  // namespace

void AddTakeBack(Areas& areas) {
  areas.AddScreen(kTakeBack, [](const ScreenContext& context) {
    auto screen = std::make_shared<TakeBackScreen>(context);
    screen->OpenControllers();
    return screen;
  });
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account, .detail = MakesSample<TakeBackScreen>(std::move(sample))});
  };
  Snapshot code = Sample();
  code.has_code_field = code.stays_since = true;
  add("take-back", code);
  code.error_id = urnet::SidecarCodeRecoveryWords;
  code.code_word_position = 7;
  add("take-back-code-wrong", std::move(code));
  Snapshot pass = Sample();
  pass.has_pass_field = pass.has_code_field = true;
  pass.error_id = urnet::SidecarCodeTakeBackWrongPass;
  add("take-back-pass", std::move(pass));
  Snapshot aside = Sample();
  aside.needs_nothing = aside.stays_since = true;
  add("take-back-aside", std::move(aside));
  const auto refused = [&add](const char* name, const char* refusal) {
    Snapshot sample = Sample();
    sample.can_take_back = false;
    sample.refusal_id = refusal;
    add(name, std::move(sample));
  };
  refused("take-back-shared", urnet::SidecarCodeTakeBackShared);
  refused("take-back-machines", urnet::SidecarCodeTakeBackMachines);
  refused("take-back-unchecked", urnet::SidecarCodeTakeBackUnchecked);
  refused("take-back-late", urnet::SidecarCodeTakeBackAdmitted);
}

}  // namespace urnw::sidecar::account
