// The domains that this device sends mail to although their mail server can't be
// authenticated: the person allows one for some days under a message that wasn't sent there
// (B12), and the mail settings (B21) list what is allowed and end it. Allowing waits for the
// person's approval as sending does, and is pressed again after it. Ending takes a right
// away, so it asks nothing.
//
// Whom the person writes to is theirs: no domain is in a log.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Areas/Burner/BurnerParts.h"

namespace urnw::sidecar::burner {

using AllowedMail = urnet::SidecarMailAllowedViewController;
using AllowedSnapshot = urnet::SidecarMailAllowedSnapshot;
using AllowedDomain = urnet::SidecarMailAllowedDomain;
using AllowedHolder = ControllerHolder<AllowedMail, AllowedSnapshot>;

ReadWords AllowedWords();
// The list in the mail settings; nothing while it is read and where there is none. `state`
// stands where it couldn't be read, so that this never reads as none.
void AddAllowedDomains(std::vector<kit::Item>& items, const AllowedSnapshot& now, kit::Item state,
                       std::function<void(const std::string& domain)> end);
// Whether mail goes to `domain` now.
bool IsAllowed(const std::optional<AllowedSnapshot>& now, const std::string& domain);

// The question for one domain, with for how long. It is open from Open until the domain is
// allowed or the person leaves it, and what was asked for goes on without it.
class AllowDomainSheet {
 public:
  // For how many days, and when each would end.
  using Ends = std::array<int64_t, 3>;

  void Open(const std::string& domain);
  bool isOpen() const { return !domain_.empty(); }
  void SetEnds(const Ends& ends) { ends_ = ends; }
  // `allow` sends the choice.
  void Draw(const kit::FrameworkElement& over, const ScreenContext& context, const std::optional<AllowedSnapshot>& now,
            std::function<void(const std::string& domain, int64_t days)> allow);

 private:
  std::string domain_;
  int64_t days_ = urnet::SidecarMailAllowWeek;
  Ends ends_{};
  // draws it again as the days are chosen
  std::function<void()> redraw_;
  SheetSlot slot_;
};

// What the ends are asked with, off the UI thread.
AllowDomainSheet::Ends EndsOf(const AllowedMail& mail);

}  // namespace urnw::sidecar::burner
