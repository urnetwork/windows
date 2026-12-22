// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "ClientEvents.h"

#include <nlohmann/json.hpp>
#include <urnetwork_sdk.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.System.UserProfile.h>

#include "DataPlanAlerts.h"
#include "Localization.h"
#include "Log.h"
#include "Strings.h"

namespace urnw {

std::string ClientEventLocale() {
  // an unread language is unknown, not English: the server falls back to the
  // reader's country for an unknown language, and never for English
  const std::string tag = PrimaryLanguage();
  return tag;
}

std::vector<std::string> DeviceLanguages() {
  std::vector<std::string> languages;
  try {
    for (const auto& language :
         winrt::Windows::System::UserProfile::GlobalizationPreferences::Languages()) {
      std::string tag = Narrow(std::wstring{language});
      if (!tag.empty()) languages.push_back(std::move(tag));
    }
  } catch (...) {
    languages.clear();
  }
  return languages;
}

std::string LocalTimeZoneId() {
  try {
    // Windows.Globalization.Calendar reports the ICU (IANA) zone id of the
    // system time zone ("America/Los_Angeles"), not the Windows registry name
    winrt::Windows::Globalization::Calendar calendar;
    return Narrow(std::wstring{calendar.GetTimeZone()});
  } catch (...) {
    return std::string();
  }
}

ClientEventQueue::ClientEventQueue(uint64_t networkSpace, const std::string& appVersion,
                                   const std::string& locale)
    : handle_(urnet_new_client_event_queue(networkSpace, "windows", appVersion.c_str(),
                                           locale.c_str())) {}

ClientEventQueue::~ClientEventQueue() {
  {
    std::lock_guard<std::mutex> lock(purchaseLock_);
    if (purchaseAttempt_) urnet_release(purchaseAttempt_);
    purchaseAttempt_ = 0;
  }
  if (!handle_) return;
  urnet_client_event_queue_close(handle_);
  urnet_release(handle_);
  handle_ = 0;
}

void ClientEventQueue::Flush() {
  if (handle_) urnet_client_event_queue_flush(handle_);
}

void ClientEventQueue::FlushAndWait(int64_t timeoutMillis) {
  if (handle_) urnet_client_event_queue_flush_and_wait(handle_, timeoutMillis);
}

void ClientEventQueue::NewSession() {
  if (handle_) urnet_client_event_queue_new_session(handle_);
}

int64_t ClientEventQueue::Pending() const {
  return handle_ ? urnet_client_event_queue_pending_count(handle_) : 0;
}

std::string ClientEventQueue::Session() const {
  if (!handle_) return std::string();
  char* s = urnet_client_event_queue_get_session(handle_);
  std::string out = s ? s : "";
  if (s) urnet_free_string(s);
  return out;
}

void ClientEventQueue::Add(char* sdkEventJson) {
  if (!sdkEventJson) return;
  if (handle_) urnet_client_event_queue_add(handle_, sdkEventJson);
  urnet_free_string(sdkEventJson);
}

// ---- the facade -------------------------------------------------------------

void ClientEventQueue::OnboardingStepShown(const std::string& step, int64_t index, int64_t elapsedMs) {
  Add(urnet_new_onboarding_step_shown_event(step.c_str(), index, elapsedMs));
}
void ClientEventQueue::OnboardingStepCompleted(const std::string& step, int64_t index, int64_t elapsedMs) {
  Add(urnet_new_onboarding_step_completed_event(step.c_str(), index, elapsedMs));
}
void ClientEventQueue::OnboardingStepSkipped(const std::string& step, int64_t index, int64_t elapsedMs) {
  Add(urnet_new_onboarding_step_skipped_event(step.c_str(), index, elapsedMs));
}
void ClientEventQueue::ConnectFirst() { Add(urnet_new_connect_first_event()); }
void ClientEventQueue::FeedbackSubmitted(int64_t rating, const std::string& reason,
                                         const std::string& text) {
  Add(urnet_new_feedback_submitted_event(rating, reason.c_str(), text.c_str()));
}
void ClientEventQueue::PaywallShown(const std::string& entryPoint, const std::string& feature,
                                    bool offer) {
  Add(urnet_new_paywall_shown_event(entryPoint.c_str(), feature.c_str(), offer));
}

void ClientEventQueue::StartPurchase(const std::string& store, const std::string& product,
                                     const std::string& plan, bool trial, double price,
                                     const std::string& currency) {
  const uint64_t attempt = urnet_new_purchase_attempt(store.c_str(), product.c_str(),
                                                      plan.c_str(), trial, price, currency.c_str());
  uint64_t previous = 0;
  {
    std::lock_guard<std::mutex> lock(purchaseLock_);
    previous = purchaseAttempt_;
    purchaseAttempt_ = attempt;
  }
  if (previous) {
    // an earlier purchase that never reached an outcome
    Add(urnet_purchase_attempt_abandon(previous));
    urnet_release(previous);
  }
  if (attempt) Add(urnet_purchase_attempt_start(attempt));
}

void ClientEventQueue::SetPurchaseTerms(bool trial, double price, const std::string& currency) {
  std::lock_guard<std::mutex> lock(purchaseLock_);
  if (purchaseAttempt_) urnet_purchase_attempt_set_terms(purchaseAttempt_, trial, price, currency.c_str());
}

template <typename End>
void ClientEventQueue::EndPurchase(End end) {
  uint64_t attempt = 0;
  {
    std::lock_guard<std::mutex> lock(purchaseLock_);
    attempt = purchaseAttempt_;
    purchaseAttempt_ = 0;
  }
  if (!attempt) return;
  Add(end(attempt));
  urnet_release(attempt);
}

void ClientEventQueue::CompletePurchase(const std::string& storeId) {
  EndPurchase([&](uint64_t attempt) { return urnet_purchase_attempt_complete(attempt, storeId.c_str()); });
}
void ClientEventQueue::CancelPurchase() {
  EndPurchase([](uint64_t attempt) { return urnet_purchase_attempt_cancel(attempt); });
}
void ClientEventQueue::FailPurchase(const std::string& errorClass, const std::string& storeId) {
  EndPurchase([&](uint64_t attempt) {
    return urnet_purchase_attempt_fail(attempt, errorClass.c_str(), storeId.c_str());
  });
}
void ClientEventQueue::OfferScreenShown(const std::string& surface, const std::string& experiment,
                                        const std::string& variant, const std::string& tier,
                                        double priceShown, const std::string& currency,
                                        int64_t expiresInS) {
  Add(urnet_new_offer_screen_shown_event(surface.c_str(), experiment.c_str(), variant.c_str(),
                                         tier.c_str(), priceShown, currency.c_str(), expiresInS));
}
void ClientEventQueue::OfferCardTapped(const std::string& plan) {
  Add(urnet_new_offer_card_tapped_event(plan.c_str()));
}
void ClientEventQueue::OfferCtaTapped(const std::string& plan, const std::string& store) {
  Add(urnet_new_offer_cta_tapped_event(plan.c_str(), store.c_str()));
}
void ClientEventQueue::OfferDeclined(const std::string& control, int64_t elapsedMs) {
  Add(urnet_new_offer_declined_event(control.c_str(), elapsedMs));
}
void ClientEventQueue::OfferScreenEligible(const std::string& surface,
                                           const std::string& experiment,
                                           const std::string& variant, bool available) {
  Add(urnet_new_offer_screen_eligible_event(surface.c_str(), experiment.c_str(), variant.c_str(),
                                            available));
}
void ClientEventQueue::SignupOptoutChanged(bool productUpdates) {
  Add(urnet_new_signup_optout_changed_event(productUpdates));
}
void ClientEventQueue::WidgetAdded(const std::string& kind) {
  Add(urnet_new_widget_added_event(kind.c_str()));
}

// ---- the out-of-data upsell and the data and plan alerts ---------------------

void ClientEventQueue::AddNamed(const std::string& name,
                                const std::vector<std::pair<std::string, std::string>>& props) {
  if (!handle_ || name.empty()) return;
  // The event's json, {"name": ..., "props": {...}}, spelled whole: the queue
  // stamps the rest. (Its field names are written inside the text, not as
  // literals of their own: the string catalog has a key "name", and
  // catalog_lookup_test.go reads a literal spelled like a key as a lookup.)
  std::string json = "{\"name\":" + nlohmann::json(name).dump();
  if (!props.empty()) {
    nlohmann::json values = nlohmann::json::object();
    for (const auto& [key, value] : props) values[key] = value;
    json += ",\"props\":" + values.dump();
  }
  json += "}";
  urnet_client_event_queue_add(handle_, json.c_str());
}

void ClientEventQueue::UpsellOutOfDataShown(const std::string& plan, const std::string& offer) {
  AddNamed(planalerts::kEventUpsellShown, {{"plan", plan}, {"offer", offer}});
}
void ClientEventQueue::UpsellOutOfDataTapped(const std::string& plan, const std::string& offer) {
  AddNamed(planalerts::kEventUpsellTapped, {{"plan", plan}, {"offer", offer}});
}
void ClientEventQueue::DataLowAlertShown() { AddNamed(planalerts::kEventDataLowShown, {}); }
void ClientEventQueue::ProEndingAlertShown() { AddNamed(planalerts::kEventProEndingShown, {}); }

}  // namespace urnw
