// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/FileElsewhere.h"

#include <filesystem>
#include <system_error>
#include <thread>
#include <utility>

#include <shellapi.h>
#include <shlwapi.h>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Interop.h>

#include "Log.h"
#include "Paths.h"
#include "Sidecar/Areas/Bot/BotParts.h"

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")

namespace urnw::sidecar::bot {

namespace {

namespace fs = std::filesystem;

// Whether it is a file of its own in the folder of the copies: neither a folder nor a link to
// something else.
bool IsCopy(const fs::path& path) {
  std::error_code failed;
  if (!fs::is_regular_file(fs::symlink_status(path, failed)) || failed) return false;
  const fs::path inside = path.lexically_normal().lexically_relative(fs::path(FileCopiesFolder()).lexically_normal());
  return !inside.empty() && *inside.begin() != L".." && inside != L".";
}

bool Start(const fs::path& path, const wchar_t* verb) {
  SHELLEXECUTEINFOW start{.cbSize = sizeof(start)};
  start.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
  start.lpVerb = verb;
  start.lpFile = path.c_str();
  const std::wstring folder = path.parent_path().wstring();
  start.lpDirectory = folder.c_str();
  start.nShow = SW_SHOWNORMAL;
  return ::ShellExecuteExW(&start) != FALSE;
}

// Whether to open such a file only shows it. Some kinds are run by the app that Windows has for
// them: a program, a script, a Java archive.
bool OnlyShows(const std::wstring& kind, bool isKnown) {
  if (kind.empty() || ::AssocIsDangerous(kind.c_str())) return false;
  if (isKnown) return true;
  PERCEIVED perceived = PERCEIVED_TYPE_UNKNOWN;
  PERCEIVEDFLAG source = 0;
  if (FAILED(::AssocGetPerceivedType(kind.c_str(), &perceived, &source, nullptr))) return false;
  return perceived == PERCEIVED_TYPE_IMAGE || perceived == PERCEIVED_TYPE_AUDIO || perceived == PERCEIVED_TYPE_VIDEO ||
         perceived == PERCEIVED_TYPE_DOCUMENT || perceived == PERCEIVED_TYPE_COMPRESSED;
}

// With the app that Windows has for its kind. For one that it might run, the person says which
// app reads it.
bool OpenCopy(const fs::path& path, bool isKnown) {
  if (!IsCopy(path)) return false;
  return Start(path, OnlyShows(path.extension().wstring(), isKnown) ? L"open" : L"openas");
}

}  // namespace

std::wstring FileCopiesFolder() { return (StorageRoot(/*isService=*/false) / L"file_copies").wstring(); }

kit::hstring FileKindText(const std::string& path) {
  SHFILEINFOW info{};
  const std::wstring name(winrt::to_hstring(path));
  // by its name alone: the file may be on another device
  const DWORD_PTR known = ::SHGetFileInfoW(::PathFindFileNameW(name.c_str()), FILE_ATTRIBUTE_NORMAL, &info, sizeof(info),
                                           SHGFI_TYPENAME | SHGFI_USEFILEATTRIBUTES);
  return known == 0 ? kit::hstring{} : kit::hstring{info.szTypeName};
}

std::shared_ptr<FileElsewhere> FileElsewhere::Make(std::shared_ptr<FileQueue> file,
                                                   std::function<void(const kit::hstring&)> tell) {
  const std::shared_ptr<FileElsewhere> made(new FileElsewhere(std::move(file), std::move(tell)));
  made->file_->Act([](const FileCaller& caller) {
    std::error_code failed;
    fs::create_directories(FileCopiesFolder(), failed);
    if (failed) {
      LogWarn("sidecar: the folder for copies of files was not made: {}", failed.value());
      return;
    }
    caller.setElsewhereFolder(winrt::to_string(FileCopiesFolder()));
  });
  return made;
}

FileElsewhere::~FileElsewhere() { Listen(false); }

void FileElsewhere::Show(const urnet::FileDocument& document) {
  const bool out = document.elsewhere_id == urnet::FileElsewhereOut;
  Listen(out);
  if (!out || document.elsewhere_path.empty() || std::exchange(handed_, document.elsewhere_path) == document.elsewhere_path) {
    return;
  }
  const auto ui = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
  // the shell may ask the person something, and what it loads wants a thread of this kind
  std::thread([ui, path = fs::path(std::wstring(winrt::to_hstring(document.elsewhere_path))),
               isKnown = document.kind_id != urnet::FileDocumentOther, tell = tell_] {
    const HRESULT ready = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool opened = OpenCopy(path, isKnown);
    const DWORD error = opened ? 0 : ::GetLastError();
    if (SUCCEEDED(ready)) ::CoUninitialize();
    // it was the person who closed the question
    if (opened || error == ERROR_CANCELLED) return;
    LogWarn("sidecar: a copy of a file did not open: {}", error);
    ui.TryEnqueue([tell] { tell(Loc("file_doc_elsewhere_none")); });
  }).detach();
}

void FileElsewhere::Open() {
  file_->Act([](const FileCaller& caller) { caller.openElsewhere(); });
}

void FileElsewhere::BringBack() {
  file_->Act([](const FileCaller& caller) { caller.bringBack(); });
}

void FileElsewhere::Listen(bool listens) {
  if (!listens) {
    if (window_) window_.InputActivationChanged(changed_);
    window_ = nullptr;
    return;
  }
  if (window_) return;
  // the window that the person pressed in
  const HWND window = ::GetActiveWindow();
  if (!window) return;
  window_ = Listener::GetForWindowId(winrt::Microsoft::UI::GetWindowIdFromWindow(window));
  if (!window_) return;
  changed_ = window_.InputActivationChanged([weak = weak_from_this()](const Listener& window, const auto&) {
    const auto self = weak.lock();
    if (self && window.State() == winrt::Microsoft::UI::Input::InputActivationState::Activated) self->BringBack();
  });
}

}  // namespace urnw::sidecar::bot
