// The secrets that were found in the run that shows (T38), and what redacting a text the
// person selected in it would reach (T39). No secret is drawn, only its masked form, and
// nothing waits on the person for it: it interrupts nothing.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Settings/PrivacyReading.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::bot {

// Asks something of the controller of the run's secrets, on its worker.
using AsksPrivacy = std::function<void(std::function<void(const settings::PrivacyController&)>)>;

// Whether the person can still decide about one of them.
bool HasSecretsToDecide(const settings::PrivacySnapshot& snapshot);

// One line in the run, which opens the sheet. Nothing while none is to be decided.
void AddSecrets(std::vector<kit::Item>& items, const settings::PrivacySnapshot& snapshot, const std::string& runName,
                std::function<void()> open);

// The question for each. `busy`: an answer is on its way. `redacts` runs before one that
// redacts is asked for.
SheetParts SecretsSheet(const settings::PrivacySnapshot& snapshot, bool busy, const AsksPrivacy& ask,
                        std::function<void()> redacts, std::function<void()> openPrivacy);

// How much of the history has the selected text, where it went, and what redacting it
// does not reach. The snapshot has a preview.
SheetParts RedactSheet(const settings::PrivacySnapshot& snapshot, bool busy, const AsksPrivacy& ask);
// What was redacted, and where nothing reaches it: once after each. `openFiles` leads to the
// harnesses' own files, where there is something to say of them.
SheetParts ReachSheet(const settings::PrivacySnapshot& snapshot, std::function<void()> openFiles);

// The system's menu of a selected text, with Redact in it, and with Erase on a message that the
// record has. One serves all of a run's texts, and none of it reads the clipboard.
class RedactMenu : private Lives {
 public:
  // `erase` opens the page that says what goes: the message is named by the text's Tag.
  RedactMenu(std::function<void(const hstring& selected)> redact, std::function<void(const std::string& message)> erase);
  winrt::Microsoft::UI::Xaml::Controls::Primitives::FlyoutBase flyout() const { return flyout_; }
  // Redact is offered only while the run's secrets can be read.
  void SetOn(bool on) { on_ = on; }

 private:
  winrt::Microsoft::UI::Xaml::Controls::TextCommandBarFlyout flyout_;
  bool on_ = false;
};

// Asks what redacting `selected` would reach. The bytes are cleared once they were read.
void PreviewRedaction(const AsksPrivacy& ask, int64_t version, const hstring& selected);

}  // namespace urnw::sidecar::bot
