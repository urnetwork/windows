// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "DialogDismiss.h"

#include <chrono>
#include <map>
#include <memory>
#include <utility>

#include "DialogDismissPolicy.h"
#include "Log.h"

namespace urnw::dismiss {

namespace {

using winrt::Microsoft::UI::Xaml::DependencyObject;
using winrt::Microsoft::UI::Xaml::DependencyProperty;
using winrt::Microsoft::UI::Xaml::FocusState;
using winrt::Microsoft::UI::Xaml::FrameworkElement;
using winrt::Microsoft::UI::Xaml::UIElement;
using winrt::Microsoft::UI::Xaml::Visibility;
using winrt::Microsoft::UI::Xaml::XamlRoot;
using winrt::Microsoft::UI::Xaml::Controls::ContentDialog;
using winrt::Microsoft::UI::Xaml::Controls::Control;
using winrt::Microsoft::UI::Xaml::Controls::TextBox;
using winrt::Microsoft::UI::Xaml::Controls::Primitives::ButtonBase;
using winrt::Microsoft::UI::Xaml::Controls::Primitives::ScrollBar;
using winrt::Microsoft::UI::Xaml::Input::FocusManager;
using winrt::Microsoft::UI::Xaml::Media::VisualTreeHelper;
using winrt::Windows::System::VirtualKey;

// the name WinUI gives the layer around a dialog, its template's part
constexpr const wchar_t* kSmokeLayer = L"SmokeLayerBackground";

struct State {
  Dismissal dismissal;
  OutsideClick click;
  winrt::weak_ref<FrameworkElement> layer;
};

struct TextDraft {
  winrt::hstring opened;  // what the box opened with
  winrt::hstring typed;
};

// when the window last came to the front
int64_t returnedAt = kNever;
// a dismissal is closing a dialog now, and not its own button
bool dismissing = false;

int64_t NowMillis() { return static_cast<int64_t>(::GetTickCount64()); }

std::map<std::string, std::any>& Drafts() {
  static std::map<std::string, std::any> drafts;
  return drafts;
}

bool Allowed(Dismissal const& dismissal) { return !dismissal.allowed || dismissal.allowed(); }

void RunClose(State const& state) {
  if (!Allowed(state.dismissal)) return;
  struct Dismissing {
    Dismissing() { dismissing = true; }
    ~Dismissing() { dismissing = false; }
  } guard;
  state.dismissal.close();
}

// The second half of a double click that closed a dialog would press what lay
// under it: the window takes no click for that long.
winrt::fire_and_forget HoldClicks(UIElement content) {
  const auto queue = content.DispatcherQueue();
  content.IsHitTestVisible(false);
  co_await winrt::resume_after(std::chrono::milliseconds(::GetDoubleClickTime()));
  queue.TryEnqueue([content] { content.IsHitTestVisible(true); });
}

// Runs the dismissal on a click on `layer` for which `outside` holds.
void ListenForClick(FrameworkElement const& layer, std::shared_ptr<State> const& state,
                    std::function<bool(DependencyObject const&)> outside) {
  // a second click soon after one that did not count is a click of its own
  layer.IsDoubleTapEnabled(false);
  layer.PointerPressed([state](auto const&, auto const&) { state->click.Pressed(NowMillis()); });
  layer.Tapped([state, outside = std::move(outside)](
                   auto const& sender,
                   winrt::Microsoft::UI::Xaml::Input::TappedRoutedEventArgs const& args) {
    if (!state->click.Tapped(returnedAt)) return;
    if (!outside(args.OriginalSource().try_as<DependencyObject>())) return;
    if (!Allowed(state->dismissal)) return;
    if (const auto root = sender.template as<UIElement>().XamlRoot()) HoldClicks(root.Content());
    RunClose(*state);
  });
}

// The layer around the open dialog, none when no dialog is open: the child of a
// popup of its own, which WinUI opens under the dialog's.
FrameworkElement SmokeLayerOf(XamlRoot const& root) {
  for (auto const& popup : VisualTreeHelper::GetOpenPopupsForXamlRoot(root)) {
    auto layer = popup.Child().try_as<FrameworkElement>();
    if (layer && layer.Name() == kSmokeLayer) return layer;
  }
  return nullptr;
}

// Whether every element from `element` up is visible.
bool OnScreen(DependencyObject element) {
  for (; element; element = VisualTreeHelper::GetParent(element)) {
    const auto shown = element.try_as<UIElement>();
    if (shown && shown.Visibility() != Visibility::Visible) return false;
  }
  return true;
}

}  // namespace

void CloseOnDismiss(ContentDialog const& dialog, Dismissal dismissal) {
  if (!dismissal.close) {
    dismissal.close = [weak = winrt::make_weak(dialog)] {
      if (auto dialog = weak.get()) dialog.Hide();
    };
  }
  auto state = std::make_shared<State>();
  state->dismissal = std::move(dismissal);
  dialog.Opened([state](ContentDialog const& opened, auto const&) {
    state->click.Shown(static_cast<int64_t>(::GetDoubleClickTime()), NowMillis());
    const auto layer = SmokeLayerOf(opened.XamlRoot());
    if (!layer) {
      LogWarn("dialog: the layer around it was not found, so a click there does not close it");
      return;
    }
    if (state->layer.get() == layer) return;  // shown again
    state->layer = winrt::make_weak(layer);
    ListenForClick(layer, state, [](DependencyObject const&) { return true; });
  });
  // The dialog's own Escape comes with the KeyDown after this, and not at all when
  // this one was handled. A key an input method takes is no Escape here.
  dialog.PreviewKeyDown([state](auto const& sender,
                                winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const& args) {
    if (args.Key() != VirtualKey::Escape) return;
    // held, it repeats: what the first press did is all it does
    if (args.KeyStatus().WasKeyDown ||
        (state->dismissal.stepBack && state->dismissal.stepBack()) || !Allowed(state->dismissal)) {
      args.Handled(true);
      return;
    }
    // the close it brings runs before the next turn of the loop
    dismissing = true;
    sender.template as<ContentDialog>().DispatcherQueue().TryEnqueue([] { dismissing = false; });
  });
}

void CloseOnDismiss(FrameworkElement const& layer, FrameworkElement const& card,
                    Control const& closeButton, std::function<void()> close) {
  auto state = std::make_shared<State>();
  state->dismissal.close = std::move(close);
  ListenForClick(layer, state, [weak = winrt::make_weak(card)](DependencyObject const& source) {
    const auto card = weak.get();
    // the card, or a button or a scroll bar beside it
    for (auto element = source; element; element = VisualTreeHelper::GetParent(element)) {
      if (element == card || element.try_as<ButtonBase>() || element.try_as<ScrollBar>()) return false;
    }
    return true;
  });
  layer.KeyDown([state](auto const&,
                        winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const& args) {
    if (args.Key() != VirtualKey::Escape) return;
    args.Handled(true);
    if (!args.KeyStatus().WasKeyDown) RunClose(*state);
  });
  auto before = std::make_shared<winrt::weak_ref<UIElement>>();
  layer.RegisterPropertyChangedCallback(
      UIElement::VisibilityProperty(),
      [state, before, closeButton = winrt::make_weak(closeButton)](
          DependencyObject const& sender, DependencyProperty const&) {
        const auto shown = sender.as<FrameworkElement>();
        if (shown.Visibility() != Visibility::Visible) {
          if (const auto element = before->get()) element.Focus(FocusState::Programmatic);
          return;
        }
        state->click.Shown(static_cast<int64_t>(::GetDoubleClickTime()), NowMillis());
        *before = winrt::weak_ref<UIElement>{};
        // a dialog lies over the layer: someone may be typing in it
        if (SmokeLayerOf(shown.XamlRoot())) return;
        *before = winrt::make_weak(
            FocusManager::GetFocusedElement(shown.XamlRoot()).try_as<UIElement>());
        shown.UpdateLayout();  // nothing in it takes the focus before it is laid out
        if (const auto button = closeButton.get()) button.Focus(FocusState::Programmatic);
      });
}

void KeepDraft(ContentDialog const& dialog, std::string const& name,
               std::function<std::any()> read) {
  // read while the dialog still shows, kept once it is closed: a Closing
  // handler may still refuse
  auto draft = std::make_shared<std::any>();
  dialog.Closing([draft, read = std::move(read)](auto const&, auto const&) {
    *draft = dismissing ? read() : std::any{};
  });
  dialog.Closed([draft, name](auto const&, auto const&) {
    if (draft->has_value()) Drafts()[name] = std::move(*draft);
    draft->reset();
  });
}

void KeepDraft(ContentDialog const& dialog, std::string const& name, TextBox const& box) {
  auto opened = std::make_shared<winrt::hstring>();
  dialog.Opened([name, box, opened](auto const&, auto const&) {
    *opened = box.Text();
    const std::any kept = TakeDraft(name);
    const auto* draft = std::any_cast<TextDraft>(&kept);
    if (draft != nullptr && draft->opened == *opened) box.Text(draft->typed);
  });
  KeepDraft(dialog, name, [box, opened]() -> std::any {
    if (!OnScreen(box) || box.Text() == *opened) return {};
    return TextDraft{*opened, box.Text()};
  });
}

std::any TakeDraft(std::string const& name) {
  const auto kept = Drafts().find(name);
  if (kept == Drafts().end()) return {};
  std::any draft = std::move(kept->second);
  Drafts().erase(kept);
  return draft;
}

void ForgetDrafts() { Drafts().clear(); }

void AppReturned() { returnedAt = NowMillis(); }

}  // namespace urnw::dismiss
