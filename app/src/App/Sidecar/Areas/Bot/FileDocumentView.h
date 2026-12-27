// A file that isn't plain text, in the place of the text field (DESIGN-UI.md T43 to T46):
// which of its views shows, what the person must know over it, its tools, and the view.
// Everything that it shows is in FileEditorView's Document, and every press is one call.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Bot/FileDocumentParts.h"
#include "Sidecar/Areas/Bot/FileElsewhere.h"
#include "Sidecar/Areas/Bot/FileGrid.h"
#include "Sidecar/Areas/Bot/FilePage.h"
#include "Sidecar/Areas/Bot/FilePdf.h"
#include "Sidecar/Areas/Bot/FilePicture.h"

namespace urnw::sidecar::bot {

class FileDocumentView : public std::enable_shared_from_this<FileDocumentView> {
 public:
  static std::shared_ptr<FileDocumentView> Make(FileHost host);

  // over the file, and the file itself in the place of the text field
  kit::FrameworkElement head() const { return head_; }
  kit::FrameworkElement body() const { return body_; }
  // Whether the file shows in `body`; where it doesn't its text does, also a document's that
  // the person looks at as text.
  bool Show(const urnet::FileEditorView& view);
  void Clear();
  void Focus();
  // What was typed goes to the file: before Save, Undo, a copy and Back.
  void Flush();
  // Ends what is begun, as a drawing that isn't on its page: true where something was.
  bool Drop();

  // "Save as limits.png" where Save makes a file of another kind, "" for its own.
  kit::hstring saveAs() const;
  // "Open in another app", for the page's menu; without a label where it can't be.
  kit::Action elsewhere() const;

 private:
  explicit FileDocumentView(FileHost host) : host_(std::move(host)) {}
  void Build();
  void DrawHead();
  void DrawFacts(const urnet::FileEditorView& view);
  void Place(const kit::FrameworkElement& element);

  const FileHost host_;
  std::shared_ptr<FileElsewhere> elsewhere_;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel head_;
  std::shared_ptr<kit::Column> lines_;
  std::unique_ptr<FileTools> tools_;
  winrt::Microsoft::UI::Xaml::Controls::Border body_;

  std::optional<urnet::FileDocument> document_;
  // made for the first file of their kind
  std::shared_ptr<FilePage> page_;
  std::shared_ptr<FileGrid> grid_;
  std::shared_ptr<FilePicture> picture_;
  std::shared_ptr<FilePdf> pdf_;
  std::shared_ptr<kit::Column> facts_;

  // why the last act did nothing, said for a moment
  std::string refused_;
  int64_t refusedAt_ = -1;
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer refusedEnds_{nullptr};
};

}  // namespace urnw::sidecar::bot
