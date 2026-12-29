// Assistants (owner decisions 1593, 1596, 1597, 1613): whether this computer, or a cloud computer
// of the person's, lets in assistants from outside, the address they take, and every one that was
// let in on any of the person's computers, each with Remove. Letting one in is a request under Approvals. What may be done
// is the sdk's to say (sidecar_assistants_view_controller.go).
//
// An assistant's name and site are its own words: they stand as they are, never as a link and
// never as checked.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Settings/LastingWords.h"
#include "Sidecar/Areas/Settings/Settings.h"
#include "Sidecar/Core/AssistantsWords.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::settings {
namespace {

using Controller = urnet::SidecarAssistantsViewController;
using Snapshot = urnet::SidecarAssistantsSnapshot;
using Here = urnet::SidecarAssistantsHere;
using Cloud = urnet::SidecarAssistantsCloud;
using Assistant = urnet::SidecarStandingApproval;
using kit::hstring;

constexpr const char* kAssistants = "assistants";

hstring AssistantName(const Assistant& assistant) {
  return assistant.name.empty() ? Loc("approval_field_assistant") : NameText(assistant.name);
}

hstring ComputerName(const std::string& name) {
  return name.empty() ? Loc("remote_harnesses_unnamed") : NameText(name);
}

hstring StateWords(const Here& here) {
  const char* key = AssistantsStateKey(here.state_id, here.refusal_id);
  if (!key) return {};
  return here.state_id == urnet::SidecarAssistantsTaking ? Say(key, InSentence(bot::ClockText(here.window_end_millis)))
                                                         : Loc(key);
}

hstring ThroughWords(const Assistant& assistant) {
  return Say("assistants_through", InSentence(ComputerName(assistant.device_name)));
}

hstring UntilWords(const Assistant& assistant) {
  return assistant.expires_at_millis == 0 ? hstring{}
                                          : Say("assistants_until", InSentence(DayText(assistant.expires_at_millis)));
}

hstring ReadsWords(const Assistant& assistant) {
  return bot::RowLines({assistant.reads_files ? Loc("approval_word_assistant_files") : hstring{},
                        assistant.reads_mail ? Loc("approval_word_assistant_mail") : hstring{},
                        assistant.reads_sessions ? Loc("approval_word_assistant_sessions") : hstring{},
                        assistant.reads_network ? Loc("approval_word_assistant_network") : hstring{}});
}

hstring NoticeWords(const urnet::SidecarAssistantsNotice& notice) {
  if (notice.id != urnet::SidecarAssistantsNoticeRemove) {
    const char* key = AssistantsNoticeKey(notice.id);
    return key ? Loc(key) : hstring{};
  }
  const std::string& outcome = notice.outcome_id;
  if (outcome == urnet::SidecarStandingOutcomeDone || outcome == urnet::SidecarStandingOutcomeGone) {
    return Loc("assistants_removed");
  }
  return LastingOutcome(outcome, notice.assistant ? &*notice.assistant : nullptr);
}

class AssistantsScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit AssistantsScreen(const ScreenContext& context) : ControllerScreen(context, Loc("assistants_title")) {
    Open(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openAssistantsViewController(api); });
  }

  // The page of one of a preview's.
  void OpenAssistant(const std::string& key) {
    open_ = key;
    Redraw();
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    Redraw();
  }

 private:
  void Redraw() {
    const Assistant* open = OpenNow();
    std::vector<kit::Item> items;
    items.push_back({.key = "note", .part = kit::Note{Loc("assistants_note")}});
    AddNotice(items, open);
    items.push_back(ReadItem(shown_ ? &*shown_ : nullptr, {.failed = std::wstring(Loc("assistants_list_unread"))}));
    if (shown_ && HasContent(*shown_)) {
      if (shown_->here) AddHere(items, *shown_->here, shown_->act_id);
      AddComputers(items, *shown_);
      AddClouds(items, *shown_);
      AddAssistants(items, *shown_);
    }
    Show(std::move(items));
    ShowAssistant(open);
    ShowQuestion(shown_ && shown_->review ? &*shown_->review : nullptr);
  }

  // The one whose page is open; one that ended, here or on another device, takes it along.
  const Assistant* OpenNow() {
    if (shown_ && HasContent(*shown_)) {
      for (const Assistant& assistant : ValuesOf(shown_->assistants)) {
        if (!open_.empty() && assistant.key == open_) return &assistant;
      }
    }
    open_.clear();
    return nullptr;
  }

  void AddNotice(std::vector<kit::Item>& items, const Assistant* open) {
    if (!shown_ || !shown_->notice || shown_->review) return;
    const auto& notice = *shown_->notice;
    // its own page says it
    if (open && notice.assistant && notice.assistant->key == open->key && !open->outcome_id.empty()) return;
    const hstring words = NoticeWords(notice);
    if (words.empty()) return;
    items.push_back(MessageItem("notice", words, kit::Action{.label = Loc("got_it"), .run = [this] {
                                                               Act([](const Controller& c) { c.dismissNotice(); });
                                                             }}));
  }

  // ---- this computer, and one in a cloud ----

  // What the buttons under one computer ask.
  struct ComputerActs {
    std::function<void()> connect;
    std::function<void()> turnOn;
    std::function<void()> turnOff;
  };

  void AddHere(std::vector<kit::Item>& items, const Here& here, const std::string& actId) {
    items.push_back({.key = "here-title", .part = kit::SectionTitle{Loc("assistants_here")}});
    AddComputer(items, "", here, actId,
                {.connect = [this] { Act([](const Controller& c) { c.connect(); }); },
                 .turnOn = [this] { Act([](const Controller& c) { c.askTurnOn(); }); },
                 .turnOff = [this] { Act([](const Controller& c) { c.askTurnOff(); }); }});
  }

  // How one computer stands, with its address and its buttons. `of` keeps the items of one apart
  // from another's.
  void AddComputer(std::vector<kit::Item>& items, const std::string& of, const Here& here, const std::string& actId,
                   const ComputerActs& acts) {
    const hstring state = StateWords(here);
    if (here.state_id == urnet::SidecarAssistantsAsked) {
      items.push_back(ApprovalsItem(of + "asked", state));
    } else if (!state.empty()) {
      items.push_back(MessageItem(of + "state", state));
    }
    if (!here.address.empty()) {
      items.push_back({.key = of + "address",
                       .part = kit::Group{{{.key = of + "address",
                                            .title = bot::PathText(here.address),
                                            .code = true,
                                            .whole = true,
                                            .supporting = Loc("assistants_address"),
                                            .end = CopyEnd(here.address)}}}});
      items.push_back({.key = of + "awake", .part = kit::Note{Loc("assistants_awake")}});
    }
    if (0 < here.waiting_count) {
      items.push_back(ApprovalsItem(of + "waiting", SayCount("assistants_waiting", here.waiting_count, here.waiting_count)));
    }
    AddButtons(items, of, here, actId, acts);
  }

  // What waits under Approvals, and the way there.
  kit::Item ApprovalsItem(const std::string& key, const hstring& words) {
    return {.key = key,
            .part = kit::Group{{{.key = key,
                                 .title = words,
                                 .whole = true,
                                 .end = kit::End::Go(),
                                 .press = [this] { context().open({"pending_approvals", ""}); }}}}};
  }

  void AddButtons(std::vector<kit::Item>& items, const std::string& of, const Here& here, const std::string& actId,
                  const ComputerActs& acts) {
    std::vector<kit::Action> actions;
    if (here.can_connect || actId == urnet::SidecarAssistantsActConnect) {
      // it lets nobody in by itself, so it asks nothing
      actions.push_back({.label = Loc("assistants_connect"),
                         .run = acts.connect,
                         .busy = actId == urnet::SidecarAssistantsActConnect});
    }
    if (here.can_turn_on || actId == urnet::SidecarAssistantsActTurnOn) {
      actions.push_back({.label = Loc("assistants_turn_on"),
                         .run = acts.turnOn,
                         .busy = actId == urnet::SidecarAssistantsActTurnOn});
    }
    const bool leads = !actions.empty();
    if (here.can_turn_off || actId == urnet::SidecarAssistantsActTurnOff) {
      actions.push_back({.label = Loc("assistants_turn_off"),
                         .run = acts.turnOff,
                         .danger = true,
                         .busy = actId == urnet::SidecarAssistantsActTurnOff});
    }
    if (actions.empty()) return;
    items.push_back({.key = of + "acts", .part = kit::Actions{.actions = std::move(actions), .primary = leads}});
  }

  // The address itself, which the assistant takes, never the text on the screen.
  kit::End CopyEnd(const std::string& address) {
    return kit::End::Act({.label = Loc("copy"), .run = [this, address] { Copy(winrt::to_hstring(address)); }});
  }

  // ---- the others ----

  void AddComputers(std::vector<kit::Item>& items, const Snapshot& now) {
    const auto& computers = ValuesOf(now.computers);
    if (computers.empty() && !now.computers_unread) return;
    items.push_back({.key = "computers-title", .part = kit::SectionTitle{Loc("assistants_computers")}});
    if (now.computers_unread) {
      items.push_back({.key = "computers-unread", .part = kit::Note{Loc("assistants_computers_unread")}});
      return;
    }
    kit::Group group;
    for (const auto& computer : computers) {
      group.rows.push_back({.key = "computer-" + computer.device_id,
                            .title = ComputerName(computer.device_name),
                            .supporting = bot::PathText(computer.address),
                            .end = CopyEnd(computer.address)});
    }
    items.push_back({.key = "computers", .part = std::move(group)});
    items.push_back({.key = "computers-awake", .part = kit::Note{Loc("assistants_awake")}});
  }

  // The person's cloud computers that run now, each as this computer is.
  void AddClouds(std::vector<kit::Item>& items, const Snapshot& now) {
    const auto& clouds = ValuesOf(now.clouds);
    if (clouds.empty() && !now.clouds_unread) return;
    items.push_back({.key = "clouds-title", .part = kit::SectionTitle{Loc("assistants_clouds")}});
    if (now.clouds_unread) {
      items.push_back({.key = "clouds-unread", .part = kit::Note{Loc("assistants_clouds_unread")}});
      return;
    }
    for (const Cloud& cloud : clouds) {
      const std::string of = "cloud-" + cloud.key + "-";
      items.push_back({.key = of + "name", .part = kit::Words{ComputerName(cloud.name), kit::WordsUse::Heading}});
      if (!cloud.status) continue;
      AddComputer(items, of, *cloud.status, cloud.act_id,
                  {.connect = [this, key = cloud.key] { Act([key](const Controller& c) { c.connectCloud(key); }); },
                   .turnOn = [this, key = cloud.key] { Act([key](const Controller& c) { c.askTurnOnCloud(key); }); },
                   .turnOff = [this, key = cloud.key] { Act([key](const Controller& c) { c.askTurnOffCloud(key); }); }});
    }
    items.push_back({.key = "clouds-note", .part = kit::Note{Loc("assistants_clouds_note")}});
  }

  void AddAssistants(std::vector<kit::Item>& items, const Snapshot& now) {
    items.push_back({.key = "list-title", .part = kit::SectionTitle{Loc("assistants_list")}});
    const auto& assistants = ValuesOf(now.assistants);
    if (now.assistants_unread || assistants.empty()) {
      items.push_back(
          {.key = "list-none",
           .part = kit::Note{now.assistants_unread ? Loc("assistants_list_unread") : Loc("assistants_empty")}});
      return;
    }
    kit::Group group;
    for (const Assistant& assistant : assistants) group.rows.push_back(RowOf(assistant));
    items.push_back({.key = "list", .part = std::move(group)});
  }

  kit::Row RowOf(const Assistant& assistant) {
    return {.key = assistant.key,
            .title = AssistantName(assistant),
            .whole = true,
            .supporting = bot::RowLines({FactsLine({ThroughWords(assistant), UntilWords(assistant)}),
                                         LastingOutcome(assistant.outcome_id, &assistant)}),
            .end = assistant.is_taking_back ? kit::End::Busy(Loc("assistants_remove")) : kit::End::Go(),
            .press = [this, key = assistant.key] { OpenAssistant(key); }};
  }

  // ---- one of them ----

  void ShowAssistant(const Assistant* open) {
    if (!open) {
      CloseInner();
      return;
    }
    OpenInner(open->key, AssistantName(*open), [this] { OpenAssistant({}); });
    std::vector<kit::Item> items;
    items.push_back({.key = "facts", .part = FactsOf(*open)});
    const hstring outcome = LastingOutcome(open->outcome_id, open);
    if (!outcome.empty()) items.push_back(MessageItem("outcome", outcome));
    if (open->can_take_back || open->is_taking_back) {
      std::vector<kit::Action> actions{
          {.label = Loc("assistants_remove"),
           .run = [this, key = open->key] { Act([key](const Controller& c) { c.askRemove(key); }); },
           .danger = true,
           .busy = open->is_taking_back}};
      items.push_back({.key = "remove", .part = kit::Actions{.actions = std::move(actions)}});
    } else if (const hstring blocked = LastingBlocked(*open); !blocked.empty() && blocked != outcome) {
      items.push_back({.key = "blocked", .part = kit::Note{blocked}});
    }
    ShowInner(std::move(items));
  }

  static kit::Group FactsOf(const Assistant& assistant) {
    kit::Group facts;
    const auto add = [&facts](const char* key, const hstring& title, const hstring& line = {}) {
      if (title.empty()) return;
      facts.rows.push_back({.key = key, .title = title, .whole = true, .supporting = line});
    };
    add("name", AssistantName(assistant), Loc("assistants_own_name"));
    if (!assistant.assistant_site.empty()) {
      add("site", Loc("approval_field_assistant_site"), bot::PathText(assistant.assistant_site));
    }
    if (const hstring reads = ReadsWords(assistant); !reads.empty()) {
      add("reads", Loc("approval_field_assistant_reads"), reads);
    }
    add("changes", Loc("approval_field_assistant_changes"),
        assistant.may_change ? Loc("approval_word_assistant_also_changes") : Loc("approval_word_assistant_reads_only"));
    add("computer", ThroughWords(assistant));
    add("end", UntilWords(assistant));
    if (const hstring approved = LastingApproved(assistant); approved.empty()) {
      add("approved", DateTimeText(assistant.approved_at_millis));
    } else {
      add("approved", approved, DateTimeText(assistant.approved_at_millis));
    }
    return facts;
  }

  // ---- the question before each act ----

  void ShowQuestion(const urnet::SidecarAssistantsReview* review) {
    SheetParts parts;
    hstring text;
    const std::string act = review ? review->act_id : std::string();
    if (act == urnet::SidecarAssistantsActTurnOn && review->cloud) {
      parts.title = Say("assistants_cloud_turn_on_ask", InSentence(ComputerName(review->cloud->name)));
      text = Loc("assistants_cloud_turn_on_body");
      // over the button, and never scrolled away
      if (review->warning_id == urnet::SidecarAssistantsWarningCathedral) {
        AddSaid(parts.foot, "warning", Loc("assistants_cloud_cathedral"), kit::Tone::Caution);
      }
      parts.action.label = Loc("assistants_turn_on");
    } else if (act == urnet::SidecarAssistantsActTurnOn) {
      parts.title = Loc("assistants_turn_on_ask");
      text = Loc("assistants_turn_on_body");
      parts.action.label = Loc("assistants_turn_on");
    } else if (act == urnet::SidecarAssistantsActTurnOff) {
      parts.title = Loc("assistants_turn_off_ask");
      text = review->assistant_count == 0
                 ? Loc("assistants_turn_off_none")
                 : SayCount("assistants_turn_off_body", review->assistant_count, review->assistant_count);
      parts.action.label = Loc("assistants_turn_off");
    } else if (act == urnet::SidecarAssistantsActRemove && review->assistant) {
      parts.title = Say("assistants_remove_ask", InSentence(AssistantName(*review->assistant)));
      text = Loc("assistants_remove_body");
      parts.action.label = Loc("assistants_remove");
    } else {
      question_.Close();
      return;
    }
    parts.items.push_back({.key = "text", .part = kit::Words{text}});
    parts.action.run = [this, revision = review->revision] {
      Act([revision](const Controller& c) { c.confirm(revision); });
    };
    parts.action.danger = act != urnet::SidecarAssistantsActTurnOn;
    // it says who reads what from then on, or what ends: read to its end first
    parts.action.agrees = true;
    parts.asked = review->revision;
    question_.Show(root(), context(), std::move(parts), [this] { Act([](const Controller& c) { c.cancelReview(); }); });
  }

  std::optional<Snapshot> shown_;
  // the assistant whose page is open
  std::string open_;
  // last, so it closes while what it draws still stands
  SheetSlot question_;
};

// ---- to look at with no account ------------------------------------------------

constexpr int64_t kSampleTime = 1'766'000'000'000;

Assistant SampleAssistant(int number, const char* name) {
  Assistant assistant;
  assistant.key = std::to_string(number);
  assistant.kind_id = urnet::SidecarStandingKindAssistant;
  assistant.group_id = urnet::SidecarStandingGroupAssistants;
  assistant.name = name;
  assistant.assistant_site = "https://assistant.example/back";
  assistant.device_name = "studio";
  assistant.reads_files = assistant.reads_sessions = true;
  assistant.approved_on_device_name = "Pixel 9";
  assistant.approved_at_millis = kSampleTime;
  assistant.expires_at_millis = kSampleTime + 90 * int64_t{86'400'000};
  assistant.can_take_back = true;
  return assistant;
}

Snapshot SampleHere(const char* state) {
  Snapshot now;
  now.read = SampleRead("content");
  now.here = Here{};
  now.here->state_id = state;
  return now;
}

// It is on, with two assistants, and another computer of the person's is too.
Snapshot SampleOn(const char* state) {
  Snapshot now = SampleHere(state);
  now.here->address = "https://studio.sam-home.assistants.example/mcp";
  now.here->can_turn_off = true;
  now.assistants_size_id = urnet::SidecarSizeSmall;
  urnet::SidecarAssistantsComputer computer;
  computer.device_id = "2";
  computer.device_name = "office-desktop";
  computer.address = "https://office-desktop.sam-home.assistants.example/mcp";
  now.computers = urnet::SidecarAssistantsComputerList{computer};
  now.computers->push_back(computer);
  now.computers->back().device_id = "3";
  now.computers->back().device_name.clear();
  Assistant second =
      SampleAssistant(2, "An assistant with quite a long name of its own that goes on for a line and more");
  second.reads_mail = second.reads_network = second.may_change = true;
  second.can_take_back = false;
  second.blocked_id = urnet::SidecarStandingBlockedElsewhere;
  second.ends_on_device_name = "office-desktop";
  now.assistants = urnet::SidecarStandingApprovalList{SampleAssistant(1, "Claude"), std::move(second)};
  return now;
}

void AddSamples(Areas& areas) {
  const auto add = [&areas](const char* name, Snapshot sample, const char* open = "") {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail =
                                [sample = std::move(sample), open](const ScreenContext& context) {
                                  auto screen = std::make_shared<AssistantsScreen>(context);
                                  screen->ShowSample(sample);
                                  screen->OpenAssistant(open);
                                  return screen;
                                },
                            .at = {{"settings"}, {kAssistants}}});
  };
  Snapshot off = SampleHere(urnet::SidecarAssistantsOff);
  off.here->can_turn_on = true;
  add("assistants-off", off);
  Snapshot asksOn = off;
  asksOn.review = urnet::SidecarAssistantsReview{.revision = "turn_on:0", .act_id = urnet::SidecarAssistantsActTurnOn};
  add("assistants-ask-on", asksOn);
  Snapshot turning = off;
  turning.here->can_turn_on = false;
  turning.act_id = urnet::SidecarAssistantsActTurnOn;
  add("assistants-turning-on", turning);
  Snapshot cant = SampleHere(urnet::SidecarAssistantsCantServe);
  cant.here->refusal_id = urnet::SidecarAssistantsRefusedDevice;
  cant.assistants = urnet::SidecarStandingApprovalList{SampleAssistant(1, "Claude")};
  cant.computers_unread = true;
  add("assistants-cant-serve", cant);
  Snapshot unread = SampleHere(urnet::SidecarAssistantsUnread);
  unread.here->can_turn_on = unread.assistants_unread = true;
  add("assistants-unread", unread);
  add("assistants-connecting", SampleOn(urnet::SidecarAssistantsConnecting));
  Snapshot on = SampleOn(urnet::SidecarAssistantsOn);
  on.here->can_connect = true;
  add("assistants", on);
  Snapshot taking = SampleOn(urnet::SidecarAssistantsTaking);
  taking.here->window_end_millis = kSampleTime;
  taking.here->waiting_count = 2;
  add("assistants-taking", taking);
  Snapshot clouds = on;
  const auto cloud = [](const char* id, const char* name, const char* state) {
    Cloud made;
    made.key = id;
    made.name = name;
    made.status = Here{};
    made.status->state_id = state;
    return made;
  };
  Cloud serves = cloud("1", "northwind-agents", urnet::SidecarAssistantsOn);
  serves.status->address = "https://northwind-agents.sam-home.assistants.example/mcp";
  serves.status->can_connect = serves.status->can_turn_off = true;
  Cloud asked = cloud("2", "northwind-search", urnet::SidecarAssistantsAsked);
  asked.status->can_turn_off = true;
  Cloud closed = cloud("3", "northwind-build", urnet::SidecarAssistantsCantServe);
  closed.status->refusal_id = "no_internet";
  Cloud idle = cloud("4", "northwind-spare", urnet::SidecarAssistantsOff);
  idle.status->can_turn_on = true;
  clouds.clouds = urnet::SidecarAssistantsCloudList{serves, asked, closed, idle};
  add("assistants-clouds", clouds);
  Snapshot asksCloud = clouds;
  asksCloud.review = urnet::SidecarAssistantsReview{.revision = "turn_on:4", .act_id = urnet::SidecarAssistantsActTurnOn};
  asksCloud.review->cloud = idle;
  asksCloud.review->warning_id = urnet::SidecarAssistantsWarningCathedral;
  add("assistants-ask-cloud", asksCloud);
  add("assistants-one", on, "1");
  add("assistants-one-elsewhere", on, "2");
  Snapshot asksOff = on;
  asksOff.review = urnet::SidecarAssistantsReview{
      .revision = "turn_off:2", .act_id = urnet::SidecarAssistantsActTurnOff, .assistant_count = 2};
  add("assistants-ask-off", asksOff);
  Snapshot asksRemove = on;
  asksRemove.review = urnet::SidecarAssistantsReview{
      .revision = "remove:1", .act_id = urnet::SidecarAssistantsActRemove, .assistant = on.assistants->front()};
  add("assistants-ask-remove", asksRemove, "1");
  Snapshot told = off;
  told.notice = urnet::SidecarAssistantsNotice{.id = urnet::SidecarAssistantsNoticeNotKept};
  add("assistants-not-kept", told);
  Snapshot stands = on;
  stands.assistants->front().outcome_id = urnet::SidecarStandingOutcomeNotConfirmed;
  add("assistants-not-removed", stands, "1");
}

}  // namespace

void AddAssistants(Areas& areas) {
  areas.AddScreen(kAssistants, MakesScreen<AssistantsScreen>());
  AddSamples(areas);
}

}  // namespace urnw::sidecar::settings
