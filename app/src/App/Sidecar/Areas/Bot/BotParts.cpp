// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/BotParts.h"

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Windows.Foundation.h>

#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using controls::TextBlock;

namespace {

constexpr double kLineSpace = kit::kSpaceXs;

}  // namespace

void LoadLook() {
  static bool loaded = false;
  if (loaded) return;
  loaded = true;
  // its styles stand on the kit's
  kit::Load();
  xaml::ResourceDictionary look;
  look.Source(winrt::Windows::Foundation::Uri(L"ms-appx:///Sidecar/Areas/Bot/Bot.xaml"));
  xaml::Application::Current().Resources().MergedDictionaries().Append(look);
}

void SetShown(const xaml::UIElement& element, bool shown) {
  element.Visibility(shown ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
}

void SetWords(const TextBlock& block, const hstring& text) {
  kit::SetText(block, text);
  SetShown(block, !text.empty());
}

void GrowingText::Show(const wchar_t* styleKey, const std::string& key, const ListText& text) {
  if (styleKey_ != styleKey) {
    Clear();
    styleKey_ = styleKey;
  }
  const GrowingBlocks::Step step = blocks_.Next(key, text);
  const auto lines = lines_.Children();
  if (step.anew) lines.Clear();
  for (size_t i = 0; i < step.blocks.size(); ++i) {
    const hstring words = winrt::to_hstring(step.blocks[i]);
    if (i == 0 && 0 < lines.Size()) {
      if (words.empty()) continue;
      const auto last = lines.GetAt(lines.Size() - 1).as<TextBlock>();
      last.Text(last.Text() + words);
    } else {
      lines.Append(kit::MakeText(styleKey, words));
    }
  }
}

void GrowingText::Clear() {
  lines_.Children().Clear();
  blocks_ = {};
}

QuietLines::QuietLines() { lines_.Spacing(kLineSpace); }

void QuietLines::Show(const std::vector<QuietLine>& lines) {
  const auto views = lines_.Children();
  while (lines.size() < views.Size()) {
    views.RemoveAtEnd();
    codes_.pop_back();
  }
  for (uint32_t i = 0; i < lines.size(); ++i) {
    const QuietLine& line = lines[i];
    if (i == views.Size()) {
      views.Append(TextBlock());
      codes_.push_back(nullptr);
    }
    if ((codes_[i] != nullptr) != line.code) {
      codes_[i] = line.code ? kit::CodeText::Make(L"BotOutputTextStyle") : nullptr;
      views.SetAt(i, line.code ? kit::FrameworkElement(codes_[i]->root()) : kit::FrameworkElement(TextBlock()));
    }
    if (codes_[i]) {
      codes_[i]->Show(line.text);
      SetShown(codes_[i]->root(), !line.text.empty());
      continue;
    }
    const auto view = views.GetAt(i).as<TextBlock>();
    if (shown_.size() <= i || shown_[i].tone != line.tone || shown_[i].code != line.code) {
      view.Style(kit::StyleOf(ToneStyleKey(line.tone)));
      view.TextWrapping(xaml::TextWrapping::Wrap);
    }
    view.IsTextSelectionEnabled(line.selects);
    SetWords(view, line.text);
  }
  shown_ = lines;
}

hstring QuietLines::Name() const {
  std::vector<hstring> texts;
  for (const QuietLine& line : shown_) texts.push_back(line.text);
  return FactsLine(texts);
}

constexpr wchar_t kGlyphDown[] = L"\xE74B";

controls::Button MakeDownButton(const hstring& name) {
  LoadLook();
  controls::Button button;
  button.Style(kit::StyleOf(L"BotNewestButtonStyle"));
  button.Content(winrt::box_value(hstring{kGlyphDown}));
  button.VerticalAlignment(xaml::VerticalAlignment::Bottom);
  button.Margin(xaml::ThicknessHelper::FromUniformLength(kTight));
  xaml::Automation::AutomationProperties::SetName(button, name);
  controls::ToolTipService::SetToolTip(button, winrt::box_value(name));
  return button;
}

double RoomFor(double pixels) { return pixels / std::max(1.0, kit::TextScale()); }

double LinesHigh(int lines) {
  // Windows lets a body's text grow less than its setting says: 20 is 31 at 200%
  return lines * 20 * (1 + 0.6 * (std::max(1.0, kit::TextScale()) - 1));
}

bool TakesNoMessage(const std::optional<urnet::SidecarReadState>& read) {
  if (!read) return false;
  const std::string& state = read->state;
  return state == urnet::SidecarReadFailed || state == urnet::SidecarReadLocked ||
         state == urnet::SidecarReadUnavailable || state == urnet::SidecarReadNotAllowed;
}

bool OnlyKeptWork(const urnet::SidecarLeftOpenSnapshot& open) {
  const bool counted = open.read && (open.read->state == urnet::SidecarReadContent ||
                                     open.read->state == urnet::SidecarReadEmpty);
  return counted && open.open_count == 0 && open.kept_id == urnet::SidecarLeftOpenKeptWork;
}

hstring LeftOpenWords(const urnet::SidecarLeftOpenSnapshot& open, bool byName) {
  // a person may wipe the device on this, and a count of 0 doesn't cover its folders
  if (open.nothing_left) return Loc("bot_thr_zero");
  // whatever the read of the rest says
  hstring kept;
  if (open.kept_id == urnet::SidecarLeftOpenKeptWork) kept = Loc("kept_title");
  if (open.kept_id == urnet::SidecarLeftOpenKeptUnread) kept = Loc("bot_thr_kept_unread");
  const bool counted = open.read && (open.read->state == urnet::SidecarReadContent ||
                                     open.read->state == urnet::SidecarReadEmpty);
  if (!counted || open.open_count == 0) return kept;
  const hstring questions = CountOf("bot_thr_questions", open.question_count);
  const hstring work = CountOf("bot_thr_unmerged", open.work_count);
  const hstring problems = CountOf("bot_thr_problems", open.problem_count);
  if (byName && !(questions.empty() && work.empty() && problems.empty())) {
    return FactsLine({questions, work, problems, kept});
  }
  return FactsLine({CountOf("bot_thr_open", open.open_count), kept});
}

PageAct::PageAct(kit::Page& page) : page_(page) {
  page_.root().SizeChanged(Living([this](const auto&, const auto&) {
    const bool low = page_.root().ActualHeight() < kLowHeight;
    if (std::exchange(low_, low) != low) Place();
  }));
}

void PageAct::Show(kit::Action action) {
  action_ = std::move(action);
  Place();
}

void PageAct::Place() {
  const bool shows = !action_.label.empty();
  page_.SetAction(shows && low_ ? std::optional(action_) : std::nullopt);
  page_.SetFoot(shows && !low_ ? std::vector{action_} : std::vector<kit::Action>{});
}

}  // namespace urnw::sidecar::bot
