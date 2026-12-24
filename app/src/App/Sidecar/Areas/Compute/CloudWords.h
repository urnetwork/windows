// What the pages of the person's own cloud say of its clouds, machines, sizes and faults
// (DESIGN-UI.md CL1 to CL10).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::compute {

using kit::hstring;
using pages::Loc;

hstring CloudName(const std::string& cloud);
hstring CloudKindWords(const std::string& kind);
// What a kind's cloud can see of it.
hstring CloudSees(const std::string& kind, const std::string& cloud);
// An enclave's label, its holder and what that holder could do; "" for a plain machine.
hstring CloudLabel(const std::string& kind, const std::string& cloud, const std::string& confidential);
hstring CloudBills(const std::string& cloud);
// Where the person signs in to it, and who sees that.
hstring CloudSignIn(const std::string& cloud);
// "2 vCPU"; a size of another form as the cloud names it.
hstring CloudSize(const std::string& size);
hstring CloudDisk(int64_t gib);
hstring CloudMoney(int64_t micros);
// "$0.12 an hour · 23 ms"; "" for a region nobody compared.
hstring RegionFacts(const urnet::SidecarCloudRegion& region);
// How a machine stands, on a row that opens it where `goes`.
kit::End CloudStateEnd(const std::string& state, bool goes);
// Why an act or a machine failed: the app's words where it knows the fault, else the
// cloud's own.
hstring CloudErrorWords(const std::string& errorId, const std::string& text, const std::string& cloud);

int64_t DiskGibOf(const urnet::SidecarCloudMachine& machine);
// Where a machine is, how big, and about what it costs; its kind where no title says it.
kit::Facts CloudFacts(const urnet::SidecarCloudMachine& machine, bool saysKind);

// The disks to choose from, with the one that is set, and none smaller than `least`.
std::vector<int64_t> CloudDisks(int64_t set, int64_t least);

// A sheet with one row for each of a few choices; pressing one takes it.
struct CloudPick {
  std::string key;
  hstring words;
  hstring about;
  bool chosen = false;
};
SheetParts PickSheet(const hstring& title, const std::vector<CloudPick>& picks,
                     const std::function<void(const std::string& key)>& pick);
std::vector<CloudPick> SizePicks(const std::vector<std::string>& sizes, const std::string& chosen);
std::vector<CloudPick> DiskPicks(const std::vector<int64_t>& disks, int64_t chosen);

}  // namespace urnw::sidecar::compute
