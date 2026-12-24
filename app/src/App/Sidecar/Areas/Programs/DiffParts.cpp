// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/DiffParts.h"

#include <memory>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Programs/ProgramRules.h"
#include "Sidecar/Kit/CodeText.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;

namespace {

// What a diff's card shows, block by block. It lives as long as the card.
struct DiffViews : winrt::implements<DiffViews, winrt::Windows::Foundation::IInspectable> {
  struct Block {
    const wchar_t* styleKey;
    // null for the lines that are left out, which are a sentence
    std::shared_ptr<kit::CodeText> code;
    controls::TextBlock words{nullptr};
  };
  std::vector<Block> blocks;
};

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
                    card.Tag(winrt::make<DiffViews>());
                    return card.as<kit::FrameworkElement>();
                  },
              .update =
                  [blocks = DiffBlocksOf(lines, urnet::SidecarDiffAdded, urnet::SidecarDiffRemoved, urnet::SidecarDiffFold),
                   added, removed](const kit::FrameworkElement& element) {
                    const auto card = element.as<controls::Border>();
                    const auto children = card.Child().as<controls::StackPanel>().Children();
                    std::vector<DiffViews::Block>& shown = winrt::get_self<DiffViews>(card.Tag())->blocks;
                    for (size_t i = 0; i < blocks.size(); ++i) {
                      const Drawn drawn = DrawnOf(blocks[i], added, removed);
                      const bool folds = blocks[i].kind == urnet::SidecarDiffFold;
                      // a text keeps its style, so from the first block of another kind on they are made anew
                      if (i < shown.size() && (shown[i].styleKey != drawn.styleKey || !shown[i].code != folds)) {
                        shown.resize(i);
                        while (i < children.Size()) children.RemoveAtEnd();
                      }
                      if (i == shown.size()) {
                        DiffViews::Block made{.styleKey = drawn.styleKey};
                        if (folds) {
                          made.words = kit::MakeText(drawn.styleKey);
                          children.Append(made.words);
                        } else {
                          made.code = kit::CodeText::Make(drawn.styleKey);
                          children.Append(made.code->root());
                        }
                        shown.push_back(std::move(made));
                      }
                      if (folds) {
                        SetWords(shown[i].words, drawn.text);
                        continue;
                      }
                      shown[i].code->Show(drawn.text);
                      if (!drawn.spoken.empty()) {
                        xaml::Automation::AutomationProperties::SetName(shown[i].code->words(), drawn.spoken);
                      }
                    }
                    shown.resize(blocks.size());
                    while (blocks.size() < children.Size()) children.RemoveAtEnd();
                  }}};
}

kit::Item CountsItem(std::string key, int64_t added, int64_t removed) {
  return {.key = std::move(key), .part = kit::Note{LeftToRight(L"+" + CountIn(added) + L" \x2212" + CountIn(removed))}};
}

kit::Item CodeItem(std::string key, const std::string& text) {
  return {.key = std::move(key), .part = kit::Words{NameText(text), kit::WordsUse::Code}};
}

}  // namespace urnw::sidecar::bot
