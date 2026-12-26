// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "TeamSignInCard.h"

#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>

#include "AppController.h"
#include "LoginPage.h"
#include "MainWindow.xaml.h"
#include "PageContext.h"
#include "Sidecar/Shell/Words.h"

namespace urnw {

using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using pages::Loc;
using winrt::hstring;

namespace {

constexpr double kRing = 16;

// nullptr, the default look, for a style that isn't there
Style StyleNamed(const wchar_t* name) {
  const auto app = Application::Current();
  const auto key = winrt::box_value(hstring{name});
  return app && app.Resources().HasKey(key) ? app.Resources().Lookup(key).try_as<Style>() : nullptr;
}

Visibility Seen(bool seen) { return seen ? Visibility::Visible : Visibility::Collapsed; }

void SetLine(const TextBlock& line, const hstring& text) {
  // unchanged words aren't announced again
  if (line.Text() != text) line.Text(text);
  line.Visibility(Seen(!text.empty()));
}

hstring ErrorText(const teamsignin::View& view) {
  if (view.notOpened) return Loc("sso_browser_open_failed");
  return view.errorKey ? Loc(view.errorKey) : hstring{};
}

}  // namespace

// ---- the card ------------------------------------------------------------------

TeamSignInCard::TeamSignInCard(Acts acts) {
  root_.Spacing(12);
  error_.Style(StyleNamed(L"UrInlineErrorTextStyle"));
  Automation::AutomationProperties::SetLiveSetting(error_, Automation::Peers::AutomationLiveSetting::Polite);

  ring_.Width(kRing);
  ring_.Height(kRing);
  label_.TextWrapping(TextWrapping::Wrap);
  label_.TextAlignment(TextAlignment::Center);
  StackPanel content;
  content.Orientation(Orientation::Horizontal);
  content.Spacing(8);
  content.Children().Append(ring_);
  content.Children().Append(label_);
  button_.Style(StyleNamed(L"UrSecondaryButtonStyle"));
  button_.HorizontalAlignment(HorizontalAlignment::Stretch);
  button_.Content(content);
  Automation::AutomationProperties::SetAutomationId(button_, L"acceptance.team.continue");
  button_.Click([open = acts.open](const auto&, const auto&) { open(); });

  browser_.Spacing(8);
  waits_.TextWrapping(TextWrapping::Wrap);
  Automation::AutomationProperties::SetLiveSetting(waits_, Automation::Peers::AutomationLiveSetting::Polite);
  StackPanel ways;
  ways.Orientation(Orientation::Horizontal);
  ways.Spacing(8);
  again_.Click([open = acts.open](const auto&, const auto&) { open(); });
  leave_.Click([leave = std::move(acts.leave)](const auto&, const auto&) { leave(); });
  ways.Children().Append(again_);
  ways.Children().Append(leave_);
  browser_.Children().Append(waits_);
  browser_.Children().Append(ways);

  root_.Children().Append(error_);
  root_.Children().Append(button_);
  root_.Children().Append(browser_);
}

void TeamSignInCard::Hide() {
  if (!host_) return;
  // an element has one parent
  host_.Children().Clear();
  host_.Visibility(Visibility::Collapsed);
  host_ = nullptr;
}

void TeamSignInCard::Show(const Panel& host, const teamsignin::View& view) {
  using teamsignin::Shows;
  const bool browser = view.shows == Shows::Browser;
  const bool busy = view.shows == Shows::Busy;
  if (view.shows != Shows::Offer && !busy && !browser) {
    Hide();
    return;
  }
  if (host_ != host) {
    Hide();
    host_ = host;
    host_.Children().Append(root_);
    host_.Visibility(Visibility::Visible);
  }
  SetLine(error_, ErrorText(view));
  const hstring name = Loc("team_sso_continue");
  label_.Text(name);
  Automation::AutomationProperties::SetName(button_, name);
  ring_.IsActive(busy);
  ring_.Visibility(Seen(busy));
  button_.IsEnabled(!busy);
  button_.Visibility(Seen(!browser));
  waits_.Text(Loc("team_sso_finish_in_browser"));
  again_.Content(winrt::box_value(Loc("sign_in_open_page_again")));
  leave_.Content(winrt::box_value(Loc("cancel")));
  browser_.Visibility(Seen(browser));
}

// ---- the sign-in page's part of it (LoginPage.h) -------------------------------

void LoginPage::InitializeTeamSignIn() {
  const auto open = [] { App().teamSignIn().Open(); };
  const auto leave = [] { App().teamSignIn().Leave(); };
  teamCard_ = std::make_unique<TeamSignInCard>(TeamSignInCard::Acts{.open = open, .leave = leave});
  w_.TeamLinkCancelButton().Click([leave](const auto&, const auto&) { leave(); });
  w_.TeamSignInAgainButton().Click([open](const auto&, const auto&) { open(); });
  w_.TeamSignInLeaveButton().Click([leave](const auto&, const auto&) { leave(); });
  RenderTeamSignIn();
}

void LoginPage::RenderTeamSignIn() {
  using teamsignin::Shows;
  if (!teamCard_) return;
  const teamsignin::View view = App().teamSignIn().view();
  // the page of its own: an admin lets them in first, or their own sign-in waits here
  const bool whole = view.ownWaits || view.shows == Shows::Waiting;
  if (whole && loginStep_ != LoginStep::Team) {
    stepBeforeTeam_ = loginStep_;
    ShowLoginStep(LoginStep::Team);  // draws this again
    return;
  }
  if (!whole && loginStep_ == LoginStep::Team) {
    ShowLoginStep(stepBeforeTeam_);
    return;
  }
  const bool links = view.shows == Shows::Link;
  if (links && !teamLinks_) {
    teamLinks_ = true;
    // every way to sign in or to make an account is on the first page
    if (loginStep_ != LoginStep::Initial) {
      ShowLoginStep(LoginStep::Initial);
      return;
    }
  }
  teamLinks_ = links;
  w_.TeamLinkHead().Visibility(Seen(links));
  if (links) {
    w_.TeamLinkHeading().Text(sidecar::Say("team_sso_link_title", sidecar::InSentence(view.team)));
    w_.TeamLinkText().Text(Loc("team_sso_link_text"));
    w_.TeamLinkCancelButton().Content(winrt::box_value(Loc("cancel")));
  }
  if (whole) {
    teamCard_->Hide();
    RenderTeamStep(view);
    return;
  }
  const Panel host = loginStep_ == LoginStep::Initial    ? w_.TeamSignInInitial().as<Panel>()
                     : loginStep_ == LoginStep::Password ? w_.TeamSignInPassword().as<Panel>()
                     : loginStep_ == LoginStep::Create   ? w_.TeamSignInCreate().as<Panel>()
                                                         : Panel{nullptr};
  // another address was typed since
  const std::string typed = TypedUserAuth();
  const bool other = loginStep_ == LoginStep::Initial && view.shows == Shows::Offer && !typed.empty() &&
                     typed != view.email;
  if (host && !other) {
    teamCard_->Show(host, view);
  } else {
    teamCard_->Hide();
  }
}

void LoginPage::RenderTeamStep(const teamsignin::View& view) {
  using teamsignin::Shows;
  const bool waiting = view.shows == Shows::Waiting;
  const bool browser = view.shows == Shows::Browser;
  const bool busy = view.shows == Shows::Busy;
  w_.TeamSignInHeading().Text(waiting ? sidecar::Say("team_sso_waiting_title", sidecar::InSentence(view.team))
                                      : Loc("team_sso_continue"));
  SetLine(w_.TeamSignInText(), waiting   ? Loc("team_sso_waiting_text")
                               : browser ? Loc("team_sso_finish_in_browser")
                                         : hstring{});
  SetLine(w_.TeamSignInErrorText(), ErrorText(view));
  w_.TeamSignInRing().IsActive(busy);
  w_.TeamSignInRing().Visibility(Seen(busy));
  // to try again, and to open the browser's page once more
  w_.TeamSignInAgainButton().Content(
      winrt::box_value(Loc(browser ? "sign_in_open_page_again" : "team_sso_continue")));
  w_.TeamSignInAgainButton().Visibility(Seen(browser || view.shows == Shows::Offer));
  // the person's own sign-in counts all the same, and goes on from here
  w_.TeamSignInLeaveButton().Content(winrt::box_value(Loc(browser         ? "cancel"
                                                          : view.ownWaits ? "continue_txt"
                                                                          : "close")));
  w_.TeamSignInLeaveButton().Visibility(Seen(!busy));
}

void LoginPage::OnTeamSignInEnded(AuthResult const& result) {
  if (result.ok) return;  // the auth state relay swaps the page for the home view
  ShowLoginErrorFor(loginStep_, SignInFailureLine(result.error, result.refusalText, Loc("there_was_an_error_logging_in"),
                                                  result.signInFailureKind));
  w_.NoteReachFailure(result.error);
}

}  // namespace urnw
