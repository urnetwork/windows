// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Burner/ComposeWords.h"

#include <string>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Shell/LimitWords.h"
#include "Sidecar/Shell/Words.h"
#include "StatsFormat.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

std::wstring DelayText(int64_t hours, int64_t minutes) {
  const std::wstring minuteText{CountText(minutes)};
  if (hours == 0) return std::wstring{Say("provider_connected_duration_minutes", minuteText)};
  return std::wstring{Say("provider_connected_duration_hours", std::wstring{CountText(hours)}, minuteText)};
}

std::wstring Size(const std::optional<urnet::SidecarMailSize>& size) { return std::wstring{MailSizeText(size)}; }

}  // namespace

Said SendLineText(const urnet::SidecarMailSendLine& line) {
  const std::wstring domain = InSentence(line.domain);
  if (line.kind == urnet::SidecarMailSendLineTooLarge) {
    return {Say("burner_check_too_large", domain, Size(line.cap), Size(line.size)), kit::Tone::Danger};
  }
  if (line.kind == urnet::SidecarMailSendLineMaybeLarge) {
    return {Say("burner_check_maybe_large", domain, Size(line.cap), Size(line.size)), kit::Tone::Caution};
  }
  // sending it takes more data than its own size
  if (line.kind == urnet::SidecarMailSendLineUpload) return {Say("burner_check_upload", domain, Size(line.size))};
  return {Say("burner_check_slow", domain, DelayText(line.delay_hour_count, line.delay_minute_count))};
}

Said OutcomeText(const urnet::SidecarMailSentDomain& domain) {
  const std::wstring name = InSentence(domain.domain);
  const std::string& outcome = domain.outcome;
  // not an answer of the domain's server
  if (domain.limit) {
    return {LimitText(domain.limit),
            outcome == urnet::SidecarMailOutcomeDeferred ? kit::Tone::Caution : kit::Tone::Danger};
  }
  if (outcome == urnet::SidecarMailOutcomeSent) return {Loc("burner_state_sent"), kit::Tone::Good};
  if (outcome == urnet::SidecarMailOutcomeQueued) return {Loc("burner_outcome_queued"), kit::Tone::Caution};
  if (outcome == urnet::SidecarMailOutcomeQueuedNeedsComputer) {
    return {Loc("burner_outcome_queued_needs_computer"), kit::Tone::Caution};
  }
  if (outcome == urnet::SidecarMailOutcomeQueuedUnknown) {
    return {Loc("burner_outcome_queued_unknown"), kit::Tone::Caution};
  }
  // it may have arrived: never said to have failed
  if (outcome == urnet::SidecarMailOutcomeUnconfirmed) {
    return {Say("burner_outcome_unconfirmed", name), kit::Tone::Caution};
  }
  if (outcome == urnet::SidecarMailOutcomeCancelled) return {Loc("burner_outcome_cancelled")};
  if (outcome == urnet::SidecarMailOutcomeDeferred) {
    return {domain.retry_at_millis == 0
                ? Loc("burner_state_on_way")
                : Say("burner_outcome_deferred", InSentence(MomentText(domain.retry_at_millis))),
            kit::Tone::Caution};
  }
  if (outcome == urnet::SidecarMailOutcomeTooLarge) {
    return {domain.size && domain.cap ? Say("burner_check_too_large", name, Size(domain.cap), Size(domain.size))
                                      : Say("burner_outcome_too_large", name),
            kit::Tone::Danger};
  }
  if (outcome == urnet::SidecarMailOutcomeRefused) {
    return {0 < domain.reply_code ? Say("burner_outcome_refused", name, std::to_wstring(domain.reply_code))
                                  : Say("burner_outcome_refused_plain", name),
            kit::Tone::Danger};
  }
  if (outcome == urnet::SidecarMailOutcomeTlsRefused) return {Say("burner_outcome_tls", name), kit::Tone::Danger};
  if (outcome == urnet::SidecarMailOutcomeFailed) return {Say("burner_outcome_failed", name), kit::Tone::Danger};
  return {Loc("burner_outcome_unknown")};
}

hstring SendRefusalText(std::string_view errorId) {
  if (errorId == "MAIL_NO_MAILBOX") return Loc("burner_no_from");
  if (errorId == "MAIL_INVALID" || errorId == "MAIL_REFUSED") return Loc("burner_check_message_refused");
  // one of its files isn't here as it was attached, and nothing went
  if (errorId == urnet::SidecarMailErrorFiles) return Loc("burner_attach_not_sent");
  return Loc("burner_unavailable");
}

}  // namespace urnw::sidecar::burner
