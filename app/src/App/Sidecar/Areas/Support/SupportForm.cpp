// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Support/SupportForm.h"

#include <winrt/Windows.Networking.Connectivity.h>

#include "PageContext.h"
#include "Sidecar/Areas/Support/SupportRules.h"
#include "Sidecar/Core/LeftToRight.h"
#include "Strings.h"

namespace urnw::sidecar::support {

namespace connectivity = winrt::Windows::Networking::Connectivity;
namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using pages::Loc;
using xaml::Visibility;

namespace {

constexpr double kEdge = 16;
constexpr double kTight = 8;
constexpr double kReadableWidth = 720;
constexpr double kLinesShare = 0.4;

}  // namespace

bool HasNoNetwork() { return !connectivity::NetworkInformation::GetInternetConnectionProfile(); }

SupportForm::SupportForm(Acts acts)
    : acts_(std::move(acts)),
      field_(Loc("support_write"), L"support-form-write",
             {.edited = [this](std::string draft) { acts_.draft(std::move(draft)); },
              .entered = [this] {
                if (send_.canSend()) acts_.send();
              }}),
      send_([this] { acts_.send(); }) {
  controls::StackPanel about;
  goesTo_.Show(Loc("support_form_goes_to"), false, false);
  attached_ = kit::MakeText(L"KitFactCodeTextStyle");
  about.Children().Append(goesTo_.root());
  about.Children().Append(attached_);
  controls::StackPanel lines;
  lines.Spacing(kTight);
  lines.Children().Append(failure_.root());
  lines.Children().Append(said_.root());
  lines.Children().Append(about);
  linesView_.HorizontalScrollMode(controls::ScrollMode::Disabled);
  linesView_.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Disabled);
  linesView_.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
  linesView_.IsTabStop(false);
  linesView_.Content(lines);

  controls::Grid line;
  line.ColumnSpacing(kTight);
  controls::ColumnDefinition end;
  end.Width(xaml::GridLengthHelper::Auto());
  line.ColumnDefinitions().Append(controls::ColumnDefinition());
  line.ColumnDefinitions().Append(end);
  controls::Grid::SetColumn(send_.root(), 1);
  line.Children().Append(field_.root());
  line.Children().Append(send_.root());

  controls::StackPanel parts;
  parts.Spacing(kTight);
  parts.MaxWidth(kReadableWidth);
  parts.Children().Append(linesView_);
  parts.Children().Append(line);
  root_.Padding(xaml::ThicknessHelper::FromLengths(kEdge, kTight, kEdge, kEdge));
  root_.Child(parts);
  root_.Visibility(Visibility::Collapsed);
}

void SupportForm::Fit(double pageHeight) { linesView_.MaxHeight(pageHeight * kLinesShare); }

void SupportForm::Hide() {
  root_.Visibility(Visibility::Collapsed);
  field_.SetText({});
}

void SupportForm::Show(const urnet::SidecarSupportFormSnapshot& snapshot) {
  // shown before its lines, or a screen reader isn't told of a new one
  root_.Visibility(Visibility::Visible);
  const char* key = FormWordsKey(snapshot.state_id, snapshot.error_id, snapshot.offline);
  const hstring words = *key ? Loc(key) : hstring{};
  const bool failed = !snapshot.error_id.empty();
  failure_.Show(failed ? words : hstring{});
  said_.Show(failed ? hstring{} : words);
  attached_.Text(hstring{LeftToRightText(winrt::to_hstring(snapshot.attached))});
  const bool sending = snapshot.state_id == urnet::SidecarSupportFormSending;
  field_.SetReadOnly(sending);
  send_.Show(snapshot.can_send, sending);
}

}  // namespace urnw::sidecar::support
