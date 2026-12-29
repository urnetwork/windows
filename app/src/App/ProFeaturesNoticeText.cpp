// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "ProFeaturesNoticeText.h"

#include <winrt/Microsoft.UI.Xaml.Automation.h>

#include "Localization.h"
#include "SubscriptionStateText.h"  // TrialEndDateText, the app's medium date
#include "SupportContact.h"

namespace urnw::profeatures {

winrt::hstring MessageText(const Words& words, std::int64_t endTimeMillis) {
  if (!words.dated) return winrt::hstring{Localized(words.messageKey)};
  return winrt::hstring{Format(words.messageKey, substate::TrialEndDateText(endTimeMillis))};
}

winrt::Microsoft::UI::Xaml::Controls::HyperlinkButton MakeProxyNeedsLink(
    winrt::hstring const& automationId) {
  using namespace winrt::Microsoft::UI::Xaml;
  Controls::TextBlock text;
  text.Text(winrt::hstring{Format(kProxyNeedsKey, std::wstring{support::kSupportEmail})});
  text.TextWrapping(TextWrapping::Wrap);
  Controls::HyperlinkButton link;
  link.Content(text);
  link.NavigateUri(winrt::Windows::Foundation::Uri(winrt::hstring{support::kSupportEmailUrl}));
  link.Padding(ThicknessHelper::FromLengths(0, 0, 0, 0));
  link.Visibility(Visibility::Collapsed);
  Automation::AutomationProperties::SetAutomationId(link, automationId);
  Automation::AutomationProperties::SetName(link, text.Text());
  return link;
}

}  // namespace urnw::profeatures
