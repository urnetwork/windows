// The person's own AI plans (DESIGN-UI.md A6): ChatGPT, Grok and Google AI, and for the
// last the machines its Antigravity runs on (T61) beside it or over it. Under them the
// person's own provider keys (ProviderKeys.h).
//
// The route "A6": "" for the plans, "google" for the machines, or ArgumentOf({"key", key})
// for the page of a provider key, with "" where one is to be added.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar::bot {

void AddPlans(Areas& areas);

}  // namespace urnw::sidecar::bot
