// A file in another app of this computer (DESIGN-UI.md T44): the sdk puts a private copy into
// a folder that holds nothing else, Windows opens it with the app that it has for its kind,
// and what was saved there comes back when the person returns or asks for it.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <string>

#include <winrt/Microsoft.UI.Input.h>

#include "Sidecar/Areas/Bot/FileDocumentParts.h"

namespace urnw::sidecar::bot {

// The folder that other apps are handed copies from.
std::wstring FileCopiesFolder();

// What Windows calls a file of this name's kind, "" where it has no name for it.
kit::hstring FileKindText(const std::string& path);

class FileElsewhere : public std::enable_shared_from_this<FileElsewhere> {
 public:
  // `tell` says one line for a moment.
  static std::shared_ptr<FileElsewhere> Make(std::shared_ptr<FileQueue> file, std::function<void(const kit::hstring&)> tell);
  ~FileElsewhere();
  FileElsewhere(const FileElsewhere&) = delete;
  FileElsewhere& operator=(const FileElsewhere&) = delete;

  // Hands over a copy that is new, and listens for the way back while one is out.
  void Show(const urnet::FileDocument& document);
  void Open();
  // Does nothing where the other app saved nothing.
  void BringBack();

 private:
  using Listener = winrt::Microsoft::UI::Input::InputActivationListener;

  FileElsewhere(std::shared_ptr<FileQueue> file, std::function<void(const kit::hstring&)> tell)
      : file_(std::move(file)), tell_(std::move(tell)) {}
  void Listen(bool listens);

  const std::shared_ptr<FileQueue> file_;
  const std::function<void(const kit::hstring&)> tell_;
  // the copy that was handed over last
  std::string handed_;
  Listener window_{nullptr};
  winrt::event_token changed_{};
};

}  // namespace urnw::sidecar::bot
