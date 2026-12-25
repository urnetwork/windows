// A message as it was sent, drawn from the sdk's blocks (sidecar_mail_sent.go) with the
// app's own text styles. The app holds no HTML, and drawing a block loads nothing: a
// picture is asked for as its place comes near the part of the page that shows, one at a
// time.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>

#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::burner {

class SentPicture;

// A link in the app's own colour, in either theme (KitActionBrush): as made it has the
// system's, and it takes neither a style nor its text's theme.
winrt::Microsoft::UI::Xaml::Documents::Hyperlink MakeLink();

class SentBody {
 public:
  // `then` is told on the UI thread, once: what the sdk's ReadPicture answered.
  using Answer = std::function<void(const std::optional<urnet::SidecarMailPictureCopy>& copy)>;
  struct Acts {
    std::function<void(int64_t number, Answer then)> read;
    std::function<void(const urnet::SidecarMailLink& link)> follow;
  };
  explicit SentBody(Acts acts);
  ~SentBody();
  SentBody(const SentBody&) = delete;
  SentBody& operator=(const SentBody&) = delete;

  kit::FrameworkElement root() const { return root_; }
  // `webLoad`: how often the person asked for the pictures that are on the web, 0 for not yet.
  void Show(const std::vector<urnet::SidecarMailBlock>& blocks, int64_t webLoad);
  // They asked once more.
  void SetWebLoad(int64_t webLoad);

 private:
  kit::FrameworkElement MakeText(const urnet::SidecarMailBlock& block);
  // Asks for the next picture that is near what shows.
  void Look();
  void Take(const std::optional<urnet::SidecarMailPictureCopy>& copy);
  // No more pictures are held than those near what shows, and a few.
  void LetGo();

  const Acts acts_;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel root_;
  std::vector<std::shared_ptr<SentPicture>> pictures_;
  int64_t webLoad_ = 0;
  // the picture on its way; an answer to an earlier question is another's
  std::shared_ptr<SentPicture> reading_;
  int64_t question_ = 0;
  const std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

}  // namespace urnw::sidecar::burner
