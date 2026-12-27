// Executable spec for what "Erase from the record" says for the sdk's ids
// (App/Sidecar/Core/RecordEraseWords.h).
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sidecar-record-erase-tests.cpp -o /tmp/t
//   /tmp/t
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>
#include <string_view>

// windows.h's own names, so that one used for a variable fails here too
#define near
#define far
#include "Sidecar/Core/RecordEraseWords.h"

namespace {

using namespace urnw::sidecar;

int gFailures = 0;
int gChecks = 0;

#define CHECK(condition) Check((condition), #condition, __LINE__)

void Check(bool condition, const char* what, int line) {
  ++gChecks;
  if (condition) return;
  ++gFailures;
  std::cout << "  FAIL line " << line << ": " << what << "\n";
}

bool Is(const EraseLineWords& words, const std::string& key, bool counts) {
  return words.key && words.key == key && words.counts == counts;
}

void TestGoes() {
  for (const char* id : {"messages", "files", "tools", "models", "other"}) {
    CHECK(Is(EraseGoesWords(id), std::string("record_erase_goes_") + id, true));
  }
  // what goes is never left unsaid, also of a kind that a later sdk adds
  CHECK(Is(EraseGoesWords("pictures"), "record_erase_goes_other", true));
}

void TestStays() {
  for (const char* id : {"runs", "helpers", "shared", "calls", "search"}) {
    CHECK(Is(EraseStaysWords(id), std::string("record_erase_stays_") + id, true));
  }
  for (const char* id : {"rest", "open", "unsent", "team", "author", "memory", "words", "copies", "facts"}) {
    CHECK(Is(EraseStaysWords(id), std::string("record_erase_stays_") + id, false));
  }
  CHECK(!EraseStaysWords("moon").key);
  CHECK(!EraseStaysWords("").key);
}

void TestErrors() {
  for (const char* id : {"offline", "not_admin", "not_confirmed", "missing", "gone", "forever", "too_large",
                         "index_unavailable", "failed"}) {
    CHECK(EraseErrorKey(id) == std::string("record_erase_error_") + id);
  }
  CHECK(EraseErrorKey("something_new") == std::string("record_erase_error_failed"));
}

}  // namespace

int main() {
  TestGoes();
  TestStays();
  TestErrors();
  std::cout << (gChecks - gFailures) << " of " << gChecks << " passed\n";
  return gFailures == 0 ? 0 : 1;
}
