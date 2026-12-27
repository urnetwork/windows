// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/LeftDataPane.h"

#include <utility>
#include <vector>

#include "Log.h"
#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Host/DeletedNetworkKept.h"
#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::account {
namespace {

using Network = urnet::SidecarLeftNetwork;
using kit::hstring;
using pages::Loc;

// "Home · 3f2a91c0": two networks can have one name. The whole id says it where there is none.
hstring NameOf(const Network& network) {
  constexpr size_t kIdStart = 8;
  if (network.network_name.empty() && network.network_id.empty()) return Loc("left_data_unknown");
  if (network.network_name.empty()) return winrt::to_hstring(network.network_id);
  return FactsLine({NameText(network.network_name), winrt::to_hstring(network.network_id.substr(0, kIdStart))});
}

// When it was used last and how much it is. What isn't known isn't said.
hstring UseOf(const Network& network) {
  return FactsLine({0 < network.last_used_at_millis
                        ? Say("sessions_last_used", InSentence(DayText(network.last_used_at_millis)))
                        : hstring{},
                    0 < network.byte_count ? SizeText(network.byte_count) : hstring{}});
}

winrt::fire_and_forget RunDialog(winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog,
                                 std::function<bool()> sheetOpen, std::function<void(bool open)> setSheetOpen) {
  if (sheetOpen()) co_return;  // only one ContentDialog can show at a time
  setSheetOpen(true);
  try {
    co_await dialog.ShowAsync();
  } catch (const winrt::hresult_error& e) {
    LogWarn("sidecar: the question about this device's data did not show: {}", winrt::to_string(e.message()));
  }
  setSheetOpen(false);
}

}  // namespace

LeftDataQuestion AskAbout(const LeftData& left) {
  LeftDataQuestion asked{.left = left, .chosen = {}};
  for (const Network& network : ValuesOf(left.networks)) asked.chosen.insert(network.id);
  return asked;
}

SheetParts LeftDataSheet(LeftDataStep step, const LeftDataQuestion& asked, const LeftDataActs& acts) {
  SheetParts parts{.title = Loc("left_data_title")};
  if (step == LeftDataStep::Erased) {
    parts.items.push_back({.key = "erased", .part = kit::Words{Loc("deleted_network_erased")}});
    parts.leave = Loc("done");
    return parts;
  }
  const bool erasing = step == LeftDataStep::Erasing;
  parts.items.push_back({.key = "body", .part = kit::Words{Loc("left_data_body")}});
  const std::vector<Network>& networks = ValuesOf(asked.left.networks);
  kit::Group rows;
  bool leavesUr = false;
  for (const Network& network : networks) {
    const bool chosen = asked.chosen.contains(network.id);
    leavesUr = leavesUr || (chosen && network.enrolled);
    kit::Row row{.key = "network:" + network.id, .title = NameOf(network), .whole = true, .supporting = UseOf(network)};
    // with one there is nothing to choose
    if (1 < networks.size()) {
      row.end = kit::End::Switch(chosen, [choose = acts.choose, id = network.id](bool on) { choose(id, on); });
      row.enabled = !erasing;
    }
    rows.rows.push_back(std::move(row));
  }
  parts.items.push_back({.key = "networks", .part = std::move(rows)});
  // an ur that is installed too has the same state
  if (leavesUr) parts.items.push_back({.key = "ur", .part = kit::Words{Say("left_data_ur_too", std::wstring{L"ur"})}});
  if (step == LeftDataStep::Failed) {
    AddSaid(parts.foot, "failed", Loc("storage_restore_retry"), kit::Tone::Danger);
  }
  parts.action = {.label = Loc("deleted_network_erase"),
                  .run = acts.erase,
                  .danger = true,
                  .enabled = !asked.chosen.empty(),
                  .busy = erasing,
                  .agrees = true};
  parts.asked = AskedBy(asked.left);
  // an erase that began goes on
  parts.canLeave = !erasing;
  return parts;
}

LeftDataPane::LeftDataPane(SidecarHost& host, kit::FrameworkElement over, Callbacks callbacks)
    : host_(host), over_(std::move(over)), callbacks_(std::move(callbacks)), loops_(host.MakeLoops()) {}

LeftDataPane::~LeftDataPane() = default;

void LeftDataPane::Set(bool signedOut, bool seen) {
  const bool opens = signedOut && seen && !(signedOut_ && seen_);
  signedOut_ = signedOut;
  seen_ = seen;
  if (!signedOut) {
    ++looks_;
    Offer({});
    // the person hears what became of an erase that began
    if (step_ != LeftDataStep::Erasing) SetStep(LeftDataStep::Closed);
  }
  if (opens) Look();
}

void LeftDataPane::Ask() {
  if (!signedOut_ || !left_.some || step_ != LeftDataStep::Closed) return;
  asked_ = AskAbout(left_);
  SetStep(LeftDataStep::Asks);
}

void LeftDataPane::Choose(const std::string& id, bool on) {
  if (step_ != LeftDataStep::Asks && step_ != LeftDataStep::Failed) return;
  if (on) {
    asked_.chosen.insert(id);
  } else {
    asked_.chosen.erase(id);
  }
  SetStep(step_);
}

void LeftDataPane::WithDaemon(std::function<void(const std::shared_ptr<urnet::SidecarDaemon>& daemon)> ask,
                              std::function<void()> without) {
  loops_.worker([open = host_.SignedOutDaemonOpener(), main = loops_.main, ask = std::move(ask),
                 without = std::move(without)] {
    const auto daemon = std::make_shared<urnet::SidecarDaemon>(open ? open() : urnet::SidecarDaemon{});
    if (*daemon) {
      ask(daemon);
    } else {
      main(without);
    }
  });
}

void LeftDataPane::Look() {
  const int64_t look = ++looks_;
  // where it can't be told there is nothing to offer
  const auto answer = [this, alive = std::weak_ptr<bool>(alive_), look](const LeftData& left) {
    if (alive.lock() && look == looks_ && signedOut_) Offer(left);
  };
  WithDaemon(
      [loops = loops_, answer](const std::shared_ptr<urnet::SidecarDaemon>& daemon) {
        daemon->leftData([loops, daemon, answer](std::optional<LeftData> left, std::optional<std::string> error) {
          loops.worker([daemon] { daemon->close(); });
          loops.main([answer, left = left && !error ? *left : LeftData{}] { answer(left); });
        });
      },
      [answer] { answer({}); });
}

void LeftDataPane::Erase() {
  if (step_ != LeftDataStep::Asks && step_ != LeftDataStep::Failed) return;
  if (asked_.chosen.empty()) return;
  SetStep(LeftDataStep::Erasing);
  const auto answer = [this, alive = std::weak_ptr<bool>(alive_)](const std::optional<urnet::SidecarResult>& result,
                                                                  bool failed) {
    if (alive.lock()) Erased(result, failed);
  };
  WithDaemon(
      [loops = loops_, answer,
       ids = urnet::StringList(asked_.chosen.begin(), asked_.chosen.end())](const std::shared_ptr<urnet::SidecarDaemon>& daemon) {
        daemon->eraseLeftData(
            ids, [loops, daemon, answer](std::optional<urnet::SidecarResult> result, std::optional<std::string> error) {
              loops.worker([daemon] { daemon->close(); });
              loops.main([answer, result, failed = error.has_value()] { answer(result, failed); });
            });
      },
      [answer] { answer(std::nullopt, true); });
}

void LeftDataPane::Erased(const std::optional<urnet::SidecarResult>& result, bool failed) {
  if (!failed && result && result->ok) {
    // as after the erase of a deleted network, unless the person left just that one out
    const std::string deleted = KeptDeletedNetwork().id;
    bool stays = false;
    for (const Network& network : ValuesOf(asked_.left.networks)) {
      stays = stays || (network.network_id == deleted && !asked_.chosen.contains(network.id));
    }
    if (!stays) ForgetDeletedNetwork();
    Offer({});
    SetStep(LeftDataStep::Erased);
    // what was left out has the button still
    if (signedOut_) Look();
    return;
  }
  // somebody signed in meanwhile, or ur runs: nothing of it went
  if (result && result->code == urnet::SidecarLeftDataInUse) {
    SetStep(LeftDataStep::Closed);
    if (signedOut_) Look();
    return;
  }
  SetStep(LeftDataStep::Failed);
}

void LeftDataPane::Offer(const LeftData& left) {
  left_ = left;
  callbacks_.offers(left.some);
  // what was asked about is gone
  if (!left.some && step_ == LeftDataStep::Asks) SetStep(LeftDataStep::Closed);
}

void LeftDataPane::SetStep(LeftDataStep step) {
  step_ = step;
  if (step == LeftDataStep::Closed) {
    sheet_.Close();
    return;
  }
  const ScreenContext context{.host = host_,
                              .route = {},
                              .open = [](Route) {},
                              .follow = [](Section, std::vector<Route>) {},
                              .back = [] {},
                              .show = [this](const auto& dialog) { return ShowDialog(dialog); },
                              .tell = [](const hstring&) {},
                              .developer = [] { return false; },
                              .secret = [] {},
                              .plans = nullptr};
  sheet_.Show(over_, context, LeftDataSheet(step, asked_,
                            {.choose = [this](const std::string& id, bool on) { Choose(id, on); },
                             .erase = [this] { Erase(); }}),
              [this] { step_ = LeftDataStep::Closed; });
}

bool LeftDataPane::ShowDialog(const winrt::Microsoft::UI::Xaml::Controls::ContentDialog& dialog) {
  if (callbacks_.sheetOpen()) return false;
  RunDialog(dialog, callbacks_.sheetOpen, callbacks_.setSheetOpen);
  return true;
}

// ---- to look at with no account ------------------------------------------------

namespace {

class LeftDataSample final : public Screen {
 public:
  explicit LeftDataSample(const ScreenContext& context) : Screen(context, Loc("app_name")) { ShowsWithoutSidecar(); }
  void ShowStep(LeftDataStep step, const LeftDataQuestion& asked) {
    asked_ = asked;
    sheet_.Show(root(), this->context(),
                LeftDataSheet(step, asked_,
                              {.choose =
                                   [this, step](const std::string& id, bool on) {
                                     LeftDataQuestion next = asked_;
                                     if (on) {
                                       next.chosen.insert(id);
                                     } else {
                                       next.chosen.erase(id);
                                     }
                                     ShowStep(step, next);
                                   },
                               .erase = [] {}}),
                [] {});
  }

 private:
  LeftDataQuestion asked_;
  SheetSlot sheet_;
};

}  // namespace

void AddLeftData(Areas& areas) {
  const auto add = [&areas](const char* name, LeftDataStep step, const LeftDataQuestion& asked) {
    areas.AddPreview(name, {.section = Section::Account, .detail = [step, asked](const ScreenContext& context) {
                              auto screen = std::make_shared<LeftDataSample>(context);
                              screen->ShowStep(step, asked);
                              return screen;
                            }});
  };
  const auto network = [](const char* id, const char* networkId, const char* name) {
    Network made;
    made.id = id;
    made.network_id = networkId;
    made.network_name = name;
    return made;
  };
  Network home = network("1", "3f2a91c0-88f1-4a4f-9d10-2f6c1b7e0004", "north-harbor");
  home.byte_count = 3'400'000'000;
  home.last_used_at_millis = 1'766'000'000'000;
  LeftData one;
  one.some = true;
  one.networks = urnet::SidecarLeftNetworkList{home};
  add("left-data", LeftDataStep::Asks, AskAbout(one));
  add("left-data-erasing", LeftDataStep::Erasing, AskAbout(one));
  add("left-data-failed", LeftDataStep::Failed, AskAbout(one));
  add("left-data-erased", LeftDataStep::Erased, AskAbout(one));
  // nothing says whose the last one is, when it was used or how much it is
  Network terminal = network("2", "b81c07de-1d52-4c0a-8a77-6e0f5a9d0012", "");
  terminal.enrolled = true;
  LeftData several = one;
  several.networks = urnet::SidecarLeftNetworkList{home, terminal, network("3", "", "")};
  add("left-data-several", LeftDataStep::Asks, AskAbout(several));
  LeftDataQuestion none = AskAbout(several);
  none.chosen.clear();
  add("left-data-none-chosen", LeftDataStep::Asks, none);
}

}  // namespace urnw::sidecar::account
