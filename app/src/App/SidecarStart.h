// "Keep running in the background" at a sign-in to Windows: this program,
// started by the user's Run value ids::kSidecarRunValue with
// kStartSidecarArgument, starts the sidecar daemon and ends. ur.exe could not
// be started by that value itself, since a console program opens a window.
//
// The value is ur's: the daemon writes and removes it when the user moves the
// switch in Settings (SidecarDaemon.SetBackground), and `ur app-daemon
// background` starts nothing while Task Manager has it switched off. Only the
// uninstall removes it here (installer/Package.wxs).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw {

inline constexpr std::wstring_view kStartSidecarArgument = L"--start-sidecar";

// This process was started to start the daemon, not the app.
bool LaunchedToStartSidecar();

// Starts the ur.exe beside this program, hidden, and answers this process's
// exit code without waiting for it. Nothing while an update installs: the app
// that follows the update starts the daemon. Shows and logs nothing: the app's
// log is a running app's.
int StartSidecar();

}  // namespace urnw
