// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/LonePage.h"

#include <utility>

#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Windows.System.h>

#include "Log.h"

namespace urnw::sidecar {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using winrt::Windows::Foundation::IInspectable;

namespace {

constexpr double kToldMargin = 24;
constexpr double kToldMaxWidth = 480;

}  // namespace

std::shared_ptr<LonePage> LonePage::Open(SidecarHost& host, controls::Grid over, const Areas::Factory& make,
                                         std::shared_ptr<Plans> plans, bool drawsSheet, Callbacks callbacks,
                                         const Sight& sight) {
  kit::Load();
  std::shared_ptr<LonePage> page(new LonePage(host, std::move(over), std::move(plans), std::move(callbacks)));
  page->Build(make, drawsSheet, sight);
  return page;
}

LonePage::LonePage(SidecarHost& host, controls::Grid over, std::shared_ptr<Plans> plans, Callbacks callbacks)
    : host_(host), over_(std::move(over)), plans_(std::move(plans)), callbacks_(std::move(callbacks)) {}

LonePage::~LonePage() { Leave(); }

void LonePage::Leave() {
  if (std::exchange(left_, true)) return;
  // a question that it asked has nobody left who would act on its answer
  if (sheet_) sheet_.Hide();
  planSheet_.reset();
  screen_->SetSight({});
  over_.Children().Clear();
  over_.Visibility(xaml::Visibility::Collapsed);
}

void LonePage::Build(const Areas::Factory& make, bool drawsSheet, const Sight& sight) {
  // as the shell lays its screens out; what is under this page stays as it ships
  root_.FlowDirection(kit::LaidOutFromRight() ? xaml::FlowDirection::RightToLeft : xaml::FlowDirection::LeftToRight);
  root_.Style(kit::StyleOf(L"KitPageStyle"));
  // the keyboard and a screen reader stay on it, as on a dialog
  root_.TabFocusNavigation(xaml::Input::KeyboardNavigationMode::Cycle);
  xaml::Automation::AutomationProperties::SetIsDialog(root_, true);
  xaml::Automation::AutomationProperties::SetAutomationId(root_, L"compute.balance.page");

  controls::InfoBar toldBar;
  toldBar.Style(kit::StyleOf(L"UrSnackbarStyle"));
  toldBar.VerticalAlignment(xaml::VerticalAlignment::Bottom);
  toldBar.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  toldBar.Margin(xaml::ThicknessHelper::FromUniformLength(kToldMargin));
  toldBar.MaxWidth(kToldMaxWidth);
  toldBar.IsOpen(false);
  told_ = std::make_unique<urnw::kit::Snackbar>(toldBar, over_.DispatcherQueue());

  screen_ = make(Context());
  root_.Children().Append(screen_->root());
  root_.Children().Append(toldBar);
  BuildKeys();
  over_.Children().Clear();
  over_.Children().Append(root_);
  over_.Visibility(xaml::Visibility::Visible);
  screen_->SetCanGoBack(true);
  screen_->SetSight(sight);
  if (drawsSheet) planSheet_ = std::make_unique<compute::PlanSheet>(root_, Context());
  screen_->TakeFocus();
}

void LonePage::BuildKeys() {
  const auto add = [this](winrt::Windows::System::VirtualKey key, winrt::Windows::System::VirtualKeyModifiers with) {
    xaml::Input::KeyboardAccelerator accelerator;
    accelerator.Key(key);
    accelerator.Modifiers(with);
    accelerator.Invoked([weak = weak_from_this()](const xaml::Input::KeyboardAccelerator&,
                                                  const xaml::Input::KeyboardAcceleratorInvokedEventArgs& args) {
      const auto self = weak.lock();
      if (!self) return;
      // handled also where nothing closed: the shell under it has the same keys
      args.Handled(true);
      self->GoBack();
    });
    root_.KeyboardAccelerators().Append(accelerator);
  };
  add(winrt::Windows::System::VirtualKey::Escape, winrt::Windows::System::VirtualKeyModifiers::None);
  add(winrt::Windows::System::VirtualKey::Left, winrt::Windows::System::VirtualKeyModifiers::Menu);
  add(winrt::Windows::System::VirtualKey::GoBack, winrt::Windows::System::VirtualKeyModifiers::None);
  root_.KeyboardAcceleratorPlacementMode(xaml::Input::KeyboardAcceleratorPlacementMode::Hidden);
  // the mouse's back button
  pointerPressed_ = root_.PointerPressed(
      winrt::auto_revoke,
      [weak = weak_from_this()](const IInspectable&, const xaml::Input::PointerRoutedEventArgs& args) {
        const auto self = weak.lock();
        if (!self || !args.GetCurrentPoint(nullptr).Properties().IsXButton1Pressed()) return;
        args.Handled(true);
        self->GoBack();
      });
}

ScreenContext LonePage::Context() {
  const std::weak_ptr<LonePage> weak = weak_from_this();
  return {
      .host = host_,
      .route = {"T7", ""},
      // there is no other screen here: all of them are the shell's
      .open =
          [weak](Route next) {
            if (const auto self = weak.lock()) self->callbacks_.follow(Section::Account, {std::move(next)});
          },
      .follow =
          [weak](Section section, std::vector<Route> routes) {
            if (const auto self = weak.lock()) self->callbacks_.follow(section, std::move(routes));
          },
      .back =
          [weak] {
            if (const auto self = weak.lock()) self->callbacks_.back();
          },
      .show =
          [weak](const controls::ContentDialog& dialog) {
            const auto self = weak.lock();
            return self && self->ShowDialog(dialog);
          },
      .tell =
          [weak](const winrt::hstring& line) {
            if (const auto self = weak.lock()) self->told_->Show(line);
          },
      .developer = [] { return false; },
      // this page has none
      .secret = [] {},
      .plans = plans_,
      .hasPages =
          [weak] {
            const auto self = weak.lock();
            return self && self->callbacks_.hasShell();
          },
  };
}

void LonePage::GoBack() {
  // an open sheet has the keys, and its own way out
  if (left_ || callbacks_.sheetOpen() || screen_->GoBack()) return;
  callbacks_.back();
}

void LonePage::CloseSheet(std::function<void()> then) {
  if (planSheet_) {
    planSheet_->Close(std::move(then));
  } else {
    then();
  }
}

void LonePage::OnHost() { screen_->OnHost(); }

void LonePage::SetSight(const Sight& sight) { screen_->SetSight(sight); }

bool LonePage::ShowDialog(const controls::ContentDialog& dialog) {
  if (left_ || callbacks_.sheetOpen()) return false;
  RunDialog(dialog);
  return true;
}

winrt::fire_and_forget LonePage::RunDialog(controls::ContentDialog dialog) {
  if (callbacks_.sheetOpen()) co_return;  // only one ContentDialog can show at a time
  const std::weak_ptr<LonePage> weak = weak_from_this();
  // the page may be gone before the dialog is
  const auto setSheetOpen = callbacks_.setSheetOpen;
  setSheetOpen(true);
  sheet_ = dialog;
  try {
    co_await dialog.ShowAsync();
  } catch (const winrt::hresult_error& e) {
    LogWarn("sidecar: a question did not show: {}", winrt::to_string(e.message()));
  }
  if (const auto self = weak.lock()) self->sheet_ = nullptr;
  setSheetOpen(false);
}

}  // namespace urnw::sidecar
