// The Pro features notice's words with their date filled in, and the mail link
// for special proxy needs under it (ProFeaturesNotice.h), the same in the main
// window's notice and above the device list.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "ProFeaturesNotice.h"

namespace urnw::profeatures {

// The body: its key's words, with the day `endTimeMillis` falls on in the
// reader's time zone where they name one.
winrt::hstring MessageText(const Words& words, std::int64_t endTimeMillis);
// The line for special proxy needs, a mail link to the support address
// (SupportContact.h). It starts collapsed; the notice shows it for
// Words::asksProxyNeeds.
winrt::Microsoft::UI::Xaml::Controls::HyperlinkButton MakeProxyNeedsLink(
    winrt::hstring const& automationId);

}  // namespace urnw::profeatures
