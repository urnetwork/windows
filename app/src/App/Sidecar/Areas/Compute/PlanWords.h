// The words of the compute plans and their payments, for the ids the sdk gives
// (sidecar_compute_plans*.go). A charge is never told as a read that failed, and a sheet
// the person closed is never told as a fault.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>

#include "PageContext.h"
#include "Sidecar/Shell/Words.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::compute {

using pages::Loc;
using winrt::hstring;

// An amount whole, to the last digit that counts, inside a sentence and alone.
std::wstring ExactIn(int64_t nanoUsd);
hstring ExactText(int64_t nanoUsd);
// "$5.00 a month"
hstring PerMonth(int64_t nanoUsd);
// "$0.12/h"
hstring PerHour(int64_t nanoUsd);
// Credits as the dollars they are.
int64_t NanoOfCredits(int64_t credits);

// What is said of a payment: first whether it took money, then why it stands there.
struct PlanSays {
  hstring money;
  hstring why;
};
PlanSays SaysOf(const urnet::SidecarComputePurchase& purchase);
// Why a payment, a request or a launch didn't go on; `other` for an id without words.
hstring ErrorWords(const std::string& errorId, const hstring& other);
// Why the button is off, "" for a reason that the sheet says already.
hstring ReasonWords(const std::string& reason);
// What a plan bought here does to the one another store bills.
hstring TakesOverWords(const urnet::SidecarComputeOtherPlan& plan);
// Where a plan is changed or ended, "" for a market without words.
hstring MarketWords(const std::string& market);
hstring ProRenewalWords(const urnet::SidecarComputeProRenewal& renewal);
// What a plan's row says of its price: only Community is free, and a price that the
// service did not say is not 0.
hstring PriceWords(const urnet::SidecarComputePlanRow& plan);
// The storage with URnetwork that a plan includes without credit, "" for none and where the
// service doesn't say. On the Team plan each paid seat adds it.
hstring IncludedStorageWords(const urnet::SidecarComputePlanRow& plan);
hstring SeatStorageWords(int64_t byteCount);
// Its name, as the service gives it.
hstring PlanName(const urnet::SidecarComputePlanRow& plan);
// What a plan or credits are asked for, by the action that needs them.
hstring ForWords(const std::string& action);
// What a sheet's button says, with its price where it takes one.
hstring ButtonWords(const std::string& sheet, const urnet::SidecarComputeButton& button);

// ---- a machine to start ----

inline constexpr std::string_view kCathedral = "cathedral";
// Where the seller says it stands, "" where it doesn't.
hstring ClaimWords(const std::string& region);
// What whoever holds the machine could do.
hstring HolderWords(const std::string& provider);
// Why New enclave needs the form (urnet::SidecarBridgeForm*), "" where the form says it.
hstring EnclaveWhyWords(const std::string& whyFormId);
hstring CloudWords(const std::string& line);

}  // namespace urnw::sidecar::compute
