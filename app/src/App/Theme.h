// The app's theme: its dark colors or its light (dim) ones, as the Appearance
// setting chooses (Appearance.h; owner, 2026-12-07).
//
// The choice is the sdk's, kept in the local state across a sign-out
// (SdkHost::StoredAppearance, SetAppearance; sdk LocalState.GetAppearance).
// Auto follows Windows's app mode, read at start and again on every
// WM_SETTINGCHANGE "ImmersiveColorSet", which the tray's hidden window
// receives (TrayIcon.cpp). A change applies at once and rebuilds nothing:
//
//   * every token's live brush (UrColors.h MakeBrush) and every Ur* brush of
//     App.xaml is recolored in place;
//   * the window's root and every dialog take the theme as their
//     RequestedTheme, which re-themes WinUI's own controls and App.xaml's
//     theme dictionaries. A ContentDialog is hosted in a popup outside the
//     window's tree and does not inherit the root's theme, so each one is
//     tracked (Track). A flyout or a tooltip takes its target's (WinUI walks up
//     from the target to the first RequestedTheme), so they need nothing;
//   * the window's frame and caption buttons (WindowShell.cpp) and the tray's
//     menus follow;
//   * the few surfaces that bake a color into something that is not a brush (a
//     gradient stop, the hero's ground, a web view's backdrop) redraw from a
//     Subscribe callback.
//
// Everything here runs on the UI thread, except the token conversions
// (UrColors.h).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>

#include <windows.h>

#include <winrt/Microsoft.UI.Xaml.h>

#include "Appearance.h"

namespace urnw::theme {

// Where the choice is kept: the sdk's local state (AppController wires it).
struct Store {
  // the stored choice; asked once, at Start
  std::function<appearance::Choice()> read;
  // stores a choice the user made; returns at once
  std::function<void(appearance::Choice)> write;
};

// Reads the stored choice and Windows's mode, applies them, and gives App.xaml's
// Ur* brushes to the theme. Once, before the window exists.
void Start(Store store);

// The user's choice, Dark until they make one.
appearance::Choice CurrentChoice();

// The user chose: stores the choice and applies it.
void SetChoice(appearance::Choice choice);

// The stored choice changed under the app (the sdk's listener, a new network
// space): applies it without storing it again.
void OnStoredChoice(appearance::Choice choice);

// Whether Windows asks apps for their light theme (HKCU ...\Themes\Personalize
// AppsUseLightTheme; light when the value is missing, as Windows has it).
bool SystemPrefersLight();

// Windows changed its colors: read its mode again; Auto follows.
void OnSystemColorsChanged();

// Gives `element` the theme as its RequestedTheme now and after every change,
// for as long as it lives: the window's root, and every ContentDialog.
void Track(winrt::Microsoft::UI::Xaml::FrameworkElement const& element);

// The window whose Win32 menus follow the theme: the tray's.
void SetMenuOwner(HWND hwnd);

// Runs the callback after every change of the choice or of the theme shown,
// until the subscription is dropped. Keep it as long as the callback's owner.
using Subscription = std::shared_ptr<std::function<void()>>;
[[nodiscard]] Subscription Subscribe(std::function<void()> changed);

}  // namespace urnw::theme
