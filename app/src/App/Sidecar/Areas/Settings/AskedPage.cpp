// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/AskedPage.h"

#include <algorithm>
#include <utility>

#include <winrt/Microsoft.UI.Dispatching.h>

namespace urnw::sidecar::settings {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;

namespace {

// The rest of the warnings is in the page.
constexpr int kWarningLines = 3;
constexpr double kOverGap = kit::kSpaceS;

}  // namespace

std::shared_ptr<AskedPage> AskedPage::Make(SetFoot setFoot) {
  const std::shared_ptr<AskedPage> page(new AskedPage(std::move(setFoot)));
  page->column_->root().RegisterPropertyChangedCallback(
      controls::ScrollViewer::ScrollableHeightProperty(),
      [weak = page->weak_from_this()](const auto&, const auto&) {
        if (const auto self = weak.lock()) self->ShowOver();
      });
  // another window or larger text gives what is said another share of the page
  const auto fit = [weak = page->weak_from_this()](const auto&, const auto&) {
    if (const auto self = weak.lock()) self->Fit();
  };
  page->body_.root().SizeChanged(fit);
  page->over_.SizeChanged(fit);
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
  if (request_ != asked.request) {
    request_ = asked.request;
    place_.Reset();
  }
  items_ = std::move(items);
  saidItems_ = std::move(asked.said);
  endsBefore_ = std::move(asked.endsBefore);
  ShowItems();
  if (asked.request.empty()) {
    read_.Rest();
  } else {
    read_.Ask(asked.request);
  }
  foot_ = std::move(foot);
  DrawFoot();
  Fit();
}

void AskedPage::ShowItems() {
  std::vector<kit::Item> items = items_;
  if (place_.inText()) {
    // the last of what is asked, so what agrees waits until they were in view
    auto at = std::find_if(items.begin(), items.end(), [this](const kit::Item& item) {
      return !endsBefore_.empty() && item.key == endsBefore_;
    });
    for (kit::Item said : saidItems_) {
      said.key = "said-" + said.key;
      at = items.insert(at, std::move(said)) + 1;
    }
  }
  column_->Show(std::move(items));
  said_->Show(place_.inText() ? std::vector<kit::Item>() : saidItems_);
  ShowOver();
}

void AskedPage::Fit() {
  if (laidOut_ || saidItems_.empty()) return;
  laidOut_ = body_.root().LayoutUpdated(winrt::auto_revoke, [weak = weak_from_this()](const auto&, const auto&) {
    const auto self = weak.lock();
    if (!self) return;
    // what this holds can go with it: from here on `self` alone
    self->laidOut_.revoke();
    // not from within the layout, where nothing may be drawn
    self->body_.root().DispatcherQueue().TryEnqueue([later = self->weak_from_this()] {
      const auto page = later.lock();
      if (!page || page->saidItems_.empty()) return;
      const kit::FrameworkElement root = page->body_.root();
      const bool stands = page->over_.Visibility() == xaml::Visibility::Visible;
      if (!page->place_.Look(root.ActualWidth(), root.ActualHeight(), stands ? page->over_.ActualHeight() : 0)) return;
      page->ShowItems();
      page->Fit();
    });
  });
  body_.root().InvalidateMeasure();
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
