// Where the calls to a model leave from (T24): for every company or for one, the ways
// there are, what the company sees with each, and why one can't be chosen.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

// The route "T24", with ArgumentOf({provider, away}): "" for every provider, and the way
// a call just found that it could not take, as the run names it. A third id, "key", says
// that the provider is one of the person's own keys: it has no choice of company. And the
// previews.
void AddExits(Areas& areas);

}  // namespace urnw::sidecar::bot
