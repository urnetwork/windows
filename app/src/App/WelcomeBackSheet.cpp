// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "WelcomeBackSheet.h"

#include <string_view>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Automation.h>

#include "DialogDismiss.h"
#include "Localization.h"
#include "Log.h"
#include "ReengagePresentation.h"
#include "SheetFit.h"  // sheetfit: sheets clamp to the window at open time
#include "Theme.h"
#include "UrColors.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Media;

// Captures as in ManageDevicesSheet.cpp: control handlers capture the sheet
// weakly; the window holds its shared_ptr while the dialog shows.

namespace urnw {
namespace {

namespace automation = winrt::Microsoft::UI::Xaml::Automation;

// A UI string from the shared localization store, by key id (Localization.h).
hstring Loc(std::string_view key) { return hstring{Localized(key)}; }

TextBlock MakeLine(hstring const& text, double fontSize, Brush const& brush) {
  TextBlock line;
  line.Text(text);
  line.FontSize(fontSize);
  if (brush) line.Foreground(brush);
  line.TextWrapping(TextWrapping::Wrap);
  return line;
}

}  // namespace

std::shared_ptr<WelcomeBackSheet> WelcomeBackSheet::Create(XamlRoot const& root,
                                                           std::shared_ptr<ReengageInApp> reengage,
                                                           urnet::ReengageWelcomeBack const& welcomeBack) {
  auto sheet = std::shared_ptr<WelcomeBackSheet>(new WelcomeBackSheet(std::move(reengage)));
  sheet->Build(root, welcomeBack);
  return sheet;
}

void WelcomeBackSheet::Build(XamlRoot const& root, urnet::ReengageWelcomeBack const& welcomeBack) {
  dialog_ = ContentDialog();
  dialog_.XamlRoot(root);
  dialog_.Title(winrt::box_value(Loc("reengage_welcome_back_title")));
  // Connect is the sheet's one step; Not now leaves everything as it is
  dialog_.PrimaryButtonText(Loc("connect"));
  dialog_.DefaultButton(ContentDialogButton::Primary);
  dialog_.CloseButtonText(Loc("not_now"));
  dialog_.Background(colors::SheetBrush());
  theme::Track(dialog_);
  dismiss::CloseOnDismiss(dialog_);
  automation::AutomationProperties::SetAutomationId(dialog_, L"acceptance.reengage.welcome-back");
  dialog_.Opened([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->OnOpened();
  });

  StackPanel content;
  content.Spacing(12);
  content.MinWidth(sheetfit::Width(root, 400));
  content.MaxWidth(480);

  // What changed since the last connection that applies here, in the sdk's
  // order, under the heading the re-engagement email uses for them; with none,
  // that the connection is ready.
  const std::vector<const char*> paragraphs =
      reengage::HighlightParagraphs(welcomeBack.highlights.value_or(std::vector<std::string>{}));
  if (paragraphs.empty()) {
    content.Children().Append(MakeLine(Loc("reengage_welcome_back_ready"), 14, colors::TextBrush()));
  } else {
    TextBlock heading = MakeLine(Loc("email_re_r1_subject"), 16, colors::TextBrush());
    heading.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    content.Children().Append(heading);
    for (const char* paragraph : paragraphs) {
      content.Children().Append(MakeLine(Loc(paragraph), 14, colors::MutedBrush()));
    }
  }

  // "Why did you stop?": optional, one tap, the sdk's answers in its order
  StackPanel question;
  question.Spacing(6);
  question.Margin(ThicknessHelper::FromLengths(0, 8, 0, 0));
  TextBlock questionTitle = MakeLine(Loc("reengage_welcome_back_reasons_title"), 14, colors::TextBrush());
  questionTitle.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
  question.Children().Append(questionTitle);
  question.Children().Append(
      MakeLine(Loc("reengage_welcome_back_reasons_hint"), 12, colors::MutedBrush()));
  answers_ = StackPanel();
  answers_.Spacing(6);
  for (const std::string& reason : ReengageReasons()) {
    const char* label = reengage::ReasonButtonFor(reason);
    if (!label) continue;
    Button answer;
    answer.Content(winrt::box_value(Loc(label)));
    answer.HorizontalAlignment(HorizontalAlignment::Stretch);
    answer.HorizontalContentAlignment(HorizontalAlignment::Left);
    answer.Click([weak = weak_from_this(), reason](auto const&, auto const&) {
      if (auto self = weak.lock()) self->Answer(reason);
    });
    answers_.Children().Append(answer);
  }
  question.Children().Append(answers_);
  thanks_ = MakeLine(Loc("reengage_welcome_back_thanks"), 14, colors::TextBrush());
  thanks_.Visibility(Visibility::Collapsed);
  question.Children().Append(thanks_);
  // no answer the app has words for: no question either
  if (answers_.Children().Size() == 0) question.Visibility(Visibility::Collapsed);
  content.Children().Append(question);

  ScrollViewer scroll;
  scroll.MaxHeight(sheetfit::Height(root, 560));
  scroll.Content(content);
  dialog_.Content(scroll);
}

void WelcomeBackSheet::OnOpened() {
  if (shown_) return;
  shown_ = true;
  if (reengage_) reengage_->WelcomeBackShown();
  LogInfo("reengage: the welcome back showed");
}

void WelcomeBackSheet::Answer(std::string const& reason) {
  if (answered_) return;
  answered_ = true;
  const bool sent = reengage_ && reengage_->SubmitStopReason(reason);
  LogInfo("reengage: welcome back answer '{}' {}", reason,
          sent ? "was sent" : "was not taken by the sdk");
  answers_.Visibility(Visibility::Collapsed);
  thanks_.Visibility(Visibility::Visible);
  // Something else: the sheet closes for the feedback page, where the rest
  // can be said (MainWindow::ShowWelcomeBackSheet opens it)
  if (reengage::ReasonOpensFeedback(reason)) {
    openFeedback_ = true;
    dialog_.Hide();
  }
}

WelcomeBackSheet::Outcome WelcomeBackSheet::Settle(ContentDialogResult result) {
  if (!shown_) return Outcome::None;
  if (result == ContentDialogResult::Primary) {
    if (reengage_) reengage_->WelcomeBackConnect();
    LogInfo("reengage: welcome back -> connect");
    return Outcome::Connect;
  }
  if (reengage_) reengage_->WelcomeBackDismissed();
  LogInfo("reengage: welcome back -> {}", openFeedback_ ? "the feedback page" : "closed");
  return openFeedback_ ? Outcome::Feedback : Outcome::Dismissed;
}

}  // namespace urnw
