// SPDX-License-Identifier: MPL-2.0
// the project compiles with /Yu"pch.h" (App.vcxproj), so every translation unit
// must include it first
#include "pch.h"

#include "TrayIcon.h"

#include <windowsx.h>  // GET_X_LPARAM / GET_Y_LPARAM
#include <wtsapi32.h>  // WTSRegisterSessionNotification

#include <cstring>
#include <exception>

#include "Ids.h"
#include "Localization.h"
#include "Log.h"
#include "PageContext.h"  // pages::AdvW — the two recovery items' labels
#include "Startup.h"  // FailVisible, at the window-procedure boundary
#include "Strings.h"
#include "Theme.h"    // the menus follow the app's theme; Auto follows Windows's mode
#include "resource.h"

namespace urnw {
namespace {

constexpr UINT kTrayCallbackMsg = WM_APP + 1;
// Icon id for the fallback (non-GUID) identity — see TrayIcon::useGuid_. Any
// value works; it is only unique within our own window.
constexpr UINT kTrayIconId = 1;
constexpr UINT kMenuOpen = 1;
constexpr UINT kMenuConnect = 2;
constexpr UINT kMenuQuit = 3;
constexpr UINT kMenuStopTunnel = 4;
constexpr UINT kMenuLiftKillSwitch = 5;
// "Review in app" in the network rows: opens the window
constexpr UINT kMenuOpenApp = 6;
// The network rows' copy items, each range as long as kMenuCopyRangeSize: an
// item's id less its range's first is its place in that range's copy texts.
constexpr UINT kMenuCopyRangeSize = 1000;
constexpr UINT kMenuTopCopyFirst = 1000;
constexpr UINT kMenuDevicesCopyFirst = 2000;
constexpr UINT kMenuListenersCopyFirst = 3000;
constexpr wchar_t kWindowClass[] = L"URnetworkTrayWindow";

// A network row's text as a menu item shows it. The names are other devices'
// words: a control or bidirectional-override character is dropped, so a name
// can't break the line or reorder what follows it, and an ampersand is
// doubled, so it shows rather than underlining the next letter.
std::wstring MenuItemText(const std::string& text) {
  std::wstring item;
  for (const wchar_t c : Widen(text)) {
    if (c < 0x20 || c == 0x7f || (0x202a <= c && c <= 0x202e) || (0x2066 <= c && c <= 0x2069)) {
      continue;
    }
    if (c == L'&') item += L'&';
    item += c;
  }
  return item;
}

// Appends the rows to a menu, the copy rows from `copyFirst`, and records what
// each copies in `copyTexts` (cleared first). Rows past the range are left out.
void AppendNetworkMenuRows(HMENU menu, const std::vector<networkmenu::Row>& rows, UINT copyFirst,
                           std::vector<std::wstring>& copyTexts) {
  copyTexts.clear();
  for (const networkmenu::Row& row : rows) {
    switch (row.kind) {
      case networkmenu::RowKind::Separator:
        ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        break;
      case networkmenu::RowKind::Label:
        ::AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, MenuItemText(row.label).c_str());
        break;
      case networkmenu::RowKind::OpenApp:
        ::AppendMenuW(menu, MF_STRING, kMenuOpenApp, MenuItemText(row.label).c_str());
        break;
      case networkmenu::RowKind::Copy:
        if (copyTexts.size() < kMenuCopyRangeSize) {
          ::AppendMenuW(menu, MF_STRING, copyFirst + static_cast<UINT>(copyTexts.size()),
                        MenuItemText(row.label).c_str());
          copyTexts.push_back(Widen(row.copyText));
        }
        break;
    }
  }
}

// The copy text of command `cmd` when it is in the range from `copyFirst`.
const std::wstring* CopyTextOf(UINT cmd, UINT copyFirst, const std::vector<std::wstring>& copyTexts) {
  if (cmd < copyFirst || copyFirst + kMenuCopyRangeSize <= cmd) return nullptr;
  const size_t i = cmd - copyFirst;
  return i < copyTexts.size() ? &copyTexts[i] : nullptr;
}

// Read the taskbar theme: SystemUsesLightTheme == 0 => dark taskbar.
bool IsDarkTaskbar() {
  HKEY key;
  if (::RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                      0, KEY_READ, &key) != ERROR_SUCCESS)
    return false;
  DWORD value = 1, size = sizeof(value), type = 0;
  ::RegQueryValueExW(key, L"SystemUsesLightTheme", nullptr, &type,
                     reinterpret_cast<BYTE*>(&value), &size);
  ::RegCloseKey(key);
  return value == 0;
}

}  // namespace

TrayIcon::~TrayIcon() { Destroy(); }

bool TrayIcon::Create(HINSTANCE instance, Callbacks callbacks) {
  instance_ = instance;
  cb_ = std::move(callbacks);
  darkTaskbar_ = IsDarkTaskbar();
  wmTaskbarCreated_ = ::RegisterWindowMessageW(L"TaskbarCreated");

  WNDCLASSEXW wc{};
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = &TrayIcon::WndProc;
  wc.hInstance = instance;
  wc.lpszClassName = kWindowClass;
  if (!::RegisterClassExW(&wc)) {
    const DWORD err = ::GetLastError();
    // Already registered is the normal second call; anything else means no
    // window, which means no icon and no app.
    if (err != ERROR_CLASS_ALREADY_EXISTS) {
      LogError("tray: RegisterClass failed: {}", err);
      return false;
    }
  }

  // A hidden top-level window receives the tray callback + broadcast messages
  // (a message-only window would miss TaskbarCreated). Its title is never shown,
  // so it stays an internal identifier.
  hwnd_ = ::CreateWindowExW(0, kWindowClass, L"URnetwork", 0, 0, 0, 0, 0, nullptr,
                            nullptr, instance, this);
  if (!hwnd_) {
    LogError("tray: CreateWindow failed: {}", ::GetLastError());
    return false;
  }
  // this window's menus wear the app's theme (Theme.h)
  theme::SetMenuOwner(hwnd_);
  if (!::WTSRegisterSessionNotification(hwnd_, NOTIFY_FOR_THIS_SESSION)) {
    LogWarn("tray: a locked session will not be heard ({})", ::GetLastError());
  }

  return AddIcon();
}

void TrayIcon::FillIdentity(NOTIFYICONDATAW& nid) const {
  nid.hWnd = hwnd_;
  if (useGuid_) {
    nid.uFlags |= NIF_GUID;
    nid.guidItem = ids::kTrayIconGuid;
  } else {
    nid.uID = kTrayIconId;
  }
}

bool TrayIcon::AddIcon() {
  // Two attempts at most: the stable GUID first, then the classic hwnd+uID.
  for (;;) {
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE | NIF_SHOWTIP;
    nid.uCallbackMessage = kTrayCallbackMsg;
    nid.hIcon = CurrentIcon();
    // the tooltip it had, when Explorer restarted
    wcsncpy_s(nid.szTip, (tip_.empty() ? Localized("app_name") : tip_).c_str(), _TRUNCATE);
    FillIdentity(nid);

    // If a stale registration from a previous run lingers, clear it.
    ::Shell_NotifyIconW(NIM_DELETE, &nid);
    if (::Shell_NotifyIconW(NIM_ADD, &nid)) {
      nid.uVersion = NOTIFYICON_VERSION_4;
      if (!::Shell_NotifyIconW(NIM_SETVERSION, &nid)) {
        // NOT cosmetic. Without NOTIFYICON_VERSION_4 the shell sends the v0
        // callback convention — lParam is the mouse message and wParam is the
        // icon id — so WndProc's LOWORD(lParam) test never matches and the
        // anchor read out of wParam is garbage. Both clicks would be dead: an
        // icon that is visibly there, does nothing, and offers no way into or
        // out of the app. Reporting that as "icon added" would be the same lie
        // this work package exists to remove, so take the icon back down and
        // fail.
        LogError("tray: Shell_NotifyIcon(SETVERSION) failed — the icon would not "
                 "respond to clicks; removing it");
        ::Shell_NotifyIconW(NIM_DELETE, &nid);
        return false;
      }
      LogInfo("tray: icon added ({} identity)", useGuid_ ? "guid" : "hwnd+id");
      return true;
    }

    // Shell_NotifyIcon does not document setting the last error, so the code is
    // a hint, not a diagnosis.
    const DWORD err = ::GetLastError();
    if (useGuid_) {
      // Expected whenever the exe has moved since the GUID was first
      // registered (a build copied out of the output dir, then installed by the
      // MSI). Not fatal — the icon just loses the user's show/hide preference.
      LogWarn("tray: Shell_NotifyIcon(ADD) with the stable guid failed (last error {}); "
              "retrying with an hwnd+id identity", err);
      useGuid_ = false;
      continue;
    }
    LogError("tray: Shell_NotifyIcon(ADD) failed (last error {}) — there is no icon "
             "in the notification area", err);
    return false;
  }
}

void TrayIcon::Destroy() {
  if (!hwnd_) return;
  NOTIFYICONDATAW nid{};
  nid.cbSize = sizeof(nid);
  FillIdentity(nid);
  if (!::Shell_NotifyIconW(NIM_DELETE, &nid))
    LogWarn("tray: Shell_NotifyIcon(DELETE) failed — the icon may linger until hover");
  // Cut the back-pointer BEFORE destroying the window: DestroyWindow dispatches
  // WM_DESTROY/WM_NCDESTROY synchronously, and anything still queued for this
  // window must find a null `self` and fall through to DefWindowProc rather
  // than call into an object that is going away.
  ::SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
  ::WTSUnRegisterSessionNotification(hwnd_);
  ::DestroyWindow(hwnd_);
  hwnd_ = nullptr;
  LogInfo("tray: icon removed");
}

void TrayIcon::SetState(TrayState state, int slowIcon) {
  state_ = state;
  slowIcon_ = 0 < slowIcon && slowIcon <= 4 ? slowIcon : 0;
  UpdateIcon();
}

void TrayIcon::SetTooltip(const std::wstring& tip) {
  tip_ = tip;
  NOTIFYICONDATAW nid{};
  nid.cbSize = sizeof(nid);
  nid.uFlags = NIF_TIP | NIF_SHOWTIP;
  FillIdentity(nid);
  wcsncpy_s(nid.szTip, tip.c_str(), _TRUNCATE);
  if (!::Shell_NotifyIconW(NIM_MODIFY, &nid))
    LogDebug("tray: Shell_NotifyIcon(MODIFY tip) failed");
}

bool TrayIcon::ShowBalloon(const std::wstring& title, const std::wstring& text, int tag,
                           bool quiet) {
  NOTIFYICONDATAW nid{};
  nid.cbSize = sizeof(nid);
  nid.uFlags = NIF_INFO;
  FillIdentity(nid);
  wcsncpy_s(nid.szInfoTitle, title.c_str(), _TRUNCATE);
  wcsncpy_s(nid.szInfo, text.c_str(), _TRUNCATE);
  nid.dwInfoFlags = static_cast<DWORD>(quiet ? (NIIF_USER | NIIF_NOSOUND) : NIIF_USER);
  if (!::Shell_NotifyIconW(NIM_MODIFY, &nid)) {
    LogDebug("tray: Shell_NotifyIcon(MODIFY balloon) failed");
    return false;
  }
  balloonTag_ = tag;
  return true;
}

void TrayIcon::HideBalloon(int tag) {
  if (tag == 0 || balloonTag_ != tag) return;
  NOTIFYICONDATAW nid{};
  nid.cbSize = sizeof(nid);
  nid.uFlags = NIF_INFO;
  FillIdentity(nid);
  // empty text: the shell ends the balloon on screen
  if (!::Shell_NotifyIconW(NIM_MODIFY, &nid)) {
    LogDebug("tray: Shell_NotifyIcon(MODIFY hide balloon) failed");
    return;
  }
  balloonTag_ = 0;
}

HICON TrayIcon::CurrentIcon() {
  // Resource ids: light and dark variants of each of the four states, and of
  // the four slow-internet tunnels, which take the state's place while slow.
  const int id =
      0 < slowIcon_
          ? (darkTaskbar_ ? IDI_TRAY_DARK_SLOW_BASE : IDI_TRAY_LIGHT_SLOW_BASE) + slowIcon_ - 1
          : (darkTaskbar_ ? IDI_TRAY_DARK_BASE : IDI_TRAY_LIGHT_BASE) + static_cast<int>(state_);
  // LoadImage at the small-icon metric, not LoadIcon: the notification area is
  // a SM_CXSMICON slot, and LoadIcon hands back the large image for the shell to
  // downscale, which is the usual cause of a fuzzy tray icon (and is wrong again
  // at every non-96dpi scale). LR_SHARED keeps the module's own shared handle —
  // the icon must stay valid for as long as it is displayed, and a per-call
  // handle here would leak one icon per state change.
  HICON icon = static_cast<HICON>(::LoadImageW(instance_, MAKEINTRESOURCEW(id), IMAGE_ICON,
                                               ::GetSystemMetrics(SM_CXSMICON),
                                               ::GetSystemMetrics(SM_CYSMICON),
                                               LR_DEFAULTCOLOR | LR_SHARED));
  if (!icon) {
    // The icon resources are compiled into the exe (App.rc), so this means the
    // binary is not the one it was built as. Without an icon the shell shows a
    // blank slot, which reads as "nothing happened".
    LogError("tray: icon resource {} could not be loaded: {}", id, ::GetLastError());
  }
  return icon;
}

void TrayIcon::UpdateIcon() {
  NOTIFYICONDATAW nid{};
  nid.cbSize = sizeof(nid);
  nid.uFlags = NIF_ICON;
  FillIdentity(nid);
  nid.hIcon = CurrentIcon();
  if (!::Shell_NotifyIconW(NIM_MODIFY, &nid))
    LogDebug("tray: Shell_NotifyIcon(MODIFY icon) failed — the icon may be stale");
}

void TrayIcon::OnThemeChanged() {
  bool dark = IsDarkTaskbar();
  if (dark != darkTaskbar_) {
    darkTaskbar_ = dark;
    UpdateIcon();
  }
}

void TrayIcon::AppendNetworkRows(HMENU menu) {
  if (!cb_.networkMenu) return;
  const networkmenu::Menu network = cb_.networkMenu();
  if (!network.active) return;
  ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  AppendNetworkMenuRows(menu, network.top, kMenuTopCopyFirst, topCopyTexts_);
  devicesMenu_ = ::CreatePopupMenu();
  if (devicesMenu_) {
    AppendNetworkMenuRows(devicesMenu_, network.devices, kMenuDevicesCopyFirst, devicesCopyTexts_);
    ::AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(devicesMenu_),
                  MenuItemText(network.devicesTitle).c_str());
  }
  if (network.showsListeners) {
    listenersMenu_ = ::CreatePopupMenu();
    if (listenersMenu_) {
      AppendNetworkMenuRows(listenersMenu_, network.listeners, kMenuListenersCopyFirst,
                            listenersCopyTexts_);
      ::AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(listenersMenu_),
                    MenuItemText(network.listenersTitle).c_str());
    }
  }
}

void TrayIcon::OnInitMenuPopup(HMENU popup) {
  if (!popup || (popup != devicesMenu_ && popup != listenersMenu_) || !cb_.networkMenu) return;
  const networkmenu::Menu network = cb_.networkMenu();
  // signed out while the menu shows: the rows it has stay until it closes
  if (!network.active) return;
  while (0 < ::GetMenuItemCount(popup)) ::DeleteMenu(popup, 0, MF_BYPOSITION);
  if (popup == devicesMenu_) {
    AppendNetworkMenuRows(popup, network.devices, kMenuDevicesCopyFirst, devicesCopyTexts_);
  } else {
    AppendNetworkMenuRows(popup, network.listeners, kMenuListenersCopyFirst, listenersCopyTexts_);
  }
}

bool TrayIcon::CopyToClipboard(const std::wstring& text) {
  if (text.empty() || !::OpenClipboard(hwnd_)) {
    LogDebug("tray: the clipboard could not be opened for a copy");
    return false;
  }
  bool copied = false;
  if (::EmptyClipboard()) {
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    if (HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE, bytes)) {
      if (void* target = ::GlobalLock(memory)) {
        std::memcpy(target, text.c_str(), bytes);
        ::GlobalUnlock(memory);
        // the clipboard owns the memory once this succeeds
        copied = ::SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
      }
      if (!copied) ::GlobalFree(memory);
    }
  }
  ::CloseClipboard();
  if (!copied) LogDebug("tray: the copy did not reach the clipboard");
  return copied;
}

void TrayIcon::ShowContextMenu(POINT pt) {
  // the sdk reads the network's devices only while the menu shows
  if (cb_.onMenuOpened) cb_.onMenuOpened();
  // AppendMenuW copies the item text, so the temporaries are fine.
  HMENU menu = ::CreatePopupMenu();
  ::AppendMenuW(menu, MF_STRING, kMenuOpen, Localized("open_urnetwork").c_str());
  // Connect or Disconnect, and neither without a status to act on: signed out,
  // or before the service's first status (TrayConnectionState.h).
  const tray::Action action = cb_.connectAction ? cb_.connectAction() : tray::Action::None;
  if (action != tray::Action::None) {
    ::AppendMenuW(menu, MF_STRING, kMenuConnect,
                  Localized(action == tray::Action::Disconnect ? "disconnect" : "connect")
                      .c_str());
  }

  // This device, the Devices and Listeners submenus (owner, 2026-12-01): a
  // quick look at the network, as Tailscale's menu has it. Each row copies.
  AppendNetworkRows(menu);

  // The escapes, each shown only while it is the answer to something. See the
  // note on Callbacks: this menu is the only surface that exists when the window
  // does not, so it is where a machine blocked by a tunnel has to be reachable
  // from. Separated from the everyday items above so they read as recovery
  // rather than as more settings.
  const bool stoppable = cb_.canStopTunnel && cb_.canStopTunnel();
  const bool liftable = cb_.canLiftKillSwitch && cb_.canLiftKillSwitch();
  if (stoppable || liftable) ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  if (stoppable) {
    // NOT "restore my internet" any more: that is what Disconnect does now, on
    // the happy path, and two items promising the same thing is a menu that
    // makes a stuck user choose. This is the RECOVERY one — it bypasses the
    // session worker, so it still works when the thing that is wedged is the
    // worker itself — and it is only offered when the ordinary Disconnect is
    // not the obvious answer (AppController::Start, canStopTunnel).
    ::AppendMenuW(
        menu, MF_STRING, kMenuStopTunnel,
        pages::AdvW("conn_tray_force_tunnel_off", L"Force the tunnel off (recovery)")
            .c_str());
  }
  if (liftable) {
    ::AppendMenuW(menu, MF_STRING, kMenuLiftKillSwitch,
                  pages::AdvW("conn_tray_lift_kill_switch",
                              L"Turn off the kill switch (unblock this machine)")
                      .c_str());
  }

  ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
  ::AppendMenuW(menu, MF_STRING, kMenuQuit, Localized("quit_urnetwork").c_str());

  // Required so the menu dismisses correctly when focus is lost.
  ::SetForegroundWindow(hwnd_);
  UINT cmd = ::TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD, pt.x, pt.y, 0,
                              hwnd_, nullptr);
  // the submenus go with the menu
  devicesMenu_ = nullptr;
  listenersMenu_ = nullptr;
  ::DestroyMenu(menu);
  if (cb_.onMenuClosed) cb_.onMenuClosed();

  if (const std::wstring* copyText = CopyTextOf(cmd, kMenuTopCopyFirst, topCopyTexts_)) {
    CopyToClipboard(*copyText);
  } else if (const std::wstring* copyText = CopyTextOf(cmd, kMenuDevicesCopyFirst, devicesCopyTexts_)) {
    CopyToClipboard(*copyText);
  } else if (const std::wstring* copyText =
                 CopyTextOf(cmd, kMenuListenersCopyFirst, listenersCopyTexts_)) {
    CopyToClipboard(*copyText);
  }

  switch (cmd) {
    case kMenuOpen: if (cb_.onShowWindow) cb_.onShowWindow(); break;
    case kMenuConnect: if (cb_.onConnectToggle) cb_.onConnectToggle(); break;
    case kMenuStopTunnel: if (cb_.onStopTunnel) cb_.onStopTunnel(); break;
    case kMenuLiftKillSwitch:
      if (cb_.onLiftKillSwitch) cb_.onLiftKillSwitch();
      break;
    case kMenuQuit: if (cb_.onQuit) cb_.onQuit(); break;
    case kMenuOpenApp: if (cb_.onShowWindow) cb_.onShowWindow(); break;
  }
}

LRESULT CALLBACK TrayIcon::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
  if (msg == WM_NCCREATE) {
    auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
    ::SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                        reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
  }
  auto* self = reinterpret_cast<TrayIcon*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
  if (!self) return ::DefWindowProcW(hwnd, msg, wParam, lParam);

  // Everything below runs the app's own callbacks — opening the window, talking
  // to the SDK, quitting — and any of them can throw. Unwinding a C++ exception
  // out of a window procedure is unsupported by Windows (the exception crosses
  // the kernel's dispatch frame), so the outcome is a crash with no explanation
  // rather than the error. Catch it here, at the boundary, and say what
  // happened.
  try {
    if (msg == self->wmTaskbarCreated_ && self->wmTaskbarCreated_ != 0) {
      LogInfo("tray: TaskbarCreated — re-adding the icon");
      // Try the stable GUID identity again: the fallback may have been taken
      // because Explorer was mid-restart, and staying on hwnd+uID forever would
      // permanently lose the user's "always show this icon" pin.
      self->useGuid_ = true;
      self->AddIcon();  // Explorer restarted; re-add the icon
      return 0;
    }

    switch (msg) {
      case kTrayCallbackMsg: {
        // With NOTIFYICON_VERSION_4 the event is LOWORD(lParam) and the anchor is
        // in (x, y) = GET_X/Y_LPARAM(wParam). AddIcon fails the whole icon if
        // that version could not be set, so this convention is the only one that
        // can reach here.
        const WORD event = LOWORD(lParam);
        POINT anchor{GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam)};
        if (event == NIN_SELECT || event == NIN_KEYSELECT) {
          if (self->cb_.onLeftClick) self->cb_.onLeftClick(anchor);
        } else if (event == NIN_BALLOONUSERCLICK) {
          if (self->cb_.onBalloonClick) self->cb_.onBalloonClick(self->balloonTag_);
        } else if (event == WM_CONTEXTMENU) {
          self->ShowContextMenu(anchor);
        }
        return 0;
      }
      case WM_INITMENUPOPUP:
        // a network submenu about to show takes the newest snapshot's rows
        self->OnInitMenuPopup(reinterpret_cast<HMENU>(wParam));
        return 0;
      case WM_SETTINGCHANGE:
        // Windows's colors changed: the taskbar's mode picks the icon, and
        // the apps' mode is what the Auto appearance follows (Theme.h)
        if (lParam && wcscmp(reinterpret_cast<const wchar_t*>(lParam), L"ImmersiveColorSet") == 0) {
          self->OnThemeChanged();
          theme::OnSystemColorsChanged();
        }
        return 0;
      case WM_WTSSESSION_CHANGE:
        // Win+L, or another person takes the computer
        if (wParam == WTS_SESSION_LOCK || wParam == WTS_SESSION_UNLOCK) {
          LogInfo("tray: the session was {}", wParam == WTS_SESSION_LOCK ? "locked" : "unlocked");
          if (self->cb_.onSessionLock) self->cb_.onSessionLock(wParam == WTS_SESSION_LOCK);
        }
        return 0;
      case WM_SYSCOMMAND:
        // Alt+F4 while this hidden window still holds the foreground after the
        // tray menu closes. DefWindowProc turns it into the WM_CLOSE below,
        // which exits the app. Closing hides to the tray (owner decision,
        // 2026-10-05), and this window is never shown, so there is nothing to
        // hide: the gesture does nothing. Quit is in the menu.
        if ((wParam & 0xFFF0) == SC_CLOSE) {
          LogInfo("tray: Alt+F4 on the tray window ignored: closing hides to the "
                  "tray, and Quit is in its menu");
          return 0;
        }
        return ::DefWindowProcW(hwnd, msg, wParam, lParam);
      case WM_CLOSE:
        // A WM_CLOSE from outside the app: `taskkill /im URnetwork.exe` without
        // /f, or an installer closing the app. DefWindowProc would destroy this
        // window and leave the app running with no tray icon and no way to
        // quit it, so the app exits instead. Not the menu's Quit: nobody chose
        // to stop the tunnel or the provider, so the service keeps them
        // (AppLifetime.h, CloseRequest).
        LogInfo("tray: WM_CLOSE received, exiting");
        if (self->cb_.onCloseRequest) self->cb_.onCloseRequest();
        return 0;
      case WM_ENDSESSION:
        // Windows is ending the session: a sign-out of Windows, a shutdown or a
        // restart. Stopped as on Quit before this returns, because Windows may
        // end the process as soon as it does. Not when the end was cancelled
        // (a false wParam). The Restart Manager closing the app for an
        // installer (ENDSESSION_CLOSEAPP) is no session end: it is a close
        // request, as an installer's WM_CLOSE is. Windows Installer asks it
        // for every install the package does not close the app for itself
        // (one run by hand, installer/Package.wxs), in the session msiexec
        // runs in; an app in another session is out of its reach, as it is of
        // WM_CLOSE's. WM_QUERYENDSESSION is DefWindowProc's: the app never
        // holds the end up.
        if (wParam && !(lParam & ENDSESSION_CLOSEAPP)) {
          LogInfo("tray: the Windows session is ending ({}), stopping as on quit",
                  (lParam & ENDSESSION_LOGOFF) ? "sign-out" : "shutdown or restart");
          if (self->cb_.onSessionEnd) self->cb_.onSessionEnd();
        } else if (wParam) {
          LogInfo("tray: the Restart Manager is closing the app for an installer, exiting");
          if (self->cb_.onCloseRequest) self->cb_.onCloseRequest();
        }
        return 0;
      default:
        return ::DefWindowProcW(hwnd, msg, wParam, lParam);
    }
  } catch (const std::exception& e) {
    LogError("tray: exception from a tray action (msg {}): {}", msg, e.what());
    FailVisible(L"URnetwork could not complete that action.", Widen(e.what()));
    return 0;
  } catch (...) {
    LogError("tray: unknown exception from a tray action (msg {})", msg);
    FailVisible(L"URnetwork could not complete that action.",
                L"An unknown exception reached the tray icon's window procedure.");
    return 0;
  }
}

}  // namespace urnw
