// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/ApprovalParts.h"

#include <algorithm>
#include <initializer_list>
#include <string_view>
#include <utility>

#include <nlohmann/json.hpp>

#include "PageContext.h"
#include "Sidecar/Areas/Settings/ApprovalKeys.h"
#include "Sidecar/Areas/Settings/ApprovalWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::settings {
namespace {

using Detail = urnet::SidecarApprovalDetail;
using Field = urnet::SidecarApprovalField;
using Note = urnet::SidecarApprovalNote;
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

// The note in this build's words, empty where they don't say all of it: then the core's own
// sentence stands, which has its values in it. The words name the line that the note is
// about, or the device that may have done the act already and when it began, or a time.
hstring NoteWords(const Note& note) {
  const std::string_view key = ApprovalKey("approval_note_", note.id);
  if (key.empty()) return {};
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

void AddApprovalRequest(std::vector<kit::Item>& items, const Detail& detail) {
  AddApprovalAsked(items, {}, detail.meanings, detail.warnings, detail.fields, false, AboutOf(detail));
}

std::vector<hstring> ApprovalWarningsOf(const Detail& detail) {
  if (const auto reasons = ApprovalNoteTexts(detail.reasons); !reasons.empty()) return reasons;
  std::vector<hstring> warnings;
  const auto add = [&warnings](const std::vector<hstring>& texts) {
    for (const hstring& text : texts) {
      if (std::find(warnings.begin(), warnings.end(), text) == warnings.end()) warnings.push_back(text);
    }
  };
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
  without("events", {"version", "on"});
  without("workers", {"changed_at_millis", "signature_count"});
  return asked.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

}  // namespace urnw::sidecar::settings
