// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Theme.h"

#include <cstdint>
#include <exception>
#include <limits>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "Log.h"
#include "Strings.h"  // Narrow
#include "UrColors.h"

#include <winrt/Microsoft.UI.Xaml.Automation.h>

namespace urnw {

namespace {

using winrt::Microsoft::UI::Xaml::ElementTheme;
using winrt::Microsoft::UI::Xaml::FrameworkElement;
using winrt::Microsoft::UI::Xaml::Media::SolidColorBrush;

uint32_t Argb(winrt::Windows::UI::Color c) {
  return (static_cast<uint32_t>(c.A) << 24) | (static_cast<uint32_t>(c.R) << 16) |
         (static_cast<uint32_t>(c.G) << 8) | static_cast<uint32_t>(c.B);
}

winrt::Windows::UI::Color FromArgb(uint32_t argb) {
  return winrt::Windows::UI::Color{static_cast<uint8_t>(argb >> 24), static_cast<uint8_t>(argb >> 16),
                                   static_cast<uint8_t>(argb >> 8), static_cast<uint8_t>(argb)};
}

// A live brush's key: its token's two values.
uint64_t KeyOf(colors::ThemeColor const& color) {
  return (static_cast<uint64_t>(Argb(color.dark)) << 32) | Argb(color.light);
}

winrt::Windows::UI::Color ColorOf(uint64_t key, bool light) {
  return FromArgb(light ? static_cast<uint32_t>(key) : static_cast<uint32_t>(key >> 32));
}

// App.xaml's brushes and the tokens they are. The markup writes each token's
// dark value (tests/theme_tokens_test.go); Start recolors them for a light
// start before the window is built.
struct XamlBrush {
  wchar_t const* key;
  colors::ThemeColor color;
};
constexpr XamlBrush kXamlBrushes[] = {
    {L"UrBackgroundBrush", colors::kBackground},
    {L"UrSheetBrush", colors::kSheet},
    {L"UrCardBrush", colors::kCard},
    {L"UrCardHoverBrush", colors::kCardHover},
    {L"UrCardPressedBrush", colors::kCardPressed},
    {L"UrRowFillBrush", colors::kRowFill},
    {L"UrBorderBrush", colors::kBorder},
    {L"UrControlOutlineBrush", colors::kControlOutline},
    {L"UrSkeletonBrush", colors::kSkeleton},
    {L"UrScrimBrush", colors::kScrim},
    {L"UrScrimWellBrush", colors::kScrimWell},
    {L"UrTextBrush", colors::kText},
    {L"UrTextMutedBrush", colors::kTextMuted},
    {L"UrTextFaintBrush", colors::kTextFaint},
    {L"UrDecorationBrush", colors::kDecoration},
    {L"UrInverseTextBrush", colors::kInverseText},
    {L"UrOnActionBrush", colors::kOnAction},
    {L"UrDangerBrush", colors::kDanger},
    {L"UrGreenBrush", colors::kUrGreen},
    {L"UrPinkBrush", colors::kUrPink},
    {L"UrCoralBrush", colors::kUrCoral},
    {L"UrBlueMediumBrush", colors::kToggleAccent},
    {L"UrErrorTextBrush", colors::kErrorText},
    {L"UrProGoldBrush", colors::kProGold},
    {L"UrProGoldLightBrush", colors::kProGoldLight},
    {L"UrReferralGoldBrush", colors::kReferralGold},
    {L"UrReferralGoldFillBrush", colors::kReferralGoldFill},
    {L"UrReferralGoldLightBrush", colors::kReferralGoldLight},
    {L"UrReferralGoldPaleBrush", colors::kReferralGoldPale},
    {L"UrReferralGoldInkBrush", colors::kReferralGoldInk},
    {L"UrStatusConnectingBrush", colors::kStatusConnecting},
    {L"UrStatusIdleBrush", colors::kStatusIdle},
    {L"UrCoralSubtleBrush", colors::WithAlpha(colors::kUrCoral, 0x26)},
    {L"UrBlueMediumSubtleBrush", colors::WithAlpha(colors::kToggleAccent, 0x26)},
};

struct State {
  theme::Store store;
  appearance::Choice choice = appearance::kDefault;
  bool systemLight = true;
  bool started = false;
  // the live brushes by token (colors::MakeBrush), App.xaml's among them
  std::unordered_map<uint64_t, SolidColorBrush> brushes;
  // App.xaml's brush for a token whose live brush the code made first
  std::vector<std::pair<uint64_t, SolidColorBrush>> extraBrushes;
  std::vector<winrt::weak_ref<FrameworkElement>> tracked;
  std::vector<std::weak_ptr<std::function<void()>>> subscribers;
  HWND menuOwner = nullptr;
};

// Never destroyed: it holds XAML objects, which a static destructor would
// release after XAML has gone, at exit.
State& TheState() {
  static State* state = new State();
  return *state;
}

ElementTheme ThemeFor(bool light) { return light ? ElementTheme::Light : ElementTheme::Dark; }

// ---- the tray's menus -------------------------------------------------------
// Win32 menus have no documented dark mode. uxtheme's SetPreferredAppMode
// (ordinal 135, Windows 10 1903 and later), AllowDarkModeForWindow (133) and
// FlushMenuThemes (136) are what Windows's own apps use. The app runs on
// Windows 10 21H2 and later, which has all three; without them the menus keep
// the system's look.

enum class PreferredAppMode : int { Default = 0, AllowDark = 1, ForceDark = 2, ForceLight = 3 };

struct MenuThemeApi {
  PreferredAppMode(WINAPI* setPreferredAppMode)(PreferredAppMode) = nullptr;
  bool(WINAPI* allowDarkModeForWindow)(HWND, bool) = nullptr;
  void(WINAPI* flushMenuThemes)() = nullptr;
};

uint32_t WindowsBuild() {
  // GetVersionExW lies to a manifest that does not opt in (Startup.cpp OsVersion)
  using RtlGetVersionFn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
  HMODULE ntdll = ::GetModuleHandleW(L"ntdll.dll");
  auto rtlGetVersion =
      ntdll ? reinterpret_cast<RtlGetVersionFn>(::GetProcAddress(ntdll, "RtlGetVersion")) : nullptr;
  if (!rtlGetVersion) return 0;
  RTL_OSVERSIONINFOW info{};
  info.dwOSVersionInfoSize = static_cast<ULONG>(sizeof(info));
  if (rtlGetVersion(&info) != 0) return 0;
  return static_cast<uint32_t>(info.dwBuildNumber);
}

MenuThemeApi const& MenuTheme() {
  static const MenuThemeApi api = [] {
    MenuThemeApi loaded;
    // ordinal 135 was AllowDarkModeForApp(bool) before 1903
    constexpr uint32_t kFirstBuildWithAppMode = 18362;
    if (WindowsBuild() < kFirstBuildWithAppMode) return loaded;
    HMODULE uxtheme = ::LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!uxtheme) return loaded;
    loaded.setPreferredAppMode = reinterpret_cast<decltype(loaded.setPreferredAppMode)>(
        ::GetProcAddress(uxtheme, MAKEINTRESOURCEA(135)));
    loaded.allowDarkModeForWindow = reinterpret_cast<decltype(loaded.allowDarkModeForWindow)>(
        ::GetProcAddress(uxtheme, MAKEINTRESOURCEA(133)));
    loaded.flushMenuThemes = reinterpret_cast<decltype(loaded.flushMenuThemes)>(
        ::GetProcAddress(uxtheme, MAKEINTRESOURCEA(136)));
    return loaded;
  }();
  return api;
}

void ApplyMenuTheme(bool light, HWND owner) {
  MenuThemeApi const& api = MenuTheme();
  if (!api.setPreferredAppMode || !api.flushMenuThemes) return;
  api.setPreferredAppMode(light ? PreferredAppMode::ForceLight : PreferredAppMode::ForceDark);
  if (owner && api.allowDarkModeForWindow) api.allowDarkModeForWindow(owner, !light);
  api.flushMenuThemes();
}

// ---- applying ---------------------------------------------------------------

// Recolors the live brushes and re-themes the tracked elements and the tray's
// menus. A brush or an element that fails is logged and the rest still
// change: a half-applied theme is better than one that stops at the first
// failure.
void ApplyColors(bool light) {
  State& state = TheState();
  colors::detail::lightShown.store(light, std::memory_order_release);
  auto recolor = [light](uint64_t key, SolidColorBrush const& brush) {
    try {
      brush.Color(ColorOf(key, light));
    } catch (winrt::hresult_error const& e) {
      LogWarn("theme: a brush did not take the theme: {}", Narrow(std::wstring{e.message()}));
    }
  };
  for (auto const& [key, brush] : state.brushes) recolor(key, brush);
  for (auto const& [key, brush] : state.extraBrushes) recolor(key, brush);

  const ElementTheme requested = ThemeFor(light);
  std::erase_if(state.tracked, [requested](winrt::weak_ref<FrameworkElement> const& weak) {
    FrameworkElement element = weak.get();
    if (!element) return true;
    try {
      element.RequestedTheme(requested);
    } catch (winrt::hresult_error const& e) {
      LogWarn("theme: an element did not take the theme: {}", Narrow(std::wstring{e.message()}));
    }
    return false;
  });

  ApplyMenuTheme(light, state.menuOwner);
}

// Runs the subscribers, from a copy: a callback may subscribe, or drop its
// own subscription.
void Notify() {
  State& state = TheState();
  std::erase_if(state.subscribers,
                [](std::weak_ptr<std::function<void()>> const& weak) { return weak.expired(); });
  const auto subscribers = state.subscribers;
  for (auto const& weak : subscribers) {
    if (auto changed = weak.lock()) {
      try {
        (*changed)();
      } catch (winrt::hresult_error const& e) {
        LogWarn("theme: a surface did not redraw: {}", Narrow(std::wstring{e.message()}));
      } catch (std::exception const& e) {
        LogWarn("theme: a surface did not redraw: {}", e.what());
      }
    }
  }
}

// Shows the theme the choice and Windows's mode call for, and tells the
// subscribers. The colors change only when the theme shown does, or when
// `force` (at start).
void Apply(bool force) {
  State& state = TheState();
  const bool light = appearance::ShowsLight(state.choice, state.systemLight);
  LogInfo("theme: {} (appearance {}, windows {})", light ? "light" : "dark",
          appearance::NameOf(state.choice), state.systemLight ? "light" : "dark");
  if (force || light != colors::LightShown()) ApplyColors(light);
  Notify();
}

// App.xaml's Ur* brushes become their tokens' live brushes, so every
// StaticResource that names one follows the theme.
void AdoptXamlBrushes() {
  State& state = TheState();
  auto app = winrt::Microsoft::UI::Xaml::Application::Current();
  if (!app) return;
  auto resources = app.Resources();
  for (XamlBrush const& entry : kXamlBrushes) {
    if (entry.color.dark == entry.color.light) continue;
    auto key = winrt::box_value(winrt::hstring{entry.key});
    if (!resources.HasKey(key)) {
      LogWarn("theme: App.xaml has no {}", Narrow(std::wstring{entry.key}));
      continue;
    }
    auto brush = resources.Lookup(key).try_as<SolidColorBrush>();
    if (!brush) {
      LogWarn("theme: App.xaml's {} is not a SolidColorBrush", Narrow(std::wstring{entry.key}));
      continue;
    }
    const uint64_t tokenKey = KeyOf(entry.color);
    if (state.brushes.find(tokenKey) == state.brushes.end()) {
      state.brushes.emplace(tokenKey, brush);
    } else {
      state.extraBrushes.emplace_back(tokenKey, brush);
    }
  }
}

}  // namespace

namespace colors {

SolidColorBrush MakeBrush(ThemeColor c) {
  if (c.dark == c.light) return SolidColorBrush(c.dark);
  auto& brushes = TheState().brushes;
  const uint64_t key = KeyOf(c);
  if (auto found = brushes.find(key); found != brushes.end()) return found->second;
  SolidColorBrush brush(LightShown() ? c.light : c.dark);
  brushes.emplace(key, brush);
  return brush;
}

}  // namespace colors

namespace theme {

void Start(Store store) {
  State& state = TheState();
  if (state.started) return;
  state.started = true;
  state.store = std::move(store);
  if (state.store.read) {
    try {
      state.choice = state.store.read();
    } catch (std::exception const& e) {
      // the choice stays the default, Dark (Appearance.h kDefault)
      LogWarn("theme: the stored appearance did not read ({}), Dark", e.what());
    }
  }
  state.systemLight = SystemPrefersLight();
  AdoptXamlBrushes();
  Apply(/*force=*/true);
}

appearance::Choice CurrentChoice() { return TheState().choice; }

void SetChoice(appearance::Choice choice) {
  State& state = TheState();
  if (choice == state.choice) return;
  state.choice = choice;
  if (state.store.write) state.store.write(choice);
  Apply(/*force=*/false);
}

void OnStoredChoice(appearance::Choice choice) {
  State& state = TheState();
  if (!state.started || choice == state.choice) return;
  state.choice = choice;
  Apply(/*force=*/false);
}

bool SystemPrefersLight() {
  DWORD value = 1;
  DWORD size = sizeof(value);
  const LSTATUS read = ::RegGetValueW(HKEY_CURRENT_USER,
                                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                                      L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size);
  if (read != ERROR_SUCCESS) return true;
  return value != 0;
}

void OnSystemColorsChanged() {
  State& state = TheState();
  if (!state.started) return;
  const bool systemLight = SystemPrefersLight();
  if (systemLight == state.systemLight) return;
  state.systemLight = systemLight;
  Apply(/*force=*/false);
}

namespace {

namespace Controls = winrt::Microsoft::UI::Xaml::Controls;
namespace Automation = winrt::Microsoft::UI::Xaml::Automation;
namespace Media = winrt::Microsoft::UI::Xaml::Media;
using winrt::Microsoft::UI::Xaml::Application;
using winrt::Microsoft::UI::Xaml::CornerRadius;
using winrt::Microsoft::UI::Xaml::DependencyObject;
using winrt::Microsoft::UI::Xaml::DependencyProperty;
using winrt::Microsoft::UI::Xaml::FocusState;
using winrt::Microsoft::UI::Xaml::HorizontalAlignment;
using winrt::Microsoft::UI::Xaml::VerticalAlignment;
using winrt::Microsoft::UI::Xaml::Visibility;
using winrt::Microsoft::UI::Xaml::Style;
using winrt::Microsoft::UI::Xaml::TextWrapping;

winrt::Windows::Foundation::IInspectable AppResource(wchar_t const* key) {
  return Application::Current().Resources().TryLookup(winrt::box_value(winrt::hstring{key}));
}

// a dialog's title is a Heading, not the platform's own letters
void DressTitle(Controls::ContentDialog const& dialog) {
  const auto words = dialog.Title().try_as<winrt::Windows::Foundation::IReference<winrt::hstring>>();
  if (!words) return;
  Controls::TextBlock title;
  if (auto style = AppResource(L"UrTitleTextStyle")) title.Style(style.try_as<Style>());
  title.TextWrapping(TextWrapping::Wrap);
  title.Text(words.Value());
  Automation::AutomationProperties::SetName(dialog, words.Value());
  dialog.Title(title);
}

FrameworkElement Named(DependencyObject const& under, wchar_t const* name) {
  const int32_t count = Media::VisualTreeHelper::GetChildrenCount(under);
  for (int32_t i = 0; i < count; ++i) {
    const auto child = Media::VisualTreeHelper::GetChild(under, i);
    if (auto element = child.try_as<FrameworkElement>(); element && element.Name() == name) return element;
    if (auto found = Named(child, name)) return found;
  }
  return nullptr;
}

// Side by side the buttons have one height. Where a label doesn't fit on one line
// they stand one over the other, the primary on top; the platform's order stays.
void FitButtons(Controls::ContentDialog const& dialog) {
  const auto space = Named(dialog, L"CommandSpace").try_as<Controls::Grid>();
  if (!space) return;
  dialog.UpdateLayout();
  std::vector<Controls::Button> buttons;
  bool cut = false;
  for (wchar_t const* name : {L"PrimaryButton", L"SecondaryButton", L"CloseButton"}) {
    const auto button = Named(space, name).try_as<Controls::Button>();
    if (!button || button.Visibility() != Visibility::Visible) continue;
    button.VerticalAlignment(VerticalAlignment::Stretch);
    const float given = static_cast<float>(button.ActualWidth());
    button.Measure({std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity()});
    cut |= 0 < given && given + 0.5f < button.DesiredSize().Width;
    button.InvalidateMeasure();
    buttons.push_back(button);
  }
  if (!cut || buttons.size() < 2) return;
  // a button that leaves the tree loses the focus, and with it Enter and Escape
  const auto focused =
      winrt::Microsoft::UI::Xaml::Input::FocusManager::GetFocusedElement(dialog.XamlRoot()).try_as<Controls::Button>();
  // out of the template's columns: its states set each button's column
  Controls::StackPanel stack;
  stack.Spacing(8);
  for (auto const& button : buttons) {
    uint32_t at = 0;
    if (space.Children().IndexOf(button, at)) space.Children().RemoveAt(at);
    button.HorizontalAlignment(HorizontalAlignment::Stretch);
    stack.Children().Append(button);
  }
  Controls::Grid::SetColumnSpan(stack, 5);
  space.Children().Append(stack);
  for (auto const& button : buttons) {
    if (button == focused) button.Focus(FocusState::Programmatic);
  }
}

// Every dialog's shape (DESIGNSTYLE "Surfaces", "Buttons"): the sheet's fill alone,
// radius 12, 440 wide or 560 where what it holds needs it, 16 from the window's
// sides, a Heading and the app's buttons. What a dialog set itself stays.
void DressDialog(Controls::ContentDialog const& dialog) {
  auto resources = dialog.Resources();
  const auto put = [&resources](wchar_t const* key, winrt::Windows::Foundation::IInspectable const& value) {
    const auto boxed = winrt::box_value(winrt::hstring{key});
    if (!resources.HasKey(boxed)) resources.Insert(boxed, value);
  };
  // Windows lays its own layer over the fill
  put(L"ContentDialogTopOverlay", Media::SolidColorBrush(winrt::Windows::UI::Color{0, 0, 0, 0}));
  if (auto root = dialog.XamlRoot()) {
    const double room = static_cast<double>(root.Size().Width) - 32;
    if (0 < room) {
      put(L"ContentDialogMinWidth", winrt::box_value(room < 440 ? room : 440.0));
      put(L"ContentDialogMaxWidth", winrt::box_value(room < 560 ? room : 560.0));
    }
  }
  dialog.CornerRadius(CornerRadius{12, 12, 12, 12});
  const auto style = [&dialog](DependencyProperty const& property, wchar_t const* key) {
    if (dialog.ReadLocalValue(property) != DependencyProperty::UnsetValue()) return;
    if (auto found = AppResource(key)) dialog.SetValue(property, found);
  };
  style(Controls::ContentDialog::PrimaryButtonStyleProperty(), L"AccentButtonStyle");
  style(Controls::ContentDialog::SecondaryButtonStyleProperty(), L"UrDialogSecondaryButtonStyle");
  style(Controls::ContentDialog::CloseButtonStyleProperty(), L"UrDialogSecondaryButtonStyle");
  DressTitle(dialog);
  dialog.Opened([](Controls::ContentDialog const& opened, Controls::ContentDialogOpenedEventArgs const&) {
    FitButtons(opened);
  });
  dialog.RegisterPropertyChangedCallback(Controls::ContentDialog::TitleProperty(),
                                         [](DependencyObject const& sender, DependencyProperty const&) {
                                           if (auto changed = sender.try_as<Controls::ContentDialog>())
                                             DressTitle(changed);
                                         });
}

}  // namespace

void Track(FrameworkElement const& element) {
  if (!element) return;
  if (auto dialog = element.try_as<Controls::ContentDialog>()) DressDialog(dialog);
  element.RequestedTheme(ThemeFor(colors::LightShown()));
  State& state = TheState();
  // a dialog closed for good is let go of here, as at a change
  std::erase_if(state.tracked, [](winrt::weak_ref<FrameworkElement> const& weak) { return !weak.get(); });
  state.tracked.push_back(winrt::make_weak(element));
}

void SetMenuOwner(HWND hwnd) {
  State& state = TheState();
  state.menuOwner = hwnd;
  ApplyMenuTheme(colors::LightShown(), hwnd);
}

Subscription Subscribe(std::function<void()> changed) {
  auto subscription = std::make_shared<std::function<void()>>(std::move(changed));
  TheState().subscribers.push_back(subscription);
  return subscription;
}

}  // namespace theme

}  // namespace urnw
