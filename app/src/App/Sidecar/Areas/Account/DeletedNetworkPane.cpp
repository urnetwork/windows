// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/DeletedNetworkPane.h"

#include "Sidecar/Areas/Account/DeletedNetworkScreen.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarDeletedNetworkViewController;

// The page leads nowhere and opens no sheet.
ScreenContext ContextOf(SidecarHost& host) {
  return {.host = host,
          .route = {},
          .open = [](Route) {},
          .follow = [](Section, std::vector<Route>) {},
          .back = [] {},
          .show = [](const winrt::Microsoft::UI::Xaml::Controls::ContentDialog&) { return false; },
          .tell = [](const winrt::hstring&) {},
          .developer = [] { return false; },
          .secret = [] {},
          .plans = nullptr};
}

}  // namespace

DeletedNetworkPane::DeletedNetworkPane(SidecarHost& host, std::function<void()> onShows)
    : host_(host),
      onShows_(std::move(onShows)),
      screen_(std::make_shared<DeletedNetworkScreen>(
          ContextOf(host),
          DeletedNetworkScreen::Acts{
              .erase = [this](const std::string& key) {
                holder_.Act([key](const Controller& controller) { controller.erase(key); });
              },
              .dismiss = [this](const std::string& key) {
                holder_.Act([key](const Controller& controller) { controller.dismiss(key); });
              }})),
      holder_(host.MakeLoops(), [this](const auto& snapshot) { Draw(snapshot.get()); }) {
  root().Visibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
}

DeletedNetworkPane::~DeletedNetworkPane() = default;

kit::FrameworkElement DeletedNetworkPane::root() const { return screen_->root(); }

void DeletedNetworkPane::SetSignedOut(bool signedOut) {
  if (signedOut_ == signedOut) return;
  signedOut_ = signedOut;
  if (signedOut) {
    holder_.Open(host_.DeletedNetworkOpener());
  } else {
    holder_.Close();
    SetShows(false);
  }
}

void DeletedNetworkPane::SetSight(const Sight& sight) {
  screen_->SetSight(sight);
  holder_.SetDrawing(DrawsIn(sight, /*showsSecret=*/false));
  holder_.SetShown(sight.shown);
}

void DeletedNetworkPane::Draw(const urnet::SidecarDeletedNetworkSnapshot* now) {
  const bool shows = now && now->state_id != urnet::SidecarDeletedNetworkNone;
  if (shows) screen_->Draw(*now);
  SetShows(shows);
}

void DeletedNetworkPane::SetShows(bool shows) {
  if (shows_ == shows) return;
  shows_ = shows;
  root().Visibility(shows ? winrt::Microsoft::UI::Xaml::Visibility::Visible
                          : winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
  onShows_();
  // the sign-in page left its place, and the keyboard with it
  if (shows) screen_->TakeFocus();
}

}  // namespace urnw::sidecar::account
