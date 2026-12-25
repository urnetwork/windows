// The person's own provider keys, a part of the Plans page (DESIGN-UI.md A7 to A9): a row
// for each provider and address, a key's page, and the steps of an act. The controller
// says what is allowed and what comes next.
//
// A key is a secret: it stands in its step's field until the press that hands it over, and
// nowhere else. Nothing here ever gets one back.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Areas/Settings/SecretField.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::bot {

class ProviderKeys {
 public:
  using Controller = urnet::SidecarProviderKeysViewController;
  using Snapshot = urnet::SidecarProviderKeysSnapshot;

  struct Calls {
    std::function<void(std::function<void(const Controller&)>)> act;
    // something that no snapshot tells changed: the page draws it all again
    std::function<void()> changed;
    // where the calls with a key leave from (T24)
    std::function<void(const std::string& key)> openExits;
  };

  // What is open over the list: a key's page, or a step.
  struct Page {
    // another one is another page, with nothing of the last one's
    std::string id;
    // the list's row that it is about
    std::string row;
    kit::hstring title;
    std::function<void()> back;
    std::vector<kit::Item> items;
    std::vector<kit::Action> foot;
    std::vector<kit::Action> menu;
    // what its button agrees to, whole; "" where none does
    std::string asked;
  };

  explicit ProviderKeys(Calls calls);

  void Take(const Snapshot* snapshot);

  // The list, under the plans.
  void AddTo(std::vector<kit::Item>& items);
  // The row of a key, or of the first one to connect for "", which takes the focus.
  std::string RowOf(const std::string& key) const;
  std::optional<Page> Open();

  // The question before a removal, or a model's price: "" for none.
  std::string Sheet() const;
  SheetParts DrawSheet();
  void LeftSheet();

  // The step with the key's field is open: the window stays out of captures.
  bool HasKeyField() const { return field_ != nullptr; }
  void HideKey();

 private:
  using Key = urnet::SidecarProviderKeyRow;
  using Step = urnet::SidecarProviderKeyStep;
  using Model = urnet::SidecarProviderKeyModelRow;

  bool IsFree() const { return !shown_->step; }
  const Step* StepNow() const { return shown_ && shown_->step ? &*shown_->step : nullptr; }
  const Model* Priced() const;
  std::function<void()> Does(std::function<void(const Controller&)> act) const;
  // Goes on with what the step shows.
  std::function<void()> Proceeds() const;

  kit::Row KeyRow(const Key& key) const;
  void AddError(std::vector<kit::Item>& items);

  Page KeyPage(const urnet::SidecarProviderKeyPage& page);
  void AddNotice(std::vector<kit::Item>& items, const std::string& notice, const Key& key) const;
  void AddMonth(std::vector<kit::Item>& items, const Key& key) const;
  void AddApps(std::vector<kit::Item>& items, const urnet::SidecarProviderKeyPage& page) const;
  void AddUsage(std::vector<kit::Item>& items, const urnet::SidecarProviderKeyPage& page);

  Page StepPage();
  void AddStepError(std::vector<kit::Item>& items, const Step& step) const;
  void AddAddress(Page& page, const Step& step);
  void AddTerms(Page& page, const Step& step) const;
  void AddKeyField(Page& page, const Step& step);
  void AddChoices(Page& page, const Step& step);
  void AddModels(Page& page, const Step& step);
  void SubmitAddress();
  void SubmitKey();
  void AddModel();
  void SendPrice();

  const Calls calls_;
  std::optional<Snapshot> shown_;
  bool allTime_ = false;

  // of the step that is open: which it is, and what the person typed there
  std::string stepId_;
  int64_t fill_ = 0;
  std::string label_;
  std::string address_;
  std::string workspace_;
  std::string limit_;
  std::string search_;
  std::string added_;
  int64_t addedFill_ = 0;
  std::unique_ptr<settings::SecretField> field_;
  // the model whose price is entered, by its key
  std::string priced_;
  std::string input_;
  std::string output_;
};

// To look at with no account. None has a key in it.
struct KeySample {
  const char* name;
  ProviderKeys::Snapshot snapshot;
};
std::vector<KeySample> KeySamples();

}  // namespace urnw::sidecar::bot
