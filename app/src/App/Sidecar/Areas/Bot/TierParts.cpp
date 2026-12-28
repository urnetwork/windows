// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/TierParts.h"

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Windows.Foundation.h>

#include <utility>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Kit/FlowPanel.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;

kit::Pill TierPill(const std::string& tierId) {
  if (tierId == urnet::SidecarModelTierEnterprise) return {Loc("model_tier_enterprise"), kit::PillTone::Good};
  if (tierId == urnet::SidecarModelTierLight) return {Loc("model_tier_light"), kit::PillTone::Plain};
  if (tierId == urnet::SidecarModelTierNotPrivate) return {Loc("model_tier_not_private"), kit::PillTone::Quiet};
  return {};
}

hstring LabelWithout(const std::string& tierId, const std::string& label) {
  return TierPill(tierId).text.empty() ? NameText(label) : hstring{};
}

hstring TierCompanyWords(const std::string& name, const std::string& kindId) {
  if (kindId == urnet::SidecarModelTierCompanyPlan) return Say("model_tiers_company_plan", InSentence(name));
  if (kindId == urnet::SidecarModelTierCompanyHarness) return Say("model_tiers_company_harness", InSentence(name));
  if (kindId == urnet::SidecarModelTierCompanySearch) return Say("model_tiers_company_search", InSentence(name));
  if (kindId == urnet::SidecarModelTierCompanyOwnDevice) return Loc("model_tiers_company_own_device");
  if (kindId == urnet::SidecarModelTierCompanyOwnCloud) return Say("model_tiers_company_own_cloud", InSentence(name));
  if (kindId == urnet::SidecarModelTierCompanyKey) return Loc("model_tiers_company_key");
  return NameText(name);
}

controls::Panel MakePillLine() { return winrt::make<kit::FlowPanel>(kTight, 4.0); }

void ShowPillLine(const controls::Panel& line, const hstring& words, const kit::Pill& pill, const hstring& after) {
  // the same again would drop a selection
  const hstring shown = words + L"\n" + pill.text + L"\n" + after;
  if (line.Tag() && winrt::unbox_value_or<hstring>(line.Tag(), L"") == shown) return;
  line.Tag(winrt::box_value(shown));
  const auto parts = line.Children();
  parts.Clear();
  const auto add = [&parts](const hstring& text) {
    if (text.empty()) return;
    const controls::TextBlock block = kit::MakeText(L"KitDetailTextStyle", text);
    block.VerticalAlignment(xaml::VerticalAlignment::Center);
    parts.Append(block);
  };
  add(words);
  if (!pill.text.empty()) parts.Append(kit::MakePill(pill));
  add(after);
}

kit::Item PillLineItem(std::string key, const hstring& words, const kit::Pill& pill, const hstring& after) {
  return {.key = std::move(key),
          .part = kit::Custom{.make = [] { return MakePillLine().as<kit::FrameworkElement>(); },
                              .update = [words, pill, after](const kit::FrameworkElement& element) {
                                ShowPillLine(element.as<controls::Panel>(), words, pill, after);
                              }}};
}

kit::Item NamesItem(std::string key, std::vector<LineName> names, std::function<void(const std::string& key)> open) {
  hstring shown;
  for (const LineName& name : names) {
    shown = shown + winrt::to_hstring(name.key) + L"\n" + name.text + L"\n" + name.mark + (name.opens ? L"\n1\n" : L"\n0\n");
  }
  return {.key = std::move(key),
          .part = kit::Custom{
              .make = [] { return winrt::make<kit::FlowPanel>(0.0, 0.0).as<kit::FrameworkElement>(); },
              .update = [names = std::move(names), open = std::move(open), shown](const kit::FrameworkElement& element) {
                // made again only for other names: one of them may have the focus
                if (element.Tag() && winrt::unbox_value_or<hstring>(element.Tag(), L"") == shown) return;
                element.Tag(winrt::box_value(shown));
                const auto parts = element.as<controls::Panel>().Children();
                parts.Clear();
                for (size_t i = 0; i < names.size(); ++i) {
                  const LineName& name = names[i];
                  controls::StackPanel line;
                  line.Orientation(controls::Orientation::Horizontal);
                  line.Spacing(kit::kSpaceXs);
                  const controls::TextBlock text = kit::MakeText(L"KitDetailTextStyle", name.text);
                  text.VerticalAlignment(xaml::VerticalAlignment::Center);
                  line.Children().Append(text);
                  if (!name.mark.empty()) line.Children().Append(kit::MakePill({name.mark, kit::PillTone::Quiet}));
                  if (i + 1 < names.size()) {
                    const controls::TextBlock dot = kit::MakeText(L"KitDetailTextStyle", L"\x00B7");
                    dot.VerticalAlignment(xaml::VerticalAlignment::Center);
                    xaml::Automation::AutomationProperties::SetAccessibilityView(
                        dot, xaml::Automation::Peers::AccessibilityView::Raw);
                    line.Children().Append(dot);
                  }
                  if (!name.opens) {
                    line.Margin(xaml::ThicknessHelper::FromLengths(kit::kSpaceXs, kit::kSpaceS, kit::kSpaceXs, kit::kSpaceS));
                    parts.Append(line);
                    continue;
                  }
                  const controls::Button press =
                      kit::MakeButton({.run = [open, key = name.key] { open(key); }}, kit::Weight::Text);
                  press.Padding(xaml::ThicknessHelper::FromLengths(
                      kit::kSpaceXs - kit::kHairline, kit::kSpaceS - kit::kHairline, kit::kSpaceXs - kit::kHairline,
                      kit::kSpaceS - kit::kHairline));
                  press.Content(line);
                  xaml::Automation::AutomationProperties::SetName(press, FactsLine({name.text, name.mark}));
                  parts.Append(press);
                }
              }}};
}

kit::Row TiersRow(std::string key, int64_t offCount, std::function<void()> open) {
  return {.key = std::move(key),
          .title = Loc("model_tiers_page"),
          .supporting = CountOf("model_tiers_off_count", offCount),
          .end = kit::End::Go(),
          .press = std::move(open)};
}

}  // namespace urnw::sidecar::bot
