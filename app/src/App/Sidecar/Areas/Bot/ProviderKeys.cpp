// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/ProviderKeys.h"

#include <algorithm>
#include <charconv>
#include <string_view>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/TierParts.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Links.h"

namespace urnw::sidecar::bot {

using kit::hstring;
using pages::Loc;

namespace {

constexpr int64_t kSearchFrom = 12;
// the form an address may have: nobody's own, and the same in every language
constexpr char kAddressExample[] = "https://models.example.com/v1";

hstring Money(int64_t nanoUsd) { return kit::MoneyText(nanoUsd, kit::MoneyForm::Balance); }
std::wstring MoneyIn(int64_t nanoUsd) { return InSentence(Money(nanoUsd)); }

bool IsBlank(const std::string& text) { return text.find_first_not_of(" \t\r\n") == std::string::npos; }

hstring LimitWords(bool noLimit, int64_t limitNanoUsd) {
  return noLimit ? Loc("provide_share_no_limit") : Say("compute_per_month", MoneyIn(limitNanoUsd));
}

// What its month came to, or the limit alone while that isn't known, which is not zero.
hstring MonthWords(const urnet::SidecarProviderKeyRow& key) {
  if (key.can_connect) return {};
  if (!key.spent_known) return LimitWords(key.no_limit, key.limit_nano_usd);
  if (key.no_limit) return Say("provider_keys_spent_no_limit", MoneyIn(key.spent_nano_usd));
  return Say("provider_keys_spent", MoneyIn(key.spent_nano_usd), MoneyIn(key.limit_nano_usd));
}

hstring ModelPrice(const urnet::SidecarProviderKeyModelRow& model) {
  if (!model.price_known) return Loc("provider_key_price_unknown");
  return Say("models_price", PriceIn(model.input_nano_usd), PriceIn(model.output_nano_usd));
}

// Whose key it is, for a sentence: the host of an address, which has a name of the person's.
std::string ReaderOf(const urnet::SidecarProviderKeyStep& step) { return step.host.empty() ? step.name : step.host; }

// Why an act was not done or a field not taken. `name` is the provider's, `other` the one
// that the key turned out to be of, and `most` how many there can be.
hstring KeyErrorWords(const std::string& id, const std::string& name, const std::string& other = {},
                      int64_t most = 0) {
  const std::wstring provider = InSentence(name);
  if (id == urnet::SidecarProviderKeyErrorOffline) return Loc("compute_pay_offline");
  if (id == urnet::SidecarProviderKeyErrorChanged) return Loc("agent_prefs_moved");
  if (id == urnet::SidecarProviderKeyErrorNotAllowed) return Loc("provider_key_error_device");
  if (id == urnet::SidecarProviderKeyErrorOff) return Say("provider_key_error_off", provider);
  if (id == urnet::SidecarProviderKeyErrorWaiting) return Loc("plans_waiting_for_copy");
  if (id == urnet::SidecarProviderKeyErrorNeedsLimit) return Loc("provider_key_error_needs_limit");
  if (id == urnet::SidecarProviderKeyErrorTooMany) return Say("provider_key_error_too_many", most);
  if (id == urnet::SidecarProviderKeyErrorName) return Loc("provider_key_error_name");
  if (id == urnet::SidecarProviderKeyErrorNameTaken) return Loc("provider_key_error_name_taken");
  if (id == urnet::SidecarProviderKeyErrorAddressHttps) return Loc("provider_key_error_https");
  if (id == urnet::SidecarProviderKeyErrorAddressForm || id == urnet::SidecarProviderKeyErrorAddressName) {
    return Say("provider_key_error_address", InSentence(PathText(kAddressExample)));
  }
  if (id == urnet::SidecarProviderKeyErrorAddressLocal || id == urnet::SidecarProviderKeyErrorAddressPrivate ||
      id == urnet::SidecarProviderKeyErrorAddressOwn) {
    return Loc("provider_key_error_private");
  }
  if (id == urnet::SidecarProviderKeyErrorAddressListed) return Loc("provider_key_error_listed");
  if (id == urnet::SidecarProviderKeyErrorAddressPort) return Loc("provider_key_error_port");
  if (id == urnet::SidecarProviderKeyErrorKeyForm) return Loc("provider_key_error_key");
  if (id == urnet::SidecarProviderKeyErrorKeyOther) return Say("provider_key_error_other", InSentence(other));
  if (id == urnet::SidecarProviderKeyErrorUnreachable) return Say("provider_key_error_unreachable", provider);
  if (id == urnet::SidecarProviderKeyErrorRefused) return Say("provider_key_refused", provider);
  if (id == urnet::SidecarProviderKeyErrorLimit) return Say("provider_key_error_limit", provider);
  if (id == urnet::SidecarProviderKeyErrorRegion) return Say("provider_key_error_region", provider);
  if (id == urnet::SidecarProviderKeyErrorWorkspace) return Loc("provider_key_error_workspace");
  if (id == urnet::SidecarProviderKeyErrorBusy || id == urnet::SidecarProviderKeyErrorModel ||
      id == urnet::SidecarProviderKeyErrorRequest || id == urnet::SidecarProviderKeyErrorProvider) {
    return Say("provider_key_error_provider", provider);
  }
  if (id == urnet::SidecarProviderKeyErrorNoModel) return Loc("provider_key_error_no_model");
  if (id == urnet::SidecarProviderKeyErrorManyModels) return Say("provider_key_error_many_models", most);
  if (id == urnet::SidecarProviderKeyErrorModelName) return Say("provider_key_error_model_name", provider);
  if (id == urnet::SidecarProviderKeyErrorAmount) return Loc("provider_key_error_amount");
  return Loc("models_change_failed");
}

// The provider's own words, told apart from the app's: plain text, and never a link.
void AddProviderSaid(std::vector<kit::Item>& items, const std::string& name, const std::string& text) {
  if (text.empty()) return;
  items.push_back({.key = "said-by", .part = kit::Note{Say("provider_key_said", InSentence(name))}});
  items.push_back({.key = "said", .part = kit::Words{NameText(text)}});
}

template <class Read>
kit::Item ReadOf(std::string key, const std::optional<Read>& read, const ReadWords& words,
                 std::function<void()> retry) {
  return {.key = std::move(key), .part = kit::Read{.view = ViewOfRead(read, words), .retry = std::move(retry)}};
}

bool Has(const std::optional<urnet::SidecarReadState>& read) {
  return read && read->state == urnet::SidecarReadContent;
}

kit::Item Rows(std::string key, std::vector<kit::Row> rows) {
  return {.key = std::move(key), .part = kit::Group{std::move(rows)}};
}

}  // namespace

ProviderKeys::ProviderKeys(Calls calls) : calls_(std::move(calls)) {}

std::function<void()> ProviderKeys::Does(std::function<void(const Controller&)> act) const {
  return [call = calls_.act, act = std::move(act)] { call(act); };
}

std::function<void()> ProviderKeys::Proceeds() const {
  return Does([revision = StepNow()->revision](const Controller& c) { c.proceed(revision); });
}

void ProviderKeys::Take(const Snapshot* snapshot) {
  shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
  const Step* step = StepNow();
  // a step that starts has nothing of another one's, and what was typed ends with its step
  const std::string id = step ? step->kind + "\n" + step->act + "\n" + step->provider : std::string();
  if (id != stepId_) {
    stepId_ = id;
    ++fill_;
    label_ = step ? step->name : std::string();
    address_ = step ? step->address : std::string();
    limit_ = step ? step->limit_text : std::string();
    workspace_.clear();
    search_.clear();
    added_.clear();
    ++addedFill_;
    field_.reset();
    priced_.clear();
    if (step && step->kind == urnet::SidecarProviderKeyStepKey) {
      field_ = std::make_unique<settings::SecretField>(settings::SecretField::Settings{
          .changed = calls_.changed, .entered = [this] { SubmitKey(); }, .canShow = true});
    }
  }
  if (!Priced()) priced_.clear();
}

void ProviderKeys::HideKey() {
  if (field_) field_->Hide();
}

// ---- the list --------------------------------------------------------------------

std::string ProviderKeys::RowOf(const std::string& key) const {
  if (!key.empty()) return "key-" + key;
  if (!shown_) return {};
  const auto& keys = ValuesOf(shown_->keys);
  const auto free = std::ranges::find_if(keys, [](const Key& one) { return one.can_connect; });
  return free != keys.end() ? "key-" + free->key : shown_->can_add_address ? "key-another" : std::string();
}

kit::Row ProviderKeys::KeyRow(const Key& key) const {
  kit::Row row{.key = "key-" + key.key,
               .title = NameText(key.name),
               .pill = TierPill(key.tier_id),
               .supporting = MonthWords(key),
               .enabled = IsFree()};
  if (key.can_connect) {
    row.end = kit::End::Act({.label = Loc("plans_connect"),
                             .run = Does([provider = key.provider](const Controller& c) { c.connect(provider); }),
                             .enabled = IsFree()});
    return row;
  }
  row.press = Does([slug = key.key](const Controller& c) { c.openKey(slug); });
  const auto& notices = ValuesOf(key.notices);
  const auto has = [&notices](std::string_view notice) { return std::ranges::find(notices, notice) != notices.end(); };
  if (key.state == urnet::SidecarProviderKeyRefused || key.state == urnet::SidecarProviderKeyTypeAgain) {
    row.end = kit::End::Go(kit::Dot::Caution, Loc("provider_key_needs_new"));
  } else if (has(urnet::SidecarProviderKeyNoticeChoices) || has(urnet::SidecarProviderKeyNoticeFormer)) {
    row.end = kit::End::Go(kit::Dot::Caution, Loc("bot_thr_review"));
  } else {
    row.end = key.asks_count == 0 ? kit::End::Go() : kit::End::Go(kit::Dot::Caution, Loc("bot_thr_review"));
    if (key.state == urnet::SidecarProviderKeyWaiting) {
      row.supporting = FactsLine({Loc("plans_waiting_for_copy"), row.supporting});
    }
  }
  return row;
}

void ProviderKeys::AddError(std::vector<kit::Item>& items) {
  if (shown_->error_id.empty()) return;
  const auto& keys = ValuesOf(shown_->keys);
  const auto of = std::ranges::find(keys, shown_->error_key, &Key::key);
  const std::string name = of == keys.end() ? std::string() : of->name;
  items.push_back(NoticeItem("key-error", KeyErrorWords(shown_->error_id, name, {}, shown_->address_max_count),
                             kit::Tone::Danger, Does([](const Controller& c) { c.clearError(); })));
  AddProviderSaid(items, name, shown_->provider_text);
}

void ProviderKeys::AddTo(std::vector<kit::Item>& items) {
  if (!shown_) return;
  items.push_back({.key = "keys-title", .part = kit::SectionTitle{Loc("provider_keys_title")}});
  if (!shown_->removed_name.empty()) {
    // the key still works until its provider deletes it: the app can't say that it is gone
    const std::string url = shown_->removed_key_page_url;
    kit::Action action{.label = Loc("got_it"), .run = Does([](const Controller& c) { c.clearError(); })};
    if (!url.empty()) {
      action = {.label = Say("provider_key_open", InSentence(shown_->removed_name)), .run = [url, done = action.run] {
                  OpenLink(url);
                  done();
                }};
    }
    items.push_back(MessageItem("key-removed", Say("provider_keys_removed", InSentence(shown_->removed_name)),
                                std::move(action)));
  }
  if (!shown_->page) AddError(items);
  const hstring failed = Loc("provider_keys_failed");
  items.push_back(ReadOf("keys-read", shown_->read, {.empty = std::wstring(failed), .failed = std::wstring(failed)},
                         Does([](const Controller& c) { c.refresh(); })));
  if (Has(shown_->read)) {
    std::vector<kit::Row> rows;
    for (const Key& key : ValuesOf(shown_->keys)) rows.push_back(KeyRow(key));
    if (shown_->can_add_address) {
      rows.push_back({.key = "key-another",
                      .title = Loc("provider_keys_add_address"),
                      .end = kit::End::Go(),
                      .enabled = IsFree(),
                      .press = Does([](const Controller& c) { c.addAddress(); })});
    }
    items.push_back(Rows("keys", std::move(rows)));
  }
  items.push_back({.key = "keys-about", .part = kit::Note{Loc("provider_keys_about")}});
}

// ---- a key's page ----------------------------------------------------------------

std::optional<ProviderKeys::Page> ProviderKeys::Open() {
  const Step* step = StepNow();
  // the question before a removal is a sheet over what asked it
  if (step && step->kind != urnet::SidecarProviderKeyStepConfirm) return StepPage();
  if (shown_ && shown_->page && shown_->page->row) return KeyPage(*shown_->page);
  return std::nullopt;
}

ProviderKeys::Page ProviderKeys::KeyPage(const urnet::SidecarProviderKeyPage& page) {
  const Key& key = *page.row;
  const bool free = IsFree();
  Page drawn{.id = "key\n" + key.key,
             .row = "key-" + key.key,
             .title = Say("provider_key_title", InSentence(key.name)),
             .back = Does([](const Controller& c) { c.openKey(""); })};
  const auto of = [this, slug = key.key](void (Controller::*act)(const std::string&) const) {
    return Does([slug, act](const Controller& c) { (c.*act)(slug); });
  };
  if (key.can_replace) {
    drawn.menu.push_back({.label = Loc("plans_replace"), .run = of(&Controller::replace), .enabled = free});
  }
  if (key.can_check) {
    drawn.menu.push_back({.label = Loc("compute_pay_check"), .run = of(&Controller::checkAgain), .enabled = free});
  }
  if (key.can_remove) {
    drawn.menu.push_back(
        {.label = Loc("remove"), .run = of(&Controller::remove), .danger = true, .enabled = free});
  }

  std::vector<kit::Item>& items = drawn.items;
  AddError(items);
  for (const std::string& notice : ValuesOf(key.notices)) AddNotice(items, notice, key);
  AddMonth(items, key);
  if (const auto& models = ValuesOf(page.models); !models.empty()) {
    kit::SectionTitle title{.text = Loc("models_title")};
    if (key.can_choose) {
      title.action = kit::Action{.label = Loc("provider_key_choose"), .run = of(&Controller::choose), .enabled = free};
    }
    items.push_back({.key = "models-title", .part = std::move(title)});
    std::vector<kit::Row> rows;
    for (const Model& model : models) {
      rows.push_back({.key = "model-" + model.key, .title = NameText(model.title), .supporting = ModelPrice(model)});
    }
    items.push_back(Rows("models", std::move(rows)));
  }
  AddApps(items, page);
  AddUsage(items, page);
  items.push_back(Rows("more", {{.key = "exits",
                                 .title = Loc("models_exits_title"),
                                 .end = kit::End::Go(),
                                 .press = [open = calls_.openExits, slug = key.key] { open(slug); }},
                                {.key = "sees",
                                 .title = Say("provider_key_sees", InSentence(key.name)),
                                 .end = kit::End::Go(),
                                 .enabled = free,
                                 .press = of(&Controller::readTerms)}}));
  return drawn;
}

// What is to be known of the key, with what the person can do about it.
void ProviderKeys::AddNotice(std::vector<kit::Item>& items, const std::string& notice, const Key& key) const {
  const bool free = IsFree();
  const std::wstring name = InSentence(key.name);
  const std::string id = "notice-" + notice;
  const kit::Action replace{.label = Loc("plans_replace"),
                            .run = Does([slug = key.key](const Controller& c) { c.replace(slug); }),
                            .enabled = free && key.can_replace};
  const auto answers = [&](const hstring& label, bool keep) {
    return kit::Action{.label = label,
                       .run = Does([slug = key.key, revision = key.revision, keep](const Controller& c) {
                         c.answerChoices(slug, revision, keep);
                       }),
                       .enabled = free};
  };
  if (notice == urnet::SidecarProviderKeyNoticeTypeAgain) {
    items.push_back({.key = id, .part = kit::Attention{.title = Loc("provider_key_type_again"), .actions = {replace}}});
  } else if (notice == urnet::SidecarProviderKeyNoticeRefused) {
    items.push_back({.key = id, .part = kit::Attention{.title = Say("provider_key_refused", name), .actions = {replace}}});
  } else if (notice == urnet::SidecarProviderKeyNoticeChoices) {
    items.push_back(
        {.key = id,
         .part = kit::Attention{
             .title = Loc("provider_key_choices"),
             .text = FactsLine({LimitWords(key.unconfirmed_no_limit, key.unconfirmed_limit_nano_usd),
                                SayCount("models_allow_some", key.unconfirmed_model_count, key.unconfirmed_model_count)}),
             .actions = {answers(Loc("provider_key_choices_strict"), false), answers(Loc("provider_key_choices_keep"), true)},
             .equal = true}});
  } else if (notice == urnet::SidecarProviderKeyNoticeFormer) {
    items.push_back({.key = id,
                     .part = kit::Attention{
                         .title = Say("provider_key_former", name),
                         .actions = {replace,
                                     {.label = Loc("provider_key_former_keep"),
                                      .run = Does([slug = key.key, revision = key.revision](const Controller& c) {
                                        c.keepKey(slug, revision);
                                      }),
                                      .enabled = free}}}});
  } else if (notice == urnet::SidecarProviderKeyNoticeWaiting) {
    items.push_back(MessageItem(id, Loc("plans_waiting_for_copy")));
  } else if (notice == urnet::SidecarProviderKeyNoticeUnchecked) {
    std::optional<kit::Action> check;
    if (key.can_check) {
      check = kit::Action{.label = Loc("compute_pay_check"),
                          .run = Does([slug = key.key](const Controller& c) { c.checkAgain(slug); }),
                          .enabled = free};
    }
    items.push_back(MessageItem(id, Loc("provider_key_unchecked"), std::move(check)));
  } else if (notice == urnet::SidecarProviderKeyNoticeOpen) {
    items.push_back(MessageItem(id, Loc("provider_key_open_address")));
  } else if (notice == urnet::SidecarProviderKeyNoticeUnpriced) {
    std::optional<kit::Action> choose;
    if (key.can_choose) {
      choose = kit::Action{.label = Loc("provider_key_choose"),
                           .run = Does([slug = key.key](const Controller& c) { c.choose(slug); }),
                           .enabled = free};
    }
    items.push_back(MessageItem(id, Loc("provider_key_unpriced"), std::move(choose)));
  }
}

void ProviderKeys::AddMonth(std::vector<kit::Item>& items, const Key& key) const {
  const hstring spent = key.spent_known ? Say("provider_key_about", MoneyIn(key.spent_nano_usd)) : Loc("provider_key_unknown");
  const hstring limit = key.no_limit ? Loc("provide_share_no_limit") : Money(key.limit_nano_usd);
  kit::Row limitRow{.key = "limit",
                    .title = Loc("skills_limit"),
                    .end = key.can_choose ? kit::End::Go(limit) : kit::End::Value(limit),
                    .enabled = IsFree()};
  if (key.can_choose) limitRow.press = Does([slug = key.key](const Controller& c) { c.choose(slug); });
  items.push_back(
      Rows("month", {{.key = "spent", .title = Loc("skills_spent"), .end = kit::End::Value(spent)}, std::move(limitRow)}));
  if (key.unsettled_nano_usd != 0) {
    items.push_back({.key = "unsettled", .part = kit::Note{Say("provider_key_unsettled", MoneyIn(key.unsettled_nano_usd))}});
  }
  if (!key.no_limit) {
    items.push_back({.key = "exact", .part = kit::Note{Say("provider_key_limit_exact", InSentence(key.name))}});
  }
}

// The other programs that may spend from it. Another computer's switch is turned there.
void ProviderKeys::AddApps(std::vector<kit::Item>& items, const urnet::SidecarProviderKeyPage& page) const {
  const auto& apps = ValuesOf(page.apps);
  if (apps.empty()) return;
  items.push_back({.key = "apps-title", .part = kit::SectionTitle{Loc("programs_section_other")}});
  std::vector<kit::Row> rows;
  bool needsLimit = false;
  for (const auto& app : apps) {
    needsLimit = needsLimit || (app.here && !app.allowed && !app.can_allow);
    kit::Row row{.key = "app-" + app.key, .title = NameText(app.name), .whole = true};
    if (app.here) {
      row.end = kit::End::Switch(app.allowed, [call = calls_.act, slug = page.row->key, harness = app.harness](bool on) {
        call([slug, harness, on](const Controller& c) { c.setAllowed(slug, harness, on); });
      });
      row.enabled = IsFree() && (app.allowed || app.can_allow);
    } else {
      const std::wstring device =
          app.device_name.empty() ? std::wstring(Loc("bot_sessions_another_device")) : InSentence(app.device_name);
      row.title = Say("plans_gateway_row", InSentence(app.name), device);
      row.end = kit::End::Value(app.allowed ? Loc("on") : Loc("off"));
    }
    rows.push_back(std::move(row));
  }
  items.push_back(Rows("apps", std::move(rows)));
  items.push_back({.key = "apps-note",
                   .part = kit::Note{needsLimit ? Loc("provider_key_error_needs_limit") : Loc("provider_key_apps_note")}});
}

void ProviderKeys::AddUsage(std::vector<kit::Item>& items, const urnet::SidecarProviderKeyPage& page) {
  items.push_back({.key = "usage-title", .part = kit::SectionTitle{Loc("provider_key_usage")}});
  items.push_back(ReadOf("usage-read", page.usage_read,
                         {.empty = std::wstring(Loc("provider_key_usage_none")),
                          .failed = std::wstring(Loc("provider_key_usage_failed"))},
                         Does([](const Controller& c) { c.refresh(); })));
  if (!Has(page.usage_read)) return;
  items.push_back({.key = "usage-when",
                   .part = kit::Choice{.name = Loc("provider_key_usage"),
                                       .options = {{.key = "month", .label = Loc("provider_key_this_month")},
                                                   {.key = "all", .label = Loc("compute_window_all")}},
                                       .chosenKey = allTime_ ? "all" : "month",
                                       .chosen = [this](const std::string& when) {
                                         allTime_ = when == "all";
                                         calls_.changed();
                                       }}});
  std::vector<kit::Row> rows;
  for (const auto& use : ValuesOf(page.usage)) {
    const int64_t in = allTime_ ? use.all_time_input_tokens : use.month_input_tokens;
    const int64_t out = allTime_ ? use.all_time_output_tokens : use.month_output_tokens;
    const int64_t nanoUsd = allTime_ ? use.all_time_nano_usd : use.month_nano_usd;
    rows.push_back({.key = "usage-" + use.key,
                    .title = NameText(use.name),
                    .supporting = FactsLine({Say("provider_key_tokens", in, out),
                                             use.not_reported_call_count == 0
                                                 ? hstring{}
                                                 : Say("provider_key_not_reported", use.not_reported_call_count)}),
                    .end = kit::End::Value(Say("provider_key_about", MoneyIn(nanoUsd)))});
  }
  items.push_back(Rows("usage", std::move(rows)));
}

// ---- a step ----------------------------------------------------------------------

ProviderKeys::Page ProviderKeys::StepPage() {
  const Step& step = *StepNow();
  Page page{.id = "step\n" + stepId_,
            .row = step.provider.empty() || step.provider == urnet::SidecarProviderKeyCustom ? "key-another"
                                                                                             : "key-" + step.provider,
            .title = step.name.empty() ? Loc("provider_keys_add_address")
                                       : Say("provider_key_title", InSentence(step.name)),
            // it lets go of a typed key
            .back = Does([](const Controller& c) { c.cancel(); })};
  if (step.kind == urnet::SidecarProviderKeyStepAddress) {
    AddAddress(page, step);
  } else if (step.kind == urnet::SidecarProviderKeyStepTerms || step.kind == urnet::SidecarProviderKeyStepWarning) {
    AddTerms(page, step);
  } else if (step.kind == urnet::SidecarProviderKeyStepKey) {
    AddKeyField(page, step);
  } else if (step.kind == urnet::SidecarProviderKeyStepUnreachable) {
    page.items = {MessageItem("why", Say("provider_key_error_unreachable", InSentence(ReaderOf(step)))),
                  {.key = "unchecked", .part = kit::Note{Loc("provider_key_unreachable_save")}}};
    page.foot = {{.label = Loc("try_again"), .run = Does([](const Controller& c) { c.tryAgain(); })},
                 {.label = Loc("provider_key_save_unchecked"), .run = Proceeds()}};
  } else if (step.kind == urnet::SidecarProviderKeyStepChoices) {
    AddChoices(page, step);
  } else if (step.kind == urnet::SidecarProviderKeyStepOpening) {
    page.items = {{.key = "wait", .part = kit::Read{}}};
  } else {
    const hstring words = step.kind == urnet::SidecarProviderKeyStepChecking
                              ? Say("provider_key_checking", InSentence(ReaderOf(step)))
                              : Loc("provider_key_saving");
    page.items = {Rows("wait", {{.key = "waits", .title = words, .whole = true, .end = kit::End::Busy(words)}})};
  }
  return page;
}

// What was not taken, over the fields it is about.
void ProviderKeys::AddStepError(std::vector<kit::Item>& items, const Step& step) const {
  if (step.changed) items.push_back(MessageItem("changed", Loc("agent_prefs_moved")));
  if (step.error_id.empty()) return;
  const int64_t most =
      step.error_id == urnet::SidecarProviderKeyErrorManyModels ? shown_->model_max_count : shown_->address_max_count;
  AddSaid(items, "step-error", KeyErrorWords(step.error_id, ReaderOf(step), step.other_name, most), kit::Tone::Danger);
  AddProviderSaid(items, ReaderOf(step), step.provider_text);
}

void ProviderKeys::AddAddress(Page& page, const Step& step) {
  AddStepError(page.items, step);
  // an address keeps the name it has when its key is replaced
  const bool named = step.act != urnet::SidecarProviderKeyActReplace;
  const auto typed = [this](std::string& held) {
    return [this, &held](std::string text) {
      const bool had = !IsBlank(held);
      held = std::move(text);
      if (had == IsBlank(held)) calls_.changed();
    };
  };
  if (named) {
    page.items.push_back({.key = "name",
                          .part = kit::Field{.label = Loc("name_label"),
                                             .text = winrt::to_hstring(step.name),
                                             .fill = fill_,
                                             .line = Loc("provider_key_error_name"),
                                             .edited = typed(label_)}});
  }
  page.items.push_back({.key = "address",
                        .part = kit::Field{.label = Loc("burner_address_label"),
                                           .text = winrt::to_hstring(step.address),
                                           .fill = fill_,
                                           .placeholder = winrt::to_hstring(kAddressExample),
                                           .line = Loc("provider_key_address_form"),
                                           .edited = typed(address_),
                                           .entered = [this] { SubmitAddress(); }}});
  page.foot = {{.label = Loc("continue_txt"),
                .run = [this] { SubmitAddress(); },
                .enabled = !IsBlank(address_) && (!named || !IsBlank(label_))}};
}

void ProviderKeys::SubmitAddress() {
  const Step* step = StepNow();
  const bool named = step && step->act != urnet::SidecarProviderKeyActReplace;
  if (!step || IsBlank(address_) || (named && IsBlank(label_))) return;
  calls_.act([label = label_, address = address_](const Controller& c) { c.submitAddress(label, address); });
}

// Who reads what is sent there, before the key's field, or what another program may cost
// before it is turned on. Read again from the key's page, it has no button.
void ProviderKeys::AddTerms(Page& page, const Step& step) const {
  const bool warns = step.kind == urnet::SidecarProviderKeyStepWarning;
  if (step.changed) page.items.push_back(MessageItem("changed", Loc("disclosures_changed")));
  page.items.push_back({.key = "text", .part = kit::Words{NameText(step.text)}});
  const auto lines = [&page](const char* key, const hstring& title, const std::optional<urnet::StringList>& list) {
    if (ValuesOf(list).empty()) return;
    page.items.push_back({.key = std::string(key) + "-title", .part = kit::SectionTitle{title}});
    int number = 0;
    for (const std::string& line : *list) {
      page.items.push_back({.key = std::string(key) + "-" + std::to_string(++number), .part = kit::Words{NameText(line)}});
    }
  };
  if (!warns) {
    lines("exposed", Loc("support_exposed"), step.exposed_lines);
    lines("private", Loc("support_private"), step.private_lines);
  }
  if (step.act == urnet::SidecarProviderKeyActRead) return;
  page.asked = page.id + "\n" + step.text;
  for (const auto* list : {&step.exposed_lines, &step.private_lines}) {
    for (const std::string& line : ValuesOf(*list)) page.asked += "\n" + line;
  }
  page.foot = {{.label = warns ? Loc("turn_on") : Loc("bot_run_understand"), .run = Proceeds(), .agrees = true}};
}

void ProviderKeys::AddKeyField(Page& page, const Step& step) {
  AddStepError(page.items, step);
  if (step.key_again && !step.changed && step.error_id.empty()) {
    page.items.push_back(MessageItem("again", Loc("provider_key_again")));
  }
  page.items.push_back(field_->Of("key", page.title));
  if (step.needs_workspace) {
    page.items.push_back({.key = "workspace",
                          .part = kit::Field{.label = Loc("provider_key_workspace"),
                                             .fill = fill_,
                                             .edited = [this](std::string text) { workspace_ = std::move(text); },
                                             .entered = [this] { SubmitKey(); }}});
  }
  page.items.push_back({.key = "kept", .part = kit::Note{Loc("provider_key_kept")}});
  if (!step.key_page_url.empty()) {
    page.items.push_back(Rows("make", {{.key = "make-page",
                                        .title = Say("provider_key_make", InSentence(step.name)),
                                        .whole = true,
                                        .end = kit::End::Go(),
                                        .press = [url = step.key_page_url] { OpenLink(url); }}}));
  }
  page.foot = {{.label = Loc("continue_txt"), .run = [this] { SubmitKey(); }, .enabled = !field_->empty()}};
}

// The key leaves the field with the press that hands it over.
void ProviderKeys::SubmitKey() {
  if (!field_ || field_->empty()) return;
  calls_.act([key = field_->Take(), workspace = workspace_](const Controller& c) {
    c.submitKey(key->data(), key->size(), workspace);
  });
  calls_.changed();
}

// The month's limit and the models on one page: with a limit, a model needs a price.
void ProviderKeys::AddChoices(Page& page, const Step& step) {
  AddStepError(page.items, step);
  if (step.open) page.items.push_back({.key = "open", .part = kit::Note{Loc("provider_key_open_address")}});
  if (!step.no_limit) {
    page.items.push_back({.key = "limit",
                          .part = kit::Field{.label = Loc("provider_key_limit_field"),
                                             .text = winrt::to_hstring(step.limit_text),
                                             .fill = fill_,
                                             // as it is typed: what an amount is, the controller says
                                             .edited = [this](std::string text) {
                                               limit_ = text;
                                               calls_.act([text](const Controller& c) { c.setLimit(text); });
                                             }}});
  }
  page.items.push_back(Rows("no-limit", {{.key = "no-limit-switch",
                                          .title = Loc("provide_share_no_limit"),
                                          .end = kit::End::Switch(step.no_limit, [this](bool on) {
                                            if (on) {
                                              calls_.act([](const Controller& c) { c.setNoLimit(); });
                                            } else {
                                              calls_.act([limit = limit_](const Controller& c) { c.setLimit(limit); });
                                            }
                                          })}}));
  if (!step.no_limit) {
    page.items.push_back({.key = "exact", .part = kit::Note{Say("provider_key_limit_exact", InSentence(ReaderOf(step)))}});
  }
  AddModels(page, step);
  page.foot = {{.label = Loc("save"), .run = Proceeds(), .enabled = step.can_save}};
}

void ProviderKeys::AddModels(Page& page, const Step& step) {
  std::vector<kit::Item>& items = page.items;
  items.push_back({.key = "models-title", .part = kit::SectionTitle{Loc("models_title")}});
  if (kSearchFrom < step.model_count || !search_.empty()) {
    items.push_back({.key = "search",
                     .part = kit::Search{.name = Loc("provider_key_search"),
                                         .query = winrt::to_hstring(search_),
                                         .changed = [this](std::string words) {
                                           search_ = words;
                                           calls_.act([words](const Controller& c) { c.setModelQuery(words); });
                                         }}});
  }
  const auto& models = ValuesOf(step.models);
  std::vector<kit::Row> rows;
  for (const Model& model : models) {
    rows.push_back({.key = "choose-" + model.key,
                    .title = NameText(model.title),
                    .whole = true,
                    .supporting = model.can_choose ? ModelPrice(model) : Loc("provider_key_no_tools"),
                    .end = kit::End::Switch(model.chosen,
                                            [call = calls_.act, id = model.key](bool on) {
                                              call([id, on](const Controller& c) { c.setModel(id, on); });
                                            }),
                    .enabled = model.can_choose});
    // a price that nobody but the person can say
    if (model.chosen && (!model.price_known || model.price_is_persons)) {
      rows.push_back({.key = "price-" + model.key,
                      .title = Loc("provider_key_set_price"),
                      .supporting = NameText(model.title),
                      .end = kit::End::Go(),
                      .press = [this, id = model.key, input = model.input_text, output = model.output_text] {
                        priced_ = id;
                        input_ = input;
                        output_ = output;
                        calls_.changed();
                      }});
    }
  }
  if (!rows.empty()) items.push_back(Rows("models", std::move(rows)));
  if (step.list_state == urnet::SidecarProviderKeyListLoading) items.push_back({.key = "models-wait", .part = kit::Read{}});
  if (step.more_models) {
    items.push_back({.key = "models-more",
                     .part = kit::Actions{.actions = {{.label = Loc("bot_run_show_more"),
                                                       .run = Does([](const Controller& c) { c.moreModels(); })}}}});
  }
  if (step.list_state == urnet::SidecarProviderKeyListNone || step.list_state == urnet::SidecarProviderKeyListUnread) {
    items.push_back({.key = "models-none", .part = kit::Note{Say("provider_key_list_none", InSentence(ReaderOf(step)))}});
    items.push_back({.key = "add",
                     .part = kit::Field{.label = Loc("provider_key_model_name"),
                                        .fill = addedFill_,
                                        .edited =
                                            [this](std::string text) {
                                              const bool had = !IsBlank(added_);
                                              added_ = std::move(text);
                                              if (had == IsBlank(added_)) calls_.changed();
                                            },
                                        .entered = [this] { AddModel(); }}});
    items.push_back({.key = "add-it",
                     .part = kit::Actions{.actions = {{.label = Loc("add"),
                                                       .run = [this] { AddModel(); },
                                                       .enabled = !IsBlank(added_)}}}});
  }
  if (0 < step.unpriced_count) items.push_back({.key = "unpriced", .part = kit::Note{Loc("provider_key_unpriced")}});
}

void ProviderKeys::AddModel() {
  if (IsBlank(added_)) return;
  calls_.act([id = std::exchange(added_, {})](const Controller& c) { c.addModel(id); });
  ++addedFill_;
  calls_.changed();
}

// ---- its sheets ------------------------------------------------------------------

const ProviderKeys::Model* ProviderKeys::Priced() const {
  const Step* step = StepNow();
  if (!step || priced_.empty()) return nullptr;
  const auto& models = ValuesOf(step->models);
  const auto found = std::ranges::find(models, priced_, &Model::key);
  return found == models.end() ? nullptr : &*found;
}

std::string ProviderKeys::Sheet() const {
  const Step* step = StepNow();
  if (step && step->kind == urnet::SidecarProviderKeyStepConfirm) return "remove-" + step->provider + step->name;
  return Priced() ? "price-" + priced_ : std::string();
}

SheetParts ProviderKeys::DrawSheet() {
  const Step& step = *StepNow();
  if (step.kind == urnet::SidecarProviderKeyStepConfirm) {
    SheetParts sheet{.title = Say("provider_key_remove_title", InSentence(step.name))};
    if (step.changed) sheet.items.push_back(MessageItem("changed", Loc("agent_prefs_moved")));
    sheet.items.push_back(
        {.key = "asks", .part = kit::Words{Say("provider_key_remove_body", InSentence(ReaderOf(step)))}});
    sheet.action = {.label = Loc("remove"), .run = Proceeds(), .danger = true};
    return sheet;
  }
  const Model& model = *Priced();
  SheetParts sheet{.title = NameText(model.title), .leave = Loc("done")};
  const auto price = [&](const char* key, const hstring& label, const std::string& text, std::string& held) {
    sheet.items.push_back({.key = key,
                           .part = kit::Field{.label = label,
                                              .text = winrt::to_hstring(text),
                                              .fill = 1,
                                              .edited = [this, &held](std::string typed) {
                                                held = std::move(typed);
                                                SendPrice();
                                              }}});
  };
  price("price-in", Loc("provider_key_price_in"), model.input_text, input_);
  price("price-out", Loc("provider_key_price_out"), model.output_text, output_);
  if (step.error_id == urnet::SidecarProviderKeyErrorAmount) {
    AddSaid(sheet.items, "price-error", Loc("provider_key_error_amount"), kit::Tone::Danger);
  }
  const hstring window = model.window_assumed ? hstring{} : winrt::to_hstring(model.window_token_count);
  sheet.items.push_back({.key = "window",
                         .part = kit::Field{.label = Loc("provider_key_window"),
                                            .text = window,
                                            .fill = 1,
                                            .placeholder = kit::CountText(model.window_token_count),
                                            .edited = [this, id = priced_](const std::string& typed) {
                                              int64_t count = 0;
                                              const char* end = typed.data() + typed.size();
                                              const auto read = std::from_chars(typed.data(), end, count);
                                              if (read.ec != std::errc{} || read.ptr != end || count <= 0) return;
                                              calls_.act([id, count](const Controller& c) { c.setModelWindow(id, count); });
                                            }}});
  return sheet;
}

// Both are sent as they are typed: half a price is none.
void ProviderKeys::SendPrice() {
  if (input_.empty() || output_.empty()) return;
  calls_.act([id = priced_, in = input_, out = output_](const Controller& c) { c.setModelPrice(id, in, out); });
}

void ProviderKeys::LeftSheet() {
  if (!priced_.empty()) {
    priced_.clear();
    calls_.changed();
    return;
  }
  calls_.act([](const Controller& c) { c.cancel(); });
}

}  // namespace urnw::sidecar::bot
