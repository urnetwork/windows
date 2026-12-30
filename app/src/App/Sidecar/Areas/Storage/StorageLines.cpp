// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Storage/StorageLines.h"

#include <algorithm>
#include <map>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Bot/AgentParts.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Storage/Storage.h"
#include "Sidecar/Shell/Plans.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::storage {
namespace {

namespace automation = winrt::Microsoft::UI::Xaml::Automation;
using kit::hstring;
using winrt::Microsoft::UI::Xaml::Controls::TextBlock;

// the pure table goes by the sdk's own ids
static_assert(StorageToneOf(urnet::SidecarStorageLineToneTitle) == StorageTone::Title);
static_assert(StorageToneOf(urnet::SidecarStorageLineToneCaution) == StorageTone::Caution);
static_assert(StorageToneOf(urnet::SidecarStorageLineToneQuiet) == StorageTone::Quiet);
static_assert(StorageToneOf(urnet::SidecarStorageLineToneGood) == StorageTone::Good);
static_assert(StorageToneOf(urnet::SidecarStorageLineToneWaiting) == StorageTone::Waiting);
static_assert(StorageToneOf(urnet::SidecarStorageLineToneProgress) == StorageTone::Progress);
static_assert(StorageToneOf(urnet::SidecarStorageLineToneCard) == StorageTone::Card);
static_assert(StorageActOf(urnet::SidecarStorageActionStart) == StorageAct::Press);
static_assert(StorageActOf(urnet::SidecarStorageActionPause) == StorageAct::Press);
static_assert(StorageActOf(urnet::SidecarStorageActionResume) == StorageAct::Press);
static_assert(StorageActOf(urnet::SidecarStorageActionCancel) == StorageAct::Press);
static_assert(StorageActOf(urnet::SidecarStorageActionRefresh) == StorageAct::Press);
static_assert(StorageActOf(urnet::SidecarStorageActionMobileData) == StorageAct::Press);
static_assert(StorageActOf(urnet::SidecarStorageActionPauseSession) == StorageAct::Press);
static_assert(StorageActOf(urnet::SidecarStorageActionRemoveDevice) == StorageAct::Press);
static_assert(StorageActOf(urnet::SidecarStorageActionKeepDevice) == StorageAct::Press);
static_assert(StorageActOf(urnet::SidecarStorageActionGoOnWithout) == StorageAct::Press);
static_assert(StorageActOf(urnet::SidecarStorageActionLeave) == StorageAct::Leave);
static_assert(StorageActOf(urnet::SidecarStorageActionOpenPlan) == StorageAct::Plan);
static_assert(StorageActOf(urnet::SidecarStorageActionOpenPayment) == StorageAct::Payment);
static_assert(StorageActOf(urnet::SidecarStorageActionOpenCredit) == StorageAct::Credit);
static_assert(StorageActOf(urnet::SidecarStorageActionOpenHome) == StorageAct::Home);
static_assert(StorageActOf(urnet::SidecarStorageActionOpenTakeout) == StorageAct::Takeout);
static_assert(StorageActOf(urnet::SidecarStorageActionOpenExport) == StorageAct::Export);
static_assert(StorageActOf(urnet::SidecarStorageActionOpenSupport) == StorageAct::Support);
static_assert(StorageActOf(urnet::SidecarStorageActionOpenDevices) == StorageAct::Devices);
static_assert(StorageActOf(urnet::SidecarStorageActionOpenCopies) == StorageAct::Copies);
static_assert(StorageActOf(urnet::SidecarStorageActionUnlockEnclave) == StorageAct::Unlock);

// In whole minutes, and past ninety of them in hours.
hstring LengthText(int64_t millis) {
  const int64_t minutes = (std::max<int64_t>(0, millis) + 59'999) / 60'000;
  if (minutes <= 90) return bot::MinutesText(minutes);
  return bot::DurationText((minutes + 30) / 60 * 3600);
}

std::wstring PartText(StorageSays says, const SaidLine& line, const SaidPlace& place) {
  switch (says) {
    case StorageSays::Nothing:
      break;
    case StorageSays::Size:
      return SizeInSentence(line.byte_count);
    case StorageSays::Total:
      return SizeInSentence(line.total_byte_count);
    case StorageSays::Count:
      return std::wstring(CountText(line.count));
    case StorageSays::Name:
      return line.name.empty() ? InSentence(Loc("remote_harnesses_unnamed")) : InSentence(line.name);
    case StorageSays::Names:
      // each name in it is kept apart already
      return std::wstring(bot::NamesText(line.names));
    case StorageSays::Duration:
      return InSentence(LengthText(line.millis));
    case StorageSays::Day:
      return InSentence(DayText(line.at_millis));
    case StorageSays::Time:
      return InSentence(DateTimeText(line.at_millis));
    case StorageSays::Amount:
      return InSentence(kit::MoneyText(line.nano_usd, kit::MoneyForm::Balance));
    case StorageSays::Button:
      return InSentence(ButtonText(line.button_word_id));
    case StorageSays::Place:
      return InSentence(place.name.empty() ? Loc("app_name") : place.name);
    case StorageSays::From:
      return InSentence(place.from.empty() ? Loc("app_name") : place.from);
  }
  return {};
}

bool IsMarked(StorageTone tone) {
  return tone == StorageTone::Caution || tone == StorageTone::Good || tone == StorageTone::Waiting;
}

kit::Dot DotOf(StorageTone tone) {
  if (tone == StorageTone::Good) return kit::Dot::Good;
  return tone == StorageTone::Waiting ? kit::Dot::Waiting : kit::Dot::Caution;
}

// What the page is about now. A reader says the next one when it comes.
kit::Item TitleItem(const std::string& key, const hstring& words) {
  const auto make = [] {
    const auto title = kit::MakeText(L"KitHeadingTextStyle");
    title.TextWrapping(winrt::Microsoft::UI::Xaml::TextWrapping::Wrap);
    automation::AutomationProperties::SetHeadingLevel(title, automation::Peers::AutomationHeadingLevel::Level2);
    return title;
  };
  const auto update = [words](const kit::FrameworkElement& element) {
    const auto title = element.as<TextBlock>();
    if (title.Text() == words) return;
    const bool isNews = !title.Text().empty();
    title.Text(words);
    if (isNews) Announce(title);
  };
  return {.key = key, .part = kit::Custom{.make = make, .update = update}};
}

const char* ToneKey(StorageTone tone) {
  switch (tone) {
    case StorageTone::Text:
      break;
    case StorageTone::Title:
      return "title";
    case StorageTone::Caution:
      return "caution";
    case StorageTone::Quiet:
      return "quiet";
    case StorageTone::Good:
      return "good";
    case StorageTone::Waiting:
      return "waiting";
    case StorageTone::Progress:
      return "progress";
    case StorageTone::Card:
      return "card";
  }
  return "text";
}

}  // namespace

hstring LineText(const SaidLine& line, const SaidPlace& place) {
  const StorageLineWords* words = StorageLineWordsOf(line.word_id);
  if (!words) return {};
  // "This device" is a row's title, which most languages bend in a sentence
  if (place.here && words->says[1] == StorageSays::Place) {
    return Say("storage_move_done_here", PartText(words->says[0], line, place));
  }
  if (words->says[0] == StorageSays::Nothing) return Loc(line.word_id);
  const std::wstring first = PartText(words->says[0], line, place);
  if (words->counted) return SayCount(line.word_id, line.count, first);
  if (words->says[1] == StorageSays::Nothing) return Say(line.word_id, first);
  return Say(line.word_id, first, PartText(words->says[1], line, place));
}

hstring ButtonText(const std::string& wordId) { return IsStorageButtonWord(wordId) ? Loc(wordId) : hstring{}; }

kit::Item MarkedItem(const std::string& key, kit::Dot dot, const hstring& words) {
  return {.key = key,
          .part = kit::Group{
              {{.key = key, .title = words, .whole = true, .end = kit::End::Status(dot, {}), .says = words}}}};
}

void AddLines(std::vector<kit::Item>& items, const std::string& key, const std::vector<SaidLine>& lines,
              const SaidPlace& place) {
  // a line's place among those of its tone: what follows on one stands where it stood
  std::map<StorageTone, int> counts;
  for (size_t i = 0; i < lines.size(); ++i) {
    const SaidLine& line = lines[i];
    const hstring words = LineText(line, place);
    if (words.empty()) continue;
    const StorageTone tone = StorageToneOf(line.tone_id);
    const std::string id = key + "-" + ToneKey(tone) + "-" + std::to_string(counts[tone]++);
    switch (tone) {
      case StorageTone::Title:
        // the first says what the page is about, and another what follows it
        items.push_back(i == 0 ? TitleItem(id, words) : kit::Item{.key = id, .part = kit::SectionTitle{words}});
        break;
      case StorageTone::Caution:
      case StorageTone::Good:
      case StorageTone::Waiting:
        items.push_back(MarkedItem(id, DotOf(tone), words));
        break;
      case StorageTone::Quiet:
        items.push_back({.key = id, .part = kit::Note{words}});
        break;
      case StorageTone::Progress:
        items.push_back(
            {.key = id,
             .part = kit::ProgressLines{
                 .progress = kit::ProgressOfCount(line.byte_count, 0, line.total_byte_count), .words = words}});
        break;
      case StorageTone::Card:
        items.push_back({.key = id, .part = kit::Group{{{.key = id, .title = words, .whole = true}}}});
        break;
      case StorageTone::Text:
        items.push_back({.key = id, .part = kit::Words{words}});
        break;
    }
  }
}

SaidActions ActionsOf(const std::vector<SaidButton>& buttons, const std::string& busyId,
                      const std::function<void(const SaidButton&)>& press, const UnlockStands& unlock) {
  SaidActions actions;
  for (const SaidButton& button : buttons) {
    const StorageAct act = StorageActOf(button.action_id);
    const hstring words = ButtonText(button.word_id);
    if (act == StorageAct::Unknown || words.empty()) continue;
    kit::Action action{.label = words,
                       .run = [press, button] { press(button); },
                       .danger = button.danger,
                       .enabled = button.enabled && busyId.empty(),
                       .busy = !busyId.empty() && busyId == button.action_id,
                       .plain = !button.primary};
    if (act == StorageAct::Unlock) {
      action.enabled = button.enabled && unlock.can && !unlock.busy;
      action.busy = unlock.busy;
    }
    if (button.primary) {
      actions.foot.insert(actions.foot.begin(), std::move(action));
    } else if (act == StorageAct::Leave) {
      actions.foot.push_back(std::move(action));
    } else {
      actions.quiet.push_back(std::move(action));
    }
  }
  return actions;
}

SheetParts QuestionOf(const SaidButton& button, int64_t version, const SaidPlace& place, std::function<void()> run) {
  SheetParts parts;
  std::vector<SaidLine> lines = ValuesOf(button.confirm_lines);
  parts.asked = std::to_string(version);
  for (const SaidLine& line : lines) parts.asked += "\n" + winrt::to_string(LineText(line, place));
  if (!lines.empty()) {
    parts.title = LineText(lines.front(), place);
    lines.erase(lines.begin());
  }
  AddLines(parts.items, "question", lines, place);
  // the yes waits until all of it was in view
  parts.action = {.label = ButtonText(button.word_id),
                  .run = std::move(run),
                  .danger = button.danger,
                  .enabled = button.enabled,
                  .agrees = true};
  // "" is the sheet's own Cancel
  parts.leave = ButtonText(button.stay_word_id);
  return parts;
}

void OpenPlan(const ScreenContext& context) { context.plans->Open(urnet::SidecarComputeSheetPlans, "storage"); }

bool OpenPageOf(const ScreenContext& context, const std::string& actionId) {
  switch (StorageActOf(actionId)) {
    case StorageAct::Plan:
      OpenPlan(context);
      return true;
    case StorageAct::Credit:
      context.open({"T7", ""});
      return true;
    case StorageAct::Home:
      context.open({"ST7", kMoveHome});
      return true;
    case StorageAct::Takeout:
      context.open({kTakeout, ""});
      return true;
    case StorageAct::Export:
      context.open({"ST3", kStorageExport});
      return true;
    case StorageAct::Devices:
      context.open({"other_devices", ""});
      return true;
    case StorageAct::Copies:
      context.open({kStorageCopies, ""});
      return true;
    case StorageAct::Unknown:
    case StorageAct::Press:
    case StorageAct::Leave:
    case StorageAct::Payment:
    case StorageAct::Support:
    case StorageAct::Unlock:
      break;
  }
  return false;
}

void AddPlanEnd(std::vector<kit::Item>& items, const std::optional<urnet::SidecarStoragePlanEnd>& end,
                const ScreenContext& context) {
  if (!end) return;
  kit::Group card;
  for (const SaidLine& line : ValuesOf(end->lines)) {
    const hstring words = LineText(line);
    if (words.empty()) continue;
    const StorageTone tone = StorageToneOf(line.tone_id);
    if (tone == StorageTone::Title && card.rows.empty()) {
      items.push_back({.key = "plan-end-title", .part = kit::SectionTitle{words}});
    } else if (tone == StorageTone::Quiet && !card.rows.empty()) {
      // about the line above it
      hstring& under = card.rows.back().supporting;
      under = under.empty() ? words : under + L"\n" + words;
    } else {
      kit::Row row{.key = "plan-end-" + std::to_string(card.rows.size()), .title = words, .whole = true, .says = words};
      if (IsMarked(tone)) row.end = kit::End::Status(DotOf(tone), {});
      card.rows.push_back(std::move(row));
    }
  }
  if (!card.rows.empty()) items.push_back({.key = "plan-end", .part = std::move(card)});
  // each only opens a page
  SaidActions actions = ActionsOf(ValuesOf(end->buttons), {},
                                  [context](const SaidButton& button) { OpenPageOf(context, button.action_id); });
  const bool primary = !actions.foot.empty() && !actions.foot.front().plain;
  std::vector<kit::Action>& all = actions.foot;
  all.insert(all.end(), std::make_move_iterator(actions.quiet.begin()), std::make_move_iterator(actions.quiet.end()));
  if (all.empty()) return;
  items.push_back({.key = "plan-end-acts", .part = kit::Actions{.actions = std::move(all), .primary = primary}});
}

// ---- for the previews ------------------------------------------------------------

SaidLine SampleLine(const char* wordId, const char* toneId, const char* name) {
  SaidLine line;
  line.word_id = wordId;
  line.tone_id = toneId;
  line.name = name;
  line.byte_count = 4'100'000'000;
  line.total_byte_count = 12'400'000'000;
  line.count = 2;
  line.names = urnet::StringList{"old-notes", "site"};
  line.millis = 20 * 60'000;
  line.at_millis = 1'766'000'000'000;
  line.nano_usd = 1'240'000'000;
  line.button_word_id = "storage_move_offer_action";
  return line;
}

SaidButton SampleButton(const char* actionId, const char* wordId, bool primary) {
  SaidButton button;
  button.action_id = actionId;
  button.word_id = wordId;
  button.primary = primary;
  button.enabled = true;
  return button;
}

urnet::SidecarStoragePlanEnd SamplePlanEnd(const char* stateId, int64_t daysLeft) {
  urnet::SidecarStoragePlanEnd end;
  end.state_id = stateId;
  end.days_left = daysLeft;
  end.byte_count = 12'400'000'000;
  const std::string state = stateId;
  std::vector<SaidLine> lines{SampleLine("storage_end_title", urnet::SidecarStorageLineToneTitle)};
  if (state == urnet::SidecarStoragePlanEndDeleted || state == urnet::SidecarStoragePlanEndMoving) {
    lines.push_back(SampleLine(state == urnet::SidecarStoragePlanEndMoving ? "storage_end_moving" : "storage_end_deleted"));
    end.lines = std::move(lines);
    return end;
  }
  const bool soon = daysLeft <= 14;
  if (state == urnet::SidecarStoragePlanEndHeld) {
    lines.push_back(SampleLine("storage_end_held"));
  } else if (daysLeft == 0) {
    lines.push_back(SampleLine("storage_end_today", urnet::SidecarStorageLineToneCaution));
  } else {
    lines.push_back(SampleLine("storage_end_kept", soon ? urnet::SidecarStorageLineToneCaution
                                                        : urnet::SidecarStorageLineToneNone));
    lines.push_back(SampleLine("storage_end_days", urnet::SidecarStorageLineToneQuiet));
    lines.back().count = daysLeft;
  }
  lines.push_back(SampleLine("storage_end_what"));
  lines.push_back(SampleLine("storage_end_read_only", urnet::SidecarStorageLineToneQuiet));
  end.in_bar = state == urnet::SidecarStoragePlanEndKept && soon;
  end.lines = std::move(lines);
  end.buttons = std::vector<SaidButton>{SampleButton(urnet::SidecarStorageActionOpenHome, "storage_home_row", true),
                                        SampleButton(urnet::SidecarStorageActionOpenTakeout, "takeout_title"),
                                        SampleButton(urnet::SidecarStorageActionOpenPlan, "storage_end_renew")};
  return end;
}

}  // namespace urnw::sidecar::storage
