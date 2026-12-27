// The first set-up of Burner, Bot and Storage on this device, with the 12 words of its
// recovery code; the same page makes a code later. And the page of a device that waits to
// be let in, by another device or by that code.
//
// Whether the person is there is the core's to ask, by the computer's own unlock: this page
// asks nothing itself, and says it when that failed.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <ctime>
#include <functional>
#include <memory>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "ApiKeysPresentation.h"
#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/RestoreEntry.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Settings/AskedPage.h"
#include "Sidecar/Areas/Storage/LeftStorage.h"
#include "Sidecar/Core/StateWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/LimitWords.h"
#include "Sidecar/Shell/NetworkWatch.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Unlock.h"

namespace urnw::sidecar::account {
namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;

using kit::hstring;
using pages::Loc;

// ---- a restore from an export, on both pages -----------------------------------

using Restore = urnet::SidecarStorageRestoreViewController;
using RestoreSnapshot = urnet::SidecarStorageRestoreSnapshot;

Restore OpensRestore(const urnet::Sidecar& sidecar, const urnet::Api& api) {
  return sidecar.openStorageRestoreViewController(api);
}

// ---- the set-up ----------------------------------------------------------------

using SetUp = urnet::SidecarSetUpViewController;
using SetUpSnapshot = urnet::SidecarSetUpSnapshot;

constexpr double kWordGap = 4;

hstring SetUpErrorWords(const std::string& error) {
  if (error == urnet::SidecarSetUpErrorPresence) return Loc("set_up_error_presence");
  if (error == urnet::SidecarSetUpErrorOffline) return Loc("sidecar_state_offline");
  if (error == urnet::SidecarSetUpErrorSignIn) return Loc("set_up_error_sign_in");
  if (error == urnet::SidecarSetUpErrorNoUnlock) return Loc("set_up_error_no_unlock");
  if (error == urnet::SidecarSetUpErrorHostStore) return Loc("set_up_error_host_store");
  return Loc("set_up_error_failed");
}

// Whether the code counts; without one, what is lost with this device.
hstring CodeWords(const SetUpSnapshot& now) {
  if (now.code_id == urnet::SidecarSetUpCodeOn) return Loc("recovery_code_active");
  if (now.code_id == urnet::SidecarSetUpCodeApproval) return Loc("recovery_code_waits");
  if (now.code_id == urnet::SidecarSetUpCodeUnknown) return Loc("recovery_code_active_unknown");
  if (now.code_id == urnet::SidecarSetUpCodeOff) return Loc("recovery_code_not_active");
  return now.own_store ? Loc("only_device_store_computer") : Loc("only_device_hosted");
}

// The words in their order: English in every language, so from the left. They can't be
// selected, so nothing puts them on the clipboard.
kit::Item WordListItem(const std::vector<std::string>& words) {
  return {.key = "words",
          .part = kit::Custom{.make = []() -> kit::FrameworkElement {
                                controls::StackPanel list;
                                list.FlowDirection(xaml::FlowDirection::LeftToRight);
                                list.Spacing(kWordGap);
                                return list;
                              },
                              .update =
                                  [words](const kit::FrameworkElement& element) {
                                    const auto lines = element.as<controls::StackPanel>().Children();
                                    while (words.size() < lines.Size()) lines.RemoveAtEnd();
                                    for (uint32_t i = 0; i < words.size(); ++i) {
                                      if (i == lines.Size()) lines.Append(kit::MakeText(L"KitBodyTextStyle"));
                                      kit::SetText(lines.GetAt(i).as<controls::TextBlock>(),
                                                   winrt::to_hstring(std::to_string(i + 1) + "  " + words[i]));
                                    }
                                  }}};
}

class SetUpScreen final : public ControllerScreen<SetUp, SetUpSnapshot> {
 public:
  explicit SetUpScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("set_up_title")),
        asked_(settings::AskedPage::Make([this](std::vector<kit::Action> foot) { page().SetFoot(std::move(foot)); })) {
    ShowsBeforeNetwork();
    SetBody(asked_->root());
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openSetUpViewController(api); },
         [](const SetUp& c) { c.setOffline(HasNoNetwork()); });
    left_ = &HoldFromDaemon<storage::KeptController, storage::KeptSnapshot>(
        [](const urnet::SidecarDaemon& daemon) { return daemon.openKeptStorageViewController(); },
        [this](const storage::KeptSnapshot* kept) { ShowLeft(kept ? std::optional(*kept) : std::nullopt); });
    Hold<Restore, RestoreSnapshot>(OpensRestore,
                                   [this](const RestoreSnapshot* now) { ShowRestore(RestoreEntryOf(now)); });
  }
  ~SetUpScreen() override { Forget(); }

  // The controller has them for as long as the page shows them, so Show asks for them again.
  void HideSecret() override {
    if (words_.empty()) return;
    Forget();
    hidden_ = true;
    DrawNow();
  }

  void OnCanGoBack() override { DrawNow(); }

  // What an earlier sign-in, the old device or another person left here, under the start.
  void ShowLeft(std::optional<storage::KeptSnapshot> kept) {
    kept_ = std::move(kept);
    DrawNow();
  }

  // Whether a restore from an export is offered here, or has begun: then it stands in place
  // of the set-up.
  void ShowRestore(RestoreEntry entry) {
    if (entry == restore_) return;
    restore_ = entry;
    DrawNow();
  }

  // The words the page shows, by the controller or a sample.
  void ShowWords(const std::vector<std::string>& words) {
    if (!shown_ || !shown_->has_words || hidden_ || words == words_) return;
    Forget();
    words_ = words;
    DrawNow();
  }

 protected:
  void Draw(const SetUpSnapshot* snapshot) override {
    unavailable_ = !snapshot;
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    const bool has = shown_ && shown_->has_words;
    if (!has) {
      Forget();
      hidden_ = false;
    }
    DrawNow();
    if (has && !hidden_) AskWords();
  }

  // The words of a later code go with the page, and don't count yet: a person who wrote them
  // down is told so. Before the first set-up there is nothing that could.
  bool AsksToLeave() override {
    if (!shown_ || !shown_->code_only || shown_->state_id != urnet::SidecarSetUpWords) return false;
    hstring text = Loc("recovery_code_leave_words");
    if (shown_->replaces) text = text + L"\n" + Loc("recovery_code_old_stays");
    Ask({.title = Loc("recovery_code_leave"),
         .text = text,
         .action = {.label = Loc("bot_sessions_leave"), .run = [this] {
                      // beside its list the page has nowhere to go back to: it lets go of the words
                      Act([](const SetUp& c) { c.later(); });
                      if (canGoBack()) context().back();
                    }}});
    return true;
  }

 private:
  void AskWords() {
    Query<std::optional<urnet::StringList>>([](const SetUp& c) { return c.words(); },
                                            [this](const std::optional<urnet::StringList>& words) {
                                              if (words && !words->empty()) ShowWords(*words);
                                            });
  }

  void Forget() {
    for (std::string& word : words_) apikeys::Wipe(word);
    words_.clear();
  }

  void DrawNow() {
    ShowsSecret(!words_.empty());
    std::vector<kit::Item> items;
    settings::Asked asked;
    std::vector<kit::Action> foot;
    // a restore whose last step is a new code ends on this page
    if (restore_.begun && !restore_.newCode) {
      AddRestoreBegun(items, foot, restore_, context());
      asked_->Show(std::move(items), std::move(asked), std::move(foot));
      return;
    }
    if (!shown_) {
      items.push_back(unavailable_ ? PartReadItem("reading", std::optional<urnet::SidecarReadState>{}, {})
                                   : kit::Item{.key = "reading", .part = kit::Read{}});
      asked_->Show(std::move(items), std::move(asked), std::move(foot));
      return;
    }
    const SetUpSnapshot& now = *shown_;
    const std::string& step = now.state_id;
    SetTitle(now.code_only ? Loc("recovery_code") : Loc("set_up_title"));
    if (step == urnet::SidecarSetUpReading) {
      if (!now.offline) items.push_back({.key = "reading", .part = kit::Read{}});
    } else if (step == urnet::SidecarSetUpIntro) {
      AddIntro(items, asked, foot);
    } else if (step == urnet::SidecarSetUpOwnerFirst) {
      items.push_back(WordsItem("line", Loc("set_up_owner_first")));
    } else if (step == urnet::SidecarSetUpWords) {
      AddWords(items, asked, foot);
    } else if (step == urnet::SidecarSetUpOtherFirst) {
      items.push_back(WordsItem("line", Loc("set_up_other_first")));
      if (!now.starter_name.empty()) {
        items.push_back(NoteItem("starter", Say("set_up_started_by", InSentence(now.starter_name))));
      }
      items.push_back(NoteItem("not-yours", Loc("set_up_not_yours")));
      AddDone(foot);
    } else if (step == urnet::SidecarSetUpDone) {
      AddEnd(items, foot);
    } else {
      AddSaid(items, "line", Loc("sidecar_state_setting_up"), kit::Tone::Neutral);
    }
    if (now.offline) items.push_back(NoteItem("offline", Loc("sidecar_state_offline")));
    asked_->Show(std::move(items), std::move(asked), std::move(foot));
  }

  // What is set up here. On the free plan the press sets up at once, so what is lost with
  // this device has to have been in view; elsewhere it leads to the words.
  void AddIntro(std::vector<kit::Item>& items, settings::Asked& asked, std::vector<kit::Action>& foot) {
    const SetUpSnapshot& now = *shown_;
    items.push_back(WordsItem("line", Loc("set_up_intro")));
    if (now.own_store) items.push_back(WordsItem("more", Loc("set_up_free_plan_computer")));
    if (restore_.offered) items.push_back(RestoreItem(context(), true));
    AddError(asked.said);
    storage::AddLeftStorage(items, kept_,
                            {.ask = [this](const storage::KeptStorage& left) { AskToDelete(left); },
                             .use = [this](const std::string& id) { context().open({account::kTakeBack, id}); }});
    asked.endsBefore = storage::kLeftStorage;
    // an older sign-in can't, and another press wouldn't mend it
    if (now.error_id == urnet::SidecarSetUpErrorSignIn) return;
    if (now.own_store) asked.request = "own store";
    foot.push_back({.label = Loc("set_up_action"),
                    .run = [this] { Act([](const SetUp& c) { c.setUp(); }); },
                    .agrees = now.own_store});
  }

  void AskToDelete(const storage::KeptStorage& left) {
    Ask(storage::LeftStorageQuestion(left, [this, key = left.key] {
      if (left_) left_->Act([key](const storage::KeptController& c) { c.delete_(key); });
    }));
  }

  // The words, and the person's word that they have them: only once the last one was in view.
  void AddWords(std::vector<kit::Item>& items, settings::Asked& asked, std::vector<kit::Action>& foot) {
    const SetUpSnapshot& now = *shown_;
    items.push_back(WordsItem("line", Loc("set_up_words")));
    if (now.own_store) {
      items.push_back(WordsItem("more", Loc("recovery_code_free_plan")));
    } else if (!now.code_only) {
      // when a later code counts isn't known here
      items.push_back(WordsItem("more", Loc("recovery_code_three_days")));
    }
    if (now.replaces) items.push_back(WordsItem("old", Loc("recovery_code_old_until")));
    AddWordList(items);
    AddError(asked.said);
    // other words are read again, and so are these after they were hidden
    asked.request = "words " + std::to_string(WordsMark());
    foot.push_back({.label = Loc("set_up_wrote_down"),
                    .run = [this] { Act([](const SetUp& c) { c.wroteDown(); }); },
                    .enabled = !words_.empty() && !now.offline,
                    .agrees = true});
    foot.push_back({.label = Loc("set_up_later"),
                    .run = [this] { AskLater(); },
                    // offline the controller takes no answer, but the page can still be left
                    .enabled = !now.offline || (now.code_only && canGoBack()),
                    .plain = true});
  }

  void AddWordList(std::vector<kit::Item>& items) {
    if (!shown_->has_words) return;
    if (!hidden_) {
      if (words_.empty()) {
        items.push_back({.key = "words-reading", .part = kit::Read{}});
      } else {
        items.push_back(WordListItem(words_));
      }
      return;
    }
    items.push_back({.key = "hidden",
                     .part = kit::Group{{{.key = "show",
                                          .title = Loc("recovery_code"),
                                          .end = kit::End::Act({.label = Loc("show"), .run = [this] {
                                                                  hidden_ = false;
                                                                  DrawNow();
                                                                  AskWords();
                                                                }})}}}});
  }

  // What came of it, and a code where there is none that counts.
  void AddEnd(std::vector<kit::Item>& items, std::vector<kit::Action>& foot) {
    const SetUpSnapshot& now = *shown_;
    AddSaid(items, "line", CodeWords(now), kit::Tone::Neutral);
    // where that isn't known nothing is said of it
    if (0 < now.code_made_ms) {
      items.push_back(NoteItem("made", Say("recovery_code_made", InSentence(DayText(now.code_made_ms)))));
    }
    if (now.replaces) {
      items.push_back(NoteItem("old", now.code_id == urnet::SidecarSetUpCodeOff ? Loc("recovery_code_old_stays")
                                                                               : Loc("recovery_code_old_until")));
    }
    AddWordList(items);
    AddError(items);
    kit::Action create{.label = now.code_id == urnet::SidecarSetUpCodeNone ? Loc("recovery_code_create")
                                                                           : Loc("recovery_code_create_new"),
                       .run = [this] { Act([](const SetUp& c) { c.createCode(); }); }};
    // with a code that counts, or that somebody else approves, there is nothing to do here
    const bool waits = now.code_id == urnet::SidecarSetUpCodeApproval;
    const bool rests = waits || now.code_id == urnet::SidecarSetUpCodeOn;
    if (waits && now.can_create_code) items.push_back(NoteItem("waits-replace", Loc("recovery_code_waits_replace")));
    if (now.can_create_code && !rests) foot.push_back(create);
    AddDone(foot);
    if (now.can_create_code && rests) {
      create.plain = true;
      foot.push_back(std::move(create));
    }
  }

  void AddDone(std::vector<kit::Action>& foot) {
    // beside its list there is nowhere to go back to
    if (canGoBack()) foot.push_back({.label = Loc("done"), .run = [this] { context().back(); }});
  }

  void AddError(std::vector<kit::Item>& items) const {
    const SetUpSnapshot& now = *shown_;
    // the page's last line says so already
    if (now.error_id.empty() || (now.error_id == urnet::SidecarSetUpErrorOffline && now.offline)) return;
    AddSaid(items, "error", now.limit ? LimitText(now.limit) : SetUpErrorWords(now.error_id), kit::Tone::Danger);
  }

  // "Later" says first what going on without the words costs. A later code is only left.
  void AskLater() {
    if (AsksToLeave()) return;
    Ask({.title = Loc("set_up_title"),
         .text = Loc("set_up_later_text"),
         .action = {.label = Loc("set_up_without_words"),
                    .run = [this] { Act([](const SetUp& c) { c.later(); }); }}});
  }

  // Tells these words from others, and from none, without keeping them.
  size_t WordsMark() const {
    size_t mark = words_.size();
    for (const std::string& word : words_) mark = mark * 31 + std::hash<std::string>{}(word);
    return mark;
  }

  const std::shared_ptr<settings::AskedPage> asked_;
  std::optional<SetUpSnapshot> shown_;
  // there is no set-up to be had, which is not one that is still read
  bool unavailable_ = false;
  std::optional<storage::KeptSnapshot> kept_;
  ControllerHolder<storage::KeptController, storage::KeptSnapshot>* left_ = nullptr;
  // while they show
  std::vector<std::string> words_;
  // Windows locked or the window was left: Show brings them back
  bool hidden_ = false;
  RestoreEntry restore_;
  const NetworkWatch network_{host().MakeLoops().main,
                              [this] { Act([](const SetUp& c) { c.setOffline(HasNoNetwork()); }); }};
};

// ---- a device that waits -------------------------------------------------------

using Wait = urnet::SidecarWaitingViewController;
using WaitSnapshot = urnet::SidecarWaitingSnapshot;

// Where a code that was entered stands, "" for none or while it is tried.
hstring EnteredWords(const WaitSnapshot& now) {
  const std::string& code = now.code_id;
  if (code.empty() || code == urnet::SidecarWaitingCodeTrying) return {};
  if (code == urnet::SidecarWaitingCodeSent) return Loc("feedback_sending");
  if (code == urnet::SidecarWaitingCodeCounts) {
    return Say("waiting_code_counts", InSentence(DateTimeText(now.code_at_millis)));
  }
  if (code == urnet::SidecarWaitingCodeCountsByHolder) {
    // the last day counts whole, so it has no time
    return Say("waiting_code_counts_holder", InSentence(DateTimeText(now.code_at_millis)),
               InSentence(DayText(now.code_until_millis)));
  }
  if (code == urnet::SidecarWaitingCodeAdmin) return Loc("waiting_code_admin");
  // the code alone isn't enough, or no longer: once somebody signed, the time stands here again
  if (code == urnet::SidecarWaitingCodeSignature) return Loc("waiting_code_signature");
  if (code == urnet::SidecarWaitingCodeAgain) return Loc("waiting_code_again");
  if (code == urnet::SidecarWaitingCodeStopped) return Loc("waiting_code_stopped");
  if (code == urnet::SidecarWaitingCodeRemoved) return Loc("waiting_code_removed");
  if (code == urnet::SidecarWaitingCodeExpired) return Loc("waiting_code_unanswered");
  if (code == urnet::SidecarWaitingCodeOtherNetwork) return Loc("waiting_code_other_network");
  return Loc("waiting_code_ended");
}

// Why the last entry changed nothing, "" for none.
hstring EntryErrorWords(const WaitSnapshot& now) {
  const std::string& error = now.error_id;
  // the second is said at the button it is of
  if (error.empty() || error == urnet::SidecarWaitingErrorUnread) return {};
  if (error == urnet::SidecarWaitingErrorWords) {
    return 0 < now.code_word_position ? Say("recovery_code_word", now.code_word_position) : Loc("recovery_code_length");
  }
  if (error == urnet::SidecarWaitingErrorChecksum) return Loc("recovery_code_checksum");
  if (error == urnet::SidecarWaitingErrorNotActive) return Loc("recovery_code_not_yours");
  if (error == urnet::SidecarWaitingErrorOtherCode) return Loc("waiting_code_other");
  if (error == urnet::SidecarWaitingErrorRefused) return Loc("waiting_code_refused");
  if (error == urnet::SidecarWaitingErrorOffline) return Loc("sidecar_state_offline");
  return Loc("something_went_wrong");
}

// The code is what the page is for now, so its field is open without a press.
bool AsksForCode(const WaitSnapshot& now) {
  return now.can_enter_code &&
         (now.by_id == urnet::SidecarWaitingByCode || now.code_id == urnet::SidecarWaitingCodeAgain ||
          now.code_id == urnet::SidecarWaitingCodeEnded || now.code_id == urnet::SidecarWaitingCodeExpired);
}

class WaitingScreen final : public ControllerScreen<Wait, WaitSnapshot> {
 public:
  explicit WaitingScreen(const ScreenContext& context) : ControllerScreen(context, Loc("waiting_for_approval")) {
    ShowsBeforeNetwork();
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openWaitingViewController(api); },
         [](const Wait& c) { c.setOffline(HasNoNetwork()); });
    Hold<Restore, RestoreSnapshot>(OpensRestore,
                                   [this](const RestoreSnapshot* now) { ShowRestore(RestoreEntryOf(now)); });
  }
  ~WaitingScreen() override { apikeys::Wipe(typed_); }

  // A restore from an export that has begun waits in place of this page.
  void ShowRestore(RestoreEntry entry) {
    if (entry == restore_) return;
    restore_ = entry;
    DrawNow();
  }

 protected:
  void Draw(const WaitSnapshot* snapshot) override {
    // an entry that was used up empties the field; a typing mistake stays, to be corrected
    if (!snapshot || (shown_ && shown_->codes_used != snapshot->codes_used)) apikeys::Wipe(typed_);
    unavailable_ = !snapshot;
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    DrawNow();
  }

 private:
  void DrawNow() {
    std::vector<kit::Item> items;
    std::vector<kit::Action> foot;
    if (restore_.begun) {
      AddRestoreBegun(items, foot, restore_, context());
    } else if (!shown_) {
      items.push_back(unavailable_ ? PartReadItem("reading", std::optional<urnet::SidecarReadState>{}, {})
                                   : kit::Item{.key = "reading", .part = kit::Read{}});
    } else if (shown_->state_id == urnet::SidecarWaitingToBeLetIn) {
      if (shown_->key_refused) items.push_back(MessageItem("key-refused", Loc("device_key_refused")));
      AddWho(items);
      AddCode(items, foot);
    } else if (shown_->state_id == urnet::SidecarWaitingLetIn) {
      // a recovery can need the code once more, which the line under it asks for
      if (shown_->code_id != urnet::SidecarWaitingCodeAgain) {
        AddSaid(items, "line", Loc("waiting_let_in"), kit::Tone::Neutral);
      }
      AddCode(items, foot);
    } else if (shown_->state_id == urnet::SidecarWaitingNoFirstDevice) {
      items.push_back({.key = "set-up",
                       .part = kit::Group{{{.key = kSetUp,
                                            .title = Loc("set_up_title"),
                                            .end = kit::End::Go(),
                                            .press = [this] { context().open({kSetUp}); }}}}});
    } else if (shown_->state_id == urnet::SidecarWaitingRemoved) {
      items.push_back(WordsItem("line", Loc("sidecar_state_revoked")));
      AddEntered(items);
    } else if (!shown_->offline) {
      items.push_back({.key = "reading", .part = kit::Read{}});
    }
    if (shown_ && shown_->offline && !restore_.begun) {
      items.push_back(NoteItem("offline", Loc("sidecar_state_offline")));
    }
    // the network was started over from here, and the old device is still there to go back to
    if (shown_ && !restore_.begun && shown_->has_old_device &&
        (shown_->state_id == urnet::SidecarWaitingToBeLetIn || shown_->state_id == urnet::SidecarWaitingLetIn)) {
      items.push_back({.key = "old",
                       .part = kit::Group{{{.key = kTakeBack,
                                            .title = Loc("take_back_title"),
                                            .end = kit::End::Go(),
                                            .press = [this] { context().open({kTakeBack}); }}}}});
    }
    Show(std::move(items));
    page().SetFoot(std::move(foot));
  }

  // Who lets this device in and where, with the number both devices show.
  void AddWho(std::vector<kit::Item>& items) const {
    const WaitSnapshot& now = *shown_;
    const std::string& by = now.by_id;
    if (by == urnet::SidecarWaitingByNobody) {
      items.push_back(WordsItem("line", Loc("waiting_nobody")));
      return;
    }
    // the lines about the code say it
    if (by == urnet::SidecarWaitingByCode) return;
    const bool admin = by == urnet::SidecarWaitingByAdmin;
    const bool device = by == urnet::SidecarWaitingByDevice;
    if (admin) items.push_back(WordsItem("line", Loc("waiting_line_admin")));
    if (device) items.push_back(WordsItem("line", Loc("waiting_line_device")));
    if (now.safety_number.empty()) {
      items.push_back(NoteItem("number-none", Loc("waiting_no_number")));
      return;
    }
    items.push_back(NoteItem("where", admin    ? Loc("waiting_ask_admin")
                                      : device ? Say("waiting_where", InSentence(Loc("settings")),
                                                     InSentence(Loc("other_device_title")))
                                               // not known yet: the number alone
                                               : Loc("team_wait_number")));
    items.push_back({.key = "number", .part = kit::Words{winrt::to_hstring(now.safety_number), kit::WordsUse::Code}});
    if (admin) {
      // a Team's invitation is what this device asks its admins with
      items.push_back({.key = "ask",
                       .part = kit::Actions{.actions = {{.label = Loc("team_ask"),
                                                         .run = [this] { context().open({kTeamAsk}); },
                                                         .plain = true}}}});
    }
    if (!device || now.ur_command.empty()) return;
    items.push_back(NoteItem("or-ur", Loc("waiting_or_ur")));
    items.push_back({.key = "ur", .part = kit::Words{winrt::to_hstring(now.ur_command), kit::WordsUse::Code}});
  }

  void AddEntered(std::vector<kit::Item>& items) const {
    AddSaid(items, "entered", EnteredWords(*shown_), kit::Tone::Neutral);
  }

  // Where the person's recovery code stands, and its field once they ask for it or the page
  // does.
  void AddCode(std::vector<kit::Item>& items, std::vector<kit::Action>& foot) {
    const WaitSnapshot& now = *shown_;
    const bool trying = now.code_id == urnet::SidecarWaitingCodeTrying;
    AddEntered(items);
    if (now.can_look_again) AddLook(items);
    const hstring error = EntryErrorWords(now);
    if (!trying && !now.can_enter_code) {
      AddSaid(items, "error", error, kit::Tone::Danger);
      return;
    }
    if (!opened_ && !trying && !AsksForCode(now)) {
      AddSaid(items, "error", error, kit::Tone::Danger);
      items.push_back({.key = "open",
                       .part = kit::Actions{.actions = {{.label = Loc("recovery_code_use"),
                                                         .run =
                                                             [this] {
                                                               opened_ = true;
                                                               DrawNow();
                                                               FocusItem("code");
                                                             },
                                                         .plain = true}}}});
      return;
    }
    // before it is entered: what it does and when
    if (now.state_id == urnet::SidecarWaitingToBeLetIn) {
      items.push_back(NoteItem("does", now.code_wait_hours == 0 ? Loc("waiting_code_now")
                                                                : Say("waiting_code_after", now.code_wait_hours)));
      if (now.code_needs_admin) items.push_back(NoteItem("admin", Loc("waiting_line_admin")));
    }
    items.push_back({.key = "code",
                     .part = kit::Field{.label = Loc("recovery_code"),
                                        .fill = now.codes_used,
                                        .secret = true,
                                        .enabled = !trying,
                                        .line = error,
                                        .tone = error.empty() ? kit::Tone::Neutral : kit::Tone::Danger,
                                        .edited =
                                            [this](std::string text) {
                                              const bool could = CanEnter();
                                              apikeys::Wipe(typed_);
                                              typed_ = std::move(text);
                                              // the button waits for a word
                                              if (could != CanEnter()) DrawNow();
                                            },
                                        .entered = [this] { Enter(); }}});
    foot.push_back({.label = Loc("continue_txt"), .run = [this] { Enter(); }, .enabled = CanEnter(), .busy = trying});
  }

  // The network asked once more, for a request it shows no answer to.
  void AddLook(std::vector<kit::Item>& items) {
    items.push_back({.key = "look",
                     .part = kit::Actions{.actions = {{.label = Loc("waiting_look_again"),
                                                       .run = [this] { Act([](const Wait& c) { c.lookAgain(); }); },
                                                       .enabled = !shown_->offline,
                                                       .busy = shown_->looking}}}});
    if (shown_->error_id == urnet::SidecarWaitingErrorUnread) {
      AddSaid(items, "look-error", Loc("load_failed"), kit::Tone::Danger);
    }
  }

  bool CanEnter() const {
    return shown_ && !shown_->offline && shown_->can_enter_code &&
           typed_.find_first_not_of(" \t\r\n") != std::string::npos;
  }

  void Enter() {
    if (!CanEnter()) return;
    // the controller copies them
    const auto words = std::make_shared<std::string>(typed_);
    Act([words](const Wait& c) {
      c.enterCode(reinterpret_cast<const uint8_t*>(words->data()), static_cast<int32_t>(words->size()));
      apikeys::Wipe(*words);
    });
  }

  std::optional<WaitSnapshot> shown_;
  // nothing to wait on is to be had, which is not one that is still read
  bool unavailable_ = false;
  // a secret: only this page's memory has it
  std::string typed_;
  // the person asked for the field
  bool opened_ = false;
  RestoreEntry restore_;
  const NetworkWatch network_{host().MakeLoops().main,
                              [this] { Act([](const Wait& c) { c.setOffline(HasNoNetwork()); }); }};
};

// ---- to look at with no account ------------------------------------------------

// Nobody's code: the words of a sentence.
const std::vector<std::string>& SampleWords() {
  static const std::vector<std::string> words = {"these", "are", "only", "sample", "words", "and",
                                                 "they", "open", "nothing", "for", "anybody", "here"};
  return words;
}

SetUpSnapshot SampleSetUp(const char* state) {
  SetUpSnapshot now;
  now.state_id = state;
  now.has_words = now.state_id == urnet::SidecarSetUpWords;
  return now;
}

SetUpSnapshot SampleEnd(const char* code, bool canCreate) {
  SetUpSnapshot now = SampleSetUp(urnet::SidecarSetUpDone);
  now.code_id = code;
  now.can_create_code = canCreate;
  now.code_only = true;
  now.has_words = now.code_id == urnet::SidecarSetUpCodeUnknown;
  return now;
}

WaitSnapshot SampleWait(const char* by) {
  WaitSnapshot now;
  now.state_id = urnet::SidecarWaitingToBeLetIn;
  now.by_id = by;
  now.safety_number = "48213 90675 11820 64902\n37518 20946 85163 72094\n56381 03927 61450 98276";
  now.ur_command = "ur devices approve 0190a1f2-88f1-7a4f-9d10-2f6c1b7e0004";
  now.can_enter_code = true;
  now.code_wait_hours = 72;
  return now;
}

void AddSetUpSamples(Areas& areas) {
  const auto add = [&areas](const char* name, SetUpSnapshot sample, RestoreEntry restore = {}) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = [sample = std::move(sample), restore](const ScreenContext& context) {
                              auto screen = std::make_shared<SetUpScreen>(context);
                              screen->ShowSample(sample);
                              screen->ShowRestore(restore);
                              screen->ShowWords(SampleWords());
                              return screen;
                            }});
  };
  add("set-up", SampleSetUp(urnet::SidecarSetUpIntro));
  areas.AddPreview("set-up-left", {.section = Section::Account, .detail = [](const ScreenContext& context) {
                                     auto screen = std::make_shared<SetUpScreen>(context);
                                     SetUpSnapshot start = SampleSetUp(urnet::SidecarSetUpIntro);
                                     start.own_store = true;
                                     screen->ShowSample(start);
                                     screen->ShowLeft(storage::SampleLeftStorage());
                                     return screen;
                                   }});
  SetUpSnapshot own = SampleSetUp(urnet::SidecarSetUpIntro);
  own.own_store = true;
  own.error_id = urnet::SidecarSetUpErrorPresence;
  add("set-up-free", std::move(own), {.offered = true});
  SetUpSnapshot noUnlock = SampleSetUp(urnet::SidecarSetUpWords);
  noUnlock.error_id = urnet::SidecarSetUpErrorNoUnlock;
  add("set-up-no-unlock", std::move(noUnlock));
  add("set-up-restoring", SampleSetUp(urnet::SidecarSetUpIntro), {.begun = true});
  add("set-up-restore-words", SampleSetUp(urnet::SidecarSetUpIntro), {.begun = true, .needsPerson = true});
  SetUpSnapshot signIn = SampleSetUp(urnet::SidecarSetUpIntro);
  signIn.error_id = urnet::SidecarSetUpErrorSignIn;
  add("set-up-sign-in", std::move(signIn));
  add("set-up-owner", SampleSetUp(urnet::SidecarSetUpOwnerFirst));
  add("set-up-words", SampleSetUp(urnet::SidecarSetUpWords));
  add("set-up-working", SampleSetUp(urnet::SidecarSetUpWorking));
  SetUpSnapshot other = SampleSetUp(urnet::SidecarSetUpOtherFirst);
  other.starter_name = "sam-phone";
  add("set-up-other", std::move(other));
  SetUpSnapshot code = SampleSetUp(urnet::SidecarSetUpWords);
  code.code_only = code.replaces = true;
  add("recovery-code", std::move(code));
  add("recovery-code-none", SampleEnd(urnet::SidecarSetUpCodeNone, true));
  SetUpSnapshot counts = SampleEnd(urnet::SidecarSetUpCodeOn, true);
  counts.code_made_ms = 1'766'000'000'000;
  add("recovery-code-on", std::move(counts));
  add("recovery-code-off", SampleEnd(urnet::SidecarSetUpCodeOff, true));
  add("recovery-code-unknown", SampleEnd(urnet::SidecarSetUpCodeUnknown, false));
  add("recovery-code-approval", SampleEnd(urnet::SidecarSetUpCodeApproval, false));
  // opened again while it waits, with an older one that still works
  SetUpSnapshot waits = SampleEnd(urnet::SidecarSetUpCodeApproval, true);
  waits.replaces = true;
  add("recovery-code-waits", std::move(waits));
}

// What stands over Burner, Bot and Storage before this computer is in the network.
class PlacePreview final : public Screen {
 public:
  PlacePreview(const ScreenContext& context, const DesktopDaemon::View& daemon)
      : Screen(context, Loc("account_storage")) {
    ShowsWithoutSidecar();
    const auto nothing = [](const std::string&) {};
    if (daemon.actionId == kUnlock) unlock_ = std::make_shared<UnlockAsk>([](settings::SecretPtr) {}, [] {});
    Show(HostStateItems(daemon, {.act = nothing, .open = nothing}, unlock_.get()));
  }

 private:
  std::shared_ptr<UnlockAsk> unlock_;
};

void AddPlaceSamples(Areas& areas) {
  const auto add = [&areas](const char* name, const char* state, const char* reason) {
    DesktopDaemon::View daemon;
    daemon.state = "ready";
    daemon.networkState = state;
    daemon.networkReason = reason;
    areas.AddPreview(name, {.section = Section::Account, .detail = [daemon](const ScreenContext& context) {
                              return std::make_shared<PlacePreview>(context, daemon);
                            }});
  };
  add("place-set-up", "set_up", "");
  add("place-setting-up", "set_up", "asked");
  add("place-waiting", "waiting", urnet::SidecarWaitingByDevice);
  add("place-removed", "waiting", urnet::SidecarWaitingRemoved);
  DesktopDaemon::View lost;
  lost.state = "unavailable";
  lost.reasonId = urnet::SidecarDaemonReasonKeystoreLost;
  areas.AddPreview("place-lost-keys", {.section = Section::Account, .detail = [lost](const ScreenContext& context) {
                                         return std::make_shared<PlacePreview>(context, lost);
                                       }});
  DesktopDaemon::View unpaid;
  unpaid.state = "unavailable";
  unpaid.reasonId = "not_paired";
  unpaid.actionId = "pair";
  unpaid.actionErrorId = std::string(kTeamUnpaid);
  const auto addLocked = [&areas](const char* name, bool passNeeded, const char* busy, const char* error,
                                  int64_t retryAtMillis = 0) {
    DesktopDaemon::View locked;
    locked.state = "unavailable";
    locked.reasonId = urnet::SidecarDaemonReasonLocked;
    locked.actionId = std::string(kUnlock);
    locked.passNeeded = passNeeded;
    locked.busyId = busy;
    locked.actionErrorId = error;
    locked.retryAtMillis = retryAtMillis;
    areas.AddPreview(name, {.section = Section::Account, .detail = [locked](const ScreenContext& context) {
                              return std::make_shared<PlacePreview>(context, locked);
                            }});
  };
  addLocked("place-locked", false, "", "");
  addLocked("place-locked-still", false, "", urnet::SidecarDaemonErrorStillLocked);
  addLocked("place-locked-busy", false, urnet::SidecarDaemonActionUnlock, "");
  addLocked("place-locked-pass", true, "", "");
  addLocked("place-locked-pass-wrong", true, "", urnet::SidecarDaemonErrorWrongPass);
  addLocked("place-locked-pass-wait", true, "", urnet::SidecarDaemonErrorTooManyTries,
            (static_cast<int64_t>(std::time(nullptr)) + 600) * 1000);
  areas.AddPreview("team-unpaid-buy", {.section = Section::Account, .detail = [unpaid](const ScreenContext& context) {
                                           return std::make_shared<PlacePreview>(context, unpaid);
                                         }});
}

void AddWaitingSamples(Areas& areas) {
  const auto add = [&areas](const char* name, WaitSnapshot sample) {
    areas.AddPreview(name,
                     {.section = Section::Account, .detail = MakesSample<WaitingScreen>(std::move(sample))});
  };
  add("waiting", SampleWait(urnet::SidecarWaitingByDevice));
  WaitSnapshot old = SampleWait(urnet::SidecarWaitingByDevice);
  old.has_old_device = true;
  add("waiting-old", std::move(old));
  add("waiting-admin", SampleWait(urnet::SidecarWaitingByAdmin));
  add("waiting-code", SampleWait(urnet::SidecarWaitingByCode));
  WaitSnapshot nobody = SampleWait(urnet::SidecarWaitingByNobody);
  nobody.can_enter_code = false;
  add("waiting-nobody", std::move(nobody));
  WaitSnapshot wrong = SampleWait(urnet::SidecarWaitingByCode);
  wrong.error_id = urnet::SidecarWaitingErrorWords;
  wrong.code_word_position = 7;
  add("waiting-code-wrong", std::move(wrong));
  WaitSnapshot counts = SampleWait(urnet::SidecarWaitingByDevice);
  counts.can_enter_code = false;
  counts.code_id = urnet::SidecarWaitingCodeCountsByHolder;
  counts.code_at_millis = 1'766'000'000'000;
  counts.code_until_millis = 1'766'400'000'000;
  add("waiting-code-counts", std::move(counts));
  WaitSnapshot signature = SampleWait(urnet::SidecarWaitingByDevice);
  signature.can_enter_code = false;
  signature.code_id = urnet::SidecarWaitingCodeSignature;
  add("waiting-code-signature", std::move(signature));
  WaitSnapshot expired = SampleWait(urnet::SidecarWaitingByDevice);
  expired.code_id = urnet::SidecarWaitingCodeExpired;
  expired.can_look_again = true;
  expired.error_id = urnet::SidecarWaitingErrorUnread;
  add("waiting-code-expired", std::move(expired));
  WaitSnapshot again = SampleWait("");
  again.state_id = urnet::SidecarWaitingLetIn;
  again.code_id = urnet::SidecarWaitingCodeAgain;
  add("waiting-code-again", std::move(again));
}

}  // namespace

void AddSetUp(Areas& areas) {
  areas.AddScreen(kSetUp, MakesScreen<SetUpScreen>());
  areas.AddScreen(kWaiting, MakesScreen<WaitingScreen>());
  // in a network that runs it is the page of a later code; Settings' row shows as soon as a
  // screen has its id
  areas.AddScreen(kRecoveryCode, MakesScreen<SetUpScreen>());
  AddSetUpSamples(areas);
  AddWaitingSamples(areas);
  AddPlaceSamples(areas);
}

}  // namespace urnw::sidecar::account
