// The person's own AI plans (DESIGN-UI.md A6): ChatGPT and Grok, each signed in to on this
// device alone. Under them the person's own provider keys (ProviderKeys.h).
//
// The route "A6": "" for the plans, or ArgumentOf({"key", key}) for the page of a provider
// key, with "" where one is to be added.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

void AddPlans(Areas& areas);

}  // namespace urnw::sidecar::bot
