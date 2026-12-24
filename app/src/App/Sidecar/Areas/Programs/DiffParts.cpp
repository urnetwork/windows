// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/DiffParts.h"

#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Programs/ProgramRules.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;

namespace {

struct Drawn {
  const wchar_t* styleKey;
  hstring text;
  hstring spoken;
};

Drawn DrawnOf(const DiffBlock& block, const hstring& added, const hstring& removed) {
  if (block.kind == urnet::SidecarDiffFold) {
    return {L"BotOutputTextStyle", SayCount("programs_diff_same", block.count, CountIn(block.count)), {}};
  }
  const hstring text = NameText(block.text);
  if (block.kind == urnet::SidecarDiffAdded) {
    return {L"BotDiffAddedStyle", text, FactsLine({added.empty() ? Loc("programs_diff_added") : added, text})};
  }
  if (block.kind == urnet::SidecarDiffRemoved) {
    return {L"BotDiffRemovedStyle", text, FactsLine({removed.empty() ? Loc("programs_diff_removed") : removed, text})};
  }
  return {L"KitCodeTextStyle", text, {}};
}

}  // namespace

kit::Item DiffItem(std::string key, const std::vector<urnet::SidecarDiffLine>& lines, const hstring& added,
                   const hstring& removed) {
  return {.key = std::move(key),
          .part = kit::Custom{
              .make =
                  [] {
                    LoadLook();
                    controls::Border card;
                    card.Style(kit::StyleOf(L"KitCodeStyle"));
                    card.Child(controls::StackPanel());
                    return card.as<kit::FrameworkElement>();
                  },
              .update =
                  [blocks = DiffBlocksOf(lines, urnet::SidecarDiffAdded, urnet::SidecarDiffRemoved, urnet::SidecarDiffFold),
                   added, removed](const kit::FrameworkElement& element) {
                    const auto views = element.as<controls::Border>().Child().as<controls::StackPanel>().Children();
                    while (blocks.size() < views.Size()) views.RemoveAtEnd();
                    for (uint32_t i = 0; i < blocks.size(); ++i) {
                      const Drawn drawn = DrawnOf(blocks[i], added, removed);
                      if (i == views.Size()) views.Append(controls::TextBlock());
                      const auto text = views.GetAt(i).as<controls::TextBlock>();
                      text.Style(kit::StyleOf(drawn.styleKey));
                      SetWords(text, drawn.text);
                      xaml::Automation::AutomationProperties::SetName(text, drawn.spoken);
                    }
                  }}};
}

kit::Item CountsItem(std::string key, int64_t added, int64_t removed) {
  return {.key = std::move(key), .part = kit::Note{LeftToRight(L"+" + CountIn(added) + L" \x2212" + CountIn(removed))}};
}

kit::Item CodeItem(std::string key, const std::string& text) {
  return {.key = std::move(key), .part = kit::Words{NameText(text), kit::WordsUse::Code}};
}

}  // namespace urnw::sidecar::bot
