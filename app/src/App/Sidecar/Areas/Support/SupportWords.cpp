// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Support/SupportWords.h"

#include <chrono>
#include <optional>

#include "PageContext.h"
#include "Sidecar/Areas/Support/SupportRules.h"
#include "Sidecar/Shell/Words.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::support {

using pages::Loc;

namespace {

// The person's own day at `millis`.
std::optional<std::chrono::year_month_day> LocalDayOf(int64_t millis) {
  // 100 ns since 1601
  const int64_t ticks = (millis + 11'644'473'600'000) * 10'000;
  const FILETIME file{static_cast<DWORD>(ticks & 0xFFFFFFFF), static_cast<DWORD>(ticks >> 32)};
  SYSTEMTIME utc{};
  SYSTEMTIME local{};
  if (!::FileTimeToSystemTime(&file, &utc) || !::SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)) {
    return std::nullopt;
  }
  return std::chrono::year(local.wYear) / std::chrono::month(local.wMonth) / std::chrono::day(local.wDay);
}

int64_t NowMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
}

}  // namespace

hstring NumberText(const std::string& entry) { return entry.empty() ? hstring{} : winrt::to_hstring("#" + entry); }

hstring StatusWords(const std::string& status, const std::string& fixedVersion) {
  if (status == urnet::SidecarSupportStatusReceived) return Loc("support_status_received");
  if (status == urnet::SidecarSupportStatusInProgress) return Loc("support_status_in_progress");
  if (status == urnet::SidecarSupportStatusFixed) return Loc("support_status_fixed");
  if (status == urnet::SidecarSupportStatusFixedIn) {
    return Say("support_status_fixed_in", InSentence(fixedVersion));
  }
  if (status == urnet::SidecarSupportStatusFixedNext) return Loc("support_status_fixed_next");
  if (status == urnet::SidecarSupportStatusNotPlanned) return Loc("support_status_not_planned");
  if (status == urnet::SidecarSupportStatusClosed) return Loc("support_status_closed");
  return {};
}

kit::Tone StatusTone(const std::string& status) {
  if (status.starts_with(urnet::SidecarSupportStatusFixed)) return kit::Tone::Good;
  if (status == urnet::SidecarSupportStatusReceived || status == urnet::SidecarSupportStatusInProgress) {
    return kit::Tone::Info;
  }
  return kit::Tone::Neutral;
}

hstring SenderWords(const std::string& sender) {
  if (sender == urnet::SidecarSupportSenderSupport) return Loc("support_urnetwork");
  if (sender == urnet::SidecarSupportSenderAgent) return Loc("support_sent_by_agent");
  if (sender == urnet::SidecarSupportSenderAgentApproved) return Loc("support_sent_by_agent_approved");
  if (sender == urnet::SidecarSupportSenderAutomatic) return Loc("support_sent_automatically");
  return {};
}

hstring ClosedWords(const std::string& reason) {
  if (reason == urnet::SidecarSupportClosedByNetwork) return Loc("support_refused_off");
  if (reason == urnet::SidecarSupportClosedPaused) return Loc("support_refused_paused");
  return {};
}

hstring RefusalWords(const std::string& refusal) {
  if (refusal.empty()) return {};
  if (refusal == urnet::SidecarSupportRefusedOff) return Loc("support_refused_off");
  if (refusal == urnet::SidecarSupportRefusedPaused) return Loc("support_refused_paused");
  if (refusal == urnet::SidecarSupportRefusedRate) return Loc("support_refused_rate");
  if (refusal == urnet::SidecarSupportRefusedQueueFull) return Loc("support_refused_queue");
  if (refusal == urnet::SidecarSupportRefusedTooLong) return Loc("support_refused_long");
  if (refusal == urnet::SidecarSupportRefusedHiddenText) return Loc("support_refused_hidden");
  if (refusal == urnet::SidecarSupportRefusedFile) return Loc("support_image_refused");
  if (refusal == urnet::SidecarSupportRefusedNotFound) return Loc("support_refused_not_found");
  if (refusal == urnet::SidecarSupportRefusedNoHost || refusal == urnet::SidecarSupportRefusedRelease) {
    return Loc("support_not_open");
  }
  // it may have gone, so the person looks before sending again
  if (refusal == urnet::SidecarSupportRefusedUnknown) return Loc("support_unreadable");
  return Loc("support_refused");
}

hstring DayWords(int64_t atMillis) {
  if (atMillis <= 0) return {};
  const auto at = LocalDayOf(atMillis);
  const auto today = LocalDayOf(NowMillis());
  if (at && today) {
    switch (DayNameOf(*at, *today)) {
      case DayName::Today:
        return Loc("burner_today");
      case DayName::Yesterday:
        return Loc("burner_yesterday");
      case DayName::Date:
        break;
    }
  }
  return DayText(atMillis);
}

}  // namespace urnw::sidecar::support
