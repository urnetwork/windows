// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/ModelSamples.h"

#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Row = urnet::SidecarModelRow;
using Picker = urnet::SidecarModelPickerSnapshot;
using Settings = urnet::SidecarModelSettingsSnapshot;

constexpr int64_t kMillion = 1'000'000;
constexpr int64_t kGigabyte = 1'000'000'000;

urnet::SidecarModelTag Tag(const char* state, const char* text, const char* detail = "") {
  urnet::SidecarModelTag tag;
  tag.state = state;
  tag.text = text;
  tag.detail = detail;
  return tag;
}

Row Model(const char* id, const char* group, const char* name) {
  Row row;
  row.key = id;
  row.revision = "r1";
  row.group = group;
  row.name = name;
  row.label_signed = row.can_pick = true;
  row.input_nano_usd_per_million = row.output_nano_usd_per_million = -1;
  row.tag = Tag(urnet::SidecarModelTagNone, "");
  return row;
}

Row Own() {
  Row row = Model("gemma", urnet::SidecarModelGroupEnterprise, "Gemma 4 27B");
  row.tier_id = urnet::SidecarModelTierEnterprise;
  row.local = row.free = row.own = row.picked = true;
  row.why_id = urnet::SidecarModelWhyBest;
  row.tag = Tag(urnet::SidecarModelTagMeasured, "1\xC3\x97");
  return row;
}

Row Pair() {
  Row row = Model("gemma+mentor:r2", urnet::SidecarModelGroupEnterprise, "Gemma 4 27B with DeepSeek R2");
  row.tier_id = urnet::SidecarModelTierEnterprise;
  row.full_names = {"gemma-4-27b-it", "DeepSeek-R2-0528"};
  row.price = "$0.02 a task";
  row.privacy = "Northwind sees what it reviews";
  row.tag = Tag(urnet::SidecarModelTagProjected, "3.2\xC3\x97", "Solved 74 of 100 like it");
  row.tag_open = true;
  return row;
}

Row Remote() {
  Row row = Model("r2", urnet::SidecarModelGroupEnterprise, "DeepSeek R2");
  row.tier_id = urnet::SidecarModelTierEnterprise;
  row.provider_name = "Northwind";
  row.label = "AP";
  row.privacy = "In a TEE at northwind \xC2\xB7 AP";
  row.input_nano_usd_per_million = 270 * kMillion;
  row.output_nano_usd_per_million = 1'100 * kMillion;
  row.tag = Tag(urnet::SidecarModelTagMeasured, "2.4\xC3\x97");
  return row;
}

Row Refused() {
  Row row = Remote();
  row.key = "coder";
  row.name = "Qwen4 Coder";
  row.can_pick = false;
  row.reason = "Your team's rules turned it off";
  row.tag = Tag(urnet::SidecarModelTagNone, "");
  return row;
}

Row Small(const char* state) {
  Row row = Model("phi", urnet::SidecarModelGroupEnterprise, "phi-5-mini");
  row.tier_id = urnet::SidecarModelTierEnterprise;
  row.local = row.free = true;
  row.can_pick = false;
  row.on_device.emplace();
  row.on_device->state = state;
  row.on_device->byte_count = 2'400 * kMillion;
  row.on_device->min_memory_byte_count = 6 * kGigabyte;
  row.on_device->percent = 41;
  return row;
}

Picker Of(std::vector<Row> rows) {
  Picker now;
  now.version = 1;
  now.use = urnet::SidecarModelUsePersonal;
  now.task = urnet::SidecarModelTaskChat;
  now.read = SampleRead(urnet::SidecarReadContent);
  now.settings_read = SampleRead(urnet::SidecarReadContent);
  now.baseline = "Against Gemma 4 27B on this device";
  now.recommended = urnet::SidecarModelRowList{Own()};
  now.hidden_count = 3;
  urnet::SidecarModelTagSource day;
  day.source = "https://ur.io/models/2026-12";
  day.price_date = "2026-12-20";
  day.opens = true;
  now.sources = {day};
  SampleRows(now.list, now.rows, urnet::SidecarModelRowList(rows.begin(), rows.end()));
  return now;
}

urnet::SidecarModelMember Member(const char* name, const char* provider, const char* label, const char* told,
                                 const char* harness) {
  urnet::SidecarModelMember member;
  member.name = name;
  member.provider_name = provider;
  member.label = label;
  member.label_signed = true;
  member.disclosure = told;
  member.tier_id = urnet::SidecarModelTierEnterprise;
  member.harness = harness;
  return member;
}

urnet::SidecarModelMemberList PairMembers() {
  auto worker = Member("Gemma 4 27B", "", "", "", "weak");
  worker.harness_measured = true;
  worker.harness_measured_on = "2026-12-01";
  return {worker, Member("DeepSeek R2", "Northwind", "A1", "Northwind sees what it reviews.", "strong")};
}

}  // namespace

Picker SampleModels() { return Of({Own(), Small(urnet::SidecarModelFileDownloading), Pair(), Remote(), Refused()}); }

Picker SampleModelsAll() {
  Row plan = Model("plan", urnet::SidecarModelGroupLight, "Example Large");
  plan.tier_id = urnet::SidecarModelTierLight;
  plan.can_pick = false;
  plan.price = "On your plan";
  plan.reason = "Connect the plan first";
  plan.fix = urnet::SidecarModelFixPlans;
  Row direct = Remote();
  direct.key = "direct";
  direct.group = urnet::SidecarModelGroupNotPrivate;
  direct.tier_id = urnet::SidecarModelTierNotPrivate;
  direct.privacy = "Contoso reads what you send";
  direct.can_pick = false;
  direct.reason = "Contoso isn't allowed yet";
  direct.fix = urnet::SidecarModelFixProviders;
  direct.label_signed = false;
  Row open = Model("harness", urnet::SidecarModelGroupSessions, "Example Code");
  open.session.emplace();
  open.session->state = urnet::SidecarModelSessionIdle;
  open.session->offer_id = "offer-1";
  open.session->harness = "Example Code";
  open.session->device = "office-pc";
  open.session->effort = "high";
  open.session->path = "/home/dana/shop";
  Row busy = open;
  busy.key = "harness-2";
  busy.session->offer_id.clear();
  busy.session->state = urnet::SidecarModelSessionBusy;
  busy.session->path = "/home/dana/site";
  Row failed = Small(urnet::SidecarModelFileFailed);
  failed.on_device->error_id = "download_no_space";
  Picker now = Of({Own(), failed, Pair(), Remote(), Refused(), plan, direct, open, busy});
  now.show_all = true;
  now.can_connect_google = true;
  now.tiers_off_count = 1;
  urnet::SidecarModelSearchRow search;
  search.key = "example-search";
  search.provider_name = "Example Search";
  search.usd_per_search = "0.0025";
  search.disclosure = "Example Search sees each search.";
  search.tier_id = urnet::SidecarModelTierNotPrivate;
  now.search = {search};
  return now;
}

Picker SampleModelsFound() {
  Picker now = Of({Pair(), Remote()});
  now.query = "deepseek";
  now.recommended.reset();
  now.list->total_count = 2;
  return now;
}

Picker SampleModelsFailed() {
  Picker now;
  now.version = 1;
  now.use = urnet::SidecarModelUsePersonal;
  now.task = urnet::SidecarModelTaskChat;
  now.read = SampleRead(urnet::SidecarReadFailed, "none", true);
  return now;
}

Picker SampleModelsLocalNone() {
  Picker now = Of({Pair(), Remote()});
  now.local_none_id = urnet::SidecarModelLocalNoneEngineMissing;
  return now;
}

urnet::SidecarNoModel SampleNoModel() {
  urnet::SidecarNoModelWay download;
  download.way_id = urnet::SidecarNoModelWayDownload;
  download.model = "gemma-4-e4b";
  download.model_name = "Gemma 4 E4B";
  download.byte_count = 3'300'000'000;
  urnet::SidecarNoModelWay plans;
  plans.way_id = urnet::SidecarNoModelWayPlans;
  urnet::SidecarNoModelWay computer;
  computer.way_id = urnet::SidecarNoModelWayComputer;
  urnet::SidecarNoModel none;
  none.why_id = urnet::SidecarNoModelNoneYet;
  none.ways = {download, plans, computer};
  return none;
}

Picker SampleModelsNoModel() {
  Picker now = Of({});
  now.recommended.reset();
  now.no_model = SampleNoModel();
  return now;
}

Picker SampleModelsCombination() {
  Picker now = SampleModels();
  urnet::SidecarModelCombination open;
  open.row = Pair();
  open.row->tag->measured = "2026-12-20";
  open.row->efforts = {"low", "medium", "high"};
  open.members = PairMembers();
  urnet::SidecarModelCell chat;
  chat.task = urnet::SidecarModelTaskChat;
  chat.tag = Pair().tag;
  chat.own_name = "Gemma 4 27B";
  chat.own_tag = Own().tag;
  urnet::SidecarModelCell bugs = chat;
  bugs.task = urnet::SidecarModelTaskHardBug;
  bugs.absent = true;
  bugs.tag.reset();
  urnet::SidecarModelCell files = bugs;
  files.task = urnet::SidecarModelTaskFiles;
  files.absent = false;
  files.state = urnet::SidecarReadFailed;
  open.cells = {chat, bugs, files};
  open.figures.emplace();
  open.figures->success = 0.74;
  open.figures->nano_usd_per_task = 21 * kMillion;
  open.figures->minutes_per_task = 6.5;
  open.reference.emplace();
  open.reference->success = 0.61;
  open.reference->minutes_per_task = 9;
  open.source = "ur.io/models";
  open.price_date = "2026-12-20";
  urnet::SidecarModelAlternate other;
  other.key = "other";
  other.name = "DeepSeek R2";
  other.provider_name = "Contoso";
  other.price = "$0.03 a task";
  other.disclosure = "Contoso sees what it reviews.";
  open.alternates = {other};
  now.combination = std::move(open);
  return now;
}

Picker SampleModelsOwn() {
  Picker now = SampleModels();
  urnet::SidecarModelCombination open;
  open.row = Own();
  open.row->on_device.emplace();
  open.row->on_device->state = urnet::SidecarModelFileWhole;
  open.row->on_device->byte_count = 17 * kGigabyte;
  open.row->on_device->min_memory_byte_count = 32 * kGigabyte;
  open.row->on_device->tokens_per_second = 24;
  open.row->on_device->rate_device = "Example Desktop";
  open.row->seller_eligible = true;
  open.row->sellers.emplace();
  open.row->sellers->count = 3;
  open.row->sellers->from_input_nano_usd_per_million = 30 * kMillion;
  open.row->sellers->from_output_nano_usd_per_million = 1'250 * kMillion;
  open.members = {PairMembers().front()};
  now.combination = std::move(open);
  return now;
}

Picker SampleModelsConfirm() {
  Picker now = SampleModels();
  now.confirm.emplace();
  now.confirm->key = Pair().key;
  now.confirm->revision = "r2";
  now.confirm->changed = true;
  now.confirm->name = Pair().name;
  now.confirm->price = Pair().price;
  now.confirm->privacy = Pair().privacy;
  now.confirm->tier_id = Pair().tier_id;
  now.confirm->members = PairMembers();
  return now;
}

Settings SampleModelSettings() {
  Settings now;
  now.version = 1;
  now.read = now.models_read = SampleRead(urnet::SidecarReadContent);
  now.can_change = true;
  urnet::SidecarModelPickRow chat;
  chat.task = urnet::SidecarModelTaskChat;
  chat.uses = urnet::SidecarModelUsesPick;
  chat.worker = "Gemma 4 27B";
  chat.local = true;
  urnet::SidecarModelPickRow bugs = chat;
  bugs.task = urnet::SidecarModelTaskHardBug;
  bugs.mentor = "DeepSeek R2";
  bugs.local = false;
  bugs.tier_id = urnet::SidecarModelTierEnterprise;
  urnet::SidecarModelPickRow files = chat;
  files.task = urnet::SidecarModelTaskFiles;
  files.uses = urnet::SidecarModelUsesDefault;
  urnet::SidecarModelPickRow research = chat;
  research.task = urnet::SidecarModelTaskResearch;
  research.uses = urnet::SidecarModelUsesNone;
  now.picks = {chat, bugs, files, research};
  now.default_model.emplace();
  now.default_model->uses = urnet::SidecarModelUsesDefault;
  now.default_model->key = "gemma";
  now.default_model->name = "Gemma 4 27B";
  now.default_model->local = true;
  now.default_model->tier_id = urnet::SidecarModelTierEnterprise;
  now.tiers_off_count = 1;
  now.default_model->effort = "medium";
  now.default_model->efforts = {"low", "medium", "high"};
  now.can_set_cache = true;
  now.cache_longer = urnet::SidecarModelCacheAuto;
  now.cache_line = "Northwind keeps a prompt for an hour.";
  urnet::SidecarModelCacheRow share;
  share.name = "DeepSeek R2";
  share.cached_basis_points = 6'200;
  now.cache_rows = {share};
  now.search_engine = urnet::SidecarModelSearchEngineAuto;
  now.search_engines = urnet::SidecarModelSearchEngineRowList{
      {urnet::SidecarModelSearchEngineAuto, "", "", ""},
      {urnet::SidecarModelSearchEngineBrave, "Brave", "0.005", ""},
      {urnet::SidecarModelSearchEngineParallel, "Parallel", "0.004", ""}};
  now.allowed_count = 38;
  now.model_count = 41;
  now.residency.emplace();
  now.residency->rule = urnet::SidecarModelResidencyAllow;
  now.residency->places = {"DE", "FR"};
  now.residency_saved = now.residency;
  now.places = {urnet::SidecarModelPlaceEurope, "CA", "CH", "DE", "FI", "FR", "GB", "JP", "NO", "US"};
  now.unnamed_holders = {"Contoso"};
  now.no_tee_providers = {"Contoso", "Example Cloud"};
  urnet::SidecarModelExit every;
  every.kind = urnet::SidecarModelExitAuto;
  every.target = "de";
  urnet::SidecarModelExit one = every;
  one.provider = "example";
  one.own = true;
  now.exits = {every, one};
  return now;
}

Settings SampleModelsAllowed() {
  Settings now = SampleModelSettings();
  std::vector<urnet::SidecarModelAllowRow> rows(3);
  rows[0].key = "a";
  rows[0].name = "Gemma 4 27B";
  rows[0].local = rows[0].allowed = true;
  rows[1].key = "b";
  rows[1].name = "DeepSeek R2";
  rows[1].provider_name = "Northwind";
  rows[1].label = "A1";
  rows[1].tier_id = urnet::SidecarModelTierEnterprise;
  rows[1].allowed = true;
  rows[2].key = "c";
  rows[2].name = "Qwen4 Coder";
  rows[2].provider_name = "Contoso";
  rows[2].label = "AP";
  rows[2].tier_id = urnet::SidecarModelTierNotPrivate;
  now.allow.emplace();
  now.allow->allowed_count = 2;
  now.allow->name_count = 66;
  now.allow->name_max_count = 64;
  SampleRows(now.allow->list, now.allow->rows, urnet::SidecarModelAllowRowList(rows.begin(), rows.end()));
  now.allow->list->total_count = 41;
  return now;
}

Settings SampleModelsReset() {
  Settings now = SampleModelSettings();
  now.reset.emplace();
  now.reset->read = SampleRead(urnet::SidecarReadContent);
  now.reset->revision = "r1";
  urnet::SidecarModelResetRow chat;
  chat.task = urnet::SidecarModelTaskChat;
  chat.name = "Gemma 4 27B";
  chat.local = chat.free = true;
  urnet::SidecarModelResetRow bugs;
  bugs.task = urnet::SidecarModelTaskHardBug;
  bugs.name = Pair().name;
  bugs.price = Pair().price;
  bugs.privacy = Pair().privacy;
  bugs.tier_id = Pair().tier_id;
  bugs.disclosures = {"Northwind sees what it reviews."};
  now.reset->rows = {chat, bugs};
  return now;
}

urnet::SidecarModelTiersSnapshot SampleTiers() {
  const auto company = [](const char* key, const char* name, const char* kind) {
    urnet::SidecarModelTierCompanyRow row;
    row.key = key;
    row.name = name;
    row.kind_id = kind;
    row.can_open = true;
    return row;
  };
  const auto tier = [](const char* id, const char* text, urnet::SidecarModelTierCompanyRowList companies) {
    urnet::SidecarModelTierRow row;
    row.key = row.tier_id = id;
    row.version = 1;
    row.text = text;
    row.on = row.can_change = true;
    row.companies = std::move(companies);
    return row;
  };
  urnet::SidecarModelTiersSnapshot now;
  now.version = 1;
  now.read = SampleRead(urnet::SidecarReadContent);
  now.title = "Who can read your work";
  now.note = "Models never read your mail, calendar or files, except what you attach or an agent opens for a task.";
  now.text_version = 1;
  now.accepted = true;
  auto fresh = company("enclave:example", "Example Cloud", urnet::SidecarModelTierCompanyEnclave);
  fresh.is_new = true;
  auto away = company("inference:fabrikam", "Fabrikam", urnet::SidecarModelTierCompanyModel);
  away.off_id = urnet::SidecarModelTierCompanyOffRegion;
  now.tiers = urnet::SidecarModelTierRowList{
      tier(urnet::SidecarModelTierEnterprise, "Nobody but you can read it: it runs on your devices or in a sealed computer.",
           {company("own", "", urnet::SidecarModelTierCompanyOwnDevice), fresh}),
      tier(urnet::SidecarModelTierLight, "The company promises not to keep or read it, and could.",
           {company("plan:contoso", "Contoso", urnet::SidecarModelTierCompanyPlan),
            company("harness:example", "Example Code", urnet::SidecarModelTierCompanyHarness)}),
      tier(urnet::SidecarModelTierNotPrivate, "The company can read it and may keep it.",
           {company("search:example", "Example Search", urnet::SidecarModelTierCompanySearch), away})};
  return now;
}

}  // namespace urnw::sidecar::bot
