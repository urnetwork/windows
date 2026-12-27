// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Burner/QuickLoginPlatform.h"

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

#include "Log.h"

namespace urnw::sidecar::burner::quick {
namespace {

constexpr wchar_t kWindowClass[] = L"URnetworkQuickLogin";
constexpr wchar_t kSettingsKey[] = L"Software\\URnetwork\\Burner";
constexpr wchar_t kShortcutValue[] = L"FindLoginShortcut";
constexpr int kShortcutId = 1;

constexpr int kClipboardTries = 5;
constexpr DWORD kClipboardRestMillis = 20;

// How much a process may do, as Windows orders them: nothing where it can't be read.
std::optional<DWORD> IntegrityOf(HANDLE process) {
  winrt::handle token;
  if (!::OpenProcessToken(process, TOKEN_QUERY, token.put())) return std::nullopt;
  DWORD size = 0;
  ::GetTokenInformation(token.get(), TokenIntegrityLevel, nullptr, 0, &size);
  if (size < sizeof(TOKEN_MANDATORY_LABEL)) return std::nullopt;
  std::vector<BYTE> buffer(size);
  if (!::GetTokenInformation(token.get(), TokenIntegrityLevel, buffer.data(), size, &size)) return std::nullopt;
  const PSID sid = reinterpret_cast<const TOKEN_MANDATORY_LABEL*>(buffer.data())->Label.Sid;
  if (!sid || !::IsValidSid(sid)) return std::nullopt;
  const UCHAR count = *::GetSidSubAuthorityCount(sid);
  if (count == 0) return std::nullopt;
  return *::GetSidSubAuthority(sid, count - 1);
}

// The desktop and the taskbar: letters there choose an icon or start something.
bool IsShell(HWND window) {
  if (window == ::GetShellWindow()) return true;
  wchar_t name[64]{};
  ::GetClassNameW(window, name, ARRAYSIZE(name));
  const std::wstring_view of = name;
  return of == L"Progman" || of == L"WorkerW" || of == L"Shell_TrayWnd" || of == L"Shell_SecondaryTrayWnd";
}

// Other programs open the clipboard for a moment each time it changes.
class OpenedClipboard {
 public:
  explicit OpenedClipboard(HWND owner) {
    for (int i = 0; i < kClipboardTries && !open_; ++i) {
      if (0 < i) ::Sleep(kClipboardRestMillis);
      open_ = ::OpenClipboard(owner) != FALSE;
    }
  }
  ~OpenedClipboard() {
    if (open_) ::CloseClipboard();
  }
  OpenedClipboard(const OpenedClipboard&) = delete;
  OpenedClipboard& operator=(const OpenedClipboard&) = delete;
  explicit operator bool() const { return open_; }

 private:
  bool open_ = false;
};

bool PutBytes(UINT format, const void* bytes, size_t size) {
  if (format == 0) return false;
  const HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, size);
  if (!memory) return false;
  void* to = ::GlobalLock(memory);
  if (!to) {
    ::GlobalFree(memory);
    return false;
  }
  ::CopyMemory(to, bytes, size);
  ::GlobalUnlock(memory);
  if (::SetClipboardData(format, memory)) return true;
  // it is ours still
  if (void* again = ::GlobalLock(memory)) {
    ::SecureZeroMemory(again, size);
    ::GlobalUnlock(memory);
  }
  ::GlobalFree(memory);
  return false;
}

// Windows' own marks (its page "Clipboard formats", Cloud Clipboard and Clipboard History).
bool PutMarks() {
  constexpr DWORD kNo = 0;
  return PutBytes(::RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing"), &kNo, sizeof(kNo)) &&
         PutBytes(::RegisterClipboardFormatW(L"CanIncludeInClipboardHistory"), &kNo, sizeof(kNo)) &&
         PutBytes(::RegisterClipboardFormatW(L"CanUploadToCloudClipboard"), &kNo, sizeof(kNo));
}

}  // namespace

// ---- the shortcut --------------------------------------------------------------

bool WritesCharacter(const Shortcut& shortcut) {
  // without Alt, Ctrl and a letter are a command on every keyboard
  if (!shortcut.alt) return false;
  std::vector<HKL> layouts(static_cast<size_t>(std::max(0, ::GetKeyboardLayoutList(0, nullptr))));
  if (layouts.empty()) return false;
  layouts.resize(static_cast<size_t>(
      std::max(0, ::GetKeyboardLayoutList(static_cast<int>(layouts.size()), layouts.data()))));
  BYTE keys[256]{};
  keys[VK_CONTROL] = keys[VK_LCONTROL] = 0x80;
  keys[VK_MENU] = keys[VK_RMENU] = 0x80;
  if (shortcut.shift) keys[VK_SHIFT] = keys[VK_LSHIFT] = 0x80;
  // leaves the person's own keyboard as it is, a dead key that they just pressed too
  constexpr UINT kNoChange = 0x4;
  for (const HKL layout : layouts) {
    wchar_t written[8]{};
    const UINT scan = ::MapVirtualKeyExW(shortcut.key, MAPVK_VK_TO_VSC, layout);
    const int count = ::ToUnicodeEx(shortcut.key, scan, keys, written, ARRAYSIZE(written), kNoChange, layout);
    if (count < 0 || (0 < count && 0x20 <= written[0])) return true;
  }
  return false;
}

std::string KeptShortcut() {
  wchar_t id[64]{};
  DWORD size = sizeof(id);
  if (::RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, kShortcutValue, RRF_RT_REG_SZ, nullptr, id, &size) !=
      ERROR_SUCCESS) {
    return {};
  }
  return winrt::to_string(id);
}

void KeepShortcut(std::string_view id) {
  const winrt::hstring value = winrt::to_hstring(id);
  const LSTATUS status = ::RegSetKeyValueW(HKEY_CURRENT_USER, kSettingsKey, kShortcutValue, REG_SZ, value.c_str(),
                                           static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
  if (status != ERROR_SUCCESS) LogWarn("burner: the shortcut of Find a login wasn't kept ({})", status);
}

HiddenWindow::HiddenWindow(std::function<void()> pressed) : pressed_(std::move(pressed)) {
  WNDCLASSEXW type{.cbSize = sizeof(type)};
  type.lpfnWndProc = &HiddenWindow::Proc;
  type.hInstance = ::GetModuleHandleW(nullptr);
  type.lpszClassName = kWindowClass;
  if (!::RegisterClassExW(&type) && ::GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
    LogError("burner: no window for Find a login's shortcut ({})", ::GetLastError());
    return;
  }
  window_ = ::CreateWindowExW(0, kWindowClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, type.hInstance, this);
  if (!window_) LogError("burner: no window for Find a login's shortcut ({})", ::GetLastError());
}

HiddenWindow::~HiddenWindow() {
  SetShortcut(nullptr);
  if (window_) ::DestroyWindow(window_);
}

bool HiddenWindow::SetShortcut(const Shortcut* shortcut) {
  if (std::exchange(registered_, false)) ::UnregisterHotKey(window_, kShortcutId);
  if (!shortcut) return true;
  if (!window_) return false;
  const UINT held = MOD_NOREPEAT | (shortcut->control ? MOD_CONTROL : 0u) | (shortcut->alt ? MOD_ALT : 0u) |
                    (shortcut->shift ? MOD_SHIFT : 0u);
  registered_ = ::RegisterHotKey(window_, kShortcutId, held, shortcut->key) != FALSE;
  if (!registered_) LogInfo("burner: Find a login's shortcut is not to be had ({})", ::GetLastError());
  return registered_;
}

LRESULT CALLBACK HiddenWindow::Proc(HWND window, UINT message, WPARAM wide, LPARAM narrow) {
  if (message == WM_NCCREATE) {
    ::SetWindowLongPtrW(window, GWLP_USERDATA,
                        reinterpret_cast<LONG_PTR>(reinterpret_cast<const CREATESTRUCTW*>(narrow)->lpCreateParams));
  } else if (message == WM_HOTKEY && wide == kShortcutId) {
    const auto* self = reinterpret_cast<const HiddenWindow*>(::GetWindowLongPtrW(window, GWLP_USERDATA));
    // nothing may leave a window's procedure
    try {
      if (self && self->pressed_) self->pressed_();
    } catch (...) {
      LogError("burner: Find a login didn't open");
    }
    return 0;
  }
  return ::DefWindowProcW(window, message, wide, narrow);
}

// ---- the window that was in front ----------------------------------------------

FrontWindow FrontWindow::Now() {
  FrontWindow front;
  front.window_ = ::GetForegroundWindow();
  if (!front.window_) return {};
  front.thread_ = ::GetWindowThreadProcessId(front.window_, &front.process_);
  if (front.thread_ == 0 || front.process_ == 0) return {};
  if (front.process_ == ::GetCurrentProcessId() || IsShell(front.window_)) return front;
  if (const HANDLE process = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, front.process_)) {
    front.held_ = std::shared_ptr<void>(process, [](void* handle) { ::CloseHandle(handle); });
    const std::optional<DWORD> theirs = IntegrityOf(process);
    const std::optional<DWORD> ours = IntegrityOf(::GetCurrentProcess());
    front.canType_ = theirs && ours && *theirs <= *ours;
  }
  return front;
}

bool FrontWindow::IsThere() const {
  if (!window_ || !::IsWindow(window_)) return false;
  DWORD process = 0;
  return ::GetWindowThreadProcessId(window_, &process) == thread_ && process == process_;
}

void FrontWindow::BringBack() const {
  if (IsThere()) ::SetForegroundWindow(window_);
}

// ---- typing --------------------------------------------------------------------

bool HoldsKeys() {
  for (const int key : {VK_SHIFT, VK_CONTROL, VK_MENU, VK_LWIN, VK_RWIN, VK_RETURN, VK_SPACE}) {
    if (::GetAsyncKeyState(key) & 0x8000) return true;
  }
  return false;
}

bool TypeText(std::wstring_view text) {
  if (!CanType(text)) return false;
  std::vector<INPUT> presses(text.size() * 2);
  for (size_t i = 0; i < text.size(); ++i) {
    for (size_t up = 0; up < 2; ++up) {
      INPUT& press = presses[i * 2 + up];
      press.type = INPUT_KEYBOARD;
      press.ki.wScan = text[i];
      press.ki.dwFlags = KEYEVENTF_UNICODE | (up ? KEYEVENTF_KEYUP : 0u);
    }
  }
  const UINT sent = ::SendInput(static_cast<UINT>(presses.size()), presses.data(), sizeof(INPUT));
  const bool all = sent == presses.size();
  ::SecureZeroMemory(presses.data(), presses.size() * sizeof(INPUT));
  return all;
}

// ---- the clipboard -------------------------------------------------------------

bool QuickClipboard::Put(std::wstring_view text, bool secret) {
  if (!owner_ || text.empty()) return false;
  const OpenedClipboard clipboard(owner_);
  if (!clipboard || !::EmptyClipboard()) {
    LogWarn("burner: the clipboard refused a copy");
    return false;
  }
  std::wstring ended(text);
  const bool put =
      (!secret || PutMarks()) && PutBytes(CF_UNICODETEXT, ended.c_str(), (ended.size() + 1) * sizeof(wchar_t));
  Wipe(ended);
  if (!put) {
    ::EmptyClipboard();
    LogWarn("burner: the clipboard refused a copy");
  }
  holds_ = put && secret;
  return put;
}

bool QuickClipboard::Clear() {
  if (!holds_) return true;
  const OpenedClipboard clipboard(owner_);
  if (!clipboard) return false;
  // looked at with the clipboard open, when nothing else can change it
  if (::GetClipboardOwner() == owner_) ::EmptyClipboard();
  holds_ = false;
  return true;
}

}  // namespace urnw::sidecar::burner::quick
