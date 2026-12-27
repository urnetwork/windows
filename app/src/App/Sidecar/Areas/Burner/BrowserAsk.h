// "Let Firefox use Burner?", over any page while a browser waits for the answer. The number
// has to be the one that the browser shows, so it stands large. The answer is the person's
// alone: nothing is chosen from the start, and Enter allows nothing.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>
#include <string>

#include <winrt/Microsoft.UI.Dispatching.h>

#include "Sidecar/Areas/Burner/BrowserWatch.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::burner {

class BrowserAsk {
 public:
  // `context` is the shell's own.
  BrowserAsk(kit::FrameworkElement over, ScreenContext context, std::shared_ptr<BrowserWatch> watch);
  ~BrowserAsk();
  BrowserAsk(const BrowserAsk&) = delete;
  BrowserAsk& operator=(const BrowserAsk&) = delete;

 private:
  void Draw();
  void Left();

  const kit::FrameworkElement over_;
  ScreenContext context_;
  const std::shared_ptr<BrowserWatch> watch_;
  // the browser whose question is up, "" for none
  std::string asked_;
  // another dialog stands in the way: that is not the person's no
  bool refused_ = false;
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer retry_{nullptr};
  SheetSlot slot_;
  BrowserWatch::Listening listening_;
};

}  // namespace urnw::sidecar::burner
