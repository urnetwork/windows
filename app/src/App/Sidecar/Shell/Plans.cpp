// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/Plans.h"

#include <utility>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.System.h>

#include "Log.h"
#include "Sidecar/Core/AccountSignIn.h"

namespace urnw::sidecar {

namespace {

// later than that the person is elsewhere, and a sheet would come out of nowhere
constexpr std::chrono::seconds kAskedFor{5};

void Tell(const Plans::Controller& controller, const PlanAccount& before, const PlanAccount& account) {
  // the payment that waits for this goes on, so what it is judged by comes first
  controller.setProStore(account.proStore);
  if (account.proRenewals) {
    if (before.proRenewals) {
      for (const auto& [store, renewMillis] : *before.proRenewals) {
        if (!account.proRenewals->contains(store)) controller.setProRenewal(store, 0);
      }
    }
    for (const auto& [store, renewMillis] : *account.proRenewals) controller.setProRenewal(store, renewMillis);
  }
  controller.setGuest(account.guest);
}

}  // namespace

// ---- its controller ----------------------------------------------------------------

Plans::Plans(SidecarHost& host, Callbacks callbacks)
    : host_(host),
      callbacks_(std::move(callbacks)),
      main_(host.MakeLoops().main),
      holder_(host.MakeLoops(), [this](const std::shared_ptr<const Snapshot>& snapshot) {
        if (snapshot) {
          RunHandoffs();
          const auto& purchase = snapshot->purchase;
          if (purchase && purchase->state == urnet::SidecarComputePurchaseDone &&
              std::exchange(toldPurchase_, purchase->purchase_id) != purchase->purchase_id) {
            // the rest of the app learns of the plan
            callbacks_.readAccount({});
          }
        }
        Changed();
        // a sidecar that came during a payment
        if (openedAlone_) OnHost();
      }) {}

void Plans::OpenController(std::function<Controller()> open) {
  toldPurchase_ = 0;
  holder_.Open([open = std::move(open), account = account_]() -> Controller {
    Controller controller = open();
    if (!controller) return {};
    controller.setBuild(urnet::ClientDistributionWindows, false);
    Tell(controller, {}, account);
    return controller;
  });
}

void Plans::OpenAlone() {
  openedAlone_ = true;
  OpenController([openApi = host_.ApiOpener()]() -> Controller {
    const urnet::Api api = openApi();
    if (!api) return {};
    return api.openSidecarComputePlansViewController();
  });
}

bool Plans::isPaying() const {
  const Snapshot* snapshot = now();
  if (!snapshot) return false;
  const std::string state = snapshot->purchase ? snapshot->purchase->state : std::string();
  return !snapshot->sheet.empty() || isPaygoOpen() ||
         !(state == urnet::SidecarComputePurchaseNone || state == urnet::SidecarComputePurchaseDone ||
           state == urnet::SidecarComputePurchaseFailed || state == urnet::SidecarComputePurchaseNotPaid);
}

void Plans::OnHost() {
  const std::shared_ptr<const Attached> attached = host_.attached();
  const std::optional<uint64_t> generation = attached ? std::optional(host_.generation()) : std::nullopt;
  if (generation == openedFor_) return;
  // what is being paid for goes on where it began
  if (openedAlone_ && isPaying()) return;
  openedFor_ = generation;
  openedAlone_ = false;
  if (!attached) {
    toldPurchase_ = 0;
    holder_.Close();
    Changed();
    return;
  }
  OpenController([attached] { return attached->sidecar.openComputePlansViewController(*attached->api); });
  if (const auto asked = std::exchange(asked_, nullptr);
      asked && std::chrono::steady_clock::now() - askedAt_ <= kAskedFor) {
    holder_.Act(asked);
  }
}

void Plans::OnReturn() {
  const Snapshot* snapshot = now();
  if (!snapshot || (snapshot->sheet.empty() && !isPaygoOpen())) return;
  // there it asks the sellers for their prices anew, which only the person does
  if (snapshot->sheet == urnet::SidecarComputeSheetIndexer || snapshot->sheet == urnet::SidecarComputeSheetTask) return;
  Act([](const Controller& controller) { controller.refresh(); });
}

void Plans::SetAccount(const PlanAccount& account) {
  if (account == account_) return;
  const PlanAccount before = std::exchange(account_, account);
  Act([before, account](const Controller& controller) { Tell(controller, before, account); });
  Changed();
}

void Plans::ShowSample(Snapshot sample) {
  sample_ = std::move(sample);
  Changed();
}

Plans::Listening Plans::Listen(std::function<void()> changed) {
  auto listening = std::make_shared<const std::function<void()>>(std::move(changed));
  listeners_.push_back(listening);
  return listening;
}

void Plans::Changed() {
  std::erase_if(listeners_, [](const auto& listener) { return listener.expired(); });
  // one may open a screen that listens, or close one
  const auto listeners = listeners_;
  for (const auto& listener : listeners) {
    if (const Listening living = listener.lock()) (*living)();
  }
}

// ---- its sheets --------------------------------------------------------------------

void Plans::Ask(std::function<void(const Controller&)> open, Needs needs) {
  if (!openedFor_ && !openedAlone_ && needs == Needs::SignIn) OpenAlone();
  if (openedFor_ || (openedAlone_ && needs == Needs::SignIn)) {
    holder_.Act(std::move(open));
    return;
  }
  asked_ = std::move(open);
  askedAt_ = std::chrono::steady_clock::now();
}

void Plans::Open(const std::string& sheet, const std::string& action) {
  enclaveWhy_.clear();
  Ask([sheet, action](const Controller& controller) { controller.open(sheet, action); }, Needs::SignIn);
}

void Plans::OpenEnclave(bool indexer, const std::string& why) {
  enclaveWhy_ = why;
  Ask([sheet = indexer ? urnet::SidecarComputeSheetIndexer : urnet::SidecarComputeSheetTask](
          const Controller& controller) { controller.openEnclave(sheet); },
      Needs::Sidecar);
}

void Plans::OpenRequest(const std::string& key) {
  enclaveWhy_.clear();
  Ask([key](const Controller& controller) { controller.openRequest(key); }, Needs::SignIn);
}

const urnet::SidecarComputePaygo* Plans::paygo() const {
  const Snapshot* snapshot = now();
  return snapshot && snapshot->paygo ? &*snapshot->paygo : nullptr;
}

bool Plans::isPaygoOpen() const { return paygo() && paygo()->open; }

void Plans::OpenForBalance() {
  if (!openedFor_ && !openedAlone_) OpenAlone();
}

void Plans::OpenPaygo() {
  Ask([](const Controller& controller) { controller.openPaygo(); }, Needs::SignIn);
}

void Plans::ClosePaygo() {
  Act([](const Controller& controller) { controller.closePaygo(); });
}

void Plans::ManageRenewal(const std::string& market) {
  Act([market](const Controller& controller) { controller.manageRenewal(market); });
}

// ---- what only an app can do -------------------------------------------------------

// Each once: the controller gives a handoff to the first that takes it.
void Plans::RunHandoffs() {
  const Snapshot* snapshot = now();
  if (!snapshot || !snapshot->handoffs) return;
  for (const urnet::SidecarComputeHandoff& handoff : *snapshot->handoffs) {
    holder_.Act([weak = weak_from_this(), main = main_, handoff](const Controller& controller) {
      if (!controller.takeHandoff(handoff.handoff_id)) return;
      main([weak, handoff] {
        if (const auto self = weak.lock()) self->Run(handoff);
      });
    });
  }
}

void Plans::Run(const urnet::SidecarComputeHandoff& handoff) {
  if (handoff.kind == urnet::SidecarComputeHandoffCheckGuest) {
    callbacks_.readAccount([weak = weak_from_this()] {
      const auto self = weak.lock();
      if (!self) return;
      // the same answer again is one too; the controller stops waiting by itself
      self->Act([guest = self->account_.guest](const Controller& controller) { controller.setGuest(guest); });
    });
    return;
  }
  // after a sign-in the payment goes on by itself, or is dropped where the person left the
  // step; it has no id of its own
  const int64_t id = handoff.kind == urnet::SidecarComputeHandoffAddSignIn ? 0 : handoff.handoff_id;
  Do(handoff, [weak = weak_from_this(), id, kind = handoff.kind](const char* outcome) {
    if (const auto self = weak.lock()) self->Answer(id, kind, outcome);
  });
}

void Plans::Do(const urnet::SidecarComputeHandoff& handoff, Answered answered) {
  if (handoff.kind == urnet::SidecarComputeHandoffOpenUrl) {
    OpenPage(handoff.url, std::move(answered));
  } else if (handoff.kind == urnet::SidecarComputeHandoffAddSignIn) {
    if (std::exchange(addingSignIn_, true)) return;
    Changed();
    callbacks_.addSignIn([weak = weak_from_this(), answered = std::move(answered)](bool added) {
      const auto self = weak.lock();
      if (!self) return;
      self->addingSignIn_ = false;
      answered(added ? urnet::SidecarComputeOutcomeDone : urnet::SidecarComputeOutcomeCancelled);
      self->Changed();
    });
  } else if (handoff.kind == urnet::SidecarComputeHandoffAccountSignIn) {
    // the sdk hands it over at the person's press alone, never as a sheet opens
    if (std::exchange(addingSignIn_, true)) return;
    const Snapshot* snapshot = now();
    const std::string purchase = snapshot && snapshot->purchase ? snapshot->purchase->state : std::string();
    Changed();
    callbacks_.signInToAccount(MoneySignInKey(purchase), [weak = weak_from_this(),
                                                          answered = std::move(answered)](std::optional<bool> kept) {
      const auto self = weak.lock();
      if (!self) return;
      self->addingSignIn_ = false;
      answered(MoneySignInOutcome(kept));
      self->Changed();
    });
  } else if (handoff.kind == urnet::SidecarComputeHandoffReadStore ||
             handoff.kind == urnet::SidecarComputeHandoffBuyInStore) {
    // this build sells through no store
    answered(urnet::SidecarComputeOutcomeFailed);
  }
}

void Plans::Answer(int64_t handoffId, const std::string& kind, const char* outcome) {
  Act([=](const Controller& controller) { controller.handoffDone(handoffId, kind, outcome); });
}

// A payment's page, a page where a renewal is ended, or a wallet. The address is in no log.
void Plans::OpenPage(const std::string& url, Answered answered) {
  const auto opened = [main = main_, answered = std::move(answered)](bool isOpen) {
    main([answered, isOpen] {
      answered(isOpen ? urnet::SidecarComputeOutcomeDone : urnet::SidecarComputeOutcomeFailed);
    });
  };
  try {
    const winrt::Windows::Foundation::Uri uri(winrt::to_hstring(url));
    if (uri.SchemeName() != L"https") {
      opened(false);
      return;
    }
    const auto launching = winrt::Windows::System::Launcher::LaunchUriAsync(uri);
    launching.Completed([opened](const auto& launch, winrt::Windows::Foundation::AsyncStatus status) {
      opened(status == winrt::Windows::Foundation::AsyncStatus::Completed && launch.GetResults());
    });
  } catch (const winrt::hresult_error& e) {
    LogWarn("sidecar: a payment's page did not open: {}", winrt::to_string(e.message()));
    opened(false);
  }
}

}  // namespace urnw::sidecar
