// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/Screen.h"

#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "ClientEvents.h"
#include "PageContext.h"
#include "ReengageInApp.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Core/Navigator.h"
#include "Sidecar/Core/StateWords.h"
#include "Sidecar/Shell/LimitWords.h"
#include "Sidecar/Shell/ReadThrough.h"
#include "Sidecar/Shell/Unlock.h"

namespace urnw::sidecar {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using pages::Loc;

Zone LocalZone() { return {LocalTimeZoneId(), ReengageUtcOffsetSeconds()}; }

Screen::Screen(const ScreenContext& context, const kit::hstring& title)
    : context_(context), column_(kit::Column::Make()), hostState_(kit::Column::Make()) {
  page_.SetTitle(title);
  first_.Child(column_->root());
  line_.Style(kit::StyleOf(L"KitPaneLineStyle"));
  controls::Grid::SetColumn(line_, 1);
  root_.ColumnDefinitions().Append(pageColumn_);
  root_.ColumnDefinitions().Append(innerColumn_);
  root_.Children().Append(page_.root());
  root_.Children().Append(line_);
  sizeChanged_ = root_.SizeChanged(winrt::auto_revoke, [this](const auto&, const xaml::SizeChangedEventArgs& args) {
    if (args.NewSize().Width != args.PreviousSize().Width) Arrange();
  });
  Arrange();
  generation_ = host().generation();
  ShowHostState();
}

Screen::~Screen() = default;

void Screen::SetCanGoBack(bool can) {
  const bool changes = canGoBack_ != can;
  canGoBack_ = can;
  Arrange();
  if (changes) OnCanGoBack();
}

void Screen::Arrange() {
  const bool open = static_cast<bool>(closeInner_);
  const PaneSettings settings = PaneSettingsFor(kit::TextScale());
  const bool both = open && InnerBeside() && HasTwoPanes(root_.ActualWidth(), settings);
  // a narrower window hides the list the focus is in
  const bool hidesFocus = sight_.shown && open && !both && HoldsFocus(page_.root());
  const auto star = xaml::GridLengthHelper::FromValueAndType(1, xaml::GridUnitType::Star);
  const auto none = xaml::GridLengthHelper::FromPixels(0);
  pageColumn_.Width(both ? xaml::GridLengthHelper::FromPixels(settings.listWidth) : open ? none : star);
  innerColumn_.Width(open ? star : none);
  page_.root().Visibility(open && !both ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
  line_.Visibility(both ? xaml::Visibility::Visible : xaml::Visibility::Collapsed);
  // one Back, at the start: it closes what is open first
  const std::function<void()> back = [weak = weak_from_this(), leave = context_.back] {
    const auto self = weak.lock();
    if ((!self || !self->GoBack()) && leave) leave();
  };
  page_.SetBack(canGoBack_ || both ? back : std::function<void()>{});
  innerPage_->SetBack(open && !both ? back : std::function<void()>{});
  if (hidesFocus) innerPage_->FocusTitle();
}

bool Screen::Covers() const { return closeInner_ && page_.root().Visibility() == xaml::Visibility::Collapsed; }

void Screen::TakeFocus() { (Covers() ? *innerPage_ : page_).FocusTitle(); }

bool Screen::GoBack() {
  if (!closeInner_) return AsksToLeave();
  // its own copy: what it asks may close the page at once
  const std::function<void()> back = closeInner_;
  back();
  return true;
}

void Screen::OpenInner(const std::string& rowKey, const kit::hstring& title, std::function<void()> back,
                       const kit::FrameworkElement& body) {
  const bool opens = !closeInner_;
  const bool starts = opens || openRow_ != rowKey;
  if (starts) {
    if (opens || HoldsFocus(page_.root())) {
      const auto xamlRoot = root_.XamlRoot();
      openedFrom_ = xamlRoot ? xaml::Input::FocusManager::GetFocusedElement(xamlRoot).try_as<controls::Control>()
                             : controls::Control{nullptr};
    }
    DropInner();
    openRow_ = rowKey;
    controls::Grid::SetColumn(innerPage_->root(), 1);
    // under the line
    root_.Children().InsertAt(1, innerPage_->root());
  }
  closeInner_ = std::move(back);
  innerPage_->SetTitle(title);
  if (body) {
    Later(std::exchange(innerColumnBody_, nullptr));
  } else if (!innerColumnBody_) {
    innerColumnBody_ = kit::Column::Make();
  }
  innerPage_->SetBody(body ? body : innerColumnBody_->root());
  if (!starts) return;
  Mark(rowKey);
  Arrange();
  // beside the list the focus stays on the row: the next one is a key away
  if (sight_.shown && Covers()) innerPage_->FocusTitle();
}

void Screen::ShowInner(std::vector<kit::Item> items) {
  if (innerColumnBody_) innerColumnBody_->Show(std::move(items));
}

void Screen::CloseInner() {
  if (!closeInner_) return;
  const bool keepsFocus = !Covers() && HoldsFocus(page_.root());
  closeInner_ = nullptr;
  openRow_.clear();
  DropInner();
  Mark({});
  Arrange();
  const auto from = std::exchange(openedFrom_, {}).get();
  if (!sight_.shown || keepsFocus) return;
  if (!from || !from.Focus(xaml::FocusState::Programmatic)) page_.FocusTitle();
}

void Screen::DropInner() {
  uint32_t index = 0;
  if (root_.Children().IndexOf(innerPage_->root(), index)) root_.Children().RemoveAt(index);
  // a body of the screen's own opens again in another page
  innerPage_->SetBody(nullptr);
  Later(std::exchange(innerPage_, std::make_shared<kit::Page>()));
  Later(std::exchange(innerColumnBody_, nullptr));
}

// What closes a page may be a button of its own, still in its handler.
void Screen::Later(std::shared_ptr<void> closed) {
  if (closed) root_.DispatcherQueue().TryEnqueue([closed = std::move(closed)] {});
}

bool Screen::HoldsFocus(const kit::FrameworkElement& part) const {
  const auto xamlRoot = root_.XamlRoot();
  if (!xamlRoot) return false;
  auto at = xaml::Input::FocusManager::GetFocusedElement(xamlRoot).try_as<xaml::DependencyObject>();
  while (at && at != part) at = xaml::Media::VisualTreeHelper::GetParent(at);
  return static_cast<bool>(at);
}

void Screen::SetSight(const Sight& sight) {
  sight_ = sight;
  for (const auto& held : held_) held->SetSight(sight_, showsSecret_);
  OnSight(sight_);
}

void Screen::ShowsSecret(bool shows) {
  if (showsSecret_ == shows) return;
  showsSecret_ = shows;
  for (const auto& held : held_) held->SetSight(sight_, showsSecret_);
  context_.secret();
}

void Screen::OnHost() {
  if (generation_ != host().generation()) {
    generation_ = host().generation();
    OnLeavingSidecar();
    for (const auto& held : held_) held->Attach(host().attached());
  }
  for (const auto& held : held_) held->Follow(host().daemon().daemon);
  ShowHostState();
  OnShell();
}

bool Screen::FocusRow(const Route& closed) {
  return (!closed.argument.empty() && column_->Focus(closed.argument)) || column_->Focus(closed.screen);
}

void Screen::FocusItem(const std::string& key) {
  kit::FrameworkElement item = column_->At(key);
  if (!item && innerColumnBody_) item = innerColumnBody_->At(key);
  if (!item) return;
  const auto first = xaml::Input::FocusManager::FindFirstFocusableElement(item).try_as<controls::Control>();
  if (first) first.Focus(xaml::FocusState::Programmatic);
}

void Screen::SetBody(const kit::FrameworkElement& body) {
  first_.Child(body);
}

void Screen::ShowsBeforeNetwork() {
  needsNetwork_ = false;
  ShowHostState();
}

void Screen::ShowsAfterRemoval() {
  showsAfterRemoval_ = true;
  ShowHostState();
}

void Screen::ShowsWithoutSidecar() {
  needsSidecar_ = false;
  ShowHostState();
}

namespace {

// A confirmation that is open: where its words don't fit the window, the act waits until
// their end was in view (decision 1156).
struct OpenQuestion {
  winrt::weak_ref<controls::ContentDialog> dialog;
  bool up = false;
  std::unique_ptr<ReadThrough> read;

  void Draw() const {
    const auto shown = dialog.get();
    if (!shown || !up) return;
    std::vector<kit::Action> act{{.agrees = true}};
    read->Hold(act);
    shown.IsPrimaryButtonEnabled(act[0].enabled);
  }
};

controls::ContentDialog QuestionDialog(const xaml::XamlRoot& root, const kit::Question& question) {
  const controls::ScrollViewer text;
  text.HorizontalScrollMode(controls::ScrollMode::Disabled);
  text.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
  text.Content(kit::MakeText(L"KitBodyTextStyle", question.text));
  const auto open = std::make_shared<OpenQuestion>();
  open->read = std::make_unique<ReadThrough>(
      text,
      [weak = std::weak_ptr<OpenQuestion>(open)] {
        if (const auto now = weak.lock()) now->Draw();
      },
      ReadThrough::On::Sheet);
  const controls::ContentDialog dialog = kit::MakeQuestion(root, question, open->read->root());
  open->dialog = dialog;
  open->read->Ask(winrt::to_string(question.title + L"\n" + question.text));
  // the dialog holds it
  dialog.Opened([open](const auto&, const auto&) {
    open->up = true;
    open->Draw();
  });
  return dialog;
}

}  // namespace

winrt::weak_ref<controls::ContentDialog> Screen::Ask(kit::Question question) {
  question.action.run = [weak = weak_from_this(), run = std::move(question.action.run)] {
    if (weak.lock() && run) run();
  };
  const controls::ContentDialog dialog = QuestionDialog(root().XamlRoot(), question);
  context_.show(dialog);
  return winrt::make_weak(dialog);
}

bool CopyAndSay(const ScreenContext& context, const kit::hstring& text, bool secret) {
  if (!kit::Copy(text, secret)) return false;
  context.tell(Loc("copied"));
  return true;
}

bool CopyAndSay(const std::function<bool()>& copy, const std::function<void(const kit::hstring&)>& say) {
  if (!copy()) return false;
  say(Loc("copied"));
  return true;
}

bool Screen::Copy(const kit::hstring& text, bool secret) {
  return CopyAndSay(context_, text, secret);
}

void Screen::ShowHostState() {
  const bool removed =
      showsAfterRemoval_ && host().daemon().networkReason == urnet::SidecarWaitingRemoved;
  const bool covered =
      needsSidecar_ &&
      (!host().attached() || (needsNetwork_ && !removed && !host().daemon().networkState.empty()));
  const bool locked = covered && !host().attached() && host().daemon().actionId == kUnlock;
  if (locked && !unlock_) {
    unlock_ = std::make_shared<UnlockAsk>(
        [host = &host()](settings::SecretPtr pass) { host->Unlock(std::move(pass)); }, [this] { ShowHostState(); });
  }
  if (covered) {
    // its controller is gone or has nothing to say, and nothing would answer its Back
    CloseInner();
    hostState_->Show(HostStateItems(
        host().daemon(), {.act = [host = &host()](const std::string& actionId) { host->Do(actionId); },
                          .open = [open = context_.open](const std::string& screen) { open({screen}); }},
        locked ? unlock_.get() : nullptr));
  }
  if (!locked && unlock_) {
    // its field isn't left there for the next lock's
    if (!covered) hostState_->Show({});
    // its button may still be in its handler
    Later(std::exchange(unlock_, nullptr));
  }
  page_.SetCovered(covered);
  page_.SetBody(!covered ? first_ : hostPage_ ? hostPage_ : hostState_->root());
}

void Screen::SetHostFoot(const kit::FrameworkElement& foot) {
  // out of the page first: an element has one parent
  page_.SetBody(first_);
  hostPage_ = OverFoot(hostState_->root(), foot);
  ShowHostState();
}

kit::FrameworkElement OverFoot(const kit::FrameworkElement& body, const kit::FrameworkElement& foot) {
  controls::Grid page;
  controls::RowDefinition last;
  last.Height(xaml::GridLengthHelper::Auto());
  page.RowDefinitions().Append(controls::RowDefinition());
  page.RowDefinitions().Append(last);
  controls::Grid::SetRow(foot, 1);
  page.Children().Append(body);
  page.Children().Append(foot);
  return page;
}

namespace {

// The way on for a computer whose sidecar is there and that isn't in the network yet, or
// none where it goes on by itself or was removed.
std::optional<kit::Action> NetworkAction(const DaemonView& daemon,
                                         const std::function<void(const std::string&)>& open) {
  if (daemon.networkState == "set_up") {
    if (!daemon.networkReason.empty()) return std::nullopt;
    return kit::Action{.label = Loc("set_up_action"), .run = [open] { open(account::kSetUp); }};
  }
  // what this computer kept of the storage can still be exported
  if (daemon.networkReason == urnet::SidecarWaitingRemoved) {
    return kit::Action{.label = Loc("account_storage"), .run = [open] { open("ST3"); }};
  }
  if (daemon.networkReason == urnet::SidecarWaitingRestore || daemon.networkReason == urnet::SidecarWaitingRestoreWords) {
    return kit::Action{.label = Loc("continue_txt"), .run = [open] { open(account::kRestore); }};
  }
  return kit::Action{.label = Loc("continue_txt"), .run = [open] { open(account::kWaiting); }};
}

}  // namespace

std::vector<kit::Item> HostStateItems(const DaemonView& daemon, HostStateActs acts, UnlockAsk* unlock) {
  if (!daemon.networkState.empty()) {
    kit::Read place;
    place.view.body = ReadBody::Message;
    place.view.message = Localized(StateWordsKey(daemon.networkState, daemon.networkReason));
    place.action = NetworkAction(daemon, acts.open);
    return {{.key = "network", .part = std::move(place)}};
  }
  kit::Read read;
  // the first look has said nothing yet: a placeholder, as for any first read
  if (daemon.state != "starting" || !daemon.busyId.empty()) {
    read.view.body = ReadBody::Message;
    read.view.message = Localized(DaemonWordsKey(daemon.reasonId, daemon.actionId, daemon.busyId, daemon.inApp));
    if (unlock && daemon.actionId == kUnlock) {
      std::vector<kit::Item> items{{.key = "daemon", .part = std::move(read)}};
      unlock->Add(items, daemon);
      return items;
    }
    if (const char* label = DaemonActionKey(daemon.actionId)) {
      read.action = kit::Action{
          .label = Loc(label),
          .run = [act = std::move(acts.act), actionId = daemon.actionId] { act(actionId); },
          .busy = !daemon.busyId.empty()};
    } else if (daemon.reasonId == urnet::SidecarDaemonReasonKeystoreLost && daemon.busyId.empty()) {
      read.action = kit::Action{.label = Loc("continue_txt"),
                                .run = [open = acts.open] { open(account::kLostKeys); }};
    }
  }
  std::vector<kit::Item> items{{.key = "daemon", .part = std::move(read)}};
  // what this computer kept of the storage can still be exported
  if (daemon.signedOutStorage && (daemon.reasonId == urnet::SidecarDaemonReasonRevoked ||
                                  daemon.reasonId == urnet::SidecarDaemonReasonNotPaired)) {
    items.push_back({.key = "storage",
                     .part = kit::Group{{{.key = "ST3",
                                          .title = Loc("account_storage"),
                                          .end = kit::End::Go(),
                                          .press = [open = acts.open] { open("ST3"); }}}}});
  }
  if (const char* error = DaemonActionErrorKey(daemon.actionErrorId, daemon.inApp)) {
    items.push_back({.key = "daemon-error", .part = kit::Note{daemon.actionLimit ? LimitText(daemon.actionLimit) : Loc(error)}});
  }
  if (daemon.actionErrorId == kTeamUnpaid) {
    kit::Actions buy;
    buy.actions.push_back({.label = Loc("team_plan_buy"),
                           .run = [open = std::move(acts.open)] { open(account::kTeamPlan); },
                           .enabled = daemon.busyId.empty()});
    items.push_back({.key = "daemon-buy", .part = std::move(buy)});
  }
  return items;
}

}  // namespace urnw::sidecar
