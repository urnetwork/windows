// Where the person writes to support (S1): support's notice above it, whole and
// always, then what goes with the message, and the field. Until the notice is
// acknowledged a press on the field opens it (S3); without it there is no field, only
// why.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Support/SupportParts.h"
#include "Sidecar/Shell/MessageField.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::support {

class SupportComposer {
 public:
  struct Acts {
    std::function<void(std::string draft)> draft;
    std::function<void()> send;
    std::function<void()> notice;
    std::function<void()> attach;
    // to the oldest unread reply
    std::function<void()> unread;
    std::function<void()> refresh;
    std::function<void()> clearReply;
    std::function<void(std::string key)> removeFile;
    std::function<void()> removeBundle;
  };
  explicit SupportComposer(Acts acts);
  SupportComposer(const SupportComposer&) = delete;
  SupportComposer& operator=(const SupportComposer&) = delete;

  kit::FrameworkElement root() const { return root_; }
  void Show(const urnet::SidecarSupportSnapshot& snapshot);
  // The lines over the field take a share of the page and scroll within it, so the
  // field stays in sight in a low window or with large text.
  void Fit(double pageHeight);
  // The draft in the field is the sdk's again: of another controller, or sent.
  void SetDraft(const std::string& draft) { field_.SetText(draft); }

 private:
  void ShowFailure(const urnet::SidecarSupportSnapshot& snapshot);
  void ShowTags(const urnet::SidecarSupportSnapshot& snapshot);
  void ShowUnread(const urnet::SidecarSupportSnapshot& snapshot);
  void ShowLines();
  // A handler that does nothing once this is gone.
  template <class Handler>
  auto Living(Handler handler) const {
    return [alive = std::weak_ptr<bool>(alive_), handler = std::move(handler)](const auto&... args) {
      if (alive.lock()) handler(args...);
    };
  }

  const std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
  const Acts acts_;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel root_;
  winrt::Microsoft::UI::Xaml::Controls::Button unread_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::FontIcon unreadArrow_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock unreadWords_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ScrollViewer linesView_;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel lines_;
  Line banner_;
  Line failure_{{}, L"KitFieldWrongTextStyle"};
  Line failureMore_;
  Line noNotice_;
  Line closed_;
  Line noticeChanged_{{}, L"KitChipCautionTextStyle"};
  Line notice_;
  winrt::Microsoft::UI::Xaml::Controls::Panel tags_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Grid line_;
  winrt::Microsoft::UI::Xaml::Controls::Button attach_{nullptr};
  MessageField field_;
  winrt::Microsoft::UI::Xaml::Controls::Button first_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock firstWords_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Grid sendPlace_;
  winrt::Microsoft::UI::Xaml::Controls::Button send_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ProgressRing sending_;

  bool canSend_ = false;
  std::string replyTo_;
  std::string tagsShown_;
};

}  // namespace urnw::sidecar::support
