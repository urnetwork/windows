// What the two pages of one Go app have in common (T76, T73): its controller, the page's
// one button, why the last thing asked for wasn't done, and the sheets over them: what a
// file may do before it runs (T74), who may open its address (T75), where else to run it
// (T77) and what it may spend in a day.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

class GoAppPage : public ControllerScreen<urnet::SidecarGoAppViewController, urnet::SidecarGoAppSnapshot>,
                  protected Lives {
 public:
  using Controller = urnet::SidecarGoAppViewController;
  using Snapshot = urnet::SidecarGoAppSnapshot;

  void OpenController();

 protected:
  // The route's argument is the Go app's key, its folder, or a file in it.
  GoAppPage(const ScreenContext& context, const hstring& title);

  void Draw(const Snapshot* snapshot) final;
  // The next controller's versions begin again: none of them answers an amount sent to this one.
  void OnLeavingSidecar() override { budgetSentAt_.reset(); }
  // The page's parts, its menu and its button. `now` is null while there is nothing to show.
  virtual void AddParts(std::vector<kit::Item>& items, const Snapshot& now) = 0;
  virtual std::vector<kit::Action> MenuOf(const Snapshot& now) = 0;
  virtual kit::Action ActOf(const Snapshot& now) = 0;
  // Each snapshot once, before it is drawn: for the rows that come with it.
  virtual void Take(const Snapshot& now) { (void)now; }
  // Draws it again, for something that only this page knows.
  void Redraw();

  const Snapshot* now() const { return shown_ && HasContent(*shown_) ? &*shown_ : nullptr; }
  bool Makes(const char* act) const { return shown_ && shown_->making_id == act; }
  bool idle() const { return shown_ && shown_->making_id.empty(); }

  // ---- what both pages do ----
  kit::Action RunAction(const Snapshot& now);
  kit::Action BuildAction(const Snapshot& now);
  kit::Action BuildAgain();
  // "Rebuild", under a known hole of the file.
  kit::Item HoleItem(const Snapshot& now);
  // What a build does now, and how far it is where that is known. The app's compiler also
  // gets ready before anybody asked for a build: with Stop, and Build and Run stay.
  void AddPhase(std::vector<kit::Item>& items, const Snapshot& now);
  // Why no Go app can be built with this app, in the place of Build.
  static void AddCannotBuild(std::vector<kit::Item>& items, const Snapshot& now);
  // A file of the source in the editor (T44), at a line from 1, or 0 for none.
  void OpenFile(const std::string& address, int64_t line);

  void OpenPublish(const std::string& questionKey);
  void OpenBudget();
  void OpenPlaces(bool open);
  void Stop(const std::string& deviceId);

 private:
  std::string SheetNow() const;
  SheetParts SheetOf(const std::string& sheet);
  void LeftSheet(const std::string& sheet);
  void DrawSheet();
  // Why the act of this sheet wasn't done, over its button.
  void AddProblem(SheetParts& sheet, const char* act) const;
  const urnet::SidecarGoAppQuestion* PublishNow() const;

  SheetParts ReviewSheet(const urnet::SidecarGoAppReview& review);
  void AddReview(std::vector<kit::Item>& items, const urnet::SidecarGoAppReview& review);
  void AddChanges(std::vector<kit::Item>& items, const std::vector<urnet::SidecarGoAppChange>& changes);
  SheetParts PublishSheet(const urnet::SidecarGoAppQuestion& question);
  SheetParts PlacesSheet(const urnet::SidecarGoAppPlaces& places);
  void AddPlaces(SheetParts& sheet, const urnet::SidecarGoAppPlaces& places, const urnet::SidecarGoAppPlace* picked);
  SheetParts BudgetSheet();
  void SaveBudget();
  void EndBudget();

  std::optional<Snapshot> shown_;
  // the question whose sheet the person opened
  std::string publishing_;
  bool budgeting_ = false;
  std::string budget_;
  // the version that has what came of the amount, while one is on its way
  std::optional<int64_t> budgetSentAt_;
  PageAct act_;
  // last, so it closes while what it draws still stands
  OneSheet sheet_;
};

}  // namespace urnw::sidecar::bot
