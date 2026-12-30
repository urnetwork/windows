// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/SecretSave.h"

#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Settings/PrivateInput.h"
#include "Sidecar/Areas/Settings/Settings.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::settings {
namespace {

using kit::hstring;

// Why the last press saved nothing, "" for none.
hstring ErrorWords(std::string_view id) {
  if (id.empty()) return {};
  if (id == urnet::SidecarSecretSaveErrorValue) return Loc("private_save_value_wrong");
  if (id == urnet::SidecarSecretSaveErrorPlace) return Loc("private_save_place_gone");
  if (id == urnet::SidecarSecretSaveErrorUnsure) return Loc("private_save_unsure");
  return Loc("private_save_failed");
}

}  // namespace

SecretSave::SecretSave(kit::FrameworkElement over, const ScreenContext& context, Acts acts)
    : over_(std::move(over)),
      context_(context),
      acts_(std::move(acts)),
      holder_(context_.host.MakeLoops(),
              [this](const std::shared_ptr<const Snapshot>& snapshot) { Take(snapshot.get()); }) {}

void SecretSave::Open() {
  const std::shared_ptr<const Attached> attached = context_.host.attached();
  if (open_ || !attached) return;
  Begin();
  Draw();
  holder_.Open([attached] { return attached->sidecar.openSecretSaveViewController(*attached->api); });
}

void SecretSave::Close(std::function<void()> then) {
  slot_.Close(std::move(then));
  End();
}

void SecretSave::ShowSample(const Snapshot& sample) {
  Begin();
  Take(&sample);
}

void SecretSave::Begin() {
  open_ = true;
  now_.reset();
  field_ = std::make_unique<SecretField>(
      SecretField::Settings{.changed = [this] { Draw(); }, .entered = [this] { Save(); }});
  // before the sheet is up: no picture of the window has it
  acts_.secret(true);
}

void SecretSave::End() {
  if (!std::exchange(open_, false)) return;
  holder_.Close();
  field_->Clear();
  now_.reset();
  acts_.secret(false);
}

void SecretSave::Take(const Snapshot* now) {
  if (!open_) return;
  now_ = now ? std::optional(*now) : std::nullopt;
  if (now_ && now_->saved) {
    Close(acts_.saved);
    return;
  }
  Draw();
}

void SecretSave::Draw() {
  if (open_) slot_.Show(over_, context_, Parts(), [this] { End(); });
}

SheetParts SecretSave::Parts() {
  SheetParts sheet{.title = Loc("private_save_title")};
  sheet.items.push_back({.key = "intro", .part = kit::Words{Loc("private_save_intro")}});
  AddPlaces(sheet.items);
  // with nothing to save it for there is nothing to fill in
  if (!now_ || ValuesOf(now_->places).empty()) return sheet;
  AddName(sheet.items);
  sheet.items.push_back(field_->Of("value", Loc("private_secret"), Loc("private_save_value_line"), kit::Tone::Neutral,
                                   !now_->saving));
  sheet.items.push_back({.key = "redacted", .part = kit::Note{Loc("private_save_redacted")}});
  AddSaid(sheet.foot, "error", ErrorWords(now_->error_id), kit::Tone::Danger);
  sheet.action = {.label = Loc("save"), .run = [this] { Save(); }, .enabled = CanSave(), .busy = now_->saving};
  return sheet;
}

void SecretSave::AddPlaces(std::vector<kit::Item>& items) {
  items.push_back({.key = "places-title", .part = kit::SectionTitle{Loc("private_save_place")}});
  using Read = std::decay_t<decltype(*now_->read)>;
  kit::Read read{.view = ViewOfRead(now_ ? now_->read : std::optional<Read>{},
                                    {.empty = std::wstring(Loc("private_save_no_place")),
                                     .failed = std::wstring(Loc("connections_failed"))}),
                 .action = kit::Action{.label = Loc("settings_connected_services"),
                                       .run = [this] { Close(acts_.services); }},
                 .retry = [this] { holder_.Act([](const Controller& c) { c.refresh(); }); }};
  items.push_back({.key = "places-read", .part = std::move(read)});
  if (!now_) return;
  kit::Group group;
  for (const auto& place : ValuesOf(now_->places)) {
    group.rows.push_back(
        {.key = "place-" + place.key,
         .title = NameText(place.label),
         .whole = true,
         .supporting = bot::RowLines({bot::PathText(place.address), AddressWords(place.address_flag)}),
         .end = kit::End::Choice(place.chosen),
         .enabled = !now_->saving,
         .press = [this, key = place.key] { holder_.Act([key](const Controller& c) { c.choose(key); }); }});
  }
  if (!group.rows.empty()) items.push_back({.key = "places", .part = std::move(group)});
}

void SecretSave::AddName(std::vector<kit::Item>& items) {
  hstring line = Loc("private_save_name_line");
  if (now_->name_error_id == urnet::SidecarSecretSaveNameCharacters) {
    line = Say("private_save_name_characters", now_->name_character_count);
  } else if (now_->name_error_id == urnet::SidecarSecretSaveNameTaken) {
    line = Loc("private_save_name_taken");
  }
  items.push_back({.key = "name",
                   .part = kit::Field{.label = Loc("name_label"),
                                      .text = winrt::to_hstring(now_->name),
                                      .enabled = !now_->saving,
                                      .line = line,
                                      .tone = now_->name_error_id.empty() ? kit::Tone::Neutral : kit::Tone::Danger,
                                      // agents ask for it by exactly this
                                      .exact = true,
                                      .edited = [this](std::string name) {
                                        holder_.Act([name = std::move(name)](const Controller& c) { c.setName(name); });
                                      }}});
}

bool SecretSave::CanSave() const { return now_ && now_->can_save && !now_->saving && !field_->empty(); }

void SecretSave::Save() {
  if (!CanSave()) return;
  // the field is empty from the press on
  holder_.Act([value = field_->Take()](const Controller& c) { c.save(value->data(), value->size()); });
  Draw();
}

}  // namespace urnw::sidecar::settings
