// Text that is read whole, on a card of its own: what a request says, or a part of a
// disclosure. It can be selected, and nothing in it is a link or a button.
//
//   items.push_back(TextCard("text", {winrt::to_hstring(detail.text)}));
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar {

inline kit::Item TextCard(std::string key, std::vector<kit::hstring> paragraphs) {
  namespace xaml = winrt::Microsoft::UI::Xaml;
  namespace controls = xaml::Controls;
  return {.key = std::move(key),
          .part = kit::Custom{
              .make =
                  [] {
                    controls::Border card;
                    card.Style(kit::StyleOf(L"KitCardStyle"));
                    card.Padding(xaml::ThicknessHelper::FromLengths(kit::kSpaceL, kit::kSpaceM, kit::kSpaceL, kit::kSpaceM));
                    controls::StackPanel lines;
                    lines.Spacing(kit::kSpaceS);
                    card.Child(lines);
                    return card.as<kit::FrameworkElement>();
                  },
              .update =
                  [paragraphs = std::move(paragraphs)](const kit::FrameworkElement& element) {
                    const auto lines = element.as<controls::Border>().Child().as<controls::StackPanel>().Children();
                    while (paragraphs.size() < lines.Size()) lines.RemoveAtEnd();
                    for (uint32_t i = 0; i < paragraphs.size(); ++i) {
                      if (i == lines.Size()) {
                        const controls::TextBlock made = kit::MakeText(L"KitBodyTextStyle");
                        made.IsTextSelectionEnabled(true);
                        lines.Append(made);
                      }
                      // the same words again would drop a selection
                      const auto line = lines.GetAt(i).as<controls::TextBlock>();
                      if (line.Text() != paragraphs[i]) line.Text(paragraphs[i]);
                    }
                  }}};
}

}  // namespace urnw::sidecar
