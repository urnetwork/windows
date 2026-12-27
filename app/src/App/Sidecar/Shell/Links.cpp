// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/Links.h"

#include <chrono>
#include <utility>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.System.h>

#include "Log.h"
#include "Sidecar/Core/PageOpening.h"

namespace urnw::sidecar {
namespace {

// how long the sdk's thread waits for the browser to take a page
constexpr std::chrono::milliseconds kPageWait{10'000};

// What went wrong is said by its number alone: Windows' own words can hold the address.
winrt::fire_and_forget LaunchPage(std::string address, std::function<void(bool opened)> done) {
  bool opened = false;
  try {
    const winrt::Windows::Foundation::Uri uri(winrt::to_hstring(address));
    if (uri.SchemeName() == L"https") opened = co_await winrt::Windows::System::Launcher::LaunchUriAsync(uri);
  } catch (const winrt::hresult_error& e) {
    LogWarn("sidecar: a sign-in's page did not open: {:#x}", static_cast<uint32_t>(e.code()));
  }
  done(opened);
}

// The same: a public name's link can be the key to it.
void Open(const std::string& url, bool http) {
  try {
    const winrt::Windows::Foundation::Uri uri(winrt::to_hstring(url));
    if (uri.SchemeName() != L"https" && !(http && uri.SchemeName() == L"http")) return;
    winrt::Windows::System::Launcher::LaunchUriAsync(uri);
  } catch (const winrt::hresult_error& e) {
    LogWarn("sidecar: a link did not open: {:#x}", static_cast<uint32_t>(e.code()));
  }
}

}  // namespace

void OpenLink(const std::string& url) { Open(url, false); }
void OpenWritten(const std::string& url) { Open(url, true); }
void OpenOnNetwork(const std::string& url) { Open(url, true); }

urnet::SidecarPageOpener PageOpener(Post ui) {
  return [ui = std::move(ui)](std::string address) {
    // the one reason of its own that a person can't see: a browser would get the address cut short
    if (kPageAddressLimit < address.size()) {
      LogWarn("sidecar: a sign-in's page was not opened: its address has {} characters, and a browser takes {}",
              address.size(), kPageAddressLimit);
    }
    return OpenPageOn(ui, address, kPageWait, LaunchPage);
  };
}

}  // namespace urnw::sidecar
