// What a run did so far, in plain numbers that its Harness counts, as keys of the words
// (DESIGN-UI.md "What a run did"): shown where a run reports no plan. They are no progress.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <vector>

namespace urnw::sidecar {

// One part of the line: "12 files read" is a count of 12 with its plural's key.
struct RunCount {
  const char* key;
  int64_t count;
  bool operator==(const RunCount&) const = default;
};

// The parts of the line in their order: files read, written and open now, tool calls,
// approvals waiting. A count of zero is left out, and so are files that nobody could count.
// The first count of files says that it counts files, and a later one leaves that out.
// `page`: the run's own page, which adds the approvals that were given and refused.
// `Counts` is the sdk's SidecarWorkCounts.
template <class Counts>
std::vector<RunCount> RunCountsOf(const Counts& counts, bool page = false) {
  std::vector<RunCount> parts;
  const auto add = [&parts](const char* key, int64_t count) {
    if (0 < count) parts.push_back({key, count});
  };
  if (counts.has_files) {
    add("run_counts_files_read", counts.files_read);
    add(parts.empty() ? "run_counts_files_written" : "run_counts_written", counts.files_written);
    add(parts.empty() ? "run_counts_files_open" : "run_counts_open", counts.files_open);
  }
  add("run_counts_tool_calls", counts.tool_calls);
  add("run_counts_approvals_waiting", counts.approvals_waiting);
  if (page) {
    add("run_counts_approvals_given", counts.approvals_given);
    add("run_counts_approvals_refused", counts.approvals_refused);
  }
  return parts;
}

}  // namespace urnw::sidecar
