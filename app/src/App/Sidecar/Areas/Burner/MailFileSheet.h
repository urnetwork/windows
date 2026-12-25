// A file that came with a message (B12): what it is, what is wrong with it, and the two
// ways on. A stranger chose its name, its type and its bytes, so nothing of it opens by
// itself: it goes where the person puts it, or to the program that Windows has for it.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "Sidecar/Core/Posting.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::burner {

// Where the sdk writes a file before it is saved or opened: a folder of this app's own.
std::string MailFileDirectory();
// Removes what an app that stopped left there, once, off the UI thread. Before any message
// is open.
void ClearMailFiles();

class MailFileSheet {
 public:
  using Copy = std::optional<urnet::SidecarMailFileCopy>;
  struct Ways {
    // Writes the file for this app alone, in MailFileDirectory. `then` is told on the UI
    // thread, once.
    std::function<void(int64_t number, std::function<void(const Copy& copy)> then)> read;
    // and lets that copy go
    std::function<void()> drop;
  };
  // Over `over`, on the UI thread that `main` posts to.
  MailFileSheet(kit::FrameworkElement over, const ScreenContext& context, Post main, Ways ways);
  ~MailFileSheet();
  MailFileSheet(const MailFileSheet&) = delete;
  MailFileSheet& operator=(const MailFileSheet&) = delete;

  void Open(const urnet::SidecarMailFile& file);
  // The message went, or another is shown.
  void Close();
  // For a preview: what came of reading it.
  void ShowRead(const Copy& copy);

 private:
  enum class Act { None, Save, Open };

  void Draw();
  // The person closed it, or Close did.
  void Left();
  // What came of the press, "" for nothing.
  void Say(const kit::hstring& words, kit::Tone tone = kit::Tone::Neutral);
  void NotRead(const Copy& copy);
  void Read(Act act, std::function<void(const std::wstring& path, bool unmarked)> then);
  void Save();
  void SaveTo(const std::wstring& target);
  void OpenIt();
  void Launch();
  // True once, for a file on a disk that can't mark it.
  bool TellsUnmarked(bool unmarked);

  const kit::FrameworkElement over_;
  const ScreenContext context_;
  const Post main_;
  const Ways ways_;
  std::optional<urnet::SidecarMailFile> file_;
  // which file's sheet it is; what an earlier one asked for is for nobody
  int64_t number_ = 0;
  // the sdk is writing it, or Windows copies that or looks for its program
  Act busy_ = Act::None;
  bool reading_ = false;
  // the copy that was read to be opened
  std::wstring path_;
  bool toldUnmarked_ = false;
  bool unmarked_ = false;
  kit::hstring said_;
  kit::Tone tone_ = kit::Tone::Neutral;
  SheetSlot sheet_;
  const std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

}  // namespace urnw::sidecar::burner
