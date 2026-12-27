// The person's own changes to the Team's access policy, which wait in one draft for all
// of its pages: what stands over a page's foot while there are some, and the sheet that
// says what a save does before anybody presses Save.
//
// The sdk works out who gains and who loses what (sidecar_team_rules_change.go). The page
// only draws it, and Save waits until all of it was on the screen.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Sdk.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {

// Why the person can't change the policy here, "" where nothing is said about it: also for
// a Team without a policy of its own, whose page offers one.
kit::hstring PolicyEditReason(const std::string& id);

// A page's own controller: the pages of the rules and of a group's people ask theirs for
// the same things by the same names.
template <class Controller>
using ActsOn = std::function<void(std::function<void(const Controller&)>)>;

struct DraftActs {
  // asks first
  std::function<void()> discard;
  std::function<void()> review;
};

// A page's body with the words of the draft over the page's own foot.
class DraftBody {
 public:
  explicit DraftBody(const kit::FrameworkElement& scrolls) : body_(scrolls) {}
  kit::FrameworkElement root() const { return body_.root(); }
  // What the page's foot has: nothing without a draft.
  std::vector<kit::Action> Show(const std::optional<urnet::SidecarTeamRulesDraftState>& draft, const DraftActs& acts);

 private:
  const std::shared_ptr<kit::Column> words_ = kit::Column::MakeHead();
  FootedBody body_;
};

// Before the draft goes: nothing of it is kept.
kit::Question DiscardQuestion(std::function<void()> discard);

// What a review can ask for.
struct ReviewActs {
  std::function<void(int64_t id)> confirm;
  std::function<void(int64_t id)> close;
  std::function<void(int64_t id, bool understood)> understood;
  std::function<void(int64_t id, const std::string& key)> removeCheck;
  std::function<void(int64_t id)> dropDeparted;
};
template <class Controller>
ReviewActs ReviewActsOf(const ActsOn<Controller>& act) {
  return {.confirm = [act](int64_t id) { act([id](const Controller& c) { c.confirmChange(id); }); },
          .close = [act](int64_t id) { act([id](const Controller& c) { c.closeChange(id); }); },
          .understood = [act](int64_t id, bool on) {
            act([id, on](const Controller& c) { c.setChangeUnderstood(id, on); });
          },
          .removeCheck = [act](int64_t id, const std::string& key) {
            act([id, key](const Controller& c) { c.removeCheck(id, key); });
          },
          .dropDeparted = [act](int64_t id) { act([id](const Controller& c) { c.dropDeparted(id); }); }};
}

// What to think of twice before a change, as the sdk has it, and the person's yes to it
// where one of them is hard.
using Warnings = std::optional<urnet::SidecarTeamRulesWarningList>;
struct Understood {
  bool needed = false;
  bool is = false;
  bool enabled = true;
  std::function<void(bool on)> set;
};
void AddWarnings(std::vector<kit::Item>& items, const Warnings& warnings, Understood understood);
// Whether this app has words for all of them: nobody agrees to one that it hasn't.
bool SaysWarnings(const Warnings& warnings);

// What a change does to the addresses of the Team's devices, which follow their roles.
// Nothing where it does nothing.
void AddAddresses(std::vector<kit::Item>& items, const std::optional<urnet::SidecarTeamAddressMoves>& moves);
// Whether this app has words for that too.
bool SaysAddresses(const std::optional<urnet::SidecarTeamAddressMoves>& moves);

// The sheet of a change of the access policy, and what came of it.
SheetParts ReviewSheet(const urnet::SidecarTeamRulesChange& change, const ReviewActs& acts);

}  // namespace urnw::sidecar::account
