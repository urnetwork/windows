// The parts the Top 200 claim's and Convert to TAO's sheets are built from: a
// button that can say it is busy, a value to read and copy, and an instant as
// the reader's locale writes it. Theme roles only, so both themes read.
//
// Every function runs on the UI thread.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>

namespace urnw::sheetparts {

winrt::Microsoft::UI::Xaml::Controls::TextBlock MakeText(double fontSize,
                                                         winrt::Microsoft::UI::Xaml::Media::Brush const& brush,
                                                         bool semibold = false);

// A sheet's button: its words and a spinner after them.
struct BusyButton {
  winrt::Microsoft::UI::Xaml::Controls::Button button{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock words{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ProgressRing ring{nullptr};
};

// Main is the sheet's one accent button, Danger its filled destructive one.
enum class ButtonKind { Main, Danger };
BusyButton MakeBusyButton(ButtonKind kind, std::function<void()> action);
// Collapsed for no words.
void SetBusyButton(BusyButton const& button, winrt::hstring const& text, bool enabled, bool busy);

// Utility actions: a glyph before the words, no fill. `glyph` is a Segoe Fluent
// code point.
winrt::Microsoft::UI::Xaml::Controls::HyperlinkButton MakeGlyphLink(wchar_t const* glyph,
                                                                    winrt::hstring const& text,
                                                                    std::function<void()> action);

// A tinted notice: the warning glyph, then the text of `words`.
winrt::Microsoft::UI::Xaml::Controls::Border MakeWarning(
    winrt::Microsoft::UI::Xaml::Controls::TextBlock const& words);

// A spinner, then the text of `words`: something outside the app is waited for.
winrt::Microsoft::UI::Xaml::Controls::Grid MakeWaiting(
    winrt::Microsoft::UI::Xaml::Controls::TextBlock const& words);

// Puts `text`, which is no secret, on the clipboard. False when Windows refused.
bool CopyPlain(std::string const& text);

// Opens an https page, and nothing else.
void OpenHttps(std::string const& url);

// "Dec 25, 2026 5:37 PM" in the user's locale and time zone; "" for no moment.
std::wstring DateTimeText(int64_t unixMillis);

inline constexpr wchar_t kCopyGlyph[] = L"\uE8C8";     // Copy
inline constexpr wchar_t kLeaveGlyph[] = L"\uE8BB";    // ChromeClose
inline constexpr wchar_t kRejoinGlyph[] = L"\uE72C";   // Refresh
inline constexpr wchar_t kOpenGlyph[] = L"\uE8A7";     // OpenInNewWindow

}  // namespace urnw::sheetparts
