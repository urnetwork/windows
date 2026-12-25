// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/TiersScreen.h"

#include <chrono>
#include <string>
#include <utility>
#include <vector>

#include "ClientEvents.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/ModelSamples.h"
#include "Sidecar/Areas/Bot/ModelWords.h"
#include "Sidecar/Areas/Bot/TierParts.h"
#include "Sidecar/Areas/Settings/AskedPage.h"
#include "Sidecar/Areas/Settings/DisclosureText.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarModelTiersViewController;
using Snapshot = urnet::SidecarModelTiersSnapshot;
using Tier = urnet::SidecarModelTierRow;
using Company = urnet::SidecarModelTierCompanyPage;
// Asks something of the controller, on its worker.
using Asks = std::function<void(std::function<void(const Controller&)>)>;

constexpr std::chrono::milliseconds kTryAgainAfter{200};

ReadWords Words() {
  const std::wstring failed{Loc("disclosures_failed")};
  return {.empty = failed, .failed = failed};
}

template <class Read>
kit::Item TiersRead(const std::optional<Read>& read, const Asks& ask) {
  return {.key = "read",
          .part = kit::Read{.view = ViewOfRead(read, Words()),
                            .retry = [ask] { ask([](const Controller& c) { c.refresh(); }); }}};
}

// Signed, as all that Continue agrees to.
hstring TitleOf(const Snapshot* now) {
  return now && !now->title.empty() ? winrt::to_hstring(now->title) : Loc("model_tiers_title");
}

// The words that are agreed to, but not how the switches stand: moving one asks nothing new.
std::string AskedOf(const Snapshot& now) {
  std::string asked = std::to_string(now.text_version) + "\n" + now.note;
  for (const Tier& tier : ValuesOf(now.tiers)) asked += "\n" + tier.text;
  return asked;
}

// Why a tier's switch can't be moved, "" while it can.
hstring LockWords(const Tier& tier) {
  if (tier.lock_id.empty()) return {};
  if (tier.lock_id == urnet::SidecarModelTierLockLast) return Loc("model_tiers_last");
  return tier.lock_by_name.empty() ? Loc("model_tiers_admin_off_unnamed")
                                   : Say("model_tiers_admin_off", InSentence(tier.lock_by_name));
}

// A tier: its pill with its switch, what it means, and who is in it. One that is off keeps
// its words.
void AddTier(std::vector<kit::Item>& items, const Tier& tier, const Asks& ask) {
  const kit::Pill pill = TierPill(tier.tier_id);
  if (pill.text.empty()) return;
  const std::string at = "tier-" + tier.key;
  items.push_back({.key = at,
                   .part = kit::Group{{{.key = at + "-switch",
                                        .pill = pill,
                                        .spoken = Say("model_tiers_switch", std::wstring(pill.text)),
                                        .supporting = LockWords(tier),
                                        .end = kit::End::Switch(tier.on,
                                                                [ask, id = tier.tier_id](bool on) {
                                                                  ask([id, on](const Controller& c) {
                                                                    c.setTier(id, on);
                                                                  });
                                                                }),
                                        .enabled = tier.can_change && !tier.changing}}}});
  items.push_back({.key = at + "-text", .part = kit::Words{winrt::to_hstring(tier.text)}});
  std::vector<LineName> names;
  for (const auto& company : ValuesOf(tier.companies)) {
    names.push_back({.key = company.key,
                     .text = TierCompanyWords(company.name, company.kind_id),
                     .mark = company.is_new ? Loc("model_tiers_new") : hstring{},
                     .opens = company.can_open});
  }
  if (!names.empty()) {
    items.push_back(NamesItem(at + "-companies", std::move(names), [ask](const std::string& key) {
      ask([key](const Controller& c) { c.openCompany(key); });
    }));
  }
  for (const auto& company : ValuesOf(tier.companies)) {
    if (company.off_id != urnet::SidecarModelTierCompanyOffRegion) continue;
    items.push_back({.key = at + "-region-" + company.key,
                     .part = kit::Note{Say("model_tiers_company_region", InSentence(company.name))}});
  }
}

// The three tiers, and under them what a model may read of the person's.
std::vector<kit::Item> TiersItems(const Snapshot* now, const Asks& ask) {
  std::vector<kit::Item> items;
  if (now) {
    if (now->changed) items.push_back({.key = "changed", .part = kit::Note{Loc("model_tiers_changed")}});
    if (!now->error_id.empty()) {
      items.push_back(MessageItem("failed", ModelErrorWords({}, now->error_id),
                                  kit::Action{.label = Loc("got_it"), .run = [ask] {
                                                ask([](const Controller& c) { c.clearError(); });
                                              }}));
    }
  }
  items.push_back(TiersRead(now ? now->read : std::optional<urnet::SidecarReadState>{}, ask));
  if (!now || !now->read || now->read->state != urnet::SidecarReadContent) return items;
  for (const Tier& tier : ValuesOf(now->tiers)) AddTier(items, tier, ask);
  if (!now->note.empty()) items.push_back({.key = "note", .part = kit::Words{winrt::to_hstring(now->note)}});
  return items;
}

std::vector<kit::Item> CompanyItems(const Company& company, const Asks& ask) {
  std::vector<kit::Item> items;
  if (const kit::Pill pill = TierPill(company.tier_id); !pill.text.empty()) {
    items.push_back(PillLineItem("company-tier", {}, pill));
  }
  items.push_back(TiersRead(company.read, ask));
  if (company.text) AddDisclosure(items, *company.text);
  return items;
}

kit::Action ContinueOf(const Snapshot& now, const Asks& ask) {
  return {.label = Loc("continue_txt"),
          .run = [ask, version = now.text_version] { ask([version](const Controller& c) { c.accept(version); }); },
          .enabled = now.can_accept,
          .busy = now.accepting,
          .agrees = true};
}

class TiersScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit TiersScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("model_tiers_title")),
        ask_([this](std::function<void(const Controller&)> act) { Act(std::move(act)); }),
        body_(settings::AskedPage::Make([this](std::vector<kit::Action> foot) { page().SetFoot(std::move(foot)); })) {
    page().SetTitleWhole(true);
    LoadLook();
    SetBody(body_->root());
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openModelTiersViewController(api, ClientEventLocale());
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    SetTitle(TitleOf(snapshot));
    settings::Asked asked;
    std::vector<kit::Action> foot;
    // in Settings it is there to read once it was accepted, and asks nothing
    if (snapshot && (snapshot->can_accept || snapshot->accepting)) {
      asked.request = AskedOf(*snapshot);
      foot.push_back(ContinueOf(*snapshot, ask_));
    }
    body_->Show(TiersItems(snapshot, ask_), std::move(asked), std::move(foot));
    if (!snapshot || !snapshot->company) {
      CloseInner();
      return;
    }
    const Company& company = *snapshot->company;
    OpenInner(company.key, TierCompanyWords(company.name, company.kind_id),
              [this] { Act([](const Controller& c) { c.closeCompany(); }); });
    ShowInner(CompanyItems(company, ask_));
  }

 private:
  const Asks ask_;
  const std::shared_ptr<settings::AskedPage> body_;
};

}  // namespace

TiersOverAct::~TiersOverAct() {
  if (retry_) retry_.Stop();
}

bool TiersOverAct::Show(const kit::FrameworkElement& over, const ScreenContext& context, bool needed,
                        std::function<void()> notNow, std::function<void()> gone) {
  gone_ = std::move(gone);
  if (!needed) {
    left_ = false;
    if (!holder_) return closing_;
    retry_.Stop();
    holder_.reset();
    closing_ = true;
    sheet_.Close([this] {
      closing_ = false;
      if (const std::function<void()> then = gone_) then();
    });
    return closing_;
  }
  notNow_ = std::move(notNow);
  const auto attached = context.host.attached();
  if (holder_) {
    // what waits is another sidecar's now: the controller of the last one is gone with it
    if (attached && attached != attached_.lock()) Open(attached);
    return true;
  }
  if (!attached) return false;
  over_ = over;
  ScreenContext own = context;
  own.show = [this, show = context.show](const winrt::Microsoft::UI::Xaml::Controls::ContentDialog& dialog) {
    refused_ = !show(dialog);
    return !refused_;
  };
  context_ = std::make_unique<const ScreenContext>(std::move(own));
  if (!retry_) {
    retry_ = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
    retry_.Interval(kTryAgainAfter);
    retry_.IsRepeating(false);
    retry_.Tick([this](const auto&, const auto&) {
      if (holder_) Draw(holder_->snapshot().get());
    });
  }
  holder_ = std::make_unique<Holder>(context.host.MakeLoops(),
                                     [this](const Holder::SnapshotPtr& snapshot) { Draw(snapshot.get()); });
  holder_->SetShown(true);
  holder_->SetDrawing(true);
  Open(attached);
  return true;
}

void TiersOverAct::Open(const std::shared_ptr<const Attached>& attached) {
  attached_ = attached;
  left_ = false;
  holder_->Open([attached] { return attached->sidecar.openModelTiersViewController(*attached->api, ClientEventLocale()); });
  // on its way, and not something that can't be read
  Snapshot reading;
  reading.read.emplace().state = urnet::SidecarReadLoading;
  Draw(&reading);
}

void TiersOverAct::Draw(const Snapshot* snapshot) {
  if (left_) return;
  const Asks ask = [this](std::function<void(const Controller&)> act) {
    if (holder_) holder_->Act(std::move(act));
  };
  SheetParts sheet{.title = TitleOf(snapshot)};
  sheet.leave = Loc("not_now");
  if (snapshot && snapshot->company) {
    // in the page's place, with the way back to it
    const Company& company = *snapshot->company;
    sheet.title = TierCompanyWords(company.name, company.kind_id);
    sheet.items = CompanyItems(company, ask);
    sheet.action = {.label = Loc("back"),
                    .run = [ask] { ask([](const Controller& c) { c.closeCompany(); }); }};
  } else {
    sheet.items = TiersItems(snapshot, ask);
    if (snapshot && (snapshot->can_accept || snapshot->accepting)) {
      sheet.action = ContinueOf(*snapshot, ask);
      sheet.asked = AskedOf(*snapshot);
      sheet.canLeave = !snapshot->accepting;
    }
  }
  sheet_.Show(over_, *context_, std::move(sheet), [this] {
    if (std::exchange(refused_, false)) {
      retry_.Start();
      return;
    }
    left_ = true;
    if (notNow_) notNow_();
  });
}

void AddTiers(Areas& areas) {
  areas.AddScreen("T86", MakesScreen<TiersScreen>());
  const auto add = [&areas](const char* name, Snapshot sample) {
    AddBotPreview(areas, name, {}, MakesSample<TiersScreen>(std::move(sample)));
  };
  add("bot.tiers", SampleTiers());
  Snapshot ask = SampleTiers();
  ask.accepted = false;
  ask.can_accept = true;
  ask.changed = true;
  add("bot.tiers-ask", std::move(ask));
  Snapshot locked = SampleTiers();
  auto& tiers = *locked.tiers;
  tiers[0].can_change = false;
  tiers[0].lock_id = urnet::SidecarModelTierLockLast;
  tiers[1].on = tiers[2].on = false;
  tiers[2].can_change = false;
  tiers[2].lock_id = urnet::SidecarModelTierLockNetwork;
  tiers[2].lock_by_name = "Robin Example";
  locked.tiers_off_count = 2;
  add("bot.tiers-locked", std::move(locked));
  Snapshot company = SampleTiers();
  company.company = Company{};
  company.company->key = "enclave:example";
  company.company->name = "Example Cloud";
  company.company->kind_id = urnet::SidecarModelTierCompanyEnclave;
  company.company->tier_id = urnet::SidecarModelTierEnterprise;
  company.company->read = SampleRead("content");
  company.company->text = SampleDisclosure();
  add("bot.tiers-company", std::move(company));
}

}  // namespace urnw::sidecar::bot
