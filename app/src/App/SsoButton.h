// The single sign-on button: the one look Google, Apple, Microsoft and X share
// on the sign-in screen (LoginPage's single sign-on stack) and in Settings'
// Add sign-in method sheet (AddAuthSheet). Only the logo and the label differ.
//
// The look is UrSsoButtonStyle (App.xaml): the sign-in screen's pill, which is
// URButton's shape and states (UrButtonBaseStyle: full width, 48 tall, corner
// radius 12, PP NeueBit Bold 24, the content colour's 0.08 hover and 0.12
// pressed layer, 0.38 opacity disabled), white, with the label in the inverse
// text colour. The content is built here: the provider's logo in a fixed
// kLogoSize box immediately left of the label, kLogoGap between them, the two
// centred together as one group. While the provider's flow is in flight a
// spinner takes the logo's box, so the label does not move. A service the server
// switched off for now is dimmed as a disabled button is, but takes the click:
// the screen answers it with SsoOffLine.
//
// The logos keep their brand colours on the white: Google's four-colour G,
// Apple's black mark (the app's apple glyph, SessionGlyphs.h), Microsoft's four
// squares (10x10 on a 21x21 box, 1 apart), drawn as rectangles, and X's black
// mark (simple-icons, CC0). Microsoft's guide also draws a 1px grey border
// around a white button; it is left out so the four keep one look.
//
// UI thread only. A copy is another handle on the same controls.
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>

#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "SsoStack.h"

namespace urnw::kit {

// What a click on a service that is off says: its sign-in is off, and what to
// do instead.
winrt::hstring SsoOffLine(sso::Provider provider);

class SsoButton {
 public:
  // the logo's box and the gap between it and the label, in device-independent
  // pixels
  static constexpr double kLogoSize = 18;
  static constexpr double kLogoGap = 8;
  // the disabled state's opacity (UrButtonBaseTemplate), for a service that is off
  static constexpr double kOffOpacity = 0.38;

  explicit SsoButton(sso::Provider provider);

  sso::Provider provider() const { return provider_; }
  winrt::Microsoft::UI::Xaml::Controls::Button const& Root() const { return root_; }

  // The label from the store (sso::ButtonKey), which is also the button's UIA
  // name: its content is a panel, from which no name is derived.
  void ApplyStrings();
  // The spinner in the logo's box while the provider's flow is in flight.
  void SetInFlight(bool inFlight);
  // The server switched the service off for now, or on again: dimmed, still
  // clickable, and a screen reader hears the line a click shows.
  void SetOff(bool off);

 private:
  sso::Provider provider_;
  // shared with every copy and with the enabled-change handler
  std::shared_ptr<bool> off_ = std::make_shared<bool>(false);
  winrt::Microsoft::UI::Xaml::Controls::Button root_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Viewbox logo_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ProgressRing ring_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock label_{nullptr};
};

}  // namespace urnw::kit
