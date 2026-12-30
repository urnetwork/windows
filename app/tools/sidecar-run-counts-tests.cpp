// SPDX-License-Identifier: MPL-2.0
//
// The rules of Core/RunCountWords.h on any host:
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sidecar-run-counts-tests.cpp -o /tmp/t && /tmp/t

#include <cstdint>
#include <iostream>
#include <string>

#include "Sidecar/Core/RunCountWords.h"

namespace {

int failures = 0;

// the sdk's struct of that name, by its fields
struct Counts {
  bool has_files = false;
  int64_t files_read = 0;
  int64_t files_written = 0;
  int64_t files_open = 0;
  int64_t tool_calls = 0;
  int64_t approvals_waiting = 0;
  int64_t approvals_given = 0;
  int64_t approvals_refused = 0;
};

void Check(const char* name, const Counts& counts, bool page, const std::string& want) {
  std::string got;
  for (const urnw::sidecar::RunCount& part : urnw::sidecar::RunCountsOf(counts, page)) {
    got += (got.empty() ? "" : " ") + std::string(part.key).substr(sizeof("run_counts_") - 1) + "=" + std::to_string(part.count);
  }
  if (got == want) return;
  ++failures;
  std::cerr << name << ": got \"" << got << "\", want \"" << want << "\"\n";
}

}  // namespace

int main() {
  const Counts all{true, 12, 3, 1, 41, 1, 2, 4};
  Check("the first count of files says so", all, false, "files_read=12 written=3 open=1 tool_calls=41 approvals_waiting=1");
  Check("the run's own page", all, true,
        "files_read=12 written=3 open=1 tool_calls=41 approvals_waiting=1 approvals_given=2 approvals_refused=4");
  Check("nothing read", {true, 0, 3, 1, 0, 0, 0, 0}, false, "files_written=3 open=1");
  Check("only an open file", {true, 0, 0, 2, 0, 0, 0, 0}, false, "files_open=2");
  Check("files that nobody could count", {false, 12, 3, 1, 41, 0, 0, 0}, false, "tool_calls=41");
  Check("only one count", {true, 0, 0, 0, 1, 0, 0, 0}, false, "tool_calls=1");
  Check("nothing yet", {true, 0, 0, 0, 0, 0, 0, 0}, true, "");
  Check("answers in a list", {true, 0, 0, 0, 0, 0, 2, 1}, false, "");
  if (failures == 0) std::cout << "ok\n";
  return failures == 0 ? 0 : 1;
}
