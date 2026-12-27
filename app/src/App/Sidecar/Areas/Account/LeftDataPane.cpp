// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/LeftDataPane.h"

#include <utility>
#include <vector>

#include "Log.h"
#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::account {
namespace {

using Row = urnet::SidecarLeftDataRow;
using Snapshot = urnet::SidecarLeftDataSnapshot;
using kit::hstring;
using pages::Loc;

// "Home · 3f2a91c0": two networks can have one name. The whole id says it where there is none.
hstring NameOf(const Row& network) {
  constexpr size_t kIdStart = 8;
  if (network.network_name.empty() && network.network_id.empty()) return Loc("left_data_unknown");
  if (network.network_name.empty()) return winrt::to_hstring(network.network_id);
  return FactsLine({NameText(network.network_name), winrt::to_hstring(network.network_id.substr(0, kIdStart))});
}

// When it was used last and how much it is. What isn't known isn't said.
hstring UseOf(const Row& network) {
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

SheetParts LeftDataSheet(const Snapshot& now, const LeftDataActs& acts) {
  SheetParts parts{.title = Loc("left_data_title")};
  if (now.state_id == urnet::SidecarLeftDataErased) {
    parts.items.push_back({.key = "erased", .part = kit::Words{Loc("deleted_network_erased")}});
    parts.leave = Loc("done");
    return parts;
  }
  const bool erasing = now.state_id == urnet::SidecarLeftDataErasing;
  parts.items.push_back({.key = "body", .part = kit::Words{Loc("left_data_body")}});
  kit::Group rows;
  bool leavesUr = false;
  for (const Row& network : ValuesOf(now.rows)) {
    leavesUr = leavesUr || (network.chosen && network.enrolled);
    kit::Row row{.key = "network:" + network.id, .title = NameOf(network), .whole = true, .supporting = UseOf(network)};
    if (now.can_choose) {
      row.end = kit::End::Switch(network.chosen, [choose = acts.choose, id = network.id](bool on) { choose(id, on); });
      row.enabled = !erasing;
    }
    rows.rows.push_back(std::move(row));
    // what the red button agrees to: another network in the question is another question
    parts.asked += network.id + "\n";
  }
  parts.items.push_back({.key = "networks", .part = std::move(rows)});
  // an ur that is installed too has the same state
  if (leavesUr) parts.items.push_back({.key = "ur", .part = kit::Words{Say("left_data_ur_too", std::wstring{L"ur"})}});
  if (now.state_id == urnet::SidecarLeftDataFailed) {
    AddSaid(parts.foot, "failed", Loc("storage_restore_retry"), kit::Tone::Danger);
  }
  parts.action = {.label = Loc("deleted_network_erase"),
                  .run = acts.erase,
                  .danger = true,
                  .enabled = now.can_erase,
                  .busy = erasing,
                  .agrees = true};
  // an erase that began goes on
  parts.canLeave = !erasing;
  return parts;
}

LeftDataPane::LeftDataPane(SidecarHost& host, kit::FrameworkElement over, Callbacks callbacks)
    : host_(host),
      over_(std::move(over)),
      callbacks_(std::move(callbacks)),
      holder_(host.MakeLoops(), [this](const auto& snapshot) { Draw(snapshot.get()); }) {}

LeftDataPane::~LeftDataPane() = default;

void LeftDataPane::Set(bool signedOut, bool seen) {
  signedOut_ = signedOut;
  if (signedOut && !open_) {
    open_ = true;
    holder_.SetShown(seen);
    holder_.Open(host_.LeftDataOpener());
    return;
  }
  holder_.SetShown(seen || !signedOut);
  // the person hears what became of an erase that began: that one closes once they heard
  if (!signedOut) Draw(holder_.snapshot().get());
}

void LeftDataPane::Ask() {
  holder_.Act([](const Controller& controller) { controller.ask(); });
}

void LeftDataPane::Draw(const Snapshot* now) {
  const std::string state = now ? now->state_id : std::string();
  callbacks_.offers(signedOut_ && state == urnet::SidecarLeftDataOffer);
  const bool asks = state == urnet::SidecarLeftDataAsked || state == urnet::SidecarLeftDataFailed;
  const bool ends = state == urnet::SidecarLeftDataErasing || state == urnet::SidecarLeftDataErased;
  if ((!asks || !signedOut_) && !ends) {
    sheet_.Close();
    if (!signedOut_ && std::exchange(open_, false)) holder_.Close();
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
  // The app's own Bittensor key of such a network stays: the question doesn't name it, and
  // where it was never saved nobody could get it back.
  sheet_.Show(over_, context,
              LeftDataSheet(*now, {.choose =
                                       [this](const std::string& id, bool on) {
                                         holder_.Act([id, on](const Controller& controller) { controller.choose(id, on); });
                                       },
                                   .erase = [this] {
                                     holder_.Act([](const Controller& controller) { controller.erase(); });
                                   }}),
              [this] { holder_.Act([](const Controller& controller) { controller.dismiss(); }); });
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
  void ShowSample(const Snapshot& sample) {
    sheet_.Show(root(), this->context(),
                LeftDataSheet(sample, {.choose =
                                           [this, sample](const std::string& id, bool on) {
                                             Snapshot next = sample;
                                             next.can_erase = false;
                                             for (Row& row : *next.rows) {
                                               if (row.id == id) row.chosen = on;
                                               next.can_erase = next.can_erase || row.chosen;
                                             }
                                             ShowSample(next);
                                           },
                                       .erase = [] {}}),
                [] {});
  }

 private:
  SheetSlot sheet_;
};

}  // namespace

void AddLeftData(Areas& areas) {
  const auto add = [&areas](const char* name, const char* state, Snapshot sample) {
    sample.state_id = state;
    areas.AddPreview(name, {.section = Section::Account, .detail = [sample](const ScreenContext& context) {
                              auto screen = std::make_shared<LeftDataSample>(context);
                              screen->ShowSample(sample);
                              return screen;
                            }});
  };
  const auto network = [](const char* id, const char* networkId, const char* name) {
    Row made;
    made.id = id;
    made.network_id = networkId;
    made.network_name = name;
    made.chosen = true;
    return made;
  };
  Row home = network("1", "3f2a91c0-88f1-4a4f-9d10-2f6c1b7e0004", "north-harbor");
  home.byte_count = 3'400'000'000;
  home.last_used_at_millis = 1'766'000'000'000;
  Snapshot one;
  one.can_erase = true;
  one.rows = urnet::SidecarLeftDataRowList{home};
  add("left-data", urnet::SidecarLeftDataAsked, one);
  add("left-data-erasing", urnet::SidecarLeftDataErasing, one);
  add("left-data-failed", urnet::SidecarLeftDataFailed, one);
  add("left-data-erased", urnet::SidecarLeftDataErased, one);
  // nothing says whose the last one is, when it was used or how much it is
  Row terminal = network("2", "b81c07de-1d52-4c0a-8a77-6e0f5a9d0012", "");
  terminal.enrolled = true;
  Snapshot several = one;
  several.can_choose = true;
  several.rows = urnet::SidecarLeftDataRowList{home, terminal, network("3", "", "")};
  add("left-data-several", urnet::SidecarLeftDataAsked, several);
  Snapshot none = several;
  none.can_erase = false;
  for (Row& row : *none.rows) row.chosen = false;
  add("left-data-none-chosen", urnet::SidecarLeftDataAsked, none);
}

}  // namespace urnw::sidecar::account
