// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/FilePicture.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Windows.System.h>

#include "Sidecar/Areas/Bot/BotParts.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace shapes = xaml::Shapes;
using winrt::Windows::Foundation::IInspectable;
using winrt::Windows::Foundation::Point;
using winrt::Windows::System::VirtualKey;
using xaml::Automation::AutomationProperties;

namespace {

constexpr float kMostZoom = 8;
constexpr double kHighlight = 0.4;
// the tool that isn't a mark of the file's
constexpr char kCrop[] = "crop";
// what a key moves the frame by, of the shorter side
constexpr double kStep = 0.02;
constexpr double kLargeStep = 0.1;

bool TakesArea(const std::string& tool) {
  return tool == kCrop || tool == urnet::FilePictureBox || tool == urnet::FilePictureBlur;
}

shapes::Polyline LineOf(const std::vector<FilePoint>& points, const xaml::Media::Brush& brush, double width) {
  shapes::Polyline line;
  for (const FilePoint& point : points) line.Points().Append({static_cast<float>(point.x), static_cast<float>(point.y)});
  // a point alone is a dot
  if (points.size() == 1) {
    line.Points().Append({static_cast<float>(points[0].x + 0.1), static_cast<float>(points[0].y)});
  }
  line.Stroke(brush);
  line.StrokeThickness(std::max(1.0, width));
  line.StrokeStartLineCap(xaml::Media::PenLineCap::Round);
  line.StrokeEndLineCap(xaml::Media::PenLineCap::Round);
  line.StrokeLineJoin(xaml::Media::PenLineJoin::Round);
  line.IsHitTestVisible(false);
  return line;
}

std::vector<FilePoint> PointsOf(const std::optional<urnet::IntList>& numbers) {
  std::vector<FilePoint> points;
  const auto& all = ValuesOf(numbers);
  for (size_t at = 0; at + 1 < all.size(); at += 2) {
    points.push_back({static_cast<double>(all[at]), static_cast<double>(all[at + 1])});
  }
  return points;
}

}  // namespace

std::shared_ptr<FilePicture> FilePicture::Make(FileHost host) {
  LoadLook();
  const std::shared_ptr<FilePicture> made(new FilePicture(std::move(host)));
  made->Build();
  return made;
}

void FilePicture::Build() {
  for (int at = 0; at < 5; ++at) {
    controls::RowDefinition height;
    if (at != 3) height.Height(xaml::GridLengthHelper::Auto());
    root_.RowDefinitions().Append(height);
  }
  root_.RowSpacing(kit::kSpaceS);
  tools_ = std::make_unique<FileTools>(Loc("file_doc_tools"));
  lines_ = std::make_unique<FileTools>(Loc("file_doc_tools"));
  controls::Grid::SetRow(lines_->root(), 1);
  note_ = kit::MakeText(L"KitDetailTextStyle", Loc("file_doc_blur_note"));
  controls::Grid::SetRow(note_, 2);
  location_ = kit::MakeText(L"KitDetailTextStyle", Loc("file_doc_location"));
  controls::Grid::SetRow(location_, 4);
  for (const kit::FrameworkElement& part : {tools_->root(), lines_->root(), kit::FrameworkElement(note_),
                                            kit::FrameworkElement(location_)}) {
    root_.Children().Append(part);
  }

  paper_.Children().Append(under_);
  paper_.Children().Append(over_);
  paper_.Background(xaml::Media::SolidColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0}));
  // a photo is never turned about, whatever side the page reads from
  box_.FlowDirection(xaml::FlowDirection::LeftToRight);
  box_.Child(paper_);
  frame_.Content(box_);
  frame_.IsTabStop(true);
  frame_.UseSystemFocusVisuals(true);
  frame_.HorizontalAlignment(xaml::HorizontalAlignment::Center);
  frame_.VerticalAlignment(xaml::VerticalAlignment::Center);
  AutomationProperties::SetName(frame_, Loc("file_doc_row_picture"));
  scroller_.Content(frame_);
  scroller_.ZoomMode(controls::ZoomMode::Enabled);
  scroller_.MinZoomFactor(1);
  scroller_.MaxZoomFactor(kMostZoom);
  scroller_.HorizontalScrollMode(controls::ScrollMode::Auto);
  scroller_.HorizontalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
  scroller_.VerticalScrollBarVisibility(controls::ScrollBarVisibility::Auto);
  scroller_.IsTabStop(false);
  controls::Grid::SetRow(scroller_, 3);
  root_.Children().Append(scroller_);

  const std::weak_ptr<FilePicture> weak = weak_from_this();
  scroller_.SizeChanged([weak](const IInspectable&, const xaml::SizeChangedEventArgs&) {
    if (const auto self = weak.lock()) self->Fit();
  });
  frame_.PointerWheelChanged([weak](const IInspectable&, const xaml::Input::PointerRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (!self) return;
    const auto point = args.GetCurrentPoint(self->scroller_);
    args.Handled(true);
    self->Zoom(point.Properties().MouseWheelDelta() < 0 ? 1 / 1.2 : 1.2, point.Position());
  });
  frame_.KeyDown([weak](const IInspectable&, const xaml::Input::KeyRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (self && self->PressedKey(args.Key())) args.Handled(true);
  });
  const auto placeOf = [](const FilePicture& self, const xaml::Input::PointerRoutedEventArgs& args) {
    const Point at = args.GetCurrentPoint(self.paper_).Position();
    return FilePoint{at.X, at.Y};
  };
  paper_.PointerPressed([weak, placeOf](const IInspectable& sender, const xaml::Input::PointerRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (!self || self->tool_.empty()) return;
    // the second finger moves and makes it larger
    if (!args.Pointer().IsInContact() || self->drawing_ || self->held_) return;
    args.Handled(true);
    sender.as<xaml::UIElement>().CapturePointer(args.Pointer());
    self->Began(placeOf(*self, args));
  });
  paper_.PointerMoved([weak, placeOf](const IInspectable&, const xaml::Input::PointerRoutedEventArgs& args) {
    const auto self = weak.lock();
    if (!self || (!self->drawing_ && !self->held_)) return;
    args.Handled(true);
    self->Went(placeOf(*self, args));
  });
  paper_.PointerReleased([weak](const IInspectable&, const xaml::Input::PointerRoutedEventArgs&) {
    if (const auto self = weak.lock()) self->Ended();
  });
  // the system took the pointer: what was begun is no line of the person's
  paper_.PointerCanceled([weak](const IInspectable&, const xaml::Input::PointerRoutedEventArgs&) {
    const auto self = weak.lock();
    if (!self) return;
    self->drawing_ = false;
    self->held_.reset();
    self->stroke_.clear();
    self->Draw();
  });
}

// ---- the file's own picture ----------------------------------------------------

void FilePicture::Show(const urnet::FileDocument& document, bool editable) {
  if (!document.picture) return;
  editable_ = editable;
  const auto before = std::exchange(picture_, document.picture);
  if (!editable_) tool_.clear();
  // a line isn't thrown away while it is drawn, but the picture under it may have turned
  if (before && (before->width != picture_->width || before->height != picture_->height)) area_.reset();
  if (color_.empty() && !ValuesOf(picture_->colors).empty()) color_ = ValuesOf(picture_->colors).front();
  const auto& widths = ValuesOf(picture_->widths);
  if (!HoldsOne(widths, width_) && !widths.empty()) width_ = widths[widths.size() / 2];
  if (!read_ || *read_ != picture_->file_revision) ReadPicture();
  if (std::exchange(revision_, document.revision) != document.revision || !before) {
    Fit();
    Draw();
  }
  SetShown(location_, picture_->has_location);
  DrawTools();
}

void FilePicture::ReadPicture() {
  read_ = picture_->file_revision;
  const std::weak_ptr<FilePicture> weak = weak_from_this();
  const auto shows = [weak, number = *read_](std::shared_ptr<const FileBytes> bytes) {
    ReadFileImage(std::move(bytes), true, [weak, number](const FileImage& image) {
      const auto self = weak.lock();
      // another one is on its way by now
      if (!self || self->read_ != number) return;
      self->image_ = image;
      self->failed_ = !image.whole;
      self->Draw();
    });
  };
  if (host_.sample) {
    shows(std::make_shared<const FileBytes>(host_.sample->picture));
    return;
  }
  host_.file->Ask<FileBytes>([](const FileCaller& file) { return file.getFile(); },
                             [weak, shows, opens = picture_->needs_opening](const FileBytes* bytes, bool) {
                               const auto self = weak.lock();
                               if (!self || !bytes) return;
                               auto held = std::make_shared<const FileBytes>(*bytes);
                               if (opens) {
                                 self->OpenPicture(std::move(held));
                               } else {
                                 shows(std::move(held));
                               }
                             });
}

// The shared code can't read this kind: it gets the picture as a PNG file that the system's
// own reader made, or nothing, and says then that this device can't open it.
void FilePicture::OpenPicture(std::shared_ptr<const FileBytes> bytes) {
  OpenFileImage(std::move(bytes), [file = host_.file](FileBytes png) {
    file->Act([png = std::move(png)](const FileCaller& caller) {
      caller.putPicture(png.data(), static_cast<int32_t>(png.size()));
    });
  });
}

// ---- drawing -------------------------------------------------------------------

void FilePicture::Fit() {
  if (!picture_ || picture_->width <= 0 || picture_->height <= 0) return;
  const double width = static_cast<double>(picture_->width);
  const double height = static_cast<double>(picture_->height);
  for (const Canvas& canvas : {paper_, under_, over_}) {
    canvas.Width(width);
    canvas.Height(height);
  }
  xaml::Media::RectangleGeometry all;
  all.Rect({0, 0, static_cast<float>(width), static_cast<float>(height)});
  under_.Clip(all);
  // as large as fits, and a small picture no larger than it is
  const double scale =
      std::min({1.0, scroller_.ActualWidth() / width, scroller_.ActualHeight() / height});
  if (scale <= 0) return;
  box_.Width(width * scale);
  box_.Height(height * scale);
}

kit::FrameworkElement FilePicture::MakeImage(const xaml::Media::ImageSource& source) const {
  controls::Image image;
  image.Source(source);
  image.Stretch(xaml::Media::Stretch::Fill);
  const double width = static_cast<double>(picture_->full_width);
  const double height = static_cast<double>(picture_->full_height);
  image.Width(width);
  image.Height(height);
  const FileTurn turn = FileTurnOf(picture_->turn_count, width, height, static_cast<double>(picture_->left),
                                   static_cast<double>(picture_->top));
  xaml::Media::MatrixTransform laid;
  laid.Matrix({turn.a, turn.b, turn.c, turn.d, turn.e, turn.f});
  image.RenderTransform(laid);
  image.IsHitTestVisible(false);
  AutomationProperties::SetAccessibilityView(image, xaml::Automation::Peers::AccessibilityView::Raw);
  return image;
}

void FilePicture::DrawMark(const Canvas& canvas, const std::string& kind, const std::string& color, double width,
                           const std::vector<FilePoint>& points) const {
  if (points.empty()) return;
  if (kind == urnet::FilePictureBlur) {
    if (points.size() < 2) return;
    const FileArea area =
        FileAreaOf(points.front(), points.back(), static_cast<double>(picture_->width), static_cast<double>(picture_->height));
    Canvas part;
    xaml::Media::RectangleGeometry clip;
    clip.Rect({static_cast<float>(area.left), static_cast<float>(area.top), static_cast<float>(area.width()),
               static_cast<float>(area.height())});
    part.Clip(clip);
    part.IsHitTestVisible(false);
    if (image_.blurred) {
      part.Children().Append(MakeImage(image_.blurred));
    } else {
      // never the clear pixels for want of the others
      shapes::Rectangle cover;
      cover.Fill(BrushOf({128, 128, 128}));
      cover.Width(static_cast<double>(picture_->width));
      cover.Height(static_cast<double>(picture_->height));
      part.Children().Append(cover);
    }
    canvas.Children().Append(part);
    return;
  }
  const auto brush = BrushOf(FileColorOf(color).value_or(FileColor{}), kind == urnet::FilePictureHighlight ? kHighlight : 1);
  if (kind == urnet::FilePictureBox) {
    if (points.size() < 2) return;
    const FileArea area =
        FileAreaOf(points.front(), points.back(), static_cast<double>(picture_->width), static_cast<double>(picture_->height));
    canvas.Children().Append(LineOf(
        {{area.left, area.top}, {area.right, area.top}, {area.right, area.bottom}, {area.left, area.bottom}, {area.left, area.top}},
        brush, width));
    return;
  }
  if (kind == urnet::FilePictureArrow) {
    const FilePoint from = points.front();
    const FilePoint to = points.back();
    canvas.Children().Append(LineOf({from, to}, brush, width));
    const double angle = std::atan2(to.y - from.y, to.x - from.x);
    const double size = std::max(4 * width, 12.0);
    const auto side = [&](double by) {
      return FilePoint{to.x - size * std::cos(angle + by), to.y - size * std::sin(angle + by)};
    };
    canvas.Children().Append(LineOf({side(std::numbers::pi / 7), to, side(-std::numbers::pi / 7)}, brush, width));
    return;
  }
  canvas.Children().Append(LineOf(points, brush, width));
}

void FilePicture::Draw() {
  if (!picture_) return;
  under_.Children().Clear();
  if (image_.whole && !picture_->needs_opening) under_.Children().Append(MakeImage(image_.whole));
  for (const urnet::FilePictureMark& mark : ValuesOf(picture_->marks)) {
    DrawMark(under_, mark.kind_id, mark.color, static_cast<double>(mark.width), PointsOf(mark.points));
  }
  DrawArea();
}

void FilePicture::DrawArea() {
  over_.Children().Clear();
  if (!picture_) return;
  if (drawing_ && !stroke_.empty()) {
    const auto points = tool_ == urnet::FilePictureArrow || TakesArea(tool_)
                            ? std::vector<FilePoint>{stroke_.front(), stroke_.back()}
                            : stroke_;
    DrawMark(over_, tool_, color_, static_cast<double>(width_), points);
  }
  if (!area_) return;
  const double width = static_cast<double>(picture_->width);
  const double height = static_cast<double>(picture_->height);
  if (tool_ == kCrop) {
    // what goes is dark
    for (const FileArea& gone :
         {FileArea{0, 0, width, area_->top}, FileArea{0, area_->bottom, width, height},
          FileArea{0, area_->top, area_->left, area_->bottom}, FileArea{area_->right, area_->top, width, area_->bottom}}) {
      shapes::Rectangle shade;
      shade.Fill(BrushOf({0, 0, 0}, 0.6));
      shade.Width(std::max(0.0, gone.width()));
      shade.Height(std::max(0.0, gone.height()));
      Canvas::SetLeft(shade, gone.left);
      Canvas::SetTop(shade, gone.top);
      over_.Children().Append(shade);
    }
  } else {
    DrawMark(over_, tool_, color_, static_cast<double>(width_), {{area_->left, area_->top}, {area_->right, area_->bottom}});
  }
  // a frame that is seen on any picture, and as wide at any size of it
  const double pixel = std::max(1.0, width / std::max(1.0, box_.Width()));
  const std::vector<FilePoint> corners{{area_->left, area_->top}, {area_->right, area_->top}, {area_->right, area_->bottom},
                                       {area_->left, area_->bottom}, {area_->left, area_->top}};
  over_.Children().Append(LineOf(corners, BrushOf({0, 0, 0}), 4 * pixel));
  over_.Children().Append(LineOf(corners, BrushOf({255, 255, 255}), 2 * pixel));
  for (const FilePoint& corner : corners) {
    over_.Children().Append(LineOf({corner}, BrushOf({0, 0, 0}), 16 * pixel));
    over_.Children().Append(LineOf({corner}, BrushOf({255, 255, 255}), 12 * pixel));
  }
}

// ---- the tools -----------------------------------------------------------------

void FilePicture::DrawTools() {
  const std::weak_ptr<FilePicture> weak = weak_from_this();
  std::vector<FileTool> tools;
  if (editable_ && area_) {
    tools.push_back({.key = "done", .name = Loc("done"), .run = [weak] {
                       if (const auto self = weak.lock()) self->PutArea();
                     }});
    tools.push_back({.key = "cancel", .name = Loc("cancel"), .run = [weak] {
                       if (const auto self = weak.lock()) self->Drop();
                     }});
  } else if (editable_) {
    const auto turn = [&](const char* key, bool right) {
      tools.push_back({.key = key, .name = Loc(key), .run = [weak, right] {
                         if (const auto self = weak.lock()) {
                           self->Do([right](const FileCaller& file) { file.turnPicture(right); });
                         }
                       }});
    };
    turn("file_doc_turn_left", false);
    turn("file_doc_turn_right", true);
    const auto takes = [&](const char* tool, const char* key) {
      tools.push_back({.key = tool, .name = Loc(key), .on = tool_ == tool, .run = [weak, tool] {
                         if (const auto self = weak.lock()) self->Take(tool);
                       }});
    };
    takes(kCrop, "file_doc_crop");
    for (const char* kind : {urnet::FilePicturePen, urnet::FilePictureHighlight, urnet::FilePictureArrow,
                             urnet::FilePictureBox, urnet::FilePictureBlur}) {
      takes(kind, FilePictureToolKey(kind));
    }
  }
  SetShown(tools_->root(), !tools.empty());
  tools_->Show(std::move(tools));

  const bool colored = editable_ && !tool_.empty() && tool_ != kCrop && tool_ != urnet::FilePictureBlur;
  std::vector<FileTool> lines;
  if (colored) {
    AddLineTools(
        lines, ValuesOf(picture_->colors), color_,
        [weak](const std::string& color) {
          const auto self = weak.lock();
          if (!self) return;
          self->color_ = color;
          self->DrawTools();
          self->DrawArea();
        },
        ValuesOf(picture_->widths), width_,
        [weak](int64_t width) {
          const auto self = weak.lock();
          if (!self) return;
          self->width_ = width;
          self->DrawTools();
          self->DrawArea();
        });
  }
  SetShown(lines_->root(), colored);
  lines_->Show(std::move(lines));
  const auto& marks = ValuesOf(picture_->marks);
  SetShown(note_, editable_ && (tool_ == urnet::FilePictureBlur ||
                                std::ranges::find(marks, urnet::FilePictureBlur, &urnet::FilePictureMark::kind_id) != marks.end()));
}

void FilePicture::Take(const std::string& tool) {
  area_.reset();
  stroke_.clear();
  drawing_ = false;
  tool_ = tool_ == tool ? std::string() : tool;
  if (tool_ == kCrop && picture_) {
    area_ = FileArea{0, 0, static_cast<double>(picture_->width), static_cast<double>(picture_->height)};
  }
  // a finger draws while a tool is on, and scrolls without one
  paper_.ManipulationMode(tool_.empty() ? xaml::Input::ManipulationModes::System : xaml::Input::ManipulationModes::None);
  DrawArea();
  DrawTools();
  if (!tool_.empty()) frame_.Focus(xaml::FocusState::Programmatic);
}

bool FilePicture::Drop() {
  if (tool_.empty()) return false;
  Take(tool_);
  return true;
}

void FilePicture::Focus() { frame_.Focus(xaml::FocusState::Programmatic); }

void FilePicture::Do(std::function<void(const FileCaller&)> action) {
  if (editable_) host_.file->Act(std::move(action));
}

// ---- drawing on it -------------------------------------------------------------

void FilePicture::Began(FilePoint at) {
  if (area_) {
    // near a corner it is sized, inside it is moved
    const double reach = 24 * std::max(1.0, static_cast<double>(picture_->width) / std::max(1.0, box_.Width()));
    const auto isNear = [&](double x, double y) { return std::hypot(at.x - x, at.y - y) <= reach; };
    sizes_ = true;
    const FileArea area = *area_;
    // the corner across is the one that stays
    if (isNear(area.left, area.top)) {
      held_ = FilePoint{area.right, area.bottom};
    } else if (isNear(area.right, area.top)) {
      held_ = FilePoint{area.left, area.bottom};
    } else if (isNear(area.left, area.bottom)) {
      held_ = FilePoint{area.right, area.top};
    } else if (isNear(area.right, area.bottom)) {
      held_ = FilePoint{area.left, area.top};
    } else {
      const bool inside = area.left <= at.x && at.x <= area.right && area.top <= at.y && at.y <= area.bottom;
      // the whole picture can't move: a new part is drawn on it
      const bool moves = inside && (area.width() < static_cast<double>(picture_->width) ||
                                    area.height() < static_cast<double>(picture_->height));
      sizes_ = !moves;
      held_ = at;
    }
    return;
  }
  drawing_ = true;
  stroke_ = {at};
  DrawArea();
}

void FilePicture::Went(FilePoint at) {
  const double width = static_cast<double>(picture_->width);
  const double height = static_cast<double>(picture_->height);
  if (area_ && held_) {
    if (sizes_) {
      area_ = FileAreaOf(*held_, at, width, height);
    } else {
      area_ = FileAreaMoved(*area_, at.x - held_->x, at.y - held_->y, width, height);
      held_ = at;
    }
  } else if (drawing_) {
    at = {std::clamp(at.x, 0.0, width), std::clamp(at.y, 0.0, height)};
    // no point for a step that nobody sees
    const double least = std::max(1.0, width / std::max(1.0, box_.Width()));
    if (std::hypot(at.x - stroke_.back().x, at.y - stroke_.back().y) < least) return;
    stroke_.push_back(at);
  }
  DrawArea();
}

void FilePicture::Ended() {
  if (std::exchange(held_, std::nullopt)) return;
  if (!std::exchange(drawing_, false) || stroke_.empty()) return;
  std::vector<FilePoint> points = std::exchange(stroke_, {});
  const bool isLine = tool_ == urnet::FilePicturePen || tool_ == urnet::FilePictureHighlight;
  if (!isLine) points = {points.front(), points.back()};
  // a press that went nowhere is no box
  if (!isLine && points.front() == points.back()) {
    DrawArea();
    return;
  }
  Do([kind = tool_, color = color_, width = width_, points](const FileCaller& file) {
    if (kind == urnet::FilePictureBlur) {
      const FileArea area = FileAreaOf(points.front(), points.back(), 1e9, 1e9);
      file.blurPicture(std::llround(area.left), std::llround(area.top), std::llround(area.right), std::llround(area.bottom));
    } else {
      file.markPicture(kind, color, width, FilePointsText({points}, false));
    }
  });
  // it stands there until the file's own mark does
  DrawArea();
}

void FilePicture::PutArea() {
  if (!area_) return;
  const FileArea area = *area_;
  Do([area, kind = tool_, color = color_, width = width_](const FileCaller& file) {
    const auto left = std::llround(area.left);
    const auto top = std::llround(area.top);
    const auto right = std::llround(area.right);
    const auto bottom = std::llround(area.bottom);
    if (kind == kCrop) {
      file.cropPicture(left, top, right, bottom);
    } else if (kind == urnet::FilePictureBlur) {
      file.blurPicture(left, top, right, bottom);
    } else {
      file.markPicture(kind, color, width, FilePointsText({{{area.left, area.top}, {area.right, area.bottom}}}, false));
    }
  });
  Drop();
}

bool FilePicture::PressedKey(VirtualKey key) {
  if (!picture_) return false;
  const bool shift = IsKeyDown(VirtualKey::Shift);
  if (IsKeyDown(VirtualKey::Control)) {
    if (key != VirtualKey::Z && key != VirtualKey::Y) return false;
    host_.history(key == VirtualKey::Y || shift);
    return true;
  }
  if (key == VirtualKey::Add || key == static_cast<VirtualKey>(187)) {
    Zoom(1.2, {static_cast<float>(scroller_.ActualWidth() / 2), static_cast<float>(scroller_.ActualHeight() / 2)});
    return true;
  }
  if (key == VirtualKey::Subtract || key == static_cast<VirtualKey>(189)) {
    Zoom(1 / 1.2, {static_cast<float>(scroller_.ActualWidth() / 2), static_cast<float>(scroller_.ActualHeight() / 2)});
    return true;
  }
  if (key == VirtualKey::Escape) return Drop();
  const double width = static_cast<double>(picture_->width);
  const double height = static_cast<double>(picture_->height);
  if (!area_) {
    // a box and a blurred part without a pointer: a frame in the middle, moved with the arrows
    if (key != VirtualKey::Enter || !TakesArea(tool_)) return false;
    area_ = FileArea{width / 4, height / 4, width * 3 / 4, height * 3 / 4};
    DrawArea();
    DrawTools();
    return true;
  }
  if (key == VirtualKey::Enter) {
    PutArea();
    return true;
  }
  const double step = std::max(1.0, std::min(width, height) * (IsKeyDown(VirtualKey::Menu) ? kLargeStep : kStep));
  const double x = key == VirtualKey::Left ? -step : key == VirtualKey::Right ? step : 0;
  const double y = key == VirtualKey::Up ? -step : key == VirtualKey::Down ? step : 0;
  if (x == 0 && y == 0) return false;
  // with Shift the right bottom corner moves
  area_ = shift ? FileAreaOf({area_->left, area_->top},
                             {std::max(area_->left + 1, area_->right + x), std::max(area_->top + 1, area_->bottom + y)}, width,
                             height)
                : FileAreaMoved(*area_, x, y, width, height);
  DrawArea();
  return true;
}

void FilePicture::Zoom(double by, Point around) {
  const float before = scroller_.ZoomFactor();
  const float after = std::clamp(static_cast<float>(before * by), 1.0f, kMostZoom);
  if (after == before) return;
  // what is under the pointer stays there
  const double grown = after / before;
  scroller_.ChangeView((scroller_.HorizontalOffset() + around.X) * grown - around.X,
                       (scroller_.VerticalOffset() + around.Y) * grown - around.Y, after, true);
}

}  // namespace urnw::sidecar::bot
