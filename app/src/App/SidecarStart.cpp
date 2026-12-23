// SPDX-License-Identifier: MPL-2.0
// Built without the precompiled header (App.vcxproj): plain Win32, no WinRT.
#include "SidecarStart.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>
#include <vector>

#include "InstanceHandover.h"
#include "SingleInstance.h"

namespace urnw {
namespace {

// The folder of this program, with its last backslash, or empty.
std::wstring ProgramFolder() {
  std::vector<wchar_t> buffer(MAX_PATH);
  for (;;) {
    const DWORD length = ::GetModuleFileNameW(nullptr, buffer.data(),
                                              static_cast<DWORD>(buffer.size()));
    if (length == 0) return {};
    if (length < buffer.size()) {
      const std::wstring path(buffer.data(), length);
      const auto separator = path.find_last_of(L'\\');
      return separator == std::wstring::npos ? std::wstring() : path.substr(0, separator + 1);
    }
    buffer.resize(buffer.size() * 2);
  }
}

}  // namespace

bool LaunchedToStartSidecar() {
  return instance::HasArgument(::GetCommandLineW(), kStartSidecarArgument);
}

int StartSidecar() {
  if (UpdateInProgress()) return 0;
  const std::wstring folder = ProgramFolder();
  if (folder.empty()) return 1;
  const std::wstring program = folder + L"ur.exe";
  std::wstring command = L"\"" + program + L"\" app-daemon background";
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process{};
  if (!::CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, folder.c_str(), &startup, &process)) {
    return 1;
  }
  ::CloseHandle(process.hThread);
  ::CloseHandle(process.hProcess);
  return 0;
}

}  // namespace urnw
