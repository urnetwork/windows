// Who can read what a model is given, in three tiers (DESIGN-COMPUTE.md §59): the pill
// that every model and provider has, and a company as its tier names it. A tier is the
// core's: where it says none there is no pill, and nothing here works one out.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar::bot {

// The pill of a SidecarModelTier* value, without words for any other.
kit::Pill TierPill(const std::string& tierId);
// What a catalog calls the privacy of a model, only where no pill says it.
kit::hstring LabelWithout(const std::string& tierId, const std::string& label);

// A company of a tier: alone, or by what it has of the person's. `kindId` is a
// SidecarModelTierCompany* value.
kit::hstring TierCompanyWords(const std::string& name, const std::string& kindId);

// Words with the pill of what they name after them, and what follows it. They wrap, and a
// pill is never broken.
winrt::Microsoft::UI::Xaml::Controls::Panel MakePillLine();
void ShowPillLine(const winrt::Microsoft::UI::Xaml::Controls::Panel& line, const kit::hstring& words,
                  const kit::Pill& pill, const kit::hstring& after = {});
kit::Item PillLineItem(std::string key, const kit::hstring& words, const kit::Pill& pill,
                       const kit::hstring& after = {});

// One name of a line of names that each open something. `mark` stands after it, as New.
struct LineName {
  std::string key;
  kit::hstring text;
  kit::hstring mark;
  bool opens = true;
};
kit::Item NamesItem(std::string key, std::vector<LineName> names, std::function<void(const std::string& key)> open);

// The row that leads to the tiers' page, with how many are off.
kit::Row TiersRow(std::string key, int64_t offCount, std::function<void()> open);

}  // namespace urnw::sidecar::bot
