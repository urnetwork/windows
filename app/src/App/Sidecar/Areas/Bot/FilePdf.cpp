// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/FilePdf.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <set>
#include <utility>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Windows.System.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "UrColors.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace shapes = xaml::Shapes;
using winrt::Windows::Foundation::IInspectable;
using winrt::Windows::System::VirtualKey;
using xaml::Automation::AutomationProperties;

namespace {

constexpr double kPageWidth = 600;
constexpr double kMostPageWidth = 900;
constexpr double kPageSide = kit::kSpaceM;
constexpr double kFormWidth = 360;
// with less, the form stands in the place of the pages
constexpr double kWideFrom = 840;
constexpr float kMostZoom = 4;
constexpr uint32_t kMostPixels = 4096;
constexpr double kSignHeight = 200;
// what a drawing is as wide as when it comes to a page, of that page
constexpr double kSignPart = 0.4;
constexpr double kLeastSign = 12;
constexpr double kNoteSize = 24;
// the letters of a field that the app draws: of its height, and in points at most
constexpr double kFieldPart = 0.7;
constexpr double kFieldLetters = 12;
constexpr std::chrono::milliseconds kRest{700};

constexpr wchar_t kNoteGlyph[] = L"\xE70B";
constexpr wchar_t kFormGlyph[] = L"\xE70F";
constexpr wchar_t kSignGlyph[] = L"\xEE56";

struct PdfPages : winrt::implements<PdfPages, xaml::IElementFactory> {
  explicit PdfPages(std::weak_ptr<FilePdf> pdf) : pdf_(std::move(pdf)) {}

  xaml::UIElement GetElement(const xaml::ElementFactoryGetArgs& args) {
    const auto pdf = pdf_.lock();
    if (!pdf) return controls::Grid();
    return pdf->ElementOf(winrt::unbox_value<int64_t>(args.Data()));
  }
  void RecycleElement(const xaml::ElementFactoryRecycleArgs& args) {
    if (const auto pdf = pdf_.lock()) pdf->Recycle(args.Element().as<kit::FrameworkElement>());
  }

 private:
  const std::weak_ptr<FilePdf> pdf_;
};

bool IsButton(const urnet::FilePdfField& field) {
  return field.kind_id == urnet::FilePdfFieldCheck || field.kind_id == urnet::FilePdfFieldRadio;
}
bool IsOn(const urnet::FilePdfField& field) { return !field.on_value.empty() && field.value == field.on_value; }

shapes::Polyline StrokeOf(const std::vector<FilePoint>& points, const xaml::Media::Brush& brush, double width) {
  shapes::Polyline line;
  for (const FilePoint& point : points) line.Points().Append({static_cast<float>(point.x), static_cast<float>(point.y)});
  // a point alone is a dot
  if (points.size() == 1) line.Points().Append({static_cast<float>(points[0].x + 0.1), static_cast<float>(points[0].y)});
  line.Stroke(brush);
  line.StrokeThickness(std::max(1.0, width));
  line.StrokeStartLineCap(xaml::Media::PenLineCap::Round);
  line.StrokeEndLineCap(xaml::Media::PenLineCap::Round);
  line.StrokeLineJoin(xaml::Media::PenLineJoin::Round);
  line.IsHitTestVisible(false);
  return line;
}

void PlaceAt(const kit::FrameworkElement& element, double left, double top, double width, double height) {
  controls::Canvas::SetLeft(element, left);
  controls::Canvas::SetTop(element, top);
  element.Width(std::max(0.0, width));
  element.Height(std::max(0.0, height));
}

}  // namespace

std::shared_ptr<FilePdf> FilePdf::Make(FileHost host, kit::FrameworkElement facts) {
  LoadLook();
  const std::shared_ptr<FilePdf> made(new FilePdf(std::move(host), std::move(facts)));
  made->Build();
  return made;
}

void FilePdf::Build() {
  const std::weak_ptr<FilePdf> weak = weak_from_this();
  for (int at = 0; at < 4; ++at) {
    controls::RowDefinition height;
    if (at != 3) height.Height(xaml::GridLengthHelper::Auto());
    root_.RowDefinitions().Append(height);
  }
  root_.RowSpacing(kit::kSpaceS);
  root_.ColumnDefinitions().Append(controls::ColumnDefinition());
  formWidth_ = controls::ColumnDefinition();
  root_.ColumnDefinitions().Append(formWidth_);

  tools_ = std::make_unique<FileTools>(Loc("file_doc_tools"));
  controls::Grid::SetColumnSpan(tools_->root(), 2);
  root_.Children().Append(tools_->root());
  line_ = kit::MakeText(L"KitDetailTextStyle", Loc("file_doc_note_place"));
  AutomationProperties::SetLiveSetting(line_, xaml::Automation::Peers::AutomationLiveSetting::Polite);
  controls::Grid::SetRow(line_, 1);
  controls::Grid::SetColumnSpan(line_, 2);
  root_.Children().Append(line_);
  size_.Header(winrt::box_value(Loc("file_doc_sign_size")));
  size_.MaxWidth(320);
  size_.HorizontalAlignment(xaml::HorizontalAlignment::Left);
  size_.ValueChanged([weak](const IInspectable&, const controls::Primitives::RangeBaseValueChangedEventArgs& args) {
    const auto self = weak.lock();
    if (!self || !self->drawing_ || self->sliding_) return;
    const auto& page = ValuesOf(self->pdf_->pages)[static_cast<size_t>(self->drawing_->page)];
    Drawing& drawing = *self->drawing_;
    // its middle stays where it is
    const double width = page.width * args.NewValue() / 100;
    const double height = width * drawing.height / drawing.width;
    const double left = (drawing.area.left + drawing.area.right - width) / 2;
    const double top = (drawing.area.top + drawing.area.bottom - height) / 2;
    drawing.area = FileAreaMoved({left, top, left + width, top + height}, 0, 0, page.width, page.height);
    self->DrawPages();
  });
  controls::Grid::SetRow(size_, 2);
  controls::Grid::SetColumnSpan(size_, 2);
  root_.Children().Append(size_);

  controls::StackLayout layout;
  layout.Spacing(kPageSide);
  list_.Layout(layout);
  list_.ItemTemplate(winrt::make<PdfPages>(weak));
  list_.Margin(xaml::ThicknessHelper::FromUniformLength(kPageSide));
  // half of it is drawn before it is in sight
  list_.VerticalCacheLength(1);
  list_.TabFocusNavigation(xaml::Input::KeyboardNavigationMode::Once);
  list_.XYFocusKeyboardNavigation(xaml::Input::XYFocusKeyboardNavigationMode::Enabled);
  scroller_.Content(list_);
  scroller_.ZoomMode(controls::ZoomMode::Enabled);
  scroller_.MinZoomFactor(1);
  scroller_.MaxZoomFactor(kMostZoom);
  scroller_.HorizontalScrollMode(controls::ScrollMode::Auto);
  scroller_.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
  scroller_.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
  scroller_.IsTabStop(false);
  scroller_.ViewChanged([weak](const IInspectable&, const controls::ScrollViewerViewChangedEventArgs& args) {
    const auto self = weak.lock();
    // sharp again at the size that the person came to
    if (self && !args.IsIntermediate()) self->DrawPages();
  });
  scroller_.SizeChanged([weak](const IInspectable&, const xaml::SizeChangedEventArgs& args) {
    const auto self = weak.lock();
    if (self && args.NewSize().Width != args.PreviousSize().Width) self->DrawPages();
  });
  controls::Grid::SetRow(scroller_, 3);
  root_.Children().Append(scroller_);

  controls::Grid::SetRow(facts_, 3);
  SetShown(facts_, false);
  root_.Children().Append(facts_);

  form_ = kit::Column::Make(kit::Surface::Page);
  formPlace_.Child(form_->root());
  controls::Grid::SetRow(formPlace_, 3);
  root_.Children().Append(formPlace_);
  root_.SizeChanged([weak](const IInspectable&, const xaml::SizeChangedEventArgs&) {
    if (const auto self = weak.lock()) self->Lay();
  });
  root_.KeyDown([weak](const IInspectable&, const xaml::Input::KeyRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (self && args.Key() == VirtualKey::Escape && self->Drop()) args.Handled(true);
  });
  rest_ = root_.DispatcherQueue().CreateTimer();
  rest_.Interval(kRest);
  rest_.IsRepeating(false);
  rest_.Tick([weak](const auto&, const auto&) {
    if (const auto self = weak.lock()) self->Flush();
  });
  AskPdfDrawsFields([weak](bool draws) {
    const auto self = weak.lock();
    if (!self) return;
    self->drawsFields_ = draws;
    self->DrawPages();
  });
}

// ---- the file ------------------------------------------------------------------

void FilePdf::Show(const urnet::FileDocument& document, bool editable) {
  if (!document.pdf) return;
  editable_ = editable;
  keptIds_ = ValuesOf(document.kept_ids);
  pdf_ = *document.pdf;
  if (color_.empty() && !ValuesOf(pdf_->colors).empty()) color_ = ValuesOf(pdf_->colors).front();
  const auto& widths = ValuesOf(pdf_->widths);
  if (!HoldsOne(widths, width_) && !widths.empty()) width_ = widths[widths.size() / 2];
  if (!editable_) {
    noting_ = false;
    drawing_.reset();
  }
  const auto count = static_cast<int64_t>(ValuesOf(pdf_->pages).size());
  if (std::exchange(pageCount_, count) != count) {
    drawing_.reset();
    std::vector<IInspectable> pages;
    for (int64_t at = 0; at < count; ++at) pages.push_back(winrt::box_value(at));
    list_.ItemsSource(winrt::single_threaded_vector(std::move(pages)));
  }
  if (!read_ || *read_ != pdf_->file_revision) ReadFile();
  // while a field's words are to be painted, the file has neither taken nor refused them
  if (std::exchange(revision_, document.revision) != document.revision && !pdf_->words) {
    // what was sent stands in the file now, or the file said no: the field shows which
    for (const urnet::FilePdfField& field : ValuesOf(pdf_->fields)) {
      const auto typed = typing_.find(field.name);
      if (typed == typing_.end() || !typed->second.sent) continue;
      typed->second.sent = false;
      if (typed->second.typed != field.value) ++typed->second.fill;
      typed->second.shown = typed->second.typed = field.value;
    }
  }
  PaintWords();
  Lay();
  DrawPages();
  if (document.found && document.found->revision != std::exchange(foundRevision_, document.found->revision) &&
      0 <= document.found->page) {
    BringIntoView(document.found->page);
  }
}

void FilePdf::ReadFile() {
  read_ = pdf_->file_revision;
  if (host_.sample) return;
  const std::weak_ptr<FilePdf> weak = weak_from_this();
  host_.file->Ask<FileBytes>([](const FileCaller& file) { return file.getFile(); },
                             [weak, number = *read_](const FileBytes* bytes, bool) {
                               const auto self = weak.lock();
                               // a later one is on its way
                               if (!self || !bytes || self->read_ != number) return;
                               OpenFilePdf(std::make_shared<const FileBytes>(*bytes), [weak, number](const FilePdfFile& file) {
                                 const auto self = weak.lock();
                                 if (!self || self->read_ != number) return;
                                 self->document_ = file;
                                 ++self->file_;
                                 self->failed_ = !file;
                                 self->Lay();
                                 self->DrawPages();
                               });
                             });
}

// Letters that the form has no font for: painted here, and put into its field as a picture.
void FilePdf::PaintWords() {
  // once for each time that the file asks
  const int64_t asked = pdf_->words ? revision_ : -1;
  if (std::exchange(painted_, asked) == asked || !pdf_->words) return;
  PaintFileWords(*pdf_->words, [file = host_.file, painted = *pdf_->words](FileBytes png) {
    // empty where they can't be painted: the file says so then
    file->Act([png = std::move(png), painted](const FileCaller& caller) {
      // other words may stand in the field by now, and these are never put there for them
      const auto view = caller.getView();
      if (!view || !view->document || !view->document->pdf || !view->document->pdf->words) return;
      const urnet::FileWords& words = *view->document->pdf->words;
      if (words.text != painted.text || words.width != painted.width || words.height != painted.height ||
          words.size != painted.size || words.is_long != painted.is_long) {
        return;
      }
      caller.putWords(png.data(), static_cast<int32_t>(png.size()));
    });
  });
}

// ---- how it lies ---------------------------------------------------------------

void FilePdf::Lay() {
  if (!pdf_) return;
  const bool any = !ValuesOf(pdf_->fields).empty() || !ValuesOf(pdf_->added).empty() || !keptIds_.empty();
  const bool wide = kWideFrom * std::max(1.0, kit::TextScale()) <= root_.ActualWidth();
  // a file whose pages can't be drawn still has its form
  if (!any) filling_ = false;
  const bool formAlone = filling_ && !wide;
  const bool form = any && (wide || filling_);
  controls::Grid::SetColumn(formPlace_, formAlone ? 0 : 1);
  controls::Grid::SetColumnSpan(formPlace_, formAlone ? 2 : 1);
  formWidth_.Width(form && wide ? xaml::GridLengthHelper::FromPixels(kFormWidth * std::max(1.0, kit::TextScale()))
                                : xaml::GridLengthHelper::FromPixels(0));
  SetShown(formPlace_, form);
  // the form, the notes and the facts stand without the pages
  SetShown(scroller_, !formAlone && !failed_);
  SetShown(facts_, !formAlone && failed_);
  SetShown(line_, noting_ && !formAlone);
  SetShown(size_, drawing_.has_value() && !formAlone);
  DrawTools();
  DrawForm();
}

double FilePdf::PageWidth() const {
  // about as wide as it will be until it is laid out, or every page would be in sight at first
  const double room = scroller_.ActualWidth();
  return room <= 0 ? kPageWidth : std::clamp(room - 2 * kPageSide, kPageSide, kMostPageWidth);
}

// A point of the page on the screen. All pages are as wide as fits, the widest one at most.
double FilePdf::ScaleOf(int64_t index) const {
  const auto& pages = ValuesOf(pdf_->pages);
  if (index < 0 || static_cast<int64_t>(pages.size()) <= index) return 1;
  double widest = 1;
  for (const urnet::FilePdfPage& page : pages) widest = std::max(widest, page.width);
  return PageWidth() / widest;
}

void FilePdf::BringIntoView(int64_t index) {
  if (index < 0 || pageCount_ <= index) return;
  if (const auto element = list_.GetOrCreateElement(static_cast<int32_t>(index))) {
    xaml::BringIntoViewOptions options;
    options.VerticalAlignmentRatio(0);
    element.StartBringIntoView(options);
  }
}

// The page that the middle of the view shows.
int64_t FilePdf::PageInSight() const {
  const double zoom = scroller_.ZoomFactor();
  const double middle = (scroller_.VerticalOffset() + scroller_.ViewportHeight() / 2) / zoom;
  double top = kPageSide;
  const auto& pages = ValuesOf(pdf_->pages);
  for (size_t at = 0; at < pages.size(); ++at) {
    top += pages[at].height * ScaleOf(static_cast<int64_t>(at)) + kPageSide;
    if (middle < top) return static_cast<int64_t>(at);
  }
  return std::max<int64_t>(0, pageCount_ - 1);
}

kit::FrameworkElement FilePdf::ElementOf(int64_t index) {
  std::shared_ptr<Page> page;
  if (!free_.empty()) {
    page = free_.back();
    free_.pop_back();
  } else {
    page = std::make_shared<Page>();
    page->image.Stretch(xaml::Media::Stretch::Fill);
    AutomationProperties::SetAccessibilityView(page->image, xaml::Automation::Peers::AccessibilityView::Raw);
    // the letters and the places of a page are its own in every language
    page->layers.FlowDirection(xaml::FlowDirection::LeftToRight);
    page->layers.Background(xaml::Media::SolidColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0}));
    page->layers.Children().Append(page->image);
    page->layers.Children().Append(page->marks);
    page->layers.Children().Append(page->over);
    page->paper.Style(kit::StyleOf(L"BotPaperStyle"));
    page->paper.Child(page->layers);
    page->root.Content(page->paper);
    page->root.IsTabStop(true);
    page->root.UseSystemFocusVisuals(true);
    page->root.HorizontalAlignment(xaml::HorizontalAlignment::Center);
    AutomationProperties::SetName(page->root, Loc("file_doc_page"));
    const std::weak_ptr<FilePdf> weak = weak_from_this();
    const std::weak_ptr<Page> held = page;
    const auto placeOf = [](const FilePdf& self, const Page& page, winrt::Windows::Foundation::Point at) {
      const double scale = self.ScaleOf(page.index);
      return FilePoint{at.X / scale, at.Y / scale};
    };
    page->layers.Tapped([weak, held, placeOf](const IInspectable&, const xaml::Input::TappedRoutedEventArgs& args) {
      const auto self = weak.lock();
      const auto page = held.lock();
      if (!self || !page || !self->noting_) return;
      args.Handled(true);
      self->Tapped(page->index, placeOf(*self, *page, args.GetPosition(page->layers)));
    });
    page->root.KeyDown([weak, held](const IInspectable&, const xaml::Input::KeyRoutedEventArgs& args) {
      const auto self = weak.lock();
      const auto page = held.lock();
      if (self && page && self->PressedKey(page->index, args.Key())) args.Handled(true);
    });
    page->over.PointerPressed([weak, held, placeOf](const IInspectable& sender, const xaml::Input::PointerRoutedEventArgs& args) {
      const auto self = weak.lock();
      const auto page = held.lock();
      if (!self || !page || !self->drawing_ || self->drawing_->page != page->index) return;
      args.Handled(true);
      sender.as<xaml::UIElement>().CapturePointer(args.Pointer());
      const FilePoint at = placeOf(*self, *page, args.GetCurrentPoint(page->layers).Position());
      const double reach = 20 / self->ScaleOf(page->index);
      const FileArea& area = self->drawing_->area;
      self->sizes_ = std::hypot(at.x - area.right, at.y - area.bottom) <= reach;
      self->held_ = at;
    });
    page->over.PointerMoved([weak, held, placeOf](const IInspectable&, const xaml::Input::PointerRoutedEventArgs& args) {
      const auto self = weak.lock();
      const auto page = held.lock();
      if (!self || !page || !self->drawing_ || !self->held_ || self->drawing_->page != page->index) return;
      args.Handled(true);
      const auto& size = ValuesOf(self->pdf_->pages)[static_cast<size_t>(page->index)];
      const FilePoint at = placeOf(*self, *page, args.GetCurrentPoint(page->layers).Position());
      Drawing& drawing = *self->drawing_;
      if (self->sizes_) {
        // it keeps its form, so nothing the person drew is drawn out
        const double form = drawing.height / drawing.width;
        const double most = std::min(size.width - drawing.area.left, (size.height - drawing.area.top) / form);
        const double width = std::clamp(at.x - drawing.area.left, std::min(kLeastSign, most), most);
        drawing.area.right = drawing.area.left + width;
        drawing.area.bottom = drawing.area.top + width * form;
        self->sliding_ = true;
        self->size_.Value(100 * width / size.width);
        self->sliding_ = false;
      } else {
        drawing.area = FileAreaMoved(drawing.area, at.x - self->held_->x, at.y - self->held_->y, size.width, size.height);
        self->held_ = at;
      }
      self->DrawOver(*page);
    });
    const auto released = [weak](const IInspectable&, const xaml::Input::PointerRoutedEventArgs&) {
      if (const auto self = weak.lock()) self->held_.reset();
    };
    page->over.PointerReleased(released);
    page->over.PointerCaptureLost(released);
  }
  if (page->index != index) {
    page->image.Source(nullptr);
    page->file = -1;
  }
  page->index = index;
  shown_[index] = page;
  AutomationProperties::SetPositionInSet(page->root, static_cast<int32_t>(index + 1));
  AutomationProperties::SetSizeOfSet(page->root, static_cast<int32_t>(pageCount_));
  DrawPage(page);
  return page->root;
}

void FilePdf::Recycle(const kit::FrameworkElement& element) {
  const auto page = std::ranges::find_if(shown_, [&](const auto& it) { return it.second->root == element; });
  if (page == shown_.end()) return;
  // a picture of a page is large: only those that are shown have one
  page->second->image.Source(nullptr);
  page->second->file = -1;
  free_.push_back(page->second);
  shown_.erase(page);
}

// ---- drawing -------------------------------------------------------------------

void FilePdf::DrawPages() {
  if (!pdf_) return;
  for (const auto& [index, page] : shown_) DrawPage(page);
}

void FilePdf::DrawPage(const std::shared_ptr<Page>& page) {
  const auto& pages = ValuesOf(pdf_->pages);
  if (page->index < 0 || static_cast<int64_t>(pages.size()) <= page->index) return;
  const double scale = ScaleOf(page->index);
  const double width = pages[static_cast<size_t>(page->index)].width * scale;
  const double height = pages[static_cast<size_t>(page->index)].height * scale;
  page->layers.Width(width);
  page->layers.Height(height);
  DrawMarks(*page);
  DrawOver(*page);
  if (!document_ || scroller_.ActualWidth() <= 0) return;
  const double screen = root_.XamlRoot() ? root_.XamlRoot().RasterizationScale() : 1;
  const auto pixels = static_cast<uint32_t>(
      std::clamp(std::ceil(width * screen * scroller_.ZoomFactor()), 1.0, static_cast<double>(kMostPixels)));
  if (page->file == file_ && page->pixels == pixels) return;
  page->file = file_;
  page->pixels = pixels;
  DrawFilePdfPage(document_, static_cast<uint32_t>(page->index), pixels,
                  [held = std::weak_ptr(page), index = page->index, file = file_, pixels](const xaml::Media::ImageSource& image) {
                    const auto page = held.lock();
                    // the place has another page by now, or a sharper picture of it is on its way
                    if (!page || !image || page->index != index || page->file != file || page->pixels != pixels) return;
                    page->image.Source(image);
                  });
}

// The fields of the form where they stand on the page, and the notes that aren't saved.
void FilePdf::DrawMarks(Page& page) {
  page.marks.Children().Clear();
  const std::weak_ptr<FilePdf> weak = weak_from_this();
  const double scale = ScaleOf(page.index);
  const auto ink = BrushOf({0, 0, 0});
  for (const urnet::FilePdfField& field : ValuesOf(pdf_->fields)) {
    if (field.page != page.index) continue;
    const double left = field.left * scale;
    const double top = field.top * scale;
    const double width = (field.right - field.left) * scale;
    const double height = (field.bottom - field.top) * scale;
    // the system's picture of the page is without what stands in its fields
    if (drawsFields_ == false || !document_) {
      if (IsButton(field)) {
        if (IsOn(field)) {
          const double x = left + width / 2;
          const double y = top + height / 2;
          const double size = std::min(width, height);
          page.marks.Children().Append(
              field.kind_id == urnet::FilePdfFieldRadio
                  ? StrokeOf({{x, y}}, ink, size / 2)
                  : StrokeOf({{x - size / 4, y}, {x - size / 12, y + size / 5}, {x + size / 4, y - size / 4}}, ink, size / 8));
        }
      } else if (!field.value.empty()) {
        controls::TextBlock text;
        text.Text(field.is_secret ? kit::hstring{std::wstring(winrt::to_hstring(field.value).size(), L'\x2022')}
                                  : winrt::to_hstring(field.value));
        text.IsTextScaleFactorEnabled(false);
        text.Foreground(ink);
        text.TextWrapping(field.is_long ? xaml::TextWrapping::Wrap : xaml::TextWrapping::NoWrap);
        text.TextTrimming(xaml::TextTrimming::Clip);
        text.FontSize(std::max(1.0, field.is_long ? kFieldLetters * scale
                                                  : std::min(height * kFieldPart, kFieldLetters * scale)));
        text.IsHitTestVisible(false);
        AutomationProperties::SetAccessibilityView(text, xaml::Automation::Peers::AccessibilityView::Raw);
        PlaceAt(text, left + 2 * scale, top + (field.is_long ? 0 : (height - text.FontSize() * 1.4) / 2), width - 4 * scale,
                field.is_long ? height : text.FontSize() * 1.4);
        page.marks.Children().Append(text);
      }
    }
    // to its row in the form, which the keyboard has as well
    controls::Button button;
    button.Style(kit::StyleOf(L"BotPaperMarkStyle"));
    button.IsTabStop(false);
    button.AllowFocusOnInteraction(false);
    AutomationProperties::SetAccessibilityView(button, xaml::Automation::Peers::AccessibilityView::Raw);
    button.Click([weak, name = field.name, index = page.index](const IInspectable&, const xaml::RoutedEventArgs&) {
      const auto self = weak.lock();
      if (!self || self->noting_) return;
      self->filling_ = true;
      self->Lay();
      // laid out before it can take the keyboard
      self->form_->root().UpdateLayout();
      self->form_->Focus("field-" + name);
    });
    // while a note's place is chosen every place of the page takes it
    button.IsHitTestVisible(!noting_ && !drawing_);
    PlaceAt(button, left, top, width, height);
    page.marks.Children().Append(button);
  }
  for (const urnet::FilePdfAdded& added : ValuesOf(pdf_->added)) {
    if (added.page != page.index || !added.is_note) continue;
    controls::Button button;
    button.Style(kit::StyleOf(L"BotPaperMarkStyle"));
    controls::FontIcon icon;
    icon.Style(kit::StyleOf(L"BotPaperNoteStyle"));
    icon.Glyph(kNoteGlyph);
    button.Content(icon);
    const kit::hstring words = NameText(added.text);
    AutomationProperties::SetName(button, FactsLine({Loc("file_doc_note"), words}));
    controls::ToolTipService::SetToolTip(button, winrt::box_value(words));
    controls::Flyout flyout;
    const auto text = kit::MakeText(L"KitBodyTextStyle", words);
    text.MaxWidth(320);
    text.IsTextSelectionEnabled(true);
    flyout.Content(text);
    button.Flyout(flyout);
    PlaceAt(button, added.left * scale, added.top * scale, kNoteSize, kNoteSize);
    page.marks.Children().Append(button);
  }
}

void FilePdf::DrawOver(Page& page) {
  page.over.Children().Clear();
  const bool here = drawing_ && drawing_->page == page.index;
  page.over.IsHitTestVisible(here);
  // it takes the pointer everywhere, so the drawing can be caught beside its thin lines
  page.over.Background(here ? xaml::Media::SolidColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0}) : nullptr);
  page.over.ManipulationMode(here ? xaml::Input::ManipulationModes::None : xaml::Input::ManipulationModes::System);
  if (!here) return;
  const double scale = ScaleOf(page.index);
  const FileArea& area = drawing_->area;
  const double grown = area.width() / drawing_->width;
  const auto ink = BrushOf(FileColorOf(color_).value_or(FileColor{}));
  for (const auto& stroke : drawing_->strokes) {
    std::vector<FilePoint> points;
    for (const FilePoint& point : stroke) {
      points.push_back({(area.left + point.x * grown) * scale, (area.top + point.y * grown) * scale});
    }
    page.over.Children().Append(StrokeOf(points, ink, static_cast<double>(width_) * scale));
  }
  const auto frame = colors::MakeBrush(colors::kActionText);
  const std::vector<FilePoint> corners{{area.left * scale, area.top * scale},
                                       {area.right * scale, area.top * scale},
                                       {area.right * scale, area.bottom * scale},
                                       {area.left * scale, area.bottom * scale},
                                       {area.left * scale, area.top * scale}};
  page.over.Children().Append(StrokeOf(corners, frame, 1));
  page.over.Children().Append(StrokeOf({corners[2]}, frame, 12));
}

void FilePdf::DrawTools() {
  const std::weak_ptr<FilePdf> weak = weak_from_this();
  std::vector<FileTool> tools;
  const auto count = static_cast<int64_t>(ValuesOf(pdf_->fields).size());
  const bool any = count != 0 || !ValuesOf(pdf_->added).empty();
  const bool wide = kWideFrom * std::max(1.0, kit::TextScale()) <= root_.ActualWidth();
  if (drawing_) {
    tools.push_back({.key = "put", .name = Loc("file_doc_put"), .run = [weak] {
                       if (const auto self = weak.lock()) self->Put();
                     }});
    tools.push_back({.key = "cancel", .name = Loc("cancel"), .run = [weak] {
                       if (const auto self = weak.lock()) self->Drop();
                     }});
  } else if (filling_ && !wide) {
    tools.push_back({.key = "done", .name = Loc("done"), .run = [weak] {
                       if (const auto self = weak.lock()) self->Drop();
                     }});
  } else {
    if (any && !wide) {
      tools.push_back({.key = "fill",
                       .name = count == 0 ? Loc("file_doc_added") : Say("file_doc_fill", CountIn(count)),
                       .run = [weak] {
                         const auto self = weak.lock();
                         if (!self) return;
                         self->noting_ = false;
                         self->filling_ = true;
                         self->Lay();
                       }});
    }
    if (editable_ && 0 < pageCount_ && !failed_) {
      tools.push_back({.key = "note", .name = Loc("file_doc_note"), .on = noting_, .run = [weak] {
                         const auto self = weak.lock();
                         if (!self) return;
                         self->noting_ = !self->noting_;
                         self->Lay();
                         self->DrawPages();
                       }});
      tools.push_back({.key = "sign", .name = Loc("file_doc_sign"), .run = [weak] {
                         const auto self = weak.lock();
                         if (!self) return;
                         self->noting_ = false;
                         self->Lay();
                         self->AskSignature();
                       }});
    }
  }
  SetShown(tools_->root(), !tools.empty());
  tools_->Show(std::move(tools));
}

// ---- the form ------------------------------------------------------------------

void FilePdf::DrawForm() {
  std::vector<kit::Item> items;
  std::vector<const urnet::FilePdfField*> fields;
  for (const urnet::FilePdfField& field : ValuesOf(pdf_->fields)) fields.push_back(&field);
  if (!fields.empty()) {
    items.push_back({.key = "fill", .part = kit::SectionTitle{Say("file_doc_fill", CountIn(static_cast<int64_t>(fields.size())))}});
  }
  std::set<std::string> groups;
  for (size_t at = 0; at < fields.size(); ++at) {
    // the buttons of one name are one question
    if (fields[at]->kind_id == urnet::FilePdfFieldRadio && !groups.insert(fields[at]->name).second) continue;
    AddField(items, fields, at);
  }
  const auto& added = ValuesOf(pdf_->added);
  if (!added.empty()) {
    const std::weak_ptr<FilePdf> weak = weak_from_this();
    items.push_back({.key = "added", .part = kit::SectionTitle{Loc("file_doc_added")}});
    kit::Group group;
    for (const urnet::FilePdfAdded& one : added) {
      kit::Row row{.key = "added-" + std::to_string(one.id)};
      row.title = one.is_note ? NameText(one.text) : Loc("file_doc_sign");
      if (one.is_note) row.supporting = Loc("file_doc_note");
      row.press = [weak, page = one.page] {
        const auto self = weak.lock();
        if (!self) return;
        self->filling_ = false;
        self->Lay();
        self->BringIntoView(page);
      };
      if (editable_) {
        row.end = kit::End::Act({.label = Loc("remove"), .run = [weak, id = one.id] {
                                   const auto self = weak.lock();
                                   if (self) self->Do([id](const FileCaller& file) { file.removeAdded(id); });
                                 }});
      }
      group.rows.push_back(std::move(row));
    }
    items.push_back({.key = "added-rows", .part = std::move(group)});
  }
  if (!keptIds_.empty()) items.push_back({.key = "kept", .part = kit::Note{FileKeptLine(keptIds_)}});
  form_->Show(std::move(items));
}

void FilePdf::AddField(std::vector<kit::Item>& items, const std::vector<const urnet::FilePdfField*>& fields, size_t at) {
  const std::weak_ptr<FilePdf> weak = weak_from_this();
  const urnet::FilePdfField& field = *fields[at];
  const std::string key = "field-" + field.name;
  const std::string& said = field.label.empty() ? field.name : field.label;
  const kit::hstring label = field.is_required ? kit::hstring{NameText(said) + L" *"} : NameText(said);
  const bool edits = editable_ && field.can_edit;
  const auto fills = [weak, name = field.name](const std::string& value) {
    const auto self = weak.lock();
    if (self) self->Do([name, value](const FileCaller& file) { file.fillField(name, value); });
  };

  if (field.kind_id == urnet::FilePdfFieldCheck) {
    kit::Row row{.key = key, .title = label, .whole = true};
    row.end = kit::End::Switch(IsOn(field), [fills, on = field.on_value](bool chosen) { fills(chosen ? on : std::string()); });
    row.enabled = edits;
    items.push_back({.key = key + "-row", .part = kit::Group{{std::move(row)}}});
    return;
  }
  if (field.kind_id == urnet::FilePdfFieldRadio) {
    items.push_back({.key = key + "-name", .part = kit::Note{label}});
    kit::Group group;
    for (const urnet::FilePdfField* one : fields) {
      if (one->kind_id != urnet::FilePdfFieldRadio || one->name != field.name) continue;
      const kit::hstring option = NameText(one->on_value);
      kit::Row row{.key = group.rows.empty() ? key : key + "-" + one->on_value, .title = option, .whole = true};
      row.spoken = FactsLine({label, option});
      row.end = kit::End::Choice(IsOn(*one));
      row.enabled = editable_ && one->can_edit;
      row.press = [fills, value = one->on_value] { fills(value); };
      group.rows.push_back(std::move(row));
    }
    items.push_back({.key = key + "-rows", .part = std::move(group)});
    return;
  }

  const bool types = field.kind_id != urnet::FilePdfFieldChoice || field.can_type_any;
  if (types) {
    Typing& typing = typing_.try_emplace(field.name, Typing{.shown = field.value, .typed = field.value}).first->second;
    if (typing.typed == typing.shown && typing.shown != field.value) {
      // the file's own changed, as by Undo
      typing.shown = typing.typed = field.value;
      ++typing.fill;
    }
    kit::Field part{.label = label, .text = winrt::to_hstring(typing.shown), .fill = typing.fill};
    part.secret = field.is_secret;
    part.lines = field.is_long && !field.is_secret ? 4 : 1;
    part.enabled = edits;
    part.exact = true;
    part.edited = [weak, name = field.name, most = field.max_length](std::string text) {
      if (const auto self = weak.lock()) self->Type(name, std::move(text), most);
    };
    part.left = part.entered = [weak] {
      if (const auto self = weak.lock()) self->Flush();
    };
    items.push_back({.key = key, .part = std::move(part)});
  }
  const auto& options = ValuesOf(field.options);
  if (options.empty()) return;
  kit::Row row{.key = types ? key + "-options" : key, .title = label, .whole = true};
  if (!types) row.supporting = NameText(field.value);
  std::vector<kit::Action> choices;
  for (const std::string& option : options) {
    choices.push_back({.label = NameText(option),
                       .run =
                           [weak, fills, name = field.name, option] {
                             // it takes the place of what was typed
                             if (const auto self = weak.lock()) self->typing_.erase(name);
                             fills(option);
                           },
                       .checked = option == field.value});
  }
  row.end = kit::End::Menu(std::move(choices));
  row.enabled = edits;
  items.push_back({.key = key + "-choices", .part = kit::Group{{std::move(row)}}});
}

void FilePdf::Type(const std::string& name, std::string text, int64_t most) {
  Typing& typing = typing_[name];
  if (0 < most) {
    // as many letters as the form's field takes, and never half of one
    const size_t end = FileOffsetOf(text, static_cast<size_t>(most));
    if (end < text.size()) {
      text.resize(end);
      typing.shown = text;
      ++typing.fill;
      typing.typed = std::move(text);
      typing.sent = false;
      DrawForm();
      rest_.Start();
      return;
    }
  }
  if (typing.typed == text) return;
  typing.typed = std::move(text);
  typing.sent = false;
  // and once the person rests, so that Save is there without leaving the field
  rest_.Start();
}

void FilePdf::Flush() {
  if (rest_) rest_.Stop();
  if (!editable_) return;
  for (auto& [name, typing] : typing_) {
    if (typing.sent || typing.typed == typing.shown) continue;
    typing.sent = true;
    Do([name = name, text = typing.typed](const FileCaller& file) { file.fillField(name, text); });
  }
}

// ---- notes and the signature ---------------------------------------------------

void FilePdf::Do(std::function<void(const FileCaller&)> action) {
  if (editable_) host_.file->Act(std::move(action));
}

void FilePdf::Focus() { list_.Focus(xaml::FocusState::Programmatic); }

bool FilePdf::Drop() {
  if (!noting_ && !drawing_ && !filling_) return false;
  const bool wide = kWideFrom * std::max(1.0, kit::TextScale()) <= root_.ActualWidth();
  const bool any = noting_ || drawing_ || !wide;
  if (filling_) Flush();
  noting_ = filling_ = false;
  drawing_.reset();
  Lay();
  DrawPages();
  return any;
}

void FilePdf::Tapped(int64_t index, FilePoint at) {
  noting_ = false;
  Lay();
  DrawPages();
  AskNote(index, at);
}

bool FilePdf::PressedKey(int64_t index, VirtualKey key) {
  const auto& pages = ValuesOf(pdf_->pages);
  if (index < 0 || static_cast<int64_t>(pages.size()) <= index) return false;
  const urnet::FilePdfPage& page = pages[static_cast<size_t>(index)];
  const bool shift = IsKeyDown(VirtualKey::Shift);
  if (IsKeyDown(VirtualKey::Control)) {
    if (key != VirtualKey::Z && key != VirtualKey::Y) return false;
    host_.history(key == VirtualKey::Y || shift);
    return true;
  }
  if (noting_ && key == VirtualKey::Enter) {
    // without a pointer it goes to the page's top, where the system's own readers put it
    Tapped(index, {page.width / 20, page.height / 20});
    return true;
  }
  if (!drawing_ || drawing_->page != index) return false;
  if (key == VirtualKey::Enter) {
    Put();
    return true;
  }
  const double step = page.width / 50;
  const double x = key == VirtualKey::Left ? -step : key == VirtualKey::Right ? step : 0;
  const double y = key == VirtualKey::Up ? -step : key == VirtualKey::Down ? step : 0;
  if (x == 0 && y == 0) return false;
  drawing_->area = FileAreaMoved(drawing_->area, x, y, page.width, page.height);
  DrawPages();
  return true;
}

void FilePdf::AskNote(int64_t page, FilePoint at) {
  noteText_.clear();
  const std::weak_ptr<FilePdf> weak = weak_from_this();
  SheetParts parts{.title = Loc("file_doc_note")};
  parts.items.push_back({.key = "text",
                         .part = kit::Field{.label = Loc("file_doc_note_text"), .lines = 4, .edited = [weak](std::string text) {
                                              if (const auto self = weak.lock()) self->noteText_ = std::move(text);
                                            }}});
  parts.action = {.label = Loc("file_doc_add"), .run = [weak, page, at] {
                    const auto self = weak.lock();
                    // an empty note is none
                    if (!self || self->noteText_.empty()) return;
                    self->sheet_.Close();
                    self->Do([page, at, text = self->noteText_](const FileCaller& file) { file.addNote(page, at.x, at.y, text); });
                  }};
  sheet_.Show(host_.root(), host_.context, std::move(parts), {});
}

void FilePdf::AskSignature() {
  strokes_.clear();
  signing_ = false;
  const std::weak_ptr<FilePdf> weak = weak_from_this();
  SheetParts parts{.title = Loc("file_doc_sign")};
  parts.items.push_back({.key = "paper",
                         .part = kit::Custom{.make = [weak]() -> kit::FrameworkElement {
                                               const auto self = weak.lock();
                                               return self ? self->MakeSignPaper() : controls::Grid();
                                             },
                                             .update = [](const kit::FrameworkElement&) {}}});
  parts.items.push_back({.key = "note", .part = kit::Note{Loc("file_doc_sign_note")}});
  parts.action = {.label = Loc("done"), .run = [weak] {
                    const auto self = weak.lock();
                    if (!self || self->strokes_.empty()) return;
                    self->sheet_.Close();
                    self->Stand();
                  }};
  sheet_.Show(host_.root(), host_.context, std::move(parts), [weak] {
    if (const auto self = weak.lock()) self->signPaper_ = nullptr;
  });
}

kit::FrameworkElement FilePdf::MakeSignPaper() {
  const std::weak_ptr<FilePdf> weak = weak_from_this();
  controls::StackPanel stack;
  stack.Spacing(kit::kSpaceS);
  signTools_ = std::make_unique<FileTools>(Loc("file_doc_tools"));
  controls::Border paper;
  paper.Style(kit::StyleOf(L"BotPaperStyle"));
  signPaper_ = Canvas();
  signPaper_.Height(kSignHeight);
  signPaper_.Background(xaml::Media::SolidColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0}));
  signPaper_.FlowDirection(xaml::FlowDirection::LeftToRight);
  signPaper_.ManipulationMode(xaml::Input::ManipulationModes::None);
  AutomationProperties::SetName(signPaper_, Loc("file_doc_sign"));
  paper.Child(signPaper_);
  const auto went = [](FilePdf& self, const xaml::Input::PointerRoutedEventArgs& args) {
    const auto at = args.GetCurrentPoint(self.signPaper_).Position();
    self.strokes_.back().push_back({std::clamp<double>(at.X, 0, self.signPaper_.ActualWidth()),
                                    std::clamp<double>(at.Y, 0, self.signPaper_.ActualHeight())});
    self.DrawSignature();
  };
  signPaper_.PointerPressed([weak, went](const IInspectable& sender, const xaml::Input::PointerRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (!self || !self->signPaper_ || self->signing_) return;
    args.Handled(true);
    self->signing_ = sender.as<xaml::UIElement>().CapturePointer(args.Pointer());
    self->strokes_.emplace_back();
    went(*self, args);
  });
  signPaper_.PointerMoved([weak, went](const IInspectable&, const xaml::Input::PointerRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (!self || !self->signPaper_ || !self->signing_ || self->strokes_.empty()) return;
    args.Handled(true);
    went(*self, args);
  });
  const auto ended = [weak](const IInspectable&, const xaml::Input::PointerRoutedEventArgs&) {
    if (const auto self = weak.lock()) self->signing_ = false;
  };
  signPaper_.PointerReleased(ended);
  signPaper_.PointerCaptureLost(ended);
  stack.Children().Append(signTools_->root());
  stack.Children().Append(paper);
  DrawSignature();
  return stack;
}

void FilePdf::DrawSignature() {
  if (!signPaper_ || !signTools_) return;
  signPaper_.Children().Clear();
  const auto ink = BrushOf(FileColorOf(color_).value_or(FileColor{}));
  // as wide as it will be on the page, for a paper that is two fifths of it
  const auto& pages = ValuesOf(pdf_->pages);
  const double page = pages.empty() ? 1 : pages.front().width;
  const double width = signPaper_.ActualWidth() <= 0
                           ? static_cast<double>(width_)
                           : static_cast<double>(width_) * signPaper_.ActualWidth() / (page * kSignPart);
  for (const auto& stroke : strokes_) signPaper_.Children().Append(StrokeOf(stroke, ink, width));

  const std::weak_ptr<FilePdf> weak = weak_from_this();
  std::vector<FileTool> tools;
  AddLineTools(
      tools, ValuesOf(pdf_->colors), color_,
      [weak](const std::string& color) {
        const auto self = weak.lock();
        if (!self) return;
        self->color_ = color;
        self->DrawSignature();
      },
      ValuesOf(pdf_->widths), width_,
      [weak](int64_t chosen) {
        const auto self = weak.lock();
        if (!self) return;
        self->width_ = chosen;
        self->DrawSignature();
      });
  tools.push_back({.key = "clear", .name = Loc("file_doc_clear"), .enabled = !strokes_.empty(), .run = [weak] {
                     const auto self = weak.lock();
                     if (!self) return;
                     self->strokes_.clear();
                     self->DrawSignature();
                   }});
  signTools_->Show(std::move(tools));
}

// The drawing on the page in sight, in its middle, without the empty paper around it.
void FilePdf::Stand() {
  signPaper_ = nullptr;
  std::vector<std::vector<FilePoint>> strokes = std::exchange(strokes_, {});
  std::erase_if(strokes, [](const auto& stroke) { return stroke.empty(); });
  if (strokes.empty() || pageCount_ <= 0) return;
  FilePoint from = strokes.front().front();
  FilePoint to = from;
  for (const auto& stroke : strokes) {
    for (const FilePoint& point : stroke) {
      from = {std::min(from.x, point.x), std::min(from.y, point.y)};
      to = {std::max(to.x, point.x), std::max(to.y, point.y)};
    }
  }
  for (auto& stroke : strokes) {
    for (FilePoint& point : stroke) point = {point.x - from.x, point.y - from.y};
  }
  Drawing drawing{.strokes = std::move(strokes),
                  .width = std::max(1.0, to.x - from.x),
                  .height = std::max(1.0, to.y - from.y),
                  .page = PageInSight()};
  const urnet::FilePdfPage& page = ValuesOf(pdf_->pages)[static_cast<size_t>(drawing.page)];
  const double width = std::min(page.width * kSignPart, page.height * kSignPart * drawing.width / drawing.height);
  const double height = width * drawing.height / drawing.width;
  const double left = (page.width - width) / 2;
  const double top = (page.height - height) / 2;
  drawing.area = {left, top, left + width, top + height};
  sliding_ = true;
  size_.Minimum(5);
  size_.Maximum(std::clamp(100 * page.height * drawing.width / drawing.height / page.width, 5.0, 100.0));
  size_.Value(100 * width / page.width);
  sliding_ = false;
  drawing_ = std::move(drawing);
  filling_ = false;
  Lay();
  DrawPages();
  if (const auto shown = shown_.find(drawing_->page); shown != shown_.end()) {
    shown->second->root.Focus(xaml::FocusState::Programmatic);
  }
}

void FilePdf::Put() {
  if (!drawing_) return;
  const Drawing drawing = std::move(*drawing_);
  drawing_.reset();
  const double grown = drawing.area.width() / drawing.width;
  auto strokes = drawing.strokes;
  for (auto& stroke : strokes) {
    for (FilePoint& point : stroke) point = {drawing.area.left + point.x * grown, drawing.area.top + point.y * grown};
  }
  Do([page = drawing.page, color = color_, width = static_cast<double>(width_),
      points = FilePointsText(strokes, true)](const FileCaller& file) { file.addDrawing(page, color, width, points); });
  Lay();
  DrawPages();
}

}  // namespace urnw::sidecar::bot
