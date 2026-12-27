// The events an agent proposed and no linked calendar took: a card for each, under the call
// in the thread. Add opens the event in the person's calendar app, and there they save it.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Host/SidecarHost.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar {
class Areas;
}

namespace urnw::sidecar::bot {

class CalendarOffer {
 public:
  using Controller = urnet::SidecarCalendarOfferViewController;
  using Snapshot = urnet::SidecarCalendarOfferSnapshot;

  explicit CalendarOffer(SidecarHost& host);
  ~CalendarOffer();
  CalendarOffer(const CalendarOffer&) = delete;
  CalendarOffer& operator=(const CalendarOffer&) = delete;

  kit::FrameworkElement root() const { return cards_->root(); }
  // The offer of the row that is drawn, "" for none.
  void Set(const std::string& offer);
  void ShowSample(Snapshot sample);

 private:
  void Take(std::shared_ptr<const Snapshot> snapshot);
  void Draw();
  void AddEvent(std::vector<kit::Item>& items, const urnet::SidecarCalendarOfferEvent& event);
  // The card's file, written and opened once.
  void OpenFile();

  SidecarHost& host_;
  const std::shared_ptr<kit::Column> cards_ = kit::Column::MakeHead();
  std::string offer_;
  std::shared_ptr<const Snapshot> snapshot_;
  // the events whose notes are unfolded
  std::vector<std::string> open_;
  int64_t openedNumber_ = 0;
  // what comes back after the row went is for nobody
  const std::shared_ptr<bool> living_ = std::make_shared<bool>(true);
  // last, so it closes before what its callback uses
  ControllerHolder<Controller, Snapshot> holder_;
};

// The files of events that were opened before: at the start of the app.
void ClearCalendarFiles();

void AddCalendarOfferPreviews(Areas& areas);

}  // namespace urnw::sidecar::bot
