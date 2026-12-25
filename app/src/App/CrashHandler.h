// What the app does as it crashes: it leaves the record CrashRecord.h describes
// in its log directory, and lets Windows go on ending it. The next start hands
// the record to the sdk (CrashReports.h), and the user is asked whether to send
// it. Nothing is sent from here.
//
// Only this app's own process, and only crashes the app did not ask for: a crash
// while the app is quitting is not one the user saw the app close by.
//
// It does not see every ending. A fail-fast ends the process past every handler,
// except one that XAML starts from an exception, which App's UnhandledException
// handler records first; and a panic in the sdk's Go code ends the process by
// itself, after it wrote its own file, which the sdk reads beside this record.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <filesystem>

namespace urnw {

// Prepares everything a crash will use, the open record file included, and
// installs the handlers. UI thread, once, after the last run's record was taken
// (TakeCrashReports), because it empties the file.
void InstallCrashHandler(const std::filesystem::path& logDir);

// Records a crash that is about to end the process without raising an exception
// the handler sees. `code` is its HRESULT.
void RecordCrash(std::uint32_t code);

// The app is ending because it was asked to: nothing is recorded any more.
void DisarmCrashHandler();

}  // namespace urnw
