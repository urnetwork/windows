// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/LimitWords.h"

#include <string>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar {

namespace {

std::wstring AmountText(int64_t count, const std::optional<urnet::SidecarMailSize>& size) {
  return std::wstring{size ? burner::MailSizeText(size) : CountText(count)};
}

}  // namespace

kit::hstring LimitText(const std::optional<urnet::SidecarLimitText>& limit) {
  if (!limit) return {};
  // a text without the two leaves them out
  const std::wstring fact{
      Say(limit->fact_key, AmountText(limit->used, limit->used_size), AmountText(limit->limit, limit->limit_size))};
  const std::string& helpKey = limit->offer_key.empty() ? limit->help_key : limit->offer_key;
  if (helpKey.empty()) return kit::hstring{fact};
  const std::wstring until{
      InSentence(limit->until_is_day ? DayText(limit->until_millis) : DateTimeText(limit->until_millis))};
  return kit::hstring{fact + L" " + std::wstring{Say(helpKey, until)}};
}

}  // namespace urnw::sidecar
