// How a stored size is written: in the decimal units a disk is sold in and a cap is
// set in, so a cap of 50,000,000,000 bytes reads "50 GB" here as on the phone.
//
// Pure and header-only: tools/sidecar-storage-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cmath>
#include <cstdint>
#include <iterator>

namespace urnw::sidecar {

struct StoredSize {
  double value = 0;
  // no more than say something: "12.4 GB", "50 GB", "201 GB"
  int fractionDigits = 0;
  const wchar_t* unit = L"B";
};

inline StoredSize StoredSizeOf(int64_t byteCount) {
  static constexpr const wchar_t* kUnits[] = {L"B", L"kB", L"MB", L"GB", L"TB", L"PB"};
  double value = byteCount < 0 ? 0 : static_cast<double>(byteCount);
  size_t unit = 0;
  // what would be written as 1000 of a unit is one of the next
  while (999.5 <= value && unit + 1 < std::size(kUnits)) {
    value /= 1000;
    ++unit;
  }
  const double tenths = std::round(value * 10) / 10;
  const bool exact = unit == 0 || 100 <= tenths || tenths == std::floor(tenths);
  return {exact ? std::round(value) : tenths, exact ? 0 : 1, kUnits[unit]};
}

}  // namespace urnw::sidecar
