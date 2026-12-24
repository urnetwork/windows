// One disclosure whole, in the policy's own words and order: what it is about, what
// could be exposed, what stays private, and last which edition of it this is (sdk
// sidecar_disclosure_text.go). Never shortened.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar {

// After what is there, under keys of its own.
void AddDisclosure(std::vector<kit::Item>& items, const urnet::SidecarDisclosureText& text);

// Which text it is, with its wording and its language, for a button that agrees to it
// (Shell/ReadThrough.h): another one is read again.
std::string DisclosureKey(const urnet::SidecarDisclosureText& text);

// One for a preview.
urnet::SidecarDisclosureText SampleDisclosure();

}  // namespace urnw::sidecar
