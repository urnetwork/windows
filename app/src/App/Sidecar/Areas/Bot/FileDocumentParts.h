// What the parts of a file that is more than plain text share (DESIGN-UI.md T43 to T46): the
// order in which they ask of it, one line of tools, and a picture's bytes on the screen.
//
// UI thread only, but for what a call runs on the file's own worker.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

#include "Sidecar/Core/FileDocumentWords.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Areas.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

using FileCaller = urnet::FileEditorViewController;
using FileBytes = std::vector<uint8_t>;

// Everything that is asked of the file goes through here, one after the other on the
// worker of its controller, in the order of the person's acts.
class FileQueue {
 public:
  using Then = std::function<void()>;
  // Runs `ask` on the worker, and what that gives back on the UI thread while the screen is
  // there.
  using Post = std::function<void(std::function<Then(const FileCaller&)> ask)>;

  explicit FileQueue(Post post) : post_(std::move(post)) {}

  void Act(std::function<void(const FileCaller&)> action);
  // `then` gets null where the file could not say, and whether nothing was done since it was
  // asked: an answer from before the last act is not what the person sees now.
  template <class Value>
  void Ask(std::function<Value(const FileCaller&)> ask, std::function<void(const Value*, bool latest)> then) {
    post_([ask = std::move(ask), then = std::move(then), number = *acts_, acts = acts_](const FileCaller& file) -> Then {
      std::shared_ptr<const Value> value;
      try {
        value = std::make_shared<const Value>(ask(file));
      } catch (const std::exception&) {
        LogFailure();
      }
      return [then, value, number, acts] { then(value.get(), number == *acts); };
    });
  }

 private:
  static void LogFailure();

  const Post post_;
  // how many acts there were, read and written on the UI thread
  const std::shared_ptr<int64_t> acts_ = std::make_shared<int64_t>(0);
};

// The rows and cells of a preview, which no file stands behind.
struct FileSample {
  std::vector<urnet::FilePageRow> rows;
  std::vector<urnet::FileGridRow> cells;
  FileBytes picture;
};

// What a part may ask of the page that it stands in. Every call is safe after that went.
struct FileHost {
  ScreenContext context;
  std::shared_ptr<FileQueue> file;
  // what a sheet opens over
  std::function<kit::FrameworkElement()> root;
  // Undo, and Redo where it is `forward`
  std::function<void(bool forward)> history;
  std::function<void(kit::Question)> ask;
  std::function<void(const kit::hstring&)> copy;
  // The app's own sheet for an address in the file: whole, before anything opens.
  std::function<void(const std::string& address)> follow;
  std::shared_ptr<const FileSample> sample;
};

template <class List, class Value>
bool HoldsOne(const List& list, const Value& value) {
  return std::ranges::find(list, value) != std::ranges::end(list);
}

// ---- a line of tools -----------------------------------------------------------

struct FileTool {
  // the same while the tool is
  std::string key;
  kit::hstring name;
  // a glyph for its face; without one its name is
  kit::hstring glyph;
  // a colour for its face
  std::optional<FileColor> color;
  // of one that stays on: filled while it is
  std::optional<bool> on;
  bool enabled = true;
  std::function<void()> run;
  // it opens these in the place of running
  std::vector<kit::Action> menu;
  // what a second click on it offers, and the keyboard's menu key
  std::vector<kit::Action> more;
  // the words it is known by to the keyboard, "Ctrl+B"
  kit::hstring shortcut;
};

// One line of them that scrolls sideways. A press leaves the keyboard where it was: the tools
// act on what is selected there. Tab passes the line as one stop.
class FileTools {
 public:
  explicit FileTools(const kit::hstring& name);
  kit::FrameworkElement root() const { return root_; }
  void Show(std::vector<FileTool> tools);

 private:
  using Button = winrt::Microsoft::UI::Xaml::Controls::Primitives::ButtonBase;

  Button Make(const FileTool& tool, size_t at);
  void Draw(const Button& button, const FileTool& tool) const;

  winrt::Microsoft::UI::Xaml::Controls::ScrollViewer root_;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel line_;
  // a press reads the last one that was shown
  const std::shared_ptr<std::vector<FileTool>> tools_ = std::make_shared<std::vector<FileTool>>();
};

// `actions` in the place of what the menu held.
void FillFileMenu(const winrt::Microsoft::UI::Xaml::Controls::MenuFlyout& menu, const std::vector<kit::Action>& actions);

// The colours and widths that the sdk offers for a line, as tools of one line.
void AddLineTools(std::vector<FileTool>& tools, const std::vector<std::string>& colors, const std::string& color,
                  std::function<void(const std::string&)> colored, const std::vector<int64_t>& widths, int64_t width,
                  std::function<void(int64_t)> widened);

// "Also in this file, unchanged: charts, comments", "" for nothing.
kit::hstring FileKeptLine(const std::vector<std::string>& ids);

winrt::Microsoft::UI::Xaml::Media::SolidColorBrush BrushOf(const FileColor& color, double opacity = 1);

bool IsKeyDown(winrt::Windows::System::VirtualKey key);

// The clipboard's text, empty where it has none or can't be read. From the UI thread.
winrt::Windows::Foundation::IAsyncOperation<winrt::hstring> CopiedText();

// ---- a picture -----------------------------------------------------------------

struct FileImage {
  // upright as the file says it stands, null where this computer can't read it
  winrt::Microsoft::UI::Xaml::Media::ImageSource whole{nullptr};
  // the same with so few pixels that nothing in it can be read
  winrt::Microsoft::UI::Xaml::Media::ImageSource blurred{nullptr};
};
// `then` runs on the UI thread, also where nothing could be read.
winrt::fire_and_forget ReadFileImage(std::shared_ptr<const FileBytes> bytes, bool blurs,
                                     std::function<void(const FileImage&)> then);
// A picture that the shared code can't read (HEIC) as a PNG file, by the system's own
// reader; empty where the system can't either.
winrt::fire_and_forget OpenFileImage(std::shared_ptr<const FileBytes> bytes, std::function<void(FileBytes)> then);
// `bytes` as a stream that the system reads from its start.
winrt::Windows::Foundation::IAsyncOperation<winrt::Windows::Storage::Streams::IRandomAccessStream> FileStreamOf(
    std::shared_ptr<const FileBytes> bytes);

}  // namespace urnw::sidecar::bot
