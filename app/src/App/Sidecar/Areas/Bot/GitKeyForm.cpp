// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/GitKeyForm.h"

#include <cwchar>
#include <string_view>
#include <utility>

#include "Log.h"
#include "PageContext.h"
#include "Sidecar/Areas/Bot/GitWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Pickers.h"

namespace urnw::sidecar::bot {

using kit::hstring;
using pages::Loc;
using settings::SecretBytes;
using settings::SecretPtr;

namespace {

// Far more than any private key has. The sdk has the exact bound, and the words for it.
constexpr size_t kKeyBytesMax = static_cast<size_t>(urnet::SidecarGitKeyFileMaxByteCount);

// A file whole, null where it can't be read, is empty or is no key by its size. No copy of
// it stays behind.
SecretPtr KeyOfFile(const std::wstring& path) {
  const winrt::file_handle file{::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                              FILE_ATTRIBUTE_NORMAL, nullptr)};
  // no folder opens this way, and nothing that isn't a file on a drive is read
  LARGE_INTEGER size{};
  if (!file || ::GetFileType(file.get()) != FILE_TYPE_DISK || !::GetFileSizeEx(file.get(), &size) ||
      size.QuadPart <= 0 || static_cast<LONGLONG>(kKeyBytesMax) < size.QuadPart) {
    return nullptr;
  }
  std::vector<uint8_t> bytes(kKeyBytesMax + 1);
  size_t count = 0;
  bool isRead = true;
  while (count < bytes.size()) {
    DWORD got = 0;
    isRead = ::ReadFile(file.get(), bytes.data() + count, static_cast<DWORD>(bytes.size() - count), &got, nullptr);
    if (!isRead || got == 0) break;
    count += got;
  }
  SecretPtr key;
  if (isRead && 0 < count && count <= kKeyBytesMax) key = std::make_shared<const SecretBytes>(bytes.data(), count);
  ::SecureZeroMemory(bytes.data(), bytes.size());
  return key;
}

winrt::fire_and_forget ReadKey(std::wstring path, std::function<void(SecretPtr)> then) {
  const winrt::apartment_context ui;
  // the file may be on a drive that takes its time
  co_await winrt::resume_background();
  SecretPtr key;
  try {
    key = KeyOfFile(path);
  } catch (const std::exception&) {
    LogWarn("sidecar: a chosen key was not read");
  }
  co_await ui;
  then(std::move(key));
}

// What somebody copied, null where that is no text. It is read where Windows keeps it, so
// the app makes no text of it that would stay in memory.
SecretPtr CopiedKey() {
  if (!::OpenClipboard(nullptr)) return nullptr;
  SecretPtr key;
  if (const HANDLE held = ::GetClipboardData(CF_UNICODETEXT)) {
    if (const auto* text = static_cast<const wchar_t*>(::GlobalLock(held))) {
      const std::wstring_view copied{text, ::wcsnlen(text, ::GlobalSize(held) / sizeof(wchar_t))};
      if (copied.size() <= kKeyBytesMax && copied.find_first_not_of(L" \t\r\n") != std::wstring_view::npos) {
        key = std::make_shared<const SecretBytes>(copied);
      }
      ::GlobalUnlock(held);
    }
  }
  ::CloseClipboard();
  return key;
}

}  // namespace

GitKeyForm::GitKeyForm(Calls calls, std::string replaces, std::string name)
    : calls_(std::move(calls)), replaces_(std::move(replaces)), name_(std::move(name)) {}

void GitKeyForm::Clear() {
  key_.reset();
  keyName_.clear();
  unreadable_ = false;
  if (passphrase_) passphrase_->Clear();
}

void GitKeyForm::Brings(bool brings) {
  if (brings == brings_) return;
  brings_ = brings;
  Clear();
  // one of its own each time: the last one's element may still be on its way out
  passphrase_.reset();
  if (brings) {
    passphrase_ = std::make_unique<settings::SecretField>(
        settings::SecretField::Settings{.changed = [] {}, .entered = Living([this] { Send(); })});
  }
  calls_.changed();
}

void GitKeyForm::Take(SecretPtr key, std::string name) {
  // the last one is overwritten here
  key_ = std::move(key);
  keyName_ = std::move(name);
  unreadable_ = !key_;
  calls_.changed();
}

void GitKeyForm::ChooseFile() {
  PickFile(Living([this](const PickedFile& file) {
    ReadKey(file.path, Living([this, name = file.name](const SecretPtr& key) {
              if (brings_) Take(key, name);
            }));
  }));
}

void GitKeyForm::Paste() { Take(CopiedKey(), winrt::to_string(Loc("git_key_pasted"))); }

void GitKeyForm::Send() {
  if (!CanSend()) return;
  if (!brings_) {
    calls_.act([replaces = replaces_, name = name_](const auto& c) { c.makeKey(replaces, name); });
    return;
  }
  // both stay for another try, and the sdk clears its own
  calls_.act([replaces = replaces_, name = name_, key = key_, passphrase = passphrase_->Read()](const auto& c) {
    c.bringKey(replaces, name, key->data(), key->size(), passphrase->data(), passphrase->size());
  });
}

void GitKeyForm::AddTo(std::vector<kit::Item>& items, const urnet::SidecarGitSnapshot& now, const hstring& before) {
  if (!before.empty()) items.push_back({.key = "before", .part = kit::Words{before}});
  items.push_back({.key = "how",
                   .part = kit::Choice{.name = Loc("git_key"),
                                       .options = {{.key = "make", .label = Loc("git_key_make")},
                                                   {.key = "bring", .label = Loc("git_key_bring")}},
                                       .chosenKey = brings_ ? "bring" : "make",
                                       .chosen = Living([this](const std::string& how) { Brings(how == "bring"); })}});
  items.push_back(
      {.key = "how-note", .part = kit::Note{brings_ ? Loc("git_key_bring_note") : Loc("git_key_make_note")}});
  const bool refused = now.notice_id == urnet::SidecarGitNoticeRefused;
  const bool aboutPassphrase = refused && (now.refusal_id == urnet::SidecarGitRefusedKeyPassphrase ||
                                           now.refusal_id == urnet::SidecarGitRefusedWrongPassphrase);
  if (brings_) {
    items.push_back({.key = "from",
                     .part = kit::Actions{.actions = {{.label = Loc("choose_file"), .run = Living([this] { ChooseFile(); })},
                                                      {.label = Loc("top200_sign_paste"), .run = Living([this] { Paste(); })}},
                                          .equal = true}});
    if (unreadable_) {
      AddSaid(items, "picked-no", Loc("git_refused_key_not_private"), kit::Tone::Danger);
    } else if (key_) {
      AddSaid(items, "picked", Say("git_key_chosen", InSentence(keyName_)), kit::Tone::Good);
    }
    items.push_back(passphrase_->Of("passphrase", Loc("git_passphrase"),
                                    aboutPassphrase ? GitRefusalWords(now.refusal_id) : Loc("git_passphrase_note"),
                                    aboutPassphrase ? kit::Tone::Danger : kit::Tone::Neutral));
  }
  items.push_back({.key = "name",
                   .part = kit::Field{.label = Loc("git_key_name"),
                                      .text = winrt::to_hstring(name_),
                                      .placeholder = Loc("app_name"),
                                      .edited = Living([this](const std::string& text) { name_ = text; }),
                                      .entered = Living([this] { Send(); })}});
  if (!aboutPassphrase && !GitNoticeIsDone(now.notice_id)) {
    AddSaid(items, "refused", GitNoticeWords(now), kit::Tone::Danger);
  }
}

kit::Action GitKeyForm::SendAction(const urnet::SidecarGitSnapshot& now) {
  return {.label = !replaces_.empty() ? Loc("git_key_replace") : brings_ ? Loc("add") : Loc("git_key_make"),
          .run = Living([this] { Send(); }),
          .enabled = CanSend() && now.act_id.empty(),
          .busy = now.act_id == urnet::SidecarGitActSaveKey};
}

}  // namespace urnw::sidecar::bot
