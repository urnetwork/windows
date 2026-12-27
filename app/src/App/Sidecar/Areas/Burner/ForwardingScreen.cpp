// Forwarding (Mail tools > Forwarding): copies of new mail go to one address outside the
// network, once a code from there was typed here. Which mail goes on, and what may be done
// now, is the sdk's. No copy starts to go anywhere without the question before it.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"
#include "Sidecar/Areas/Burner/OutgoingRules.h"
#include "Sidecar/Core/TypedText.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

using Forwarding = urnet::SidecarMailForwardingViewController;
using ForwardingSnapshot = urnet::SidecarMailForwardingSnapshot;

// The words are kept without the sdk (OutgoingRules.h), and may not come apart from its ids.
static_assert(ReplyCategoryKey(urnet::SidecarMailReplyCategoryPaused) &&
              ReplyCategoryKey(urnet::SidecarMailReplyCategoryEnded) &&
              ReplyCategoryKey(urnet::SidecarMailComposeStateCategoryPaused) &&
              ReplyCategoryKey(urnet::SidecarMailComposeStateCategoryEnded));
static_assert(ForwardingKey(urnet::SidecarMailForwardingOff) && ForwardingKey(urnet::SidecarMailForwardingOn) &&
              ForwardingKey(urnet::SidecarMailForwardingPaused));
static_assert(std::string_view(ForwardingPausedKey(urnet::SidecarMailForwardingStopped)) !=
              ForwardingPausedKey(urnet::SidecarMailForwardingRefused));
static_assert(IsAboutCode(urnet::SidecarMailForwardingTaskConfirm) && IsAboutCode(urnet::SidecarMailForwardingTaskDrop));
constexpr bool IsForwardingRefusal(const char* errorId) {
  return std::string_view(ForwardingRefusalKey(errorId)).starts_with("burner_forwarding_error_");
}
static_assert(IsForwardingRefusal(urnet::SidecarMailErrorForwardAddress) &&
              IsForwardingRefusal(urnet::SidecarMailErrorForwardCode) &&
              IsForwardingRefusal(urnet::SidecarMailErrorForwardNoCode) &&
              IsForwardingRefusal(urnet::SidecarMailErrorForwardSource) &&
              IsForwardingRefusal(urnet::SidecarMailErrorForwardNotSent));

std::wstring Count(int64_t count) { return std::wstring{CountText(count)}; }

class ForwardingScreen final : public ControllerScreen<Forwarding, ForwardingSnapshot> {
 public:
  explicit ForwardingScreen(const ScreenContext& context) : ControllerScreen(context, Loc("burner_forwarding")) {
    SetBody(body_.root());
  }

  void Connect() {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openMailForwardingViewController(api); });
  }

  void Draw(const ForwardingSnapshot* snapshot) override {
    const bool drawn = HasContent(held_);
    held_ = snapshot ? *snapshot : ForwardingSnapshot{};
    // every snapshot is taken, for its list is only what changed
    sources_.Take(held_.list, held_.sources);
    if (snapshot) {
      address_.Take(held_.address);
    } else {
      address_.Clear();
    }
    const bool sent = TakeCode();
    DropQuestion();
    Redraw();
    // it was asked for here, and is typed next
    if (sent && drawn) page_->Focus("code");
  }

 private:
  // Another code is typed anew: nothing of the last one stands in its field.
  bool TakeCode() {
    const std::string codeOf =
        held_.code_to.empty() ? std::string{} : JoinParts({held_.code_to, std::to_string(held_.code_expires_millis)});
    if (codeOf == codeOf_) return false;
    codeOf_ = codeOf;
    code_.clear();
    ++codeFill_;
    return !codeOf_.empty();
  }

  void Redraw() {
    ShowsSecret(!code_.empty());
    ReadWords words;
    words.empty = Localized("burner_unavailable");
    words.failed = Localized("load_failed");
    std::vector<kit::Item> items{{.key = "line", .part = kit::Note{Loc("burner_forwarding_line")}},
                                 {.key = "spam", .part = kit::Note{Loc("burner_forwarding_spam")}},
                                 PartReadItem("read", held_.read, words)};
    if (HasContent(held_)) {
      AddState(items);
      AddCode(items);
      AddAddress(items);
      AddSources(items);
    }
    page_->Show(std::move(items));
    DrawFoot();
  }

  bool Runs(const char* taskKind) const { return IsRunning(held_.task) && held_.task_kind == taskKind; }
  hstring TaskWords() const { return TaskText(held_.task, ForwardingRefusalKey, "burner_group_write_unknown"); }

  // Where copies go now, how many went today, or why none do, and the way to end it.
  void AddState(std::vector<kit::Item>& items) {
    const bool on = held_.state_id == urnet::SidecarMailForwardingOn;
    if (on || held_.state_id == urnet::SidecarMailForwardingPaused) {
      const std::wstring to = InSentence(held_.to);
      kit::Row row{.key = "to", .title = Say("burner_forwarding_to", to), .whole = true};
      if (on) row.supporting = Say("burner_forwarding_today", Count(held_.today_count), Count(held_.limit_count));
      items.push_back({.key = "state", .part = kit::Group{{std::move(row)}}});
      if (!on) {
        AddSaid(items, "paused", Say(ForwardingPausedKey(held_.paused_reason_id), to), kit::Tone::Caution);
      } else if (0 < held_.left_count) {
        AddSaid(items, "left", Say("burner_forwarding_left", Count(held_.left_count)), kit::Tone::Caution);
      }
    }
    const bool ending = Runs(urnet::SidecarMailForwardingTaskTurnOff);
    if (!held_.can_turn_off && !ending) return;
    items.push_back({.key = "turn-off",
                     .part = kit::Actions{{{.label = Loc("burner_forwarding_turn_off"),
                                            .run = [this] { Act([](const Forwarding& c) { c.turnOff(); }); },
                                            .danger = true,
                                            .busy = ending}}}});
  }

  // The code that the address was sent. It is typed here, goes to the controller, and is
  // kept nowhere.
  void AddCode(std::vector<kit::Item>& items) {
    if (held_.code_to.empty()) return;
    items.push_back({.key = "code-sent", .part = kit::Note{Say("burner_forwarding_code_sent", InSentence(held_.code_to))}});
    items.push_back({.key = "code",
                     .part = kit::Field{.label = Loc("code"),
                                        .fill = codeFill_,
                                        .enabled = !IsRunning(held_.task),
                                        .exact = true,
                                        .keys = kit::Keys::Digits,
                                        .edited =
                                            [this](std::string code) {
                                              const bool before = code_.empty();
                                              code_ = std::move(code);
                                              // Save follows whether there is anything to send
                                              if (code_.empty() != before) Redraw();
                                            },
                                        .entered = [this] { Confirm(); }}});
    if (IsAboutCode(held_.task_kind)) AddSaid(items, "code-said", TaskWords(), kit::Tone::Caution);
    if (held_.tries_left < kCodeTryCount) {
      items.push_back({.key = "tries", .part = kit::Note{Say("burner_forwarding_tries", Count(held_.tries_left))}});
    }
    const bool confirming = Runs(urnet::SidecarMailForwardingTaskConfirm);
    const bool dropping = Runs(urnet::SidecarMailForwardingTaskDrop);
    items.push_back({.key = "code-acts",
                     .part = kit::Actions{{{.label = Loc("save"),
                                            .run = [this] { Confirm(); },
                                            .enabled = (held_.can_confirm && !code_.empty()) || confirming,
                                            .busy = confirming},
                                           {.label = Loc("burner_forwarding_drop_code"),
                                            .run = [this] { Act([](const Forwarding& c) { c.dropCode(); }); },
                                            .enabled = held_.can_confirm || dropping,
                                            .busy = dropping}}}});
  }

  void Confirm() {
    if (!held_.can_confirm || code_.empty()) return;
    Act([code = code_](const Forwarding& c) { c.confirm(code); });
  }

  void AddAddress(std::vector<kit::Item>& items) {
    items.push_back({.key = "address",
                     .part = kit::Field{.label = Loc("burner_forwarding_address"),
                                        .text = winrt::to_hstring(address_.text()),
                                        .fill = address_.fill(),
                                        .enabled = !IsRunning(held_.task),
                                        .line = held_.address_invalid ? Loc("burner_forwarding_error_address") : hstring{},
                                        .tone = held_.address_invalid ? kit::Tone::Danger : kit::Tone::Neutral,
                                        .exact = true,
                                        .keys = kit::Keys::Address,
                                        .edited = [this](std::string text) {
                                          address_.Typed(text);
                                          Act([text](const Forwarding& c) { c.editAddress(text); });
                                        }}});
  }

  void AddSources(std::vector<kit::Item>& items) {
    items.push_back({.key = "sources-title", .part = kit::SectionTitle{.text = Loc("burner_forwarding_sources")}});
    if (held_.can_search) {
      items.push_back({.key = "search",
                       .part = kit::Search{.name = Loc("burner_search_title"),
                                           .query = winrt::to_hstring(held_.query),
                                           .changed = [this](std::string query) {
                                             Act([query](const Forwarding& c) { c.search(query); });
                                           }}});
    }
    std::vector<kit::Row> rows;
    // the addresses, then the categories: the sdk's own order
    for (const auto& source : sources_.rows()) {
      const hstring name = NameText(source->name);
      const hstring address = AddressText(source->address);
      rows.push_back({.key = "source:" + source->key,
                      .title = name.empty() ? address : name,
                      .supporting = name.empty() ? hstring{} : address,
                      .end = kit::End::Switch(source->on,
                                              [this, key = source->key](bool on) {
                                                Act([key, on](const Forwarding& c) { c.setSource(key, on); });
                                              }),
                      .enabled = !IsRunning(held_.task)});
    }
    if (!rows.empty()) items.push_back({.key = "sources", .part = kit::Group{std::move(rows)}});
    AddMore(items, "more", sources_.end(), [this] { Act([](const Forwarding& c) { c.loadMore(); }); });
  }

  // Send code, or Save for another choice of the mail alone, and over it what the last act
  // came to.
  void DrawFoot() {
    if (!HasContent(held_)) {
      page().SetFoot({});
      body_.SetFoot(nullptr, true);
      return;
    }
    const bool saving = Runs(urnet::SidecarMailForwardingTaskSave);
    const bool sending = Runs(urnet::SidecarMailForwardingTaskSendCode);
    if (held_.can_save || saving) {
      page().SetFoot({{.label = Loc("save"), .run = [this] { AskToSave(); }, .busy = saving}});
    } else {
      page().SetFoot({{.label = Loc("burner_forwarding_send_code"),
                       .run = [this] { AskToSendCode(); },
                       .enabled = held_.can_send_code || sending,
                       .busy = sending}});
    }
    std::vector<kit::Item> said;
    if (held_.code_to.empty() || !IsAboutCode(held_.task_kind)) AddSaid(said, "said", TaskWords(), kit::Tone::Caution);
    body_.SetFoot(said.empty() ? nullptr : said_->root(), true);
    said_->Show(std::move(said));
  }

  // ---- the question, without which nothing goes out ----

  void AskToSendCode() {
    sends_ = true;
    AskAbout(address_.text(), [](const Forwarding& c) { c.sendCode(); });
  }
  void AskToSave() {
    sends_ = false;
    AskAbout(held_.to, [](const Forwarding& c) { c.save(); });
  }

  // Whoever reads that mailbox can read the copies, so the address stands in the question.
  void AskAbout(const std::string& address, std::function<void(const Forwarding&)> act) {
    asked_ = address;
    question_ = Ask({.title = Say("burner_forwarding_ask", InSentence(address)),
                     .text = Loc("burner_forwarding_ask_line"),
                     .action = {.label = Loc("settings_confirm_do"), .run = [this, act = std::move(act)] { Act(act); }}});
  }

  // A yes is for the address that was asked about: with another one the person is asked
  // again.
  void DropQuestion() {
    const auto question = question_.get();
    if (!question) return;
    if (sends_ ? held_.can_send_code && address_.text() == asked_ : held_.can_save && held_.to == asked_) return;
    question_ = nullptr;
    question.Hide();
  }

  ForwardingSnapshot held_;
  HeldList<urnet::SidecarMailForwardingSource> sources_;
  TypedText address_;
  // the code as it is typed, and which one its field is for
  std::string code_;
  std::string codeOf_;
  int64_t codeFill_ = 0;
  // the open question: the address in it, and whether a code goes there
  winrt::weak_ref<winrt::Microsoft::UI::Xaml::Controls::ContentDialog> question_;
  std::string asked_;
  bool sends_ = false;

  const std::shared_ptr<kit::Column> page_ = kit::Column::Make();
  FootedBody body_{page_->root()};
  const std::shared_ptr<kit::Column> said_ = kit::Column::MakeHead();
};

}  // namespace

ScreenPtr MakeForwarding(const ScreenContext& context) {
  auto screen = std::make_shared<ForwardingScreen>(context);
  screen->Connect();
  return screen;
}

ScreenPtr PreviewForwarding(const ScreenContext& context, const std::string& forwarding) {
  auto screen = std::make_shared<ForwardingScreen>(context);
  screen->ShowSample(SnapshotOf<ForwardingSnapshot>(forwarding).value_or(ForwardingSnapshot{}));
  return screen;
}

}  // namespace urnw::sidecar::burner
