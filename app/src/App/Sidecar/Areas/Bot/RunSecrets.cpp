// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/RunSecrets.h"

#include <algorithm>
#include <memory>
#include <utility>

#include "Sidecar/Areas/Settings/HarnessFiles.h"
#include "Sidecar/Areas/Settings/RedactionReach.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace controls = winrt::Microsoft::UI::Xaml::Controls;

using settings::PrivacyController;
using settings::AddCopies;
using settings::PrivacySnapshot;

namespace {

using Found = urnet::SidecarPrivacyRow;

// a kept one can be redacted too, and that is not a question
bool Asks(const Found& found) { return found.CanKeep; }

hstring LinesOf(const std::vector<hstring>& lines) {
  std::wstring text;
  for (const hstring& line : lines) {
    if (line.empty()) continue;
    if (!text.empty()) text += L"\n";
    text += line;
  }
  return hstring{text};
}

}  // namespace

bool HasSecretsToDecide(const PrivacySnapshot& snapshot) {
  const auto& found = ValuesOf(snapshot.now.Entries);
  return std::any_of(found.begin(), found.end(), Asks);
}

void AddSecrets(std::vector<kit::Item>& items, const PrivacySnapshot& snapshot, const std::string& runName,
                std::function<void()> open) {
  const auto& found = ValuesOf(snapshot.now.Entries);
  const int64_t count = std::count_if(found.begin(), found.end(), Asks);
  if (count == 0) return;
  items.push_back(
      {.key = "secrets",
       .part = kit::Group{{{.key = "secrets",
                            .title = runName.empty()
                                         ? Say("private_questions", CountIn(count))
                                         : SayCount("private_run_questions", count, CountIn(count), InSentence(runName)),
                            .whole = true,
                            .end = kit::End::Go(),
                            .press = std::move(open)}}}});
}

SheetParts SecretsSheet(const PrivacySnapshot& snapshot, bool busy, const AsksPrivacy& ask,
                        std::function<void()> redacts, std::function<void()> openPrivacy) {
  SheetParts sheet{.title = Loc("private_redacted")};
  const auto& found = ValuesOf(snapshot.now.Entries);
  int64_t count = 0;
  for (size_t at = 0; at < found.size(); ++at) {
    const Found& one = found[at];
    if (!Asks(one)) continue;
    ++count;
    // the version goes with it, so a decision is of the reading the person saw
    const auto decide = [&](const char* label, bool keep, bool all) {
      return kit::Action{.label = Loc(label),
                         .run =
                             [ask, redacts, version = snapshot.version, index = static_cast<int64_t>(at), keep, all] {
                               if (!keep) redacts();
                               ask([version, index, keep, all](const PrivacyController& c) {
                                 c.decide(version, index, keep, all);
                               });
                             },
                         .enabled = !busy};
    };
    kit::Attention question{
        .title = FactsLine({settings::FoundName(one),
                            one.Tail.empty() ? hstring{} : Say("private_ends", InSentence(one.Tail))}),
        .command = NameText(one.MaskedContext)};
    std::vector<hstring> lines{one.Recommended ? Loc("private_recommended") + L": " + Loc("private_redact") : hstring{},
                               FactsLine({NameText(one.Place), AgoText(one.FirstSeenMs)})};
    AddCopies(lines, ValuesOf(one.Caveats));
    question.text = LinesOf(lines);
    if (one.CanRedact) question.actions.push_back(decide("private_redact", false, false));
    question.actions.push_back(decide("private_keep", true, false));
    if (one.CanRedactAll) question.actions.push_back(decide("private_redact_all", false, true));
    sheet.items.push_back({.key = "secret-" + one.Key, .part = std::move(question)});
  }
  sheet.title = Say("private_questions", CountIn(count));
  if (std::any_of(found.begin(), found.end(),
                  [](const Found& one) { return Asks(one) && settings::LeavesCommits(one.NoteId); })) {
    sheet.items.push_back({.key = "commits", .part = kit::Note{Loc("private_commits")}});
  }
  if (snapshot.now.DeviceOnly) sheet.items.push_back({.key = "local", .part = kit::Note{Loc("private_local")}});
  sheet.items.push_back(
      {.key = "privacy", .part = kit::Actions{{{.label = Loc("private_title"), .run = std::move(openPrivacy)}}}});
  return sheet;
}

SheetParts RedactSheet(const PrivacySnapshot& snapshot, bool busy, const AsksPrivacy& ask) {
  const urnet::SidecarPrivacyPreview& preview = *snapshot.now.Preview;
  SheetParts sheet{.title = Loc("private_redact")};
  const auto add = [&sheet](std::string key, const hstring& text) {
    if (!text.empty()) sheet.items.push_back({.key = std::move(key), .part = kit::Words{text}});
  };
  add("counts", Say("private_counts", CountIn(preview.PlaceCount), CountIn(preview.RunCount), CountIn(preview.ExportCount)));
  if (0 < preview.MemoryCount + preview.ThreadCount + preview.OtherCount) {
    add("counts-more", Say("private_counts_more", CountIn(preview.MemoryCount), CountIn(preview.ThreadCount),
                           CountIn(preview.OtherCount)));
  }
  // a count that is not whole is never said as one that is
  if (!preview.Complete) add("incomplete", Loc("private_incomplete"));
  int number = 0;
  for (const std::string& repository : ValuesOf(preview.FileRepositories)) {
    add("repository-" + std::to_string(++number), Say("private_repository", InSentence(repository)));
  }
  std::vector<hstring> copies;
  AddCopies(copies, ValuesOf(preview.Caveats));
  add("sent-copies", LinesOf(copies));
  if (snapshot.now.DeviceOnly) add("local", Loc("private_local"));
  add("copies", Loc("private_copies"));
  add("commits", Loc("private_commits"));
  sheet.action = {.label = Loc("private_redact"),
                  .run =
                      [ask, version = snapshot.version] {
                        ask([version](const PrivacyController& c) { c.confirmPreview(version, true); });
                      },
                  .danger = true,
                  .busy = busy};
  return sheet;
}

SheetParts ReachSheet(const PrivacySnapshot& snapshot, std::function<void()> openFiles) {
  SheetParts sheet{.title = Loc("private_redacted"), .leave = Loc("close")};
  for (const hstring& line : settings::ReachLines(snapshot.now)) {
    sheet.items.push_back({.key = "reach-" + std::to_string(sheet.items.size()), .part = kit::Words{line}});
  }
  if (settings::HasHarnessFiles(snapshot.now)) {
    sheet.items.push_back(
        {.key = "files", .part = kit::Group{{settings::HarnessFilesRow(snapshot.now, std::move(openFiles))}}});
  }
  return sheet;
}

RedactMenu::RedactMenu(std::function<void(const hstring& selected)> redact,
                       std::function<void(const std::string& message)> erase) {
  // the menu fills itself each time it opens, and this comes after
  flyout_.Opening(Living([this, redact = std::move(redact), erase = std::move(erase)](const auto&, const auto&) {
    const auto block = flyout_.Target().try_as<controls::TextBlock>();
    if (!block) return;
    const auto add = [this](const char* label, std::function<void()> run) {
      controls::AppBarButton button;
      button.Label(Loc(label));
      button.Click(Living([this, run = std::move(run)](const auto&, const auto&) {
        flyout_.Hide();
        run();
      }));
      flyout_.SecondaryCommands().Append(button);
    };
    if (const hstring selected = block.SelectedText(); on_ && !selected.empty()) {
      add("private_redact", [redact, selected] { redact(selected); });
    }
    const std::string message = winrt::to_string(winrt::unbox_value_or<hstring>(block.Tag(), hstring{}));
    if (!message.empty()) add("record_erase_menu", [erase, message] { erase(message); });
  }));
}

void PreviewRedaction(const AsksPrivacy& ask, int64_t version, const hstring& selected) {
  const auto bytes = std::make_shared<std::string>(winrt::to_string(selected));
  if (bytes->empty()) return;
  ask([bytes, version](const PrivacyController& controller) {
    controller.preview(version, reinterpret_cast<const uint8_t*>(bytes->data()), static_cast<int32_t>(bytes->size()));
    SecureZeroMemory(bytes->data(), bytes->size());
  });
}

}  // namespace urnw::sidecar::bot
