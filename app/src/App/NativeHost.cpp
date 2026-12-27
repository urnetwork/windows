// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "NativeHost.h"

#include <shellapi.h>  // CommandLineToArgvW

#include <string>
#include <vector>

#include "Sdk.h"

namespace urnw {
namespace {

// The program's arguments, without its own name.
urnet::StringList Arguments() {
  urnet::StringList arguments;
  int count = 0;
  wchar_t** all = ::CommandLineToArgvW(::GetCommandLineW(), &count);
  if (!all) return arguments;
  for (int i = 1; i < count; ++i) arguments.push_back(winrt::to_string(all[i]));
  ::LocalFree(all);
  return arguments;
}

std::wstring ExePath() {
  std::vector<wchar_t> buffer(MAX_PATH);
  for (;;) {
    const DWORD length = ::GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0) return {};
    if (length < buffer.size()) return std::wstring(buffer.data(), length);
    buffer.resize(buffer.size() * 2);
  }
}

// Starts this program again as the app. Out of the browser's job, or the app would end with
// this process: Firefox ends all that its native host started. No handle goes along, for the
// browser waits for the end of the pipes that it gave this process.
bool OpenApp() {
  const std::wstring exe = ExePath();
  if (exe.empty()) return false;
  constexpr DWORD kDetached = DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP;
  // a job that lets nothing out refuses the first; the app is there then for as long as the browser
  for (const DWORD flags : {kDetached | CREATE_BREAKAWAY_FROM_JOB, kDetached}) {
    std::wstring command = L"\"" + exe + L"\"";
    STARTUPINFOW startup{.cb = sizeof(startup)};
    PROCESS_INFORMATION process{};
    if (::CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, flags, nullptr, nullptr, &startup,
                         &process)) {
      // the person pressed it in the browser, in front: the app may come before it
      ::AllowSetForegroundWindow(process.dwProcessId);
      ::CloseHandle(process.hThread);
      ::CloseHandle(process.hProcess);
      return true;
    }
    if (::GetLastError() != ERROR_ACCESS_DENIED) return false;
  }
  return false;
}

}  // namespace

std::optional<int> RunAsNativeHost() {
  urnet::StringList arguments;
  try {
    arguments = Arguments();
    if (!urnet::isSidecarNativeHost(arguments)) return std::nullopt;
  } catch (...) {
    // the app's own start says what is wrong
    return std::nullopt;
  }
  try {
    return static_cast<int>(urnet::runSidecarNativeHost(arguments, OpenApp));
  } catch (...) {
    return 1;
  }
}

}  // namespace urnw
