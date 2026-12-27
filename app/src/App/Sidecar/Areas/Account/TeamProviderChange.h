// What changes at a Team's identity provider, on its own page (TM8) and where an Owner
// repairs the sign-in alone (TeamRepairScreen.cpp): a provider's rows, and the sheet of
// one change of it.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::account {

// One provider with what may be done to it: an act that isn't offered is null.
// `several`: the Team has more than one, so the one that sign-ins go to says so.
struct ProviderActs {
  std::function<void()> renew;
  std::function<void()> remove;
};
void AddProvider(std::vector<kit::Row>& rows, const urnet::SidecarTeamProviderRow& provider, bool several,
                 bool required, ProviderActs acts);

// The person's role, and the day their access ended.
kit::hstring LateFacts(const urnet::SidecarTeamLatePerson& person, const kit::hstring& reason = {});

// Why a change of the sign-in wasn't done, "" for nothing in the way.
kit::hstring ProviderRefusedText(const urnet::SidecarTeamSignInChange& change);

// The sheet of the change that a controller holds open: a new client secret, a provider's
// removal, whether its sign-in is required, people let back in. Each is asked once, then
// what came of it. The new secret is kept nowhere but in its entry.
class ProviderChangeSheet {
 public:
  using Change = urnet::SidecarTeamSignInChange;
  struct Acts {
    std::function<void(int64_t id, std::string secret)> setSecret;
    std::function<void(int64_t id)> confirm;
    std::function<void(int64_t id)> close;
  };

  ProviderChangeSheet(const ScreenContext& context, Acts acts) : context_(context), acts_(std::move(acts)) {}
  // Null for none.
  void Show(const kit::FrameworkElement& over, const Change* change);
  // What the sheet has, for one that stands in another's place.
  SheetParts PartsOf(const Change& change);

 private:
  void AddAsked(SheetParts& parts, const Change& change, bool enabled);

  const ScreenContext context_;
  const Acts acts_;
  // moves when the secret has to be typed again
  int64_t secretFill_ = 1;
  int64_t shown_ = 0;
  bool hadSecret_ = false;
  // last, so it closes while what it draws still stands
  SheetSlot sheet_;
};

}  // namespace urnw::sidecar::account
