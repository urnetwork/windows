// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/FileCards.h"

#include <string_view>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Core/CodeLines.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;

namespace {

// what a card shows of a file
constexpr int kPreviewLines = 5;

// The first lines as they are, none of them wrapped: a look, and nothing to decide by or
// to copy.
kit::Item PreviewItem(std::string key, const std::string& preview) {
  const auto make = [] {
    controls::Border well;
    well.Style(kit::StyleOf(L"KitCodeStyle"));
    const controls::TextBlock lines = kit::MakeText(L"BotOutputTextStyle");
    lines.TextWrapping(xaml::TextWrapping::NoWrap);
    lines.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    lines.MaxLines(kPreviewLines);
    lines.IsTextSelectionEnabled(false);
    well.Child(lines);
    return well.as<kit::FrameworkElement>();
  };
  const auto update = [words = hstring{TabsAsSpaces(std::wstring_view(NameText(preview)))}](const kit::FrameworkElement& element) {
    SetWords(element.as<controls::Border>().Child().as<controls::TextBlock>(), words);
  };
  return {.key = std::move(key), .part = kit::Custom{.make = make, .update = update}};
}

}  // namespace

// "Changed 14:02 by build-helper", with what is known of it.
hstring ChangedWords(const std::string& writer, int64_t atMillis) {
  if (atMillis <= 0) return NameText(writer);
  const std::wstring time = InSentence(DateTimeText(atMillis));
  return writer.empty() ? Say("bot_file_changed", time) : Say("bot_file_changed_by", time, InSentence(writer));
}

void AddFileCard(std::vector<kit::Item>& items, const urnet::FileEditorCard& card, bool enabled,
                 std::function<void(const std::string& draftId)> open) {
  const std::vector<std::string>& drafts = ValuesOf(card.draft_ids);
  const hstring size = card.byte_count <= 0 ? hstring{} : SizeText(card.byte_count);
  const hstring readOnly =
      card.read_only.empty() ? hstring{} : FactsLine({Loc("bot_file_cant_edit"), NameText(card.read_only)});
  const auto opens = [open](std::string draft) { return [open, draft = std::move(draft)] { open(draft); }; };
  kit::Group group;
  group.rows.push_back(
      {.key = card.key,
       .title = NameText(card.name),
       .whole = true,
       .supporting = Paragraphs(
           {FactsLine({PathText(card.path), NameText(card.why)}),
            FactsLine({NameText(card.location), size, ChangedWords(card.writer, card.changed_at_millis)}), readOnly,
            drafts.empty() ? hstring{} : Loc("bot_file_draft")}),
       .end = kit::End::Go(),
       .enabled = enabled,
       .press = opens(drafts.size() == 1 ? drafts.front() : std::string())});
  for (size_t i = 0; drafts.size() > 1 && i < drafts.size(); ++i) {
    group.rows.push_back({.key = card.key + "\n" + drafts[i],
                          .title = Say("bot_file_draft_number", CountIn(static_cast<int64_t>(i + 1))),
                          .end = kit::End::Go(),
                          .enabled = enabled,
                          .press = opens(drafts[i])});
  }
  items.push_back({.key = "card-" + card.key, .part = std::move(group)});
  if (!card.preview.empty()) items.push_back(PreviewItem("preview-" + card.key, card.preview));
}

std::vector<kit::Item> NamedFileItems(const NamedFiles& files, std::function<void(const std::string& path)> open) {
  std::vector<kit::Item> items;
  kit::Group links;
  for (const urnet::FileEditorNamed& file : files) {
    const auto opens = [open, path = file.path] { open(path); };
    if (file.card) {
      AddFileCard(items, *file.card, true, [opens](const std::string&) { opens(); });
    } else {
      links.rows.push_back({.key = file.path, .title = PathText(file.path), .end = kit::End::Go(), .press = opens});
    }
  }
  if (!links.rows.empty()) items.push_back({.key = "links", .part = std::move(links)});
  return items;
}

}  // namespace urnw::sidecar::bot
