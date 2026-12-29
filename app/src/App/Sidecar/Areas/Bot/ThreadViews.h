// The rows of a run's thread (T1) as they are drawn: what the person and the agent
// said, a call with its output, and what else happened. All of it is someone else's
// words, so none is read as markup; what the app says is from the row's kind and its
// states.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <string>

#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Bot/FileCards.h"
#include "Sidecar/Core/ListWindow.h"
#include "Sidecar/Kit/WindowedList.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar {
class SidecarHost;
}

namespace urnw::sidecar::bot {

using ThreadRow = urnet::SidecarThreadRow;

// What a row opens, and what it asks about. A row shows no way to where there is none.
struct ThreadLinks {
  // the device whose session it is, "" for this one's own
  std::string device;
  // a search result's page, in the person's browser
  std::function<void(const std::string& url)> link;
  // the whole output of a call
  std::function<void(const std::string& rowKey)> output;
  // something the run left open (T35)
  std::function<void(const std::string& id)> leftOpen;
  std::function<void()> plan;
  // the calendars that are linked, in Settings
  std::function<void()> calendars;
  // whose sidecar tells the events that a call proposed; null, and their titles stand alone
  SidecarHost* host = nullptr;
  // the models, for another try with a stronger one
  std::function<void()> model;
  // The files a whole answer names; null while they are looked for, and the row is drawn
  // again once they are found. Without it an answer shows none.
  std::function<const NamedFiles*(const std::string& rowKey, const std::string& text)> files;
  std::function<void(const std::string& path)> file;
  // The words of the disclosure that a web search of an older run names, whose provider
  // isn't said. "" while they aren't read, and then no result shows; asked again, as the
  // row is drawn, once they are.
  std::function<winrt::hstring(const std::string& id)> disclosure;
  // the menu of a text that the person selected; null for the system's own. A message that can
  // be erased from the record has the argument of its page (RecordErase.h) as the text's Tag
  winrt::Microsoft::UI::Xaml::Controls::Primitives::FlyoutBase menu{nullptr};
  // What a press can do to one job of the run (T25). Null where nothing stops one.
  enum class JobStop { No, Offered, Asked };
  std::function<JobStop(const std::string& jobId)> jobStop;
  std::function<void(const std::string& jobId)> stopJob;
  // unfolds the row, or folds it again
  std::function<void(const std::string& rowKey)> fold;
  // whether the card of a call is among the rows, and the way to it
  std::function<bool(const std::string& callId)> hasCall;
  std::function<void(const std::string& callId)> call;
  // asks about a message that a removed device erased, by its entry ids
  std::function<void(const std::string& entryIds)> review;
};

// A row's element. It draws one row after another, and keeps the form of the last for
// the next of its kind.
class ThreadRowView final : public kit::WindowRow {
 public:
  // Draws the row at `at` with Set.
  using Draw = std::function<void(ThreadRowView& view, const kit::RowPlace& at)>;

  ThreadRowView(const ThreadLinks& links, Draw draw);
  ~ThreadRowView() override;

  kit::FrameworkElement root() const override { return root_; }
  void Show(const kit::RowPlace& at) override { draw_(*this, at); }
  bool Focus() override;
  winrt::hstring Name() const override;

  // Again for the row it shows, with more text: only the end of it is written.
  void Set(const ThreadRow& row, const ListText& text, bool first, bool open);

 private:
  enum class Form { None, Text, Call, Lines, Status, Parts };
  class Part;
  class TextPart;
  class CallPart;
  class LinesPart;
  class StatusPart;
  class ItemsPart;

  static Form FormOf(const ThreadRow& row);
  std::unique_ptr<Part> MakePart(Form form) const;

  const ThreadLinks links_;
  const Draw draw_;
  winrt::Microsoft::UI::Xaml::Controls::Border root_;
  Form form_ = Form::None;
  std::unique_ptr<Part> part_;
  // the row it shows is from a removed device, unread by any other: said to a screen reader
  bool notChecked_ = false;
};

}  // namespace urnw::sidecar::bot
