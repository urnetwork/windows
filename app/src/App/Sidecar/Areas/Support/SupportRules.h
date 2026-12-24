// The rules of Support's screens that need neither Windows nor the sdk
// (tools/sidecar-support-tests.cpp).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string_view>

namespace urnw::sidecar::support {

// ---- the day over a message ----------------------------------------------------

enum class DayName { Today, Yesterday, Date };

// Both days are the person's own. A day still to come, as from a clock that is
// behind, has its date.
inline DayName DayNameOf(std::chrono::year_month_day at, std::chrono::year_month_day today) {
  const auto days = (std::chrono::sys_days(today) - std::chrono::sys_days(at)).count();
  return days == 0 ? DayName::Today : days == 1 ? DayName::Yesterday : DayName::Date;
}

// ---- the form, where there is no sidecar ----------------------------------------

// The key of the line over the form's field: what became of the last press, or why there
// can be none now. "" for nothing. The ids are the sdk's (SidecarSupportForm*); one that
// this app doesn't know is of a message that wasn't sent.
inline const char* FormWordsKey(std::string_view stateId, std::string_view errorId, bool offline) {
  // it may have arrived, which matters more than the network
  if (errorId == "unknown") return "feedback_send_outcome_unknown";
  if (offline) return "support_form_offline";
  if (!errorId.empty()) return "feedback_send_failed";
  return stateId == "sent" ? "sent_thanks_for_your_feedback" : "";
}

// ---- a picture -----------------------------------------------------------------

// The sdk checks every file against its own bounds (DESIGN-COMPUTE.md 28.7, 28.14);
// these keep it small, as Android's SupportImageSettings.
struct ImageSettings {
  // one picture as it is sent; the sdk takes 10 MiB
  uint64_t maxByteCount = 2 * 1024 * 1024;
  // its longest side, so a screen stays readable
  uint32_t maxEdgePixelCount = 3200;
  // tried in order where the PNG is too large
  float jpegQualities[3] = {0.92f, 0.80f, 0.65f};
};

struct ImageSize {
  uint32_t width = 0;
  uint32_t height = 0;

  bool operator==(const ImageSize&) const = default;
};

// The size of a picture whose longest side is `maxEdge` at most; never larger than it
// is.
inline ImageSize ScaledTo(ImageSize size, uint32_t maxEdge) {
  const uint32_t edge = std::max(size.width, size.height);
  if (edge <= maxEdge || edge == 0) return size;
  const auto scaled = [&](uint32_t side) {
    return std::max<uint32_t>(1, static_cast<uint32_t>(static_cast<uint64_t>(side) * maxEdge / edge));
  };
  return {scaled(size.width), scaled(size.height)};
}

}  // namespace urnw::sidecar::support
