// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/AskedPage.h"

#include <utility>

namespace urnw::sidecar::settings {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;

namespace {

// The rest of the warnings is in the page.
constexpr int kWarningLines = 3;
constexpr double kOverGap = 8;

}  // namespace

std::shared_ptr<AskedPage> AskedPage::Make(SetFoot setFoot) {
  const std::shared_ptr<AskedPage> page(new AskedPage(std::move(setFoot)));
  page->column_->root().RegisterPropertyChangedCallback(
      controls::ScrollViewer::ScrollableHeightProperty(),
      [weak = page->weak_from_this()](const auto&, const auto&) {
        if (const auto self = weak.lock()) self->ShowOver();
      });
  return page;
}

AskedPage::AskedPage(SetFoot setFoot)
    : setFoot_(std::move(setFoot)),
      read_(column_->root().as<controls::ScrollViewer>(), [this] { DrawFoot(); }),
      warning_(kit::MakeText(ToneStyleKey(kit::Tone::Caution))) {
  read_.EndsBefore([this]() -> kit::FrameworkElement {
    return endsBefore_.empty() ? nullptr : column_->At(endsBefore_);
  });
  warning_.TextWrapping(xaml::TextWrapping::Wrap);
  warning_.MaxLines(kWarningLines);
  warning_.TextTrimming(xaml::TextTrimming::CharacterEllipsis);
  over_.Spacing(kOverGap);
  over_.Children().Append(warning_);
  over_.Children().Append(said_->root());
}

void AskedPage::Show(std::vector<kit::Item> items, Asked asked, std::vector<kit::Action> foot) {
  kit::hstring words;
  for (const kit::hstring& warning : asked.warnings) words = words.empty() ? warning : words + L"\n" + warning;
  warning_.Text(words);
  column_->Show(std::move(items));
  said_->Show(std::move(asked.said));
  ShowOver();
  endsBefore_ = std::move(asked.endsBefore);
  if (asked.request.empty()) {
    read_.Rest();
  } else {
    read_.Ask(asked.request);
  }
  foot_ = std::move(foot);
  DrawFoot();
}

void AskedPage::ShowOver() {
  const bool goesOn = 0 < column_->root().as<controls::ScrollViewer>().ScrollableHeight();
  const bool warns = goesOn && !warning_.Text().empty();
  const bool says = !said_->empty();
  warning_.Visibility(warns ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
  said_->root().Visibility(says ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
  body_.SetFoot(warns || says ? kit::FrameworkElement(over_) : nullptr, true);
}

void AskedPage::DrawFoot() {
  std::vector<kit::Action> foot = foot_;
  read_.Hold(foot);
  setFoot_(std::move(foot));
}

}  // namespace urnw::sidecar::settings
