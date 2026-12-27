// How the sidecar's screens join the shell. Each area has a folder of its own under
// Sidecar/Areas with one file that adds its screens here, and an ItemGroup of its
// own in App.vcxproj, so no two areas edit the same lines:
//
//   void AddBurner(Areas& areas) {
//     areas.AddScreen("B1", [](const ScreenContext& context) {
//       return std::make_shared<BurnerHome>(context);
//     });
//   }
//
// A screen is named by its DESIGN-UI.md id and made when it is first shown. A
// section's first screen is its list (Core/Navigator.h): B1, T1, S1, A1. A route
// nobody added shows that it isn't available. The Linux app's sidecar/Area.hpp has
// the same calls.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Core/Navigator.h"
#include "Sidecar/Host/SidecarHost.h"

namespace urnw::sidecar {

class Plans;
class Screen;
namespace settings {
class SettingsWaiting;
}

// What a screen may ask of the shell. Every call is safe after the screen or the
// shell went: it then does nothing.
// What the page of the network's name and the window around it tell each other. UI thread
// only.
struct NameLink {
  // shows the window's own form that changes the name
  std::function<void()> edit;
  // the network has another name now
  std::function<void(const std::string& name)> changed;
  // X's hand-back that no page took so far, "" for none, and what tells the page that is there
  std::string returned;
  const void* page = nullptr;
  std::function<void()> onReturned;
};

struct ScreenContext {
  SidecarHost& host;
  Route route;
  // Opens a screen over this one, or, from a section's list, in the pane beside it.
  // A destination of the app as it ships opens the same way, by its tag
  // (IsAppPage, Core/Navigator.h).
  std::function<void(Route)> open;
  // Follows a link into another section.
  std::function<void(Section, std::vector<Route>)> follow;
  std::function<void()> back;
  // Shows a question or a sheet of the kit. False: one of the app's is up, and this
  // one was not shown.
  std::function<bool(const winrt::Microsoft::UI::Xaml::Controls::ContentDialog&)> show;
  // Says one line at the window's foot, for a moment.
  std::function<void(const winrt::hstring& line)> tell;
  // Whether Account's list has Developer: Advanced Mode.
  std::function<bool()> developer;
  // Screen::ShowsSecret said something new.
  std::function<void()> secret;
  // The compute plans and their sheet, which the shell shows over any screen (Plans.h).
  std::shared_ptr<Plans> plans;
  // How many settings wait for the person since a device was removed; null in a page that
  // leads to none of the shell's (SettingsToConfirm.h).
  std::shared_ptr<settings::SettingsWaiting> settingsWaiting = {};
  // Whether the person's own page Account leads to the network's own domains: told by
  // Account's list. Empty where nothing stands beside a list.
  std::function<void(bool)> accountDomains = {};
  // The network's name, for its page (Areas/Account/Names.h). Empty where no window is.
  std::shared_ptr<NameLink> name = {};
};

// Goes on with the session of one of this device's agents, in Bot.
using OpenAgent = std::function<void(const ScreenContext& context, const std::string& agentId)>;

class Areas {
 public:
  using Factory = std::function<std::shared_ptr<Screen>(const ScreenContext&)>;

  void AddScreen(const std::string& id, Factory make) { screens_[id] = std::move(make); }
  const Factory* Find(const std::string& id) const {
    const auto found = screens_.find(id);
    return found == screens_.end() ? nullptr : &found->second;
  }

  // How a screen of another section opens an agent's session. Bot's area sets it, before
  // or after another keeps this.
  const std::shared_ptr<OpenAgent>& openAgent() const { return openAgent_; }

  // Something to look at with no account: screens drawn from values written in the
  // preview, for --preview-ui=sidecar.<name> alone (Previews.cpp).
  struct Preview {
    Section section = Section::Connect;
    // in the list's place; empty for the section's own
    Factory first;
    // open beside it, or over it; empty for none
    Factory detail;
    // in the place of the section's side screen (SectionInfo), where it has one
    Factory side;
    // or the route that is, such as one of the app's own pages
    std::string open;
    // the tabs' badges and the migration bar
    urnet::SidecarShellSnapshot shell;
    // the plans, with the sheet that is open over the screens
    std::optional<urnet::SidecarComputePlansSnapshot> plans;
    // the compute balance that every bar of it draws
    std::optional<urnet::SidecarComputeBarSnapshot> bar;
    // the routes that open `detail`, its own last, so the list marks the row
    // and Back leads where it does; empty where no row opens it
    std::vector<Route> at;
    // the settings that wait for the person
    std::optional<urnet::SidecarSettingsToConfirmSnapshot> waiting;
  };
  void AddPreview(const std::string& name, Preview preview) { previews_[name] = std::move(preview); }
  // The list of the previews of `section` that bring none.
  void SetPreviewList(Section section, const Factory& first) {
    for (auto& [name, preview] : previews_) {
      if (preview.section == section && !preview.first) preview.first = first;
    }
  }
  const Preview* FindPreview(const std::string& name) const {
    const auto found = previews_.find(name);
    return found == previews_.end() ? nullptr : &found->second;
  }

 private:
  std::map<std::string, Factory> screens_;
  const std::shared_ptr<OpenAgent> openAgent_ = std::make_shared<OpenAgent>();
  std::map<std::string, Preview> previews_;
};

// Every area's own, in Areas.cpp.
Areas MakeAreas();

// Each defined in Areas/<Area>/<Area>Area.cpp.
void AddBurner(Areas& areas);
void AddBot(Areas& areas);
void AddSupport(Areas& areas);
void AddAccount(Areas& areas);
void AddStorage(Areas& areas);
// The sidecar's pages of Settings, whose routes are the ids of their rows.
void AddSettings(Areas& areas);
// The kit's and the shell's own previews.
void AddPreviews(Areas& areas);

}  // namespace urnw::sidecar
