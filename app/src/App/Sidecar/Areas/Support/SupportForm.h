// Support where there is no sidecar, which is when somebody needs it most (S1): at the
// page's foot, under why, the field and Send of the conversation. One line goes with the
// text and nothing else, and stands over the field as it goes out. When it can send, what
// that line is and whose the text is are the sdk's
// (sidecar_support_form_view_controller.go).
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <mutex>
#include <string>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Support/SupportParts.h"
#include "Sidecar/Shell/MessageField.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::support {

// The message being written, on its way from the controller that had it to the next: the
// conversation's or the form's, each on a strand of its own. What it holds is the sdk's
// `save`, which another person's controller refuses. One of them has it at a time.
class KeptMessage {
 public:
  void Put(std::string message) {
    const std::scoped_lock lock(lock_);
    message_ = std::move(message);
  }
  std::string Take() {
    const std::scoped_lock lock(lock_);
    return std::exchange(message_, {});
  }

 private:
  std::mutex lock_;
  std::string message_;
};

// Windows says that this computer has no network. Off the UI thread: it may wait.
bool HasNoNetwork();

class SupportForm {
 public:
  struct Acts {
    std::function<void(std::string draft)> draft;
    std::function<void()> send;
  };
  explicit SupportForm(Acts acts);
  SupportForm(const SupportForm&) = delete;
  SupportForm& operator=(const SupportForm&) = delete;

  // Hidden until the first Show.
  kit::FrameworkElement root() const { return root_; }
  void Show(const urnet::SidecarSupportFormSnapshot& snapshot);
  // Goes, with what is in the field: the next person sees nothing of it.
  void Hide();
  // The lines over the field take a share of the page and scroll within it.
  void Fit(double pageHeight);
  // The draft in the field is the sdk's again: of another controller, or sent.
  void SetDraft(const std::string& draft) { field_.SetText(draft); }

 private:
  const Acts acts_;
  winrt::Microsoft::UI::Xaml::Controls::Border root_;
  winrt::Microsoft::UI::Xaml::Controls::ScrollViewer linesView_;
  Line failure_{{}, L"KitFieldWrongTextStyle"};
  Line said_{{}, L"KitDetailStrongTextStyle"};
  Line goesTo_;
  // the very line that goes out, in no language
  winrt::Microsoft::UI::Xaml::Controls::TextBlock attached_{nullptr};
  MessageField field_;
  SendButton send_;
};

}  // namespace urnw::sidecar::support
