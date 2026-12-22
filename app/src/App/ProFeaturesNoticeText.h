// The Pro features notice's words with their date filled in, and the Embed
// plan's link under it (ProFeaturesNotice.h), the same in the main window's
// notice and above the device list.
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
// The Embed plan's line, a link to its page in the browser. It starts collapsed;
// the notice shows it for Words::namesEmbedPlan.
winrt::Microsoft::UI::Xaml::Controls::HyperlinkButton MakeEmbedPlanLink(
    winrt::hstring const& automationId);

}  // namespace urnw::profeatures
