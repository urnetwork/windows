// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Compute/CloudWords.h"

#include <algorithm>
#include <charconv>
#include <string_view>
#include <utility>

#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Core/CloudPartWords.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::compute {

using bot::CountIn;

namespace {

constexpr int64_t kGib = int64_t{1} << 30;
// what the cloud writes for one of them: 100 GiB is sold and billed as "100 GB"
constexpr int64_t kSoldGib = 1'000'000'000;
constexpr int64_t kNanosOfMicro = 1'000;
constexpr int64_t kDisks[] = {10, 20, 50, 100, 200, 500, 1024, 2048, 4096};

bool IsAmazon(const std::string& cloud) { return cloud == urnet::SidecarCloudAmazon; }

}  // namespace

hstring CloudName(const std::string& cloud) { return IsAmazon(cloud) ? Loc("cloud_aws") : Loc("cloud_google"); }

hstring CloudKindWords(const std::string& kind) {
  if (kind == urnet::SidecarCloudKindAgentsEnclave) return Loc("cloud_kind_agents_enclave");
  if (kind == urnet::SidecarCloudKindIndexerEnclave) return Loc("cloud_kind_indexer_enclave");
  return Loc("cloud_kind_indexer");
}

hstring CloudSees(const std::string& kind, const std::string& cloud) {
  return kind == urnet::SidecarCloudKindIndexer ? Say("cloud_sees_vm", InSentence(CloudName(cloud)))
                                                : Loc("cloud_sees_enclave");
}

hstring CloudLabel(const std::string& kind, const std::string& cloud, const std::string& confidential) {
  if (kind.empty() || kind == urnet::SidecarCloudKindIndexer) return {};
  if (IsAmazon(cloud)) return Loc("cloud_region_holder");
  if (confidential == "tdx") return Loc("cloud_label_tdx");
  if (confidential == "sev-snp") return Loc("cloud_label_sev_google");
  return {};
}

hstring CloudBills(const std::string& cloud) {
  return IsAmazon(cloud) ? Loc("cloud_aws_bills") : Loc("cloud_google_bills");
}

hstring CloudSignIn(const std::string& cloud) {
  return IsAmazon(cloud) ? Loc("cloud_aws_sign_in_console") : Loc("cloud_google_sign_in_stays");
}

hstring CloudSize(const std::string& size) {
  constexpr std::string_view kCpus = "cpu-";
  if (size.starts_with(kCpus)) {
    int64_t count = 0;
    const char* const end = size.data() + size.size();
    const auto read = std::from_chars(size.data() + kCpus.size(), end, count);
    if (read.ec == std::errc{} && read.ptr == end) return Say("cloud_size_cpus", CountIn(count));
  }
  return NameText(size);
}

hstring CloudDisk(int64_t gib) { return SizeText(gib * kSoldGib); }

hstring CloudMoney(int64_t micros) { return kit::MoneyText(micros * kNanosOfMicro, kit::MoneyForm::Balance); }

hstring RegionFacts(const urnet::SidecarCloudRegion& region) {
  if (region.hour_nano_usd == 0) return {};
  return FactsLine(
      {Say("cloud_region_hour", InSentence(kit::MoneyText(region.hour_nano_usd, kit::MoneyForm::Price))),
       Say("dns_lookup_latency", CountIn((region.round_trip_micros + 500) / 1000))});
}

kit::End CloudStateEnd(const std::string& state, bool goes) {
  const auto end = [goes](kit::Dot dot, const hstring& words) {
    return goes ? kit::End::Go(dot, words) : kit::End::Status(dot, words);
  };
  if (state == urnet::SidecarCloudMachineRunning) return end(kit::Dot::Good, Loc("bot_run_tool_running"));
  if (state == urnet::SidecarCloudMachineCreating) return end(kit::Dot::Working, Loc("cloud_state_creating"));
  if (state == urnet::SidecarCloudMachineStarting) return end(kit::Dot::Working, Loc("cloud_state_starting"));
  if (state == urnet::SidecarCloudMachineStopping) return end(kit::Dot::Working, Loc("cloud_state_stopping"));
  if (state == urnet::SidecarCloudMachineFailed) return end(kit::Dot::Failed, Loc("bot_work_step_failed"));
  if (state == urnet::SidecarCloudMachineEmptied) return end(kit::Dot::Idle, Loc("cloud_state_emptied"));
  if (state == urnet::SidecarCloudMachineDeleted) return end(kit::Dot::Idle, Loc("cloud_state_deleted"));
  return end(kit::Dot::Idle, Loc("bot_run_stopped"));
}

hstring CloudErrorWords(const std::string& errorId, const std::string& text, const std::string& cloud) {
  if (const CloudRefusal* const refusal = CloudRefusalOf(errorId)) {
    return refusal->namesCloud ? Say(refusal->word, InSentence(CloudName(cloud))) : Loc(refusal->word);
  }
  if (errorId == urnet::SidecarCloudErrorNotOffered) return Loc("cloud_error_not_offered");
  if (errorId == urnet::SidecarCloudErrorSignIn) return Loc("cloud_error_sign_in");
  if (errorId == urnet::SidecarCloudErrorSignInEnded) return Loc("cloud_error_sign_in_ended");
  if (errorId == urnet::SidecarCloudErrorOtherAccount) return Loc("cloud_error_other_account");
  if (errorId == urnet::SidecarCloudErrorUnchecked) return Loc("cloud_unchecked_title");
  if (errorId == urnet::SidecarCloudErrorOtherMember) return Loc("ur_other_sign_in");
  if (errorId == urnet::SidecarCloudErrorHoldsStore) return Loc("cloud_error_holds_store");
  if (errorId == urnet::SidecarCloudErrorReplaced) return Loc("sign_in_replaced");
  if (errorId == urnet::SidecarCloudErrorEnroll) return Loc("cloud_error_enroll");
  if (errorId == urnet::SidecarCloudErrorConsole) return Loc("cloud_error_console");
  if (errorId == urnet::SidecarCloudErrorRevokeFirst) return Loc("cloud_error_revoke_first");
  if (errorId == urnet::SidecarCloudErrorEvidence) return Loc("cloud_error_evidence");
  if (errorId == urnet::SidecarCloudErrorDenied) return Loc("cloud_error_denied");
  if (errorId == urnet::SidecarCloudErrorNoBrowser) return Loc("cloud_error_no_browser");
  if (errorId == urnet::SidecarCloudErrorTierOff) return Loc("model_tiers_enclave_off");
  if (errorId == urnet::SidecarCloudErrorDeviceLimit) return Loc("cloud_error_device_limit");
  if (errorId == urnet::SidecarCloudErrorAccessRemoved) {
    return Say("cloud_error_access_removed", InSentence(CloudName(cloud)));
  }
  return text.empty() ? Loc("storage_act_refused") : NameText(text);
}

int64_t DiskGibOf(const urnet::SidecarCloudMachine& machine) { return machine.disk_byte_count / kGib; }

kit::Facts CloudFacts(const urnet::SidecarCloudMachine& machine, bool saysKind) {
  kit::Facts facts;
  if (saysKind) facts.facts.push_back({CloudName(machine.cloud_id), CloudKindWords(machine.kind_id)});
  if (!machine.account_name.empty()) {
    facts.facts.push_back(
        {IsAmazon(machine.cloud_id) ? Loc("account") : Loc("cloud_project"), NameText(machine.account_name)});
  }
  if (!machine.region_id.empty()) facts.facts.push_back({Loc("cloud_region"), NameText(machine.region_id)});
  // of one whose machine and disk are deleted, neither is true any more
  if (machine.state_id == urnet::SidecarCloudMachineEmptied) return facts;
  if (!machine.size_id.empty()) {
    const int64_t disk = DiskGibOf(machine);
    facts.facts.push_back(
        {Loc("storage_move_size"), FactsLine({CloudSize(machine.size_id), disk == 0 ? hstring{} : CloudDisk(disk)})});
  }
  if (machine.monthly_micros != 0) {
    facts.facts.push_back(
        {Loc("cloud_cost"), Say("cloud_cost_month", InSentence(CloudMoney(machine.monthly_micros)))});
  }
  return facts;
}

std::vector<int64_t> CloudDisks(int64_t set, int64_t least) {
  std::vector<int64_t> disks(std::begin(kDisks), std::end(kDisks));
  disks.push_back(set);
  std::ranges::sort(disks);
  disks.erase(std::ranges::unique(disks).begin(), disks.end());
  std::erase_if(disks, [least](int64_t gib) { return gib < least || urnet::SidecarCloudDiskMaxGib < gib; });
  return disks;
}

SheetParts PickSheet(const hstring& title, const std::vector<CloudPick>& picks,
                     const std::function<void(const std::string& key)>& pick) {
  SheetParts sheet{.title = title};
  kit::Group group;
  for (const CloudPick& one : picks) {
    kit::Row row{.key = "pick-" + one.key, .title = one.words, .whole = true, .supporting = one.about};
    row.end = kit::End::Choice(one.chosen);
    row.press = [pick, key = one.key] { pick(key); };
    group.rows.push_back(std::move(row));
  }
  sheet.items.push_back({.key = "picks", .part = std::move(group)});
  return sheet;
}

std::vector<CloudPick> SizePicks(const std::vector<std::string>& sizes, const std::string& chosen) {
  std::vector<CloudPick> picks;
  for (const std::string& size : sizes) picks.push_back({size, CloudSize(size), {}, size == chosen});
  return picks;
}

std::vector<CloudPick> DiskPicks(const std::vector<int64_t>& disks, int64_t chosen) {
  std::vector<CloudPick> picks;
  for (const int64_t gib : disks) picks.push_back({std::to_string(gib), CloudDisk(gib), {}, gib == chosen});
  return picks;
}

}  // namespace urnw::sidecar::compute
