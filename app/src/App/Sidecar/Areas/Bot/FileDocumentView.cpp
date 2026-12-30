// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/FileDocumentView.h"

#include <chrono>
#include <utility>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/FileCards.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace controls = winrt::Microsoft::UI::Xaml::Controls;

namespace {

constexpr std::chrono::seconds kRefusedFor{6};
constexpr char kAsPage[] = "page";
constexpr char kAsText[] = "text";

}  // namespace

std::shared_ptr<FileDocumentView> FileDocumentView::Make(FileHost host) {
  const std::shared_ptr<FileDocumentView> made(new FileDocumentView(std::move(host)));
  made->Build();
  return made;
}

void FileDocumentView::Build() {
  lines_ = kit::Column::MakeHead();
  tools_ = std::make_unique<FileTools>(Loc("file_doc_tools"));
  head_.Spacing(kit::kSpaceS);
  head_.Children().Append(lines_->root());
  head_.Children().Append(tools_->root());
  facts_ = kit::Column::Make();
  if (!host_.sample) elsewhere_ = FileElsewhere::Make(host_.file, host_.context.tell);
  refusedEnds_ = head_.DispatcherQueue().CreateTimer();
  refusedEnds_.Interval(kRefusedFor);
  refusedEnds_.IsRepeating(false);
  refusedEnds_.Tick([weak = weak_from_this()](const auto&, const auto&) {
    const auto self = weak.lock();
    if (!self) return;
    self->refused_.clear();
    self->DrawHead();
  });
}

bool FileDocumentView::Show(const urnet::FileEditorView& view) {
  document_ = view.document;
  if (!document_) {
    Clear();
    return false;
  }
  const urnet::FileDocument& document = *document_;
  // each act that did nothing says so, also the same one twice
  if (std::exchange(refusedAt_, document.revision) != document.revision || refused_ != document.refused_id) {
    refused_ = document.refused_id;
    refusedEnds_.Stop();
    if (!refused_.empty()) refusedEnds_.Start();
  }
  DrawHead();
  if (elsewhere_) elsewhere_->Show(document);

  const bool editable = view.editable;
  const std::string& shows = document.shows_id;
  if (shows == urnet::FileDocumentShowsText) return false;
  DrawFacts(view);
  if (shows == urnet::FileDocumentShowsPage) {
    if (!page_) {
      page_ = FilePage::Make(host_);
      page_->OnTools([weak = weak_from_this()] {
        if (const auto self = weak.lock()) self->DrawHead();
      });
    }
    page_->Show(document, editable);
    Place(page_->root());
    // its tools are as what is selected
    DrawHead();
  } else if (shows == urnet::FileDocumentShowsGrid) {
    if (!grid_) grid_ = FileGrid::Make(host_);
    grid_->Show(document, editable);
    Place(grid_->root());
  } else if (shows == urnet::FileDocumentShowsPicture) {
    if (!picture_) picture_ = FilePicture::Make(host_);
    picture_->Show(document, editable);
    Place(picture_->root());
  } else if (shows == urnet::FileDocumentShowsPdf) {
    if (!pdf_) pdf_ = FilePdf::Make(host_, facts_->root());
    pdf_->Show(document, editable);
    Place(pdf_->root());
  } else {
    // with one of the others it is theirs to place
    if (pdf_) {
      body_.Child(nullptr);
      pdf_.reset();
    }
    Place(facts_->root());
  }
  return true;
}

void FileDocumentView::Place(const kit::FrameworkElement& element) {
  if (body_.Child() == element) return;
  body_.Child(nullptr);
  body_.Child(element);
}

void FileDocumentView::Clear() {
  document_.reset();
  body_.Child(nullptr);
  // the next file begins as new
  page_.reset();
  grid_.reset();
  picture_.reset();
  pdf_.reset();
  refused_.clear();
  refusedAt_ = -1;
  if (refusedEnds_) refusedEnds_.Stop();
  DrawHead();
}

// ---- over it -------------------------------------------------------------------

void FileDocumentView::DrawHead() {
  std::vector<kit::Item> items;
  std::vector<FileTool> tools;
  if (document_) {
    const urnet::FileDocument& document = *document_;
    const bool asText = document.shows_id == urnet::FileDocumentShowsText;
    if (document.can_show_source) {
      items.push_back({.key = "shows",
                       .part = kit::Choice{.name = Loc("bot_file_which"),
                                           .options = {{.key = kAsPage, .label = Loc("file_doc_page")},
                                                       {.key = kAsText, .label = Loc("file_doc_text")}},
                                           .chosenKey = asText ? kAsText : kAsPage,
                                           .chosen = [weak = weak_from_this()](const std::string& chosen) {
                                             const auto self = weak.lock();
                                             if (!self) return;
                                             self->Flush();
                                             self->host_.file->Act([source = chosen == kAsText](const FileCaller& file) {
                                               file.showSource(source);
                                             });
                                           }}});
    }
    if (const char* key = FileReadOnlyKey(document.read_only_id)) {
      items.push_back({.key = "read-only", .part = kit::Note{Loc(key)}});
    }
    if (document.elsewhere_id == urnet::FileElsewhereOut) {
      kit::Row row{.key = "out", .title = Loc("file_doc_elsewhere_out"), .whole = true};
      row.end = kit::End::Act({.label = Loc("file_doc_bring_back"), .run = [weak = weak_from_this()] {
                                 const auto self = weak.lock();
                                 if (self && self->elsewhere_) self->elsewhere_->BringBack();
                               }});
      items.push_back({.key = "elsewhere", .part = kit::Group{{std::move(row)}}});
    } else if (document.elsewhere_id == urnet::FileElsewhereBack) {
      items.push_back({.key = "back", .part = kit::Note{Loc("file_doc_elsewhere_back")}});
    }
    if (const char* key = FileRefusedKey(refused_)) items.push_back(MessageItem("refused", Loc(key)));
    if (page_ && document.shows_id == urnet::FileDocumentShowsPage) tools = page_->Tools();
  }
  SetShown(lines_->root(), !items.empty());
  lines_->Show(std::move(items));
  SetShown(tools_->root(), !tools.empty());
  tools_->Show(std::move(tools));
}

void FileDocumentView::DrawFacts(const urnet::FileEditorView& view) {
  std::vector<kit::Item> items;
  if (view.file) {
    const urnet::FileEditorFile& file = *view.file;
    const kit::hstring kind = FileKindText(file.path);
    const hstring changed = ChangedWords(
        {file.changed_by_id, file.writer, file.writer_device, file.changed_at_millis, file.changed_now});
    items.push_back({.key = "facts",
                     .part = kit::Group{{{.key = "kind",
                                          .title = kind.empty() ? PathText(file.path) : kind,
                                          .whole = true,
                                          .supporting = FactsLine({SizeText(document_->byte_count), changed})}}}});
  }
  if (kit::Action open = elsewhere(); !open.label.empty()) {
    items.push_back({.key = "open", .part = kit::Actions{.actions = {std::move(open)}, .primary = true}});
  }
  if (const auto kept = FileKeptLine(ValuesOf(document_->kept_ids)); !kept.empty()) {
    items.push_back({.key = "kept", .part = kit::Note{kept}});
  }
  facts_->Show(std::move(items));
}

// ---- for the page around it ----------------------------------------------------

kit::hstring FileDocumentView::saveAs() const {
  if (!document_ || !document_->picture || document_->picture->saves_as.empty()) return {};
  return Say("file_doc_save_as", InSentence(document_->picture->saves_as));
}

kit::Action FileDocumentView::elsewhere() const {
  if (!document_ || !document_->can_open_elsewhere || document_->elsewhere_id == urnet::FileElsewhereOut) return {};
  return {.label = Loc("file_doc_elsewhere"), .run = [weak = std::weak_ptr(elsewhere_), self = weak_from_this()] {
            if (const auto view = std::const_pointer_cast<FileDocumentView>(self.lock())) view->Flush();
            if (const auto elsewhere = weak.lock()) elsewhere->Open();
          }};
}

void FileDocumentView::Focus() {
  if (!document_) return;
  const std::string& shows = document_->shows_id;
  if (page_ && shows == urnet::FileDocumentShowsPage) page_->Focus();
  if (grid_ && shows == urnet::FileDocumentShowsGrid) grid_->Focus();
  if (picture_ && shows == urnet::FileDocumentShowsPicture) picture_->Focus();
  if (pdf_ && shows == urnet::FileDocumentShowsPdf) pdf_->Focus();
}

void FileDocumentView::Flush() {
  if (page_) page_->Flush();
  if (grid_) grid_->Flush();
  if (pdf_) pdf_->Flush();
}

bool FileDocumentView::Drop() { return (picture_ && picture_->Drop()) || (pdf_ && pdf_->Drop()); }

}  // namespace urnw::sidecar::bot
