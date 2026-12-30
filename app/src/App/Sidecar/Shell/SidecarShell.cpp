// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/SidecarShell.h"

#include <algorithm>

#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.System.h>

#include "Log.h"
#include "PageContext.h"
#include "Sidecar/Areas/Account/Names.h"
#include "Sidecar/Areas/Settings/SettingsToConfirm.h"
#include "Sidecar/Areas/Storage/Storage.h"
#include "Sidecar/Shell/LimitWords.h"
#include "Sidecar/Shell/Words.h"
#include "Strings.h"

namespace urnw::sidecar {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace automation = xaml::Automation;
using pages::Loc;
using winrt::hstring;
using winrt::Windows::Foundation::IInspectable;

namespace {

constexpr int kNoticeRow = 0;
constexpr int kUpdateRow = 1;
constexpr int kLimitRow = 2;
constexpr int kReadableRow = 3;
constexpr int kMigrationRow = 4;
constexpr int kUnlockRow = 5;
constexpr int kDestinationBarRow = 6;
constexpr int kContentRow = 7;

// a tab's icon, and the one that fills the empty side of a list
constexpr double kIconSize = 20;
constexpr double kEmptyIconSize = 48;
constexpr const wchar_t* kIconBoxHeight = L"NavigationViewItemOnLeftIconBoxHeight";

controls::RowDefinition RowOf(xaml::GridUnitType unit) {
  controls::RowDefinition row;
  row.Height(xaml::GridLengthHelper::FromValueAndType(1, unit));
  return row;
}

// "Not available right now": a route this app has no screen for.
class NoScreen final : public Screen {
 public:
  explicit NoScreen(const ScreenContext& context) : Screen(context, {}) {
    ShowsWithoutSidecar();
    kit::Read read;
    read.view.body = ReadBody::Message;
    read.view.message = Localized("sidecar_state_unavailable");
    Show({{.key = "none", .part = std::move(read)}});
  }
};

std::optional<Section> SectionOfItem(const IInspectable& item) {
  const auto element = item.try_as<xaml::FrameworkElement>();
  if (!element) return std::nullopt;
  return SectionOf(Narrow(winrt::unbox_value_or<hstring>(element.Tag(), L"")));
}

// Where the account's sign-in is kept readable, and what mends it.
hstring ReadableSignInWords(const urnet::SidecarDaemonReadableSignIn& signIn) {
  if (signIn.kind_id == urnet::SidecarDaemonReadableSignInApp) return Loc("readable_sign_in_app");
  const std::wstring browser =
      InSentence(signIn.browser.empty() ? Loc("readable_sign_in_browser") : NameText(signIn.browser));
  if (signIn.off) return Say("readable_sign_in_extension_off", browser);
  if (signIn.clean_version.empty()) return Say("readable_sign_in_extension", browser);
  return Say("readable_sign_in_extension_version", browser, InSentence(signIn.clean_version));
}

}  // namespace

std::shared_ptr<SidecarShell> SidecarShell::Open(SidecarHost& host, ShellFrame frame, Callbacks callbacks,
                                                 Areas areas, bool developer, const Sight& sight,
                                                 const std::string& tag) {
  kit::Load();
  std::shared_ptr<SidecarShell> shell(
      new SidecarShell(host, std::move(frame), std::move(callbacks), std::move(areas), developer, sight));
  shell->Build();
  // the survey's tab is the conversation's now (Q-UI-16)
  if (tag == "support") {
    shell->Follow(Section::Support, {});
  } else {
    shell->OpenDestination(tag.empty() ? "connect" : tag);
  }
  return shell;
}

SidecarShell::SidecarShell(SidecarHost& host, ShellFrame frame, Callbacks callbacks, Areas areas,
                           bool developer, const Sight& sight)
    : host_(host),
      frame_(std::move(frame)),
      callbacks_(std::move(callbacks)),
      areas_(std::move(areas)),
      developer_(developer),
      sight_(sight) {}

SidecarShell::~SidecarShell() = default;

// ---- the window --------------------------------------------------------------------

void SidecarShell::Build() {
  if (kit::LaidOutFromRight()) {
    // the shipped destinations and the notice stay as they ship, left to right
    frame_.nav.FlowDirection(xaml::FlowDirection::RightToLeft);
    frame_.destinations.FlowDirection(xaml::FlowDirection::LeftToRight);
    frame_.notice.FlowDirection(xaml::FlowDirection::LeftToRight);
  }
  // the screens listen to them
  MakePlans();
  BuildNavigation();
  BuildContent();
  BuildKeys();
  ScreenContext overAll = ContextFor({});
  overAll.open = [uncover = callbacks_.uncover, open = overAll.open](Route next) {
    uncover();
    open(std::move(next));
  };
  overAll.follow = [uncover = callbacks_.uncover, follow = overAll.follow](Section section,
                                                                           std::vector<Route> routes) {
    uncover();
    follow(section, std::move(routes));
  };
  planSheet_ = std::make_unique<compute::PlanSheet>(frame_.content, std::move(overAll));
  signOut_ = std::make_unique<SignOutAsk>(frame_.content, ContextFor({}));
  privateInput_ = std::make_unique<settings::PrivateInput>(frame_.content, ContextFor({}), [this] { OnSecret(); });
  privateInput_->OnHost();
  if (callbacks_.browsers) {
    browserAsk_ = std::make_unique<burner::BrowserAsk>(frame_.content, ContextFor({}), callbacks_.browsers);
  }
  plans_->OnHost();
  settingsWaiting_->OnHost();
  Fit();
  ShowLines();
}

void SidecarShell::BuildNavigation() {
  for (const auto& item : frame_.nav.MenuItems()) menuItems_.push_back(item);
  for (const auto& item : frame_.nav.FooterMenuItems()) footerItems_.push_back(item);
  expandedWidth_ = frame_.nav.ExpandedModeThresholdWidth();
  openPaneLength_ = frame_.nav.OpenPaneLength();
  selecting_ = true;
  frame_.nav.SelectedItem(nullptr);
  frame_.nav.MenuItems().Clear();
  frame_.nav.FooterMenuItems().Clear();
  // the control draws every icon at the height of its own box, which is 16
  frame_.nav.Resources().Insert(winrt::box_value(kIconBoxHeight), winrt::box_value(kIconSize));
  for (const Section section : kSections) {
    const SectionInfo info = InfoFor(section);
    controls::NavigationViewItem item;
    icons_[static_cast<size_t>(section)] = kit::SectionIcon::Make(section, kIconSize);
    item.Icon(icons_[static_cast<size_t>(section)]->root());
    item.Content(winrt::box_value(Loc(info.titleKey)));
    item.Tag(winrt::box_value(winrt::to_hstring(info.id)));
    automation::AutomationProperties::SetAutomationId(item, L"sidecar.tab." + winrt::to_hstring(info.id));
    frame_.nav.MenuItems().Append(item);
    items_[static_cast<size_t>(section)] = item;
  }
  selecting_ = false;

  // The keyboard, a screen reader and the mouse come by either event, or by both in
  // an order of the control's own: the pair is one press.
  selectionChanged_ = frame_.nav.SelectionChanged(
      [weak = weak_from_this()](const controls::NavigationView&,
                                const controls::NavigationViewSelectionChangedEventArgs& args) {
        const auto self = weak.lock();
        if (!self || self->selecting_) return;
        const std::optional<Section> section = SectionOfItem(args.SelectedItem());
        if (!section || *section == self->navigator_.section()) return;
        self->selected_ = section;
        self->frame_.nav.DispatcherQueue().TryEnqueue([weak] {
          if (const auto living = weak.lock()) living->selected_.reset();
        });
        self->Press(*section);
      });
  itemInvoked_ = frame_.nav.ItemInvoked(
      [weak = weak_from_this()](const controls::NavigationView&,
                                const controls::NavigationViewItemInvokedEventArgs& args) {
        const auto self = weak.lock();
        if (!self) return;
        const std::optional<Section> section = SectionOfItem(args.InvokedItemContainer());
        if (section && self->selected_ != section) self->Press(*section);
      });
}

void SidecarShell::BuildContent() {
  const auto rows = frame_.content.RowDefinitions();
  rows.Clear();
  for (int row = 0; row < kContentRow; ++row) rows.Append(RowOf(xaml::GridUnitType::Auto));
  rows.Append(RowOf(xaml::GridUnitType::Star));
  listColumn_ = controls::ColumnDefinition();
  listColumn_.Width(xaml::GridLengthHelper::FromPixels(0));
  controls::ColumnDefinition detailColumn;
  detailColumn.Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
  frame_.content.ColumnDefinitions().Append(listColumn_);
  frame_.content.ColumnDefinitions().Append(detailColumn);
  controls::Grid::SetColumnSpan(frame_.notice, 2);

  const auto place = [this](const xaml::FrameworkElement& element, int row, int column, int columnSpan) {
    controls::Grid::SetRow(element, row);
    controls::Grid::SetColumn(element, column);
    controls::Grid::SetColumnSpan(element, columnSpan);
    frame_.content.Children().Append(element);
  };
  controls::Grid::SetRow(frame_.destinations, kContentRow);
  controls::Grid::SetColumn(frame_.destinations, 1);

  updateLine_ = std::make_unique<TopLine>();
  updateLine_->SetAction(kit::Action{.label = Loc("update"), .run = [weak = weak_from_this()] {
                                       if (const auto self = weak.lock()) self->host_.Do("update_app");
                                     }});
  place(updateLine_->root(), kUpdateRow, 0, 2);
  limitLine_ = std::make_unique<TopLine>();
  place(limitLine_->root(), kLimitRow, 0, 2);
  readableLines_ = controls::StackPanel();
  place(readableLines_, kReadableRow, 0, 2);
  migrationBar_ = std::make_unique<MigrationBar>([weak = weak_from_this()](const std::string& screenId, bool ofOffer) {
    const auto self = weak.lock();
    if (!self) return;
    if (screenId == "storage") self->Follow(Section::Account, {{"ST3", ""}});
    // an offer is no move yet: its page looks for it, as from Storage
    if (screenId == "storage_move") {
      self->Follow(Section::Account, {{"ST3", ""}, {"ST7", ofOffer ? storage::kMoveForPro : ""}});
    }
  });
  place(migrationBar_->root(), kMigrationRow, 0, 2);
  unlockBar_ = std::make_unique<UnlockBar>([weak = weak_from_this()](settings::SecretPtr pass) {
    if (const auto self = weak.lock()) self->host_.Unlock(std::move(pass));
  });
  place(unlockBar_->root(), kUnlockRow, 0, 2);

  destinationBar_ = controls::Grid();
  destinationBar_.Style(kit::StyleOf(L"KitPageStyle"));
  destinationBar_.Visibility(xaml::Visibility::Collapsed);
  destinationBar_.Children().Append(kit::MakeBackButton([weak = weak_from_this()] {
    if (const auto self = weak.lock()) self->Back();
  }));
  place(destinationBar_, kDestinationBarRow, 1, 1);

  // it has no ground of its own, so a destination under it takes its presses
  screens_ = controls::Grid();
  screensListColumn_ = controls::ColumnDefinition();
  screensListColumn_.Width(xaml::GridLengthHelper::FromPixels(0));
  controls::ColumnDefinition pageColumn;
  pageColumn.Width(xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star));
  screens_.ColumnDefinitions().Append(screensListColumn_);
  screens_.ColumnDefinitions().Append(pageColumn);
  place(screens_, kDestinationBarRow, 0, 2);
  controls::Grid::SetRowSpan(screens_, 2);

  listLine_ = controls::Border();
  listLine_.Style(kit::StyleOf(L"KitPaneLineStyle"));
  listLine_.HorizontalAlignment(xaml::HorizontalAlignment::Right);
  listLine_.Visibility(xaml::Visibility::Collapsed);
  place(listLine_, kDestinationBarRow, 0, 1);
  controls::Grid::SetRowSpan(listLine_, 2);

  emptyPane_ = controls::Grid();
  emptyPane_.Style(kit::StyleOf(L"KitPageStyle"));
  emptyPane_.Visibility(xaml::Visibility::Collapsed);
  place(emptyPane_, kContentRow, 1, 1);

  toldBar_ = controls::InfoBar();
  toldBar_.Style(kit::StyleOf(L"UrSnackbarStyle"));
  toldBar_.VerticalAlignment(xaml::VerticalAlignment::Bottom);
  toldBar_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  toldBar_.Margin(xaml::ThicknessHelper::FromUniformLength(kit::kSpaceXl));
  toldBar_.MaxWidth(kit::kToldWidth);
  toldBar_.IsOpen(false);
  place(toldBar_, kContentRow, 0, 2);
  told_ = std::make_unique<urnw::kit::Snackbar>(toldBar_, frame_.nav.DispatcherQueue());

  sizeChanged_ = frame_.content.SizeChanged(
      [weak = weak_from_this()](const IInspectable&, const xaml::SizeChangedEventArgs& args) {
        const auto self = weak.lock();
        if (!self || args.NewSize().Width == args.PreviousSize().Width) return;
        const Panes before = self->navigator_.Current();
        self->navigator_.SetTwoPanes(HasTwoPanes(args.NewSize().Width, PaneSettingsFor(kit::TextScale())));
        if (!(self->navigator_.Current() == before)) self->Show();
      });
  // it comes on a thread of the system's: only the window's may hold the shell
  textScaleChanged_ = system_.TextScaleFactorChanged(
      [weak = weak_from_this(), queue = frame_.nav.DispatcherQueue()](const auto&, const IInspectable&) {
        queue.TryEnqueue([weak] {
          const auto self = weak.lock();
          if (!self || self->ended_) return;
          self->Fit();
          self->Show();
        });
      });
  paneOpenChanged_ = frame_.nav.RegisterPropertyChangedCallback(
      controls::NavigationView::IsPaneOpenProperty(),
      [weak = weak_from_this()](const xaml::DependencyObject&, const xaml::DependencyProperty&) {
        const auto self = weak.lock();
        if (self && !self->ended_) self->ShowTabs();
      });
}

void SidecarShell::Fit() {
  const double textScale = kit::TextScale();
  frame_.nav.ExpandedModeThresholdWidth(expandedWidth_ * ScaleOfSizes(textScale));
  // past this the open pane covers a small window
  constexpr double kMostPaneLength = 320;
  frame_.nav.OpenPaneLength(std::min(openPaneLength_ * ScaleOfSizes(textScale), kMostPaneLength));
  navigator_.SetTwoPanes(HasTwoPanes(frame_.content.ActualWidth(), PaneSettingsFor(textScale)));
  ShowTabs();
}

void SidecarShell::BuildKeys() {
  const auto add = [this](winrt::Windows::System::VirtualKey key, winrt::Windows::System::VirtualKeyModifiers with) {
    xaml::Input::KeyboardAccelerator accelerator;
    accelerator.Key(key);
    accelerator.Modifiers(with);
    accelerator.Invoked([weak = weak_from_this()](const xaml::Input::KeyboardAccelerator&,
                                                  const xaml::Input::KeyboardAcceleratorInvokedEventArgs& args) {
      const auto self = weak.lock();
      if (self && !self->ended_ && self->GoBack()) args.Handled(true);
    });
    frame_.content.KeyboardAccelerators().Append(accelerator);
  };
  add(winrt::Windows::System::VirtualKey::Left, winrt::Windows::System::VirtualKeyModifiers::Menu);
  add(winrt::Windows::System::VirtualKey::GoBack, winrt::Windows::System::VirtualKeyModifiers::None);
  frame_.content.KeyboardAcceleratorPlacementMode(xaml::Input::KeyboardAcceleratorPlacementMode::Hidden);
  // the mouse's back button
  pointerPressed_ = frame_.content.PointerPressed(
      [weak = weak_from_this()](const IInspectable&, const xaml::Input::PointerRoutedEventArgs& args) {
        const auto self = weak.lock();
        if (!self || !args.GetCurrentPoint(nullptr).Properties().IsXButton1Pressed()) return;
        args.Handled(true);
        self->GoBack();
      });
}

// One controller and one sheet for all the screens.
void SidecarShell::MakePlans() {
  Plans::Callbacks callbacks = callbacks_.plans;
  // the window shows one dialog at a time: the step waits until the sheet is gone
  callbacks.addSignIn = [weak = weak_from_this(), addSignIn = callbacks.addSignIn](std::function<void(bool)> ended) {
    const auto self = weak.lock();
    if (!self || self->ended_) return;
    self->planSheet_->Close([addSignIn, ended = std::move(ended)] { addSignIn(ended); });
  };
  callbacks.signInToAccount = [weak = weak_from_this(), signIn = callbacks.signInToAccount](
                                  const char* whyKey, std::function<void(std::optional<bool>)> ended) {
    const auto self = weak.lock();
    if (!self || self->ended_) return;
    self->planSheet_->Close([signIn, whyKey, ended = std::move(ended)] { signIn(whyKey, ended); });
  };
  plans_ = std::make_shared<Plans>(host_, std::move(callbacks));
  settingsWaiting_ = std::make_shared<settings::SettingsWaiting>(host_);
  name_->edit = callbacks_.editName;
  name_->changed = callbacks_.nameChanged;
  settingsListening_ = settingsWaiting_->Listen([this] {
    if (!ended_ && callbacks_.settingsGroups) callbacks_.settingsGroups();
  });
}

std::string SidecarShell::End() {
  if (ended_) return {};
  ended_ = true;
  *name_ = {};
  const Section section = navigator_.section();

  signOut_.reset();
  privateInput_.reset();
  browserAsk_.reset();
  planSheet_.reset();
  // the screens first, with their controllers
  inSight_ = {};
  places_ = {};
  // a question that one of them asked has nobody left who would act on its answer
  if (sheet_) sheet_.Hide();
  callbacks_.leaveOutOfCapture(false);

  frame_.nav.SelectionChanged(selectionChanged_);
  frame_.nav.ItemInvoked(itemInvoked_);
  frame_.content.SizeChanged(sizeChanged_);
  frame_.content.PointerPressed(pointerPressed_);
  system_.TextScaleFactorChanged(textScaleChanged_);
  frame_.nav.UnregisterPropertyChangedCallback(controls::NavigationView::IsPaneOpenProperty(), paneOpenChanged_);
  frame_.nav.ExpandedModeThresholdWidth(expandedWidth_);
  frame_.nav.OpenPaneLength(openPaneLength_);
  if (kit::LaidOutFromRight()) {
    for (const xaml::FrameworkElement& part :
         {frame_.nav.as<xaml::FrameworkElement>(), frame_.destinations, frame_.notice}) {
      part.ClearValue(xaml::FrameworkElement::FlowDirectionProperty());
    }
  }
  frame_.content.KeyboardAccelerators().Clear();
  screens_.Children().Clear();
  const auto children = frame_.content.Children();
  for (const xaml::UIElement& own :
       {updateLine_->root().as<xaml::UIElement>(), limitLine_->root().as<xaml::UIElement>(),
        readableLines_.as<xaml::UIElement>(),
        migrationBar_->root().as<xaml::UIElement>(),
        unlockBar_->root().as<xaml::UIElement>(), destinationBar_.as<xaml::UIElement>(),
        screens_.as<xaml::UIElement>(), listLine_.as<xaml::UIElement>(), emptyPane_.as<xaml::UIElement>(),
        toldBar_.as<xaml::UIElement>()}) {
    uint32_t index = 0;
    if (children.IndexOf(own, index)) children.RemoveAt(index);
  }
  const auto rows = frame_.content.RowDefinitions();
  rows.Clear();
  rows.Append(RowOf(xaml::GridUnitType::Auto));
  rows.Append(RowOf(xaml::GridUnitType::Star));
  frame_.content.ColumnDefinitions().Clear();
  controls::Grid::SetColumnSpan(frame_.notice, 1);
  controls::Grid::SetRow(frame_.destinations, 1);
  controls::Grid::SetColumn(frame_.destinations, 0);

  selecting_ = true;
  frame_.nav.SelectedItem(nullptr);
  frame_.nav.MenuItems().Clear();
  frame_.nav.Resources().Remove(winrt::box_value(kIconBoxHeight));
  for (const auto& item : menuItems_) frame_.nav.MenuItems().Append(item);
  for (const auto& item : footerItems_) frame_.nav.FooterMenuItems().Append(item);
  dockedWidth_ = 0;
  // the same section where the closed app has it, else Connect
  if (section == Section::Account) return "account";
  return section == Section::Support ? "support" : "connect";
}

// ---- the screens -------------------------------------------------------------------

ScreenContext SidecarShell::ContextFor(std::optional<Route> route) {
  const std::weak_ptr<SidecarShell> weak = weak_from_this();
  return {
      .host = host_,
      .route = route.value_or(Route{}),
      .open =
          [weak, route](Route next) {
            const auto self = weak.lock();
            if (!self) return;
            // from what stands under the sheet, so Back leads there
            const Section section = self->navigator_.section();
            const std::vector<Route>& opened = self->navigator_.Opened(section);
            const Route under = opened.empty() ? Route{std::string(InfoFor(section).first), ""} : opened.back();
            self->OpenFrom(route.value_or(under), std::move(next));
          },
      .follow =
          [weak](Section section, std::vector<Route> routes) {
            if (const auto self = weak.lock()) self->Follow(section, std::move(routes));
          },
      .back =
          [weak] {
            if (const auto self = weak.lock()) self->Back();
          },
      .show =
          [weak](const controls::ContentDialog& dialog) {
            const auto self = weak.lock();
            return self && self->ShowDialog(dialog);
          },
      .tell =
          [weak](const hstring& line) {
            if (const auto self = weak.lock()) self->Tell(line);
          },
      .developer =
          [weak] {
            const auto self = weak.lock();
            return self && self->developer_;
          },
      .secret =
          [weak] {
            if (const auto self = weak.lock()) self->OnSecret();
          },
      .plans = plans_,
      .settingsWaiting = settingsWaiting_,
      .accountDomains =
          [weak](bool shown) {
            const auto self = weak.lock();
            if (self && !self->ended_ && self->callbacks_.accountDomains) self->callbacks_.accountDomains(shown);
          },
      .name = name_,
  };
}

std::shared_ptr<Screen> SidecarShell::ScreenFor(const Route& route) {
  const ScreenContext context = ContextFor(route);
  const Areas::Factory* make = areas_.Find(route.screen);
  std::shared_ptr<Screen> screen;
  if (make) screen = (*make)(context);
  if (!screen) screen = std::make_shared<NoScreen>(context);
  return screen;
}

std::shared_ptr<Screen> SidecarShell::FirstOf(Section section) {
  Place& place = places_[static_cast<size_t>(section)];
  if (!place.first) place.first = ScreenFor({std::string(InfoFor(section).first), ""});
  return place.first;
}

std::shared_ptr<Screen> SidecarShell::SideOf(Section section) {
  Place& place = places_[static_cast<size_t>(section)];
  if (!place.side) place.side = ScreenFor({std::string(InfoFor(section).side), ""});
  return place.side;
}

void SidecarShell::Show() {
  if (ended_) return;
  const Panes panes = navigator_.Current();
  const SectionInfo info = InfoFor(panes.section);
  Place& place = places_[static_cast<size_t>(panes.section)];

  selecting_ = true;
  frame_.nav.SelectedItem(items_[static_cast<size_t>(panes.section)]);
  selecting_ = false;

  const Stands stands = StandsOf(panes);
  const auto screenAt = [&](Standing standing) -> std::shared_ptr<Screen> {
    switch (standing) {
      case Standing::First:
        return FirstOf(panes.section);
      case Standing::Side:
        return SideOf(panes.section);
      case Standing::Detail:
        return OpenedAt(place, *panes.detail);
      case Standing::None:
        break;
    }
    return nullptr;
  };
  // the first is made in any case: what stands over it may act on it
  // it, and Account's list says which rows the page Account has
  if (panes.showsSide || panes.section == Section::Account) FirstOf(panes.section);
  const std::shared_ptr<Screen> list = screenAt(stands.list);
  const std::shared_ptr<Screen> page = screenAt(stands.page);
  const Route& destination = stands.destination;
  if (place.first) place.first->OnDetail(navigator_.Chosen());
  if (place.side) place.side->OnDetail(navigator_.Chosen());

  Put(list, page);
  if (list) list->SetCanGoBack(false);
  if (page) page->SetCanGoBack(panes.canGoBack);
  inSight_.Show(list, page, sight_);
  OnSecret();

  dockedWidth_ = panes.hasDetailPane ? PaneSettingsFor(kit::TextScale()).listWidth : 0;
  for (const controls::ColumnDefinition& column : {listColumn_, screensListColumn_}) {
    column.Width(xaml::GridLengthHelper::FromPixels(dockedWidth_));
  }
  listLine_.Visibility(list ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
  const bool empty = panes.hasDetailPane && !page && destination.screen.empty();
  if (empty && emptyIconOf_ != panes.section) {
    emptyIconOf_ = panes.section;
    emptyIcon_ = kit::SectionIcon::Make(panes.section, kEmptyIconSize);
    emptyIcon_->root().Style(kit::StyleOf(L"KitEmptyIconStyle"));
    emptyPane_.Children().Clear();
    emptyPane_.Children().Append(emptyIcon_->root());
  }
  emptyPane_.Visibility(empty ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
  destinationBar_.Visibility(!destination.screen.empty() && panes.canGoBack ? xaml::Visibility::Visible
                                                                            : xaml::Visibility::Collapsed);
  if (!(destination == destination_)) {
    destination_ = destination;
    callbacks_.showDestination(destination);
  }
  ShowUnlock();
  DropClosed();
}

std::shared_ptr<Screen> SidecarShell::OpenedAt(Place& place, const Route& route) {
  const auto found = std::find_if(place.opened.begin(), place.opened.end(),
                                  [&](const Opened& opened) { return opened.route == route; });
  if (found != place.opened.end()) return found->screen;
  const bool signIn = callbacks_.accountSignInNeeded() && urnet::sidecarPageAsksAccountSignIn(route.screen);
  const std::shared_ptr<Screen> screen =
      signIn ? account::MakeAccountSignIn(ContextFor(route), callbacks_.signInToAccount) : ScreenFor(route);
  place.opened.push_back({route, screen, signIn});
  return screen;
}

void SidecarShell::OnAccountSignIn() {
  if (ended_) return;
  // until the others are shown
  std::vector<std::shared_ptr<Screen>> closed;
  for (Place& place : places_) {
    std::erase_if(place.opened, [&closed](const Opened& opened) {
      if (opened.signIn) closed.push_back(opened.screen);
      return opened.signIn;
    });
  }
  if (closed.empty()) return;
  Show();
  if (const std::shared_ptr<Screen> page = inSight_.page()) page->TakeFocus();
}

// One panel holds both, and a screen that goes from one place to the other only changes
// its column: taken out and put back it would lose the keyboard's focus and its place in
// a long list.
void SidecarShell::Put(const std::shared_ptr<Screen>& list, const std::shared_ptr<Screen>& page) {
  const auto children = screens_.Children();
  for (const std::shared_ptr<Screen>& before : {inSight_.list(), inSight_.page()}) {
    uint32_t index = 0;
    if (before && before != list && before != page && children.IndexOf(before->root(), index)) {
      children.RemoveAt(index);
    }
  }
  const auto put = [&children](const xaml::FrameworkElement& root, int column, uint32_t at) {
    controls::Grid::SetColumn(root, column);
    uint32_t index = 0;
    if (!children.IndexOf(root, index)) children.InsertAt(at, root);
  };
  // the list first: Tab and a screen reader go by this order
  if (list) put(list->root(), 0, 0);
  if (page) put(page->root(), 1, children.Size());
}

void SidecarShell::DropClosed() {
  std::vector<std::shared_ptr<Screen>> closed;
  for (const Section section : kSections) {
    std::vector<Opened>& opened = places_[static_cast<size_t>(section)].opened;
    const std::vector<Route>& routes = navigator_.Opened(section);
    for (size_t i = opened.size(); 0 < i; --i) {
      if (std::find(routes.begin(), routes.end(), opened[i - 1].route) != routes.end()) continue;
      closed.push_back(std::move(opened[i - 1].screen));
      opened.erase(opened.begin() + static_cast<std::ptrdiff_t>(i - 1));
    }
  }
  if (closed.empty()) return;
  // the press that closed it may be a button of its own, still in its handler
  frame_.nav.DispatcherQueue().TryEnqueue([closed = std::move(closed)] {});
}

void SidecarShell::Tell(const hstring& line) {
  if (!ended_) told_->Show(line);
}

// ---- moving about ------------------------------------------------------------------

void SidecarShell::Press(Section section) {
  navigator_.Select(section);
  Show();
}

bool SidecarShell::GoBack() {
  for (const std::shared_ptr<Screen>& screen : {inSight_.page(), inSight_.list()}) {
    if (screen && screen->GoBack()) return true;
  }
  if (!navigator_.Current().canGoBack) return false;
  Back();
  return true;
}

void SidecarShell::Back() {
  const std::optional<Route> closed = navigator_.Back();
  if (!closed) return;
  Show();
  if (openedOver_ == closed && !destination_.screen.empty()) {
    openedOver_.reset();
    if (const auto returned = std::exchange(returned_, nullptr)) returned();
    return;
  }
  const std::shared_ptr<Screen> now = inSight_.page() ? inSight_.page() : inSight_.list();
  if (!now || now->FocusRow(*closed)) return;
  // a row of the side screen's
  if (navigator_.Current().showsSide && inSight_.list()->FocusRow(*closed)) return;
  now->TakeFocus();
}

void SidecarShell::OpenFrom(const Route& from, Route route) {
  const bool toSide = navigator_.Current().showsSide && route.screen == InfoFor(navigator_.section()).side;
  if (IsAppPage(route.screen) && navigator_.section() != Section::Account) {
    navigator_.FollowAppPage(std::move(route));
  } else {
    navigator_.OpenFrom(from, std::move(route));
  }
  Show();
  if (const std::shared_ptr<Screen> opened = toSide ? inSight_.list() : inSight_.page()) opened->TakeFocus();
}

void SidecarShell::OpenDestination(const std::string& tag) {
  navigator_.FollowAppPage({tag, ""});
  Show();
}

void SidecarShell::Follow(Section section, std::vector<Route> routes) {
  navigator_.Follow(section, std::move(routes));
  Show();
}

void SidecarShell::OpenOver(Route route, std::function<void()> returned) {
  openedOver_ = route;
  returned_ = std::move(returned);
  navigator_.OpenOver(std::move(route));
  Show();
  if (const std::shared_ptr<Screen> opened = inSight_.page()) opened->TakeFocus();
}

void SidecarShell::NameReturned(const std::string& url) {
  if (ended_) return;
  name_->returned = url;
  if (name_->onReturned) {
    name_->onReturned();
  } else {
    Follow(Section::Account, {{account::kName, ""}});
  }
}

bool SidecarShell::Land(const urnet::SidecarShellLanding& landing) {
  // the sdk's names of screens, as this shell's routes
  static constexpr std::pair<std::string_view, std::string_view> kScreens[] = {
      {"needs_you", "needs_you"}, {"storage", "ST3"},      {"settings", "settings"},
      {"survey", "support"},      {"connect", "connect"}, {"account", "account"},
  };
  const Section section = SectionOf(landing.tab_id).value_or(navigator_.section());
  std::vector<Route> routes;
  if (landing.screen_ids) {
    for (const std::string& id : *landing.screen_ids) {
      const auto found =
          std::find_if(std::begin(kScreens), std::end(kScreens), [&](const auto& entry) { return entry.first == id; });
      if (found == std::end(kScreens)) return false;
      routes.push_back({std::string(found->second), ""});
    }
  }
  if (landing.tap && routes.empty()) {
    if (navigator_.section() != section) Press(section);
    return true;
  }
  if (landing.once && !routes.empty() && navigator_.section() == section && !navigator_.Opened(section).empty() &&
      navigator_.Opened(section).back() == routes.back()) {
    return true;
  }
  Follow(section, std::move(routes));
  return true;
}

void SidecarShell::ShowPreview(const std::string& name) {
  const Areas::Preview* found = areas_.FindPreview(name);
  if (!found) {
    LogError("sidecar: no preview '{}'", name);
    return;
  }
  const Areas::Preview preview = *found;
  preview_ = preview.shell;
  std::vector<Route> routes;
  if (preview.first) areas_.AddScreen(std::string(InfoFor(preview.section).first), preview.first);
  if (preview.side) areas_.AddScreen(std::string(InfoFor(preview.section).side), preview.side);
  if (preview.detail) {
    routes = preview.at.empty() ? std::vector<Route>{{"preview", ""}} : preview.at;
    areas_.AddScreen(routes.back().screen, preview.detail);
  }
  if (!preview.open.empty()) routes.push_back({preview.open, ""});
  OnHost();
  Follow(preview.section, std::move(routes));
  if (preview.plans) plans_->ShowSample(*preview.plans);
  if (preview.waiting) settingsWaiting_->ShowSample(*preview.waiting);
  if (preview.bar) host_.compute().ShowSample(*preview.bar);
}

// ---- what the host says ------------------------------------------------------------

void SidecarShell::ShowLines() {
  // it closes nothing: what still works stays in reach under it
  const bool old = Snapshot().update_required;
  updateLine_->Say(old ? Loc("sidecar_update_required") : hstring{}, old ? "update" : "");
  // the network has as many devices connected as its plan allows, so this one isn't
  const auto limit = Snapshot().device_limit;
  limitLine_->Say(LimitText(limit), limit ? "device_limit" : "");
  ShowReadableSignIns();
  migrationBar_->Show(Snapshot().bar.value_or(urnet::SidecarShellBar{}));
  ShowUnlock();
}

// A line for each, which nobody can put away: it goes once that one is repaired.
void SidecarShell::ShowReadableSignIns() {
  const auto& signIns = host_.daemon().readableSignIns;
  const auto lines = readableLines_.Children();
  while (signIns.size() < readable_.size()) {
    readable_.pop_back();
    lines.RemoveAtEnd();
  }
  while (readable_.size() < signIns.size()) {
    readable_.push_back(std::make_unique<TopLine>());
    readable_.back()->SetAction(
        kit::Action{.label = Loc("readable_sign_in_check"), .run = [weak = weak_from_this()] {
                      if (const auto self = weak.lock()) self->host_.CheckSignIns();
                    }});
    lines.Append(readable_.back()->root());
  }
  for (size_t i = 0; i < signIns.size(); ++i) {
    // said once to a screen reader, until it is another one
    readable_[i]->Say(ReadableSignInWords(signIns[i]), signIns[i].kind_id + "\n" + signIns[i].browser);
  }
}

void SidecarShell::ShowUnlock() { unlockBar_->Show(host_.daemon(), destination_.screen.empty()); }

void SidecarShell::OnHost() {
  plans_->OnHost();
  settingsWaiting_->OnHost();
  if (privateInput_) privateInput_->OnHost();
  ShowTabs();
  ShowLines();
  for (Place& place : places_) {
    if (place.first) place.first->OnHost();
    if (place.side) place.side->OnHost();
    for (const Opened& opened : place.opened) opened.screen->OnHost();
  }
  OpenStorageJoin();
}

void SidecarShell::OpenStorageJoin() {
  if (!Snapshot().opens_storage_join) {
    joinOpened_ = false;
    return;
  }
  // a question or a sheet is answered first
  if (joinOpened_ || preview_ || ended_ || callbacks_.sheetOpen()) return;
  joinOpened_ = true;
  navigator_.OpenOver({storage::kStorageJoin, ""});
  Show();
  if (const std::shared_ptr<Screen> opened = inSight_.page()) opened->TakeFocus();
}

std::vector<SettingsGroup> SidecarShell::SettingsGroups() const {
  return SettingsGroupsOf(Snapshot(), areas_, settingsWaiting_->any());
}

void SidecarShell::ShowTabs() {
  // a window that nobody sees has nothing to move
  const bool seen = sight_.shown && !sight_.minimized;
  const auto& tabs = Snapshot().tabs;
  for (const Section section : kSections) {
    const SectionInfo info = InfoFor(section);
    std::wstring text;
    bool working = false;
    bool needsYou = false;
    if (tabs) {
      for (const auto& tab : *tabs) {
        if (tab.id != info.id) continue;
        working = tab.working;
        needsYou = tab.needs_you;
        if (tab.has_badge) text = std::wstring{CountText(tab.badge_count)} + (tab.badge_over ? L"+" : L"");
      }
    }
    icons_[static_cast<size_t>(section)]->SetWorking(working && seen);
    const controls::NavigationViewItem& item = items_[static_cast<size_t>(section)];
    hstring name = Loc(info.titleKey);
    if (!text.empty()) name = name + L", " + text;
    if (needsYou) name = name + L", " + Loc("programs_group_needs_you");
    if (working) name = name + L", " + Loc("program_status_working");
    automation::AutomationProperties::SetName(item, name);
    if (text.empty() && !needsYou) {
      item.InfoBadge(nullptr);
      continue;
    }
    controls::InfoBadge badge = item.InfoBadge();
    if (!badge) {
      badge = controls::InfoBadge();
      item.InfoBadge(badge);
    }
    // a dot says that an agent waits for the person, and has no number
    badge.Style(kit::StyleOf(text.empty() ? L"KitDotBadgeStyle" : L"KitBadgeStyle"));
    badge.FontSize(kit::BadgeTextSize(kit::TextScale(), frame_.nav.IsPaneOpen()));
    badge.Tag(winrt::box_value(hstring(text)));
  }
}

void SidecarShell::SetSight(const Sight& sight) {
  const bool leaves = IsAway(sight) && !IsAway(sight_);
  sight_ = sight;
  inSight_.SetSight(sight);
  if (leaves) inSight_.HideSecrets();
  Cover();
  ShowTabs();
}

void SidecarShell::SetLocked(bool locked) {
  if (locked_ == locked) return;
  locked_ = locked;
  if (locked) inSight_.HideSecrets();
  if (privateInput_) privateInput_->SetLocked(locked);
  Cover();
}

void SidecarShell::Cover() {
  // unseen, and not collapsed: the focus, the scroll and what is typed stay
  const double opacity = Covers(sight_, locked_, inSight_.showsSecret()) ? 0 : 1;
  screens_.Opacity(opacity);
  if (sheet_) sheet_.Opacity(opacity);
}

void SidecarShell::OnSecret() {
  if (ended_) return;
  callbacks_.leaveOutOfCapture(inSight_.showsSecret() || (privateInput_ && privateInput_->isOpen()));
  Cover();
}

void SidecarShell::SetDeveloper(bool developer) {
  if (developer_ == developer) return;
  developer_ = developer;
  // the page of a mode that went is not left on show
  const std::vector<Route>& opened = navigator_.Opened(Section::Account);
  if (!developer && !opened.empty() && opened.back().screen == "developer") {
    if (navigator_.section() == Section::Account) {
      Follow(Section::Account, {});
    }
  }
  if (const auto& account = places_[static_cast<size_t>(Section::Account)].first) account->OnHost();
}

bool SidecarShell::ShowDialog(const controls::ContentDialog& dialog) {
  if (ended_ || callbacks_.sheetOpen()) return false;
  RunDialog(dialog);
  return true;
}

winrt::fire_and_forget SidecarShell::RunDialog(controls::ContentDialog dialog) {
  const auto self = shared_from_this();
  if (callbacks_.sheetOpen()) co_return;  // only one ContentDialog can show at a time
  callbacks_.setSheetOpen(true);
  sheet_ = dialog;
  Cover();
  try {
    co_await dialog.ShowAsync();
  } catch (const winrt::hresult_error& e) {
    LogWarn("sidecar: a question did not show: {}", winrt::to_string(e.message()));
  }
  self->sheet_ = nullptr;
  self->callbacks_.setSheetOpen(false);
  self->OpenStorageJoin();
}

}  // namespace urnw::sidecar
