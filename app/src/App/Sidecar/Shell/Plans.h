// The compute plans of the signed-in member (DESIGN-UI.md T63 to T67): one controller of
// the sdk for the whole shell, since a payment goes on while its sheet is closed and any
// screen may ask for one. What is on offer, what a payment stands at and what is said of
// it are the controller's; this gives it what the app knows of the network, keeps its
// state for the next start, and does what only an app can: open the browser, or the step
// that adds a sign-in.
//
// It opens on the sidecar where there is one. Where there is none, the first press that
// asks for a sheet opens it on the member's Api, so credits and plans are for sale in every
// app; a machine of the network's own is what alone waits for a sidecar.
//
//   context().plans->Open(urnet::SidecarComputeSheetCredits, "enclave");
//   listening_ = context().plans->Listen([this] { Draw(); });
//
// The shell draws the sheet itself (Areas/Compute/PlanSheet.h). The Team's plan has a page
// and a controller of its own (Areas/Account/TeamPlanScreen.cpp), which asks here for what
// only the app can do.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Host/SidecarHost.h"

namespace urnw::sidecar {

// What the app's own balance says of the network.
struct PlanAccount {
  // urnet::SidecarComputeGuest*: "" while that isn't known
  std::string guest;
  // the store that bills UR Pro, as the balance names it, "" for none
  std::string proStore;
  // when UR Pro renews, in unix millis by its store; none while that wasn't read
  std::optional<std::map<std::string, int64_t>> proRenewals;

  bool operator==(const PlanAccount&) const = default;
};

class Plans : public std::enable_shared_from_this<Plans> {
 public:
  using Controller = urnet::SidecarComputePlansViewController;
  using Snapshot = urnet::SidecarComputePlansSnapshot;
  using Listening = std::shared_ptr<const std::function<void()>>;

  struct Callbacks {
    // Reads the network's balance again, tells it with SetAccount, and answers.
    std::function<void(std::function<void()> then)> readAccount;
    // The step in which a guest adds a sign-in. It answers whether one was added, and at
    // once where the step can't be shown.
    std::function<void(std::function<void(bool added)> ended)> addSignIn;
    // The account's own sign-in, which says the text of `whyKey`. It answers whether one was
    // kept, or nothing, at once, where it can't be shown.
    std::function<void(const char* whyKey, std::function<void(std::optional<bool> kept)> ended)> signInToAccount;
  };

  Plans(SidecarHost& host, Callbacks callbacks);
  Plans(const Plans&) = delete;
  Plans& operator=(const Plans&) = delete;

  // ---- the shell's ----
  void OnHost();
  // The window came to the front: what was paid in the browser is asked for.
  void OnReturn();
  void SetAccount(const PlanAccount& account);
  // A preview's, with no controller behind it.
  void ShowSample(Snapshot sample);

  // ---- a screen's ----
  // The last snapshot, null before the first and where there is no controller.
  const Snapshot* now() const { return sample_ ? &*sample_ : holder_.snapshot().get(); }
  // The step that adds a sign-in, or the account's own, is on the screen, in the sheet's
  // place.
  bool isAddingSignIn() const { return addingSignIn_; }
  // `changed` runs at each change for as long as the caller keeps what this returns.
  Listening Listen(std::function<void()> changed);
  void Act(std::function<void(const Controller&)> action) { holder_.Act(std::move(action)); }

  // Opens a sheet (urnet::SidecarComputeSheet*), or with "" the one that `action` needs:
  // "enclave", "model", "storage" or "search".
  void Open(const std::string& sheet, const std::string& action);
  // A machine of the network's own, for its mail or for its agents (T67).
  // `why`: what kept one tap from making it, a urnet::SidecarBridgeForm*, which the sheet
  // says first.
  void OpenEnclave(bool indexer, const std::string& why = {});
  const std::string& enclaveWhy() const { return enclaveWhy_; }
  // What a member asked for (T66).
  void OpenRequest(const std::string& key);
  // Pay as you go, whose page T7 shows (Areas/Compute/PaygoPage.h). Null before the first
  // snapshot.
  const urnet::SidecarComputePaygo* paygo() const;
  // T7 is on the screen, and its row of pay as you go is this controller's: where no
  // sidecar brings one, it opens on the member's Api.
  void OpenForBalance();
  void OpenPaygo();
  // What was sent goes on.
  void ClosePaygo();
  // The page where a renewal is ended, by its market. It ends nothing by itself.
  void ManageRenewal(const std::string& market);

  // ---- for another controller that sells ----
  using Answered = std::function<void(const char* outcome)>;
  // What the balance last said of the network. `Listen` hears it change.
  const PlanAccount& account() const { return account_; }
  // Reads the balance again, for the whole app.
  void ReadAccount() { callbacks_.readAccount({}); }
  // Opens a payment's page, or the step that adds a sign-in, and answers with how it went
  // (urnet::SidecarComputeOutcome*). The caller has taken the handoff.
  void Do(const urnet::SidecarComputeHandoff& handoff, Answered answered);

 private:
  // What a member's controller left for the next start. The holder's worker alone uses it.
  class Kept;
  struct Opened {
    Controller controller;
    // whose state is kept, "" for nobody's
    std::string memberId;
  };
  enum class Needs { SignIn, Sidecar };

  void Changed();
  // `open` runs off the UI thread.
  void OpenController(std::function<Opened()> open);
  void OpenAlone();
  bool isPaygoOpen() const;
  // A sheet or pay as you go is open, or something paid for is still on its way.
  bool isPaying() const;
  // A press that needs the sidecar while that is still on its way isn't lost, for a moment.
  void Ask(std::function<void(const Controller&)> open, Needs needs);
  void RunHandoffs();
  void Run(const urnet::SidecarComputeHandoff& handoff);
  void Answer(int64_t handoffId, const std::string& kind, const char* outcome);
  void OpenPage(const std::string& url, Answered answered);

  SidecarHost& host_;
  const Callbacks callbacks_;
  const Post main_;
  PlanAccount account_;
  std::string enclaveWhy_;
  std::optional<Snapshot> sample_;
  std::vector<std::weak_ptr<const std::function<void()>>> listeners_;
  // the sidecar the controller was opened on
  std::optional<uint64_t> openedFor_;
  // or it was opened on the Api alone
  bool openedAlone_ = false;
  std::shared_ptr<Kept> kept_;
  bool addingSignIn_ = false;
  // a payment that went through was told to the rest of the app
  int64_t toldPurchase_ = 0;
  std::function<void(const Controller&)> asked_;
  std::chrono::steady_clock::time_point askedAt_;
  // last, so it closes before what its callbacks use
  ControllerHolder<Controller, Snapshot> holder_;
};

}  // namespace urnw::sidecar
