// Automatic approvals: whether this device has the check, whether it may approve for the
// person, and what it decided. Turning it on shows its disclosure whole first.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/ApprovalParts.h"
#include "Sidecar/Areas/Settings/AskedPage.h"
#include "Sidecar/Areas/Settings/DisclosureText.h"
#include "Sidecar/Areas/Settings/Settings.h"
#include "Sidecar/Core/AutoApprovalWords.h"

namespace urnw::sidecar::settings {
namespace {

using Controller = urnet::SidecarAutoApprovalsViewController;
using Snapshot = urnet::SidecarAutoApprovalsSnapshot;
using Check = urnet::SidecarSafetyCheckState;
using Decided = urnet::SidecarAutoApprovalRow;
using kit::hstring;

hstring Notice(const std::string& id) {
  // the row says it itself
  if (id.empty() || id == urnet::SidecarAutoApprovalsNoticeMarked) return {};
  if (id == urnet::SidecarAutoApprovalsNoticeMarkFailed) return Loc("auto_approvals_mark_failed");
  return id == urnet::SidecarAutoApprovalsNoticeChanged ? Loc("settings_auto_approval_review_changed")
                                                        : Loc("settings_auto_approval_check_result");
}

hstring TitleOf(const Decided& decided) {
  const DecidedKey words = AutoApprovalKey(decided.outcome_id, decided.kind_id, !decided.place_text.empty());
  return words.takesPlace ? Say(words.key, InSentence(decided.place_text)) : Say(words.key);
}

// Where the check stands on this device, with the one thing that helps.
void AddCheck(std::vector<kit::Item>& items, const Check& check, std::function<void()> get,
              std::function<void()> cancel) {
  const std::string& state = check.state_id;
  if (state == urnet::SidecarSafetyCheckGetting) {
    items.push_back(
        {.key = "check-getting",
         .part = kit::ProgressLines{.progress = kit::ProgressOfCount(check.done_byte_count, 0, check.byte_count),
                                    .words = Say("auto_approvals_check_getting", SizeInSentence(check.done_byte_count),
                                                 SizeInSentence(check.byte_count))}});
    if (check.can_cancel) {
      items.push_back(
          {.key = "check-cancel",
           .part = kit::Actions{.actions = {{.label = Loc("cancel"), .run = std::move(cancel), .plain = true}}}});
    }
    return;
  }
  const char* reason = SafetyCheckReasonKey(check.reason_id);
  kit::Row row{.key = "check", .whole = true, .supporting = reason ? Loc(reason) : hstring{}};
  hstring again = Loc("auto_approvals_check_get");
  if (state == urnet::SidecarSafetyCheckReady) {
    row.title = Loc("auto_approvals_check_ready");
    row.supporting = check.model_name.empty()
                         ? hstring{}
                         : Say("auto_approvals_check_model", InSentence(check.model_name),
                               InSentence(check.publisher_name), InSentence(check.license_name));
  } else if (state == urnet::SidecarSafetyCheckNeeded) {
    row.title = Say("auto_approvals_check_needed", SizeInSentence(check.byte_count));
  } else if (state == urnet::SidecarSafetyCheckFailed) {
    row.title = Loc("auto_approvals_check_failed");
    again = Loc("try_again");
  } else if (state == urnet::SidecarSafetyCheckNone) {
    row.title = Loc("auto_approvals_check_none");
  } else {
    return;
  }
  row.says = row.title;
  if (check.can_get) row.end = kit::End::Act({.label = again, .run = std::move(get)});
  items.push_back({.key = "check", .part = kit::Group{{std::move(row)}}});
}

class AutoApprovalsScreen final : public ListScreen<Controller, Snapshot, Decided> {
 public:
  explicit AutoApprovalsScreen(const ScreenContext& context)
      : ListScreen(context, Loc("settings_auto_approval_title"), Loc("auto_approvals_history_failed"),
                   {.row = [this](const Decided& decided) { return RowOf(decided); }}) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openAutoApprovalsViewController(api);
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    const bool reviews = snapshot && snapshot->review && snapshot->review->disclosure;
    std::vector<kit::Item> head;
    if (snapshot && !reviews) AddNotice(head, *snapshot);
    head.push_back(ReadItem(snapshot, {.failed = std::wstring(Loc("auto_approvals_failed"))}));
    if (snapshot && HasContent(*snapshot)) {
      AddModes(head, *snapshot);
      AddHistory(head, *snapshot);
    }
    list().ShowHead(std::move(head));
    if (snapshot) list().Show(snapshot->history, snapshot->rows);
    now_ = snapshot ? std::optional<Snapshot>(*snapshot) : std::nullopt;
    if (reviews) {
      opened_.clear();
      ShowReview(*snapshot, *snapshot->review);
    } else {
      review_ = nullptr;
      DrawOpened();
    }
  }

 private:
  kit::Row RowOf(const Decided& decided) {
    const auto reasons = ApprovalNoteTexts(decided.reasons);
    return {.key = decided.key,
            .title = TitleOf(decided),
            // why it was left to the person counts more than where
            .supporting = decided.outcome_id == urnet::SidecarAutoApprovalAsked && !reasons.empty()
                              ? reasons.front()
                              : FactsLine({AgoText(decided.at_millis), NameText(decided.device_name)}),
            .end = kit::End::Go(),
            .press = [this, key = decided.key] {
              opened_ = key;
              DrawOpened();
            }};
  }

  // One that the check decided, on a page of its own.
  void DrawOpened() {
    const Decided* decided = opened_.empty() ? nullptr : list().Find(opened_);
    if (!decided) {
      opened_.clear();
      CloseInner();
      return;
    }
    OpenInner(decided->key, TitleOf(*decided), [this] {
      opened_.clear();
      DrawOpened();
    });
    std::vector<kit::Item> items;
    if (now_) AddNotice(items, *now_);
    int number = 0;
    for (const hstring& reason : ApprovalNoteTexts(decided->reasons)) {
      items.push_back({.key = "reason-" + std::to_string(++number), .part = kit::Words{reason}});
    }
    kit::Facts facts;
    const auto add = [&facts](const hstring& label, const hstring& value) {
      if (!value.empty()) facts.facts.push_back({.label = label, .value = value});
    };
    add(Loc("programs_when"), DateTimeText(decided->at_millis));
    add(Loc("approval_field_device"), NameText(decided->device_name));
    add(Loc("approval_field_model"), NameText(decided->model_text));
    items.push_back({.key = "facts", .part = std::move(facts)});
    if (!decided->review_text.empty()) {
      items.push_back({.key = "review", .part = kit::Note{NameText(decided->review_text)}});
    }
    if (0 < decided->marked_at_millis) {
      items.push_back({.key = "marked", .part = kit::Words{Loc("auto_approvals_marked")}});
    } else if (decided->can_mark) {
      items.push_back({.key = "mark",
                       .part = kit::Actions{.actions = {{.label = Loc("auto_approvals_mark"),
                                                         .run = [this, key = decided->key] {
                                                           Act([key](const Controller& c) { c.markShouldHaveAsked(key); });
                                                         }}}}});
      items.push_back({.key = "mark-detail", .part = kit::Note{Loc("auto_approvals_mark_detail")}});
    }
    ShowInner(std::move(items));
  }

  void AddNotice(std::vector<kit::Item>& items, const Snapshot& snapshot) {
    const hstring notice = Notice(snapshot.notice_id);
    if (notice.empty()) return;
    items.push_back(
        MessageItem("notice", notice, kit::Action{.label = Loc("dismiss"), .run = [this] {
                                                    Act([](const Controller& c) { c.dismissNotice(); });
                                                  }}));
  }

  void AddModes(std::vector<kit::Item>& head, const Snapshot& snapshot) {
    if (snapshot.check) {
      AddCheck(
          head, *snapshot.check, [this] { Act([](const Controller& c) { c.getCheck(); }); },
          [this] { Act([](const Controller& c) { c.cancelGetCheck(); }); });
    }
    // the choice moves with the person's press, before its change is saved
    const std::string& mode = snapshot.changing_to_id.empty() ? snapshot.mode_id : snapshot.changing_to_id;
    const auto row = [&](const char* id, const hstring& title, const hstring& line, bool enabled) {
      return kit::Row{.key = id,
                      .title = title,
                      .supporting = line,
                      .end = kit::End::Choice(mode == id),
                      .enabled = snapshot.can_change && enabled,
                      .press = [this, id] { Act([id](const Controller& c) { c.setMode(id); }); }};
    };
    head.push_back(
        {.key = "modes",
         .part = kit::Group{{row(urnet::SidecarAutoApprovalAsk, Loc("settings_auto_approval_ask"),
                                 Loc("auto_approvals_ask_detail"), true),
                             row(urnet::SidecarAutoApprovalAuto, Loc("auto"),
                                 snapshot.auto_offered ? Loc("auto_approvals_auto_detail")
                                                       : Loc("auto_approvals_not_offered"),
                                 snapshot.auto_offered)}}});
    if (snapshot.check && snapshot.check->state_id == urnet::SidecarSafetyCheckNone) {
      head.push_back({.key = "elsewhere", .part = kit::Note{Loc("auto_approvals_check_other_devices")}});
    }
    if (snapshot.network_refuses) {
      head.push_back({.key = "refuses", .part = kit::Note{Loc("auto_approvals_network_refuses")}});
    }
  }

  void AddHistory(std::vector<kit::Item>& head, const Snapshot& snapshot) {
    head.push_back({.key = "history-title", .part = kit::SectionTitle{Loc("auto_approvals_decided")}});
    // -1 where it isn't known
    const hstring today = FactsLine(
        {0 <= snapshot.today_count ? Say("auto_approvals_today_approved", snapshot.today_count) : hstring{},
         0 <= snapshot.today_asked_count ? Say("auto_approvals_today_asked", snapshot.today_asked_count) : hstring{}});
    if (!today.empty()) head.push_back({.key = "today", .part = kit::Note{today}});
    head.push_back(PartReadItem("history-read", snapshot.history_read,
                                {.empty = std::wstring(Loc("auto_approvals_none_decided")),
                                 .failed = std::wstring(Loc("auto_approvals_history_failed"))}));
    if (snapshot.history_read && snapshot.history_read->state == urnet::SidecarReadContent &&
        !snapshot.history_complete) {
      head.push_back({.key = "partial", .part = kit::Note{Loc("auto_approvals_history_partial")}});
    }
  }

  void ShowReview(const Snapshot& snapshot, const urnet::SidecarAutoApprovalReview& review) {
    if (!review_) {
      review_ = AskedPage::Make([this](std::vector<kit::Action> foot) { inner().SetFoot(std::move(foot)); });
    }
    OpenInner(urnet::SidecarAutoApprovalAuto, Loc("auto_approvals_turn_on"),
              [this] { Act([](const Controller& c) { c.cancelReview(); }); }, review_->root());
    std::vector<kit::Item> items;
    AddNotice(items, snapshot);
    if (!review.can_save) items.push_back({.key = "first", .part = kit::Note{Loc("auto_approvals_read_first")}});
    AddDisclosure(items, *review.disclosure);
    Asked asked;
    std::vector<kit::Action> foot;
    if (review.can_save) {
      // from then on it approves for the person, by what this says
      asked.request = DisclosureKey(*review.disclosure);
      foot.push_back({.label = Loc("compute_auto_renew_turn_on"),
                      .run =
                          [this, version = review.version] {
                            Act([version](const Controller& c) { c.save(version); });
                          },
                      .busy = snapshot.saving,
                      .agrees = true});
    } else {
      foot.push_back({.label = Loc("settings_auto_approval_review"),
                      .run = [this, id = review.disclosure->id] {
                        this->context().open({"disclosures", id});
                      }});
    }
    review_->Show(std::move(items), std::move(asked), std::move(foot));
  }

  std::optional<Snapshot> now_;
  // the decided request whose page is open, "" for none
  std::string opened_;
  // while the review is open
  std::shared_ptr<AskedPage> review_;
};

Check SampleCheck(const char* state, const char* reason = "") {
  Check check;
  check.state_id = state;
  check.reason_id = reason;
  check.byte_count = 295'000'000;
  if (check.state_id == urnet::SidecarSafetyCheckReady) {
    check.model_name = "Guard 2 86M";
    check.publisher_name = "Northwind Labs";
    check.license_name = "Apache-2.0";
  }
  check.can_get = check.state_id == urnet::SidecarSafetyCheckNeeded || check.state_id == urnet::SidecarSafetyCheckFailed;
  if (check.state_id == urnet::SidecarSafetyCheckGetting) {
    check.done_byte_count = 120'000'000;
    check.can_cancel = true;
  }
  return check;
}

Snapshot Sample(int count) {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.mode_id = 0 < count ? urnet::SidecarAutoApprovalAuto : urnet::SidecarAutoApprovalAsk;
  snapshot.auto_offered = true;
  snapshot.can_change = true;
  snapshot.today_count = 0 < count ? 3 : 0;
  snapshot.today_asked_count = 0 < count ? 1 : 0;
  snapshot.check = SampleCheck(urnet::SidecarSafetyCheckReady);
  snapshot.history_read = SampleRead(0 < count ? "content" : "empty");
  urnet::SidecarAutoApprovalRowList rows;
  for (int i = 0; i < count; ++i) {
    Decided decided;
    decided.key = std::to_string(i);
    decided.outcome_id = i % 4 == 1 ? urnet::SidecarAutoApprovalAsked : urnet::SidecarAutoApprovalApproved;
    decided.kind_id = i % 2 == 0 ? urnet::SidecarAutoApprovalKindCalendar : urnet::SidecarAutoApprovalKindAddress;
    decided.place_text = i % 2 == 0 ? "Work" : "docs.example.com";
    decided.can_mark = decided.outcome_id == urnet::SidecarAutoApprovalApproved;
    decided.at_millis = 1'766'000'000'000;
    decided.device_name = "studio";
    decided.model_text = "Guard 2 86M";
    rows.push_back(decided);
  }
  SampleRows(snapshot.history, snapshot.rows, std::move(rows));
  return snapshot;
}

}  // namespace

void AddAutoApprovals(Areas& areas) {
  areas.AddScreen("automatic_approvals", MakesScreen<AutoApprovalsScreen>());
  const auto add = [&areas](const char* name, const Snapshot& sample) {
    areas.AddPreview(name, {.section = Section::Account, .detail = MakesSample<AutoApprovalsScreen>(sample)});
  };
  add("automatic", Sample(30));
  add("automatic-ask", Sample(0));
  Snapshot check = Sample(0);
  check.check = SampleCheck(urnet::SidecarSafetyCheckNeeded);
  add("automatic-check-needed", check);
  check.check = SampleCheck(urnet::SidecarSafetyCheckGetting);
  add("automatic-check-getting", check);
  check.check = SampleCheck(urnet::SidecarSafetyCheckFailed, urnet::SidecarSafetyCheckReasonSpace);
  add("automatic-check-failed", check);
  check.check = SampleCheck(urnet::SidecarSafetyCheckNone, urnet::SidecarSafetyCheckReasonMemory);
  add("automatic-check-none", check);
  Snapshot off = Sample(0);
  off.auto_offered = false;
  off.network_refuses = true;
  off.notice_id = urnet::SidecarAutoApprovalsNoticeChanged;
  add("automatic-off", off);
  Snapshot review = Sample(0);
  review.changing_to_id = urnet::SidecarAutoApprovalAuto;
  review.review = urnet::SidecarAutoApprovalReview{};
  review.review->disclosure = SampleDisclosure();
  review.review->can_save = true;
  add("automatic-review", review);
}

}  // namespace urnw::sidecar::settings
