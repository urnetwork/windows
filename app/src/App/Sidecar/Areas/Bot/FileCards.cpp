// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/FileCards.h"

#include <string_view>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>
#include <winrt/Windows.UI.Text.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Core/CodeLines.h"
#include "Sidecar/Core/MarkedText.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;

namespace {

// what a card shows of a file
constexpr int kPreviewLines = 5;

constexpr uint16_t kMarkedWeight = 700;

// What the whole of `content` does when it is pressed.
controls::Button PressOver(const kit::FrameworkElement& content, std::function<void()> press) {
  controls::Button button;
  button.Style(kit::StyleOf(L"KitRowButtonStyle"));
  button.Content(content);
  button.Click([press = std::move(press)](const auto&, const auto&) { press(); });
  return button;
}

// The first lines as they are, none of them wrapped: a look, and nothing to decide by or
// to copy. `press` opens the file, where there is one.
kit::Item PreviewItem(std::string key, const hstring& name, const std::string& preview, std::function<void()> press) {
  const auto make = [name, press] {
    controls::Border well;
    well.Style(kit::StyleOf(L"KitCodeStyle"));
    const controls::TextBlock lines = kit::MakeText(L"BotOutputTextStyle");
    lines.TextWrapping(xaml::TextWrapping::NoWrap);
    lines.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
    lines.MaxLines(kPreviewLines);
    lines.IsTextSelectionEnabled(false);
    well.Child(lines);
    if (!press) return well.as<kit::FrameworkElement>();
    const controls::Button button = PressOver(well, press);
    xaml::Automation::AutomationProperties::SetName(button, FactsLine({Loc("widget_open"), name}));
    return button.as<kit::FrameworkElement>();
  };
  const auto update = [words = hstring{TabsAsSpaces(std::wstring_view(NameText(preview)))}](const kit::FrameworkElement& element) {
    const auto button = element.try_as<controls::Button>();
    const auto well = button ? button.Content().as<controls::Border>() : element.as<controls::Border>();
    SetWords(well.Child().as<controls::TextBlock>(), words);
  };
  return {.key = std::move(key), .part = kit::Custom{.make = make, .update = update}};
}

bool IsByMail(const urnet::FileEditorCard& card) {
  return card.why_kind_id == urnet::FileEditorWhyMail || card.why_kind_id == urnet::FileEditorWhyMailYou;
}

// "Dana wrote “the hotel by the river” on Dec 14", with what was searched for in bold. A
// press opens the mail, and never the file.
kit::Item MailLineItem(const urnet::FileEditorCard& card, const FileCardActs& acts) {
  const std::wstring words = InSentence(card.why_words);
  const std::wstring date = InSentence(DayText(card.why_millis));
  const hstring line = card.why_kind_id == urnet::FileEditorWhyMailYou
                           ? Say("bot_file_why_mail_you", words, date)
                           : Say("bot_file_why_mail", InSentence(card.why_from), words, date);
  std::function<void()> press;
  if (acts.openMail && !card.why_message_id.empty()) {
    press = [open = acts.openMail, id = card.why_message_id] { open(id); };
  }
  const auto make = [press] {
    const controls::TextBlock text = kit::MakeText(L"KitDetailStrongTextStyle");
    text.TextWrapping(xaml::TextWrapping::Wrap);
    return press ? PressOver(text, press).as<kit::FrameworkElement>() : text.as<kit::FrameworkElement>();
  };
  const auto update = [line, runs = MarkedRuns(line, winrt::to_hstring(card.why_words), ValuesOf(card.why_marks))](
                          const kit::FrameworkElement& element) {
    const auto button = element.try_as<controls::Button>();
    const auto text = button ? button.Content().as<controls::TextBlock>() : element.as<controls::TextBlock>();
    text.Inlines().Clear();
    for (const MarkedRun& each : runs) {
      xaml::Documents::Run run;
      run.Text(each.text);
      if (each.marked) run.FontWeight({kMarkedWeight});
      text.Inlines().Append(run);
    }
    if (button) xaml::Automation::AutomationProperties::SetName(button, line);
  };
  // another line with a mail of its own is another element
  return {.key = "mail-" + card.why_message_id + "-" + card.key, .part = kit::Custom{.make = make, .update = update}};
}

}  // namespace

hstring ChangedWords(const FileChange& change) {
  const bool you = change.byId == urnet::FileEditorByYou;
  const std::wstring writer = change.writer.empty() ? std::wstring{} : InSentence(change.writer);
  // a device is said with who used it
  const bool named = you || !writer.empty();
  const std::wstring device = named && !change.device.empty() ? InSentence(change.device) : std::wstring{};
  if (change.now) {
    if (you) return device.empty() ? Loc("bot_file_changed_now_you") : Say("bot_file_changed_now_you_on", device);
    if (!device.empty()) return Say("bot_file_changed_now_by_on", writer, device);
    return writer.empty() ? Loc("bot_file_changed_now") : Say("bot_file_changed_now_by", writer);
  }
  if (change.atMillis <= 0) return NameText(change.writer);
  const std::wstring time = InSentence(AgoText(change.atMillis));
  if (you) return device.empty() ? Say("bot_file_changed_you", time) : Say("bot_file_changed_you_on", time, device);
  if (!device.empty()) return Say("bot_file_changed_by_on", time, writer, device);
  return writer.empty() ? Say("bot_file_changed", time) : Say("bot_file_changed_by", time, writer);
}

void AddFileCard(std::vector<kit::Item>& items, const urnet::FileEditorCard& card, const FileCardActs& acts) {
  const std::vector<std::string>& drafts = ValuesOf(card.draft_ids);
  const hstring size = card.byte_count <= 0 ? hstring{} : SizeText(card.byte_count);
  const hstring readOnly =
      card.read_only.empty() ? hstring{} : FactsLine({Loc("bot_file_cant_edit"), NameText(card.read_only)});
  // the person's own editor has it open
  const hstring openIn = card.open_in.empty()
                             ? hstring{}
                             : Say("bot_file_open_in", InSentence(NameText(card.open_in)), InSentence(NameText(card.open_on)));
  const auto opens = [&acts](std::string draft) {
    return [open = acts.open, draft = std::move(draft)] { open(draft); };
  };
  const bool byMail = IsByMail(card);
  const FileChange change{card.changed_by_id, card.writer, card.writer_device, card.changed_at_millis, card.changed_now};
  kit::Group group;
  group.rows.push_back(
      {.key = card.key,
       .title = NameText(card.name),
       .whole = true,
       .supporting = RowLines(
           {FactsLine({PathText(card.path), byMail ? hstring{} : NameText(card.why)}),
            FactsLine({NameText(card.location), size, ChangedWords(change)}), readOnly,
            drafts.empty() ? hstring{} : Loc("bot_file_draft"), openIn}),
       .end = acts.toggle ? kit::End{} : kit::End::Go(),
       .enabled = acts.enabled,
       .press = acts.toggle ? acts.toggle : opens(drafts.size() == 1 ? drafts.front() : std::string())});
  for (size_t i = 0; drafts.size() > 1 && i < drafts.size(); ++i) {
    group.rows.push_back({.key = card.key + "\n" + drafts[i],
                          .title = Say("bot_file_draft_number", CountIn(static_cast<int64_t>(i + 1))),
                          .end = kit::End::Go(),
                          .enabled = acts.enabled,
                          .press = opens(drafts[i])});
  }
  items.push_back({.key = "card-" + card.key, .part = std::move(group)});
  if (byMail) items.push_back(MailLineItem(card, acts));
  if (card.preview.empty() || (acts.toggle && !acts.shown)) return;
  items.push_back(PreviewItem("preview-" + card.key, NameText(card.name), card.preview,
                              acts.toggle ? std::function<void()>(opens("")) : std::function<void()>()));
}

std::vector<kit::Item> NamedFileItems(const NamedFiles& files, std::function<void(const std::string& path)> open) {
  std::vector<kit::Item> items;
  kit::Group links;
  for (const urnet::FileEditorNamed& file : files) {
    const auto opens = [open, path = file.path] { open(path); };
    if (file.card) {
      AddFileCard(items, *file.card, {.open = [opens](const std::string&) { opens(); }});
    } else {
      links.rows.push_back({.key = file.path, .title = PathText(file.path), .end = kit::End::Go(), .press = opens});
    }
  }
  if (!links.rows.empty()) items.push_back({.key = "links", .part = std::move(links)});
  return items;
}

}  // namespace urnw::sidecar::bot
