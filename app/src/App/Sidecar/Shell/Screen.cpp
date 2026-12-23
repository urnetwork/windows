// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/Screen.h"

#include "ClientEvents.h"
#include "PageContext.h"
#include "ReengageInApp.h"
#include "Sidecar/Core/StateWords.h"

namespace urnw::sidecar {

using pages::Loc;

Zone LocalZone() { return {LocalTimeZoneId(), ReengageUtcOffsetSeconds()}; }

Screen::Screen(const ScreenContext& context, const kit::hstring& title)
    : context_(context), column_(kit::Column::Make()), hostState_(kit::Column::Make()) {
  page_.SetTitle(title);
  body_ = column_->root();
  generation_ = host().generation();
  ShowHostState();
}

Screen::~Screen() = default;

void Screen::SetCanGoBack(bool can) { page_.SetBack(can ? context_.back : std::function<void()>{}); }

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
  body_ = body;
  ShowHostState();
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
    hostState_->Show(HostStateItems(host(), [this] {
      Ask({.title = Loc("ur_restart_title"),
           .text = Loc("ur_restart_text"),
           .action = {.label = Loc("ur_restart"),
                      .run = [host = &host()] { host->Do("restart"); },
                      .danger = true}});
    }));
  }
  page_.SetCovered(covered);
  page_.SetBody(covered ? hostState_->root() : body_);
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
