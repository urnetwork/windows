// Where the person is in the five-section shell: which section, which screens
// are open on top of its first one, and how many panes the window has room for.
// Navigation is the platform's own part of a screen (plan/VIEW-CONTROLLERS.md);
// what a screen shows, and which sections and badges there are, is the sdk's.
//
// Burner, Bot and Account are a list with the chosen row beside it where there is
// room; a narrower window shows one of the two, and Back returns to the list.
// Resizing between them loses nothing: the open screens stay open. Each section
// keeps its own screens while another is on show.
//
// Pure and header-only: tools/sidecar-core-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace urnw::sidecar {

enum class Section { Connect, Burner, Bot, Support, Account };

// DESIGN-UI.md's order, with Leaderboard under Account (Q-UI-17).
inline constexpr std::array<Section, 5> kSections{Section::Connect, Section::Burner, Section::Bot,
                                                  Section::Support, Section::Account};

struct SectionInfo {
  // the shell's id, and the item's tag and automation id
  std::string_view id;
  const char* titleKey;
  // Segoe Fluent Icons, 0 for a drawing of its own (Kit/SectionIcon.h)
  wchar_t glyph;
  // its first screen's id: the list, where it has one
  std::string_view first;
  // a list with its detail beside it where there is room
  bool listDetail;
  // what stands beside the list while nothing is chosen, "" for nothing
  std::string_view rest;
  // a screen that has a pane of its own where there is room, and the section's first
  // screen the other one: the agents' feed beside the run. Where there isn't, it opens
  // like any other. "" for none
  std::string_view side = "";
};

inline SectionInfo InfoFor(Section section) {
  switch (section) {
    case Section::Connect:
      return {"connect", "connect", L'\xE80F', "C1", false, ""};
    case Section::Burner:
      return {"burner", "tab_burner", 0, "B1", true, ""};
    case Section::Bot:
      return {"bot", "tab_bot", 0, "T1", true, "", "T5"};
    case Section::Support:
      return {"support", "support", L'\xE8F2', "S1", false, ""};
    case Section::Account:
      break;
  }
  return {"account", "account", L'\xE77B', "A1", true, "account"};
}

inline std::optional<Section> SectionOf(std::string_view id) {
  for (const Section section : kSections) {
    if (InfoFor(section).id == id) return section;
  }
  return std::nullopt;
}

// The room a list and its detail take side by side.
struct PaneSettings {
  // in device independent pixels
  double listWidth = 0;
  // the narrowest the app's own pages are made for
  double detailMinWidth = 0;
};

inline PaneSettings DefaultPaneSettings() { return {.listWidth = 280, .detailMinWidth = 400}; }

// The sizes of the shell are for text at its usual size and grow with larger text:
// a window has room for as much as one that much narrower.
inline double ScaleOfSizes(double textScale) { return textScale < 1 ? 1 : textScale; }

inline PaneSettings PaneSettingsFor(double textScale) {
  PaneSettings settings = DefaultPaneSettings();
  settings.listWidth *= ScaleOfSizes(textScale);
  settings.detailMinWidth *= ScaleOfSizes(textScale);
  return settings;
}

// `width` is the content's, beside the navigation pane.
inline bool HasTwoPanes(double width, const PaneSettings& settings) {
  return settings.listWidth + settings.detailMinWidth <= width;
}

// The destinations of the app as it ships, by their tags. In the shell each is a
// route like any other: Connect the first section's own, the rest under Account.
inline bool IsAppPage(std::string_view id) {
  for (const std::string_view tag :
       {"connect", "network", "wallet", "account", "settings", "support", "developer"}) {
    if (tag == id) return true;
  }
  return false;
}

// The destination that leads to `id`, or none for one on Account's list. The survey
// opens from Settings (Q-UI-16).
inline std::string_view AppPageParent(std::string_view id) { return id == "support" ? "settings" : ""; }

// A screen by its DESIGN-UI.md id, and what it is of: an address, an agent, a
// device.
struct Route {
  std::string screen;
  std::string argument;

  bool operator==(const Route&) const = default;
};

// What the shell draws now.
struct Panes {
  Section section = Section::Connect;
  // the section's first screen
  bool showsFirst = true;
  // the open screen, beside the first or in its place; none where nothing is chosen
  std::optional<Route> detail;
  // a pane stands ready for the detail
  bool hasDetailPane = false;
  // beside it stands the section's side screen, and in it the first where nothing is
  // open
  bool showsSide = false;
  bool canGoBack = false;

  bool operator==(const Panes&) const = default;
};

// Which of a section's screens stands in a place.
enum class Standing { None, First, Side, Detail };

// Where the screens of `Panes` stand, or the destination of the app as it ships that has
// the page's place.
struct Stands {
  // beside the page
  Standing list = Standing::None;
  Standing page = Standing::None;
  Route destination;

  bool operator==(const Stands&) const = default;
};

inline Stands StandsOf(const Panes& panes) {
  Stands stands;
  if (panes.section == Section::Connect && !panes.detail) {
    stands.destination = {"connect", ""};
    return stands;
  }
  if (panes.showsSide) {
    stands.list = Standing::Side;
    stands.page = Standing::First;
  } else if (panes.showsFirst) {
    stands.list = Standing::First;
  }
  if (panes.detail && IsAppPage(panes.detail->screen)) {
    stands.destination = *panes.detail;
    stands.page = Standing::None;
  } else if (panes.detail) {
    // the side screen is the same one here as beside
    stands.page = panes.detail->screen == InfoFor(panes.section).side ? Standing::Side : Standing::Detail;
  }
  // a list alone is the page
  if (!panes.hasDetailPane && stands.list != Standing::None) {
    stands.page = std::exchange(stands.list, Standing::None);
  }
  return stands;
}

class Navigator {
 public:
  Section section() const { return section_; }

  void SetTwoPanes(bool twoPanes) { twoPanes_ = twoPanes; }

  // A press on a section. Another one is shown as it was left; the one on show
  // returns to its first screen.
  void Select(Section section) {
    if (section == section_) StackOf(section).clear();
    section_ = section;
  }

  // A row of the section's first screen: its screen takes the place of whatever
  // was open.
  void OpenFromFirst(Route route) {
    StackOf(section_) = {std::move(route)};
  }

  // A screen opened from another, in the same section.
  void Open(Route route) {
    std::vector<Route>& stack = StackOf(section_);
    if (IsSide(route)) {
      // there is one of it: beside, or where it was opened, or over what is open
      if (twoPanes_) return;
      const auto open = std::find_if(stack.begin(), stack.end(), [this](const Route& at) { return IsSide(at); });
      if (open != stack.end()) {
        stack.erase(open + 1, stack.end());
        return;
      }
    }
    if (!stack.empty() && stack.back() == route) return;
    stack.push_back(std::move(route));
  }

  // The same by the screen it was opened from.
  void OpenFrom(const Route& from, Route route) {
    // a row of the side screen is as one of the first's: both stand beside what opens
    const bool fromFirst = from.screen == InfoFor(section_).first || (twoPanes_ && IsSide(from));
    if (fromFirst && !IsSide(route)) {
      OpenFromFirst(std::move(route));
    } else {
      Open(std::move(route));
    }
  }

  // A screen opened from one of the app's own destinations, which is on show: over it, also
  // where it stands beside the list while nothing is chosen, so Back returns to it.
  void OpenOver(Route route) {
    std::vector<Route>& stack = StackOf(section_);
    if (const std::optional<Route> resting = stack.empty() ? Current().detail : std::nullopt) {
      stack.push_back(*resting);
    }
    Open(std::move(route));
  }

  // A link from outside the section: the tray, a notification, another section.
  // Back leads to the section's first screen.
  void Follow(Section section, std::vector<Route> routes) {
    section_ = section;
    StackOf(section) = std::move(routes);
  }

  // A destination of the app as it ships, opened by its own code: over the one that
  // leads to it, where it has one.
  void FollowAppPage(Route route) {
    if (route.screen == "connect") {
      Follow(Section::Connect, {});
      return;
    }
    std::vector<Route> routes;
    const std::string_view parent = AppPageParent(route.screen);
    if (!parent.empty()) routes.push_back({std::string(parent), ""});
    routes.push_back(std::move(route));
    Follow(Section::Account, std::move(routes));
  }

  // Closes the open screen and says which it was, so its row takes the focus
  // back. Nothing where Back has nowhere to go.
  std::optional<Route> Back() {
    if (!Current().canGoBack) return std::nullopt;
    std::vector<Route>& stack = StackOf(section_);
    // the side screen stands beside: what closes is what was opened over the first
    while (twoPanes_ && IsSide(stack.back())) stack.pop_back();
    Route closed = std::move(stack.back());
    stack.pop_back();
    return closed;
  }

  // The screens open in a section over its first, the last on show.
  const std::vector<Route>& Opened(Section section) const { return stacks_[Index(section)]; }

  // What was opened from the section's first screen, under whatever is open over it:
  // the row to mark there. None where nothing is open.
  std::optional<Route> Chosen() const {
    for (const Route& route : stacks_[Index(section_)]) {
      if (!IsSide(route)) return route;
    }
    return Current().detail;
  }

  // Another person, or nobody: every section starts at its first screen.
  void Reset() {
    for (std::vector<Route>& stack : stacks_) stack.clear();
    section_ = Section::Connect;
  }

  Panes Current() const {
    const std::vector<Route>& stack = stacks_[Index(section_)];
    const SectionInfo info = InfoFor(section_);
    Panes panes;
    panes.section = section_;
    if (!info.side.empty() && twoPanes_) {
      const auto open = std::find_if(stack.rbegin(), stack.rend(), [this](const Route& at) { return !IsSide(at); });
      if (open != stack.rend()) panes.detail = *open;
      panes.hasDetailPane = panes.showsSide = true;
      panes.showsFirst = !panes.detail;
      panes.canGoBack = panes.detail.has_value();
      return panes;
    }
    if (!stack.empty()) panes.detail = stack.back();
    if (info.listDetail && twoPanes_) {
      panes.hasDetailPane = true;
      if (!panes.detail && !info.rest.empty()) panes.detail = Route{std::string(info.rest), ""};
      // the row beside it is its way back
      panes.canGoBack = 1 < stack.size();
      return panes;
    }
    panes.showsFirst = stack.empty();
    panes.canGoBack = !stack.empty();
    return panes;
  }

 private:
  static size_t Index(Section section) { return static_cast<size_t>(section); }
  bool IsSide(const Route& route) const {
    const std::string_view side = InfoFor(section_).side;
    return !side.empty() && route.screen == side;
  }
  std::vector<Route>& StackOf(Section section) { return stacks_[Index(section)]; }

  Section section_ = Section::Connect;
  bool twoPanes_ = false;
  // the screens open over each section's first, the last on show
  std::array<std::vector<Route>, kSections.size()> stacks_;
};

}  // namespace urnw::sidecar
