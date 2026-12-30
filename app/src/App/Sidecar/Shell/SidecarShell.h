// The five-section shell (DESIGN-UI.md Tabs), in the main window while the sidecar's
// gate is open: Connect, Burner, Bot, Support and Account in the navigation, the
// migration bar (ST1) over every section, and each section's screens. Burner, Bot
// and Account are a list beside the chosen row's screen where there is room, and one
// over the other where there isn't; Core/Navigator.h keeps where the person is.
//
// The window's own destinations stay as they are and are shown by it, each a route
// here: Connect the first section's, the rest under Account. It is made as the gate
// opens and ended as it closes, with every screen and controller in it, and puts
// back what it changed, so the window with the gate closed is the shipped one.
//
// The screens come from Areas; a route nobody added shows that it isn't available.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.ViewManagement.h>

#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Compute/PlanSheet.h"
#include "Sidecar/Areas/Burner/BrowserAsk.h"
#include "Sidecar/Areas/Settings/PrivateInput.h"
#include "Sidecar/Areas/Settings/SettingsRows.h"
#include "Sidecar/Core/InSight.h"
#include "Sidecar/Core/Navigator.h"
#include "Sidecar/Host/SidecarHost.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Kit/SectionIcon.h"
#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/MigrationBar.h"
#include "Sidecar/Shell/Plans.h"
#include "Sidecar/Shell/Screen.h"
#include "Sidecar/Shell/SignOutAsk.h"
#include "Sidecar/Shell/TopLine.h"
#include "Sidecar/Shell/Unlock.h"
#include "UrComponents.h"

namespace urnw::sidecar {

// The parts of the main window it stands in (MainWindow.xaml).
struct ShellFrame {
  winrt::Microsoft::UI::Xaml::Controls::NavigationView nav{nullptr};
  // a row for the account's sign-in notice, and one for `destinations`
  winrt::Microsoft::UI::Xaml::Controls::Grid content{nullptr};
  winrt::Microsoft::UI::Xaml::FrameworkElement notice{nullptr};
  winrt::Microsoft::UI::Xaml::FrameworkElement destinations{nullptr};
};

class SidecarShell : public std::enable_shared_from_this<SidecarShell> {
 public:
  struct Callbacks {
    // the app holds no sign-in to the account, and what asks for one
    std::function<bool()> accountSignInNeeded;
    std::function<void()> signInToAccount;
    // Shows one of the window's destinations, or none for an empty route. The
    // route's argument is a place in it: "leaderboard" of the wallet's.
    std::function<void(const Route&)> showDestination;
    // the window's single-sheet gate: one ContentDialog at a time
    std::function<bool()> sheetOpen;
    std::function<void(bool open)> setSheetOpen;
    // A link of the plans' sheet leads to a screen of the shell: what stands over the shell
    // goes, the introduction or a page opened from it (LonePage.h).
    std::function<void()> uncover;
    // keeps the window out of screenshots, recordings and shared screens, or no more
    std::function<void(bool leave)> leaveOutOfCapture;
    // the page Account has a row to the network's own domains, or none
    std::function<void(bool shown)> accountDomains;
    // The network's name: the page Account shows the form that changes it, and the name that
    // the network has now stands everywhere.
    std::function<void()> editName;
    std::function<void(const std::string& name)> nameChanged;
    // the browsers that ask to use Burner, the app's one watch of them; null in a preview
    std::shared_ptr<burner::BrowserWatch> browsers;
    // what the plans need of the app around the sidecar (Plans.h)
    Plans::Callbacks plans;
    // SettingsGroups says something new
    std::function<void()> settingsGroups;
  };

  // Opens over `frame`, at the destination on show, `tag`.
  static std::shared_ptr<SidecarShell> Open(SidecarHost& host, ShellFrame frame, Callbacks callbacks,
                                            Areas areas, bool developer, const Sight& sight, const std::string& tag);
  ~SidecarShell();

  SidecarShell(const SidecarShell&) = delete;
  SidecarShell& operator=(const SidecarShell&) = delete;

  // Closes its screens and puts the window back. Returns the destination that the
  // closed app shows next. A window that is going needs none of it: the destructor
  // only closes the screens.
  std::string End();

  // The host's state, its sidecar or the shell's snapshot changed.
  void OnHost();
  // The person signed in to the account: the screens that asked for it show their own.
  void OnAccountSignIn();
  // The window went to the tray, was minimized, went behind another, or came back. Away,
  // a secret hides behind its Show.
  void SetSight(const Sight& sight);
  // Windows locked the session, or it was unlocked: a secret hides, and the screens are
  // covered meanwhile.
  void SetLocked(bool locked);
  // The window came to the front.
  void OnActivated() { plans_->OnReturn(); }
  void SetDeveloper(bool developer);
  // What the app's balance says of the network, at each change.
  void SetPlanGuest(const std::string& guest) { plans_->SetGuest(guest); }
  // The person signs out: asked first about what goes with it.
  void SignOut(SignOutStart start) { signOut_->Begin(std::move(start)); }
  // The width of the list beside the window's destinations, 0 for none.
  double DockedWidth() const { return dockedWidth_; }

  // ---- links ----
  // One of the window's destinations, opened by the window's own code.
  void OpenDestination(const std::string& tag);
  void Follow(Section section, std::vector<Route> routes);
  // X's hand-back of a claim on a name: to the page of the network's name, which opens where
  // it isn't there.
  void NameReturned(const std::string& url);
  // A screen opened by one of the window's destinations, over it. `returned` runs once
  // Back has shown that destination again: the keyboard goes on where it was.
  void OpenOver(Route route, std::function<void()> returned);
  // The sdk's landing of a notification, an email or the tray (the shell
  // controller's Land). False where it names a screen this shell has no route for.
  bool Land(const urnet::SidecarShellLanding& landing);

  // The plans with their sheet, which stands over a page beside the shell too (LonePage.h).
  const std::shared_ptr<Plans>& plans() const { return plans_; }

  // The sidecar's rows of Settings, for the page as it ships.
  std::vector<SettingsGroup> SettingsGroups() const;

  // --preview-ui=sidecar.<name>: what Previews.cpp or an area added by that name.
  void ShowPreview(const std::string& name);

 private:
  struct Opened {
    Route route;
    std::shared_ptr<Screen> screen;
    // it asks for the account's sign-in, in the route's place
    bool signIn = false;
  };
  // One section's screens: its list once shown, the one that stands beside it, and those
  // open over it.
  struct Place {
    std::shared_ptr<Screen> first;
    std::shared_ptr<Screen> side;
    std::vector<Opened> opened;
  };

  SidecarShell(SidecarHost& host, ShellFrame frame, Callbacks callbacks, Areas areas, bool developer,
               const Sight& sight);

  void Build();
  void BuildNavigation();
  void BuildContent();
  void BuildKeys();
  void MakePlans();
  // The sizes of the navigation, the panes and the counts, for the person's text size.
  void Fit();
  void Press(Section section);
  // Back as a key or the mouse asks for it: a screen's own page first, then the
  // shell's. False where neither leads anywhere.
  bool GoBack();
  void Back();
  void OpenFrom(const Route& from, Route route);
  // "Bring this device's files in" by itself, over what shows, while the sdk says so: until
  // the page's controller has started, once and for good.
  void OpenStorageJoin();
  // What a screen opened by `route` may ask, or, without one, the sheet over them all.
  ScreenContext ContextFor(std::optional<Route> route);
  std::shared_ptr<Screen> ScreenFor(const Route& route);
  std::shared_ptr<Screen> FirstOf(Section section);
  std::shared_ptr<Screen> SideOf(Section section);
  std::shared_ptr<Screen> OpenedAt(Place& place, const Route& route);
  void Put(const std::shared_ptr<Screen>& list, const std::shared_ptr<Screen>& page);
  void Show();
  void OnSecret();
  void Cover();
  // The tabs' unread counts, and whether their icons move.
  void ShowTabs();
  // The lines over every section.
  void ShowLines();
  // The keys were locked under a page that is open.
  void ShowUnlock();
  void ShowReadableSignIns();
  const urnet::SidecarShellSnapshot& Snapshot() const { return preview_ ? *preview_ : host_.shell(); }
  void DropClosed();
  bool ShowDialog(const winrt::Microsoft::UI::Xaml::Controls::ContentDialog& dialog);
  winrt::fire_and_forget RunDialog(winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog);
  void Tell(const winrt::hstring& line);

  SidecarHost& host_;
  const ShellFrame frame_;
  const Callbacks callbacks_;
  Areas areas_;
  // a preview's, in the host's place
  std::optional<urnet::SidecarShellSnapshot> preview_;
  bool developer_ = false;
  Sight sight_;
  bool locked_ = false;
  bool ended_ = false;
  // the page is open and its controller hasn't told the sdk yet
  bool joinOpened_ = false;

  // before the screens, which listen to it
  std::shared_ptr<Plans> plans_;
  std::shared_ptr<settings::SettingsWaiting> settingsWaiting_;
  std::unique_ptr<burner::BrowserAsk> browserAsk_;
  // the network's name, between its page and the window
  const std::shared_ptr<NameLink> name_ = std::make_shared<NameLink>();
  std::shared_ptr<const std::function<void()>> settingsListening_;

  Navigator navigator_;
  std::array<Place, kSections.size()> places_;
  InSight<Screen> inSight_;
  double dockedWidth_ = 0;
  // the destination on show, empty for none
  Route destination_;
  // what a destination opened over itself, and what it does once that is closed
  std::optional<Route> openedOver_;
  std::function<void()> returned_;

  // what the window had
  std::vector<winrt::Windows::Foundation::IInspectable> menuItems_;
  std::vector<winrt::Windows::Foundation::IInspectable> footerItems_;
  double expandedWidth_ = 0;
  double openPaneLength_ = 0;

  std::array<winrt::Microsoft::UI::Xaml::Controls::NavigationViewItem, kSections.size()> items_{
      nullptr, nullptr, nullptr, nullptr, nullptr};
  std::array<std::shared_ptr<kit::SectionIcon>, kSections.size()> icons_;
  // the shell sets the selection itself: what the navigation says of it is its own
  bool selecting_ = false;
  // the section a press just selected, until the press is over
  std::optional<Section> selected_;
  winrt::event_token selectionChanged_{};
  winrt::event_token itemInvoked_{};
  winrt::event_token sizeChanged_{};
  winrt::event_token pointerPressed_{};
  winrt::Windows::UI::ViewManagement::UISettings system_;
  winrt::event_token textScaleChanged_{};
  int64_t paneOpenChanged_ = 0;

  std::unique_ptr<compute::PlanSheet> planSheet_;
  std::unique_ptr<SignOutAsk> signOut_;
  std::unique_ptr<settings::PrivateInput> privateInput_;
  // the question or the sheet that is open
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog sheet_{nullptr};
  // the network needs a newer version than this one
  std::unique_ptr<TopLine> updateLine_;
  std::unique_ptr<TopLine> limitLine_;
  // one for each place that keeps the sign-in readable
  winrt::Microsoft::UI::Xaml::Controls::StackPanel readableLines_{nullptr};
  std::vector<std::unique_ptr<TopLine>> readable_;
  std::unique_ptr<MigrationBar> migrationBar_;
  std::unique_ptr<UnlockBar> unlockBar_;
  // what a screen says for a moment, over its foot
  winrt::Microsoft::UI::Xaml::Controls::InfoBar toldBar_{nullptr};
  std::unique_ptr<urnw::kit::Snackbar> told_;
  winrt::Microsoft::UI::Xaml::Controls::ColumnDefinition listColumn_{nullptr};
  // the screens in sight: a list beside its detail, with the hairline between, or a
  // screen in the destinations' place
  winrt::Microsoft::UI::Xaml::Controls::Grid screens_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ColumnDefinition screensListColumn_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Border listLine_{nullptr};
  // the section's icon beside its list, while nothing is chosen
  winrt::Microsoft::UI::Xaml::Controls::Grid emptyPane_{nullptr};
  std::shared_ptr<kit::SectionIcon> emptyIcon_;
  std::optional<Section> emptyIconOf_;
  // Back over a destination, which has none of its own
  winrt::Microsoft::UI::Xaml::Controls::Grid destinationBar_{nullptr};
};

}  // namespace urnw::sidecar
