// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/ThreadList.h"

#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using winrt::Windows::Foundation::IInspectable;

namespace {

constexpr const wchar_t* kGlyphDown = L"\xE74B";
// where a window leaves less, the way back would stand over the head
constexpr double kNewestHeight = 48;

}  // namespace

ThreadList::ThreadList(const hstring& name, Asks asks, ThreadLinks links)
    : asks_(std::move(asks)), links_(std::move(links)) {
  LoadLook();
  links_.fold = [this](const std::string& key) { Fold(key); };
  links_.hasCall = [this](const std::string& callId) { return !RowOfCall(callId).empty(); };
  links_.call = [this](const std::string& callId) {
    if (const std::string key = RowOfCall(callId); !key.empty()) list_->GoTo(key);
  };
  list_ = kit::WindowedList::Make(
      NewestAt::End,
      {.makeRow =
           [this] {
             return std::make_shared<ThreadRowView>(links_, [this](ThreadRowView& view, const kit::RowPlace& at) {
               const ThreadRow& row = *rows_.rows()[at.index];
               ++drawnCount_;
               view.Set(row, rows_.TextOf(row.key), at.index == 0, open_.contains(row.key));
             });
           },
       .loadOlder = asks_.loadOlder,
       .loadNewer = asks_.loadNewer,
       .atNewest =
           [this](bool at) {
             atNewest_ = at;
             ShowNewest();
             if (asks_.atNewest) asks_.atNewest(at);
           }},
      name, Loc("something_went_wrong"));
  list_->StandAtFoot();

  newest_.Style(kit::StyleOf(L"BotNewestButtonStyle"));
  newest_.Content(winrt::box_value(hstring{kGlyphDown}));
  newest_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  newest_.VerticalAlignment(xaml::VerticalAlignment::Bottom);
  newest_.Margin(xaml::ThicknessHelper::FromUniformLength(kTight));
  const hstring words = Loc("bot_run_newest");
  xaml::Automation::AutomationProperties::SetName(newest_, words);
  controls::ToolTipService::SetToolTip(newest_, winrt::box_value(words));
  newest_.Click(Living([this](const IInspectable&, const xaml::RoutedEventArgs&) {
    list_->GoToNewest();
    if (asks_.goToNewest) asks_.goToNewest();
  }));
  root_.Children().Append(list_->root());
  root_.Children().Append(newest_);
  root_.SizeChanged(Living([this](const IInspectable&, const xaml::SizeChangedEventArgs&) { ShowNewest(); }));
  ShowNewest();
}

void ThreadList::Show(const std::optional<urnet::SidecarListWindow>& list,
                      const std::optional<urnet::SidecarThreadRowList>& rows,
                      const std::optional<urnet::SidecarTextEditList>& texts) {
  const ThreadRows<ThreadRow>::Change change = rows_.Apply(list, rows, texts);
  if (change.rows) {
    std::vector<kit::WindowedList::RowId> ids;
    ids.reserve(rows_.rows().size());
    for (const auto& row : rows_.rows()) {
      ids.push_back({.key = row->key, .version = reinterpret_cast<uintptr_t>(row.get())});
    }
    list_->Show(ids, {.hasMore = list->has_older || list->older == "loading", .failed = list->older == "failed"},
                {.hasMore = list->has_newer || list->newer == "loading", .failed = list->newer == "failed"});
  }
  for (const size_t index : change.grown) list_->RedrawRow(rows_.rows()[index]->key);
}

void ThreadList::Clear() {
  open_.clear();
  urnet::SidecarListWindow none;
  none.reset = true;
  Show(none, {}, {});
}

void ThreadList::Fold(const std::string& key) {
  if (!open_.insert(key).second) open_.erase(key);
  list_->RedrawRow(key);
}

std::string ThreadList::RowOfCall(const std::string& callId) const {
  if (callId.empty()) return {};
  for (const auto& row : rows_.rows()) {
    if (row->tool && row->tool->call_id == callId) return row->key;
  }
  return {};
}

void ThreadList::ShowNewest() { SetShown(newest_, !atNewest_ && kNewestHeight <= root_.ActualHeight()); }

}  // namespace urnw::sidecar::bot
