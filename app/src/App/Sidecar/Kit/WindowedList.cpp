// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Kit/WindowedList.h"

#include <algorithm>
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
// UI-KIT.md's measures, as Kit.cpp has them
constexpr double kTight = kSpaceS;
constexpr double kBlock = kSpaceL;
constexpr double kSection = kSpaceXl;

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
  explicit KitWindowRow(std::function<Row(size_t)> rowAt)
      : rowAt_(std::move(rowAt)), row_(MakeRowView(true)), card_(RootOf(row_)) {}
  FrameworkElement root() const override { return card_.root(); }
  void Show(const RowPlace& at) override {
    card_.Show(at);
    ShowRow(row_, rowAt_(at.index), at.onCard, static_cast<int>(at.index), static_cast<int>(at.count));
  }
  bool Focus() override { return card_.Focus(); }
  hstring Name() const override { return NameOf(row_); }

 private:
  const std::function<Row(size_t)> rowAt_;
  const std::shared_ptr<RowView> row_;
  CardRow card_;
};

}  // namespace

CardRow::CardRow(const FrameworkElement& row) {
  title_ = MakeText(L"KitSectionTextStyle");
  title_.Margin(xaml::ThicknessHelper::FromLengths(0, 0, 0, kTight));
  title_.Visibility(xaml::Visibility::Collapsed);
  card_.Style(StyleOf(L"KitCardStyle"));
  card_.Child(row);
  root_.MaxWidth(kReadableWidth);
  root_.Children().Append(title_);
  root_.Children().Append(card_);
}

void CardRow::Show(const RowPlace& at) {
  const bool first = at.onCard == Place::First || at.onCard == Place::Only;
  const bool last = at.onCard == Place::Last || at.onCard == Place::Only;
  const double top = first ? 1 : 0;
  const double bottom = last ? 1 : 0;
  card_.CornerRadius(xaml::CornerRadiusHelper::FromRadii(kRadiusCard * top, kRadiusCard * top, kRadiusCard * bottom, kRadiusCard * bottom));
  card_.BorderThickness(xaml::ThicknessHelper::FromLengths(1, top, 1, bottom));
  const bool titled = first && !at.title.empty();
  if (titled) SetText(title_, at.title);
  title_.Visibility(titled ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
  // the first card stands where the list begins
  const double gap = !first || at.index == 0 ? 0 : titled ? kSection : kBlock;
  root_.Margin(xaml::ThicknessHelper::FromLengths(0, gap, 0, 0));
}

bool CardRow::Focus() const {
  const auto first = xaml::Input::FocusManager::FindFirstFocusableElement(card_).try_as<controls::Control>();
  return first && first.Focus(xaml::FocusState::Programmatic);
}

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
  list_.Padding(xaml::ThicknessHelper::FromUniformLength(kSpaceL));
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
  controls::StackPanel over;
  over.Children().Append(headEdge_);
  list_.Header(over);
  list_.Footer(footEdge_);
  list_.ItemsSource(items_);
}

void WindowedList::ShowHead(std::vector<Item> items) {
  if (!head_) {
    if (items.empty()) return;
    head_ = Column::MakeHead();
    list_.Header().as<controls::StackPanel>().Children().InsertAt(0, head_->root());
  }
  head_->Show(std::move(items));
  SetHeadGap();
}

void WindowedList::SetHeadGap() {
  if (!head_) return;
  const auto& entries = rows_.entries();
  const bool titled = !entries.empty() && !entries.front().view.title.empty();
  // a head that has emptied leaves the first row at the page's own edge
  const double gap = head_->empty() ? 0 : titled ? kSection : kBlock;
  head_->root().Margin(xaml::ThicknessHelper::FromLengths(0, 0, 0, gap));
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
    // a higher window can show the end without any scrolling
    scroller_.SizeChanged([weak = weak_from_this()](const IInspectable&, const xaml::SizeChangedEventArgs&) {
      if (const auto self = weak.lock()) self->OnMoved(false);
    });
  }
  if (panel_) {
    if (atFoot_) panel_.VerticalAlignment(xaml::VerticalAlignment::Bottom);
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
  const Drawn& drawn = rows_.entries()[index].view;
  view->Show({index, rows_.entries().size(), drawn.onCard, drawn.title});
  // the same name again would be told as a change of it
  const hstring name = view->Name();
  if (xaml::Automation::AutomationProperties::GetName(container) != name) {
    xaml::Automation::AutomationProperties::SetName(container, name);
  }
}

std::shared_ptr<WindowRow> WindowedList::ViewOf(size_t index) const {
  // null while the row is out of view
  const auto container =
      list_.ContainerFromIndex(static_cast<int32_t>(index)).try_as<controls::Primitives::SelectorItem>();
  const auto host = container ? container.ContentTemplateRoot() : nullptr;
  const auto found = host ? views_.find(winrt::get_abi(host.as<controls::Grid>())) : views_.end();
  return found == views_.end() ? nullptr : found->second;
}

void WindowedList::StandAtFoot() {
  atFoot_ = true;
  if (panel_) panel_.VerticalAlignment(xaml::VerticalAlignment::Bottom);
}

void WindowedList::MarkInHead(const std::string& rowKey) {
  if (head_) head_->Mark(rowKey);
}

void WindowedList::RedrawRows() {
  for (size_t i = 0; i < rows_.entries().size(); ++i) DrawAgain(i);
}

void WindowedList::RedrawRow(const std::string& key) {
  // from the end: in a conversation the row that grows is there
  const auto& entries = rows_.entries();
  for (size_t i = entries.size(); 0 < i; --i) {
    if (entries[i - 1].key != key) continue;
    DrawAgain(i - 1);
    return;
  }
}

bool WindowedList::Focus(const std::string& key) {
  const auto& entries = rows_.entries();
  for (size_t i = 0; i < entries.size(); ++i) {
    if (entries[i].key != key) continue;
    const std::shared_ptr<WindowRow> view = ViewOf(i);
    return view && view->Focus();
  }
  return head_ && head_->Focus(key);
}

void WindowedList::DrawAgain(size_t index) {
  // null while the row is out of view: it is drawn when it comes in
  const auto container = list_.ContainerFromIndex(static_cast<int32_t>(index));
  if (container) DrawRow(container.try_as<controls::Primitives::SelectorItem>(), index);
}

void WindowedList::Show(const std::vector<RowId>& rows, Edge older, Edge newer) {
  rows_.Show(
      rows, [](const RowId& row) -> const std::string& { return row.key; },
      [](const RowId& row) { return Drawn{row.version}; },
      // the list draws it on its next layout, when rows_ has the row too
      [this](size_t at, const Drawn&) {
        items_.InsertAt(static_cast<uint32_t>(at), winrt::box_value(++itemCount_));
      },
      [this](size_t at) { items_.RemoveAt(static_cast<uint32_t>(at)); });
  const auto groupOf = [&rows](size_t index) -> const std::string& { return rows[index].group; };
  for (size_t i = 0; i < rows.size(); ++i) {
    Drawn& drawn = rows_.ViewAt(i);
    const Place onCard = PlaceOnCard(i, rows.size(), groupOf);
    // the row at the head of the list stands without a gap over it
    const bool changed = drawn.version != rows[i].version || drawn.onCard != onCard || drawn.title != rows[i].title ||
                         (i == 0) != (firstKey_ == rows[i].key);
    drawn = {rows[i].version, onCard, rows[i].title};
    if (changed) DrawAgain(i);
  }
  firstKey_ = rows.empty() ? std::string() : rows.front().key;
  SetHeadGap();
  const bool edgesChanged = !(older == older_) || !(newer == newer_);
  older_ = older;
  newer_ = newer;
  if (edgesChanged || !edgesDrawn_) DrawEdges();
}

void WindowedList::DrawEdges() {
  edgesDrawn_ = true;
  const bool newestLast = newestAt_ == NewestAt::End;
  headEdge_.Child(MakeEdge(newestLast ? older_ : newer_, newestLast ? callbacks_.loadOlder : callbacks_.loadNewer));
  footEdge_.Child(MakeEdge(newestLast ? newer_ : older_, newestLast ? callbacks_.loadNewer : callbacks_.loadOlder));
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
  // -1 where the head fills the view
  view.firstVisibleIndex = panel_.FirstVisibleIndex();
  view.lastVisibleIndex = panel_.LastVisibleIndex();
  view.rowCount = static_cast<int>(rows_.entries().size());
  view.firstKey = rows_.entries().front().key;
  view.lastKey = rows_.entries().back().key;
  LookInSight(view);
  // a screen's scale leaves parts of a pixel
  const bool atEnd = scroller_ && view.lastVisibleIndex == view.rowCount - 1 &&
                     scroller_.ExtentHeight() <= scroller_.VerticalOffset() + scroller_.ViewportHeight() + 1;
  if (std::exchange(atEnd_, atEnd) != atEnd && callbacks_.atEnd) callbacks_.atEnd(atEnd);
  if (0 <= view.firstVisibleIndex) {
    // an edge that failed waits for the person's Retry
    view.hasOlder = older_.hasMore && !older_.failed;
    view.hasNewer = newer_.hasMore && !newer_.failed;
    const ListAsk ask = edges_.OnViewport(view);
    if (ask.older && callbacks_.loadOlder) callbacks_.loadOlder();
    if (ask.newer && callbacks_.loadNewer) callbacks_.loadNewer();
  }
  if (!byPerson) return;
  view.hasNewer = newer_.hasMore;
  // a row may be taller than the view, and the person be reading its start
  const bool rowInView = view.firstVisibleIndex < 0 ? newestAt_ == NewestAt::Start && !view.hasNewer
                                                    : edges_.AtNewest(view);
  const bool atNewest = rowInView && DistanceToNewest() <= kAtNewest;
  if (atNewest && scroller_ && newestAt_ == NewestAt::Start) {
    headOffset_ = std::min(scroller_.VerticalOffset(), HeadHeight());
  }
  if (atNewest == atNewest_) return;
  atNewest_ = atNewest;
  if (callbacks_.atNewest) callbacks_.atNewest(atNewest);
}

void WindowedList::LookInSight(const ListViewport& view) {
  if (!callbacks_.inSight) return;
  std::vector<std::string> keys;
  const auto& entries = rows_.entries();
  for (int i = std::max(view.firstVisibleIndex, 0); i <= view.lastVisibleIndex && i < view.rowCount; ++i) {
    keys.push_back(entries[static_cast<size_t>(i)].key);
  }
  if (keys == inSight_) return;
  inSight_ = std::move(keys);
  callbacks_.inSight(inSight_);
}

double WindowedList::HeadHeight() const {
  return head_ ? head_->root().ActualHeight() + head_->root().Margin().Bottom : 0;
}

double WindowedList::DistanceToNewest() const {
  if (!scroller_) return 0;
  return newestAt_ == NewestAt::End ? scroller_.ScrollableHeight() - scroller_.VerticalOffset()
                                    : std::max(scroller_.VerticalOffset() - HeadHeight(), 0.0);
}

void WindowedList::Follow() {
  if (!scroller_ || newer_.hasMore || DistanceToNewest() < 1) return;
  // no animation: text that streams in would never catch up with it
  scroller_.ChangeView(nullptr, newestAt_ == NewestAt::End ? scroller_.ScrollableHeight() : headOffset_, nullptr, true);
}

void WindowedList::GoToNewest() {
  if (!atNewest_) {
    atNewest_ = true;
    if (callbacks_.atNewest) callbacks_.atNewest(true);
  }
  headOffset_ = 0;
  Follow();
}

void WindowedList::LayOut() {
  list_.UpdateLayout();
  OnMoved(false);
}

void WindowedList::GoTo(const std::string& key) {
  const auto& entries = rows_.entries();
  for (size_t i = 0; i < entries.size(); ++i) {
    if (entries[i].key != key) continue;
    // before the rows are laid out, or following the newest takes the view back
    if (atNewest_) {
      atNewest_ = false;
      if (callbacks_.atNewest) callbacks_.atNewest(false);
    }
    list_.ScrollIntoView(items_.GetAt(static_cast<uint32_t>(i)), controls::ScrollIntoViewAlignment::Leading);
    // a view that is there already doesn't move, and says nothing
    list_.UpdateLayout();
    OnMoved(true);
    return;
  }
}

}  // namespace urnw::sidecar::kit
