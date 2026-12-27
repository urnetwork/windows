// A picture (DESIGN-UI.md T44): as large as fits, larger with the wheel or two fingers, and
// what the person does to it: turn, crop, draw and blur. The file keeps each of those as a
// step that Undo takes back, and says in which colours and widths to draw. A blurred part is
// drawn from so few pixels that nothing can be read; Save replaces what lies under it.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Bot/FileDocumentParts.h"
#include "Sidecar/Core/FileDocumentPlaces.h"

namespace urnw::sidecar::bot {

class FilePicture : public std::enable_shared_from_this<FilePicture> {
 public:
  static std::shared_ptr<FilePicture> Make(FileHost host);

  kit::FrameworkElement root() const { return root_; }
  void Show(const urnet::FileDocument& document, bool editable);
  void Focus();
  // What is begun ends before the file is left: true where something was.
  bool Drop();

 private:
  using Canvas = winrt::Microsoft::UI::Xaml::Controls::Canvas;

  explicit FilePicture(FileHost host) : host_(std::move(host)) {}
  void Build();
  void ReadPicture();
  void OpenPicture(std::shared_ptr<const FileBytes> bytes);
  void Fit();
  void Draw();
  void DrawMark(const Canvas& canvas, const std::string& kind, const std::string& color, double width,
                const std::vector<FilePoint>& points) const;
  kit::FrameworkElement MakeImage(const winrt::Microsoft::UI::Xaml::Media::ImageSource& source) const;
  void DrawTools();
  void Take(const std::string& tool);

  void Began(FilePoint at);
  void Went(FilePoint at);
  void Ended();
  // The part to crop, blur or frame that the keyboard and the pointer move.
  void DrawArea();
  bool PressedKey(winrt::Windows::System::VirtualKey key);
  void PutArea();
  void Zoom(double by, winrt::Windows::Foundation::Point around);
  void Do(std::function<void(const FileCaller&)> action);

  const FileHost host_;
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  std::unique_ptr<FileTools> tools_;
  std::unique_ptr<FileTools> lines_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock note_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock location_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ScrollViewer scroller_;
  winrt::Microsoft::UI::Xaml::Controls::ContentControl frame_;
  winrt::Microsoft::UI::Xaml::Controls::Viewbox box_;
  // in the pixels of the picture as it is shown
  Canvas paper_;
  Canvas under_;
  Canvas over_;

  bool editable_ = false;
  std::optional<urnet::FilePicture> picture_;
  FileImage image_;
  int64_t revision_ = -1;
  // the file's own picture that was read last
  std::optional<int64_t> read_;
  bool failed_ = false;

  std::string tool_;
  std::string color_;
  int64_t width_ = 0;
  std::vector<FilePoint> stroke_;
  bool drawing_ = false;
  std::optional<FileArea> area_;
  // where the pointer took hold of the area: a corner to size it, or all of it to move
  std::optional<FilePoint> held_;
  bool sizes_ = false;
};

}  // namespace urnw::sidecar::bot
