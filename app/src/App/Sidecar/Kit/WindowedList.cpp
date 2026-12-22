// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Kit/WindowedList.h"

#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

namespace urnw::sidecar::kit {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using winrt::Windows::Foundation::IInspectable;

namespace {

// Within this of the newest edge, the person is at it: less than a line.
constexpr double kAtNewest = 16;

template <class Resource>
Resource ResourceOf(const wchar_t* key) {
  const auto resources = xaml::Application::Current().Resources();
  const auto name = winrt::box_value(hstring{key});
  return resources.HasKey(name) ? resources.Lookup(name).try_as<Resource>() : nullptr;
}

controls::ScrollViewer FindScroller(const xaml::DependencyObject& from) {
  const int count = xaml::Media::VisualTreeHelper::GetChildrenCount(from);
  for (int i = 0; i < count; ++i) {
    const xaml::DependencyObject child = xaml::Media::VisualTreeHelper::GetChild(from, i);
    if (const auto scroller = child.try_as<controls::ScrollViewer>()) return scroller;
    if (const auto scroller = FindScroller(child)) return scroller;
  }
  return nullptr;
}

class KitWindowRow final : public WindowRow {
 public:
  explicit KitWindowRow(std::function<Row(size_t)> rowAt) : rowAt_(std::move(rowAt)), row_(MakeRowView()) {
    // each row draws its own part of the card
    card_.Style(StyleOf(L"KitCardStyle"));
    card_.MaxWidth(640);
    card_.Child(RootOf(row_));
  }
  FrameworkElement root() const override { return card_; }
  void Show(size_t index, size_t count) override {
    const int at = static_cast<int>(index);
    const int all = static_cast<int>(count);
    const Place place = PlaceOf(at, all);
    const double top = place == Place::First || place == Place::Only ? 1 : 0;
    const double bottom = place == Place::Last || place == Place::Only ? 1 : 0;
    card_.CornerRadius(xaml::CornerRadiusHelper::FromRadii(12 * top, 12 * top, 12 * bottom, 12 * bottom));
    card_.BorderThickness(xaml::ThicknessHelper::FromLengths(1, top, 1, bottom));
    ShowRow(row_, rowAt_(index), place, at, all);
  }

 private:
  const std::function<Row(size_t)> rowAt_;
  controls::Border card_;
  const std::shared_ptr<RowView> row_;
};

}  // namespace

std::function<std::shared_ptr<WindowRow>()> KitWindowRows(std::function<Row(size_t index)> rowAt) {
  return [rowAt = std::move(rowAt)] { return std::make_shared<KitWindowRow>(rowAt); };
}

std::shared_ptr<WindowedList> WindowedList::Make(NewestAt newestAt, Callbacks callbacks, const hstring& name,
                                                 const hstring& failedLine) {
  std::shared_ptr<WindowedList> list(new WindowedList(newestAt, std::move(callbacks), failedLine));
  list->Build(name);
  return list;
}

void WindowedList::Build(const hstring& name) {
  items_ = winrt::single_threaded_observable_vector<IInspectable>();
  list_ = controls::ListView();
  list_.SelectionMode(controls::ListViewSelectionMode::None);
  list_.IsItemClickEnabled(false);
  list_.Padding(xaml::ThicknessHelper::FromUniformLength(16));
  // Tab passes the list as one stop, and the arrows go from row to row
  list_.TabFocusNavigation(xaml::Input::KeyboardNavigationMode::Once);
  list_.XYFocusKeyboardNavigation(xaml::Input::XYFocusKeyboardNavigationMode::Enabled);
  list_.ItemTemplate(ResourceOf<xaml::DataTemplate>(L"KitWindowRowTemplate"));
  list_.ItemContainerStyle(StyleOf(L"KitWindowRowStyle"));
  list_.ItemsPanel(ResourceOf<controls::ItemsPanelTemplate>(
      newestAt_ == NewestAt::End ? L"KitNewestLastPanel" : L"KitNewestFirstPanel"));
  // rows that come in need no entrance: a refresh moves nothing
  list_.ItemContainerTransitions(xaml::Media::Animation::TransitionCollection());
  xaml::Automation::AutomationProperties::SetName(list_, name);
  list_.ContainerContentChanging(
      [weak = weak_from_this()](const controls::ListViewBase&,
                                const controls::ContainerContentChangingEventArgs& args) {
        if (const auto self = weak.lock()) self->OnContainer(args);
      });
  list_.Loaded([weak = weak_from_this()](const IInspectable&, const xaml::RoutedEventArgs&) {
    if (const auto self = weak.lock()) self->OnLoaded();
  });
  list_.ItemsSource(items_);
}

void WindowedList::OnLoaded() {
  if (scroller_) return;
  scroller_ = FindScroller(list_);
  panel_ = list_.ItemsPanelRoot().try_as<controls::ItemsStackPanel>();
  if (scroller_) {
    scroller_.ViewChanged(
        [weak = weak_from_this()](const IInspectable&, const controls::ScrollViewerViewChangedEventArgs&) {
          if (const auto self = weak.lock()) self->OnMoved(true);
        });
  }
  if (panel_) {
    panel_.SizeChanged([weak = weak_from_this()](const IInspectable&, const xaml::SizeChangedEventArgs&) {
      const auto self = weak.lock();
      if (!self) return;
      // a row grew, or rows came: the newest stays in view for a person at it
      if (self->atNewest_) self->Follow();
      self->OnMoved(false);
    });
  }
  Follow();
}

void WindowedList::OnContainer(const controls::ContainerContentChangingEventArgs& args) {
  args.Handled(true);
  if (args.InRecycleQueue()) return;
  DrawRow(args.ItemContainer(), static_cast<size_t>(args.ItemIndex()));
}

void WindowedList::DrawRow(const controls::Primitives::SelectorItem& container, size_t index) {
  if (!container || rows_.entries().size() <= index) return;
  const auto host = container.ContentTemplateRoot().try_as<controls::Grid>();
  if (!host) return;
  std::shared_ptr<WindowRow>& view = views_[winrt::get_abi(host)];
  if (!view) {
    view = callbacks_.makeRow();
    host.Children().Append(view->root());
  }
  view->Show(index, rows_.entries().size());
}

void WindowedList::DrawAgain(size_t index) {
  // null while the row is out of view: it is drawn when it comes in
  const auto container = list_.ContainerFromIndex(static_cast<int32_t>(index));
  if (container) DrawRow(container.try_as<controls::Primitives::SelectorItem>(), index);
}

void WindowedList::Show(const std::vector<RowId>& rows, Edge older, Edge newer) {
  const auto& entries = rows_.entries();
  const std::string firstBefore = entries.empty() ? std::string() : entries.front().key;
  const std::string lastBefore = entries.empty() ? std::string() : entries.back().key;
  rows_.Show(
      rows, [](const RowId& row) -> const std::string& { return row.key; },
      [](const RowId& row) { return row.version; },
      // the list draws it on its next layout, when rows_ has the row too
      [this](size_t at, uint64_t) {
        items_.InsertAt(static_cast<uint32_t>(at), winrt::box_value(++itemCount_));
      },
      [this](size_t at) { items_.RemoveAt(static_cast<uint32_t>(at)); });
  for (size_t i = 0; i < rows.size(); ++i) {
    uint64_t& version = rows_.ViewAt(i);
    const bool changed = version != rows[i].version;
    version = rows[i].version;
    // the rows at the ends wear the card's corners
    const bool wasEnd = rows[i].key == firstBefore || rows[i].key == lastBefore;
    const bool isEnd = i == 0 || i + 1 == rows.size();
    if (changed || wasEnd != isEnd) DrawAgain(i);
  }
  const bool edgesChanged = !(older == older_) || !(newer == newer_);
  older_ = older;
  newer_ = newer;
  if (edgesChanged || !edgesDrawn_) DrawEdges();
}

void WindowedList::DrawEdges() {
  edgesDrawn_ = true;
  const bool newestLast = newestAt_ == NewestAt::End;
  list_.Header(MakeEdge(newestLast ? older_ : newer_, newestLast ? callbacks_.loadOlder : callbacks_.loadNewer));
  list_.Footer(MakeEdge(newestLast ? newer_ : older_, newestLast ? callbacks_.loadNewer : callbacks_.loadOlder));
}

FrameworkElement WindowedList::MakeEdge(const Edge& edge, const std::function<void()>& load) const {
  if (!edge.hasMore && !edge.failed) return nullptr;
  // the outline stands from the moment there is more, so nothing moves when it is
  // asked for
  Read read;
  read.skeletonRowCount = 1;
  if (edge.failed) {
    read.view.body = ReadBody::Message;
    read.view.message = failedLine_;
    read.view.canRetry = true;
    read.retry = load;
    read.inCard = true;
  }
  return MakeReadPart(read);
}

void WindowedList::OnMoved(bool byPerson) {
  if (!panel_ || rows_.entries().empty()) return;
  ListViewport view;
  view.firstVisibleIndex = panel_.FirstVisibleIndex();
  view.lastVisibleIndex = panel_.LastVisibleIndex();
  if (view.firstVisibleIndex < 0) return;
  view.rowCount = static_cast<int>(rows_.entries().size());
  view.firstKey = rows_.entries().front().key;
  view.lastKey = rows_.entries().back().key;
  // an edge that failed waits for the person's Retry
  view.hasOlder = older_.hasMore && !older_.failed;
  view.hasNewer = newer_.hasMore && !newer_.failed;
  const ListAsk ask = edges_.OnViewport(view);
  if (ask.older && callbacks_.loadOlder) callbacks_.loadOlder();
  if (ask.newer && callbacks_.loadNewer) callbacks_.loadNewer();
  if (!byPerson) return;
  view.hasNewer = newer_.hasMore;
  // a row may be taller than the view, and the person be reading its start
  const bool atNewest = edges_.AtNewest(view) && DistanceToNewest() <= kAtNewest;
  if (atNewest == atNewest_) return;
  atNewest_ = atNewest;
  if (callbacks_.atNewest) callbacks_.atNewest(atNewest);
}

double WindowedList::DistanceToNewest() const {
  if (!scroller_) return 0;
  return newestAt_ == NewestAt::End ? scroller_.ScrollableHeight() - scroller_.VerticalOffset()
                                    : scroller_.VerticalOffset();
}

void WindowedList::Follow() {
  if (!scroller_ || newer_.hasMore || DistanceToNewest() < 1) return;
  // no animation: text that streams in would never catch up with it
  scroller_.ChangeView(nullptr, newestAt_ == NewestAt::End ? scroller_.ScrollableHeight() : 0.0, nullptr, true);
}

void WindowedList::GoToNewest() {
  if (!atNewest_) {
    atNewest_ = true;
    if (callbacks_.atNewest) callbacks_.atNewest(true);
  }
  Follow();
}

void WindowedList::GoTo(const std::string& key) {
  const auto& entries = rows_.entries();
  for (size_t i = 0; i < entries.size(); ++i) {
    if (entries[i].key != key) continue;
    list_.ScrollIntoView(items_.GetAt(static_cast<uint32_t>(i)), controls::ScrollIntoViewAlignment::Leading);
    return;
  }
}

}  // namespace urnw::sidecar::kit
