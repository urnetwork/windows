// A PDF file (DESIGN-UI.md T44): its pages one under the other, its form beside them, notes,
// and a drawing of the person's signature. The pages are drawn by the system from the file
// as it stands with what the person did, and nothing in them is followed. The form is an
// ordinary one, so it works where a page can't be drawn.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Windows.Foundation.Collections.h>

#include "Sidecar/Areas/Bot/FileDocumentParts.h"
#include "Sidecar/Areas/Bot/FilePdfDraw.h"
#include "Sidecar/Core/FileDocumentPlaces.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::bot {

class FilePdf : public std::enable_shared_from_this<FilePdf> {
 public:
  // `facts` stands in the place of pages that Windows can't draw.
  static std::shared_ptr<FilePdf> Make(FileHost host, kit::FrameworkElement facts);

  // the facts are another's again
  ~FilePdf() { root_.Children().Clear(); }
  FilePdf(const FilePdf&) = delete;
  FilePdf& operator=(const FilePdf&) = delete;

  kit::FrameworkElement root() const { return root_; }
  void Show(const urnet::FileDocument& document, bool editable);
  // What was typed goes into its field: before Save, Undo and Back.
  void Flush();
  void Focus();
  // What is begun ends before the file is left: true where something was.
  bool Drop();

  // ---- the list's ----
  kit::FrameworkElement ElementOf(int64_t index);
  void Recycle(const kit::FrameworkElement& element);

 private:
  using Canvas = winrt::Microsoft::UI::Xaml::Controls::Canvas;

  // A page in sight.
  struct Page {
    int64_t index = -1;
    winrt::Microsoft::UI::Xaml::Controls::ContentControl root;
    winrt::Microsoft::UI::Xaml::Controls::Border paper;
    winrt::Microsoft::UI::Xaml::Controls::Grid layers;
    winrt::Microsoft::UI::Xaml::Controls::Image image;
    Canvas marks;
    Canvas over;
    // what its picture was drawn from
    int64_t file = -1;
    uint32_t pixels = 0;
  };
  // What the person typed in a field and the file doesn't have so far.
  struct Typing {
    std::string shown;
    std::string typed;
    int64_t fill = 1;
    bool sent = false;
  };
  // A drawing that stands on a page and isn't in it.
  struct Drawing {
    std::vector<std::vector<FilePoint>> strokes;
    double width = 0;
    double height = 0;
    int64_t page = 0;
    FileArea area;
  };

  FilePdf(FileHost host, kit::FrameworkElement facts) : host_(std::move(host)), facts_(std::move(facts)) {}
  void Build();
  void ReadFile();
  void Lay();
  double PageWidth() const;
  double ScaleOf(int64_t index) const;
  void DrawPages();
  void DrawPage(const std::shared_ptr<Page>& page);
  void DrawMarks(Page& page);
  void DrawOver(Page& page);
  void DrawTools();
  void DrawForm();
  void AddField(std::vector<kit::Item>& items, const std::vector<const urnet::FilePdfField*>& fields, size_t at);
  void Type(const std::string& name, std::string text, int64_t most);
  void PaintWords();
  void BringIntoView(int64_t index);
  int64_t PageInSight() const;

  void Tapped(int64_t index, FilePoint at);
  bool PressedKey(int64_t index, winrt::Windows::System::VirtualKey key);
  void AskNote(int64_t page, FilePoint at);
  void AskSignature();
  kit::FrameworkElement MakeSignPaper();
  void DrawSignature();
  void Stand();
  void Put();
  void Do(std::function<void(const FileCaller&)> action);

  const FileHost host_;
  const kit::FrameworkElement facts_;
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  std::unique_ptr<FileTools> tools_;
  winrt::Microsoft::UI::Xaml::Controls::Slider size_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock line_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ScrollViewer scroller_;
  winrt::Microsoft::UI::Xaml::Controls::ItemsRepeater list_;
  winrt::Microsoft::UI::Xaml::Controls::ColumnDefinition formWidth_;
  winrt::Microsoft::UI::Xaml::Controls::Border formPlace_;
  std::shared_ptr<kit::Column> form_;

  bool editable_ = false;
  std::optional<urnet::FilePdf> pdf_;
  std::vector<std::string> keptIds_;
  int64_t revision_ = -1;
  int64_t foundRevision_ = 0;
  std::optional<int64_t> read_;
  int64_t file_ = 0;
  bool failed_ = false;
  FilePdfFile document_{nullptr};
  // null until it is known
  std::optional<bool> drawsFields_;
  int64_t pageCount_ = -1;
  std::map<int64_t, std::shared_ptr<Page>> shown_;
  std::vector<std::shared_ptr<Page>> free_;
  std::map<std::string, Typing> typing_;
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer rest_{nullptr};
  // the revision whose words were painted
  int64_t painted_ = -1;

  // in a narrow window the form stands in the place of the pages
  bool filling_ = false;
  bool noting_ = false;
  SheetSlot sheet_;
  std::string noteText_;
  std::string color_;
  int64_t width_ = 0;
  std::vector<std::vector<FilePoint>> strokes_;
  Canvas signPaper_{nullptr};
  std::unique_ptr<FileTools> signTools_;
  bool signing_ = false;
  std::optional<Drawing> drawing_;
  std::optional<FilePoint> held_;
  bool sizes_ = false;
  bool sliding_ = false;
};

}  // namespace urnw::sidecar::bot
