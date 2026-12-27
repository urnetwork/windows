// Executable spec for the words of mail that leaves the network
// (App/Sidecar/Areas/Burner/OutgoingRules.h): an answer that a category can't give, and
// forwarding.
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sidecar-outgoing-tests.cpp -o /tmp/t
//   /tmp/t
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>
#include <string_view>

// windows.h's own names, so that one used for a variable fails here too
#define near
#define far
#define small char
#define interface struct

#include "Sidecar/Areas/Burner/OutgoingRules.h"

namespace {

using namespace urnw::sidecar::burner;

int gFailures = 0;
int gChecks = 0;

#define CHECK(condition) Check((condition), #condition, __LINE__)

void Check(bool condition, const char* what, int line) {
  ++gChecks;
  if (condition) return;
  ++gFailures;
  std::cout << "  FAIL line " << line << ": " << what << "\n";
}

bool Is(const char* key, std::string_view expected) { return key && key == expected; }

// The message page and the form have the same two sentences, and say them for nothing else:
// a message that can be answered has none.
void TestReplies() {
  CHECK(Is(ReplyCategoryKey("category_paused"), "burner_reply_category_paused"));
  CHECK(Is(ReplyCategoryKey("category_ended"), "burner_reply_category_ended"));
  for (const char* other : {"", "no_address", "form", "gone", "reading", "sent", "category", "new_state"}) {
    CHECK(!ReplyCategoryKey(other));
  }
}

// A state that the app does not know never reads as off.
void TestForwardingStands() {
  CHECK(Is(ForwardingKey("off"), "off"));
  CHECK(Is(ForwardingKey("on"), "on"));
  CHECK(Is(ForwardingKey("paused"), "burner_paused"));
  CHECK(!ForwardingKey(""));
  CHECK(!ForwardingKey("new_state"));
  CHECK(Is(ForwardingPausedKey("stopped"), "burner_forwarding_paused_stopped"));
  CHECK(Is(ForwardingPausedKey("refused"), "burner_forwarding_paused_refused"));
}

void TestForwardingRefused() {
  CHECK(Is(ForwardingRefusalKey("MAIL_FORWARD_ADDRESS"), "burner_forwarding_error_address"));
  CHECK(Is(ForwardingRefusalKey("MAIL_FORWARD_CODE"), "burner_forwarding_error_code"));
  CHECK(Is(ForwardingRefusalKey("MAIL_FORWARD_NO_CODE"), "burner_forwarding_error_no_code"));
  CHECK(Is(ForwardingRefusalKey("MAIL_FORWARD_SOURCE"), "burner_forwarding_error_source"));
  CHECK(Is(ForwardingRefusalKey("MAIL_FORWARD_NOT_SENT"), "burner_forwarding_error_not_sent"));
  // as on every other mail page
  for (const char* other : {"MAIL_REFUSED", "MAIL_UNAVAILABLE", "new_id", ""}) {
    CHECK(Is(ForwardingRefusalKey(other), ChangeRefusalKey(other)));
  }
}

void TestForwardingCode() {
  CHECK(IsAboutCode("confirm"));
  CHECK(IsAboutCode("drop_code"));
  for (const char* other : {"", "send_code", "save", "turn_off"}) CHECK(!IsAboutCode(other));
  CHECK(kCodeTryCount == 5);
}

}  // namespace

int main() {
  TestReplies();
  TestForwardingStands();
  TestForwardingRefused();
  TestForwardingCode();
  std::cout << gChecks << " checks, " << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
