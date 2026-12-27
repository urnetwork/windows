// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/ApprovalParts.h"

#include <algorithm>
#include <initializer_list>
#include <string_view>
#include <utility>

#include <nlohmann/json.hpp>

#include "PageContext.h"
#include "Sidecar/Areas/Account/SharedSessionWords.h"
#include "Sidecar/Areas/Account/TeamRepositoryWords.h"
#include "Sidecar/Areas/Settings/ApprovalKeys.h"
#include "Sidecar/Areas/Settings/ApprovalWords.h"
#include "Sidecar/Core/LeftToRight.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::settings {
namespace {

using Access = urnet::SidecarApprovalAccess;
using Detail = urnet::SidecarApprovalDetail;
using Field = urnet::SidecarApprovalField;
using Note = urnet::SidecarApprovalNote;
using Session = urnet::SidecarApprovalAgent;
using Value = urnet::SidecarApprovalNoteValue;
using kit::hstring;
using pages::Loc;

// Longer than this, a text is read as a text and not beside its name.
constexpr size_t kShortText = 120;

bool IsContent(const Value& value) { return value.kind_id == urnet::SidecarApprovalValueContent; }

// The value in the person's language, nothing where this build can't write it.
std::optional<hstring> ValueText(const Value& value) {
  const std::string& kind = value.kind_id;
  if (kind == urnet::SidecarApprovalValueCount) return kit::CountText(value.number);
  if (kind == urnet::SidecarApprovalValueTime) return DateTimeText(value.number);
  // without its time of day, which nobody has to know
  if (kind == urnet::SidecarApprovalValueDay) return DayText(value.number);
  if (kind == urnet::SidecarApprovalValueAmount) {
    if (value.text != "USD") return std::nullopt;
    return kit::MoneyText(value.number, kit::MoneyForm::Exact);
  }
  if (kind == urnet::SidecarApprovalValueWord) {
    const std::string_view key = ApprovalKey("approval_word_", value.id);
    if (!key.empty()) return Loc(key);
    return value.text.empty() ? std::nullopt : std::optional(NameText(value.text));
  }
  if (kind == urnet::SidecarApprovalValueContent || kind == urnet::SidecarApprovalValueDevice ||
      kind == urnet::SidecarApprovalValueMember || kind == urnet::SidecarApprovalValueCode) {
    return value.text.empty() ? Loc("none") : NameText(value.text);
  }
  return std::nullopt;
}

// Which browsers letting this one in also signs out, "" for any other note.
hstring SignsOutText(const Note& note) {
  SignedOut out;
  for (const Value& value : ValuesOf(note.values)) {
    if (value.id == "count") {
      out.count = value.number;
    } else if (value.id == "days") {
      out.days = value.number;
    } else if (value.id == "device") {
      // without a name the core's own sentence is the better one
      if (!value.text.empty()) out.device = NameText(value.text);
    } else if (value.id == "day") {
      out.day = ValueText(value).value_or(hstring{});
    }
  }
  return SignsOutWords(note.id, out);
}

// The note in this build's words, empty where they don't say all of it: then the core's own
// sentence stands, which has its values in it. The words name the line that the note is
// about, or the device that may have done the act already and when it began, or a time.
hstring NoteWords(const Note& note) {
  const std::string_view key = ApprovalKey("approval_note_", note.id);
  if (key.empty()) return {};
  if (SignsOutFormOf(note.id).known) return SignsOutText(note);
  const auto& values = ValuesOf(note.values);
  const std::wstring words = Localized(key);
  const bool names = words.find(L'{') != std::wstring::npos;
  if (!names || HasApprovalFieldLabel(note.field_id)) {
    if (!std::all_of(values.begin(), values.end(), IsContent)) return {};
    return names ? Say(key, InSentence(ApprovalFieldLabel(note.field_id))) : Loc(key);
  }
  // each keeps its own order in the sentence
  const auto valueOf = [&values](std::string_view id) -> std::optional<std::wstring> {
    const auto value = std::find_if(values.begin(), values.end(), [id](const Value& each) { return each.id == id; });
    if (value == values.end()) return std::nullopt;
    const std::optional<hstring> text = ValueText(*value);
    return text ? std::optional(InSentence(*text)) : std::nullopt;
  };
  const auto device = valueOf("device");
  const auto time = valueOf("time");
  if (words.find(L"{1}") == std::wstring::npos) {
    // the one it has a place for: a time alone, as when a recovery's device can get in
    const auto& named = time && values.size() == 1 ? time : device;
    return named ? Say(key, *named) : hstring{};
  }
  return device && time ? Say(key, *device, *time) : hstring{};
}

// Told letter by letter. A member goes by the id: this page has no names of others.
bool IsCode(const Value& value) {
  return value.kind_id == urnet::SidecarApprovalValueCode || value.kind_id == urnet::SidecarApprovalValueMember;
}

// With the number of the entry it belongs to, where there are several: "File 2".
hstring LabelOf(const Field& field) {
  const bool known = HasApprovalFieldLabel(field.label_id) || field.name.empty();
  const hstring label = known ? ApprovalFieldLabel(field.label_id) : NameText(field.name);
  if (field.entry_number <= 0) return label;
  return hstring{std::wstring{label} + L"\x00A0" + std::wstring{kit::CountText(field.entry_number)}};
}

// A text that is read by itself.
bool IsText(const Field& field) {
  if (field.changes) return false;
  if (field.outside) return true;
  const auto& values = ValuesOf(field.values);
  return std::any_of(values.begin(), values.end(), [](const Value& value) {
    return IsContent(value) && (kShortText < value.text.size() || value.text.find('\n') != std::string::npos);
  });
}

void AddValues(std::vector<kit::Item>& items, const std::string& key, const Note& note) {
  // the core's English holds its values
  if (NoteWords(note).empty()) return;
  kit::Facts about;
  for (const Value& value : ValuesOf(note.values)) {
    if (!IsContent(value)) continue;
    about.facts.push_back({ApprovalFieldLabel(value.id), ValueText(value).value_or(NameText(value.text))});
  }
  if (!about.facts.empty()) items.push_back({.key = key, .part = std::move(about)});
}

}  // namespace

hstring ApprovalNoteText(const Note& note) {
  const hstring words = NoteWords(note);
  return words.empty() ? NameText(note.text.empty() ? note.id : note.text) : words;
}

std::vector<hstring> ApprovalNoteTexts(const ApprovalNotes& notes) {
  std::vector<hstring> texts;
  for (const Note& note : ValuesOf(notes)) texts.push_back(ApprovalNoteText(note));
  return texts;
}

void AddApprovalMeanings(std::vector<kit::Item>& items, const std::string& key, const ApprovalNotes& notes) {
  int64_t i = 0;
  for (const Note& note : ValuesOf(notes)) {
    const std::string at = key + "-" + std::to_string(i++);
    items.push_back({.key = at, .part = kit::Words{ApprovalNoteText(note)}});
    AddValues(items, at + "-about", note);
  }
}

void AddApprovalWarnings(std::vector<kit::Item>& items, const std::string& key, const ApprovalNotes& notes) {
  int64_t i = 0;
  for (const Note& note : ValuesOf(notes)) {
    const std::string at = key + "-" + std::to_string(i++);
    AddSaid(items, at, ApprovalNoteText(note), kit::Tone::Caution);
    AddValues(items, at + "-about", note);
  }
}

kit::Fact ApprovalFact(const Field& field) {
  const auto& values = ValuesOf(field.values);
  kit::Fact fact{LabelOf(field), {}};
  // A date or a number that is the whole text gets its order from the kit. With any other
  // line in the text, also what it was before, each keeps its own.
  const bool alone = values.size() == 1 && !field.changes;
  std::wstring written;
  for (const Value& value : values) {
    const std::optional<hstring> text = ValueText(value);
    if (!text || text->empty()) {
      // one that can't be written leaves the whole line to the core's English
      written.clear();
      break;
    }
    written += (written.empty() ? L"" : L"\n") + (alone ? std::wstring{*text} : InSentence(*text));
  }
  if (written.empty()) {
    fact.value = ApprovalFieldValue(field.label_id, field.text, field.before, field.changes);
    return fact;
  }
  if (field.changes) {
    written += L"\n" + std::wstring{Loc("settings_calendar_before")} + L": " +
               InSentence(ApprovalFieldText(field.label_id, field.before));
  }
  fact.value = hstring{written};
  fact.code = !field.changes && std::all_of(values.begin(), values.end(), IsCode);
  return fact;
}

void AddApprovalLines(std::vector<kit::Item>& items, const std::string& key, const ApprovalFields& fields,
                      kit::Facts facts) {
  int64_t cards = 0;
  const auto endCard = [&] {
    if (facts.facts.empty()) return;
    items.push_back({.key = key + "-" + std::to_string(cards++), .part = std::exchange(facts, {})});
  };
  for (const Field& field : ValuesOf(fields)) {
    kit::Fact fact = ApprovalFact(field);
    // the person compares it with the one that the assistant shows: large, whole, and in every
    // language from the left
    if (field.label_id == "assistant_code") {
      endCard();
      const std::string at = key + "-code-" + std::to_string(cards++);
      items.push_back({.key = at + "-title", .part = kit::SectionTitle{fact.label}});
      items.push_back({.key = at, .part = kit::Words{hstring{LeftToRightText(std::wstring_view(fact.value))},
                                                     kit::WordsUse::Figure}});
      continue;
    }
    if (!IsText(field)) {
      facts.facts.push_back(std::move(fact));
      continue;
    }
    endCard();
    const std::string at = key + "-text-" + std::to_string(cards++);
    items.push_back({.key = at + "-title", .part = kit::SectionTitle{fact.label}});
    // no words of the page's: who reads them has to know before
    if (field.outside) items.push_back({.key = at + "-outside", .part = kit::Note{Loc("bot_run_untrusted_text")}});
    items.push_back({.key = at, .part = kit::Words{fact.value, kit::WordsUse::Code}});
  }
  endCard();
}

namespace {

// The agent read text from outside before it asked: how a request for access says it.
bool IsTainted(const Field& field) {
  return field.label_id == urnet::SidecarApprovalFieldTainted && field.text == "true" &&
         ValuesOf(field.values).empty();
}

bool SaysOutside(const Note& note) { return note.id == urnet::SidecarApprovalNoteRequestReadOutside; }

// Whether the page has to say that itself, beside its notes.
bool WarnsOfOutside(const ApprovalFields& allFields, const ApprovalNotes& allWarnings) {
  const auto& fields = ValuesOf(allFields);
  const auto& warnings = ValuesOf(allWarnings);
  return std::any_of(fields.begin(), fields.end(), IsTainted) &&
         std::none_of(warnings.begin(), warnings.end(), SaysOutside);
}

// The item's lines, without the warning, which stands over them, and the proposal, which
// is an id and stands with the other ids.
urnet::SidecarApprovalFieldList LinesOf(const ApprovalFields& fields) {
  urnet::SidecarApprovalFieldList lines;
  for (const Field& field : ValuesOf(fields)) {
    if (!IsTainted(field) && field.label_id != urnet::SidecarApprovalFieldProposal) lines.push_back(field);
  }
  return lines;
}

// Who asks, by address or by device; "" where the network has a name for neither.
hstring AsksText(const Access& access) {
  return NameText(access.person_name.empty() ? access.device_name : access.person_name);
}

// The lines of a request for a session without those that AddSession says: none of them where
// this app has no words for what it gives.
ApprovalFields UnnamedLinesOf(const Detail& detail, const Session& session) {
  if (account::SessionLevelText(session.level_id).empty()) return detail.fields;
  urnet::SidecarApprovalFieldList lines;
  for (const Field& field : ValuesOf(detail.fields)) {
    const std::string& label = field.label_id;
    const bool said = (label == urnet::SidecarApprovalFieldTarget && !session.agent_name.empty()) ||
                      (label == urnet::SidecarApprovalFieldFor && !session.person_name.empty()) ||
                      label == urnet::SidecarApprovalFieldAccess || label == urnet::SidecarApprovalFieldUntil ||
                      label == urnet::SidecarApprovalFieldReason;
    if (!said) lines.push_back(field);
  }
  return lines;
}

// The request's lines without those that its names say. An access that this app has no words
// for stays as the core wrote it.
ApprovalFields UnnamedLines(const Detail& detail) {
  if (detail.agent) return UnnamedLinesOf(detail, *detail.agent);
  if (!ApprovalIsNamed(detail)) return detail.fields;
  const bool access = !account::SharedAccessText(detail.access->access_id).empty();
  urnet::SidecarApprovalFieldList lines;
  for (const Field& field : ValuesOf(detail.fields)) {
    const std::string& label = field.label_id;
    // an unnamed person's id stands nowhere else
    const bool person = label == urnet::SidecarApprovalFieldFor && !detail.access->person_name.empty();
    const bool said = label == urnet::SidecarApprovalFieldTarget || person ||
                      label == urnet::SidecarApprovalFieldUntil || label == urnet::SidecarApprovalFieldReason ||
                      (access && label == urnet::SidecarApprovalFieldAccess);
    if (!said) lines.push_back(field);
  }
  return lines;
}

void AddAccess(kit::Facts& about, const Access& access) {
  about.facts.push_back({Loc("approval_field_repository"), NameText(access.project_name)});
  const hstring what = FactsLine({account::SharedAccessText(access.access_id),
                                  access.one_device ? account::OneDeviceText(access.device_name) : hstring{}});
  if (!what.empty()) about.facts.push_back({Loc("approval_field_access"), what});
}

// Exactly what a yes gives: no other time, level or limit can be chosen here.
void AddSession(kit::Facts& about, const Session& session) {
  const hstring level = account::SessionLevelText(session.level_id);
  if (level.empty()) return;
  if (!session.agent_name.empty()) about.facts.push_back({Loc("agent_access_agent"), NameText(session.agent_name)});
  about.facts.push_back({Loc("approval_field_access"), level});
  if (session.level_id == urnet::SidecarAgentLevelPrompt) {
    about.facts.push_back({Loc("agent_access_limit"),
                           hstring{std::wstring{NameText(session.limit_text)} + L"\n" +
                                   std::wstring{Loc("agent_access_limit_note_yours")}}});
  }
  about.facts.push_back({Loc("approval_field_until"), DateTimeText(session.until_millis)});
}

// What the teammate wrote: words in quotes, and never a link.
void AddReason(std::vector<kit::Item>& items, const std::string& reason) {
  if (reason.empty()) return;
  items.push_back({.key = "access-reason-title", .part = kit::SectionTitle{Loc("approval_field_reason")}});
  items.push_back({.key = "access-reason", .part = kit::Words{account::QuotedText(reason)}});
}

kit::Facts AboutOf(const Detail& detail) {
  kit::Facts about;
  const auto add = [&about](const hstring& label, const hstring& value) {
    if (!value.empty()) about.facts.push_back({label, value});
  };
  add(Loc("device"), NameText(detail.device_name));
  add(Loc("approval_field_raised"), AgoText(detail.at_millis));
  if (detail.template_ || 1 < detail.use_count) {
    add(Loc("settings_approval_uses"), CountText(detail.use_count));
  }
  if (detail.asks_presence) add(Loc("approval_field_confirm"), Loc("other_device_presence_required"));
  if (ApprovalIsNamed(detail)) AddAccess(about, *detail.access);
  if (detail.agent) AddSession(about, *detail.agent);
  return about;
}

}  // namespace

void AddApprovalAsked(std::vector<kit::Item>& items, const std::string& key, const ApprovalNotes& meanings,
                      const ApprovalNotes& warnings, const ApprovalFields& fields, bool outsideSaid,
                      kit::Facts facts) {
  AddApprovalMeanings(items, key + "meaning", meanings);
  // before what they are about, so they are read first
  if (!outsideSaid && WarnsOfOutside(fields, warnings)) {
    AddSaid(items, key + "outside", Loc("private_outside"), kit::Tone::Caution);
  }
  urnet::SidecarApprovalNoteList unsaid;
  for (const Note& warning : ValuesOf(warnings)) {
    if (!outsideSaid || !SaysOutside(warning)) unsaid.push_back(warning);
  }
  AddApprovalWarnings(items, key + "warning", unsaid);
  AddApprovalLines(items, key + "about", LinesOf(fields), std::move(facts));
}

bool ApprovalIsNamed(const Detail& detail) {
  return detail.access && !detail.access->project_name.empty() &&
         !(detail.access->person_name.empty() && detail.access->device_name.empty());
}

void AddApprovalRequest(std::vector<kit::Item>& items, const Detail& detail) {
  if (ApprovalIsNamed(detail)) {
    items.push_back({.key = "access-wants",
                     .part = kit::Words{Say("repo_access_wants", InSentence(AsksText(*detail.access)),
                                            InSentence(detail.access->project_name))}});
  }
  if (detail.agent) {
    const Session& session = *detail.agent;
    if (session.agent_name.empty()) {
      AddSaid(items, "session-unknown", Loc("agent_access_agent_unknown"), kit::Tone::Caution);
    } else if (!account::SessionLevelText(session.level_id).empty()) {
      items.push_back({.key = "session-wants",
                       .part = kit::Words{Say("agent_access_wants",
                                              account::TeammateIn(session.person_name, session.device_name),
                                              InSentence(session.agent_name))}});
    }
  }
  AddApprovalAsked(items, {}, detail.meanings, detail.warnings, UnnamedLines(detail), false, AboutOf(detail));
  if (ApprovalIsNamed(detail)) AddReason(items, detail.access->reason);
  if (detail.agent) AddReason(items, detail.agent->reason);
}

void AddApprovalSessionTerms(std::vector<kit::Item>& items, const Session& session) {
  if (session.replaces) {
    AddSaid(items, "session-replaces",
            Say("agent_access_replaces_theirs", InSentence(DateTimeText(session.replaces_until_millis))),
            kit::Tone::Caution);
  }
  if (session.is_copied) {
    items.push_back({.key = "session-copied",
                     .part = kit::Note{Say("agent_access_copy_asked", account::HarnessIn(session.harness_name))}});
  }
  if (session.level_id == urnet::SidecarAgentLevelPrompt) {
    items.push_back({.key = "session-cant", .part = kit::Note{Loc("agent_access_cant_yours")}});
  }
}

void AddApprovalReplaces(std::vector<kit::Item>& items, const Access& access) {
  if (!access.replaces) return;
  const hstring known = account::SharedAccessText(access.replaces_access_id);
  const std::wstring has = InSentence(known.empty() ? NameText(access.replaces_access_id) : known);
  AddSaid(items, "access-replaces",
          access.replaces_until_millis == 0
              ? Say("repo_access_replaces_theirs_open", has)
              : Say("repo_access_replaces_theirs", has, InSentence(DateTimeText(access.replaces_until_millis))),
          kit::Tone::Caution);
  if (access.replaces_more) AddSaid(items, "access-less", Loc("repo_access_replaces_less"), kit::Tone::Caution);
}

std::vector<hstring> ApprovalWarningsOf(const Detail& detail) {
  if (const auto reasons = ApprovalNoteTexts(detail.reasons); !reasons.empty()) return reasons;
  std::vector<hstring> warnings;
  const auto add = [&warnings](const std::vector<hstring>& texts) {
    for (const hstring& text : texts) {
      if (std::find(warnings.begin(), warnings.end(), text) == warnings.end()) warnings.push_back(text);
    }
  };
  if (detail.agent && detail.agent->agent_name.empty()) add({Loc("agent_access_agent_unknown")});
  if (WarnsOfOutside(detail.fields, detail.warnings)) add({Loc("private_outside")});
  add(ApprovalNoteTexts(detail.warnings));
  for (const auto& event : ValuesOf(detail.events)) add(ApprovalNoteTexts(event.warnings));
  return warnings;
}

std::string ApprovalAsked(const urnet::SidecarApprovalDetail& detail) {
  // the whole of it, so a part that a later sdk adds counts from the start
  nlohmann::json asked = detail;
  for (const char* set : {"version", "on_count", "compared", "can_approve", "can_deny", "can_revoke"}) asked.erase(set);
  const auto without = [&asked](const char* list, std::initializer_list<const char*> names) {
    const auto found = asked.find(list);
    if (found == asked.end() || !found->is_array()) return;
    for (nlohmann::json& one : *found) {
      for (const char* name : names) one.erase(name);
    }
  };
  // for how long is the person's to choose, and what follows from that is said over the buttons
  if (const auto access = asked.find("access"); access != asked.end() && access->is_object()) {
    for (const char* set : {"hours", "hour_choices", "replaces_more"}) access->erase(set);
  }
  without("events", {"version", "on"});
  without("workers", {"changed_at_millis", "signature_count"});
  return asked.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

}  // namespace urnw::sidecar::settings
