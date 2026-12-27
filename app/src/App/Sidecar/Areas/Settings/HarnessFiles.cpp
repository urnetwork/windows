// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/HarnessFiles.h"

#include <algorithm>
#include <string>
#include <utility>

#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Core/HarnessFilesWords.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::settings {

using bot::CountIn;
using kit::hstring;
using pages::Loc;

using Reading = urnet::SidecarPrivacySnapshot;
using File = urnet::SidecarPrivacyStore;
using Tool = urnet::SidecarPrivacyStoreTool;

namespace {

// On one line, and from left to right in every language.
hstring PathOf(const File& file) { return bot::LeftToRight(std::wstring{NameText(file.Path)}); }

hstring StatusOf(const File& file) {
  const char* key = HarnessFileStatusKey(file.StatusId);
  return HarnessFileCounts(file.StatusId) ? SayCount(key, file.Count, CountIn(file.Count)) : Loc(key);
}

hstring NoteOf(const std::string& note, const File& file) {
  const char* key = HarnessFileNoteKey(note, false);
  if (!key) return {};
  return note == urnet::SidecarPrivacyStoreNoteLeft ? SayCount(key, file.Left, CountIn(file.Left)) : Loc(key);
}

kit::Row RowOf(const File& file, int64_t version, bool busy, const HarnessFilesActs& acts) {
  std::vector<hstring> lines{PathOf(file), StatusOf(file)};
  for (const std::string& note : ValuesOf(file.NoteIds)) lines.push_back(NoteOf(note, file));
  // the path is told as what the row is about, and is no part of its button's name
  kit::Row row{.key = "file-" + std::to_string(file.Index),
               .title = Loc(HarnessFileKey(file.Kind)),
               .whole = true,
               .supporting = bot::RowLines(lines),
               .describes = true};
  if (file.CanRedact) {
    row.end = kit::End::Act({.label = Loc("private_file_redact"),
                             .run = [ask = acts.ask, version, index = file.Index] { ask({version, index, false}); },
                             .enabled = !busy});
  }
  return row;
}

const Tool* ToolOf(const Reading& now, int64_t index) {
  for (const Tool& tool : ValuesOf(now.StoreTools)) {
    if (tool.AllCount != 0 && tool.AllIndex == index) return &tool;
  }
  return nullptr;
}

const File* FileOf(const Reading& now, int64_t index) {
  for (const Tool& tool : ValuesOf(now.StoreTools)) {
    for (const File& file : ValuesOf(tool.Stores)) {
      if (file.CanRedact && file.Index == index) return &file;
    }
  }
  return nullptr;
}

}  // namespace

bool HasHarnessFiles(const Reading& now) {
  return !ValuesOf(now.StoreTools).empty() || !now.StoresNoteId.empty() || !now.StoresSearchId.empty() ||
         !ValuesOf(now.StoresUnsearched).empty();
}

kit::Row HarnessFilesRow(const Reading& now, std::function<void()> open) {
  return {.key = "harness-files",
          .title = Loc("private_files_title"),
          .whole = true,
          .supporting = now.StoresOfferedCount == 0
                            ? hstring{}
                            : SayCount("private_files_offered", now.StoresOfferedCount, CountIn(now.StoresOfferedCount)),
          .end = kit::End::Go(),
          .press = std::move(open)};
}

std::vector<kit::Item> HarnessFilesItems(const PrivacySnapshot& snapshot, bool busy, const HarnessFilesActs& acts) {
  const Reading& now = snapshot.now;
  std::vector<kit::Item> items;
  items.push_back({.key = "about", .part = kit::Note{Loc("private_files_line")}});
  // which value was looked for, as the list before names it
  kit::Group values;
  for (const auto& found : ValuesOf(now.Entries)) {
    if (!found.StoresShown) continue;
    values.rows.push_back({.key = "value-" + found.Key,
                           .title = FactsLine({FoundName(found), NameText(found.Tail)}),
                           .whole = true,
                           .supporting = FactsLine({NameText(found.Place), AgoText(found.FirstSeenMs)})});
  }
  if (!values.rows.empty()) items.push_back({.key = "values", .part = std::move(values)});
  const auto& tools = ValuesOf(now.StoreTools);
  if (busy && tools.empty()) items.push_back({.key = "looking", .part = kit::Read{.skeletonRowCount = 3}});
  if (const char* note = HarnessFilesNoteKey(now.StoresNoteId)) {
    AddSaid(items, "note", Loc(note), kit::Tone::Neutral);
  }
  if (const char* search = HarnessFilesSearchKey(now.StoresSearchId)) {
    items.push_back(
        {.key = "search", .part = kit::Actions{{{.label = Loc(search), .run = acts.search, .enabled = !busy}}}});
  }
  for (size_t at = 0; at < tools.size(); ++at) {
    const Tool& tool = tools[at];
    const std::string key = "tool-" + std::to_string(at);
    items.push_back({.key = key + "-title", .part = kit::SectionTitle{NameText(tool.Name)}});
    kit::Group files;
    for (const File& file : ValuesOf(tool.Stores)) files.rows.push_back(RowOf(file, snapshot.version, busy, acts));
    items.push_back({.key = key, .part = std::move(files)});
    if (tool.AllCount == 0) continue;
    items.push_back(
        {.key = key + "-all",
         .part = kit::Actions{{{.label = SayCount("private_files_redact_all", tool.AllCount, CountIn(tool.AllCount)),
                                .run = [ask = acts.ask, version = snapshot.version,
                                        index = tool.AllIndex] { ask({version, index, true}); },
                                .enabled = !busy}}}});
  }
  int number = 0;
  for (const std::string& harness : ValuesOf(now.StoresUnsearched)) {
    items.push_back({.key = "unsearched-" + std::to_string(++number),
                     .part = kit::Note{Say("private_files_unsearched", InSentence(harness))}});
  }
  if (now.StoresBackups) items.push_back({.key = "backups", .part = kit::Note{Loc("private_files_backups")}});
  return items;
}

bool StillAsks(const PrivacySnapshot& snapshot, bool busy, const std::optional<HarnessFilesAsked>& asked) {
  return asked && !busy && !snapshot.now.Busy && asked->version == snapshot.version;
}

std::optional<SheetParts> HarnessFilesQuestion(const PrivacySnapshot& snapshot, const HarnessFilesAsked& asked,
                                               std::function<void()> redact) {
  if (!StillAsks(snapshot, false, asked)) return std::nullopt;
  SheetParts sheet;
  const auto add = [&sheet](std::string key, const hstring& text) {
    if (!text.empty()) sheet.items.push_back({.key = std::move(key), .part = kit::Words{text}});
  };
  if (asked.all) {
    const Tool* tool = ToolOf(snapshot.now, asked.index);
    if (!tool) return std::nullopt;
    sheet.title = SayCount("private_files_ask_all", tool->AllCount, CountIn(tool->AllCount), InSentence(tool->Name));
    for (const std::string& note : ValuesOf(tool->AllNoteIds)) {
      if (const char* key = HarnessFileNoteKey(note, true)) add("note-" + note, Loc(key));
    }
  } else {
    const File* file = FileOf(snapshot.now, asked.index);
    if (!file) return std::nullopt;
    sheet.title = Say("private_file_ask", InSentence(file->Harness));
    add("kind", Loc(HarnessFileKey(file->Kind)));
    sheet.items.push_back({.key = "path", .part = kit::Words{PathOf(*file), kit::WordsUse::Code}});
    for (const std::string& note : ValuesOf(file->NoteIds)) add("note-" + note, NoteOf(note, *file));
  }
  add("effect", Loc("private_file_ask_line"));
  // it can't be taken back: the yes waits until all of it was in view
  sheet.asked = std::to_string(asked.version) + "-" + std::to_string(asked.index) + (asked.all ? "-all" : "");
  sheet.action = {.label = Loc("private_file_redact"), .run = std::move(redact), .danger = true, .agrees = true};
  return sheet;
}

// ---- to look at with no account ------------------------------------------------

void SampleHarnessFiles(Reading& now) {
  const auto file = [](int64_t index, const char* harness, const char* kind, const char* path, const char* status) {
    File made;
    made.Index = index;
    made.Harness = harness;
    made.Kind = kind;
    made.Path = path;
    made.StatusId = status;
    made.CanRedact = made.StatusId == urnet::SidecarPrivacyStoreFound;
    made.Count = 3;
    return made;
  };
  File sealed = file(0, "Claude Code", "transcript", "C:\\Users\\sam\\.claude\\projects\\login\\4b1f.jsonl", "found");
  sealed.Left = 1;
  sealed.NoteIds = urnet::StringList{urnet::SidecarPrivacyStoreNoteLeft, urnet::SidecarPrivacyStoreNoteSealed};
  File snapshot = file(1, "Claude Code", "snapshot", "C:\\Users\\sam\\.claude\\file-history\\4b1f\\1", "found");
  snapshot.NoteIds = urnet::StringList{urnet::SidecarPrivacyStoreNoteSnapshot};
  Tool claude;
  claude.Name = "Claude Code";
  claude.Stores = urnet::SidecarPrivacyStoreList{
      sealed, snapshot, file(2, "Claude Code", "history", "C:\\Users\\sam\\.claude\\history.jsonl", "in_use"),
      file(3, "Claude Code", "debug", "C:\\Users\\sam\\.claude\\debug\\4b1f.txt", "redacted")};
  claude.AllCount = 2;
  claude.AllIndex = 0;
  claude.AllNoteIds = urnet::StringList{urnet::SidecarPrivacyStoreNoteLeft, urnet::SidecarPrivacyStoreNoteSealed,
                                        urnet::SidecarPrivacyStoreNoteSnapshot};
  Tool codex;
  codex.Name = "Codex";
  codex.Stores = urnet::SidecarPrivacyStoreList{
      file(4, "Codex", "database", "C:\\Users\\sam\\.codex\\state.sqlite", "database"),
      file(5, "Codex", "of_a_later_core", "C:\\Users\\sam\\.codex\\sessions\\a-longer-name\\rollout.jsonl", "of_a_later_core")};
  now.StoreTools = urnet::SidecarPrivacyStoreToolList{claude, codex};
  now.StoresOfferedCount = 2;
  now.StoresNoteId = urnet::SidecarPrivacyStoresNoteMore;
  now.StoresSearchId = urnet::SidecarPrivacyStoresSearchGoOn;
  now.StoresUnsearched = urnet::StringList{"opencode"};
  now.StoresBackups = true;
}

}  // namespace urnw::sidecar::settings
