// Executable spec for the sign-in through a Team's own identity provider
// (App/TeamSignInFlow.h): what each of the sdk's states shows, that the browser opens once
// for each page, that the button is there only once it is offered, and which of the
// person's own sign-ins is linked first. Run on any host with a C++20 compiler:
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App team-sign-in-tests.cpp -o /tmp/team-sign-in-tests && /tmp/team-sign-in-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>

#include "TeamSignInFlow.h"

using namespace urnw::teamsignin;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << std::endl;
  }
}

Flow::Now At(std::string_view state, int64_t openId = 0, std::string_view error = {}) {
  return {.state = std::string(state),
          .error = std::string(error),
          .email = "ada@northwind.example",
          .team = "northwind",
          .openId = openId};
}

std::string KeyOf(const Flow& flow) {
  const char* key = flow.view().errorKey;
  return key ? key : "";
}

void TestButton() {
  Flow flow;
  Check(flow.view().shows == Shows::Nothing, "nothing before anything is known");
  flow.Hear(At("none"));
  Check(flow.view().shows == Shows::Nothing, "none: nothing");
  flow.Hear(At("looking"));
  Check(flow.view().shows == Shows::Nothing, "looking: nothing, so no address waits for it");
  flow.Hear(At("a_later_state"));
  Check(flow.view().shows == Shows::Nothing, "a state this app doesn't know: nothing");
  flow.Hear(At(kOffered));
  Check(flow.view().shows == Shows::Offer, "offered: the button");
  for (const auto state : {kOpening, kFinishing, kLinking}) {
    flow.Hear(At(state));
    Check(flow.view().shows == Shows::Busy, std::string(state) + ": the button, busy");
  }
}

void TestBrowser() {
  Flow flow;
  flow.Hear(At(kOffered));
  flow.Hear(At(kOpening));
  Check(flow.Hear(At(kBrowser, 1)).browse, "the first page opens");
  Check(flow.view().shows == Shows::Browser, "browser: what it waits for");
  Check(!flow.Hear(At(kBrowser, 1)).browse, "the same page isn't opened again");
  flow.SetNotOpened();
  Check(flow.view().notOpened, "a browser that didn't open is told");
  Check(flow.Hear(At(kBrowser, 2)).browse, "the person asked for it once more");
  Check(!flow.view().notOpened, "and that is a new try");
  flow.Hear(At(kFinishing, 2));
  Check(!flow.Hear(At(kBrowser, 2)).browse, "going back to it opens nothing");

  Flow restored;
  Check(!restored.Hear(At(kBrowser, 0)).browse, "an attempt of the app's last run has its page open already");
  Check(restored.view().shows == Shows::Browser, "and waits for it");
  Check(restored.Hear(At(kBrowser, 1)).browse, "until the person asks for it again");

  restored.Reset();
  Check(restored.view().shows == Shows::Nothing, "another controller starts over");
  Check(restored.Hear(At(kBrowser, 1)).browse, "with its pages counted anew");
}

void TestTake() {
  Flow flow;
  flow.Hear(At(kBrowser, 1));
  flow.Hear(At(kFinishing, 1));
  Check(flow.Hear(At(kDone, 1)).take, "done: the credential is taken");
  Check(!flow.Hear(At(kDone, 1)).take, "once");
  Check(flow.view().shows == Shows::Busy, "and the app signs in with it");
}

// Only a sign-in made at the link is linked. Whether it was made on the sign-in screen is
// SdkHost's to say (tests/team_sign_in_test.go).
void TestOwn() {
  for (const char* state : {"", "none", "looking", "offered", "opening", "browser", "finishing", "linking", "pending", "done"}) {
    Flow flow;
    flow.Hear(At(state, 1));
    Check(!flow.TakesOwn(), std::string("an own sign-in is the app's in the state ") + state);
  }
  for (const char* error : {"", "expired", "provider_gone", "other_account", "other_address", "no_access", "busy",
                            "unreachable", "failed"}) {
    Flow flow;
    flow.Hear(At(kFailed, 0, error));
    Check(!flow.TakesOwn(), std::string("and after the failure ") + error);
  }

  Flow flow;
  flow.Hear(At(kLink));
  Check(flow.view().shows == Shows::Link, "link: the usual screen, with what it is for");
  Check(flow.view().team == "northwind", "and the Team's name");
  Check(flow.TakesOwn() && !flow.OpensForOwn(), "the next own sign-in is linked, and it goes on by itself");
  flow.SetOwnWaits(true);
  Check(!flow.TakesOwn(), "one at a time");
  Check(flow.view().shows == Shows::Busy && flow.view().ownWaits, "it waits, and the screen says so");
  flow.Hear(At(kLinking));
  Check(flow.Hear(At(kDone)).take, "linked: the Team's credential signs in");

  Flow refused;
  refused.Hear(At(kLink));
  refused.SetOwnWaits(true);
  Check(!refused.Hear(At(kFailed, 0, "other_account")).dropOwn, "a refused link leaves the person's own sign-in");
  Check(refused.view().ownWaits, "which waits until they read why");
  Check(KeyOf(refused) == "team_sso_error_other_account", "in these words");

  Flow waiting;
  waiting.Hear(At(kLink));
  waiting.SetOwnWaits(true);
  Check(!waiting.Hear(At(kPending)).dropOwn, "an admin has to let them in: their own sign-in stays");
  Check(waiting.view().shows == Shows::Waiting && waiting.view().ownWaits, "and goes on from there");

  Flow ended;
  ended.Hear(At(kLink));
  ended.SetOwnWaits(true);
  Check(ended.Hear(At(kFailed, 0, kOwnSignIn)).dropOwn, "an own sign-in that ended isn't used");
  ended.SetOwnWaits(false);
  Check(KeyOf(ended).empty(), "the step where it was made says so, once");
  Check(ended.TakesOwn() && ended.OpensForOwn(), "a new one is linked, from the provider's page on");

  Flow alone;
  Check(!alone.Hear(At(kFailed, 0, kOwnSignIn)).dropOwn, "with none that waits there is none to drop");
  Check(KeyOf(alone) == "team_sso_error_own_sign_in", "and the button says why");
}

void TestWords() {
  Check(!ErrorKey("") && !ErrorKey("cancelled"), "the person left it: nothing to say");
  Check(std::string(ErrorKey("provider_unavailable")) == "team_sso_unavailable", "the provider can't be reached");
  Check(std::string(ErrorKey("unreachable")) == "team_sso_unavailable", "nor the server");
  for (const char* id : {"not_verified", "provider_gone", "expired", "own_sign_in", "other_account", "other_address",
                         "no_access", "busy"}) {
    Check(ErrorKey(id) == std::string("team_sso_error_") + id, std::string("the words for ") + id);
  }
  Check(std::string(ErrorKey("failed")) == "something_went_wrong", "anything else");

  Check(Required(std::string("team_sso_required")), "a Team that takes its provider's sign-in alone");
  Check(!Required(std::nullopt) && !Required(std::string("no_access")), "nothing else is that");
  Check(std::string(TokenKey(kRequired)) == "team_sso_required", "its words");
  Check(std::string(TokenKey(kOwnEnded)) == "team_sso_error_own_sign_in", "an own sign-in that ended");
  Check(!TokenKey("The server's words."), "the server's words are no token");
}

}  // namespace

int main() {
  TestButton();
  TestBrowser();
  TestTake();
  TestOwn();
  TestWords();
  std::cout << gCases - gFailures << " of " << gCases << " passed" << std::endl;
  return gFailures == 0 ? 0 : 1;
}
