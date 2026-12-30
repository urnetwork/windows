// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/LeftOpenReview.h"

#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>

#include "Sidecar/Kit/CodeText.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;

namespace {

using Controller = urnet::SidecarLeftOpenViewController;
using Review = urnet::SidecarLeftOpenReview;
using Effect = urnet::SidecarLeftOpenEffect;

hstring SizeOrNone(int64_t byteCount) { return byteCount <= 0 ? hstring{} : SizeText(byteCount); }

hstring UntilWords(int64_t millis) {
  return millis <= 0 ? hstring{} : Say("bot_thr_until", InSentence(DayText(millis)));
}

// A fact of a review, by the core's name for it. One that a newer core gives and this
// app can't say is not left out.
hstring NoteWords(const urnet::SidecarLeftOpenNote& note) {
  const std::wstring text = InSentence(note.text);
  if (note.id == "continue_run") return Say("bot_thr_note_continue", text);
  if (note.id == "default_stands") return Say("bot_thr_note_stands", text);
  if (note.id == "question_dropped") return Say("bot_thr_note_question_dropped", CountIn(note.count));
  if (note.id == "action_dropped") return Loc("bot_thr_note_action_dropped");
  if (note.id == "fixed") return Say("bot_thr_note_fixed", CountIn(note.count));
  if (note.id == "reopened") return Loc("bot_thr_note_reopened");
  if (note.id == "reopened_pull") return Loc("bot_thr_note_reopened_pull");
  // of an open jj change too: its branch and files are jj's, and stay
  if (note.id == "pull_dropped" || note.id == "change_dropped") {
    return Say("bot_thr_note_pull_dropped", CountIn(note.count));
  }
  if (note.id == "pull_open") return Loc("bot_thr_note_pull_open");
  if (note.id == "pull_left") return Say("bot_thr_note_pull_left", text);
  if (note.id == "pull_closes") return Say("bot_thr_note_pull_closes", text);
  if (note.id == "drop_waits") return Say("bot_thr_note_waits", text);
  if (note.id == "archived") return Say("bot_thr_note_archived", CountIn(note.count), text);
  if (note.id == "restores") return Say("bot_thr_note_restores", text);
  if (note.id == "archive_bytes") return Say("bot_thr_note_archive_bytes", SizeInSentence(note.count));
  if (note.id == "standing") return Say("bot_thr_note_standing", text);
  if (note.id == "archive_partial") return Loc("bot_thr_note_archive_partial");
  if (note.id == "enclave_ends") return Say("bot_thr_note_enclave_ends", text);
  if (note.id == "stays_open") return Say("bot_thr_note_stays_open", text);
  return FactsLine({NameText(note.id), NameText(note.text)});
}

// Why it can't be made as it is.
hstring BlockedWords(const Review& review) {
  const hstring practice =
      review.can_set_practice ? Loc("bot_thr_blocked_practice") : Loc("bot_thr_one_repository");
  const std::string& id = review.blocked_id;
  if (id.empty()) {
    return review.need_id == urnet::SidecarLeftOpenNeedPractice && !review.can_set_practice ? practice : hstring{};
  }
  if (id == "practice") return practice;
  if (id == "answer") return Loc("bot_thr_blocked_answer");
  if (id == "no_session") return Loc("bot_thr_blocked_session");
  if (id == "run_busy") return Loc("bot_thr_blocked_busy");
  if (id == "open_harness") return Say("bot_thr_blocked_harness", InSentence(DeviceName(review.blocked_text)));
  if (id == "approval") return Loc("bot_thr_blocked_approval");
  if (id == "changed") return Loc("bot_thr_blocked_changed");
  if (id == "unreadable") return Loc("bot_thr_blocked_unreadable");
  // a device, an enclave, a branch or a repository
  const std::wstring where = InSentence(review.blocked_text);
  if (id == "returning") return Say("bot_thr_blocked_returning", where);
  if (id == "enclave") return Say("bot_thr_blocked_enclave", where);
  if (id == "other_device") return Say("bot_thr_blocked_other_device", where);
  if (id == "needs_branch") return Say("bot_thr_blocked_needs_branch", where);
  if (id == "agent_folder") return Say("bot_thr_blocked_agent_folder", where);
  if (id == "other_first") return Say("bot_thr_blocked_other_first", where);
  return Loc("sidecar_state_unavailable");
}

// How much a review takes: the conflicts first, then what is committed, or what is lost.
kit::Facts CountsOf(const Review& review) {
  kit::Facts counts;
  const auto add = [&counts](const hstring& label, int64_t count) {
    if (0 < count) counts.facts.push_back({label, hstring{CountIn(count)}});
  };
  add(Loc("bot_thr_conflicts"), review.conflict_count);
  if (1 < review.step_count) add(Loc("bot_thr_branches"), review.step_count);
  add(Loc("bot_thr_commit_files"), review.commit_file_count);
  add(Loc("bot_thr_commits"), review.commit_count);
  add(Loc("bot_thr_files"), review.file_count);
  add(Loc("bot_thr_stashes"), review.stash_count);
  if (0 < review.ignored_count) {
    counts.facts.push_back({Loc("bot_thr_ignored"), FactsLine({hstring{CountIn(review.ignored_count)},
                                                               SizeOrNone(review.ignored_bytes)})});
  }
  return counts;
}

// What a line's text is.
hstring EffectWords(const Effect& effect) {
  hstring kind;
  if (effect.kind == urnet::SidecarLeftOpenEffectCommitFile) kind = Loc("bot_thr_effect_commit_file");
  if (effect.kind == urnet::SidecarLeftOpenEffectCheck) kind = Loc("bot_thr_effect_check");
  if (effect.kind == urnet::SidecarLeftOpenEffectCommand) kind = Loc("bot_thr_effect_command");
  if (effect.kind == urnet::SidecarLeftOpenEffectIgnoredFile) kind = Loc("bot_thr_effect_ignored");
  if (effect.kind == urnet::SidecarLeftOpenEffectCommit) kind = Loc("bot_thr_effect_commit");
  if (effect.kind == urnet::SidecarLeftOpenEffectStash) kind = Loc("bot_thr_effect_stash");
  if (effect.kind == urnet::SidecarLeftOpenEffectOther) kind = Loc("bot_thr_effect_other");
  hstring change;
  if (effect.change == "untracked") change = Loc("bot_thr_change_untracked");
  if (effect.change == "staged") change = Loc("bot_thr_change_staged");
  if (effect.change == "unstaged") change = Loc("bot_thr_change_unstaged");
  if (effect.change == "staged_unstaged") change = Loc("bot_thr_change_partly");
  return FactsLine({kind, change, effect.deleted ? Loc("bot_thr_change_deleted") : hstring{},
                    NameText(effect.description), SizeOrNone(effect.byte_count)});
}

hstring StepLine(const urnet::SidecarLeftOpenStep& step) {
  const std::wstring branch = InSentence(step.branch);
  const std::wstring target = InSentence(step.target);
  hstring does;
  if (step.practice == urnet::SidecarLeftOpenPracticePull) {
    does = Say("bot_thr_step_pull", branch, target);
  } else if (step.remote.empty()) {
    does = Say("bot_thr_step_merge", branch, target);
  } else {
    does = Say("bot_thr_step_push", branch, target, InSentence(step.remote));
  }
  return FactsLine({step.conflict ? Loc("bot_thr_step_conflict") : hstring{}, does, NameText(step.destination),
                    step.update ? Loc("bot_thr_step_update") : hstring{},
                    step.after_branch.empty() ? hstring{} : Say("bot_thr_step_after", InSentence(step.after_branch)),
                    NameText(step.where), NameText(step.session)});
}

// What the person compares to the letter: a command, a check or a file's path. It wraps
// by the code block's own rule.
bool IsExact(const std::string& kind) {
  return kind == urnet::SidecarLeftOpenEffectCommand || kind == urnet::SidecarLeftOpenEffectCheck ||
         kind == urnet::SidecarLeftOpenEffectCommitFile || kind == urnet::SidecarLeftOpenEffectFile ||
         kind == urnet::SidecarLeftOpenEffectIgnoredFile;
}

// One line of what a review does. All of it is there: the person decides by it.
kit::Row RowOf(const Effect& effect) {
  if (effect.step) {
    return {.key = effect.key,
            .title = NameText(effect.step->repository),
            .whole = true,
            .supporting = StepLine(*effect.step)};
  }
  if (effect.loss) {
    const urnet::SidecarLeftOpenLoss& loss = *effect.loss;
    return {.key = effect.key,
            .title = NameText(loss.title),
            .whole = true,
            .supporting = FactsLine({NameText(loss.repository), NameText(loss.branch), PathText(loss.worktree),
                                     loss.device_name.empty() ? hstring{} : DeviceName(loss.device_name),
                                     SizeOrNone(loss.archive_bytes), UntilWords(loss.restore_until_millis)})};
  }
  return {.key = effect.key,
          .title = NameText(effect.text),
          .code = IsExact(effect.kind),
          .whole = true,
          .supporting = EffectWords(effect)};
}

// A line, and under it the text it is about: an answer as it would be sent.
class EffectRow final : public kit::WindowRow {
 public:
  explicit EffectRow(std::function<const Effect&(size_t index)> effectAt)
      : effectAt_(std::move(effectAt)), card_(root_) {
    preview_->root().Margin(xaml::ThicknessHelper::FromLengths(kEdge, 0, kEdge, kTight));
    root_.Children().Append(kit::RootOf(row_));
    root_.Children().Append(preview_->root());
  }
  kit::FrameworkElement root() const override { return card_.root(); }
  void Show(const kit::RowPlace& at) override {
    card_.Show(at);
    const Effect& effect = effectAt_(at.index);
    kit::ShowRow(row_, RowOf(effect), at.onCard, static_cast<int>(at.index), static_cast<int>(at.count));
    preview_->Show(NameText(effect.preview));
    SetShown(preview_->root(), !effect.preview.empty());
  }
  hstring Name() const override {
    const hstring preview = preview_->text();
    return preview.empty() ? kit::NameOf(row_) : kit::NameOf(row_) + L"\n" + preview;
  }

 private:
  const std::function<const Effect&(size_t index)> effectAt_;
  const std::shared_ptr<kit::RowView> row_ = kit::MakeRowView();
  controls::StackPanel root_;
  const std::shared_ptr<kit::CodeText> preview_ = kit::CodeText::Make();
  kit::CardRow card_;
};

bool HasContent(const Review& review) {
  return review.read &&
         (review.read->state == urnet::SidecarReadContent || review.read->state == urnet::SidecarReadEmpty);
}

// Whether what is shown may not be so any more: only a new reading can be confirmed.
bool IsPast(const Review& review) {
  return review.outcome_id == urnet::SidecarLeftOpenOutcomeChanged ||
         review.outcome_id == urnet::SidecarLeftOpenOutcomeRefused;
}

// What was shown before stays, and nothing can be confirmed by it.
bool CouldNotReadAgain(const Review& review) {
  return HasContent(review) && review.read->can_retry && !review.confirming;
}

}  // namespace

hstring LeftOpenVerb(const std::string& verb, const std::string& kind) {
  if (verb == urnet::SidecarLeftOpenDrop) return Loc("bot_thr_drop");
  if (verb == urnet::SidecarLeftOpenRestore) return Loc("bot_thr_restore");
  if (kind == urnet::SidecarLeftOpenProblem) return Loc("bot_thr_fixed");
  if (kind == urnet::SidecarLeftOpenQuestion) return Loc("bot_thr_reply");
  return Loc("bot_thr_finish");
}

LeftOpenReview::LeftOpenReview(AsksLeftOpen ask, std::function<void()> seen)
    : ask_(std::move(ask)),
      seen_(std::move(seen)),
      effects_(Loc("bot_thr_review"), Loc("something_went_wrong"),
               {.makeRow =
                    [this] {
                      return std::make_shared<EffectRow>(
                          [this](size_t index) -> const Effect& { return effects_.At(index); });
                    }},
               {.loadOlder = [this] { ask_([](const Controller& c) { c.loadOlderOfReview(); }); },
                .loadNewer = [this] { ask_([](const Controller& c) { c.loadNewerOfReview(); }); },
                .atNewest = [this](bool at) { ask_([at](const Controller& c) { c.setAtNewestOfReview(at); }); },
                .atEnd =
                    [this](bool at) {
                      atEnd_ = at;
                      Look();
                    }}),
      body_(effects_.root()) {
  said_ = kit::MakeText(L"KitDetailTextStyle");
  said_.TextWrapping(xaml::TextWrapping::Wrap);
  said_.MaxWidth(kReadableWidth);
}

void LeftOpenReview::Show(const Review& review) {
  effects_.Show(review.list, review.rows);
  review_ = review;
  // the list holds the rows
  review_.rows.reset();
  const bool readAgain = end_.Show(review_.version, IsPast(review_));
  effects_.ShowHead(Head());
  if (!end_.seen()) {
    // these rows may stand where others stood, whose end was in view
    if (readAgain && 0 < effects_.count()) {
      effects_.view().GoTo(effects_.At(0).key);
    } else {
      effects_.view().LayOut();
    }
    Look();
  }
  const hstring said = !review.outcome_id.empty()   ? NothingDoneWords(review.outcome_id)
                       : CouldNotReadAgain(review_) ? Loc("something_went_wrong")
                                                    : BlockedWords(review);
  const bool news = said_.Text() != said;
  SetWords(said_, said);
  body_.SetFoot(said.empty() ? nullptr : said_);
  if (news && !said.empty()) Announce(said_);
}

void LeftOpenReview::Look() {
  if (!HasContent(review_) || !review_.list) return;
  const bool whole = review_.query.empty() && review_.filter.empty() && !review_.read->refreshing &&
                     !review_.read->can_retry && (0 < effects_.count() || !review_.list->has_newer);
  if (!end_.Look(whole, effects_.count(), review_.list->has_older, atEnd_)) return;
  // not while the list is laid out
  root().DispatcherQueue().TryEnqueue(Living([this] { seen_(); }));
}

std::vector<kit::Action> LeftOpenReview::actions() {
  std::vector<kit::Action> actions{Main()};
  if (!actions[0].agrees || end_.seen() || effects_.count() == 0) return actions;
  actions[0].enabled = false;
  // to the last row there is; where more come after it, they are read then
  actions.push_back({.label = Loc("approval_more_below"),
                     .run = Living([this] {
                       if (0 < effects_.count()) effects_.view().GoTo(effects_.At(effects_.count() - 1).key);
                     }),
                     .plain = true});
  return actions;
}

kit::Action LeftOpenReview::Main() const {
  const int64_t version = review_.version;
  // what was shown is not so any more: it is read again before anything can be confirmed
  if (IsPast(review_) || CouldNotReadAgain(review_)) {
    return {.label = Loc("retry"),
            .run = [ask = ask_] { ask([](const Controller& c) { c.retryReview(); }); },
            .busy = review_.read && review_.read->refreshing};
  }
  // all of it is shown before it can be confirmed
  if (!review_.query.empty() || !review_.filter.empty()) {
    return {.label = Loc("bot_agents_show_all"),
            .run = [ask = ask_] { ask([](const Controller& c) { c.searchReview("", ""); }); }};
  }
  if (review_.can_review_answer) {
    return {.label = Loc("bot_thr_review"),
            .run = [ask = ask_, version] { ask([version](const Controller& c) { c.reviewAnswer(version); }); }};
  }
  return {.label = LeftOpenVerb(review_.verb, review_.kind),
          .run = [ask = ask_, version] { ask([version](const Controller& c) { c.confirm(version); }); },
          .danger = review_.verb == urnet::SidecarLeftOpenDrop,
          .enabled = review_.can_confirm,
          .busy = review_.confirming,
          .agrees = true};
}

std::vector<kit::Item> LeftOpenReview::Head() {
  std::vector<kit::Item> items;
  if (review_.untrusted) AddSaid(items, "untrusted", Loc("bot_thr_untrusted"), kit::Tone::Caution);
  if (!review_.title.empty()) {
    items.push_back({.key = "title", .part = kit::Words{NameText(review_.title), kit::WordsUse::Heading}});
  }
  if (!HasContent(review_)) {
    items.push_back({.key = "read",
                     .part = kit::Read{.view = ViewOfRead(review_.read,
                                                          {.failed = std::wstring(Loc("something_went_wrong"))}),
                                       .skeletonRowCount = 4,
                                       .retry = [this] { ask_([](const Controller& c) { c.retryReview(); }); }}});
    return items;
  }
  if (kit::Facts counts = CountsOf(review_); !counts.facts.empty()) {
    items.push_back({.key = "counts", .part = std::move(counts)});
  }
  int number = 0;
  for (const auto& note : ValuesOf(review_.notes)) {
    items.push_back({.key = "note-" + std::to_string(++number), .part = kit::Note{NoteWords(note)}});
  }
  AddNeeds(items);
  AddSearch(items);
  return items;
}

// What it needs of the person, and what they may change of it.
void LeftOpenReview::AddNeeds(std::vector<kit::Item>& items) {
  const int64_t version = review_.version;
  const bool enabled = !review_.confirming;
  if (review_.can_set_practice) {
    items.push_back({.key = "practice",
                     .part = kit::Choice{.name = LeftOpenVerb(review_.verb, review_.kind),
                                         .options = {{urnet::SidecarLeftOpenPracticeMerge, Loc("bot_thr_merge")},
                                                     {urnet::SidecarLeftOpenPracticePull, Loc("bot_thr_pull")}},
                                         .chosenKey = review_.practice,
                                         .chosen = [this, version, now = review_.practice](const std::string& practice) {
                                           if (practice == now) return;
                                           ask_([version, practice](const Controller& c) {
                                             c.setPractice(version, practice);
                                           });
                                         }}});
  }
  if (review_.question) {
    const auto& parts = ValuesOf(review_.question->parts);
    // the page's title is the question already
    const bool named = parts.size() == 1 && parts[0].question == review_.title;
    AddQuestionParts(items, "question-" + review_.item_key, parts, named, enabled,
                     {.choose =
                          [this](int64_t part, int64_t option, bool chosen) {
                            ask_([part, option, chosen](const Controller& c) { c.choose(part, option, chosen); });
                          },
                      .other =
                          [this](int64_t part, const std::string& text) {
                            ask_([part, text](const Controller& c) { c.setOther(part, !text.empty(), text); });
                          }},
                     fields_);
  } else if (review_.need_id == urnet::SidecarLeftOpenNeedAnswer) {
    const std::string key = "answer-" + review_.item_key;
    const TypedFields::Fill fill = fields_.Of(key, review_.answer);
    items.push_back({.key = key,
                     .part = kit::Field{.label = Loc("bot_thr_reply"),
                                        .text = fill.text,
                                        .fill = fill.number,
                                        .lines = 2,
                                        .enabled = enabled,
                                        .edited = [this, key](std::string text) {
                                          fields_.Typed(key, text);
                                          ask_([text](const Controller& c) { c.setAnswer(text); });
                                        }}});
  }
  kit::Group changes;
  if (review_.can_set_close_pull) {
    changes.rows.push_back({.key = "close-pull",
                            .title = Loc("bot_thr_close_pull"),
                            .whole = true,
                            .end = kit::End::Switch(review_.close_pull,
                                                    [this, version](bool on) {
                                                      ask_([version, on](const Controller& c) {
                                                        c.setClosePull(version, on);
                                                      });
                                                    }),
                            .enabled = enabled});
  }
  if (review_.can_set_always) {
    changes.rows.push_back({.key = "always",
                            .title = Loc("bot_thr_always"),
                            .whole = true,
                            .end = kit::End::Switch(review_.always,
                                                    [this, version](bool on) {
                                                      ask_([version, on](const Controller& c) { c.setAlways(version, on); });
                                                    }),
                            .enabled = enabled});
  }
  if (!changes.rows.empty()) items.push_back({.key = "changes", .part = std::move(changes)});
}

void LeftOpenReview::AddSearch(std::vector<kit::Item>& items) {
  if (!review_.can_search) return;
  items.push_back({.key = "search",
                   .part = kit::Search{.name = Loc("bot_thr_review_search"),
                                       .query = winrt::to_hstring(review_.query),
                                       .changed = [this](std::string words) {
                                         ask_([kind = review_.filter, words](const Controller& c) {
                                           c.searchReview(kind, words);
                                         });
                                       }}});
  kit::Filters kinds;
  const auto add = [&](const char* kind, const hstring& name, int64_t count) {
    if (count <= 0) return;
    kinds.filters.push_back(
        {kind, Say("bot_sessions_group_count", std::wstring(name), CountIn(count)), review_.filter == kind});
  };
  add(urnet::SidecarLeftOpenEffectCommitFile, Loc("bot_thr_commit_files"), review_.commit_file_count);
  add(urnet::SidecarLeftOpenEffectCommit, Loc("bot_thr_commits"), review_.commit_count);
  add(urnet::SidecarLeftOpenEffectFile, Loc("bot_thr_files"), review_.file_count);
  add(urnet::SidecarLeftOpenEffectStash, Loc("bot_thr_stashes"), review_.stash_count);
  add(urnet::SidecarLeftOpenEffectIgnoredFile, Loc("bot_thr_ignored"), review_.ignored_count);
  if (kinds.filters.empty()) return;
  kinds.toggled = [this](const std::string& kind, bool on) {
    ask_([kind = on ? kind : std::string(), words = review_.query](const Controller& c) { c.searchReview(kind, words); });
  };
  items.push_back({.key = "kinds", .part = std::move(kinds)});
}

}  // namespace urnw::sidecar::bot
