// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Support/SupportSheets.h"

#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>

#include "PageContext.h"
#include "Sidecar/Areas/Settings/DisclosureText.h"
#include "Sidecar/Areas/Support/SupportImages.h"
#include "Sidecar/Areas/Support/SupportParts.h"
#include "Sidecar/Kit/FlowPanel.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::support {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using pages::Loc;

namespace {

using File = urnet::SidecarSupportFile;

constexpr double kTight = kit::kSpaceS;
constexpr int kThumbnailSize = 72;
constexpr int kPictureSize = 480;
constexpr wchar_t kGlyphRemove[] = L"\uE711";

void AddWords(std::vector<kit::Item>& items, const char* part, const hstring& text,
              kit::WordsUse use = kit::WordsUse::Body) {
  items.push_back({.key = part, .part = kit::Words{text, use}});
}

// Each picture as it will be sent, small: a press shows it whole.
kit::Item PicturesItem(const std::vector<File>& files, const AttachView& view, const Asks& ask) {
  std::string shown;
  for (const File& file : files) shown += file.key + "\n";
  return {.key = "pictures",
          .part = kit::Custom{
              .make = [] { return winrt::make<kit::FlowPanel>(kTight, kTight).as<kit::FrameworkElement>(); },
              .update = [files, shown = winrt::to_hstring(shown), show = view.showPicture,
                         ask](const kit::FrameworkElement& element) {
                // a picture that is there is not read again
                if (element.Tag() && winrt::unbox_value_or<hstring>(element.Tag(), L"") == shown) return;
                element.Tag(winrt::box_value(shown));
                const auto cells = element.as<controls::Panel>().Children();
                cells.Clear();
                for (const File& file : files) {
                  const controls::Image picture = MakePicture(file.path, kThumbnailSize);
                  picture.Stretch(xaml::Media::Stretch::UniformToFill);
                  controls::Border frame;
                  frame.Style(kit::StyleOf(L"SupportPictureStyle"));
                  frame.Child(picture);
                  const controls::Button open =
                      kit::MakeButton({.run = [show, key = file.key] { show(key); }}, kit::Weight::Text);
                  open.Padding(xaml::ThicknessHelper::FromUniformLength(0));
                  open.Content(frame);
                  xaml::Automation::AutomationProperties::SetName(
                      open, FactsLine({Loc("support_preview"), NameText(file.name)}));
                  controls::StackPanel cell;
                  cell.Children().Append(open);
                  const controls::Button remove =
                      MakeIconButton(kGlyphRemove, FactsLine({Loc("remove"), NameText(file.name)}),
                                     [ask, key = file.key] { ask([key](const Controller& c) { c.removeFile(key); }); });
                  remove.HorizontalAlignment(xaml::HorizontalAlignment::Center);
                  cell.Children().Append(remove);
                  cells.Append(cell);
                }
              }}};
}

SheetParts PictureSheet(const File& file, const AttachView& view) {
  SheetParts sheet{.title = Loc("support_attach_title")};
  sheet.items.push_back({.key = "picture-title", .part = kit::SectionTitle{Loc("support_preview")}});
  sheet.items.push_back({.key = "picture-" + file.key,
                         .part = kit::Custom{.make =
                                                 [path = file.path, name = file.name] {
                                                   const controls::Image picture = MakePicture(path, kPictureSize);
                                                   picture.Stretch(xaml::Media::Stretch::Uniform);
                                                   xaml::Automation::AutomationProperties::SetName(picture,
                                                                                                   NameText(name));
                                                   return picture.as<kit::FrameworkElement>();
                                                 },
                                             .update = [](const kit::FrameworkElement&) {}}});
  sheet.action = {.label = Loc("back"), .run = [show = view.showPicture] { show({}); }, .plain = true};
  return sheet;
}

// Every event of the support bundle, as support would read it.
SheetParts BundleSheet(const urnet::SidecarSupportBundle& bundle, const Asks& ask) {
  SheetParts sheet{.title = Loc("support_attach_title")};
  sheet.items.push_back({.key = "bundle-title", .part = kit::SectionTitle{Loc("support_attach_bundle")}});
  const hstring events = SayCount("support_bundle_events", bundle.event_count, bundle.event_count);
  const ReadView view = ViewOfRead(
      bundle.read, {.empty = std::wstring(events), .failed = std::wstring(Loc("load_failed"))});
  sheet.items.push_back(
      {.key = "bundle-read",
       .part = kit::Read{.view = view, .retry = [ask] { ask([](const Controller& c) { c.readBundle(); }); }}});
  if (bundle.read && bundle.read->state == urnet::SidecarReadContent) {
    AddWords(sheet.items, "bundle-count", events);
    if (0 < bundle.omitted_count) {
      sheet.items.push_back(
          {.key = "bundle-omitted",
           .part = kit::Note{SayCount("support_bundle_omitted", bundle.omitted_count, bundle.omitted_count)}});
    }
    AddWords(sheet.items, "bundle-text", winrt::to_hstring(bundle.text), kit::WordsUse::Code);
  }
  sheet.action = {
      .label = Loc("back"), .run = [ask] { ask([](const Controller& c) { c.closeBundle(); }); }, .plain = true};
  return sheet;
}

// This computer's logs: switched on, the whole text is shown first, and only its Add adds them.
void AddDeviceLogsRow(std::vector<kit::Item>& items, const urnet::SidecarSupportDeviceLogs& logs, const Asks& ask) {
  const hstring title = Loc("support_attach_device_logs_computer");
  const auto read = [ask] { ask([](const Controller& c) { c.readDeviceLogs(); }); };
  const bool added = logs.state_id == urnet::SidecarSupportDeviceLogsAdded;
  const bool failed = logs.state_id == urnet::SidecarSupportDeviceLogsFailed;
  kit::Row row{.key = "device-logs", .title = title, .supporting = Loc("support_device_logs_hint")};
  if (added) row.supporting = SizeText(logs.byte_count);
  if (failed) row.supporting = Loc("support_device_logs_failed");
  if (logs.state_id == urnet::SidecarSupportDeviceLogsReading) {
    row.end = kit::End::Busy(title);
  } else {
    row.end = kit::End::Switch(added, [ask, read](bool on) {
      if (on) {
        read();
      } else {
        ask([](const Controller& c) { c.removeDeviceLogs(); });
      }
    });
  }
  kit::Group group{{std::move(row)}};
  if (added) {
    group.rows.push_back(
        {.key = "device-logs-preview", .title = Loc("support_preview"), .end = kit::End::Go(), .press = read});
  } else if (failed) {
    group.rows.push_back({.key = "device-logs-retry", .title = Loc("retry"), .end = kit::End::Go(), .press = read});
  }
  items.push_back({.key = "logs", .part = std::move(group)});
}

}  // namespace

SheetParts DeviceLogsSheet(const urnet::SidecarSupportDeviceLogs& logs, int number, LogPartReader read,
                           const Asks& ask) {
  SheetParts sheet{.title = Loc("support_device_logs_title")};
  AddWords(sheet.items, "logs-warning", Loc("support_device_logs_warning"));
  sheet.items.push_back({.key = "logs-text-" + std::to_string(number),
                         .part = kit::Custom{.make = [count = logs.part_count,
                                                      read = std::move(read)] { return MakeLogText(count, read); },
                                             .update = [](const kit::FrameworkElement&) {}}});
  if (!logs.can_add) {
    sheet.foot.push_back({.key = "logs-full", .part = kit::Words{Loc("support_device_logs_files_full")}});
  }
  sheet.action = {.label = Loc("support_device_logs_add"),
                  .run = [ask] { ask([](const Controller& c) { c.addDeviceLogs(); }); },
                  .enabled = logs.can_add};
  return sheet;
}

SheetParts NoticeSheet(const Snapshot& snapshot, const Asks& ask) {
  const urnet::SidecarDisclosureText& notice = *snapshot.notice;
  SheetParts sheet{.title = notice.acknowledged ? Loc("support_urnetwork") : Loc("support_first_title")};
  hstring error;
  if (snapshot.notice_error_id == urnet::SidecarSupportNoticeErrorChanged) {
    error = Loc("support_notice_changed");
  } else if (!snapshot.notice_error_id.empty()) {
    error = Loc("support_not_saved");
  }
  AddSaid(sheet.items, "notice-error", error, kit::Tone::Danger);
  AddDisclosure(sheet.items, notice);
  if (!notice.acknowledged) {
    // exactly the text on screen is the one that is agreed to
    sheet.action = {.label = Loc("support_understand"),
                    .run =
                        [ask, version = notice.text_version, revision = notice.text_revision, locale = notice.locale] {
                          ask([version, revision, locale](const Controller& c) {
                            c.acknowledgeNotice(version, revision, locale);
                          });
                        },
                    .busy = snapshot.notice_busy,
                    .agrees = true};
    sheet.asked = DisclosureKey(notice);
  }
  return sheet;
}

SheetParts AttachSheet(const Snapshot& snapshot, const AttachView& view, const Asks& ask) {
  if (snapshot.bundle) return BundleSheet(*snapshot.bundle, ask);
  static const urnet::SidecarSupportAttachments nothing;
  const auto& selection = snapshot.selection ? *snapshot.selection : nothing;
  // this computer's logs count as one of the files, and have a row of their own
  std::vector<File> files = ValuesOf(selection.files);
  const auto fileCount = static_cast<int64_t>(files.size());
  std::erase_if(files, [](const File& file) { return file.device_logs; });
  for (const File& file : files) {
    if (file.key == view.picture) return PictureSheet(file, view);
  }

  SheetParts sheet{.title = Loc("support_attach_title")};
  const bool busy = view.picking || snapshot.selection_busy;
  const auto count = static_cast<int64_t>(files.size());
  kit::Row screenshot{.key = "screenshot",
                      .title = Loc("support_attach_screenshot"),
                      .supporting = count == 0 ? hstring{} : SayCount("support_screenshots", count, count)};
  if (busy) {
    screenshot.end = kit::End::Busy(Loc("support_attach_screenshot"));
  } else if (files.empty()) {
    screenshot.end = kit::End::Act({.label = Loc("choose_photo"), .run = view.pick});
  } else {
    screenshot.end = kit::End::Switch(selection.files_checked, [ask](bool on) {
      ask([on](const Controller& c) { c.setFilesChecked(on); });
    });
  }
  sheet.items.push_back({.key = "screenshots", .part = kit::Group{{std::move(screenshot)}}});
  if (!files.empty()) {
    sheet.items.push_back(PicturesItem(files, view, ask));
    if (fileCount < snapshot.file_max_count && !busy) {
      sheet.items.push_back(
          {.key = "more", .part = kit::Actions{{{.label = Loc("choose_photo"), .run = view.pick}}}});
    }
  }
  hstring refused;
  if (snapshot.selection_error_id == urnet::SidecarSupportFileErrorLimit) {
    refused = SayCount("support_image_limit", snapshot.file_max_count, snapshot.file_max_count);
  } else if (view.pickFailed || snapshot.selection_error_id == urnet::SidecarSupportFileErrorRefused) {
    refused = Loc("support_image_refused");
  }
  AddSaid(sheet.items, "refused", refused, kit::Tone::Danger);

  kit::Row bundle{.key = "bundle",
                  .title = Loc("support_attach_bundle"),
                  .supporting = Loc("support_attach_bundle_line"),
                  .end = kit::End::Switch(selection.bundle_checked, [ask](bool on) {
                    ask([on](const Controller& c) { c.setBundleChecked(on); });
                  })};
  kit::Row preview{.key = "preview",
                   .title = Loc("support_preview"),
                   .end = kit::End::Go(),
                   .press = [ask] { ask([](const Controller& c) { c.readBundle(); }); }};
  sheet.items.push_back({.key = "bundles", .part = kit::Group{{std::move(bundle), std::move(preview)}}});
  if (snapshot.device_logs) AddDeviceLogsRow(sheet.items, *snapshot.device_logs, ask);
  sheet.items.push_back({.key = "note", .part = kit::Note{Loc("support_attach_note")}});

  const int64_t checked = selection.checked_count;
  sheet.action = {.label = checked == 0 ? Loc("done") : SayCount("support_attach_add", checked, checked),
                  .run = [ask] { ask([](const Controller& c) { c.attach(); }); },
                  .enabled = !busy};
  return sheet;
}

SheetParts AgentsSheet(const Snapshot& snapshot, const Asks& ask,
                       const std::optional<urnet::SidecarSupportAutomaticSnapshot>& automatic,
                       std::function<void(bool on)> setAutomatic) {
  SheetParts sheet{.title = Loc("support_agents")};
  const urnet::SidecarSupportAgents agents = *snapshot.agents;
  AddSaid(sheet.items, "error",
          snapshot.failed_act_id == urnet::SidecarSupportActAgents ? Loc("support_not_saved") : hstring{},
          kit::Tone::Danger);
  const auto policy = [](bool off) { return off ? Loc("support_agents_policy") : hstring{}; };
  kit::Row write{.key = "may-write",
                 .title = Loc("support_agents_write"),
                 .supporting = policy(agents.network_write_off),
                 .end = kit::End::Switch(agents.may_write,
                                         [ask, agents](bool on) {
                                           ask([agents, on](const Controller& c) { c.setAgents(on, agents.may_attach); });
                                         }),
                 .enabled = !agents.busy && !agents.network_write_off};
  kit::Row attach{.key = "may-attach",
                  .title = Loc("support_agents_logs"),
                  .supporting = policy(agents.network_attach_off),
                  .end = kit::End::Switch(agents.may_attach,
                                          [ask, agents](bool on) {
                                            ask([agents, on](const Controller& c) { c.setAgents(agents.may_write, on); });
                                          }),
                  .enabled = !agents.busy && !agents.network_write_off && !agents.network_attach_off &&
                             agents.may_write};
  sheet.items.push_back({.key = "agents", .part = kit::Group{{std::move(write), std::move(attach)}}});
  if (automatic && automatic->shown) {
    sheet.items.push_back(
        {.key = "automatic",
         .part = kit::Group{{{.key = "automatic",
                              .title = Loc("support_automatic"),
                              .whole = true,
                              .supporting = automatic->on ? Say("support_automatic_until",
                                                                InSentence(DayText(automatic->until_millis)))
                                                          : policy(automatic->network_off),
                              .end = kit::End::Switch(automatic->on, std::move(setAutomatic)),
                              .enabled = automatic->can_set}}}});
    // what a report holds, before it is turned on
    sheet.items.push_back(
        {.key = "automatic-holds", .part = kit::Note{Say("support_automatic_detail", automatic->day_count)}});
    AddSaid(sheet.items, "automatic-error", automatic->failed ? Loc("support_not_saved") : hstring{}, kit::Tone::Danger);
  }
  return sheet;
}

SheetParts ErasureSheet(const urnet::SidecarSupportErasure& erasure, const Asks& ask) {
  SheetParts sheet{.title = Loc("support_erase_title")};
  const bool offered = erasure.state_id == urnet::SidecarSupportErasureOffered;
  const bool failed = erasure.state_id == urnet::SidecarSupportErasureFailed;
  const std::wstring entry = InSentence(erasure.entry);
  hstring words;
  if (offered) {
    words = Say("support_erase_text", entry);
  } else if (erasure.state_id == urnet::SidecarSupportErasureRuns) {
    words = Say("support_erase_runs", entry);
  } else if (erasure.state_id == urnet::SidecarSupportErasureDone) {
    words = Say("support_erase_done", entry);
  } else {
    words = Say("support_erase_failed", entry);
  }
  AddSaid(sheet.items, "words", words, kit::Tone::Neutral);
  // it stopped for now, and this device goes on by itself
  if (erasure.waits) AddSaid(sheet.items, "waits", Loc("support_record_waiting"), kit::Tone::Neutral);
  // also once it is done: what this device couldn't read is still there
  if (erasure.unread_count != 0) AddSaid(sheet.items, "unread", Loc("support_record_unread"), kit::Tone::Caution);
  if (erasure.team_keeps_row) sheet.items.push_back({.key = "team", .part = kit::Note{Loc("support_erase_team")}});
  if (offered || failed) {
    sheet.action = {.label = failed ? Loc("retry") : Loc("support_erase"),
                    // the item this question names, and no other
                    .run =
                        [ask, entry = erasure.entry] {
                          ask([entry](const auto& c) {
                            // sdk 21b89b21 takes the item
                            if constexpr (requires { c.eraseRecord(entry); }) {
                              c.eraseRecord(entry);
                            } else {
                              c.eraseRecord();
                            }
                          });
                        },
                    .danger = true};
  }
  return sheet;
}

SheetParts SecretSheet(const Snapshot& snapshot, const Asks& ask) {
  SheetParts sheet{.title = Loc("support_secret_title")};
  AddWords(sheet.items, "words", Loc("support_secret_text"));
  if (!snapshot.secret_file_name.empty()) {
    sheet.items.push_back(
        {.key = "file", .part = kit::Note{Say("support_secret_file", InSentence(snapshot.secret_file_name))}});
  }
  sheet.action = {.label = Loc("support_send_anyway"),
                  .run = [ask] { ask([](const Controller& c) { c.sendAnyway(); }); },
                  .danger = true};
  return sheet;
}

}  // namespace urnw::sidecar::support
