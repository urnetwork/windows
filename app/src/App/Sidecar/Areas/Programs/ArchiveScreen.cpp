// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/ArchiveScreen.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/ReviewParts.h"
#include "Sidecar/Areas/Programs/ArchiveParts.h"
#include "Sidecar/Areas/Programs/LeavingSamples.h"
#include "Sidecar/Areas/Programs/ProgramRules.h"
#include "Sidecar/Areas/Programs/SavedFile.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Pickers.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarProgramArchiveViewController;
using Snapshot = urnet::SidecarProgramArchiveSnapshot;

// the choice between the two programs
constexpr char kWhole[] = "whole";
constexpr char kSmaller[] = "smaller";
// an agent's instructions start that many lines high where they are edited
constexpr int kInstructionLines = 8;
constexpr int kDescriptionLines = 4;

class ArchiveScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  ArchiveScreen(const ScreenContext& context, bool sharing)
      : ControllerScreen(context, sharing ? Loc("share") : Loc("programs_export")),
        sharing_(sharing),
        sheet_([this](const std::string&) { return EditSheet(); }, [this](const std::string&) { Edit({}); }) {
    SetBody(body_.root());
  }

  void OpenController() {
    Open([id = route().argument, sharing = sharing_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sharing ? sidecar.openProgramShareViewController(api, id) : sidecar.openProgramExportViewController(api, id);
    });
  }
  // The instructions of one agent of the proposal, "" for none.
  void Edit(const std::string& agent) {
    edited_ = agent;
    if (const auto* now = EditedAgent()) typed_ = now->instructions;
    ShowSheet();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    if (!snapshot) {
      shown_.reset();
      body_.Show({PartReadItem("outline", std::optional<urnet::SidecarReadState>{}, {})}, {});
      page().SetFoot({});
      CloseInner();
      Edit({});
      return;
    }
    shown_ = *snapshot;
    const ArchiveState state = StateNow();
    const ArchiveStep step = ArchiveStepOf(state);
    std::vector<kit::Item> items;
    if (HasStepBack(state)) {
      AddChoices(items, false);
      body_.Show(std::move(items), {});
      page().SetFoot({});
      ShowStep(step);
    } else {
      CloseInner();
      AddLinkWords(items);
      if (step == ArchiveStep::Contents) {
        AddSent(items);
      } else {
        AddChoices(items, true);
        if (!shown_->for_goal) AddLeaving(items, false);
      }
      body_.Show(std::move(items), Problem());
      page().SetFoot(Foot());
    }
    ShowSheet();
    PlaceWritten();
  }

 private:
  ArchiveState StateNow() const {
    const std::string stage = shown_->review ? shown_->review->stage : std::string();
    const bool done = stage == urnet::SidecarReviewStageDone;
    return {.forGoal = shown_->for_goal,
            .terms = shown_->editor_terms.has_value(),
            .proposal = shown_->proposal.has_value(),
            .contents = shown_->contents.has_value(),
            .sent = done || stage == urnet::SidecarReviewStagePending,
            .done = done};
  }

  LinkFor Audience() const { return shown_->contents ? LinkForOf(shown_->contents->audience) : LinkFor::Unsaid; }
  // First, and before there is a link: what it shows, and to whom. Nothing while that is
  // unsaid.
  void AddLinkWords(std::vector<kit::Item>& items) {
    if (!sharing_ || Audience() == LinkFor::Unsaid) return;
    if (Audience() == LinkFor::Team) {
      items.push_back({.key = "link-notice", .part = kit::Words{Loc("programs_link_warning")}});
      return;
    }
    items.push_back({.key = "link-notice", .part = kit::Words{Loc("programs_link_warning_accounts")}});
    items.push_back({.key = "accounts-notice", .part = kit::Words{Loc("programs_share_accounts_notice")}});
  }

  // ---- what to take ----

  void AddChoices(std::vector<kit::Item>& items, bool open) {
    items.push_back({.key = "which",
                     .part = kit::Choice{.name = Loc("bot_programs_title"),
                                         .options = {{kWhole, Loc("programs_whole"), Loc("programs_manifest")},
                                                     {kSmaller, Loc("programs_smaller"), Loc("programs_smaller_line")}},
                                         .chosenKey = shown_->for_goal ? kSmaller : kWhole,
                                         .chosen = [this](const std::string& which) {
                                           Act([goal = which == kSmaller](const Controller& c) { c.setForGoal(goal); });
                                         }}});
    if (!shown_->for_goal) {
      kit::Row history = SwitchRow("history", Loc("programs_include_history"), shown_->history, open,
                                   [](const Controller& c, bool on) { c.setHistory(on); });
      if (sharing_ && Audience() == LinkFor::AnyAccount) history.supporting = Loc("programs_share_accounts_history");
      items.push_back({.key = "history", .part = kit::Group{{std::move(history)}}});
      return;
    }
    items.push_back({.key = "goal",
                     .part = kit::Field{.label = Loc("programs_goal"),
                                        .text = winrt::to_hstring(shown_->goal),
                                        .lines = 2,
                                        .enabled = open,
                                        .edited = [this](std::string goal) {
                                          Act([goal](const Controller& c) { c.setGoal(goal); });
                                        }}});
    items.push_back({.key = "editor-history",
                     .part = kit::Group{{SwitchRow("editor-history", Loc("programs_allow_history"), shown_->allow_history,
                                                   open, [](const Controller& c, bool on) { c.setAllowHistory(on); })}}});
  }
  kit::Row SwitchRow(const char* at, const hstring& title, bool on, bool open, void (*set)(const Controller&, bool)) {
    return {.key = at,
            .title = title,
            .end = kit::End::Switch(on, [this, set](bool to) { Act([set, to](const Controller& c) { set(c, to); }); }),
            .enabled = open};
  }

  // All of what leaves, or its outline while it is read. `history` off: the switch above
  // says it.
  void AddLeaving(std::vector<kit::Item>& items, bool history) {
    // the choice stays while a pick is reviewed again
    const bool picks = PicksAudience(sharing_, StateNow().sent, ValuesOf(shown_->audiences).size());
    if (picks) AddAudienceChoice(items);
    if (shown_->takes_description && !StateNow().sent) AddDescription(items);
    if (!shown_->contents) {
      if (IsReviewing(shown_->review)) items.push_back(ReviewOutline());
      return;
    }
    const urnet::SidecarReview review = shown_->review.value_or(urnet::SidecarReview{});
    std::function<void(const std::string&, bool)> binary;
    if (review.stage == urnet::SidecarReviewStageReview && !review.acting && !review.reviewing) {
      binary = [this, version = review.version](const std::string& file, bool on) {
        Act([=](const Controller& c) { c.setBinary(version, file, on); });
      };
    }
    if (!picks) AddAudience(items, *shown_->contents);
    AddContents(items, *shown_->contents, history, binary);
  }
  // What the sharer says of an import, which the link's page shows. Typing gives up the
  // review, so what leaves is read again.
  void AddDescription(std::vector<kit::Item>& items) {
    const bool acts = shown_->review && shown_->review->acting;
    items.push_back({.key = "description",
                     .part = kit::Field{.label = Loc("programs_share_description"),
                                        .text = winrt::to_hstring(shown_->description),
                                        .lines = kDescriptionLines,
                                        .enabled = !acts,
                                        .line = 0 < shown_->description_over_count ? Loc("bot_agents_too_long") : hstring{},
                                        .tone = kit::Tone::Danger,
                                        .edited = [this](std::string text) {
                                          Act([text = std::move(text)](const Controller& c) { c.setDescription(text); });
                                        }}});
  }
  // Whom the link is for. What the page says of the link is what was reviewed, never the
  // pick.
  void AddAudienceChoice(std::vector<kit::Item>& items) {
    std::vector<kit::Option> options;
    for (const std::string& audience : ValuesOf(shown_->audiences)) {
      options.push_back({audience, AudienceWords(LinkForOf(audience))});
    }
    items.push_back({.key = "audience-title", .part = kit::SectionTitle{Loc("programs_audience")}});
    items.push_back({.key = "audience-choice",
                     .part = kit::Choice{.name = Loc("programs_audience"),
                                         .options = std::move(options),
                                         .chosenKey = shown_->audience,
                                         .chosen = [this](const std::string& audience) { Pick(audience); }}});
    if (!shown_->contents) return;
    if (const hstring answers = AnswersWords(*shown_->contents); !answers.empty()) {
      items.push_back({.key = "audience-answers", .part = kit::Note{answers}});
    }
  }
  void Pick(const std::string& audience) {
    if (shown_ && shown_->contents && shown_->review && !shown_->review->acting) {
      Act([audience](const Controller& c) { c.setAudience(audience); });
    } else {
      // nothing takes it now, and no snapshot will come to set it back
      const std::optional<Snapshot> now = shown_;
      Draw(now ? &*now : nullptr);
    }
  }
  // It waits for an approval elsewhere, or is done: the link or the file stands first.
  void AddSent(std::vector<kit::Item>& items) {
    AddReviewPending(items, shown_->review);
    if (StateNow().done && sharing_ && !shown_->contents->link.empty()) {
      const hstring link = winrt::to_hstring(shown_->contents->link);
      items.insert(items.begin(),
                   {.key = "link",
                    .part = kit::Group{
                        {{.key = "link",
                          .title = link,
                          .code = true,
                          .whole = true,
                          .end = kit::End::Act({.label = Loc("vless_copy_link"), .run = [this, link] { Copy(link); }})}}}});
    }
    if (StateNow().done && !sharing_) AddWritten(items);
    AddLeaving(items, true);
  }

  // ---- a smaller one, step by step ----

  void ShowStep(ArchiveStep step) {
    const char* const at = step == ArchiveStep::Editor ? "editor" : step == ArchiveStep::Proposal ? "proposal" : "contents";
    const hstring leaves = sharing_ ? Loc("share") : Loc("programs_export");
    OpenInner(at, step == ArchiveStep::Contents ? leaves : Loc("programs_smaller"), [this] { Back(); }, step_.root());
    std::vector<kit::Item> items;
    if (step == ArchiveStep::Editor) {
      AddEditorTerms(items, *shown_->editor_terms);
      AddReviewAsks(items, shown_->editor.value_or(urnet::SidecarReview{}), EditorActs());
    } else if (step == ArchiveStep::Proposal) {
      AddProposal(items, *shown_->proposal, !shown_->deciding, ProposalActsOf(shown_->proposal->version));
      if (IsReviewing(shown_->review)) items.push_back(ReviewOutline());
    } else {
      AddLinkWords(items);
      AddReviewPending(items, shown_->review);
      AddLeaving(items, true);
    }
    step_.Show(std::move(items), Problem(), Decides() ? AskedOf(*shown_->proposal) : std::string());
    ShowStepFoot();
  }
  void ShowStepFoot() {
    std::vector<kit::Action> foot = Foot();
    step_.Hold(foot);
    inner().SetFoot(std::move(foot));
  }
  void Back() {
    if (!shown_) return;
    if (Decides()) {
      // it cost a model's work, so a way back doesn't drop it unasked
      AskDiscard();
    } else if (shown_->proposal && !shown_->contents) {
      // it is saved: there is no step before it
      context().back();
    } else {
      Act([](const Controller& c) { c.back(); });
    }
  }
  void AskDiscard() {
    if (shown_->deciding) return;
    Ask({.title = Loc("programs_discard_title"),
         .text = Loc("programs_discard_body"),
         .action = {.label = Loc("programs_discard"),
                    .run =
                        [this, version = shown_->proposal->version] {
                          Act([version](const Controller& c) { c.discardProposal(version); });
                        },
                    .danger = true}});
  }

  // ---- what each step does ----

  // The proposal is still to be accepted, so nothing leaves yet.
  bool Decides() const { return !shown_->contents && shown_->proposal && !shown_->proposal->accepted; }
  // The model that makes a smaller one is still to be asked.
  bool Asks() const { return shown_->for_goal && !shown_->contents && !shown_->proposal; }
  ReviewProblem Problem() const {
    // of a proposal that is gone too, where the goal stands again
    if ((Decides() || Asks()) && !shown_->proposal_problem.empty()) return shown_->proposal_problem;
    if (Decides()) return {};
    const auto& review = Asks() ? shown_->editor : shown_->review;
    return review ? ReviewProblem(*review) : ReviewProblem();
  }
  std::vector<kit::Action> Foot() {
    if (StateNow().done) return {{.label = Loc("done"), .run = [this] { context().back(); }}};
    if (Decides()) {
      return {{.label = Loc("programs_accept"),
               .run =
                   [this, version = shown_->proposal->version] {
                     Act([version](const Controller& c) { c.acceptProposal(version); });
                   },
               .enabled = shown_->proposal->can_accept || shown_->deciding,
               .busy = shown_->deciding,
               .agrees = true},
              {.label = Loc("programs_discard"), .run = [this] { AskDiscard(); }, .enabled = !shown_->deciding}};
    }
    kit::Action act = Asks() ? ReviewButton(shown_->editor, Loc("programs_propose"), EditorActs())
                             : ReviewButton(shown_->review, sharing_ ? Loc("share") : Loc("programs_export"), Acts());
    if (act.label.empty()) return {};
    // no link before the page has said whom it is for
    if (sharing_ && !Asks() && IsReviewed(shown_->review) && Audience() == LinkFor::Unsaid) act.enabled = false;
    if (0 < shown_->description_over_count) act.enabled = false;
    return {std::move(act)};
  }
  ReviewActs EditorActs() {
    return {.review = [this] { Act([](const Controller& c) { c.reviewEditor(); }); },
            .act = [this](int64_t version) { Act([version](const Controller& c) { c.propose(version); }); },
            .accept =
                [this](int64_t version, const std::string& ask, bool on) {
                  Act([=](const Controller& c) { c.acceptEditor(version, ask, on); });
                },
            .retry = [this] { Refresh(); }};
  }
  ReviewActs Acts() {
    return {.review = [this] { Act([](const Controller& c) { c.review(); }); },
            .act =
                [this](int64_t version) {
                  if (sharing_) {
                    Act([version](const Controller& c) { c.share(version); });
                  } else {
                    Export(version);
                  }
                }};
  }
  ProposalActs ProposalActsOf(int64_t version) {
    return {.edit = [this](const std::string& agent) { Edit(agent); },
            .acceptPlan =
                [this, version](const std::string& agent, bool on) {
                  Act([=](const Controller& c) { c.acceptPlan(version, agent, on); });
                },
            .citation =
                [this, version](const std::string& piece, bool on) {
                  Act([=](const Controller& c) { c.setCitation(version, piece, on); });
                }};
  }

  // ---- the file ----

  // Its place is picked first. The sdk writes only the review that was shown: where
  // another came meanwhile, nothing is written.
  void Export(int64_t version) {
    PickPlace([this, version](std::wstring place) {
      file_ = std::make_shared<SavedFile>(std::move(place));
      saved_ = Saved::No;
      const std::string path = file_->path();
      if (path.empty()) {
        file_.reset();
        context().tell(Loc("file_not_saved_there"));
        return;
      }
      Act([version, path](const Controller& c) { c.export_(version, path); });
    });
  }
  void PickPlace(std::function<void(std::wstring)> then) {
    PickNewFile(L"program", L".agentx", std::wstring{Loc("bot_programs_title")},
                [weak = weak_from_this(), then = std::move(then)](std::wstring place) {
                  if (weak.lock()) then(std::move(place));
                });
  }
  // What was written goes where the person said, once.
  void PlaceWritten() {
    if (!file_ || !StateNow().done || saved_ != Saved::No) return;
    saved_ = Saved::Moving;
    Query<bool>([file = file_](const Controller&) { return file->Place(); },
                [this](const bool& placed) {
                  saved_ = placed ? Saved::Yes : Saved::Failed;
                  if (placed) file_.reset();
                  Redraw();
                });
  }
  void AddWritten(std::vector<kit::Item>& items) {
    if (saved_ == Saved::Failed) {
      items.push_back(MessageItem("saved", Loc("file_not_saved_there"), kit::Action{.label = Loc("retry"), .run = [this] {
                                                                                     PlaceAgain();
                                                                                   }}));
    } else if (saved_ == Saved::Yes) {
      items.push_back(MessageItem("saved", Say("programs_saved_file", SizeInSentence(shown_->written_byte_count))));
    }
  }
  void PlaceAgain() {
    PickPlace([this](std::wstring place) {
      if (!file_ || saved_ != Saved::Failed) return;
      file_->SetPlace(std::move(place));
      saved_ = Saved::No;
      Redraw();
    });
  }
  void Redraw() {
    if (!shown_) return;
    const Snapshot now = *shown_;
    Draw(&now);
  }

  // ---- an agent's instructions ----

  const urnet::SidecarProposalAgent* EditedAgent() const {
    if (edited_.empty() || !shown_ || !shown_->proposal || shown_->proposal->accepted) return nullptr;
    for (const auto& agent : ValuesOf(shown_->proposal->agents)) {
      if (agent.name == edited_ && !agent.left_out) return &agent;
    }
    return nullptr;
  }
  void ShowSheet() { sheet_.Show(root(), context(), EditedAgent() ? edited_ : std::string()); }
  SheetParts EditSheet() {
    const urnet::SidecarProposalAgent& agent = *EditedAgent();
    SheetParts parts{.title = NameText(agent.name)};
    parts.items.push_back({.key = "instructions",
                           .part = kit::Field{.label = Loc("agent_prefs_instructions"),
                                              .text = winrt::to_hstring(agent.instructions),
                                              .lines = kInstructionLines,
                                              .edited = [this](std::string text) { typed_ = std::move(text); }}});
    parts.action = {.label = Loc("save"),
                    .run =
                        [this, version = shown_->proposal->version] {
                          const auto* now = EditedAgent();
                          if (now && typed_ != now->instructions) {
                            Act([version, name = edited_, text = typed_](const Controller& c) {
                              c.editProposal(version, name, text);
                            });
                          }
                          Edit({});
                        }};
    return parts;
  }

  enum class Saved { No, Moving, Yes, Failed };

  const bool sharing_;
  std::optional<Snapshot> shown_;
  // the agent whose instructions are open, and what was typed there
  std::string edited_;
  std::string typed_;
  // on its way to its place, on the controller's worker for a moment
  std::shared_ptr<SavedFile> file_;
  Saved saved_ = Saved::No;
  ReviewBody body_;
  // a model wrote the proposal, and the end of it is read before it is accepted
  ReviewBody step_{[this] {
    if (shown_ && HasStepBack(StateNow())) ShowStepFoot();
  }};
  // last, so it closes while what it draws still stands
  OneSheet sheet_;
};

}  // namespace

void AddArchives(Areas& areas) {
  for (const bool sharing : {false, true}) {
    areas.AddScreen(sharing ? "T16" : "T15", [sharing](const ScreenContext& context) {
      auto screen = std::make_shared<ArchiveScreen>(context, sharing);
      screen->OpenController();
      return screen;
    });
  }
  const auto add = [&areas](const char* name, Snapshot sample, const std::string& edited = {}) {
    AddBotPreview(areas, name, {}, [sample = std::move(sample), edited](const ScreenContext& context) {
      auto screen = std::make_shared<ArchiveScreen>(context, sample.act == urnet::SidecarProgramShare);
      screen->ShowSample(sample);
      if (!edited.empty()) screen->Edit(edited);
      return screen;
    });
  };
  add("programs.export", SampleExport());
  add("programs.export-goal", SampleGoal());
  add("programs.export-editor", SampleEditor());
  add("programs.export-proposal", SampleProposal());
  add("programs.export-instructions", SampleProposal(), "tests");
  add("programs.share", SampleShare(urnet::SidecarShareAnyone));
  add("programs.share-team", SampleShare(urnet::SidecarShareTeam));
  // a word that this version doesn't know
  add("programs.share-unknown", SampleShare("friends"));
  add("programs.share-described", SampleDescribedShare());
  add("programs.share-smaller", SampleSmallerShare());
  add("programs.share-pending", SampleSentShare(urnet::SidecarReviewStagePending));
  add("programs.share-link", SampleSentShare(urnet::SidecarReviewStageDone));
}

}  // namespace urnw::sidecar::bot
