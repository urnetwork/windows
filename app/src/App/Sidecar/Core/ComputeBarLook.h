// What the compute balance's bar draws of the sdk's snapshot: the widths of its parts,
// and what stands where the amount goes. The sums, the shares and the states are the
// sdk's; nothing here adds, divides or rounds.
//
// Pure and header-only: tools/sidecar-core-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>

namespace urnw::sidecar {

struct ComputeBarLook {
  // in the amount's place
  enum class Figure { Loading, Amount, None };

  // false: nothing is drawn, and no room is kept
  bool shown = false;
  // the bar begins with the storage that the plan includes, which is used before any of
  // the balance
  bool storageShown = false;
  // what is stored may be more than what is included
  int64_t storageUsedByteCount = 0;
  int64_t storageIncludedByteCount = 0;
  // the parts' widths in their order, together the whole bar; all 0 for the empty track
  int64_t storageUsedPoints = 0;
  int64_t storageLeftPoints = 0;
  int64_t usedPoints = 0;
  int64_t setAsidePoints = 0;
  int64_t availablePoints = 0;
  Figure figure = Figure::None;
  // of Figure::Amount
  int64_t usedNanoUsd = 0;
  int64_t setAsideNanoUsd = 0;
  int64_t availableNanoUsd = 0;
  // the first day that Used counts, "" where that isn't known
  std::string sinceDay;
  // it couldn't be read, and a press may ask again
  bool canRetry = false;

  bool isBelowZero() const { return figure == Figure::Amount && availableNanoUsd < 0; }

  bool operator==(const ComputeBarLook&) const = default;
};

// `Snapshot` is the sdk's SidecarComputeBarSnapshot. Null before the first one, and for
// nobody signed in.
template <class Snapshot>
ComputeBarLook ComputeBarLookOf(const Snapshot* snapshot) {
  ComputeBarLook look;
  if (!snapshot || !snapshot->shown) return look;
  look.shown = true;
  if (!snapshot->read || snapshot->read->state == "loading") {
    look.figure = ComputeBarLook::Figure::Loading;
    return look;
  }
  look.canRetry = snapshot->read->can_retry;
  // someone who never bought any has nought, which is an answer and not a failure
  if (snapshot->read->state == "empty") {
    look.figure = ComputeBarLook::Figure::Amount;
    return look;
  }
  if (snapshot->read->state != "content") return look;
  look.figure = ComputeBarLook::Figure::Amount;
  if (snapshot->storage_shown) {
    look.storageShown = true;
    look.storageUsedByteCount = snapshot->storage_used_byte_count;
    look.storageIncludedByteCount = snapshot->storage_included_byte_count;
    look.storageUsedPoints = snapshot->storage_used_points;
    look.storageLeftPoints = snapshot->storage_left_points;
  }
  look.usedPoints = snapshot->used_points;
  look.setAsidePoints = snapshot->set_aside_points;
  look.availablePoints = snapshot->available_points;
  look.usedNanoUsd = snapshot->used_nano_usd;
  look.setAsideNanoUsd = snapshot->set_aside_nano_usd;
  look.availableNanoUsd = snapshot->available_nano_usd;
  look.sinceDay = snapshot->period_start_day;
  return look;
}

}  // namespace urnw::sidecar
