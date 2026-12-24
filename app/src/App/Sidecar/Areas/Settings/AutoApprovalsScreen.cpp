// Automatic approvals: whether this device's check may approve for the person, and what
// it approved. Turning it on shows its disclosure whole first.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/ApprovalWords.h"
#include "Sidecar/Areas/Settings/AskedPage.h"
#include "Sidecar/Areas/Settings/DisclosureText.h"
#include "Sidecar/Areas/Settings/Settings.h"

namespace urnw::sidecar::settings {
namespace {

using Controller = urnet::SidecarAutoApprovalsViewController;
using Snapshot = urnet::SidecarAutoApprovalsSnapshot;
using Approved = urnet::SidecarAutoApprovalRow;
using kit::hstring;

hstring Notice(const std::string& id) {
  if (id.empty()) return {};
  return id == urnet::SidecarAutoApprovalsNoticeChanged ? Loc("settings_auto_approval_review_changed")
                                                        : Loc("settings_auto_approval_check_result");
}

kit::Row RowOf(const Approved& approved) {
  const std::string kind = urnet::SidecarApprovalKindRequest;
  return {.key = approved.key,
          .title = ApprovalTitle(kind, approved.action_id),
          .supporting = FactsLine({UnnamedApprovalAct(kind, approved.action_id), AgoText(approved.at_millis),
                                   NameText(approved.device_name), NameText(approved.review_text)})};
}

class AutoApprovalsScreen final : public ListScreen<Controller, Snapshot, Approved> {
 public:
  explicit AutoApprovalsScreen(const ScreenContext& context)
      : ListScreen(context, Loc("settings_auto_approval_title"), Loc("auto_approvals_history_failed"),
                   {.row = RowOf}) {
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
    if (reviews) {
      ShowReview(*snapshot, *snapshot->review);
    } else {
      CloseInner();
      review_ = nullptr;
    }
  }

 private:
  void AddNotice(std::vector<kit::Item>& items, const Snapshot& snapshot) {
    const hstring notice = Notice(snapshot.notice_id);
    if (notice.empty()) return;
    items.push_back(
        MessageItem("notice", notice, kit::Action{.label = Loc("dismiss"), .run = [this] {
                                                    Act([](const Controller& c) { c.dismissNotice(); });
                                                  }}));
  }

  void AddModes(std::vector<kit::Item>& head, const Snapshot& snapshot) {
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
    if (snapshot.network_refuses) {
      head.push_back({.key = "refuses", .part = kit::Note{Loc("auto_approvals_network_refuses")}});
    }
  }

  void AddHistory(std::vector<kit::Item>& head, const Snapshot& snapshot) {
    head.push_back({.key = "history-title", .part = kit::SectionTitle{Loc("auto_approvals_history")}});
    if (0 < snapshot.today_count) {
      head.push_back(
          {.key = "today", .part = kit::Note{Say("auto_approvals_today", snapshot.today_count)}});
    }
    head.push_back(PartReadItem("history-read", snapshot.history_read,
                                {.empty = std::wstring(Loc("auto_approvals_none")),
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

  // while the review is open
  std::shared_ptr<AskedPage> review_;
};

Snapshot Sample(int count) {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  snapshot.mode_id = 0 < count ? urnet::SidecarAutoApprovalAuto : urnet::SidecarAutoApprovalAsk;
  snapshot.auto_offered = true;
  snapshot.can_change = true;
  snapshot.today_count = 0 < count ? 3 : 0;
  snapshot.history_read = SampleRead(0 < count ? "content" : "empty");
  urnet::SidecarAutoApprovalRowList rows;
  for (int i = 0; i < count; ++i) {
    Approved approved;
    approved.key = std::to_string(i);
    approved.action_id = i % 2 == 0 ? "mail_send" : "fetch_unlisted_url";
    approved.at_millis = 1'766'000'000'000;
    approved.device_name = "studio";
    rows.push_back(approved);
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
