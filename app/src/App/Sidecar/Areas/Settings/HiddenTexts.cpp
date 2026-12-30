// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/HiddenTexts.h"

#include <utility>

#include <winrt/Microsoft.UI.Dispatching.h>

#include "Sidecar/Areas/Settings/Settings.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::settings {

using kit::hstring;

namespace {

namespace dispatching = winrt::Microsoft::UI::Dispatching;

using Entry = urnet::SidecarHiddenTextsRow;

// What the two answers of an entry do, with what the person had before them.
struct Answers {
  std::function<void(const std::string& key, const std::string& review)> keepErased;
  std::function<void(const std::string& key, const std::string& review)> showAgain;
};

bool Waits(const std::optional<HiddenTextsSnapshot>& now) {
  return now && now->read && now->read->state == urnet::SidecarReadContent;
}

// Why nothing was done.
hstring RefusedWords(const std::string& id) {
  if (id == urnet::SidecarHiddenTextsErrorDevice) return Loc("hidden_texts_other_device");
  if (id == urnet::SidecarHiddenTextsErrorNotAdmin) return Loc("record_erase_error_not_admin");
  if (id == urnet::SidecarHiddenTextsErrorNotConfirmed) return Loc("record_erase_error_not_confirmed");
  // a vault or a storage that can't be used now
  const hstring storage = StorageWords(id, {});
  return storage.empty() ? Loc("connections_refused") : storage;
}

// How the last answer went.
hstring Notice(const HiddenTextsSnapshot& now) {
  const std::string& id = now.notice_id;
  if (id.empty()) return {};
  if (id == urnet::SidecarHiddenTextsNoticeErased) return Loc("hidden_texts_erased");
  if (id == urnet::SidecarHiddenTextsNoticeShown) return Loc("hidden_texts_shown");
  if (id == urnet::SidecarHiddenTextsNoticeShownLater) return Loc("hidden_texts_shown_later");
  if (id == urnet::SidecarHiddenTextsNoticeChanged) return Loc("hidden_texts_changed");
  if (id == urnet::SidecarHiddenTextsNoticeRefused) return RefusedWords(now.notice_error_id);
  return Loc("connections_check");
}

// One removed device: how much of it, and the two answers, which have the same weight.
// Neither is chosen ahead.
void AddEntry(std::vector<kit::Item>& items, const HiddenTextsSnapshot& now, const Entry& row, const Answers& answers) {
  const std::string& key = row.key;
  const bool one = now.one_message;
  const hstring name = row.device_name.empty() ? FactsLine({Loc("remote_harnesses_unnamed"), NameText(row.short_id)})
                                               : NameText(row.device_name);
  items.push_back({.key = key + "-title", .part = kit::SectionTitle{name}});
  if (!one) {
    const hstring of = 0 < row.conversation_count
                           ? SayCount("hidden_texts_conversations", row.conversation_count, row.conversation_count)
                           : Loc("hidden_texts_notes");
    items.push_back({.key = key + "-of", .part = kit::Note{of}});
  }
  const bool free = now.act_id.empty();
  const auto acts = [&](const char* id) { return now.act_key == key && now.act_id == id; };
  std::vector<kit::Action> both{
      {.label = Loc(one ? "hidden_texts_keep_erased_one" : "hidden_texts_keep_erased"),
       .run = [run = answers.keepErased, key, review = row.review] { run(key, review); },
       .enabled = free,
       .busy = acts(urnet::SidecarHiddenTextsActErase)}};
  if (now.can_show) {
    both.push_back({.label = Loc(one ? "hidden_texts_show_one" : "hidden_texts_show"),
                    .run = [run = answers.showAgain, key, review = row.review] { run(key, review); },
                    .enabled = free,
                    .busy = acts(urnet::SidecarHiddenTextsActShow)});
  }
  items.push_back({.key = key + "-answers", .part = kit::Actions{.actions = std::move(both), .equal = true}});
  if (!now.can_show) {
    items.push_back({.key = key + "-elsewhere", .part = kit::Note{Loc("hidden_texts_other_device")}});
  }
}

// Before what is hidden goes for good. Cancel has the focus.
kit::Question EraseQuestion(std::function<void()> yes) {
  return {.title = Loc("hidden_texts_erase_title"),
          .text = Loc("hidden_texts_erase_body"),
          .action = {.label = Loc("hidden_texts_erase"), .run = std::move(yes), .danger = true}};
}

class HiddenTextsScreen final : public ControllerScreen<HiddenTexts, HiddenTextsSnapshot> {
 public:
  explicit HiddenTextsScreen(const ScreenContext& context) : ControllerScreen(context, Loc("hidden_texts_title")) {
    Open(OpenHiddenTexts);
  }

 protected:
  void Draw(const HiddenTextsSnapshot* snapshot) override {
    std::vector<kit::Item> items;
    const hstring notice = snapshot ? Notice(*snapshot) : hstring{};
    const bool none = snapshot && snapshot->read && snapshot->read->state == urnet::SidecarReadEmpty;
    if (none && notice.empty()) {
      // answered somewhere else: there is nothing to stay for
      Leave();
      return;
    }
    if (!notice.empty()) {
      // the last of them stays until the person leaves
      std::optional<kit::Action> dismiss;
      if (!none) {
        dismiss = kit::Action{.label = Loc("dismiss"), .run = [this] {
                                Act([](const HiddenTexts& c) { c.dismissNotice(); });
                              }};
      }
      items.push_back(MessageItem("notice", notice, std::move(dismiss)));
    }
    if (!none) {
      items.push_back(ReadItem(snapshot, {.failed = std::wstring(Loc("hidden_texts_failed"))}));
    }
    if (snapshot && HasContent(*snapshot)) {
      items.push_back({.key = "intro", .part = kit::Note{Loc("hidden_texts_intro")}});
      const Answers answers{.keepErased = [this](const std::string& key,
                                                 const std::string& review) { AskToErase(key, review); },
                            .showAgain =
                                [this](const std::string& key, const std::string& review) {
                                  Act([key, review](const HiddenTexts& c) { c.showAgain(key, review); });
                                }};
      for (const Entry& row : ValuesOf(snapshot->rows)) AddEntry(items, *snapshot, row, answers);
    }
    Show(std::move(items));
  }

 private:
  // `review` is what the person had before them as they pressed.
  void AskToErase(const std::string& key, const std::string& review) {
    Ask(EraseQuestion([this, key, review] {
      Act([key, review](const HiddenTexts& c) { c.keepErased(key, review); });
    }));
  }

  void Leave() {
    if (std::exchange(left_, true)) return;
    root().DispatcherQueue().TryEnqueue([back = context().back] {
      if (back) back();
    });
  }

  bool left_ = false;
};

}  // namespace

HiddenTexts OpenHiddenTexts(const urnet::Sidecar& sidecar, const urnet::Api& api) {
  return sidecar.openHiddenTextsViewController(api, "");
}

std::optional<kit::Row> HiddenTextsRow(const std::optional<HiddenTextsSnapshot>& now, std::function<void()> open) {
  if (!Waits(now)) return std::nullopt;
  return kit::Row{.key = kHiddenTexts,
                  .title = Loc("hidden_texts_title"),
                  .whole = true,
                  .end = kit::End::Go(),
                  .press = std::move(open)};
}

void AddHiddenTextsRow(std::vector<kit::Item>& items, const std::optional<HiddenTextsSnapshot>& now,
                       std::function<void()> open, std::function<void()> retry) {
  if (std::optional<kit::Row> row = HiddenTextsRow(now, open)) {
    items.push_back({.key = kHiddenTexts, .part = kit::Group{{std::move(*row)}}});
  } else if (now && now->read && now->read->state == urnet::SidecarReadFailed) {
    items.push_back({.key = kHiddenTexts,
                     .part = kit::Group{{{.key = kHiddenTexts,
                                          .title = Loc("hidden_texts_title"),
                                          .whole = true,
                                          .supporting = Loc("hidden_texts_failed"),
                                          .end = kit::End::Act({.label = Loc("try_again"), .run = std::move(retry)})}}}});
  }
}

// ---- the sheet of one message ----

HiddenTextsSheet::HiddenTextsSheet(kit::FrameworkElement over, const ScreenContext& context, Holds holds, Asks asks,
                                   std::function<void()> answered)
    : over_(std::move(over)),
      context_(context),
      holds_(std::move(holds)),
      asks_(std::move(asks)),
      answered_(std::move(answered)) {}

void HiddenTextsSheet::Open(const std::string& entryIds) {
  // "" would ask about everything
  if (entryIds.empty()) return;
  entryIds_->Set(entryIds);
  shown_.reset();
  open_ = true;
  asking_ = false;
  const auto open = [ids = entryIds_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
    return sidecar.openHiddenTextsViewController(api, ids->Get());
  };
  if (!holder_) {
    holder_ = &holds_(open, [this](const HiddenTextsSnapshot* snapshot) { Draw(snapshot); });
  } else if (const auto attached = context_.host.attached()) {
    holder_->Open([attached, open]() -> HiddenTexts { return open(attached->sidecar, *attached->api); });
  }
  ShowSheet();
}

void HiddenTextsSheet::ShowSample(const HiddenTextsSnapshot& sample) {
  open_ = true;
  Draw(&sample);
}

void HiddenTextsSheet::Draw(const HiddenTextsSnapshot* snapshot) {
  if (!open_) return;
  shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
  if (asking_) return;
  const std::string notice = shown_ ? shown_->notice_id : std::string();
  const bool answered =
      notice == urnet::SidecarHiddenTextsNoticeErased || notice == urnet::SidecarHiddenTextsNoticeShown;
  // or somewhere else, with nothing to say
  const bool gone = notice.empty() && shown_ && shown_->read && shown_->read->state == urnet::SidecarReadEmpty;
  if (answered || gone) {
    open_ = false;
    sheet_.Close();
    if (answered_) answered_();
    return;
  }
  ShowSheet();
}

void HiddenTextsSheet::ShowSheet() {
  std::vector<kit::Item> items;
  if (shown_) {
    if (const hstring notice = Notice(*shown_); !notice.empty()) {
      items.push_back(MessageItem("notice", notice, kit::Action{.label = Loc("dismiss"), .run = [this] {
                                                                  Act([](const HiddenTexts& c) { c.dismissNotice(); });
                                                                }}));
    }
  }
  const std::string state = shown_ && shown_->read ? shown_->read->state : std::string();
  if (state == urnet::SidecarReadContent) {
    items.push_back({.key = "intro", .part = kit::Note{Loc("hidden_texts_intro")}});
    const Answers answers{.keepErased = [this](const std::string& key,
                                               const std::string& review) { AskToErase(key, review); },
                          .showAgain =
                              [this](const std::string& key, const std::string& review) {
                                Act([key, review](const HiddenTexts& c) { c.showAgain(key, review); });
                              }};
    for (const Entry& row : ValuesOf(shown_->rows)) AddEntry(items, *shown_, row, answers);
  } else if (state != urnet::SidecarReadEmpty) {
    items.push_back(
        {.key = "read",
         .part = kit::Read{.view = ViewOfRead(shown_ ? shown_->read : std::nullopt,
                                              {.failed = std::wstring(Loc("hidden_texts_failed"))}),
                           .retry = [this] { Act([](const HiddenTexts& c) { c.refresh(); }); }}});
  }
  sheet_.Show(over_, context_, Loc("hidden_texts_title"), std::move(items), {}, [this] { open_ = false; });
}

// The window shows one dialog at a time: the question takes the sheet's place, and the
// sheet is back once it is answered.
void HiddenTextsSheet::AskToErase(const std::string& key, const std::string& review) {
  asking_ = true;
  sheet_.Close([this, key, review] {
    const auto back = [this, alive = std::weak_ptr<bool>(alive_)] {
      if (!alive.lock() || !std::exchange(asking_, false) || !open_) return;
      ShowSheet();
    };
    const auto question = asks_(EraseQuestion([this, key, review] {
      Act([key, review](const HiddenTexts& c) { c.keepErased(key, review); });
    }));
    if (const auto dialog = question.get()) {
      dialog.Closed([queue = over_.DispatcherQueue(), back](const auto&, const auto&) {
        // the window counts the question as open until this turn is over
        queue.TryEnqueue(dispatching::DispatcherQueuePriority::Low, back);
      });
    }
  });
}

void HiddenTextsSheet::Act(std::function<void(const HiddenTexts&)> act) {
  if (holder_) holder_->Act(std::move(act));
}

// ---- its previews ----

HiddenTextsSnapshot SampleHiddenTexts() {
  HiddenTextsSnapshot now;
  now.read = SampleRead("content");
  now.can_show = true;
  Entry phone;
  phone.key = "1";
  phone.device_name = "old-phone";
  phone.conversation_count = 3;
  phone.entry_count = 40;
  phone.review = "r1";
  Entry unnamed;
  unnamed.key = "2";
  unnamed.short_id = "3f2a91c0";
  unnamed.entry_count = 2;
  unnamed.review = "r2";
  now.rows = urnet::SidecarHiddenTextsRowList{phone, unnamed};
  return now;
}

void AddHiddenTextsPage(Areas& areas) {
  areas.AddScreen(kHiddenTexts, MakesScreen<HiddenTextsScreen>());
  const auto add = [&areas](const char* name, const HiddenTextsSnapshot& sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<HiddenTextsScreen>(sample),
                            .at = {{kHiddenTexts, ""}}});
  };
  HiddenTextsSnapshot now = SampleHiddenTexts();
  add("hidden-texts", now);
  HiddenTextsSnapshot showing = now;
  showing.act_id = urnet::SidecarHiddenTextsActShow;
  showing.act_key = "1";
  add("hidden-texts-showing", showing);
  HiddenTextsSnapshot elsewhere = now;
  elsewhere.can_show = false;
  add("hidden-texts-other-device", elsewhere);
  now.notice_id = urnet::SidecarHiddenTextsNoticeChanged;
  now.notice_name = "old-phone";
  add("hidden-texts-changed", now);
  HiddenTextsSnapshot failed;
  failed.read = SampleRead("failed", "none", true);
  add("hidden-texts-failed", failed);
}

}  // namespace urnw::sidecar::settings
