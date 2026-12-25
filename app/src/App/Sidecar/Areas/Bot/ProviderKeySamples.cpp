// The person's provider keys to look at with no account. No sample has a key, not even an
// invented one: its field is drawn empty.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <utility>

#include "Sidecar/Areas/Bot/ProviderKeys.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Snapshot = ProviderKeys::Snapshot;
using Key = urnet::SidecarProviderKeyRow;
using Model = urnet::SidecarProviderKeyModelRow;
using Step = urnet::SidecarProviderKeyStep;

constexpr int64_t kUsd = 1'000'000'000;

Key SampleKey(const char* id, const char* name, const char* state) {
  Key key;
  key.key = key.provider = id;
  key.name = name;
  key.state = state;
  key.can_connect = key.state == urnet::SidecarProviderKeyNotConnected;
  if (key.can_connect) return key;
  key.revision = "r1";
  key.limit_nano_usd = 20 * kUsd;
  key.spent_known = true;
  key.spent_nano_usd = 4 * kUsd + kUsd / 10;
  key.model_count = 2;
  key.can_replace = key.can_remove = key.can_choose = key.can_check = true;
  return key;
}

Model SampleModel(const char* id, const char* title, int64_t input, int64_t output, bool chosen) {
  Model model;
  model.key = id;
  model.title = title;
  model.window_token_count = 200'000;
  model.price_known = 0 < input;
  model.input_nano_usd = input;
  model.output_nano_usd = output;
  model.chosen = chosen;
  model.can_choose = true;
  return model;
}

Snapshot Sample() {
  Snapshot now;
  now.version = 1;
  now.read = SampleRead(urnet::SidecarReadContent);
  now.address_max_count = 8;
  now.model_max_count = 64;
  now.can_add_address = true;
  Key refused = SampleKey("second", "Second Models", urnet::SidecarProviderKeyRefused);
  refused.notices = {urnet::SidecarProviderKeyNoticeRefused};
  Key address = SampleKey("office", "office", urnet::SidecarProviderKeyActive);
  address.provider = urnet::SidecarProviderKeyCustom;
  address.address = "https://models.example.com/v1";
  address.no_limit = true;
  address.spent_known = false;
  now.keys = {SampleKey("example", "Example AI", urnet::SidecarProviderKeyActive), refused,
              SampleKey("third", "Third Lab", urnet::SidecarProviderKeyNotConnected), address};
  return now;
}

Snapshot SamplePage() {
  Snapshot now = Sample();
  urnet::SidecarProviderKeyPage& page = now.page.emplace();
  page.row = now.keys->front();
  page.row->unsettled_nano_usd = kUsd / 4;
  page.models = urnet::SidecarProviderKeyModelRowList{
      SampleModel("example/large", "Example Large", 3 * kUsd, 15 * kUsd, true),
      SampleModel("example/fast", "Example Fast", 0, 0, true)};
  urnet::SidecarProviderKeyAppRow here;
  here.key = "here";
  here.harness = "example-code";
  here.name = "Example Code";
  here.here = here.can_allow = here.allowed = true;
  urnet::SidecarProviderKeyAppRow there = here;
  there.key = "there";
  there.here = there.allowed = false;
  there.device_name = "studio";
  page.apps = urnet::SidecarProviderKeyAppRowList{here, there};
  page.usage_read = SampleRead(urnet::SidecarReadContent);
  urnet::SidecarProviderKeyUsageRow use;
  use.key = "example/large";
  use.name = "Example Large";
  use.month_nano_usd = 4 * kUsd;
  use.month_input_tokens = 812'400;
  use.month_output_tokens = 96'300;
  use.all_time_nano_usd = 31 * kUsd;
  use.all_time_input_tokens = 6'204'000;
  use.all_time_output_tokens = 730'500;
  use.not_reported_call_count = 3;
  page.usage = {use};
  return now;
}

Snapshot SampleStep(const char* kind, const char* act) {
  Snapshot now = Sample();
  Step& step = now.step.emplace();
  step.revision = "r1";
  step.kind = kind;
  step.act = act;
  step.provider = "third";
  step.name = "Third Lab";
  step.host = "api.example.com";
  step.key_page_url = "https://console.example.com/keys";
  return now;
}

}  // namespace

std::vector<KeySample> KeySamples() {
  std::vector<KeySample> samples{{"provider-keys", Sample()}, {"provider-key", SamplePage()}};

  // all that a key can ask at once
  Snapshot asks = SamplePage();
  Key& row = *asks.page->row;
  row.state = urnet::SidecarProviderKeyTypeAgain;
  row.notices = {urnet::SidecarProviderKeyNoticeTypeAgain, urnet::SidecarProviderKeyNoticeChoices,
                 urnet::SidecarProviderKeyNoticeFormer,    urnet::SidecarProviderKeyNoticeUnchecked,
                 urnet::SidecarProviderKeyNoticeOpen,      urnet::SidecarProviderKeyNoticeUnpriced};
  row.unconfirmed_limit_nano_usd = 200 * kUsd;
  row.unconfirmed_model_count = 5;
  asks.page->usage.reset();
  asks.page->usage_read = SampleRead(urnet::SidecarReadFailed, "none", true);
  samples.push_back({"provider-key-asks", std::move(asks)});

  Snapshot address = SampleStep(urnet::SidecarProviderKeyStepAddress, urnet::SidecarProviderKeyActConnect);
  address.step->provider = urnet::SidecarProviderKeyCustom;
  address.step->name = "office";
  address.step->host.clear();
  address.step->address = "http://models.example.com/v1";
  address.step->error_id = urnet::SidecarProviderKeyErrorAddressHttps;
  samples.push_back({"provider-key-address", std::move(address)});

  Snapshot terms = SampleStep(urnet::SidecarProviderKeyStepTerms, urnet::SidecarProviderKeyActConnect);
  terms.step->text = "With your own key, Third Lab's models work for your agents and bill you.";
  terms.step->exposed_lines = urnet::StringList{"Third Lab reads what your agents send and answer.",
                                                "It sees when your agents work."};
  terms.step->private_lines = {"Your key stays encrypted on your devices."};
  samples.push_back({"provider-key-terms", std::move(terms)});

  samples.push_back(
      {"provider-key-field", SampleStep(urnet::SidecarProviderKeyStepKey, urnet::SidecarProviderKeyActConnect)});
  Snapshot refused = SampleStep(urnet::SidecarProviderKeyStepKey, urnet::SidecarProviderKeyActConnect);
  refused.step->error_id = urnet::SidecarProviderKeyErrorRefused;
  refused.step->provider_text = "Invalid authentication";
  refused.step->needs_workspace = true;
  samples.push_back({"provider-key-refused", std::move(refused)});

  samples.push_back({"provider-key-unreachable",
                     SampleStep(urnet::SidecarProviderKeyStepUnreachable, urnet::SidecarProviderKeyActConnect)});

  Snapshot choices = SampleStep(urnet::SidecarProviderKeyStepChoices, urnet::SidecarProviderKeyActConnect);
  choices.step->list_state = urnet::SidecarProviderKeyListReady;
  choices.step->limit_text = "20";
  choices.step->models = {SampleModel("third/large", "Third Large", 2 * kUsd, 8 * kUsd, true),
                          SampleModel("third/new", "Third New", 0, 0, true),
                          SampleModel("third/draw", "Third Draw", kUsd, kUsd, false)};
  choices.step->models->back().can_choose = false;
  choices.step->model_count = 40;
  choices.step->more_models = true;
  choices.step->chosen_count = 2;
  choices.step->unpriced_count = 1;
  choices.step->can_save = true;
  samples.push_back({"provider-key-choices", std::move(choices)});

  Snapshot warning = SampleStep(urnet::SidecarProviderKeyStepWarning, urnet::SidecarProviderKeyActAllow);
  warning.step->text = "Example Code can spend from this key until its monthly limit is reached.";
  samples.push_back({"provider-key-warning", std::move(warning)});

  Snapshot remove = SamplePage();
  remove.step = SampleStep(urnet::SidecarProviderKeyStepConfirm, urnet::SidecarProviderKeyActRemove).step;
  remove.step->provider = "example";
  remove.step->name = "Example AI";
  samples.push_back({"provider-key-remove", std::move(remove)});
  return samples;
}

}  // namespace urnw::sidecar::bot
