// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/Links.h"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.System.h>

#include "Log.h"

namespace urnw::sidecar {

void OpenLink(const std::string& url) {
  try {
    const winrt::Windows::Foundation::Uri uri(winrt::to_hstring(url));
    if (uri.SchemeName() != L"https") return;
    winrt::Windows::System::Launcher::LaunchUriAsync(uri);
  } catch (const winrt::hresult_error& e) {
    LogWarn("sidecar: a link did not open: {}", winrt::to_string(e.message()));
  }
}

}  // namespace urnw::sidecar
