// The app-wide client event queue: the one place the desktop app records the
// product events the onboarding optimization loop reads (POST /client/events,
// a closed schema the server validates). The Linux ClientEvents.hpp, ported.
//
// The SDK owns both the schema and the queue. Every event is built by an SDK
// constructor (urnet_new_*_event, which returns the event as JSON with its
// props) and handed to the SDK's ClientEventQueue over the C ABI
// (urnet_client_event_queue_add), which fills the envelope (at, platform,
// app_version, locale, session), persists the pending events in the network
// space, batches them to the server and retries. Nothing here assembles an
// event by hand, so the desktop cannot drift from the other apps; the typed
// hpp wrapper (ClientEventQueue::add(ClientEvent)) is deliberately not used
// because the typed ClientEvent carries no props.
//
// Threading: the facade may be called from any thread; the SDK queue is
// thread-safe on its own.
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace urnw {

class ClientEventQueue {
 public:
  // networkSpace: the SDK network space's C handle (the queue sends through
  // its Api, so a session's jwt applies).
  ClientEventQueue(uint64_t networkSpace, const std::string& appVersion, const std::string& locale);
  ~ClientEventQueue();

  ClientEventQueue(const ClientEventQueue&) = delete;
  ClientEventQueue& operator=(const ClientEventQueue&) = delete;

  // Sends what is pending now (window hide, logout, quit).
  void Flush();
  // Sends and waits for the batch, bounded (quit).
  void FlushAndWait(int64_t timeoutMillis);
  // A new session id for the events that follow (launch, sign-in).
  void NewSession();
  int64_t Pending() const;
  std::string Session() const;
  // The SDK queue's C handle, for an SDK object that records its own events
  // into this queue (ReengageInApp.h); valid for as long as this object.
  uint64_t Handle() const { return handle_; }

  // ---- the facade: one method per SDK event constructor -------------------
  void OnboardingStepShown(const std::string& step, int64_t index, int64_t elapsedMs);
  void OnboardingStepCompleted(const std::string& step, int64_t index, int64_t elapsedMs);
  void OnboardingStepSkipped(const std::string& step, int64_t index, int64_t elapsedMs);
  void ConnectFirst();
  void FeedbackSubmitted(int64_t rating, const std::string& reason, const std::string& text);
  // paywall.shown: a surface that sells Pro was presented, opened from
  // entryPoint (URNET_PAYWALL_ENTRY_POINT_*), about feature for a feature
  // gate (URNET_PAYWALL_FEATURE_*), with the welcome offer on it or not.
  // Once per presentation: the caller guards it.
  void PaywallShown(const std::string& entryPoint, const std::string& feature, bool offer);

  // ---- the purchase attempt (the sdk's PurchaseAttempt) -------------------
  // One purchase at a time: its purchase.started, then exactly one end, all
  // with the attempt's purchase_id; the sdk builds nothing for a second end
  // or an end with no attempt. StartPurchase first ends the attempt an earlier
  // purchase left open as abandoned, so every start gets its end.
  void StartPurchase(const std::string& store, const std::string& product,
                     const std::string& plan, bool trial, double price,
                     const std::string& currency);
  // What the store will actually charge, once it says so: the end carries it.
  void SetPurchaseTerms(bool trial, double price, const std::string& currency);
  // storeId: the store's id of the purchase (a Stripe subscription or checkout
  // session id; the sdk cuts a client secret to its id and sends none for a
  // coin), "" when there is none.
  void CompletePurchase(const std::string& storeId);
  void CancelPurchase();
  void FailPurchase(const std::string& errorClass, const std::string& storeId);
  void OfferScreenShown(const std::string& surface, const std::string& experiment,
                        const std::string& variant, const std::string& tier, double priceShown,
                        const std::string& currency, int64_t expiresInS);
  void OfferCardTapped(const std::string& plan);
  void OfferCtaTapped(const std::string& plan, const std::string& store);
  void OfferDeclined(const std::string& control, int64_t elapsedMs);
  // The onboarding's welcome offer decision, sent in every arm (the holdout
  // where it would have seen the offer) so the in-app offer experiments count
  // the networks that reached it: the SDK's urnet_new_offer_screen_eligible_event,
  // whose shows prop is urnet_welcome_offer_shows. None when the offer cannot
  // be shown here in any arm (available false).
  void OfferScreenEligible(const std::string& surface, const std::string& experiment,
                           const std::string& variant, bool available);
  void SignupOptoutChanged(bool productUpdates);
  void WidgetAdded(const std::string& kind);

  // ---- the out-of-data upsell and the data and plan alerts (DataPlanAlerts.h)
  // upsell.out_of_data.shown / .tapped: the out-of-data notice showed, or its
  // action was tapped, with the plan (planalerts::kPlanFree/kPlanPro) and what
  // it offers (kOfferWelcome/kOfferTrial/kOfferData). Once per showing: the
  // caller guards it.
  void UpsellOutOfDataShown(const std::string& plan, const std::string& offer);
  void UpsellOutOfDataTapped(const std::string& plan, const std::string& offer);
  // alert.data_low.shown / alert.pro_ending.shown: the notice showed.
  void DataLowAlertShown();
  void ProEndingAlertShown();

 private:
  // The sdk has no constructors for the events above yet, so they are the one
  // exception to "the sdk builds every event": their name and props handed to
  // the sdk queue as the event's JSON, which fills the envelope (event id, at,
  // platform, app version, locale, session) as for any other. The server
  // refuses a name it does not know for that event alone, finally, so a
  // server before them costs nothing. Replace with the sdk's constructors once
  // it has them.
  void AddNamed(const std::string& name, const std::vector<std::pair<std::string, std::string>>& props);
  // Hands the SDK constructor's JSON to the SDK queue (ownership: freed with
  // urnet_free_string).
  void Add(char* sdkEventJson);
  // Ends the open attempt with the event `end` builds from its handle, and
  // releases it.
  template <typename End>
  void EndPurchase(End end);

  uint64_t handle_ = 0;
  std::mutex purchaseLock_;
  // the open purchase attempt's handle, 0 when none
  uint64_t purchaseAttempt_ = 0;
};

// The locale tag the events carry ("en-US", BCP 47), from the app's primary
// language. Empty when unknown: an unknown language is not English.
std::string ClientEventLocale();
// The IANA time zone id the client registration carries ("Europe/Berlin"),
// from Windows.Globalization.Calendar (ICU ids). Empty when unknown.
std::string LocalTimeZoneId();
// The user's languages, most preferred first, as BCP 47 tags (Settings >
// Time & language > Language & region), from
// Windows.System.UserProfile.GlobalizationPreferences. Empty when unknown.
// The sdk sends them with sign-up, sign-in and auth-client so the campaign
// emails are written in the reader's language (Api::setMailLocale).
std::vector<std::string> DeviceLanguages();

}  // namespace urnw
