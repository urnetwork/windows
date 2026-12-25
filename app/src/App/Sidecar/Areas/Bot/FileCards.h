// A file as a page or the thread names it (DESIGN-UI.md T43): its name, why it was found,
// where it is, who changed it and its first lines. All of it is someone else's words.
//
// UI thread only, but for FileNames.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// Who changed a file last, where and when, as the sdk tells it of a card, of the open file
// and of the other side of a conflict.
struct FileChange {
  // a urnet::FileEditorBy*, "" where it isn't known
  std::string byId;
  std::string writer;
  // another device, by its name
  std::string device;
  int64_t atMillis = 0;
  // under a minute ago
  bool now = false;
};
// "Changed 3 hr. ago by Codex on laptop", with what is known of it.
kit::hstring ChangedWords(const FileChange& change);

struct FileCardActs {
  // opens it: "", or one of its drafts
  std::function<void(const std::string& draftId)> open;
  // Shows and hides its first lines, and a press on those opens it. Without this they
  // always stand there, and a press on the card opens it.
  std::function<void()> toggle;
  // opens the mail that the file was found by
  std::function<void(const std::string& messageId)> openMail;
  bool enabled = true;
  // whether its first lines show, with `toggle`
  bool shown = false;
};
// The card: a group, the words of a mail it was found by, and its first lines. Each draft
// of one file, where it has several, is a place of its own to go on from.
void AddFileCard(std::vector<kit::Item>& items, const urnet::FileEditorCard& card, const FileCardActs& acts);

using NamedFiles = std::vector<urnet::FileEditorNamed>;

// The files an answer names, each opened by `open`: a card for one on a line of its own,
// a row for one inside a sentence.
std::vector<kit::Item> NamedFileItems(const NamedFiles& files, std::function<void(const std::string& path)> open);

// Asks the sdk which files an answer names. A screen holds it as a controller, though it
// has nothing to say by itself (ControllerHolder.h).
class FileNames {
 public:
  struct Nothing {
    int64_t version = 0;
  };

  FileNames() = default;
  explicit FileNames(urnet::FileEditorViewController editor) : editor_(std::move(editor)) {}
  explicit operator bool() const { return static_cast<bool>(editor_); }

  // It reads the files' first lines, so off the UI thread.
  NamedFiles In(const std::string& text, const std::string& agentId) const {
    return editor_.namedFiles(text, agentId).value_or(NamedFiles{});
  }

  urnet::Sub addListener(urnet::FileEditorListener changed) const { return editor_.addListener(std::move(changed)); }
  // it names files without being started, and then holds none open
  void start() const {}
  void stop() const {}
  void close() const { editor_.close(); }
  std::optional<Nothing> getSnapshot() const { return std::nullopt; }

 private:
  urnet::FileEditorViewController editor_;
};

// What was found of the answers in view, so that a row that comes back has its files at once.
class NamedFilesFound {
 public:
  // Null until they were looked for. `isAsked` says whether that is still to do.
  const NamedFiles* Of(const std::string& rowKey, const std::string& text, bool& isAsked) {
    Answer& answer = answers_[rowKey];
    isAsked = answer.text != text;
    if (isAsked) answer = {.text = text};
    return answer.files ? &*answer.files : nullptr;
  }
  // Whether the row has to be drawn again.
  bool Take(const std::string& rowKey, const std::string& text, NamedFiles files) {
    const auto answer = answers_.find(rowKey);
    if (answer == answers_.end() || answer->second.text != text) return false;
    answer->second.files = std::move(files);
    return !answer->second.files->empty();
  }
  void Clear() { answers_.clear(); }

 private:
  struct Answer {
    std::string text;
    std::optional<NamedFiles> files;
  };
  std::map<std::string, Answer> answers_;
};

}  // namespace urnw::sidecar::bot
