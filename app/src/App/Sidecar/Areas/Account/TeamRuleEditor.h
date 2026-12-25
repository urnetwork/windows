// One rule of the Team's access policy being written (TM7): whom it is for, what it opens
// and with what. Each is chosen from what the Team has, or written as the policy writes
// it, on a sheet of its own; nobody has to type the policy's text.
//
// The sdk holds the rule and says what is wrong with it (sidecar_team_rules_editor.go).
// It is in no draft before Add or Done.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Sdk.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamReview.h"

namespace urnw::sidecar::account {

class TeamRuleEditor {
 public:
  using Controller = urnet::SidecarTeamRulesViewController;
  using Editor = urnet::SidecarTeamRuleEditor;

  explicit TeamRuleEditor(ActsOn<Controller> act) : act_(std::move(act)) {}

  kit::FrameworkElement root() const { return column_.root(); }
  // Draws the rule and the sheet that is open over it, in `over`'s window. The answer is
  // what the page's foot has.
  std::vector<kit::Action> Show(const kit::FrameworkElement& over, const ScreenContext& context,
                                const Editor& editor);
  // It is closed: its sheet too.
  void Close();

  // Whether leaving it loses something: an empty new rule doesn't.
  static bool LosesWork(const Editor& editor);

  // For a preview: the sheet of one field.
  void OpenField(const std::string& field) { open_ = field; }

 private:
  void AddFields(std::vector<kit::Item>& items, const Editor& editor);
  void AddTimes(std::vector<kit::Item>& items, const Editor& editor);
  void AddTexts(std::vector<kit::Item>& items, const Editor& editor);
  void Open(const std::string& field);
  void DrawSheet();
  void AddWays(std::vector<kit::Item>& items) const;
  void AddParts(std::vector<kit::Item>& items) const;
  void AddExpires(std::vector<kit::Item>& items);
  void AddAtMost(std::vector<kit::Item>& items);
  void CloseSheet();

  const ActsOn<Controller> act_;
  FootedColumn column_;
  Editor editor_;
  // moves with each rule that is opened. Another controller counts its ids from 1 again
  int64_t fill_ = 0;
  kit::FrameworkElement over_{nullptr};
  const ScreenContext* context_ = nullptr;
  // the field whose sheet is open, "" for none
  std::string open_;
  // last, so it closes while what it draws still stands
  SheetSlot sheet_;
};

}  // namespace urnw::sidecar::account
