// A page that asks the person for a yes: an approval, a disclosure. What it asks scrolls
// over its buttons, and the one that agrees waits until the end of that was in view
// (Shell/ReadThrough.h). What it warns of also stands over the buttons while some of the
// page is out of sight: nobody agrees without a sign that there is a warning.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Sidecar/Core/EndSeen.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/ReadThrough.h"

namespace urnw::sidecar::settings {

struct Asked {
  // All that is asked, but not what the person sets on it: another text is read again.
  // "" for a page that asks nothing now.
  std::string request;
  std::vector<kit::hstring> warnings;
  // the item that is no longer part of it, "" for none
  std::string endsBefore;
  // what stays in view over the buttons: what came of a press, why one is off. The end of the
  // request where it would take more than half of the page
  std::vector<kit::Item> said;
};

class AskedPage : public std::enable_shared_from_this<AskedPage> {
 public:
  using SetFoot = std::function<void(std::vector<kit::Action>)>;

  // One for each thing that is asked. `setFoot` sets the page's buttons, and lives as
  // long as this.
  static std::shared_ptr<AskedPage> Make(SetFoot setFoot);

  kit::FrameworkElement root() const { return body_.root(); }
  // `foot`: the page's buttons, those that agree marked with `agrees`.
  void Show(std::vector<kit::Item> items, Asked asked, std::vector<kit::Action> foot);

 private:
  explicit AskedPage(SetFoot setFoot);
  void ShowItems();
  void ShowOver();
  void DrawFoot();
  // Once the layout is done: whether what is said has its room over the buttons.
  void Fit();

  const SetFoot setFoot_;
  const std::shared_ptr<kit::Column> column_ = kit::Column::Make();
  ReadThrough read_;
  FootedBody body_{read_.root()};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel over_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock warning_;
  const std::shared_ptr<kit::Column> said_ = kit::Column::MakeHead();
  std::string endsBefore_;
  std::vector<kit::Action> foot_;
  // as they were shown last, to draw them in the other place
  std::string request_;
  std::vector<kit::Item> items_;
  std::vector<kit::Item> saidItems_;
  SaidPlace place_;
  winrt::Microsoft::UI::Xaml::FrameworkElement::LayoutUpdated_revoker laidOut_;
};

}  // namespace urnw::sidecar::settings
