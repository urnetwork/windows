// T67 and T3: a machine the person starts, inside the plans' sheet: its name and kind, who
// runs it and for how much, and then the terms this device answered, which the sheet's
// button starts and nothing else.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Plans.h"

namespace urnw::sidecar::compute {

struct EnclaveLink {
  std::function<void(std::function<void(const Plans::Controller&)> act)> act;
  // a cloud account of the person's own, which has its own setup
  std::function<void()> openCloud;
  // why the person is here and not done with one tap (Plans::enclaveWhy)
  std::string why;
};

// `now` has a launch.
void AddEnclave(std::vector<kit::Item>& items, const Plans::Snapshot& now, const EnclaveLink& link);
// What a button that accepts those terms agrees to (Shell/ReadThrough.h): another holder is
// read again.
std::string TermsKey(const urnet::SidecarComputeLaunch& launch);

}  // namespace urnw::sidecar::compute
