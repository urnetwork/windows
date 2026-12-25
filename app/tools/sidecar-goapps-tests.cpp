// Executable spec for the rules of a person's Go apps (App/Sidecar/Areas/GoApps/
// GoAppRules.h).
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sidecar-goapps-tests.cpp -o /tmp/t && /tmp/t
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <memory>
#include <string>
#include <vector>

// windows.h's own names, so that one used for a variable fails here too
#define near
#define far
#define small char
#define interface struct

#include "Sidecar/Areas/GoApps/GoAppRules.h"

namespace {

using namespace urnw::sidecar::bot;

int gFailures = 0;
int gChecks = 0;

void Check(bool condition, const std::string& what) {
  ++gChecks;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << "\n";
  }
}

void PlaceCases() {
  Check(PlaceInFile("main.go", 14) == "main.go:14", "an error says its file and its line");
  Check(PlaceInFile("main.go", 0) == "main.go", "a file without a line is named alone");
  Check(PlaceInFile("", 14).empty(), "an error of no file has no place");
  Check(LineOf("14") == 14, "the editor opens at the line");
  Check(LineOf("") == 0 && LineOf("x") == 0 && LineOf("14x") == 0, "what is no number is no line");
  Check(LineOf("-3") == 0 && LineOf("0") == 0, "lines count from 1");
  Check(LineOf("99999999999999999999") == 0, "a number that is too large is no line");
}

void SourceCases() {
  Check(IsGoSource("home/notes-api/main.go") && IsGoSource("main.go"), "a file of Go leads to the build");
  Check(IsGoSource("home/notes-api/go.mod") && IsGoSource("C:\\notes\\go.mod"), "and so does go.mod, in any folder");
  Check(!IsGoSource("notes.md") && !IsGoSource("go.mod.bak") && !IsGoSource("main.go/notes"), "no other file does");
  Check(!IsGoSource(".go") && !IsGoSource("cargo") && !IsGoSource(""), "a name that only ends like it doesn't");
}

void AreaCases() {
  Check(AreaNameOf("dial", "dial", "other") == "dial", "an area that the sdk knows goes by its id");
  Check(AreaNameOf("other", "listen", "other") == "listen", "one that it doesn't goes by its own name");
  Check(AreaNameOf("", "", "other").empty(), "and none has no name");
}

struct Row {
  std::string stream_id;
  std::string text;
};
using Rows = std::vector<std::shared_ptr<const Row>>;
Rows RowsOf(std::vector<Row> rows) {
  Rows made;
  for (Row& row : rows) made.push_back(std::make_shared<const Row>(std::move(row)));
  return made;
}

void LogCases() {
  const Rows rows = RowsOf({{"app", "started"}, {"out", "one"}, {"out", ""}, {"out", "two"}, {"app", "stopped"}});
  using Blocks = std::vector<LogBlock>;
  Check(LogBlocksOf(rows, 9, "app") == Blocks{{true, "started"}, {false, "one\n\ntwo"}, {true, "stopped"}},
        "lines of a kind that follow are one text, an empty one too");
  Check(LogBlocksOf(rows, 2, "app") == Blocks{{false, "two"}, {true, "stopped"}}, "the last lines alone");
  Check(LogBlocksOf(rows, 0, "app").empty() && LogBlocksOf(Rows{}, 12, "app").empty(), "no lines are no text");
  // a newer core's stream is the Go app's, never the app's own
  Check(LogBlocksOf(RowsOf({{"trace", "x"}}), 1, "app") == Blocks{{false, "x"}}, "nothing a Go app prints looks like the app's words");
}

}  // namespace

int main() {
  PlaceCases();
  SourceCases();
  AreaCases();
  LogCases();
  std::cout << gChecks << " checks, " << gFailures << " failed\n";
  return gFailures == 0 ? 0 : 1;
}
