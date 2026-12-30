// The sentences and buttons of a storage's move and of a plan's end, as the sdk writes them
// (sidecar_storage_home.go), drawn one way wherever they stand: on the move's page, on
// Storage, on Compute balance and in the bar above the tabs. Which there are, in which order
// and with which numbers is the sdk's to say.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Sdk.h"
#include "Sidecar/Core/StorageLineWords.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::storage {

using SaidLine = urnet::SidecarStorageLine;
using SaidButton = urnet::SidecarStorageButton;

// Where the storage goes to, for the lines that say it.
struct SaidPlace {
  kit::hstring name;
  // it is this computer, which has words of its own in a sentence
  bool here = false;
  // where it comes from
  kit::hstring from;
};

// "" for a line or a button that this version has no words for.
kit::hstring LineText(const SaidLine& line, const SaidPlace& place = {});
kit::hstring ButtonText(const std::string& wordId);

// Each line by its tone. The keys of the items begin with `key`.
void AddLines(std::vector<kit::Item>& items, const std::string& key, const std::vector<SaidLine>& lines,
              const SaidPlace& place = {});

// The buttons of a page: the one it is for, what leaves it, and the quiet ones under the
// lines. One that this version doesn't know is in none of them.
struct SaidActions {
  std::vector<kit::Action> foot;
  std::vector<kit::Action> quiet;
};
// How the button that unlocks an enclave stands: its own controller says so, and not the move.
struct UnlockStands {
  bool can = false;
  bool busy = false;
};
// `busyId` is the action that is under way: it turns, and none takes a press meanwhile.
SaidActions ActionsOf(const std::vector<SaidButton>& buttons, const std::string& busyId,
                      const std::function<void(const SaidButton&)>& press, const UnlockStands& unlock = {});

// What a button with confirm_lines asks before it acts. `run` is the yes to exactly these
// lines, of the plan `version`.
SheetParts QuestionOf(const SaidButton& button, int64_t version, const SaidPlace& place, std::function<void()> run);

// Opens the page of an action that is this app's. False for one that isn't, or that only
// the move's own page can do: a payment, Support, an enclave's unlock, and what leaves it.
bool OpenPageOf(const ScreenContext& context, const std::string& actionId);
// Account, Plan.
void OpenPlan(const ScreenContext& context);

// The card of a plan that ended, over Storage and over Compute balance; nothing for none.
void AddPlanEnd(std::vector<kit::Item>& items, const std::optional<urnet::SidecarStoragePlanEnd>& end,
                const ScreenContext& context);

// A sentence with its mark. A reader says it when it becomes another.
kit::Item MarkedItem(const std::string& key, kit::Dot dot, const kit::hstring& words);

// For the previews.
SaidLine SampleLine(const char* wordId, const char* toneId = urnet::SidecarStorageLineToneNone, const char* name = "");
SaidButton SampleButton(const char* actionId, const char* wordId, bool primary = false);
// A plan's end with so many days left; 0 is the day that has come.
urnet::SidecarStoragePlanEnd SamplePlanEnd(const char* stateId, int64_t daysLeft);

}  // namespace urnw::sidecar::storage
