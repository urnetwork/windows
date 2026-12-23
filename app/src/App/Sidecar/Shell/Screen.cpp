// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/Screen.h"

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>

#include "ClientEvents.h"
#include "PageContext.h"
#include "ReengageInApp.h"
#include "Sidecar/Core/StateWords.h"

namespace urnw::sidecar {

namespace xaml = winrt::Microsoft::UI::Xaml;
using pages::Loc;

Zone LocalZone() { return {LocalTimeZoneId(), ReengageUtcOffsetSeconds()}; }

Screen::Screen(const ScreenContext& context, const kit::hstring& title)
    : context_(context), column_(kit::Column::Make()), hostState_(kit::Column::Make()), title_(title) {
  page_.SetTitle(title);
  over_.Visibility(xaml::Visibility::Collapsed);
  pages_.Children().Append(first_);
  pages_.Children().Append(over_);
  first_.Child(column_->root());
  generation_ = host().generation();
  ShowHostState();
}

Screen::~Screen() = default;

void Screen::SetCanGoBack(bool can) {
  canGoBack_ = can;
  ShowBack();
}

void Screen::ShowBack() {
  if (!canGoBack_ && !closeInner_) {
    page_.SetBack({});
    return;
  }
  page_.SetBack([weak = weak_from_this(), back = context_.back] {
    const auto self = weak.lock();
    if ((!self || !self->GoBack()) && back) back();
  });
}

bool Screen::GoBack() {
  if (!closeInner_) return false;
  // its own copy: what it asks may close the page at once
  const std::function<void()> back = closeInner_;
  back();
  return true;
}

void Screen::SetTitle(const kit::hstring& title) {
  title_ = title;
  if (!closeInner_) page_.SetTitle(title);
}

void Screen::OpenInner(const kit::hstring& title, std::function<void()> back, const kit::FrameworkElement& body) {
  const bool opens = !closeInner_;
  closeInner_ = std::move(back);
  page_.SetTitle(title);
  if (body && inner_) DropInner();
  if (!body && !inner_) inner_ = kit::Column::Make();
  const kit::FrameworkElement shown = body ? body : inner_->root();
  if (over_.Child() != shown) over_.Child(shown);
  if (!opens) return;
  if (const auto xamlRoot = root().XamlRoot()) {
    openedFrom_ = xaml::Input::FocusManager::GetFocusedElement(xamlRoot).try_as<xaml::Controls::Control>();
  }
  over_.Visibility(xaml::Visibility::Visible);
  first_.Visibility(xaml::Visibility::Collapsed);
  ShowBack();
  if (shown_) page_.FocusTitle();
}

void Screen::ShowInner(std::vector<kit::Item> items) {
  if (inner_) inner_->Show(std::move(items));
}

void Screen::CloseInner() {
  if (!closeInner_) return;
  closeInner_ = nullptr;
  page_.SetTitle(title_);
  first_.Visibility(xaml::Visibility::Visible);
  over_.Visibility(xaml::Visibility::Collapsed);
  over_.Child(nullptr);
  DropInner();
  ShowBack();
  const auto from = std::exchange(openedFrom_, {}).get();
  if (shown_ && (!from || !from.Focus(xaml::FocusState::Programmatic))) page_.FocusTitle();
}

void Screen::DropInner() {
  if (!inner_) return;
  // what closed it may be a button of its own, still in its handler
  root().DispatcherQueue().TryEnqueue([closed = std::exchange(inner_, nullptr)] {});
}

void Screen::SetShown(bool shown) {
  if (shown_ == shown) return;
  shown_ = shown;
  for (const auto& held : held_) held->SetShown(shown);
}

void Screen::OnHost() {
  if (generation_ != host().generation()) {
    generation_ = host().generation();
    for (const auto& held : held_) held->Attach(host().attached());
  }
  ShowHostState();
  OnShell();
}

bool Screen::FocusRow(const Route& closed) {
  return (!closed.argument.empty() && column_->Focus(closed.argument)) || column_->Focus(closed.screen);
}

void Screen::SetBody(const kit::FrameworkElement& body) {
  first_.Child(body);
}

void Screen::ShowsWithoutSidecar() {
  needsSidecar_ = false;
  ShowHostState();
}

void Screen::Ask(kit::Question question) {
  question.action.run = [weak = weak_from_this(), run = std::move(question.action.run)] {
    if (weak.lock() && run) run();
  };
  context_.show(kit::MakeQuestion(root().XamlRoot(), question));
}

void Screen::Copy(const kit::hstring& text, bool secret) {
  if (kit::Copy(text, secret)) context_.tell(Loc("copied"));
}

void Screen::ShowHostState() {
  const bool covered = needsSidecar_ && !host().attached();
  if (covered) {
    // its controller is gone, and nothing would answer its Back
    CloseInner();
    hostState_->Show(HostStateItems(host(), [this] {
      Ask({.title = Loc("ur_restart_title"),
           .text = Loc("ur_restart_text"),
           .action = {.label = Loc("ur_restart"),
                      .run = [host = &host()] { host->Do("restart"); },
                      .danger = true}});
    }));
  }
  page_.SetCovered(covered);
  page_.SetBody(covered ? hostState_->root() : pages_);
}

std::vector<kit::Item> HostStateItems(SidecarHost& host, std::function<void()> restart) {
  const DesktopDaemon::View& daemon = host.daemon();
  kit::Read read;
  // the first look has said nothing yet: a placeholder, as for any first read
  if (daemon.state != "starting" || !daemon.busyId.empty()) {
    read.view.body = ReadBody::Message;
    read.view.message = Localized(DaemonWordsKey(daemon.reasonId, daemon.actionId, daemon.busyId));
    if (const char* label = DaemonActionKey(daemon.actionId)) {
      read.action = kit::Action{
          .label = Loc(label),
          .run = daemon.actionId == "restart"
                     ? std::move(restart)
                     : [&host, actionId = daemon.actionId] { host.Do(actionId); },
          .busy = !daemon.busyId.empty()};
    }
  }
  std::vector<kit::Item> items{{.key = "daemon", .part = std::move(read)}};
  if (const char* error = DaemonActionErrorKey(daemon.actionErrorId)) {
    items.push_back({.key = "daemon-error", .part = kit::Note{Loc(error)}});
  }
  return items;
}

}  // namespace urnw::sidecar
