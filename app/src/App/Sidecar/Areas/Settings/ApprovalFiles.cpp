// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/ApprovalFiles.h"

#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "PageContext.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/PictureOf.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::settings {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using kit::hstring;
using pages::Loc;

void ApprovalFiles::Add(std::vector<kit::Item>& items, const urnet::SidecarApprovalDetail& detail) {
  if (approval_ != detail.approval_id) {
    Leave();
    approval_ = detail.approval_id;
  }
  if (!detail.files) return;
  const auto& files = ValuesOf(detail.files->files);
  if (files.empty()) return;
  items.push_back({.key = "files-title", .part = kit::SectionTitle{Loc("approval_field_files")}});
  // the core's own words for why this device takes no approval of them
  if (detail.files->withheld) AddSaid(items, "files-withheld", NameText(*detail.files->withheld), kit::Tone::Caution);
  kit::Group group;
  for (const auto& file : files) {
    const bool failed = failed_.contains(file.index);
    kit::Row row{.key = "file-" + std::to_string(file.index),
                 .title = NameText(file.name),
                 .whole = true,
                 .supporting = FactsLine({NameText(file.type), SizeText(file.byte_count),
                                          failed ? Loc("approval_file_failed") : hstring{}}),
                 .supportingTone = failed ? kit::Tone::Danger : kit::Tone::Neutral};
    // the text of the request has it whole already
    if (!file.in_text.value_or(false)) {
      row.end = kit::End::Act({.label = Loc(opened_.contains(file.index) ? "approval_file_again" : "approval_file_open"),
                               .run = [this, index = file.index] { Open(index); },
                               .enabled = !reading_,
                               .busy = reading_ == file.index});
    }
    group.rows.push_back(std::move(row));
  }
  items.push_back({.key = "files", .part = std::move(group)});
}

void ApprovalFiles::Leave() {
  if (approval_.empty()) return;
  acts_.close();
  approval_.clear();
  opened_.clear();
  failed_.clear();
  reading_.reset();
  frames_.revoke();
}

void ApprovalFiles::Open(int64_t index) {
  if (reading_) return;
  reading_ = index;
  acts_.changed();
  const auto shows = [alive = std::weak_ptr<bool>(alive_), this, approval = approval_, index] {
    return !alive.expired() && approval == approval_ && reading_ == index;
  };
  acts_.read(approval_, index, [this, shows, index](const File& file) {
    if (!shows()) return;
    if (!file) return Opened(index, false);
    if (!file->image || file->image->empty()) {
      Show(index, file, nullptr);
      return Opened(index, true);
    }
    PictureOf(*file->image, [this, shows, file, index](const xaml::Media::Imaging::BitmapImage& picture) {
      if (!shows()) return;
      if (picture) Show(index, file, picture);
      Opened(index, picture != nullptr);
    });
  });
}

void ApprovalFiles::Opened(int64_t index, bool shown) {
  reading_.reset();
  if (shown) {
    opened_.insert(index);
    failed_.erase(index);
  } else {
    failed_.insert(index);
  }
  acts_.changed();
}

void ApprovalFiles::SayDrawn(const kit::FrameworkElement& part, int64_t index) {
  const std::weak_ptr<bool> alive = alive_;
  part.Loaded([this, alive, part = winrt::make_weak(part), approval = approval_, index](const auto&, const auto&) {
    if (alive.expired() || approval != approval_) return;
    frames_ = xaml::Media::CompositionTarget::Rendering(
        winrt::auto_revoke, [this, alive, part, approval, index, laid = false](const auto&, const auto&) mutable {
          if (alive.expired()) return;
          const kit::FrameworkElement shown = part.get();
          const bool there = shown && shown.IsLoaded() && approval == approval_;
          // the sheet was closed before it had drawn the file
          if (!there) return frames_.revoke();
          // this frame draws what was laid out, and only the next one says so
          if (!std::exchange(laid, 0 < shown.ActualHeight())) return;
          const auto drawn = acts_.drawn;
          const std::string of = approval;
          const int64_t at = index;
          // last: what this holds goes with it
          frames_.revoke();
          drawn(of, at);
        });
  });
}

void ApprovalFiles::Show(int64_t index, const File& file, const xaml::Media::Imaging::BitmapImage& picture) {
  const hstring name = NameText(file->name);
  SheetParts sheet{.title = name, .leave = Loc("close")};
  if (picture) {
    sheet.items.push_back({.key = "picture", .part = kit::Custom{.make = [this, index, picture, name] {
                             controls::Image image;
                             image.Source(picture);
                             image.Stretch(xaml::Media::Stretch::Uniform);
                             // never larger than it is
                             image.MaxWidth(picture.PixelWidth());
                             image.HorizontalAlignment(xaml::HorizontalAlignment::Left);
                             xaml::Automation::AutomationProperties::SetName(image, name);
                             SayDrawn(image, index);
                             return image;
                           }}});
  } else {
    // the sdk escaped it: it is shown as it is, and can be selected
    sheet.items.push_back(
        {.key = "text", .part = kit::Words{winrt::to_hstring(file->text.value_or("")), kit::WordsUse::Code}});
    // laid out after the text, so the text is there once this is
    sheet.items.push_back({.key = "end", .part = kit::Custom{.make = [this, index] {
                             controls::Border end;
                             end.Height(1);
                             SayDrawn(end, index);
                             return end;
                           }}});
  }
  acts_.show(std::move(sheet));
}

}  // namespace urnw::sidecar::settings
