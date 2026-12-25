// Executable spec for a value the app asks for once and a listener reports too
// (App/ReportedValue.h). The device here reports a change from inside the
// question and then answers what it was before, which is what a change on
// another thread comes to: the tray said connected or disconnected wrongly, and
// the location list marked the old location, until the next change. Run on any
// host with a C++20 compiler:
//
//   c++ -std=c++20 -I ../src/App reported-value-tests.cpp -o /tmp/rv && /tmp/rv
//
// SdkHost's use of it is pinned by tests/reported_value_test.go.
//
// SPDX-License-Identifier: MPL-2.0

#include <functional>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "ReportedValue.h"

using urnw::ReportedValue;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << "\n";
  }
}

// A device asked for its location: `onAsk` runs inside the question, before the
// answer, which is the location as the question found it.
class Device {
 public:
  explicit Device(std::optional<std::string> location) : location_(std::move(location)) {}

  void Listen(std::function<void(std::optional<std::string>)> listener) {
    listener_ = std::move(listener);
  }

  void Set(std::optional<std::string> location) {
    location_ = std::move(location);
    if (listener_) listener_(location_);
  }

  std::optional<std::string> Location() {
    std::optional<std::string> answer = location_;
    if (onAsk) onAsk();
    return answer;
  }

  std::function<void()> onAsk;

 private:
  std::optional<std::string> location_;
  std::function<void(std::optional<std::string>)> listener_;
};

}  // namespace

int main() {
  using Location = std::optional<std::string>;
  {
    // the location list's mark
    Device device{Location("old")};
    Location marked;
    ReportedValue<Location> selection([&](const Location& location) { marked = location; });
    device.Listen([&](Location location) { selection.Reported(std::move(location)); });
    device.onAsk = [&] { device.Set(Location("new")); };
    selection.Answered(device.Location());
    Check(marked == Location("new"), "a location chosen while the question was answered stays marked");
  }
  {
    // the tray: connected while the question was answered, and disconnected
    for (const bool connects : {true, false}) {
      Device device{connects ? Location() : Location("a place")};
      std::vector<bool> told;
      ReportedValue<bool> connected([&](const bool& value) { told.push_back(value); });
      device.Listen([&](Location location) { connected.Reported(location.has_value()); });
      device.onAsk = [&] { device.Set(connects ? Location("a place") : Location()); };
      connected.Answered(device.Location().has_value());
      Check(!told.empty() && told.back() == connects,
            connects ? "a connect while the question was answered stays connected"
                     : "a disconnect while the question was answered stays disconnected");
      Check(told.size() == 2, "the end of the bootstrap is told, with the newest state");
    }
  }
  {
    Device device{Location("here")};
    Location marked;
    ReportedValue<Location> selection([&](const Location& location) { marked = location; });
    device.Listen([&](Location location) { selection.Reported(std::move(location)); });
    selection.Answered(device.Location());
    Check(marked == Location("here"), "with no report the answer is told");
    device.Set(Location());
    Check(marked == Location(), "a report after the answer is told, also of no location");
  }
  {
    Location marked;
    ReportedValue<Location> selection([&](const Location& location) { marked = location; });
    selection.Reported(Location());
    selection.Answered(Location("old"));
    Check(marked == Location(), "a report of no location wins over the answer too");
  }
  std::cout << (gCases - gFailures) << "/" << gCases << " reported value checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
