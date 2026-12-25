// A hidden line to type a secret in, for a page that hands it over with one press. The
// platform's own box has the text until then: no item, snapshot, draft or log of the
// app's ever does. The kit's Field tells its text at each letter, so it isn't for these.
//
// UI thread only, but for SecretBytes.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar::settings {

// A secret on its way to the sdk, in UTF-8. It is cleared with the last that holds it.
class SecretBytes {
 public:
  explicit SecretBytes(std::wstring_view text);
  // what a file has, as it is
  SecretBytes(const uint8_t* bytes, size_t count) : bytes_(bytes, bytes + count) {}
  ~SecretBytes();
  SecretBytes(const SecretBytes&) = delete;
  SecretBytes& operator=(const SecretBytes&) = delete;

  const uint8_t* data() const { return bytes_.data(); }
  int32_t size() const { return static_cast<int32_t>(bytes_.size()); }

 private:
  std::vector<uint8_t> bytes_;
};

using SecretPtr = std::shared_ptr<const SecretBytes>;

class SecretField : private bot::Lives {
 public:
  struct Settings {
    // the first letter came or the last went, or it is shown or hidden now
    std::function<void()> changed;
    // Enter
    std::function<void()> entered;
    // A button in it shows what was typed: for a code of words, whose mistakes only the
    // person can find.
    bool canShow = false;
  };

  explicit SecretField(Settings settings);
  ~SecretField() { Clear(); }
  SecretField(const SecretField&) = delete;
  SecretField& operator=(const SecretField&) = delete;

  // The field with its label, and `line` under it: a hint, or what is wrong.
  kit::Item Of(const std::string& key, const kit::hstring& label, const kit::hstring& line = {},
               kit::Tone tone = kit::Tone::Neutral, bool enabled = true) const;
  bool empty() const { return empty_; }
  // What was typed is there to read: the page leaves the window out of captures.
  bool isShown() const { return shown_ && !empty_; }
  void Hide();
  // What was typed. It stays, for one that may have to be corrected.
  SecretPtr Read() const;
  // The same, which leaves the field empty.
  SecretPtr Take();
  void Clear();

 private:
  void Edge(bool focused) const;
  void SetShown(bool shown);

  const Settings settings_;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel root_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock label_;
  winrt::Microsoft::UI::Xaml::Controls::Border frame_;
  winrt::Microsoft::UI::Xaml::Controls::PasswordBox box_;
  winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton show_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock line_;
  bool empty_ = true;
  bool shown_ = false;
};

}  // namespace urnw::sidecar::settings
