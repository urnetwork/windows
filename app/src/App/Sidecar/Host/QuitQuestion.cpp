// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Host/QuitQuestion.h"

#include <commctrl.h>

#include <string>

#include "Localization.h"
#include "Log.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar {
namespace {

constexpr int kQuitAnyway = 1000;

HRESULT CALLBACK OnQuestion(HWND question, UINT event, WPARAM, LPARAM, LONG_PTR) {
  // from the tray's menu there is no window of the app's for it to stand over
  if (event == TDN_CREATED) ::SetForegroundWindow(question);
  return S_OK;
}

}  // namespace

bool MayQuit(HWND window) {
  const bool losesEnclave = urnet::quitLosesEnclave();
  const bool stopsMail = urnet::quitStopsMail();
  if (!losesEnclave && !stopsMail) return true;
  static bool asking = false;
  if (asking) return false;
  // Windows' own dialog: Quit is in the tray's menu, where the app may show no window, and a sheet
  // of the app's may be open over its pages, which takes no second one
  const std::wstring title = Localized(losesEnclave ? "quit_enclave_title" : "quit_mail_title");
  std::wstring text = Localized(losesEnclave ? "quit_enclave_line" : "quit_mail_line");
  if (losesEnclave && stopsMail) text += L"\n\n" + Localized("quit_mail_line");
  const std::wstring quit = Localized("quit_anyway");
  const std::wstring keep = Localized("quit_keep_open");
  const TASKDIALOG_BUTTON buttons[] = {{kQuitAnyway, quit.c_str()}, {IDCANCEL, keep.c_str()}};
  TASKDIALOGCONFIG config{.cbSize = sizeof(TASKDIALOGCONFIG)};
  config.hwndParent = window && ::IsWindowVisible(window) ? window : nullptr;
  config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW | TDF_SIZE_TO_CONTENT;
  if (kit::LaidOutFromRight()) config.dwFlags |= TDF_RTL_LAYOUT;
  config.pszWindowTitle = L"URnetwork";
  config.pszMainInstruction = title.c_str();
  config.pszContent = text.c_str();
  config.cButtons = ARRAYSIZE(buttons);
  config.pButtons = buttons;
  config.nDefaultButton = IDCANCEL;
  config.pfCallback = OnQuestion;
  int pressed = IDCANCEL;
  asking = true;
  const HRESULT asked = ::TaskDialogIndirect(&config, &pressed, nullptr, nullptr);
  asking = false;
  if (FAILED(asked)) {
    // Quit is the only way to end the app: a question that can't be asked doesn't take it away
    LogError("sidecar: no question before Quit ({:#x})", static_cast<uint32_t>(asked));
    return true;
  }
  return pressed == kQuitAnyway;
}

}  // namespace urnw::sidecar
