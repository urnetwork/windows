// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/PrivateInput.h"

#include <chrono>
#include <exception>
#include <string_view>
#include <utility>

#include "Log.h"
#include "Sidecar/Areas/Settings/Settings.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::settings {

namespace controls = winrt::Microsoft::UI::Xaml::Controls;

using winrt::hstring;
using winrt::Microsoft::UI::Dispatching::DispatcherQueue;
using Asked = urnet::SidecarHumanInputSnapshot;
using Field = urnet::SidecarHumanInputField;
using Shows = PrivateInputRules::Shows;

namespace {

constexpr std::chrono::seconds kTryAgainAfter{1};
// about what the dialog shows of it at once
constexpr int64_t kLongCall = 600;

// Why to read the address twice, "" for no reason.
hstring AddressWords(std::string_view flag) {
  if (flag.empty()) return {};
  if (flag == urnet::SidecarHumanInputAddressPlainHttp) return Loc("private_address_http");
  if (flag == urnet::SidecarHumanInputAddressPunycode) return Loc("private_address_letters");
  if (flag == urnet::SidecarHumanInputAddressLookalike) return Loc("private_address_lookalike");
  if (flag == urnet::SidecarHumanInputAddressIp) return Loc("private_address_number");
  return Loc("private_address_unreadable");
}

// How an enclave reaches the internet, "" where this build has no words that are surely
// true.
hstring InternetWords(std::string_view egress) {
  if (egress == "none") return Loc("private_egress_none");
  if (egress == "direct") return Loc("private_egress_direct");
  if (egress == "auto" || egress == "exits") return Loc("private_egress_network");
  return {};
}

hstring EndedWords(std::string_view reason) {
  if (reason == urnet::SidecarHumanInputNotConfirmed) return Loc("private_ended_check");
  if (reason == urnet::SidecarHumanInputExpired) return Loc("private_ended_late");
  return Loc("private_ended_run");
}

hstring TitleOf(const Asked& now) {
  std::string labels;
  for (const Field& field : ValuesOf(now.fields)) {
    if (!labels.empty()) labels += ", ";
    labels += field.label;
  }
  if (now.agent.empty() || labels.empty()) return Loc("private_prompt");
  return Say("private_prompt_agent", InSentence(now.agent), InSentence(labels));
}

}  // namespace

PrivateInput::PrivateInput(kit::FrameworkElement over, ScreenContext context, std::function<void()> secret)
    : over_(std::move(over)),
      context_(std::move(context)),
      secret_(std::move(secret)),
      main_(context_.host.MakeLoops().main),
      holder_(context_.host.MakeLoops(), [this](const std::shared_ptr<const PrivateInputSnapshot>& snapshot) {
        Take(snapshot ? &snapshot->now : nullptr);
      }) {
  context_.show = [this, show = context_.show](const controls::ContentDialog& dialog) {
    refused_ = !show(dialog);
    return !refused_;
  };
  retry_ = DispatcherQueue::GetForCurrentThread().CreateTimer();
  retry_.Interval(kTryAgainAfter);
  retry_.IsRepeating(false);
  retry_.Tick([this](const auto&, const auto&) { Draw(); });
}

PrivateInput::~PrivateInput() { retry_.Stop(); }

// An unanswered request stays with the daemon when the controller goes.
void PrivateInput::OnHost() {
  const std::shared_ptr<const Attached> attached = context_.host.attached();
  const std::optional<uint64_t> generation = attached ? std::optional(context_.host.generation()) : std::nullopt;
  if (generation == openedFor_) return;
  openedFor_ = generation;
  now_ = {};
  if (rules_.OnHost()) Forget();
  Draw();
  if (!attached) {
    holder_.Close();
    return;
  }
  holder_.Open([attached] { return PrivateInputController{attached->sidecar.openHumanInputViewController()}; });
}

void PrivateInput::SetLocked(bool locked) {
  if (rules_.SetLocked(locked)) Forget();
  Draw();
}

void PrivateInput::ShowSample(const Asked& sample) { Take(&sample); }

void PrivateInput::Take(const Asked* now) {
  now_ = now ? *now : Asked{};
  if (rules_.OnSnapshot({.requestId = now_.request_id, .hasEnded = !now_.ended_reason.empty()})) Forget();
  Draw();
}

void PrivateInput::SetOpen(bool open) {
  if (std::exchange(open_, open) != open) secret_();
}

void PrivateInput::Draw() {
  const std::string dialog = rules_.dialog();
  if (std::exchange(dialog_, dialog) != dialog) {
    // the last one goes without an answer
    retry_.Stop();
    slot_.Close();
  }
  // before it is up: no picture of the window has it
  SetOpen(!dialog.empty());
  if (dialog.empty()) return;
  slot_.Show(over_, context_, rules_.shows() == Shows::Request ? Request() : Ended(), [this] { Left(); });
}

void PrivateInput::Left() {
  if (std::exchange(refused_, false)) {
    SetOpen(false);
    retry_.Start();
  } else if (rules_.shows() == Shows::Request) {
    Decline();
  } else {
    holder_.Act([](const PrivateInputController& c) { c.dismissEnded(); });
    now_.ended_reason.clear();
    rules_.OnSnapshot({});
    Draw();
  }
}

SheetParts PrivateInput::Request() {
  const std::vector<Field>& fields = ValuesOf(now_.fields);
  SheetParts sheet{.title = TitleOf(now_), .leave = Loc("cancel")};
  // the same one again: the check on this computer wasn't passed
  if (now_.unverified) AddSaid(sheet.items, "again", Loc("private_unverified"), kit::Tone::Danger);
  // what a run read from outside comes before all that it says
  if (now_.tainted) AddSaid(sheet.items, "outside", Loc("private_outside"), kit::Tone::Caution);
  if (!now_.task.empty()) {
    // the agent wrote it: under its name, so it never reads as a sentence of ours
    sheet.items.push_back({.key = "task-title", .part = kit::SectionTitle{Loc("bot_agent_task")}});
    sheet.items.push_back({.key = "task", .part = kit::Words{NameText(now_.task)}});
  }
  sheet.items.push_back({.key = "call", .part = kit::Words{winrt::to_hstring(now_.call), kit::WordsUse::Code}});
  // a call whose end is out of sight says how much of it there is
  if (kLongCall < now_.call_char_count) {
    sheet.items.push_back({.key = "call-length", .part = kit::Note{Say("private_call_length", now_.call_char_count)}});
  }
  if (0 < now_.hidden_count) {
    AddSaid(sheet.items, "hidden", SayCount("programs_hidden_characters", now_.hidden_count, now_.hidden_count),
            kit::Tone::Caution);
  }
  if (!now_.destination.empty()) {
    sheet.items.push_back({.key = "destination", .part = kit::Words{bot::PathText(now_.destination)}});
  }
  AddSaid(sheet.items, "address",
          now_.resembles.empty() ? AddressWords(now_.destination_flag)
                                 : Say("private_address_resembles", InSentence(now_.resembles)),
          kit::Tone::Caution);
  if (now_.in_enclave) AddSaid(sheet.items, "stays", Loc("private_in_enclave"), kit::Tone::Caution);
  const hstring place = FactsLine({NameText(now_.provider), now_.label.empty() ? hstring{} : EvidenceWords(now_.label, true),
                                   InternetWords(now_.egress)});
  if (!place.empty()) sheet.items.push_back({.key = "place", .part = kit::Note{place}});
  if (!now_.can_submit) {
    // no field that would look as if it could be answered here
    sheet.items.push_back({.key = "elsewhere", .part = kit::Note{Loc("private_cannot_answer")}});
    return sheet;
  }
  answers_.resize(fields.size());
  for (size_t at = 0; at < fields.size(); ++at) AddAnswer(sheet.items, at);
  if (1 < now_.pending_count) {
    sheet.foot.push_back({.key = "more", .part = kit::Note{Say("private_more_waiting", now_.pending_count - 1)}});
  }
  sheet.action = {.label = Loc("private_submit"), .run = [this] { Submit(); }, .enabled = IsFilled(), .agrees = true};
  // what waits behind it is not what is asked
  Asked asked = now_;
  asked.version = asked.pending_count = 0;
  sheet.asked = AskedBy(asked);
  return sheet;
}

void PrivateInput::AddAnswer(std::vector<kit::Item>& items, size_t at) {
  const Field& field = (*now_.fields)[at];
  Answer& answer = answers_[at];
  const std::string key = "private-" + std::to_string(at);
  const hstring label = NameText(field.label);
  if (field.saved) {
    items.push_back({.key = key + "-label", .part = kit::Words{label}});
    items.push_back({.key = key, .part = kit::Note{Loc("private_saved_check")}});
    return;
  }
  if (!answer.field) answer.field = std::make_unique<SecretField>(SecretField::Settings{.changed = [this] { Draw(); }});
  items.push_back(answer.field->Of(key, label));
  // a saved one is never used at another address
  if (!field.saved_for.empty()) {
    items.push_back({.key = key + "-saved-for",
                     .part = kit::Note{Say(field.saved_for == now_.destination ? "private_saved_other_connection"
                                                                               : "private_saved_elsewhere",
                                           InSentence(label), InSentence(field.saved_for))}});
  }
  std::vector<kit::Row> rows;
  const auto add = [&](const char* id, const hstring& title, Use use) {
    rows.push_back({.key = key + id,
                    .title = title,
                    .whole = true,
                    .end = kit::End::Switch(answer.use == use, [this, at, use](bool on) {
                      if (answers_.size() <= at) return;
                      answers_[at].use = on ? use : Use::Once;
                      Draw();
                    })});
  };
  if (field.can_use_for_run) add("-run", Loc("private_use_run"), Use::Run);
  if (field.can_save) add("-save", Loc("private_save"), Use::Save);
  if (!rows.empty()) items.push_back({.key = key + "-use", .part = kit::Group{std::move(rows)}});
}

// Nothing was sent, and it says why.
SheetParts PrivateInput::Ended() const {
  return {.title = Loc("private_ended"), .items = {{.key = "ended", .part = kit::Words{EndedWords(now_.ended_reason)}}}};
}

bool PrivateInput::IsFilled() const {
  const std::vector<Field>& fields = ValuesOf(now_.fields);
  if (answers_.size() != fields.size()) return false;
  for (size_t at = 0; at < fields.size(); ++at) {
    if (!fields[at].saved && (!answers_[at].field || answers_[at].field->empty())) return false;
  }
  return true;
}

void PrivateInput::Submit() {
  if (!now_.can_submit || !IsFilled()) return;
  struct Value {
    // null for one that is saved: the sdk has it
    SecretPtr bytes;
    Use use = Use::Once;
  };
  const std::vector<Field>& fields = ValuesOf(now_.fields);
  auto values = std::make_shared<std::vector<Value>>();
  for (size_t at = 0; at < fields.size(); ++at) {
    if (fields[at].saved) {
      values->emplace_back();
    } else {
      values->push_back({answers_[at].field->Take(), answers_[at].use});
    }
  }
  Give([values](const PrivateInputController& controller, int64_t requestVersion) {
    const urnet::SidecarPrivateInputs inputs = urnet::newSidecarPrivateInputs();
    try {
      for (const Value& value : *values) {
        inputs.add(value.bytes ? value.bytes->data() : nullptr, value.bytes ? value.bytes->size() : 0,
                   value.use == Use::Run, value.use == Use::Save);
      }
      values->clear();
      controller.submit(requestVersion, inputs);
    } catch (...) {
      values->clear();
      inputs.close();
      throw;
    }
    inputs.close();
  });
}

void PrivateInput::Decline() {
  Give([](const PrivateInputController& controller, int64_t requestVersion) { controller.decline(requestVersion); });
}

void PrivateInput::Give(std::function<void(const PrivateInputController&, int64_t requestVersion)> act) {
  holder_.Act([act = std::move(act), requestVersion = now_.request_version, requestId = now_.request_id, main = main_, this,
               alive = std::weak_ptr<bool>(alive_)](const PrivateInputController& controller) {
    try {
      act(controller, requestVersion);
    } catch (const std::exception&) {
      // the request changed or ended meanwhile. The sdk's own words stay out of the log
      LogWarn("sidecar: the answer to a private input was not taken");
      main([this, alive, requestId] {
        if (!alive.lock()) return;
        rules_.OnNotTaken(requestId);
        Draw();
      });
    }
  });
  if (rules_.OnAnswered()) Forget();
  Draw();
}

// ---- something to look at ----------------------------------------------------------

namespace {

// The dialog over an empty page.
class PrivateInputSample final : public Screen {
 public:
  PrivateInputSample(const ScreenContext& context, const Asked& sample)
      : Screen(context, Loc("private_title")), input_(root(), context, [this] { ShowsSecret(input_.isOpen()); }) {
    ShowsWithoutSidecar();
    input_.ShowSample(sample);
  }

 private:
  PrivateInput input_;
};

// Every field is drawn empty: a preview has no secret, not even an invented one.
Asked Sample() {
  Asked asked;
  asked.version = asked.request_version = 1;
  asked.request_id = "sample";
  asked.pending_count = 1;
  asked.answer = urnet::SidecarHumanInputAnswerHere;
  asked.can_submit = true;
  asked.agent = "build-helper";
  asked.task = "Publish the test image of the api service.";
  asked.call = "docker login registry.example --username acme --password \u27e8Registry password\u27e9";
  asked.call_char_count = 79;
  asked.destination = "https://registry.example";
  asked.provider = "Google Cloud";
  asked.label = "A2";
  asked.egress = "exits";
  asked.fields = std::vector<Field>{
      {.label = "Registry password", .kind = "password", .can_use_for_run = true, .can_save = true}};
  return asked;
}

}  // namespace

void AddPrivateInput(Areas& areas) {
  const auto add = [&areas](const char* name, const Asked& sample) {
    areas.AddPreview(name, {.section = Section::Account, .detail = [sample](const ScreenContext& context) {
                              return std::make_shared<PrivateInputSample>(context, sample);
                            }});
  };
  add("private-input", Sample());

  Asked flagged = Sample();
  flagged.tainted = true;
  flagged.destination = "http://registry.example:8080";
  flagged.destination_flag = urnet::SidecarHumanInputAddressPlainHttp;
  flagged.hidden_count = 2;
  flagged.pending_count = 3;
  for (int line = 1; line <= 24; ++line) flagged.call += "\necho step " + std::to_string(line) + " of the release";
  flagged.call_char_count = static_cast<int64_t>(flagged.call.size());
  flagged.fields = std::vector<Field>{{.label = "Registry password", .kind = "password", .saved = true},
                                      {.label = "One-time code", .kind = "code"}};
  add("private-input-flagged", flagged);

  Asked again = Sample();
  again.unverified = again.in_enclave = true;
  again.destination = "https://docker.example";
  again.destination_flag = urnet::SidecarHumanInputAddressLookalike;
  again.resembles = "docker.com";
  again.fields->front().saved_for = "https://registry.example";
  add("private-input-again", again);

  Asked elsewhere = Sample();
  elsewhere.answer = urnet::SidecarHumanInputAnswerUnavailable;
  elsewhere.can_submit = false;
  add("private-input-elsewhere", elsewhere);

  Asked ended;
  ended.version = 2;
  ended.ended_reason = urnet::SidecarHumanInputNotConfirmed;
  add("private-input-ended", ended);
}

}  // namespace urnw::sidecar::settings
