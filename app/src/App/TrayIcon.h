// System tray icon — the Windows equivalent of the macOS menu-bar item.
// Classic Win32 Shell_NotifyIcon (there is no WinUI tray API): GUID identity +
// NOTIFYICON_VERSION_4, left-click toggles a flyout, right-click shows a menu.
// Four icon states mirror the macOS connect x provide matrix, switched for the
// light/dark taskbar theme.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include "NetworkMenuPresentation.h"
#include "TrayConnectionState.h"

namespace urnw {

// Connect x provide, matching the four macOS menu-bar assets.
enum class TrayState { NoProvideNoConnect, NoProvideConnect, ProvideNoConnect, ProvideConnect };

class TrayIcon {
 public:
  struct Callbacks {
    std::function<void(POINT anchor)> onLeftClick;   // toggle flyout at anchor
    std::function<void()> onShowWindow;              // menu: Open
    std::function<void()> onConnectToggle;           // menu: Connect/Disconnect
    // which of the two the menu offers, if either (TrayConnectionState.h)
    std::function<tray::Action()> connectAction;
    // menu: Quit. The user's explicit Quit, which stops the tunnel and the
    // provider in the service as well as the app (AppLifetime.h).
    std::function<void()> onQuit;
    // A WM_CLOSE sent to the tray's window from outside the app (`taskkill /im`
    // without /f, an installer). The app exits and the service keeps what it
    // runs: nobody chose Quit.
    std::function<void()> onCloseRequest;
    // Windows is ending the user's session: a sign-out, a shutdown or a
    // restart (WM_ENDSESSION). It stops the tunnel and the provider as Quit
    // does (AppLifetime.h), before the handler returns and Windows ends the
    // process.
    std::function<void()> onSessionEnd;
    // Windows locked the user's session, or it was unlocked (WM_WTSSESSION_CHANGE).
    std::function<void(bool locked)> onSessionLock;
    // A click on the notification the tray last showed, with the tag it was
    // shown with (ShowBalloon), 0 for one with nothing to open.
    std::function<void(int tag)> onBalloonClick;

    // --- the two escapes, shown only when they are the answer to something ---
    //
    // THE TRAY IS THE ONLY SURFACE THAT ALWAYS EXISTS. Closing the window hides
    // to tray and the tunnel keeps running (the service owns it), so when a
    // tunnel stops carrying traffic the user may have no window to press
    // anything in — which is the "kill the app and my internet stays blocked"
    // half of the owner's report. Both items below therefore have to work with
    // no main window and without opening one.
    //
    // Each is a PAIR: a predicate that decides whether the item appears at all,
    // and the action. An item that is always present but usually inert teaches
    // people to ignore it; an item that appears exactly when it is the fix does
    // not. Both predicates are read at menu-build time, i.e. at the click.

    // "The service still has routes installed" — a tunnel is carrying (or
    // failing to carry) this machine's traffic right now.
    std::function<bool()> canStopTunnel;
    std::function<void()> onStopTunnel;

    // "A firewall policy is in force with no tunnel up" — the kill switch is
    // holding this machine blocked. Turning it off is the one click that lifts
    // it immediately rather than at the next transition.
    std::function<bool()> canLiftKillSwitch;
    std::function<void()> onLiftKillSwitch;

    // --- the network rows (NetworkMenuPresentation.h; owner, 2026-12-01) ---
    //
    // This device, the Devices submenu and the Listeners submenu, as
    // Tailscale's menu shows a network. Read when the menu opens, and again as
    // each submenu opens, so a read the opening started shows once it lands.
    // A row's click copies its text; "Review in app" opens the window
    // (onShowWindow). Unset, the menu has no network rows.
    std::function<networkmenu::Menu()> networkMenu;
    // The menu opened, and closed: the sdk reads the network's devices only
    // while it is open (NetworkMenuViewController).
    std::function<void()> onMenuOpened;
    std::function<void()> onMenuClosed;
  };

  TrayIcon() = default;
  // The hidden window holds a pointer to this object in GWLP_USERDATA, so the
  // window must never outlive it: a click or a TaskbarCreated broadcast
  // afterwards would re-enter WndProc on freed memory. Not hypothetical — a
  // failure anywhere after Create() shows a MODAL message box, and a modal box
  // pumps the message queue while the owning AppController is being destroyed.
  ~TrayIcon();

  TrayIcon(const TrayIcon&) = delete;
  TrayIcon& operator=(const TrayIcon&) = delete;

  bool Create(HINSTANCE instance, Callbacks callbacks);
  void Destroy();

  // The connect x provide art, or while the tray says the internet is slow
  // (SlowInternet.h), the tunnel icon `slowIcon`, 1 to 4, in its place.
  void SetState(TrayState state, int slowIcon = 0);
  void SetTooltip(const std::wstring& tip);
  // A notification from the tray, which Windows shows as a toast. `tag` names
  // what a click on it opens (Callbacks::onBalloonClick); 0 opens nothing.
  // `quiet` shows it without a sound (NIIF_NOSOUND): a notice shown again, or
  // corrected, that already alerted once. A new one replaces the one showing.
  // False when the shell refused it.
  bool ShowBalloon(const std::wstring& title, const std::wstring& text, int tag = 0,
                   bool quiet = false);
  // Takes down the notification showing, when it is the one shown last and with
  // `tag` (an empty NIF_INFO, which ends a balloon still on screen). A toast
  // Windows has already moved to the notification centre stays there; its click
  // still opens what `tag` names, which then shows what holds now.
  void HideBalloon(int tag);

  HWND MessageWindow() const { return hwnd_; }

 private:
  static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
  // (re)registers the notify icon; also on Explorer restart. False means there
  // is no icon — the app has no UI at all then, so the caller must say so.
  bool AddIcon();
  // Fills in whichever identity this icon is registered under (see useGuid_).
  void FillIdentity(NOTIFYICONDATAW& nid) const;
  void OnThemeChanged();
  void UpdateIcon();
  void ShowContextMenu(POINT pt);
  // Appends the network rows to the menu: a separator, this device, and the
  // Devices and Listeners submenus, each kept in devicesMenu_ and
  // listenersMenu_ while the menu shows.
  void AppendNetworkRows(HMENU menu);
  // A network submenu is about to show (WM_INITMENUPOPUP): its rows again,
  // from the newest snapshot.
  void OnInitMenuPopup(HMENU popup);
  // Puts text on the clipboard as Unicode text. False when the clipboard was
  // not ours to set.
  bool CopyToClipboard(const std::wstring& text);
  HICON CurrentIcon();

  HWND hwnd_ = nullptr;
  HINSTANCE instance_ = nullptr;
  Callbacks cb_;
  TrayState state_ = TrayState::NoProvideNoConnect;
  // 1 to 4 while slow; 0 for the state's own art
  int slowIcon_ = 0;
  // the tooltip last set, which AddIcon gives the icon again
  std::wstring tip_;
  bool darkTaskbar_ = false;
  UINT wmTaskbarCreated_ = 0;  // re-add the icon if Explorer restarts
  // A NIF_GUID registration is bound to the executable's PATH: run the same
  // build from a different folder and Shell_NotifyIcon(NIM_ADD) fails, leaving
  // the app with no icon and no way in. Cleared when that happens, which falls
  // the whole icon back to the classic hwnd+uID identity.
  bool useGuid_ = true;
  // the tag of the notification shown last
  int balloonTag_ = 0;
  // the network submenus of the menu showing, null while none shows; the menu
  // owns them
  HMENU devicesMenu_ = nullptr;
  HMENU listenersMenu_ = nullptr;
  // what each copy row of the menu showing copies, by its command id's place
  // in its range; refilled with the rows
  std::vector<std::wstring> topCopyTexts_;
  std::vector<std::wstring> devicesCopyTexts_;
  std::vector<std::wstring> listenersCopyTexts_;
};

}  // namespace urnw
