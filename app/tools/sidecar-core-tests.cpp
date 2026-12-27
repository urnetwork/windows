// Executable spec for the platform-neutral half of the sidecar's screens
// (App/Sidecar/Core): the words for each state, the one connection to the
// sidecar, the threads and strands the sdk's calls run on, the holder of an sdk
// view controller, the arithmetic of a windowed list and the five-section
// navigation. The WinUI half cannot be built off Windows; this is every decision
// it makes before it touches a XAML object, run on the headers the app compiles.
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sidecar-core-tests.cpp -o /tmp/t && /tmp/t
//
// Nothing here sleeps: the UI thread is a queue the spec turns by hand, and a
// thread is waited for at a latch.
//
// SPDX-License-Identifier: MPL-2.0

#include <atomic>
#include <deque>
#include <functional>
#include <cmath>
#include <iostream>
#include <latch>
#include <map>
#include <memory>
#include <optional>
#include <regex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// windows.h's own names, so that one used for a variable fails here too
#define near
#define far
#define small char
#define interface struct

#include "Sidecar/Core/AccountSignIn.h"
#include "Sidecar/Core/CodeLines.h"
#include "Sidecar/Core/Connection.h"
#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Core/EndSeen.h"
#include "Sidecar/Core/Gate.h"
#include "Sidecar/Core/InSight.h"
#include "Sidecar/Core/KeyedViews.h"
#include "Sidecar/Core/LeftToRight.h"
#include "Sidecar/Core/ListWindow.h"
#include "Sidecar/Core/MarkedText.h"
#include "Sidecar/Core/ComputeBarLook.h"
#include "Sidecar/Core/Navigator.h"
#include "Sidecar/Core/OneMore.h"
#include "Sidecar/Core/PageOpening.h"
#include "Sidecar/Core/PaygoLook.h"
#include "Sidecar/Core/Posting.h"
#include "Sidecar/Core/ReadState.h"
#include "Sidecar/Core/RefundLook.h"
#include "Sidecar/Core/SectionDrawing.h"
#include "Sidecar/Core/SectionMotion.h"
#include "Sidecar/Core/StateWords.h"
#include "Sidecar/Core/StoredSize.h"
#include "Sidecar/Core/Strand.h"
#include "Sidecar/Core/TypedText.h"

namespace {

using namespace urnw::sidecar;

int gFailures = 0;
int gChecks = 0;

void Check(bool condition, const std::string& what) {
  ++gChecks;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << "\n";
  }
}

// A thread the spec turns by hand.
struct Turned {
  std::shared_ptr<std::deque<Task>> tasks = std::make_shared<std::deque<Task>>();
  std::shared_ptr<bool> taking = std::make_shared<bool>(true);

  Turned() = default;
  Turned(const Turned&) = delete;
  Turned& operator=(const Turned&) = delete;
  // A task may hold this queue: what was never turned goes, as Workers::Stop has it.
  ~Turned() {
    *taking = false;
    std::deque<Task> dropped;
    dropped.swap(*tasks);
  }

  Post Poster() const {
    return [tasks = tasks, taking = taking](Task task) {
      if (!*taking) return false;
      tasks->push_back(std::move(task));
      return true;
    };
  }
  bool Once() {
    if (tasks->empty()) return false;
    Task task = std::move(tasks->front());
    tasks->pop_front();
    task();
    return true;
  }
  int Turn() {
    int count = 0;
    while (Once()) ++count;
    return count;
  }
};

// ---- the words -----------------------------------------------------------------

void StateWordsCases() {
  // the Linux app's and Android's table, case for case
  const std::vector<std::pair<std::pair<std::string, std::string>, std::string>> expected = {
      {{"off", ""}, "sidecar_state_off"},
      {{"not_signed_in", ""}, "sidecar_state_not_signed_in"},
      {{"paused", ""}, "sidecar_state_paused"},
      {{"starting", ""}, "sidecar_state_starting"},
      {{"locked", ""}, "sidecar_state_locked"},
      {{"setting_up", ""}, "sidecar_state_setting_up"},
      {{"unenrolled", ""}, "sidecar_state_unenrolled"},
      {{"unenrolled", "expired"}, "sidecar_state_signing_in_again"},
      {{"unenrolled", "refused"}, "sidecar_state_signing_in_again"},
      {{"unenrolled", "parent_lost"}, "sidecar_state_signing_in_again"},
      {{"unenrolled", "session_ended"}, "sidecar_state_session_ended"},
      {{"unenrolled", "keystore_lost"}, "sidecar_state_keystore_lost"},
      {{"unenrolled", "a_newer_reason"}, "sidecar_state_unenrolled"},
      {{"offline", ""}, "sidecar_state_offline"},
      {{"offline", "subprotocol_store_failed"}, "sidecar_state_store_failed"},
      {{"online", ""}, "sidecar_state_online"},
      {{"revoked", ""}, "sidecar_state_revoked"},
      {{"set_up", ""}, "set_up_title"},
      {{"set_up", "asked"}, "sidecar_state_setting_up"},
      {{"waiting", ""}, "waiting_for_approval"},
      {{"waiting", "device"}, "waiting_line_device"},
      {{"waiting", "admin"}, "waiting_line_admin"},
      {{"waiting", "code"}, "waiting_code_now"},
      {{"waiting", "nobody"}, "waiting_nobody"},
      {{"waiting", "removed"}, "waiting_code_removed"},
      {{"waiting", "restore"}, "storage_restore_under_way"},
      {{"waiting", "restore_words"}, "storage_restore_needs_you"},
      {{"waiting", "a_newer_reason"}, "waiting_for_approval"},
      {{"unavailable", "not_preview"}, "sidecar_state_not_preview"},
      {{"unavailable", "enroll_refused"}, "sidecar_state_enroll_refused"},
      {{"unavailable", "keystore_failed"}, "sidecar_state_keystore_failed"},
      {{"unavailable", "open_failed"}, "sidecar_state_open_failed"},
      {{"unavailable", "no_answer"}, "sidecar_state_no_answer"},
      {{"unavailable", "person_unknown"}, "sidecar_state_not_signed_in"},
      {{"unavailable", "a_newer_code"}, "sidecar_state_unavailable"},
      {{"a_newer_state", ""}, "sidecar_state_unavailable"},
      {{"", ""}, "sidecar_state_unavailable"},
  };
  for (const auto& [state, key] : expected) {
    Check(StateWordsKey(state.first, state.second) == key,
          "words: " + state.first + "/" + state.second);
    if (state.first != "online") {
      Check(StateWordsKey(state.first, state.second) != std::string("sidecar_state_online"),
            "words: nothing but online reads as working: " + state.first);
    }
  }
}

// A computer with a sidecar that isn't in the person's network yet.
void NetworkStateCases() {
  using State = std::pair<std::string, std::string>;
  Check(NetworkState("absent", false, "") == State("set_up", ""), "network: nobody has started it");
  Check(NetworkState("absent", true, "device") == State("set_up", ""), "network: the start comes before the wait");
  for (const char* start : {"absent", "asked", "return", "started", ""}) {
    for (const char* restore : {"restore", "restore_words"}) {
      Check(NetworkState(start, true, restore) == State("waiting", restore), "network: a restore comes before the start");
      Check(NetworkState(start, false, restore).first != "waiting", "network: no restore without the wait");
    }
  }
  Check(NetworkState("asked", false, "") == State("set_up", "asked") &&
            NetworkState("return", false, "") == State("set_up", "asked"),
        "network: this computer starts it, until it is back in its place");
  Check(NetworkState("started", true, "admin") == State("waiting", "admin") &&
            NetworkState("", true, "") == State("waiting", ""),
        "network: who lets this computer in, or that it isn't known");
  Check(NetworkState("started", false, "") == State() && NetworkState("", false, "") == State() &&
            NetworkState("a_newer_state", false, "") == State(),
        "network: in it, or nothing read yet, covers no page");
}

// Why there is no ur here, the actions this app offers as a button and those it only
// says, and why one failed.
void DaemonWordsCases() {
  const std::vector<std::pair<std::string, std::string>> reasons = {
      {"signed_out", "sidecar_state_not_signed_in"}, {"no_device", "sidecar_state_setting_up"},
      {"unsupported", "ur_unsupported"},             {"not_installed", "sidecar_state_unavailable"},
      {"no_daemon", "sidecar_state_unavailable"},    {"start_failed", "sidecar_state_open_failed"},
      {"refused", "ur_refused"},                     {"no_sidecar", "ur_not_ready"},
      {"locked", "ur_unlock_line"},                  {"keystore_lost", "sidecar_state_keystore_lost"},
      {"not_paired", "ur_not_set_up"},               {"other_sign_in", "ur_other_sign_in"},
      {"revoked", "sidecar_state_revoked"},          {"failed", "ur_no_answer"},
      {"a_newer_reason", "sidecar_state_unavailable"}, {"", "sidecar_state_unavailable"},
  };
  for (const auto& [reason, key] : reasons) {
    Check(DaemonWordsKey(reason, "", "", false) == key, "words: no sidecar here, " + reason);
  }
  // this process runs the daemon: no line speaks of an ur
  const std::map<std::string, std::string> inApp = {
      {"refused", "sidecar_state_unavailable"},
      {"no_sidecar", "sidecar_state_open_failed"},
      {"other_sign_in", "sidecar_state_other_sign_in"},
      {"failed", "sidecar_state_unavailable"},
  };
  for (const auto& [reason, key] : reasons) {
    const auto own = inApp.find(reason);
    Check(DaemonWordsKey(reason, "", "", true) == (own == inApp.end() ? key : own->second),
          "words: no sidecar in this app, " + reason);
  }
  for (const auto& [id, key] : std::initializer_list<std::pair<const char*, const char*>>{
           {"vault_not_ready", "storage_being_set_up"},
           {"vault_other_device", "storage_finish_first_device"},
           {"vault_key_waiting", "storage_key_other_device"},
           {"vault_key_no_device", "storage_key_no_device"},
           {"storage_switching", "storage_moving"},
           {"storage_switching_waits", "storage_moving_waits_unnamed"},
           {"", ""},
           {"timeout", ""}}) {
    Check(StorageWordsKey(id, false) == std::string(key), std::string("words: storage, ") + id);
  }
  Check(StorageWordsKey("storage_switching_waits", true) == std::string("storage_moving_waits") &&
            StorageWordsKey("storage_switching", true) == std::string("storage_moving"),
        "words: storage that waits for a device names it, and no other does");
  Check(DaemonWordsKey("other_version", "update_ur", "", false) == std::string("ur_older_than_app") &&
            DaemonWordsKey("other_version", "update_app", "", false) == std::string("ur_newer_than_app"),
        "words: which of the two is older");
  Check(DaemonWordsKey("no_daemon", "retry", "start", false) == std::string("sidecar_state_starting") &&
            DaemonWordsKey("not_paired", "pair", "pair", true) == std::string("sidecar_state_setting_up") &&
            DaemonWordsKey("no_daemon", "retry", "other", true) == std::string("ur_busy_other") &&
            DaemonWordsKey("locked", "unlock", "unlock", true) == std::string("ur_unlock_line") &&
            DaemonWordsKey("locked", "unlock", "unlock_dialog", true) == std::string("ur_unlock_dialog"),
        "words: what is under way stands for the reason");

  Check(DaemonActionKey("retry") == std::string("retry") && DaemonActionKey("pair") == std::string("ur_set_up_computer") &&
            DaemonActionKey("update_ur") == std::string("retry") &&
            DaemonActionKey("update_app") == std::string("dev_check_updates") &&
            DaemonActionKey("unlock") == std::string("ur_unlock"),
        "words: the daemon's actions");
  for (const char* elsewhere : {"", "sign_in", "install", "restart", "a_newer_action"}) {
    Check(!DaemonActionKey(elsewhere), std::string("words: no button for ") + elsewhere);
  }
  const std::vector<std::pair<std::string, std::string>> errors = {
      {"pair_refused", "sidecar_state_enroll_refused"}, {"failed", "sidecar_state_enroll_refused"},
      {"pair_limit", "ur_set_up_limit"},                {"pair_unready", "ur_set_up_unready"},
      {"daemon_lost", "ur_ended"},                      {"a_newer_error", "sidecar_state_unavailable"},
      {"team_unpaid", "sidecar_state_team_unpaid"},     {"wrong_pass", "ur_unlock_wrong_pass"},
      {"too_many_tries", "compute_redeem_rate_limited"}, {"still_locked", "ur_unlock_still_locked"},
      {"unlock_refused", "ur_unlock_refused"},
  };
  Check(!DaemonActionErrorKey("", false) && !DaemonActionErrorKey("", true), "words: no failure, no line");
  for (const auto& [error, key] : errors) {
    Check(DaemonActionErrorKey(error, false) == key, "words: why an action failed, " + error);
  }
  Check(DaemonActionErrorKey("pair_unready", true) == std::string("sidecar_state_starting") &&
            DaemonActionErrorKey("daemon_lost", true) == std::string("sidecar_state_unavailable") &&
            DaemonActionErrorKey("pair_limit", true) == std::string("ur_set_up_limit"),
        "words: and of this app's own daemon without an ur");
}

// ---- the connection -----------------------------------------------------------

struct FakeSidecar {
  std::vector<std::string>* calls = nullptr;
  int number = 0;
};

// The common fields and one of the daemon's own, as DesktopDaemon::View.
struct FakeDaemonView : DaemonView<FakeSidecar> {
  uint64_t openedFor = 0;
};

// The sdk's SidecarDaemon as a script: what it says, and what it was asked.
struct FakeDaemonState {
  FakeDaemonView view;
  std::function<void()> listener;
  std::vector<std::string> calls;
  // of several, where their order matters
  std::vector<std::string>* log = nullptr;

  void Say(const std::string& state, int sidecarNumber = 0, const std::string& reasonId = "") {
    ++view.version;
    view.state = state;
    view.reasonId = reasonId;
    if (sidecarNumber == 0) {
      view.sidecar = nullptr;
    } else if (!view.sidecar || view.sidecar->number != sidecarNumber) {
      view.sidecar = std::make_shared<const FakeSidecar>(FakeSidecar{&calls, sidecarNumber});
    }
    if (listener) listener();
  }
};

struct FakeDaemon {
  std::shared_ptr<FakeDaemonState> state;

  explicit operator bool() const { return state != nullptr; }
  std::shared_ptr<int> addListener(std::function<void()> listener) const {
    state->listener = std::move(listener);
    return std::make_shared<int>(0);
  }
  FakeDaemonView getSnapshot() const { return state->view; }
  void start() const {}
  void stop() const {}
  void close() const {
    state->calls.push_back("close");
    if (state->log) state->log->push_back("daemon close");
  }
  void retry() const { state->calls.push_back("retry"); }
};

struct Attaching {
  Turned worker;
  Turned ui;
  std::vector<std::pair<uint64_t, std::shared_ptr<FakeDaemonState>>> opens;
  // the sign-in passed before its open ran
  bool passed = false;
  int changeCount = 0;
  std::unique_ptr<Connection<FakeDaemon, FakeSidecar>> connection =
      std::make_unique<Connection<FakeDaemon, FakeSidecar>>(
          Loops{worker.Poster(), ui.Poster(), {}},
          Connection<FakeDaemon, FakeSidecar>::Callbacks{
              .open =
                  [this](uint64_t signIn) {
                    if (passed) return FakeDaemon{};
                    auto state = std::make_shared<FakeDaemonState>();
                    state->view.openedFor = signIn;
                    state->Say("starting");
                    opens.push_back({signIn, state});
                    return FakeDaemon{state};
                  },
              .tellForeground =
                  [](const FakeSidecar& sidecar, bool foreground) {
                    sidecar.calls->push_back(foreground ? "front" : "away");
                  },
              .attached = [](const FakeSidecar& sidecar) { sidecar.calls->push_back("bind"); },
              .onChanged = [this] { ++changeCount; }});

  void Turn() {
    while (worker.Turn() + ui.Turn() != 0) {
    }
  }
  FakeDaemonState& Last() { return *opens.back().second; }
};

void ConnectionCases() {
  using Calls = std::vector<std::string>;
  {
    Attaching a;
    a.Turn();
    Check(a.opens.empty(), "connection: nothing opens signed out");
    a.connection->SetSignIn(1);
    a.connection->SetSignIn(1);
    a.Turn();
    Check(a.opens.size() == 1 && a.opens[0].first == 1, "connection: a sign-in opens one");
    Check(a.connection->view().state == "starting" && !a.connection->sidecar(), "connection: starting");
    const uint64_t before = a.connection->generation();
    a.Last().Say("ready", 1);
    a.Turn();
    Check(a.connection->sidecar() && a.connection->generation() != before,
          "connection: attached, and a new generation");
    Check(a.Last().calls == Calls({"bind", "away"}), "connection: the sidecar gets the device and the window's place");
    const uint64_t attached = a.connection->generation();
    a.Last().Say("reconnecting", 1);
    a.Turn();
    Check(a.connection->sidecar() && a.connection->generation() == attached,
          "connection: a daemon that restarts leaves the open screens open");
    a.Last().Say("ready", 2);
    a.Turn();
    Check(a.connection->generation() != attached, "connection: another sidecar is another generation");
    a.Last().calls.clear();
    a.connection->SetForeground(true);
    a.connection->SetForeground(true);
    a.connection->SetForeground(false);
    a.Turn();
    Check(a.Last().calls == Calls({"front", "away"}), "connection: the window's place, once a change");
  }
  {
    // none there, and why
    Attaching a;
    a.connection->SetSignIn(1);
    a.Turn();
    a.Last().Say("unavailable", 0, "not_paired");
    a.Turn();
    Check(a.connection->view().reasonId == "not_paired" && !a.connection->sidecar(), "connection: none, and why");
    Check(a.connection->view().openedFor == 1, "connection: the daemon's own fields come with its view, also with no sidecar");
    a.connection->SetForeground(true);
    a.connection->Retry();
    a.Turn();
    Check(a.Last().calls == Calls({"retry", "retry"}), "connection: the window's return looks, and so does Retry");
  }
  {
    // another sign-in: nothing of the first is shown, and the first closes first
    Attaching a;
    a.connection->SetSignIn(1);
    a.Turn();
    a.Last().Say("ready", 1);
    a.Turn();
    const auto first = a.opens[0].second;
    const uint64_t generation = a.connection->generation();
    first->Say("ready", 3);
    a.connection->SetSignIn(2);
    Check(!a.connection->sidecar() && a.connection->generation() != generation,
          "connection: the first person's sidecar is gone at once");
    Check(a.connection->view().state == "starting" && a.connection->view().openedFor == 0,
          "connection: the next starts afresh, with nothing of the first's daemon");
    a.Turn();
    Check(first->calls.back() == "close" && a.opens.size() == 2 && a.opens[1].first == 2,
          "connection: closed, then opened for the next");
    Check(!a.connection->sidecar(), "connection: what the first said last is not drawn");
    a.Last().Say("ready", 1);
    a.Turn();
    a.connection->SetSignIn(std::nullopt);
    Check(!a.connection->sidecar(), "connection: signed out");
    a.Turn();
    Check(a.Last().calls.back() == "close", "connection: and closed");
  }
  {
    // the sign-in passed before the open ran
    Attaching a;
    a.passed = true;
    a.connection->SetSignIn(1);
    a.Turn();
    Check(a.connection->view().state == "unavailable" && a.connection->view().reasonId.empty(),
          "connection: nothing to hold is unavailable");
  }
  {
    // the app goes with one open
    Attaching a;
    a.connection->SetSignIn(1);
    a.Turn();
    a.Last().Say("ready", 1);
    const auto last = a.opens[0].second;
    a.connection.reset();
    a.Turn();
    Check(last->calls.back() == "close", "connection: a daemon never outlives the app unclosed");
  }
}

// ---- the gate -------------------------------------------------------------------

struct FakeShellSnapshot {
  int64_t version = 0;
  bool open = false;
  int badgeCount = 0;
};

// The sdk's SidecarShellViewController as a script.
struct FakeShellState {
  FakeShellSnapshot snapshot{1, false, 0};
  std::function<void()> listener;
  // what both the controller and its daemon were asked, in order
  std::vector<std::string>* calls = nullptr;

  void Say(bool open, int badgeCount = 0) {
    snapshot = {snapshot.version + 1, open, badgeCount};
    if (listener) listener();
  }
};

struct FakeShell {
  std::shared_ptr<FakeShellState> state;

  explicit operator bool() const { return state != nullptr; }
  std::shared_ptr<int> addListener(std::function<void()> listener) const {
    state->listener = std::move(listener);
    return std::make_shared<int>(0);
  }
  FakeShellSnapshot getSnapshotSince(int64_t) const { return state->snapshot; }
  void start() const { state->calls->push_back("shell start"); }
  void stop() const {}
  void close() const { state->calls->push_back("shell close"); }
  void refreshAvailability() const { state->calls->push_back("shell refresh"); }
  void attachSidecar(const FakeSidecar& sidecar) const {
    state->calls->push_back("shell attach " + std::to_string(sidecar.number));
  }
};

struct Gated {
  using Shown = Gate<FakeShell, FakeShellSnapshot, FakeDaemon, FakeSidecar>;

  Turned worker;
  Turned ui;
  std::vector<std::string> calls;
  std::vector<std::shared_ptr<FakeShellState>> shells;
  std::vector<std::shared_ptr<FakeDaemonState>> daemons;
  int changeCount = 0;
  // what the compute balance's bar is told at each change (SidecarHost::OnChanged)
  std::vector<bool> opens;
  // a controller beside the gate's, which holds the sidecar too
  std::function<void(const std::shared_ptr<const FakeSidecar>&)> onSidecar;
  std::unique_ptr<Shown> gate = std::make_unique<Shown>(
      Loops{worker.Poster(), ui.Poster(), {}},
      Shown::Callbacks{
          .openShell =
              [this](uint64_t signIn) {
                calls.push_back("shell open " + std::to_string(signIn));
                auto state = std::make_shared<FakeShellState>();
                state->calls = &calls;
                shells.push_back(state);
                return FakeShell{state};
              },
          .connection = {.open =
                             [this](uint64_t signIn) {
                               calls.push_back("daemon open " + std::to_string(signIn));
                               auto state = std::make_shared<FakeDaemonState>();
                               state->log = &calls;
                               state->Say("starting");
                               daemons.push_back(state);
                               return FakeDaemon{state};
                             },
                         .tellForeground = {},
                         .attached = {},
                         .onChanged = {}},
          .onChanged =
              [this] {
                ++changeCount;
                if (opens.empty() || opens.back() != gate->isOpen()) opens.push_back(gate->isOpen());
              },
          .onSidecar =
              [this](const std::shared_ptr<const FakeSidecar>& sidecar) {
                if (onSidecar) onSidecar(sidecar);
              }});

  void Turn() {
    while (worker.Turn() + ui.Turn() != 0) {
    }
  }
  std::vector<std::string> Calls() { return std::exchange(calls, {}); }
};

void GateCases() {
  using Calls = std::vector<std::string>;
  {
    // as the app ships: closed, and nothing of a sidecar is looked for
    Gated g;
    g.Turn();
    Check(!g.gate->isOpen() && g.Calls().empty(), "gate: signed out, nothing opens");
    g.gate->SetSignIn(1);
    g.Turn();
    Check(g.Calls() == Calls({"shell open 1", "shell start"}), "gate: a sign-in asks whether it is open");
    g.gate->SetForeground(true);
    g.gate->SetForeground(false);
    g.gate->SetForeground(true);
    g.Turn();
    Check(g.Calls() == Calls({"shell refresh", "shell refresh"}), "gate: and so does each return to the window");
    g.shells[0]->Say(false);
    g.Turn();
    Check(!g.gate->isOpen() && g.daemons.empty() && g.Calls().empty(), "gate: closed, no daemon is looked for");
  }
  {
    Gated g;
    g.gate->SetSignIn(1);
    g.Turn();
    g.Calls();
    g.shells[0]->Say(true, 3);
    g.Turn();
    Check(g.gate->isOpen() && g.gate->shell().badgeCount == 3, "gate: open, with what the shell says");
    Check(g.Calls() == Calls({"daemon open 1"}), "gate: open, the daemon is looked for");
    g.daemons[0]->Say("ready", 7);
    g.Turn();
    Check(g.gate->connection().sidecar() && g.Calls() == Calls({"shell attach 7"}),
          "gate: the shell counts from the sidecar");
    g.shells[0]->Say(true, 4);
    g.daemons[0]->Say("reconnecting", 7);
    g.Turn();
    Check(g.Calls().empty() && g.gate->shell().badgeCount == 4, "gate: the same sidecar is attached once");
    g.daemons[0]->Say("ready", 8);
    g.Turn();
    Check(g.Calls() == Calls({"shell attach 8"}), "gate: another takes its place");
    // the network's answer turned to no
    g.shells[0]->Say(false);
    g.Turn();
    Check(!g.gate->isOpen() && !g.gate->connection().sidecar() &&
              g.Calls() == Calls({"shell attach 0", "daemon close"}),
          "gate: closed again, and the shell lets go of the sidecar before it is closed");
  }
  {
    // the compute balance shows only while it is open: nothing says so before the network
    // does, and each change after that is heard of, also of another sign-in
    using Opens = std::vector<bool>;
    Gated g;
    g.gate->SetSignIn(1);
    g.Turn();
    g.shells[0]->Say(false);
    // who may ask, waits or is paused: more is said, and it stays closed
    g.shells[0]->Say(false, 1);
    g.Turn();
    Check(std::find(g.opens.begin(), g.opens.end(), true) == g.opens.end(), "gate: a preview turns nothing on");
    g.opens.clear();
    g.shells[0]->Say(true);
    g.Turn();
    g.shells[0]->Say(true, 2);
    g.Turn();
    Check(g.opens == Opens({true}), "gate: open is said once it is");
    g.shells[0]->Say(false);
    g.Turn();
    Check(g.opens == Opens({true, false}), "gate: and closed as soon as it is no more");
    g.shells[0]->Say(true);
    g.Turn();
    g.gate->SetSignIn(2);
    Check(g.opens == Opens({true, false, true, false}), "gate: another sign-in is closed before it says a word");
    g.Turn();
    g.shells[1]->Say(true);
    g.Turn();
    g.gate->SetSignIn(std::nullopt);
    g.Turn();
    Check(g.opens == Opens({true, false, true, false, true, false}), "gate: and so is nobody");
  }
  {
    // the compute balance's bar holds the sidecar beside the shell
    Gated g;
    const Post beside = g.worker.Poster();
    g.onSidecar = [&](const std::shared_ptr<const FakeSidecar>& sidecar) {
      beside([&calls = g.calls, number = sidecar ? sidecar->number : 0] {
        calls.push_back("bar attach " + std::to_string(number));
      });
    };
    g.gate->SetSignIn(1);
    g.Turn();
    g.shells[0]->Say(true);
    g.Turn();
    g.Calls();
    g.daemons[0]->Say("ready", 7);
    g.Turn();
    Check(g.Calls() == Calls({"shell attach 7", "bar attach 7"}), "gate: what is beside it hears of the sidecar too");
    g.gate->SetSignIn(std::nullopt);
    g.Turn();
    Check(g.Calls() == Calls({"shell attach 0", "bar attach 0", "daemon close", "shell close"}),
          "gate: and lets go of it before it is closed");
  }
  {
    // another person: closed at once, whatever the last one had
    Gated g;
    g.gate->SetSignIn(1);
    g.Turn();
    g.shells[0]->Say(true);
    g.Turn();
    g.daemons[0]->Say("ready", 1);
    g.Turn();
    g.Calls();
    g.shells[0]->Say(true, 9);
    const int changeCount = g.changeCount;
    g.gate->SetSignIn(2);
    Check(!g.gate->isOpen() && changeCount < g.changeCount, "gate: another sign-in starts closed, at once");
    g.Turn();
    Check(!g.gate->isOpen() && g.gate->shell().badgeCount == 0, "gate: and the last one's answer is not drawn");
    Check(g.Calls() == Calls({"shell attach 0", "daemon close", "shell close", "shell open 2", "shell start"}),
          "gate: the last one's is closed before the next opens");
    g.gate->SetSignIn(std::nullopt);
    g.Turn();
    Check(g.Calls() == Calls({"shell close"}) && !g.gate->isOpen(), "gate: signed out");
  }
  {
    // the app goes while it is open
    Gated g;
    g.gate->SetSignIn(1);
    g.Turn();
    g.shells[0]->Say(true);
    g.Turn();
    g.daemons[0]->Say("ready", 1);
    g.Turn();
    g.Calls();
    g.gate.reset();
    g.Turn();
    Check(g.Calls() == Calls({"shell close", "daemon close"}), "gate: the app leaves neither open");
  }
}

// ---- the threads -------------------------------------------------------------------

void WorkerCases() {
  {
    Workers workers(DefaultWorkersSettings());
    const Post strand = MakeStrand(workers.Poster());
    constexpr int kTaskCount = 1000;
    std::vector<int> order;
    std::atomic<int> running = 0;
    std::atomic<bool> overlapped = false;
    std::latch done(1);
    for (int i = 0; i < kTaskCount; ++i) {
      strand([&, i] {
        if (running.fetch_add(1) != 0) overlapped = true;
        order.push_back(i);
        running.fetch_sub(1);
        if (i + 1 == kTaskCount) done.count_down();
      });
    }
    done.wait();
    Check(workers.Stop(60'000), "strand: nothing is left running");
    bool ordered = static_cast<int>(order.size()) == kTaskCount;
    for (int i = 0; ordered && i < kTaskCount; ++i) ordered = order[static_cast<size_t>(i)] == i;
    Check(ordered && !overlapped, "strand: every task runs once, in order, one at a time");
  }
  {
    // a call that waits holds up its own strand alone
    Workers workers(WorkersSettings{.maxThreadCount = 2});
    const Post slow = MakeStrand(workers.Poster());
    const Post other = MakeStrand(workers.Poster());
    std::latch entered(1), release(1), otherRan(1);
    slow([&] {
      entered.count_down();
      release.wait();
    });
    entered.wait();
    other([&] { otherRan.count_down(); });
    otherRan.wait();
    release.count_down();
    // the slow task leaves the latches before they go
    Check(workers.Stop(60'000), "strand: another strand runs beside a slow one");
  }
  {
    // a task that throws ends neither its strand nor the app
    Workers workers(WorkersSettings{.maxThreadCount = 1});
    const Post strand = MakeStrand(workers.Poster());
    std::latch ran(1);
    strand([] { throw std::runtime_error("synthetic"); });
    strand([&] { ran.count_down(); });
    ran.wait();
    Check(workers.Stop(60'000), "workers: stop waits for what is running");
    Check(!strand([] {}), "workers: a strand refuses work once they stopped");
    Check(!workers.Poster()([] {}), "workers: and so do they");
  }
  {
    // a quit: what is queued runs, and what it queues; nothing from outside does
    Workers workers(WorkersSettings{.maxThreadCount = 1});
    const Post strand = MakeStrand(workers.Poster());
    std::latch entered(1), release(1);
    std::atomic<int> ranCount = 0;
    std::atomic<bool> ran = false;
    strand([&] {
      entered.count_down();
      release.wait();
    });
    entered.wait();
    for (int i = 0; i < 3; ++i) strand([&] { ++ranCount; });
    strand([&] { strand([&] { ++ranCount; }); });
    std::thread stopping([&] { ran = workers.Stop(60'000); });
    release.count_down();
    stopping.join();
    Check(ranCount == 4 && ran, "workers: a quit runs what was queued, in its time");
    Check(!strand([] {}), "workers: and then takes nothing");
  }
  {
    // a quit looks twice: what the first wait left goes on, and the second finds it done
    Workers workers(WorkersSettings{.maxThreadCount = 1});
    const Post strand = MakeStrand(workers.Poster());
    std::latch entered(1), release(1);
    std::atomic<bool> closed = false;
    strand([&] {
      entered.count_down();
      release.wait();
    });
    strand([&] { closed = true; });
    entered.wait();
    Check(!workers.Settle(0) && !closed, "workers: the first wait gives up at its limit");
    Check(!workers.Poster()([] {}), "workers: and takes nothing from outside");
    release.count_down();
    Check(workers.Settle(60'000) && closed, "workers: what was queued runs, and the next wait sees it");
  }
  {
    // a task still running at a quit is left behind once the wait runs out
    std::latch entered(1), release(1), left(1);
    {
      Workers workers(WorkersSettings{.maxThreadCount = 1});
      workers.Poster()([&] {
        entered.count_down();
        release.wait();
        left.count_down();
      });
      entered.wait();
      bool droppedRan = false;
      workers.Poster()([&] { droppedRan = true; });
      Check(!workers.Stop(0), "workers: stop gives up at its limit");
      Check(!droppedRan, "workers: a task not started is dropped");
    }
    release.count_down();
    left.wait();
  }
}

// ---- the holder ----------------------------------------------------------------------

struct FakeSnapshot {
  int64_t version = 0;
  std::string text;
};

// The sdk's shapes of a long list (plan/VC-BASE.md), as its C++ wrapper gives them.
struct FakeEdit {
  int64_t start = 0;
  int64_t removed = 0;
  int64_t added = 0;
};
struct FakeList {
  bool reset = false;
  std::optional<std::vector<FakeEdit>> edits;
};
struct FakeRow {
  std::string key;
  int64_t version = 0;
};
struct FakeText {
  std::string key;
  bool append = false;
  bool drop = false;
  std::string text;
};

// What a fake controller did and is, kept past the controller itself.
struct ControllerRecord {
  std::vector<std::string> calls;
  std::function<void()> listener;
  std::optional<FakeSnapshot> snapshot = FakeSnapshot{1, "one"};
  bool readThrows = false;
  int readCount = 0;
  // the version each read was asked from
  std::vector<int64_t> readsSince;
};

struct FakeSubscription {
  std::shared_ptr<ControllerRecord> record;
  explicit FakeSubscription(std::shared_ptr<ControllerRecord> record) : record(std::move(record)) {}
  FakeSubscription(FakeSubscription&&) = default;
  ~FakeSubscription() {
    if (record) record->calls.push_back("unsubscribe");
  }
};

// Move-only and false when empty, as the sdk's wrappers are.
struct FakeController {
  std::shared_ptr<ControllerRecord> record;

  FakeController() = default;
  explicit FakeController(std::shared_ptr<ControllerRecord> record) : record(std::move(record)) {}
  FakeController(FakeController&&) = default;
  FakeController& operator=(FakeController&&) = default;

  explicit operator bool() const { return record != nullptr; }
  FakeSubscription addListener(std::function<void()> listener) const {
    record->calls.push_back("listen");
    record->listener = std::move(listener);
    return FakeSubscription(record);
  }
  std::optional<FakeSnapshot> getSnapshotSince(int64_t version) const {
    ++record->readCount;
    record->readsSince.push_back(version);
    if (record->readThrows) throw std::runtime_error("synthetic");
    return record->snapshot;
  }
  void start() const { record->calls.push_back("start"); }
  void stop() const { record->calls.push_back("stop"); }
  void close() const { record->calls.push_back("close"); }
};

struct Held {
  Turned worker;
  Turned ui;
  std::shared_ptr<ControllerRecord> record = std::make_shared<ControllerRecord>();
  std::vector<std::string> drawn;
  std::function<void(const std::string& text)> onDraw;
  std::vector<std::string> failures;
  std::unique_ptr<ControllerHolder<FakeController, FakeSnapshot>> holder =
      std::make_unique<ControllerHolder<FakeController, FakeSnapshot>>(
          Loops{worker.Poster(), ui.Poster(),
                [this](const char* call) { failures.push_back(call); }},
          [this](const std::shared_ptr<const FakeSnapshot>& snapshot) {
            drawn.push_back(snapshot ? snapshot->text : "none");
            if (onDraw) onDraw(drawn.back());
          });

  void Open() {
    holder->Open([record = record] { return FakeController(record); });
  }
  void Settle() {
    while (worker.Turn() + ui.Turn() != 0) {
    }
  }
  void Become(int64_t version, std::string text) {
    record->snapshot = FakeSnapshot{version, std::move(text)};
    record->listener();
  }
};

void HolderCases() {
  using Texts = std::vector<std::string>;
  {
    Held h;
    h.Open();
    Check(h.record->calls.empty() && h.drawn.empty(), "holder: nothing runs on the caller's thread");
    h.Settle();
    Check(h.record->calls == Texts{"listen", "start"}, "holder: it listens before it starts");
    Check(h.drawn == Texts{"one"} && h.holder->snapshot()->text == "one", "holder: the first snapshot");
    h.record->listener();
    h.Settle();
    Check(h.drawn == Texts{"one"}, "holder: a snapshot no later than the last is not drawn again");
    h.Become(2, "two");
    h.Settle();
    Check(h.drawn == Texts({"one", "two"}), "holder: a later one is");
    Check(h.record->readsSince == std::vector<int64_t>({0, 1, 1}),
          "holder: each read is asked from the version drawn last");
  }
  {
    // a burst, from the sdk's side of the call: one read, then one more
    Held h;
    h.Open();
    h.Settle();
    const int before = h.record->readCount;
    for (int i = 2; i <= 1001; ++i) h.Become(i, std::to_string(i));
    h.worker.Turn();
    for (int i = 1002; i <= 2001; ++i) h.Become(i, std::to_string(i));
    h.worker.Turn();
    Check(h.record->readCount == before + 1, "holder: nothing is read while a snapshot waits to be drawn");
    h.Settle();
    Check(h.record->readCount == before + 2, "holder: 2,000 changes are two reads");
    Check(h.drawn == Texts({"one", "1001", "2001"}), "holder: and the last one is never lost");
    Check(h.record->readsSince == std::vector<int64_t>({0, 1, 1001}),
          "holder: no version read is skipped, so what changed since it always fits");
  }
  {
    // actions run in the order made, after the open
    Held h;
    h.Open();
    h.holder->Act([](const FakeController& c) { c.record->calls.push_back("first"); });
    h.holder->Act([](const FakeController&) { throw std::runtime_error("synthetic"); });
    h.holder->Act([](const FakeController& c) { c.record->calls.push_back("second"); });
    h.Settle();
    Check(h.record->calls == Texts({"listen", "start", "first", "second"}), "holder: actions in order");
    Check(h.failures == Texts{"act"}, "holder: a call that throws is told, and ends nothing");
  }
  {
    // out of sight and back
    Held h;
    h.Open();
    h.Settle();
    h.record->snapshot = FakeSnapshot{4, "forgotten"};
    h.holder->SetShown(false);
    h.Settle();
    h.record->snapshot = FakeSnapshot{5, "five"};
    h.holder->SetShown(true);
    h.Settle();
    Check(h.record->calls == Texts({"listen", "start", "stop", "start"}), "holder: stopped while hidden");
    Check(h.drawn == Texts({"one", "forgotten", "five"}),
          "holder: read again when hidden, for what the stop cleared, and when shown");
  }
  {
    // what a controller is told anew each time it is shown
    Held h;
    h.holder = std::make_unique<ControllerHolder<FakeController, FakeSnapshot>>(
        Loops{h.worker.Poster(), h.ui.Poster(), [&h](const char* call) { h.failures.push_back(call); }},
        [](const std::shared_ptr<const FakeSnapshot>&) {},
        [](const FakeController& c) {
          c.record->calls.push_back("zone");
          if (c.record->calls.size() > 3) throw std::runtime_error("synthetic");
        });
    h.Open();
    h.holder->SetShown(false);
    h.holder->SetShown(true);
    h.Settle();
    Check(h.record->calls == Texts({"listen", "zone", "start", "stop", "zone", "start"}),
          "holder: told before each start, and started though that failed");
    Check(h.failures == Texts{"before start"}, "holder: the failure is told");
  }
  {
    // closed with its page, whatever is on its way
    Held h;
    h.Open();
    h.Settle();
    h.Become(2, "two");
    h.worker.Turn();
    h.holder.reset();
    h.Settle();
    Check(h.drawn == Texts{"one"}, "holder: nothing is drawn after the page went");
    Check(h.record->calls == Texts({"listen", "start", "unsubscribe", "stop", "close"}),
          "holder: the listener goes first, then stop and close");
    h.record->listener();
    h.Settle();
    Check(h.drawn == Texts{"one"}, "holder: a call the sdk had begun finds nobody");
  }
  {
    // closed before it opened
    Held h;
    h.Open();
    h.holder.reset();
    h.Settle();
    Check(h.drawn.empty(), "holder: a page left before its controller opened draws nothing");
    Check(!h.record->calls.empty() && h.record->calls.back() == "close",
          "holder: and the controller is closed all the same");
  }
  {
    // the page draws, and closes itself from inside the drawing
    Held h;
    std::unique_ptr<ControllerHolder<FakeController, FakeSnapshot>> own;
    int count = 0;
    own = std::make_unique<ControllerHolder<FakeController, FakeSnapshot>>(
        Loops{h.worker.Poster(), h.ui.Poster(), nullptr},
        [&](const std::shared_ptr<const FakeSnapshot>&) {
          ++count;
          own.reset();
        });
    own->Open([record = h.record] { return FakeController(record); });
    h.Settle();
    Check(count == 1 && h.record->calls.back() == "close", "holder: a drawing may close the page");
  }
  {
    // a drawing that fails is told, and the next change is drawn
    Held h;
    h.onDraw = [](const std::string& text) {
      if (text == "one" || text == "none") throw std::runtime_error("synthetic");
    };
    h.Open();
    h.Settle();
    Check(h.failures == Texts{"draw"}, "holder: a drawing that throws is told, and goes no further");
    h.Become(2, "two");
    h.Settle();
    Check(h.drawn == Texts({"one", "two"}), "holder: and the next snapshot is drawn");
    Check(h.record->readsSince == std::vector<int64_t>({0, 0}),
          "holder: with every row, since the page may not have taken the last ones");
    h.holder->Open([] { return FakeController(); });
    h.Settle();
    Check(h.failures == Texts({"draw", "draw"}), "holder: also where there is no controller to draw");
  }
  {
    // no controller to hold: the page is told once
    Held h;
    h.holder->Open([] { return FakeController(); });
    h.holder->Act([](const FakeController& c) { c.record->calls.push_back("act"); });
    h.Settle();
    Check(h.drawn == Texts{"none"} && h.record->calls.empty(), "holder: an empty handle is not available");
    h.holder->Open([]() -> FakeController { throw std::runtime_error("synthetic"); });
    h.Settle();
    Check(h.drawn == Texts({"none", "none"}) && h.failures == Texts{"open"}, "holder: nor a failed open");
    // a read that throws leaves what is drawn, and the next change reads again
    h.Open();
    h.Settle();
    h.record->readThrows = true;
    h.record->listener();
    h.Settle();
    h.record->readThrows = false;
    h.Become(2, "two");
    h.Settle();
    Check(h.drawn == Texts({"none", "none", "one", "two"}), "holder: a failed read is not the last");
  }
  {
    // an act that has to have an answer, also where no controller takes it
    Held h;
    Texts told;
    const auto ask = [&] {
      h.holder->Act([&](const FakeController&) { told.push_back("asked"); }, [&] { told.push_back("nobody"); });
    };
    ask();
    Check(told == Texts{"nobody"}, "holder: with nothing open it is told at once");
    h.holder->Open([] { return FakeController(); });
    ask();
    Check(told == Texts{"nobody"}, "holder: while it opens nobody knows yet");
    h.Settle();
    Check(told == Texts({"nobody", "nobody"}), "holder: an empty handle takes no act, and that is told");
    h.Open();
    ask();
    h.Settle();
    Check(told == Texts({"nobody", "nobody", "asked"}), "holder: a controller takes it, and nothing else is told");
  }
  {
    // another in place of the first: what the first still says is not drawn
    Held h;
    h.Open();
    h.Settle();
    h.Become(9, "nine");
    h.worker.Turn();
    const auto second = std::make_shared<ControllerRecord>();
    second->snapshot = FakeSnapshot{1, "second"};
    h.holder->Open([second] { return FakeController(second); });
    h.Settle();
    Check(h.drawn == Texts({"one", "second"}), "holder: a new controller starts its versions again");
  }
}

// ---- the list ---------------------------------------------------------------------------

using FakeRows = std::optional<std::vector<FakeRow>>;
using FakeEdits = std::optional<std::vector<FakeEdit>>;
using FakeTexts = std::optional<std::vector<FakeText>>;

std::string Keys(const ListWindow<FakeRow>& window) {
  std::string keys;
  for (const auto& row : window.rows()) keys += row->key;
  return keys;
}

FakeRows Rows(const std::string& keys, int64_t version = 1) {
  std::vector<FakeRow> rows;
  for (const char key : keys) rows.push_back({std::string(1, key), version});
  return rows;
}

FakeList Edited(bool reset, std::vector<FakeEdit> edits) { return {reset, std::move(edits)}; }

void ListWindowCases() {
  using Splices = std::vector<ListSplice>;
  ListWindow<FakeRow> window;
  Check(window.Apply(Edited(true, {{0, 0, 4}}), Rows("cdef")) == Splices{{0, 0, 4}} &&
            Keys(window) == "cdef",
        "list: the first window");
  const auto before = window.rows()[1];
  const auto kept = window.rows()[2];
  // in one snapshot: older rows above, one row changed, the newest replaced
  Check(window.Apply(Edited(false, {{0, 0, 2}, {3, 1, 1}, {5, 1, 1}}), Rows("abdg", 2)) ==
            Splices({{0, 0, 2}, {3, 1, 1}, {5, 1, 1}}),
        "list: the edits, in order");
  Check(Keys(window) == "abcdeg" && window.rows()[3]->version == 2 && window.rows()[2]->version == 1,
        "list: each edit takes its own rows");
  Check(window.rows()[3] != before && window.rows()[4] == kept,
        "list: a row that changed is another object, and one no edit names is the same");
  window.Apply(Edited(false, {{0, 2, 0}}), FakeRows{});
  Check(Keys(window) == "cdeg" && window.rows()[2] == kept, "list: rows left out at an edge");
  Check(window.Apply(FakeList{}, FakeRows{}).empty(), "list: nothing changed");
  Check(window.Apply(Edited(true, {{0, 0, 2}}), Rows("xy")) == Splices({{0, 4, 0}, {0, 0, 2}}) &&
            Keys(window) == "xy",
        "list: a reset gives the whole window again");
  Check(window.Apply(FakeList{true, FakeEdits{}}, FakeRows{}) == Splices{{0, 2, 0}},
        "list: a reset to nothing");
  window.Apply(Edited(false, {{7, 3, 5}, {-1, -1, 1}}), Rows("ab"));
  Check(Keys(window) == "ab", "list: an edit out of range writes nothing out of range");

  ListTexts texts;
  texts.Apply(true, FakeTexts{{{"a", false, false, "Hel"}, {"b", false, false, "x"}}});
  texts.Apply(false, FakeTexts{{{"a", true, false, "lo"}, {"b", false, true, ""}}});
  Check(texts.TextOf("a").text == "Hello" && texts.TextOf("b").text.empty(), "texts: appended, dropped");
  const uint64_t hello = texts.TextOf("a").beginning;
  int row = 0;
  const uint64_t drawn = DrawnVersion(&row, texts.TextOf("a"));
  texts.Apply(false, FakeTexts{{{"a", true, false, "!"}}});
  Check(texts.TextOf("a").beginning == hello && DrawnVersion(&row, texts.TextOf("a")) != drawn,
        "texts: a piece keeps the beginning, and the row is drawn again");
  texts.Apply(false, FakeTexts{{{"a", false, false, "Bye"}}});
  Check(texts.TextOf("a").text == "Bye" && texts.TextOf("a").beginning != hello, "texts: replaced");
  const uint64_t bye = texts.TextOf("a").beginning;
  texts.Apply(true, FakeTexts{});
  Check(texts.TextOf("a").text.empty() && texts.TextOf("a").beginning == 0, "texts: a reset forgets");
  texts.Apply(false, FakeTexts{{{"a", true, false, "Bye"}}});
  Check(texts.TextOf("a").beginning != bye, "texts: the same words after a reset are another text");
}

void TextGrowthCases() {
  const auto is = [](const TextGrowth::Step& step, bool anew, std::string_view added) {
    return step.anew == anew && step.added == added;
  };
  TextGrowth growth;
  Check(is(growth.Next("a", {"Hel", 1}), true, "Hel"), "text: all of it at first");
  Check(is(growth.Next("a", {"Hello", 1}), false, "lo"), "text: then what came");
  Check(is(growth.Next("a", {"Hello", 1}), false, ""), "text: nothing came");
  Check(is(growth.Next("a", {"Hellish", 2}), true, "Hellish"), "text: written anew");
  Check(is(growth.Next("b", {"Hellish", 2}), true, "Hellish"), "text: the view draws another row");
  Check(is(growth.Next("b", {}), true, "") && is(growth.Next("b", {"H", 3}), true, "H"), "text: none, then one");
  // the euro sign in three bytes, and a smile in four
  Check(is(growth.Next("b", {"H\xE2\x82", 3}), false, "") &&
            is(growth.Next("b", {"H\xE2\x82\xAC\xF0\x9F\x98", 3}), false, "\xE2\x82\xAC") &&
            is(growth.Next("b", {"H\xE2\x82\xAC\xF0\x9F\x98\x80", 3}), false, "\xF0\x9F\x98\x80"),
        "text: half a character waits for the rest");
  Check(WholeCharacters("").empty() && WholeCharacters("\x80\x80\x80\x80").size() == 4,
        "text: what is no text is left as it is");
}

ListViewport View(int first, int last, int count, bool hasOlder, bool hasNewer,
                  const std::string& firstKey = "first", const std::string& lastKey = "last") {
  return {first, last, count, firstKey, lastKey, hasOlder, hasNewer};
}

void ListEdgeCases() {
  const ListWindowSettings settings{.edgeRowCount = 4};
  {
    // a conversation: older above, newest below
    ListEdges edges(NewestAt::End, settings);
    Check(edges.OnViewport(View(80, 99, 100, true, false)) == ListAsk{}, "edges: nothing to ask at the end");
    Check(edges.OnViewport(View(5, 24, 100, true, false)) == ListAsk{}, "edges: not yet near");
    Check(edges.OnViewport(View(4, 23, 100, true, false)) == ListAsk{.older = true}, "edges: near the start");
    Check(edges.OnViewport(View(3, 22, 100, true, false)) == ListAsk{}, "edges: asked once while it scrolls");
    Check(edges.OnViewport(View(3, 22, 120, true, false, "earlier")) == ListAsk{.older = true},
          "edges: rows came and the edge is still near");
    edges.OnViewport(View(60, 80, 120, true, false, "earlier"));
    Check(edges.OnViewport(View(3, 22, 120, true, false, "earlier")) == ListAsk{.older = true},
          "edges: coming back asks again");
    Check(edges.OnViewport(View(0, 9, 10, false, false)) == ListAsk{}, "edges: nothing older, nothing asked");
    Check(edges.OnViewport(View(90, 99, 100, true, true, "a", "z")) == ListAsk{.newer = true},
          "edges: newer rows left out are asked for");
    Check(edges.OnViewport(View(0, -1, 0, true, true)) == ListAsk{}, "edges: an empty list asks nothing");
    Check(edges.AtNewest(View(80, 99, 100, true, false)), "edges: the last row in view follows");
    Check(!edges.AtNewest(View(79, 98, 100, true, false)), "edges: one row up does not");
    Check(!edges.AtNewest(View(80, 99, 100, true, true)), "edges: nor the window's end with newer ones");
  }
  {
    // a mailbox: newest above, older below
    ListEdges edges(NewestAt::Start, settings);
    Check(edges.OnViewport(View(0, 19, 100, true, false)) == ListAsk{}, "edges: a mailbox opens at its newest");
    Check(edges.OnViewport(View(76, 95, 100, true, false)) == ListAsk{.older = true}, "edges: older are below");
    Check(edges.OnViewport(View(2, 21, 100, true, true)) == ListAsk{.newer = true}, "edges: newer are above");
    Check(edges.AtNewest(View(0, 19, 100, true, false)) && !edges.AtNewest(View(1, 20, 100, true, false)),
          "edges: a mailbox follows from its top alone");
  }
}

// ---- the navigation -----------------------------------------------------------------------

void NavigatorCases() {
  std::string order;
  for (const Section section : kSections) order += std::string(InfoFor(section).id) + " ";
  Check(order == "connect burner bot support account ", "sections: DESIGN-UI.md's five, in order");
  Check(SectionOf("bot") == Section::Bot && !SectionOf("wallet"), "sections: by id");
  Check(InfoFor(Section::Bot).side == "T5" && InfoFor(Section::Burner).side.empty() &&
            InfoFor(Section::Account).side.empty(),
        "sections: the Bot's feed alone stands beside its first screen");
  Check(!HasTwoPanes(679, DefaultPaneSettings()) && HasTwoPanes(680, DefaultPaneSettings()),
        "panes: two where both have their room");
  Check(HasTwoPanes(680, PaneSettingsFor(1)) && !HasTwoPanes(1359, PaneSettingsFor(2)) &&
            HasTwoPanes(1360, PaneSettingsFor(2)) && PaneSettingsFor(2).listWidth == 560,
        "panes: larger text takes more room");
  Check(IsAppPage("wallet") && IsAppPage("support") && !IsAppPage("S1") && !IsAppPage("bot"),
        "nav: the app's own destinations, by tag");
  const Route message{"B12", "m-1"};
  const Route category{"B14", "c-1"};
  {
    Navigator n;
    n.SetTwoPanes(false);
    Check(n.Current().showsFirst && !n.Current().canGoBack, "nav: a section opens at its first screen");
    n.Select(Section::Burner);
    n.OpenFromFirst(category);
    n.Open(message);
    Check(!n.Current().showsFirst && n.Current().detail == message && n.Current().canGoBack,
          "nav: compact shows the open screen in place of the list");
    // wider and narrower again: nothing is lost
    n.SetTwoPanes(true);
    Check(n.Current().showsFirst && n.Current().hasDetailPane && n.Current().detail == message &&
              n.Current().canGoBack,
          "nav: medium shows both, and Back while a screen is over the row's own");
    Check(n.Chosen() == category, "nav: the list keeps the mark on the row that led there");
    n.SetTwoPanes(false);
    Check(n.Current().detail == message, "nav: resizing keeps the open screen");
    Check(n.Back() == message && n.Back() == category && !n.Back(), "nav: Back names what it closed");
    Check(n.Current().showsFirst, "nav: and returns to the list");
  }
  {
    Navigator n;
    n.SetTwoPanes(true);
    n.Select(Section::Burner);
    Check(n.Current().hasDetailPane && !n.Current().detail, "nav: nothing chosen leaves the pane ready");
    n.OpenFromFirst(category);
    Check(!n.Current().canGoBack && !n.Back(), "nav: the list beside it is the way back");
    n.OpenFromFirst(message);
    Check(n.Current().detail == message && !n.Current().canGoBack, "nav: another row takes its place");
    n.Open(message);
    Check(!n.Current().canGoBack, "nav: the same screen twice is once");
    // another section and back
    n.Select(Section::Support);
    Check(!n.Current().hasDetailPane && n.Current().showsFirst, "nav: Support has no detail pane");
    n.Select(Section::Burner);
    Check(n.Current().detail == message, "nav: a section is found as it was left");
    n.Select(Section::Burner);
    Check(!n.Current().detail, "nav: pressed again it returns to its first screen");
  }
  {
    // the Bot: the run (T1) with its agents' feed (T5) beside it
    const Route run{"T1", ""};
    const Route feed{"T5", ""};
    const Route sessions{"T9", ""};
    const Route create{"T2", ""};
    const Route agent{"T8", "build1"};
    const Route checker{"T8", "checker"};
    Navigator n;
    n.SetTwoPanes(true);
    n.Select(Section::Bot);
    Check(n.Current().showsSide && n.Current().showsFirst && n.Current().hasDetailPane && !n.Current().detail &&
              !n.Current().canGoBack && !n.Chosen(),
          "side: with nothing open the run stands beside the feed");
    n.OpenFrom(run, feed);
    Check(!n.Current().detail && !n.Current().canGoBack && n.Opened(Section::Bot).empty(),
          "side: the feed is there already");
    n.OpenFrom(run, create);
    Check(n.Current().detail == create && !n.Current().showsFirst && n.Current().canGoBack,
          "side: what the run opens takes the run's place, with a way back");
    n.OpenFrom(feed, agent);
    Check(n.Current().detail == agent && n.Chosen() == agent && n.Opened(Section::Bot).size() == 1,
          "side: a row of the feed takes the place of whatever was open");
    n.OpenFrom(agent, checker);
    n.OpenFrom(checker, feed);
    Check(n.Current().detail == checker && n.Chosen() == agent, "side: the feed opens nothing over an agent");
    Check(n.Back() == checker && n.Back() == agent && !n.Back() && n.Current().showsFirst,
          "side: Back until nothing is open leads to the run");

    // narrow, wide and narrow again, with something open
    n.SetTwoPanes(false);
    Check(n.Current().showsFirst && !n.Current().showsSide && !n.Current().hasDetailPane,
          "side: a narrow window shows the run alone");
    n.OpenFrom(run, feed);
    Check(n.Current().detail == feed && n.Current().canGoBack && !n.Current().showsFirst,
          "side: and the feed opens over it");
    n.SetTwoPanes(true);
    Check(n.Current().showsSide && n.Current().showsFirst && !n.Current().canGoBack && !n.Back(),
          "side: wider, the feed goes beside and the run comes back");
    n.SetTwoPanes(false);
    Check(n.Current().detail == feed, "side: narrower, the feed is still open");
    n.OpenFrom(feed, agent);
    Check(n.Current().detail == agent && n.Opened(Section::Bot).size() == 2,
          "side: a row of the feed that is open goes over it");
    n.SetTwoPanes(true);
    Check(n.Current().detail == agent && n.Current().canGoBack && n.Chosen() == agent,
          "side: wider, what was opened stays");
    n.SetTwoPanes(false);
    n.OpenFrom(agent, checker);
    n.OpenFrom(checker, feed);
    Check(n.Current().detail == feed && n.Opened(Section::Bot).size() == 1,
          "side: a way back to the feed closes what was opened from it");
    n.OpenFrom(feed, agent);
    n.SetTwoPanes(true);
    Check(n.Back() == agent && n.Current().showsFirst && !n.Current().canGoBack, "side: Back closes what was opened");
    n.SetTwoPanes(false);
    Check(n.Back() == feed && n.Current().showsFirst && !n.Back(), "side: and then the feed");
    // the feed opened over an agent, then a wider window: the feed stands beside, so what
    // closes is the agent
    n.Follow(Section::Bot, {agent});
    n.OpenFrom(agent, feed);
    n.SetTwoPanes(true);
    Check(n.Current().detail == agent && n.Back() == agent && n.Current().showsFirst,
          "side: Back closes the agent under a feed that stands beside now");
    // a link into the section, and another person
    n.Follow(Section::Bot, {sessions});
    n.SetTwoPanes(true);
    Check(n.Current().detail == sessions && n.Current().showsSide, "side: a link lands beside the feed");
    n.Select(Section::Bot);
    Check(!n.Current().detail && n.Current().showsFirst, "side: the section pressed again shows the run");
    n.Reset();
    n.Select(Section::Bot);
    Check(!n.Current().detail && n.Opened(Section::Bot).empty(), "side: another person finds nothing open");
    // the others are as they were
    n.Select(Section::Burner);
    n.OpenFrom({"B1", ""}, category);
    Check(!n.Current().showsSide && n.Current().showsFirst && n.Current().detail == category && !n.Current().canGoBack,
          "side: a section without one has its list there");
    n.OpenFrom(category, message);
    Check(n.Current().canGoBack && n.Back() == message, "side: and opens as it did");
  }
  {
    Navigator n;
    n.SetTwoPanes(false);
    n.Follow(Section::Account, {{"BR1", ""}, {"BR2", "d-1"}});
    Check(n.section() == Section::Account && n.Current().detail == Route{"BR2", "d-1"}, "nav: a link lands");
    Check(n.Back() == Route{"BR2", "d-1"} && n.Current().detail == Route{"BR1", ""}, "nav: and has a way back");
    n.FollowAppPage({"wallet", "leaderboard"});
    Check(n.section() == Section::Account && n.Current().detail == Route{"wallet", "leaderboard"},
          "nav: the app's own destinations open under Account");
    n.FollowAppPage({"connect", ""});
    Check(n.section() == Section::Connect && !n.Current().detail, "nav: but Connect, which is a section");
    n.FollowAppPage({"support", ""});
    Check(n.Current().detail == Route{"support", ""} && n.Chosen() == Route{"settings", ""} &&
              n.Back() == Route{"support", ""} && n.Current().detail == Route{"settings", ""},
          "nav: the survey opens over Settings, whose row stays marked");
    n.SetTwoPanes(true);
    n.Follow(Section::Account, {});
    Check(n.Chosen() == Route{"account", ""}, "nav: the page beside the list has its row marked");
    Check(n.Current().detail == Route{"account", ""} && !n.Current().canGoBack,
          "nav: Account's own page stands beside its list while nothing is chosen");
    n.SetTwoPanes(false);
    Check(!n.Current().detail && n.Current().showsFirst, "nav: and a narrow window shows the list alone");
    n.Reset();
    Check(n.section() == Section::Connect, "nav: another person starts at Connect");
    n.Select(Section::Account);
    Check(!n.Current().detail, "nav: with nothing of the last one's open");
  }
  {
    // the compute balance, from its bar on a destination of the app's
    const Route balance{"T7", ""};
    const Route account{"account", ""};
    Navigator n;
    n.SetTwoPanes(true);
    n.Select(Section::Account);
    n.OpenOver(balance);
    Check(n.Current().detail == balance && n.Current().canGoBack, "over: the page beside the list has a way back");
    n.SetTwoPanes(false);
    Check(n.Current().detail == balance && n.Current().canGoBack, "over: a narrower window keeps it");
    Check(n.Back() == balance && n.Current().detail == account, "over: Back returns to the destination it came from");
    n.OpenOver(balance);
    n.OpenOver(balance);
    Check(n.Opened(Section::Account).size() == 2, "over: pressed twice it is open once");
    n.SetTwoPanes(true);
    Check(n.Back() == balance && n.Current().detail == account && !n.Current().canGoBack,
          "over: and wider, that one stands beside its list again");
    n.FollowAppPage({"wallet", ""});
    n.OpenOver(balance);
    Check(n.Back() == balance && n.Current().detail == Route{"wallet", ""}, "over: any destination does the same");
    n.Select(Section::Connect);
    n.OpenOver(balance);
    Check(n.section() == Section::Connect && StandsOf(n.Current()).page == Standing::Detail && n.Current().canGoBack,
          "over: from Connect it stays in that section");
    Check(n.Back() == balance && StandsOf(n.Current()).destination == Route{"connect", ""},
          "over: and Back is Connect again");
  }
}

// ---- the compute balance's bar --------------------------------------------------

struct FakeBalanceRead {
  std::string state;
  bool can_retry = false;
};

// the sdk's SidecarComputeBarSnapshot, as urnetwork_sdk.hpp has it
struct FakeBalance {
  int64_t version = 1;
  bool shown = true;
  std::optional<FakeBalanceRead> read = {};
  std::string period_start_day = {};
  int64_t used_nano_usd = 0;
  int64_t set_aside_nano_usd = 0;
  int64_t available_nano_usd = 0;
  int64_t used_points = 0;
  int64_t set_aside_points = 0;
  int64_t available_points = 0;
  bool storage_shown = false;
  int64_t storage_used_byte_count = 0;
  int64_t storage_included_byte_count = 0;
  int64_t storage_used_points = 0;
  int64_t storage_left_points = 0;
};

// the sdk's SidecarComputeRefund, as urnetwork_sdk.hpp has it
struct FakeRefund {
  bool open = true;
  std::string key = "lot1";
  std::string revision = "r1";
  int64_t amount_nano_usd = 17'900'000'000;
  int64_t stays_nano_usd = 0;
  int64_t until_millis = 0;
  int64_t after_nano_usd = 0;
  bool after_known = false;
  std::string state = {};
  std::string error_id = {};
};

// What T7's Credits says of a refund, and what its button sends (decision 1459).
void RefundCases() {
  using Said = RefundLook::Said;
  using Act = RefundLook::Act;
  Check(RefundLookOf(FakeRefund{.open = false, .state = "done"}) == RefundLook{}, "refund: no question, no sheet");

  const RefundLook asked = RefundLookOf(FakeRefund{});
  Check(asked.open && asked.asks && asked.said == Said::Nothing && asked.amountNanoUsd == 17'900'000'000 &&
            asked.act == Act::Refund && asked.revision == "r1" && !asked.busy && !asked.finished,
        "refund: the question with its amount, and the button that sends it");
  Check(!asked.saysStays && !asked.saysAfter, "refund: nothing stays, and what is left isn't known: neither is said");
  const RefundLook part =
      RefundLookOf(FakeRefund{.stays_nano_usd = 500'000'000, .after_nano_usd = 0, .after_known = true});
  Check(part.saysStays && part.staysNanoUsd == 500'000'000 && part.saysAfter && part.afterNanoUsd == 0,
        "refund: what stays, and what is left after it also where that is nothing");

  const RefundLook sending = RefundLookOf(FakeRefund{.state = "sending"});
  Check(sending.busy && sending.asks && sending.said == Said::Nothing && sending.act == Act::Refund,
        "refund: on its way, the same words and a busy button");

  // the sdk has no revision then, and one more must not bring the button back
  for (const char* revision : {"", "r1"}) {
    const RefundLook done = RefundLookOf(FakeRefund{.revision = revision, .stays_nano_usd = 1, .state = "done"});
    Check(done.said == Said::Done && done.amountNanoUsd == 17'900'000'000 && !done.asks && !done.saysStays &&
              !done.saysAfter && done.act == Act::None && done.finished,
          "refund: made as soon as the server says so, that alone and Done");
  }

  const RefundLook unknown = RefundLookOf(FakeRefund{.revision = "r2", .state = "unknown", .error_id = "unanswered"});
  Check(unknown.said == Said::Unknown && unknown.asks && unknown.act == Act::Again && unknown.revision == "r2" &&
            !unknown.busy && !unknown.finished,
        "refund: an answer that was lost is neither made nor failed, and may be sent again");
  const RefundLook waits = RefundLookOf(
      FakeRefund{.revision = "", .amount_nano_usd = 0, .state = "unknown", .error_id = "unanswered"});
  Check(waits.said == Said::Unknown && !waits.asks && waits.act == Act::None && !waits.finished,
        "refund: unknown with nothing to send names no amount and has no button");

  const std::map<std::string, Said> failures{{"offer_changed", Said::Changed},
                                             {"not_refundable", Said::NotRefundable},
                                             {"may_not_refund", Said::NotAllowed},
                                             {"unavailable", Said::Failed},
                                             {"", Said::Failed}};
  for (const auto& [errorId, said] : failures) {
    const RefundLook again = RefundLookOf(FakeRefund{.revision = "r3", .state = "failed", .error_id = errorId});
    Check(again.said == said && again.asks && again.act == Act::Refund && again.revision == "r3" && !again.finished,
          "refund: failed (" + errorId + "), with the amount and the revision of now");
    const RefundLook over =
        RefundLookOf(FakeRefund{.revision = "", .amount_nano_usd = 0, .state = "failed", .error_id = errorId});
    Check(over.said == said && !over.asks && over.act == Act::None && over.finished,
          "refund: failed (" + errorId + ") with nothing to send, only Done");
  }
}

// the sdk's SidecarComputePaygo and SidecarComputePaygoAsk, as urnetwork_sdk.hpp has them
struct FakePaygoAsk {
  std::string kind = "on";
  std::string revision = "r1";
  std::string limit_id = {};
  std::string limit_reason_id = {};
  int64_t limit_nano_usd = 0;
  std::string state = {};
  std::string error_id = {};
};
struct FakePaygo {
  std::string state = "on";
  bool can_turn_on = false;
  bool can_turn_off = false;
  bool account_sign_in_first = false;
  std::string web_id = {};
  std::string reason_id = {};
  bool can_open_billing = false;
  std::string page_state = {};
  std::string page_error_id = {};
  std::string setup_refused_id = {};
  std::optional<FakePaygoAsk> ask = {};
};

// Pay as you go over T7: its row, what its page offers, and what came of a change.
void PaygoCases() {
  Check(PaygoRowOf("on", false) == PaygoState::On && PaygoRowOf("suspended", false) == PaygoState::Suspended,
        "paygo: on and paused have a row in every build");
  Check(PaygoRowOf("off", true) == PaygoState::Off && PaygoRowOf("off", false) == PaygoState::None,
        "paygo: off has a row only where the build has something to say then");
  Check(PaygoRowOf("", true) == PaygoState::None && PaygoRowOf("later", true) == PaygoState::None,
        "paygo: no row before it was read, nor for a state without words");

  // a store's build: the state and the limits, and no way or word to anything else
  for (const char* state : {"on", "off", "suspended"}) {
    const PaygoLook store = PaygoLookOf(FakePaygo{.state = state});
    Check(store == PaygoLook{.state = PaygoStateOf(state)}, "paygo: a store's build shows the state alone, " +
                                                                std::string(state));
  }
  // each part by its own field, and by nothing else
  Check(PaygoLookOf(FakePaygo{.can_turn_on = true}) == PaygoLook{.state = PaygoState::On, .turnsOn = true},
        "paygo: turning it on, or its limits, by its own field");
  Check(PaygoLookOf(FakePaygo{.can_turn_off = true}) == PaygoLook{.state = PaygoState::On, .turnsOff = true},
        "paygo: turning it off by its own field");
  const PaygoLook account = PaygoLookOf(FakePaygo{.can_turn_off = true, .account_sign_in_first = true});
  Check(account == PaygoLook{.state = PaygoState::On, .turnsOff = true, .signsInFirst = true},
        "paygo: the account's sign-in is asked for first, and what asks for it stays pressable");
  Check(PaygoLookOf(FakePaygo{.web_id = "compute"}) == PaygoLook{.state = PaygoState::On, .onWeb = true},
        "paygo: ur.io is named where the sdk names it");
  Check(!PaygoLookOf(FakePaygo{.web_id = "later"}).onWeb, "paygo: a page that the app doesn't know is not named");
  Check(PaygoLookOf(FakePaygo{.reason_id = "may_not_buy"}).reason == PaygoLook::Reason::Role &&
            PaygoLookOf(FakePaygo{.reason_id = "sales_closed"}).reason == PaygoLook::Reason::SalesClosed,
        "paygo: why nothing can be changed");
  const PaygoLook billing = PaygoLookOf(FakePaygo{.can_open_billing = true});
  Check(billing.opensBilling && !billing.paysInvoice && !billing.billingBusy, "paygo: the invoices, with none to pay");
  Check(PaygoLookOf(FakePaygo{.state = "suspended", .can_open_billing = true}).paysInvoice,
        "paygo: an unpaid invoice is paid from here where its page opens");
  Check(PaygoLookOf(FakePaygo{.can_open_billing = true, .page_state = "sending"}).billingBusy,
        "paygo: that page is on its way");
  using PageFailed = PaygoLook::PageFailed;
  Check(PaygoLookOf(FakePaygo{.page_state = "failed", .page_error_id = "no_customer"}).pageFailed ==
                PageFailed::NoCustomer &&
            PaygoLookOf(FakePaygo{.page_state = "failed", .page_error_id = "no_browser"}).pageFailed ==
                PageFailed::Other &&
            PaygoLookOf(FakePaygo{.page_error_id = "no_customer"}).pageFailed == PageFailed::None,
        "paygo: that page didn't open, or there is none yet");

  Check(PaygoLookOf(FakePaygo{.setup_refused_id = "paygo_setup_card"}).refused == PaygoRefused::Card &&
            PaygoLookOf(FakePaygo{.setup_refused_id = "paygo_setup_changed"}).refused == PaygoRefused::Changed &&
            PaygoLookOf(FakePaygo{.setup_refused_id = "paygo_setup_later"}).refused == PaygoRefused::Changed,
        "paygo: why the last setup isn't used, the general reason for one of a later sdk");
  const auto refusedBeside = [](const char* errorId) {
    return PaygoLookOf(FakePaygo{.setup_refused_id = "paygo_setup_card",
                                 .ask = FakePaygoAsk{.state = "failed", .error_id = errorId}}).refused;
  };
  Check(refusedBeside("paygo_setup_card") == PaygoRefused::None && refusedBeside("offline") == PaygoRefused::Card,
        "paygo: the form that waited for that setup says it alone");

  using Kind = PaygoAskLook::Kind;
  using Said = PaygoAskLook::Said;
  using Limit = PaygoAskLook::Limit;
  using LimitWhy = PaygoAskLook::LimitWhy;
  Check(PaygoAskLookOf(FakePaygoAsk{.kind = "", .state = "failed"}) == PaygoAskLook{}, "paygo: no question, no sheet");
  for (const char* kind : {"on", "off"}) {
    const std::string which = std::string(", ") + kind;
    const PaygoAskLook asked = PaygoAskLookOf(FakePaygoAsk{.kind = kind});
    Check(asked.kind == (which == ", on" ? Kind::On : Kind::Off) && asked.said == Said::Nothing && asked.canSend() &&
              asked.revision == "r1" && !asked.ends,
          "paygo: asked, and the button sends what is on the screen" + which);
    Check(!PaygoAskLookOf(FakePaygoAsk{.kind = kind, .revision = ""}).canSend(),
          "paygo: nothing to send, the button is off" + which);
    const PaygoAskLook sending = PaygoAskLookOf(FakePaygoAsk{.kind = kind, .state = "sending"});
    Check(sending.busy && !sending.canSend() && sending.said == Said::Nothing && !sending.ends,
          "paygo: on its way, and not sent twice" + which);
    Check(PaygoAskLookOf(FakePaygoAsk{.kind = kind, .state = "done"}).ends, "paygo: done, the page says it" + which);
    const PaygoAskLook failed = PaygoAskLookOf(FakePaygoAsk{.kind = kind, .state = "failed", .error_id = "offline"});
    Check(failed.said == Said::Failed && failed.errorId == "offline" && failed.canSend(),
          "paygo: failed, and it may be sent again" + which);
  }
  const PaygoAskLook opened = PaygoAskLookOf(FakePaygoAsk{.state = "opened", .error_id = "offline"});
  Check(opened.said == Said::Opened && opened.errorId.empty() && opened.canSend() && !opened.ends,
        "paygo: the card company's page opened, which is not on; the button opens it again");
  const PaygoAskLook unknown =
      PaygoAskLookOf(FakePaygoAsk{.kind = "off", .revision = "r2", .state = "unknown", .error_id = "unanswered"});
  Check(unknown.said == Said::Unknown && unknown.errorId.empty() && unknown.revision == "r2" && unknown.canSend() &&
            !unknown.ends,
        "paygo: an answer that was lost is neither off nor failed");

  const std::map<std::string, Limit> limits{
      {"threshold", Limit::Threshold}, {"bill_at", Limit::BillAt}, {"cap", Limit::Cap}};
  const std::map<std::string, LimitWhy> reasons{{"amount", LimitWhy::Amount},
                                                {"max", LimitWhy::Max},
                                                {"step", LimitWhy::Step},
                                                {"added", LimitWhy::Added},
                                                {"first_invoice", LimitWhy::FirstInvoice}};
  for (const auto& [limitId, limit] : limits) {
    for (const auto& [reasonId, why] : reasons) {
      const PaygoAskLook look = PaygoAskLookOf(FakePaygoAsk{
          .revision = "", .limit_id = limitId, .limit_reason_id = reasonId, .limit_nano_usd = 25'000'000'000});
      Check(look.limit == limit && look.limitWhy == why && look.limitNanoUsd == 25'000'000'000 && !look.canSend(),
            "paygo: " + limitId + " isn't taken, " + reasonId);
    }
  }
}

void ComputeBarCases() {
  using Figure = ComputeBarLook::Figure;
  const auto isTrackAlone = [](const ComputeBarLook& look) {
    return look.storageUsedPoints == 0 && look.storageLeftPoints == 0 && look.usedPoints == 0 &&
           look.setAsidePoints == 0 && look.availablePoints == 0;
  };
  Check(!ComputeBarLookOf<FakeBalance>(nullptr).shown, "bar: nothing before the first answer, nor signed out");
  FakeBalance balance{.read = FakeBalanceRead{"content"},
                      .period_start_day = "2026-12-14",
                      .used_nano_usd = 3'100'000'000,
                      .set_aside_nano_usd = 4'320'000'000,
                      .available_nano_usd = 12'400'000'000,
                      .used_points = 1'564,
                      .set_aside_points = 2'180,
                      .available_points = 6'256};
  const ComputeBarLook full = ComputeBarLookOf(&balance);
  Check(full.shown && full.figure == Figure::Amount && full.availableNanoUsd == 12'400'000'000 &&
            full.usedPoints == 1'564 && full.setAsidePoints == 2'180 && full.availablePoints == 6'256 &&
            full.sinceDay == "2026-12-14" && !full.isBelowZero(),
        "bar: the three parts and what is available, as the sdk has them");
  Check(full == ComputeBarLookOf(&balance), "bar: the same again is nothing to draw");
  balance.shown = false;
  Check(ComputeBarLookOf(&balance) == ComputeBarLook{}, "bar: not shown, whatever else the snapshot says");
  balance.shown = true;
  balance.read.reset();
  Check(ComputeBarLookOf(&balance).figure == Figure::Loading, "bar: no read yet is one on its way");
  balance.read = FakeBalanceRead{"loading"};
  const ComputeBarLook loading = ComputeBarLookOf(&balance);
  Check(loading.shown && loading.figure == Figure::Loading && isTrackAlone(loading),
        "bar: loading, the track alone and never an amount");
  balance.read = FakeBalanceRead{"failed", true};
  const ComputeBarLook failed = ComputeBarLookOf(&balance);
  Check(failed.shown && failed.figure == Figure::None && isTrackAlone(failed) && failed.canRetry,
        "bar: failed, no amount, and a press may ask again");
  const FakeBalance nothing{.read = FakeBalanceRead{"empty"}};
  const ComputeBarLook empty = ComputeBarLookOf(&nothing);
  Check(empty.figure == Figure::Amount && empty.availableNanoUsd == 0 && isTrackAlone(empty) && !empty.isBelowZero(),
        "bar: nothing was ever bought, which is $0.00");
  const FakeBalance below{.read = FakeBalanceRead{"content"},
                          .used_nano_usd = 20'000'000'000,
                          .available_nano_usd = -1'200'000'000,
                          .used_points = 10'000};
  const ComputeBarLook under = ComputeBarLookOf(&below);
  Check(under.isBelowZero() && under.usedPoints == 10'000 && under.availablePoints == 0,
        "bar: below nothing, what was used is all of it");

  // the storage that the plan includes comes first
  FakeBalance stored = balance;
  stored.read = FakeBalanceRead{"content"};
  const ComputeBarLook before = ComputeBarLookOf(&stored);
  Check(!before.storageShown && before == full, "bar: no storage in the plan, the three as they were");
  stored.storage_used_byte_count = 3'200'000'000;
  stored.storage_included_byte_count = 10'000'000'000;
  stored.storage_used_points = 384;
  stored.storage_left_points = 816;
  Check(ComputeBarLookOf(&stored) == full, "bar: nothing of the storage counts while it isn't shown");
  stored.storage_shown = true;
  stored.used_points = 1'376;
  stored.set_aside_points = 1'918;
  stored.available_points = 5'506;
  const ComputeBarLook storage = ComputeBarLookOf(&stored);
  Check(storage.storageShown && storage.storageUsedPoints == 384 && storage.storageLeftPoints == 816 &&
            storage.storageUsedByteCount == 3'200'000'000 && storage.storageIncludedByteCount == 10'000'000'000,
        "bar: the storage's two parts and its bytes, as the sdk has them");
  Check(storage.storageUsedPoints + storage.storageLeftPoints + storage.usedPoints + storage.setAsidePoints +
                storage.availablePoints == 10'000 && storage.availableNanoUsd == 12'400'000'000,
        "bar: all five are the whole of it, and the amount stays the money's");
  stored.storage_used_byte_count = 12'500'000'000;
  Check(ComputeBarLookOf(&stored).storageUsedByteCount == 12'500'000'000, "bar: more than is included is said as it is");
  stored.read = FakeBalanceRead{"loading"};
  Check(!ComputeBarLookOf(&stored).storageShown && isTrackAlone(ComputeBarLookOf(&stored)),
        "bar: no storage before it was read");
  stored.read = FakeBalanceRead{"failed", true};
  Check(!ComputeBarLookOf(&stored).storageShown && isTrackAlone(ComputeBarLookOf(&stored)),
        "bar: nor where it couldn't be");
}

// ---- a read -----------------------------------------------------------------

// the sdk's SidecarReadState, as urnetwork_sdk.hpp has it
struct FakeRead {
  std::string state;
  std::string stale = "none";
  bool can_retry = false;
  bool refreshing = false;
  int64_t updated_at_millis = 0;
  std::string error_id;
};

// A page with its controller, as the shell's screens have them.
struct FakeScreen {
  Held held;
  // what stands on it
  std::string on;
  Sight sight;
  int hides = 0;

  FakeScreen() {
    held.onDraw = [this](const std::string& text) {
      on = text;
      Tell();
    };
    held.holder->SetShown(false);
    held.Open();
    held.Settle();
  }
  // a text that starts with "key" shows once, and one with "secret" can be shown again
  bool showsSecret() const { return on.starts_with("key") || on.starts_with("secret"); }
  // Shell/Screen.h Tell
  void Tell() {
    held.holder->SetDrawing(DrawsIn(sight, showsSecret()));
    held.holder->SetShown(sight.shown);
  }
  void SetSight(const Sight& now) {
    sight = now;
    Tell();
    held.Settle();
  }
  void HideSecret() { ++hides; }
  // The controller has something new.
  void Become(int64_t version, std::string text) {
    held.Become(version, std::move(text));
    held.Settle();
  }
  int Count(const std::string& call) const {
    return static_cast<int>(std::count(held.record->calls.begin(), held.record->calls.end(), call));
  }
};

// The shell's Show, without its elements.
struct FakeWindow {
  Navigator navigator;
  InSight<FakeScreen> inSight;
  std::map<std::string, std::shared_ptr<FakeScreen>> made;

  std::shared_ptr<FakeScreen> At(const std::string& key) {
    std::shared_ptr<FakeScreen>& screen = made[key];
    if (!screen) screen = std::make_shared<FakeScreen>();
    return screen;
  }
  std::shared_ptr<FakeScreen> At(const Panes& panes, Standing standing) {
    const SectionInfo info = InfoFor(panes.section);
    switch (standing) {
      case Standing::First:
        return At("first " + std::string(info.first));
      case Standing::Side:
        return At("side " + std::string(info.side));
      case Standing::Detail:
        return At("detail " + panes.detail->screen);
      case Standing::None:
        break;
    }
    return nullptr;
  }
  void Show() {
    const Panes panes = navigator.Current();
    const Stands stands = StandsOf(panes);
    inSight.Show(At(panes, stands.list), At(panes, stands.page), {.shown = true});
  }
  void Resize(bool wide) {
    navigator.SetTwoPanes(wide);
    Show();
  }
  void Open(Section section, std::optional<Route> route) {
    navigator.Select(section);
    if (route) navigator.OpenFrom({std::string(InfoFor(section).first), ""}, *route);
    Show();
  }
  // Through both forms of the window and back, twice.
  void ChangeForm() {
    const bool wide = HasBoth();
    for (int i = 0; i < 2; ++i) {
      Resize(!wide);
      Resize(wide);
    }
  }
  bool HasBoth() const { return navigator.Current().hasDetailPane; }
};

void SectionDrawingCases() {
  Check(DrawsTiny(20, 1) && DrawsTiny(20, 1.25), "icons: a tab's is tiny on a plain screen");
  Check(!DrawsTiny(20, 1.5) && !DrawsTiny(20, 2) && !DrawsTiny(20, 3), "icons: and small from 150% up");
  Check(DrawsTiny(16, 1.75) && !DrawsTiny(16, 2), "icons: the mark in Bot's head is tiny under 200%");
  Check(!DrawsTiny(48, 1), "icons: the empty side's never is");
  Check(SizeBesideText(16, 1) == 16 && SizeBesideText(16, 0.9) == 16, "icons: beside words it keeps its size");
  const double doubled = SizeBesideText(16, 2);
  Check(19.9 < doubled && doubled < 20, "icons: and grows with larger text as a letter does");
  Check(SizeBesideText(48, 2) == 48, "icons: a large one doesn't");
  // the two sections that a font can't draw
  for (const Section section : kSections) {
    const bool drawn = section == Section::Burner || section == Section::Bot;
    Check((InfoFor(section).glyph == 0) == drawn, "icons: a drawing for Burner and Bot, a glyph for the rest");
  }
}

bool Near(double a, double b, double by = 0.01) { return std::abs(a - b) <= by; }

void SpiralCases() {
  SpiralClock spiral;
  Check(spiral.AngleAt(5) == 0 && spiral.SpeedAt(5) == 0 && spiral.RestsAt() <= 5, "spiral: it rests until there is work");
  spiral.SetWorking(true, 10);
  Check(spiral.AngleAt(10) == 0 && spiral.SpeedAt(10) == 0, "spiral: it starts from rest");
  Check(85 < spiral.SpeedAt(11) && spiral.SpeedAt(11) <= 90, "spiral: at full speed within a second or so");
  Check(Near(spiral.AngleAt(24) - spiral.AngleAt(20), 360), "spiral: a turn takes 4 s");
  // the way of the approved page, step by step
  const auto runs = [](SpiralClock clock, double from) {
    double angle = std::fmod(clock.AngleAt(from), 360), speed = clock.SpeedAt(from), seconds = 0;
    while (angle < 360 && seconds < 20) {
      constexpr double kStep = 0.0005;
      speed = std::min({90.0, std::max(speed, 27.0), (360 - angle) * 2 + 8});
      angle += speed * kStep;
      seconds += kStep;
    }
    return seconds;
  };
  for (const double after : {0.4, 1.0, 1.7, 3.9, 4.3, 9.0}) {
    const std::string when = " " + std::to_string(after);
    SpiralClock stopped = spiral;
    const double now = 10 + after, page = runs(spiral, now);
    stopped.SetWorking(false, now);
    Check(Near(stopped.AngleAt(now), std::fmod(spiral.AngleAt(now), 360)), "spiral: the stop starts where it is" + when);
    Check(Near(stopped.RestsAt() - now, page, 0.02), "spiral: and takes as long as the approved one" + when);
    Check(stopped.AngleAt(stopped.RestsAt()) == 360 && stopped.SpeedAt(stopped.RestsAt()) == 0,
          "spiral: it always rests in the same place" + when);
    double last = stopped.AngleAt(now);
    bool forward = true;
    for (double t = now; t < stopped.RestsAt(); t += 0.02) {
      forward = forward && last <= stopped.AngleAt(t);
      last = stopped.AngleAt(t);
    }
    Check(forward, "spiral: and never turns back" + when);
  }
  // it came to work again before it had come to rest
  spiral.SetWorking(false, 20);
  const double angle = spiral.AngleAt(20.5), speed = spiral.SpeedAt(20.5);
  spiral.SetWorking(true, 20.5);
  Check(Near(spiral.AngleAt(20.5), std::fmod(angle, 360)) && Near(spiral.SpeedAt(20.5), speed),
        "spiral: new work takes it from where it is, at its speed");
  spiral.SetWorking(true, 25);
  Check(Near(spiral.AngleAt(28.5) - spiral.AngleAt(24.5), 360), "spiral: the same again changes nothing");
}

void WheelCases() {
  const auto advance = [](WheelClock& wheel, double seconds) {
    for (double t = 0; t < seconds - 1e-9; t += 0.01) wheel.Advance(0.01);
  };
  WheelClock wheel;
  advance(wheel, 3);
  Check(wheel.turn() == 0 && !wheel.moves(), "wheel: it rests until there is work");
  wheel.SetWorking(true);
  Check(wheel.moves(), "wheel: work moves it at once");
  advance(wheel, 0.41);
  Check(0.4 < wheel.turn() && wheel.turn() < 0.6, "wheel: the next face is on its way");
  advance(wheel, 0.5);
  Check(wheel.turn() == 1 && !wheel.moves(), "wheel: it is on top within 0.9 s, and holds");
  Check(Near(wheel.holdSeconds(), 1.5 - 0.91), "wheel: until the next one starts");
  wheel.EndHold();
  Check(wheel.turn() == 1 && wheel.moves(), "wheel: the next one starts from there");
  advance(wheel, 0.05);
  Check(1 < wheel.turn() && wheel.moves(), "wheel: and goes on while there is work");
  wheel.SetWorking(false);
  Check(wheel.moves(), "wheel: work that ends lets the face come to the top");
  advance(wheel, 0.9);
  Check(wheel.turn() == 2 && !wheel.moves(), "wheel: where it rests");
  advance(wheel, 5);
  Check(wheel.turn() == 2, "wheel: and stays");
  // one message: the sdk holds its word for a second
  WheelClock once;
  once.SetWorking(true);
  advance(once, 1);
  once.SetWorking(false);
  advance(once, 2);
  Check(once.turn() == 1 && !once.moves(), "wheel: one message brings the next face to the top");
  for (int i = 0; i < 5; ++i) {
    once.SetWorking(true);
    advance(once, 1);
    once.SetWorking(false);
    advance(once, 1);
  }
  Check(once.turn() == 0, "wheel: the sixth is the first again");

  for (const bool tiny : {false, true}) {
    const std::string which = tiny ? " (tiny)" : "";
    const auto faces = WheelAt(0, tiny);
    // burner.svg and burner-tiny.svg: 16 off, for their box starts at 0
    Check(Near(faces[0].x, 0) && Near(faces[0].y, (tiny ? 7.3 : 7.1) - 16) && Near(faces[0].radius, tiny ? 6.2 : 5.2) &&
              faces[0].lit == 1 && faces[0].waiting == 0,
          "wheel: at rest the first face is the drawing's" + which);
    Check(Near(faces[1].x, 24.3138 - 16) && Near(faces[1].y, 12.3 - 16) && Near(faces[1].radius, tiny ? 2.5 : 3.45) &&
              faces[1].lit == 0 && Near(faces[1].waiting, 0.8),
          "wheel: and so is the second" + which);
    const auto next = WheelAt(1, tiny);
    Check(Near(next[5].x, faces[0].x) && Near(next[5].y, faces[0].y) && next[5].lit == 1 && Near(next[0].lit, 0),
          "wheel: a turn later the one before it is on top" + which);
  }
}

// A controller's stop clears what its page shows only once, a new key say. So it comes
// when the page has left, and not where the window's width gives it another place.
void InSightCases() {
  for (const bool wide : {false, true}) {
    const std::string from = wide ? "sight, from wide: " : "sight, from narrow: ";
    {
      FakeWindow w;
      w.Resize(wide);
      w.Open(Section::Account, Route{"A2", ""});
      const auto page = w.At("detail A2");
      Check(page->Count("start") == 1 && page->Count("stop") == 0, from + "an opened page starts");
      w.ChangeForm();
      Check(page->Count("start") == 1 && page->Count("stop") == 0, from + "another form is no leave for the page");
      Check(w.inSight.page() == page, from + "and it is on show");
      w.navigator.Back();
      w.navigator.Select(Section::Connect);
      w.Show();
      Check(page->Count("stop") == 1 && !w.inSight.page() && !w.inSight.list(), from + "another section is one");
    }
    {
      // nothing open: the list is alone in the page's place, and beside it in a wide one
      FakeWindow w;
      w.Resize(wide);
      w.Open(Section::Burner, std::nullopt);
      const auto list = w.At("first B1");
      w.ChangeForm();
      Check(list->Count("start") == 1 && list->Count("stop") == 0, from + "a list that changes its place goes on");
    }
    {
      // the agents' feed: over the run, and beside it
      FakeWindow w;
      w.Resize(false);
      w.Open(Section::Bot, Route{"T5", ""});
      w.Resize(wide);
      const auto feed = w.At("side T5");
      w.ChangeForm();
      Check(feed->Count("start") == 1 && feed->Count("stop") == 0, from + "the feed is one screen in both places");
      Check(w.made.count("detail T5") == 0, from + "and is made once");
    }
  }
  {
    FakeWindow w;
    w.Resize(true);
    w.Open(Section::Account, Route{"A2", ""});
    const auto page = w.At("detail A2");
    const auto list = w.At("first A1");
    w.inSight.SetSight({});
    Check(page->Count("stop") == 1 && list->Count("stop") == 1, "sight: a window in the tray stops both");
    w.inSight.SetSight({.shown = true});
    Check(page->Count("start") == 2 && list->Count("start") == 2, "sight: and back they start");
    // a destination of the app as it ships has the page's place
    w.navigator.OpenFrom({"A1", ""}, {"settings", ""});
    w.Show();
    Check(!w.inSight.page() && w.inSight.list() == list && page->Count("stop") == 2 && list->Count("stop") == 1,
          "sight: a destination takes the page's place beside the list");
    Check(StandsOf(w.navigator.Current()).destination == Route{"settings", ""}, "sight: and is the one opened");
    w.Resize(false);
    Check(!w.inSight.page() && !w.inSight.list() && list->Count("stop") == 2, "sight: narrow, it stands alone");
  }
}

// Minimized, a page goes on and draws nothing, but for a secret that goes at its time. A
// locked session hides a secret that can be shown again.
void SecretCases() {
  const Sight open{.shown = true};
  const Sight minimized{.shown = true, .minimized = true};
  const auto screen = [&](InSight<FakeScreen>& inSight, const std::string& text) {
    auto made = std::make_shared<FakeScreen>();
    inSight.Show(nullptr, made, open);
    if (!text.empty()) made->Become(2, text);
    return made;
  };
  {
    InSight<FakeScreen> inSight;
    const auto page = screen(inSight, "two");
    const int readCount = page->held.record->readCount;
    inSight.SetSight(minimized);
    for (int version = 3; version < 40; ++version) page->Become(version, "text " + std::to_string(version));
    Check(page->on == "two" && page->held.record->readCount == readCount,
          "secret: a minimized page reads and draws nothing");
    Check(page->Count("stop") == 0, "secret: and goes on");
    inSight.SetSight(open);
    Check(page->on == "text 39" && page->held.record->readCount == readCount + 1,
          "secret: back, it reads and draws once for all of it");
  }
  {
    InSight<FakeScreen> inSight;
    const auto page = screen(inSight, "secret password");
    Check(inSight.showsSecret(), "secret: a revealed one is told of");
    inSight.SetSight(minimized);
    page->Become(3, "hidden");
    Check(page->on == "hidden" && !inSight.showsSecret(), "secret: it hides at its own time in a minimized window");
    page->Become(4, "later");
    Check(page->on == "hidden", "secret: and after it nothing is drawn");
    inSight.SetSight(open);
    Check(page->on == "later", "secret: until the window is back");
  }
  {
    // the press was made, and the window minimized before the answer
    InSight<FakeScreen> inSight;
    const auto page = screen(inSight, "waits");
    inSight.SetSight(minimized);
    page->Become(3, "secret password");
    Check(page->on == "waits", "secret: one that comes to a minimized window waits too");
    page->Become(4, "hidden");
    inSight.SetSight(open);
    Check(std::count(page->held.drawn.begin(), page->held.drawn.end(), "secret password") == 0,
          "secret: and is never drawn once its time is over");
  }
  {
    InSight<FakeScreen> inSight;
    const auto page = screen(inSight, "key once");
    inSight.SetSight(minimized);
    inSight.HideSecrets();
    Check(page->hides == 1 && page->on == "key once" && page->Count("stop") == 0,
          "secret: a key that shows only once stays through a minimize and a lock");
    // from the taskbar to the tray: the stop clears it, and that is drawn
    inSight.SetSight({.minimized = true});
    page->Become(3, "cleared");
    Check(page->Count("stop") == 1 && page->on == "cleared", "secret: the tray's stop clears it from the page");
  }
  {
    InSight<FakeScreen> inSight;
    const auto page = screen(inSight, "two");
    inSight.SetSight(minimized);
    page->held.record->snapshot = FakeSnapshot{3, "cleared"};
    inSight.SetSight({.minimized = true});
    Check(page->on == "cleared", "secret: what a stop clears leaves a page that waited");
  }
  {
    // signed out: the shell goes, and its screens with it
    InSight<FakeScreen> inSight;
    const std::weak_ptr<FakeScreen> page = screen(inSight, "secret password");
    inSight.SetSight(minimized);
    inSight = {};
    Check(page.expired() && !inSight.showsSecret(), "secret: signed out, no page has it");
  }
}

// When the shell covers its screens, and when the window's small pictures can't be trusted
// with what is on it.
void CoverCases() {
  const Sight open{.shown = true};
  const Sight behind{.shown = true, .behind = true};
  const Sight minimized{.shown = true, .minimized = true};
  Check(!IsAway(open) && IsAway(behind) && IsAway(minimized), "cover: away is behind another window or minimized");
  Check(Covers(open, true, false) && Covers(open, true, true), "cover: a locked session covers every page");
  Check(Covers(behind, false, true) && Covers(minimized, false, true),
        "cover: a secret that stays on an away page is covered");
  Check(!Covers(behind, false, false) && !Covers(minimized, false, false),
        "cover: a page without one stays in sight behind another window");
  Check(!Covers(open, false, true), "cover: in front, a secret is there to be read");
  Check(DrawsIn(behind, false), "cover: a page behind another window goes on drawing");
}

void ReadStateCases() {
  const ReadWords words{L"No sessions yet.", L"Sessions couldn't be read.", L"", L"Only an admin can see this", L""};
  const auto view = [&](const char* state, const char* stale = "none", bool canRetry = false) {
    FakeRead read;
    read.state = state;
    read.stale = stale;
    read.can_retry = canRetry;
    read.updated_at_millis = 7;
    return ReadViewOf(read, words, L"Not available right now", L"Unlock this device to use this");
  };
  Check(view("loading").body == ReadBody::Loading, "read: loading draws the outline");
  Check(view("content").body == ReadBody::Content && view("content").message.empty(), "read: content");
  const ReadView offline = view("content", "offline", true);
  Check(offline.body == ReadBody::Content && offline.stale == Staleness::Offline && offline.canRetry &&
            offline.updatedAtMillis == 7,
        "read: old content stays, with why and when");
  Check(view("content", "refresh_failed").stale == Staleness::RefreshFailed, "read: a failed refresh");
  Check(view("empty").message == words.empty, "read: empty");
  const ReadView failed = view("failed", "none", true);
  Check(failed.message == words.failed && failed.canRetry, "read: failed, with a retry");
  Check(view("not_allowed").message == words.notAllowed, "read: not allowed, in the screen's words");
  Check(view("locked").message == L"Unlock this device to use this", "read: locked, in the common ones");
  Check(view("unavailable").message == L"Not available right now", "read: unavailable");
  Check(view("a state of a later sdk") == view("unavailable"), "read: an unknown state is unavailable, not empty");

  // the person's storage is the reason, which passes
  ReadWords moving = words;
  moving.unavailable = L"Sessions are off.";
  moving.storage = L"Your storage is moving.";
  const auto stored = [&](const char* state) {
    FakeRead read;
    read.state = state;
    return ReadViewOf(read, moving, L"Not available right now", L"Unlock this device to use this").message;
  };
  Check(stored("failed") == moving.storage && stored("unavailable") == moving.storage,
        "read: storage that can't be used is said in place of the screen's own words");
  Check(stored("not_allowed") == words.notAllowed && stored("locked") == L"Unlock this device to use this" &&
            stored("empty") == words.empty && stored("content").empty(),
        "read: and never where the person may not see it, or where there is something to see");
}

// ---- keyed views -------------------------------------------------------------

struct KeyedList {
  KeyedViews<int> views;
  // the container: the number of each view in it, by place
  std::vector<int> shown;
  int madeCount = 0;

  std::string Show(const std::vector<std::string>& keys) {
    views.Show(
        keys, [](const std::string& key) -> const std::string& { return key; },
        [this](const std::string&) { return ++madeCount; },
        [this](size_t at, int view) { shown.insert(shown.begin() + static_cast<std::ptrdiff_t>(at), view); },
        [this](size_t at) { shown.erase(shown.begin() + static_cast<std::ptrdiff_t>(at)); });
    std::string text;
    for (const int view : shown) text += std::to_string(view) + " ";
    for (size_t i = 0; i < shown.size(); ++i) {
      Check(shown[i] == views.entries()[i].view && views.entries()[i].key == keys[i], "keyed: container and views agree");
    }
    Check(shown.size() == keys.size(), "keyed: one view for each part");
    return text;
  }
};

void KeyedViewsCases() {
  KeyedList list;
  Check(list.Show({"a", "b", "c"}) == "1 2 3 ", "keyed: made in order");
  Check(list.Show({"a", "b", "c"}) == "1 2 3 " && list.madeCount == 3, "keyed: the same parts make nothing");
  Check(list.Show({"a", "x", "b", "c"}) == "1 4 2 3 ", "keyed: one that came in");
  Check(list.Show({"a", "x", "c"}) == "1 4 3 ", "keyed: one that went");
  Check(list.Show({"c", "a", "x"}) == "3 1 4 " && list.madeCount == 4, "keyed: one that moved keeps its view");
  Check(list.Show({"a", "a", "x"}) == "1 5 4 ", "keyed: two of one name are two views");
  Check(list.Show({"a", "a", "x"}) == "1 5 4 " && list.madeCount == 5, "keyed: and stay so");
  Check(list.Show({"a"}) == "1 ", "keyed: one of them goes");
  Check(list.views.Find("a") && !list.views.Find("x"), "keyed: found by name");
  Check(list.Show({}).empty(), "keyed: none");
}

void StoredSizeCases() {
  struct Case {
    int64_t byteCount;
    double value;
    int fractionDigits;
    const wchar_t* unit;
  };
  for (const Case& each : {Case{0, 0, 0, L"B"}, Case{-1, 0, 0, L"B"}, Case{999, 999, 0, L"B"}, Case{1'000, 1, 0, L"kB"},
                           Case{1'260, 1.3, 1, L"kB"}, Case{12'400'000'000, 12.4, 1, L"GB"},
                           Case{50'000'000'000, 50, 0, L"GB"}, Case{201'400'000'000, 201, 0, L"GB"},
                           // a phone's 2 GiB cap
                           Case{2'147'483'648, 2.1, 1, L"GB"},
                           // never 1000 of a unit
                           Case{999'600, 1, 0, L"MB"}, Case{999'960'000, 1, 0, L"GB"},
                           Case{1'000'000'000'000, 1, 0, L"TB"}}) {
    const StoredSize size = StoredSizeOf(each.byteCount);
    Check(size.value == each.value && size.fractionDigits == each.fractionDigits &&
              std::wstring(size.unit) == each.unit,
          "stored size of " + std::to_string(each.byteCount));
  }
}

void TabCases() {
  static constexpr double kColumn = 7.5;
  const auto columnsOf = [](std::u16string_view text) {
    std::vector<double> widths(text.size(), kColumn);
    SetTabWidths(text, kColumn, widths);
    std::vector<int> columns;
    for (size_t i = 0; i < text.size(); ++i) {
      if (text[i] == u'\t') columns.push_back(static_cast<int>(std::lround(widths[i] / kColumn)));
    }
    return columns;
  };
  Check(columnsOf(u"\treturn") == std::vector<int>{4}, "tabs: one that begins a line is as wide as a stop");
  Check(columnsOf(u"+\treturn n") == std::vector<int>{3}, "tabs: a diff's sign is a column of its line");
  Check(columnsOf(u"-\t\tx") == std::vector<int>{3, 4}, "tabs: the second goes on from the first one's stop");
  Check(columnsOf(u"abcd\te") == std::vector<int>{4}, "tabs: one that stands on a stop goes on to the next");
  Check(columnsOf(u"abc\n+\tx\ty") == std::vector<int>{3, 3}, "tabs: each line counts from its start");
  Check(TabsAsSpaces(std::u16string_view(u"a\tb\n\t\tc\nabcd\te")) == u"a   b\n        c\nabcd    e",
        "tabs: a file's first lines stand at the same stops");
}

void MarkedTextCases() {
  // "[the] hotel [by]", with what is marked in brackets
  const auto shown = [](std::wstring_view line, std::wstring_view words, const std::vector<int64_t>& marks) {
    std::wstring all;
    for (const MarkedRun& run : MarkedRuns(line, words, marks)) all += run.marked ? L"[" + run.text + L"]" : run.text;
    return all;
  };
  Check(shown(L"Dana wrote \u201cthe hotel\u201d on Dec 14", L"the hotel", {4, 9}) ==
            L"Dana wrote \u201cthe [hotel]\u201d on Dec 14",
        "marks: the words searched for, inside the line");
  Check(shown(L"river wrote river bank", L"river bank", {0, 5, 6, 10}) == L"river wrote [river] [bank]",
        "marks: the words, and not the same ones in the name before them");
  Check(shown(L"a b", L"b", {}) == L"a b", "marks: none");
  Check(shown(L"a b", L"", {0, 1}) == L"a b", "marks: no words to be in");
  Check(shown(L"a b", L"c", {0, 1}) == L"a b", "marks: the line doesn't have the words as they are");
  Check(shown(L"say abc", L"abc", {-1, 2, 2, 2, 1, 9, 2}) == L"say abc", "marks: out of range, empty and half a pair");
  Check(shown(L"say abc", L"abc", {1, 3, 0, 2}) == L"say a[bc]", "marks: one that goes back is passed over");
}

// Android's KitCodeBreaksTest, case by case.
void CodeLinesCases() {
  const auto linesOf = [](const std::u16string& text, int columns, size_t betweenAt = 0) {
    std::vector<double> widths;
    for (const char16_t c : text) widths.push_back(0xDC00 <= c && c <= 0xDFFF ? 0 : 1);
    return CodeLinesOf(std::u16string_view(text), widths, columns, [betweenAt](size_t at) { return at == betweenAt; });
  };
  const auto shown = [&linesOf](const std::u16string& text, int columns, size_t betweenAt = 0) {
    std::vector<std::u16string> words;
    for (const CodeLine& line : linesOf(text, columns, betweenAt)) words.push_back(text.substr(line.from, line.to - line.from));
    return words;
  };
  using Lines = std::vector<std::u16string>;
  const std::u16string command = u"rm -rf /srv/web/releases/2.9.4 /srv/web/releases/3.0.0";
  Check(shown(command, 32) == Lines{u"rm -rf /srv/web/releases/2.9.4 ", u"/srv/web/releases/3.0.0"},
        "code: a path stands whole on the next line");
  Check(shown(command, 16) == Lines{u"rm -rf ", u"/srv/web/", u"releases/2.9.4 ", u"/srv/web/", u"releases/3.0.0"},
        "code: a path longer than a line goes on after a slash inside it");
  std::vector<bool> inWord;
  std::vector<bool> goesOn;
  for (const CodeLine& line : linesOf(command, 16)) {
    inWord.push_back(line.inWord);
    goesOn.push_back(line.goesOn);
  }
  Check(inWord == std::vector<bool>{false, false, true, false, true}, "code: which lines begin inside a word");
  Check(goesOn == std::vector<bool>{true, true, true, true, false}, "code: which lines go on");

  const std::regex first("(^|[\\s\"'`=:,;(){}\\[\\]<>|&])[/.~]*/$");
  const std::u16string texts[] = {command,
                                  u"rm -rf a /srv/b",
                                  u"/srv",
                                  u"rm ~/old ../x ./y",
                                  u"cp a host:/srv --to=/b \"/c d\"",
                                  u"https://a.example/b",
                                  u"a/b/c",
                                  u"ls / ",
                                  u"echo one\n  rm -rf /srv/b\n/srv/c",
                                  u"",
                                  u"\n\nls\n"};
  bool whole = true;
  bool fits = true;
  bool never = true;
  bool says = true;
  for (const std::u16string& text : texts) {
    for (int columns = 4; columns <= 60; ++columns) {
      size_t at = 0;
      for (const CodeLine& line : linesOf(text, columns)) {
        // only a line end is left out, and only between two lines
        whole = whole && (line.from == at || (line.from == at + 1 && text[at] == u'\n'));
        at = line.to;
        const auto plain = [&text](size_t from, size_t to) {
          std::string words;
          for (const char16_t c : text.substr(from, to - from)) words.push_back(static_cast<char>(c));
          return words;
        };
        const std::string words = plain(line.from, line.to);
        const size_t last = words.find_last_not_of(' ');
        fits = fits && (last == words.npos ? 0 : last + 1) <= static_cast<size_t>(columns);
        if (!line.goesOn) continue;
        says = says && last != words.npos;
        const size_t end = line.from == 0 ? text.npos : text.rfind(u'\n', line.from - 1);
        never = never && (text[line.to] == u' ' ||
                          !std::regex_search(plain(end == text.npos ? 0 : end + 1, line.to), first));
      }
      whole = whole && at == text.size();
    }
  }
  Check(whole, "code: the lines are the text, at every width");
  Check(fits, "code: no line is wider than its room");
  Check(never, "code: no line ends after the slash that begins a path");
  Check(says, "code: no line that goes on is empty");
  Check(shown(u"ls / /srv", 6) == Lines{u"ls / ", u"/srv"}, "code: a slash that is a word stays where it is");
  Check(shown(u"ls / ", 4) == Lines{u"ls / "}, "code: spaces at the end need no room");
  Check(shown(u"\U0001F600\U0001F600", 1) == Lines{u"\U0001F600", u"\U0001F600"}, "code: a character of two units stays whole");
  Check(shown(u"\u53D1\u9001\u8FD9\u5C01\u90AE\u4EF6", 5, 4).size() == 2 &&
            !linesOf(u"\u53D1\u9001\u8FD9\u5C01\u90AE\u4EF6", 5, 4)[1].inWord,
        "code: a script without spaces wraps where it may");
  Check(WrapsBetween(U'\u53D1', U'\u9001') && !WrapsBetween(U'\u53D1', U'\u3002') && !WrapsBetween(U'\u300C', U'\u53D1') &&
            !WrapsBetween(U'a', U'\u53D1') && !WrapsBetween(U'a', U'/'),
        "code: where Chinese and Japanese may wrap");
}

}  // namespace

void LeftToRightCases() {
  const auto marked = [](const std::wstring& text) { return L"\x2066\x200E" + text + L"\x200E\x2069"; };
  Check(LeftToRightText(L"+1 \x2212" L"1") == marked(L"+1 \x2212" L"1"), "a count of changes keeps its order");
  Check(LeftToRightText(L"").empty(), "no text needs no mark");
  Check(LeftToRightText(marked(L"418 302")) == marked(L"418 302"), "a text is marked once");
  // in a line from the right: embedded, between two of the line's marks
  const auto own = [](const std::wstring& text, wchar_t begin = L'\x202A', wchar_t side = L'\x200F') {
    return std::wstring{side, begin} + text + std::wstring{L'\x202C', side};
  };
  for (const wchar_t* text : {L"418 302", L"2027-01-04 10:00", L"999+", L"+1 555\x00A0" L"010"}) {
    Check(OwnDirectionText(text, true) == own(marked(text)), "a code, a day, a count and a phone number keep their order");
    Check(OwnDirectionText(text, false) == text, "and need no mark in a line from the left");
  }
  Check(OwnDirectionText(L"418 302 is your code.", true) == own(L"418 302 is your code."), "words after a code");
  Check(OwnDirectionText(L"\x0634 418", true) == own(L"\x0634 418", L'\x202B'), "Arabic keeps its own direction");
  Check(OwnDirectionText(L"\x0634 418", false) == own(L"\x0634 418", L'\x202B', L'\x200E'),
        "in a line from the left too");
  Check(OwnDirectionText(L"Dana \x0634", false) == own(L"Dana \x0634", L'\x202A', L'\x200E'),
        "a name that only ends in Arabic");
  Check(OwnDirectionText(L"Dana's laptop", false) == L"Dana's laptop", "a Latin name needs no mark there");
  Check(OwnDirectionText(L"", true).empty() && OwnDirectionText(L"", false).empty(), "no text needs no mark here either");
  Check(BeginsFromRight(L"418 \x0634 a") && !BeginsFromRight(L"418 a \x0634") && !BeginsFromRight(L"418 302"),
        "the first letter gives a text its side");
  Check(SignedText(L'+', L"15 min", U'0') == marked(L"+15") + L" min", "the sign stands at the number's left");
  Check(SignedText(L'+', L"15", U'0') == marked(L"+15"), "a number alone");
  // Arabic, with its own digits, and a language that has the unit first
  Check(SignedText(L'+', L"\x0661\x0665 \x062F", U'\u0660') == marked(L"+\x0661\x0665") + L" \x062F",
        "the language's own digits");
  Check(SignedText(L'+', L"dakika 15", U'0') == L"dakika " + marked(L"+15"), "a number behind its unit");
}

// Approve waits for the end of what it approves (decision 1155).
void EndSeenCases() {
  EndSeen end;
  Check(!end.asks() && !end.Look(0, 100, 50) && !end.seen(), "nothing is asked, so nothing was seen");
  Check(!end.GoesOn(0, 100, 500), "and nothing shows that it goes on");

  Check(end.Ask("short") && end.asks(), "a request");
  Check(!end.Look(0, 100, 50) && !end.seen(), "a short one doesn't count before it is drawn");
  end.Drawn();
  Check(!end.Look(0, 0, 0) && !end.Look(0, 0, 50) && !end.Look(0, 100, 0) && !end.seen(),
        "nor where it has no size yet: that is not a text that fits");
  Check(!end.GoesOn(0, 0, 50), "which doesn't go on either");
  Check(end.Look(0, 100, 50) && end.seen() && !end.GoesOn(0, 100, 50), "a short one is seen as soon as it stands there");
  Check(!end.Look(0, 100, 50), "that is said once");

  Check(end.Ask("long"), "another request");
  Check(!end.seen() && !end.GoesOn(0, 100, 500), "it starts again");
  Check(!end.Look(400, 100, 500) && !end.seen(), "the place of the last one doesn't count for it");
  end.Drawn();
  Check(!end.Look(0, 100, 500) && end.GoesOn(0, 100, 500) && !end.seen(), "a long one goes on under the edge");
  Check(!end.Look(398, 100, 500) && !end.seen(), "nearly at its end");
  Check(end.Look(399.5, 100, 500) && end.seen() && !end.GoesOn(399.5, 100, 500),
        "its end is in view, but for part of a pixel");

  Check(!end.Ask("long"), "the same request drawn again");
  Check(end.seen(), "stays seen");
  Check(!end.Look(0, 40, 700) && end.GoesOn(0, 40, 700) && end.seen(),
        "also where it grew, the window got lower or the person went back up");

  Check(end.Ask("long, and one word more") && !end.seen(), "a changed request starts again");
  end.Drawn();
  // the recommended answer ends at 200, and two others stand under it
  Check(end.Look(120, 80, 200) && end.seen() && end.GoesOn(120, 80, 500), "an end that is marked, with more under it");
  end.Rest();
  Check(!end.asks() && !end.seen() && !end.GoesOn(0, 100, 500), "a step that asks nothing shows no edge");
  Check(!end.Look(0, 500, 500) && !end.seen(), "and nothing is seen of it");
  Check(end.Ask("long, and one word more") && !end.seen(), "the request that comes back starts again");
  // the request ends at 280 of 500, in a view of 300 whose last 44 "More below" covers
  end.Drawn();
  Check(!end.Look(0, 300 - 44, 280) && !end.seen(), "an end under \"More below\" is not in view");
  Check(end.Look(24, 300 - 44, 280) && end.seen(), "it is once it stands over it");
  EndSeen nameless;
  Check(nameless.Ask("") && !nameless.seen(), "a request without a name is one too");
}

// The words over the buttons, in a window that has no room for them.
void SaidPlaceCases() {
  SaidPlace place;
  Check(!place.inText(), "over the buttons to begin with");
  Check(!place.Look(400, 0, 300) && !place.Look(0, 480, 300), "nothing is known before it is laid out");
  Check(!place.Look(400, 480, 240) && !place.inText(), "half the page is room enough");
  Check(place.Look(400, 480, 241) && place.inText(), "more than half goes into the text");
  Check(!place.Look(400, 480, 0) && place.inText(), "and stays there, though nothing stands over the buttons now");
  Check(!place.Look(380, 460, 0) && place.inText(), "in a smaller window too");
  Check(place.Look(400, 700, 0) && !place.inText(), "a larger one tries it again");
  Check(!place.Look(400, 700, 300) && !place.inText(), "where it has room");
  Check(place.Look(400, 500, 300) && place.inText(), "until the window is small again");
  place.Reset();
  Check(!place.inText(), "another request starts over the buttons");
}

void ListEndSeenCases() {
  ListEndSeen nothing;
  nothing.Show(1, false);
  Check(nothing.Look(true, 0, false, false) && nothing.seen(), "a list with no row has nothing to look through");

  ListEndSeen list;
  Check(!list.Show(1, false), "the first reading");
  Check(!list.Look(true, 50, true, true) && !list.seen(), "the last row held is not the last one there is");
  Check(!list.Look(true, 200, false, false) && !list.seen(), "all rows were read, and the last one is out of view");
  Check(!list.Look(false, 2, false, true) && !list.seen(), "the end of what a search found is not the list's");
  Check(list.Look(true, 200, false, true) && list.seen(), "the end is in view, also where the first rows are held no more");
  Check(!list.Look(true, 200, false, true) && list.seen(), "that is said once");
  Check(!list.Show(2, false) && list.seen(), "the person changed it: it stays seen");

  Check(!list.Show(2, true) && !list.seen(), "it isn't so any more");
  Check(!list.Look(true, 200, false, true) && !list.seen(), "its end still stands there, and doesn't count");
  Check(!list.Show(2, false), "it is asked for again, and the old rows stand there until it came");
  Check(!list.Look(true, 200, false, true) && !list.seen(), "they don't count either");
  Check(list.Show(3, false), "it was read again: it starts from its first row");
  Check(!list.Look(true, 50, true, false) && list.Look(true, 60, false, true) && list.seen(), "and is looked through again");
}

void OneMoreCases() {
  OneMore more;
  Check(more.empty() && !more.Ask(), "an empty field asks for nothing");
  more.Held(3);
  more.Type(" \t");
  Check(more.empty() && !more.Ask(), "nor does one with blanks alone");

  more.Type("/admin");
  const int64_t fill = more.fill();
  more.Held(2);
  Check(more.typed() == "/admin" && more.fill() == fill, "another one is removed: what is typed stays");
  more.Held(3);
  Check(more.typed() == "/admin" && more.fill() == fill, "one comes from elsewhere: it stays too");

  Check(more.Ask(), "it is asked for");
  more.Held(3);
  Check(more.typed() == "/admin" && more.fill() == fill, "it stays while the list is the same, as when it is refused");
  more.Held(4);
  Check(more.typed().empty() && more.fill() == fill + 1, "the list took it, and the field is empty");

  more.Type("/docs");
  Check(more.Ask(), "the next one");
  more.Type("/docs/new");
  more.Held(5);
  Check(more.typed() == "/docs/new" && more.fill() == fill + 1,
        "what is typed after it was asked for is of another one, and stays");
}

// Texts whose lines are all as high as the second number, from the first one down.
void WholeLinesCases() {
  struct Lines {
    double top;
    double line;
    int count;
  };
  const auto cutOf = [](double cut, const std::vector<Lines>& texts) {
    std::vector<TextSpan> spans;
    for (const Lines& text : texts) spans.push_back({text.top, text.top + text.line * text.count});
    return WholeLines(cut, cut / 2, spans, [&texts](size_t i, double at) {
      const Lines& text = texts[i];
      const double line = text.top + text.line * std::floor((at - text.top) / text.line);
      return line < at - 1 ? line : at;
    });
  };
  Check(cutOf(50, {}) == 50, "no text, no line to keep whole");
  Check(cutOf(50, {{0, 20, 10}}) == 40, "the third line would show half");
  Check(cutOf(40, {{0, 20, 10}}) == 40, "the second one ends there");
  Check(cutOf(40.5, {{0, 20, 10}}) == 40.5, "part of a pixel cuts nothing");
  Check(cutOf(50, {{0, 20, 2}, {60, 20, 2}}) == 50, "between two texts");
  Check(cutOf(50, {{42, 20, 3}}) == 42, "a text that begins there goes whole");
  Check(cutOf(90, {{0, 20, 10}, {0, 16, 10}}) == 80, "a label and its value both end there");
  Check(cutOf(100, {{0, 20, 10}, {8, 16, 10}}) == 88, "two that end together nowhere near: one of them does");
  Check(cutOf(30, {{0, 40, 10}}) == 30, "nor does a line that is higher than it");
}

// What changes the account asks for its sign-in; what this device's own client can do doesn't.
void AccountSignInCases() {
  for (const char* id : {"TM1", "TM9", "team_people", "device_approval", "A4", "A5", "set_up", "storage_restore",
                         "take_back"}) {
    Check(AsksAccountSignIn(id), std::string(id) + " asks for the account's sign-in");
  }
  for (const char* id : {"", "A1", "B1", "B12", "T1", "ST3", "S1", "BR1", "waiting", "recovery_code", "lost_keys",
                         "needs_you", "privacy", "settings"}) {
    Check(!AsksAccountSignIn(id), std::string(id) + " works by the device's client");
  }
  Check(std::string(MoneySignInKey("account_sign_in")) == "compute_buy_sign_in",
        "the account's sign-in: to buy, where a purchase waits for it");
  for (const char* state : {"", "done", "add_sign_in", "not_paid"}) {
    Check(std::string(MoneySignInKey(state)) == "compute_paygo_sign_in",
          std::string("the account's sign-in: pay as you go, with a purchase that is ") + state);
  }
  Check(std::string(MoneySignInOutcome(true)) == "done", "the account's sign-in: kept, the payment goes on");
  Check(std::string(MoneySignInOutcome(false)) == "cancelled", "the account's sign-in: closed, nothing was bought");
  Check(std::string(MoneySignInOutcome(std::nullopt)) == "failed", "the account's sign-in: not shown, nothing decided");
}

// A sign-in's page goes to the browser on the UI thread, and the sdk hears whether it did.
void PageOpeningCases() {
  using std::chrono::milliseconds;
  Check(IsPageAddress("https://accounts.example.com/o/oauth2/auth?client_id=1&state=a%20b#x"), "a sign-in's page");
  Check(IsPageAddress("HTTPS://example.com") && IsPageAddress("https://example.com:8443/a@b"), "https in any letters");
  for (const char* address :
       {"", "https://", "https:///path", "https://:443/", "http://example.com/sign-in", "file:///c:/windows",
        "ms-settings:", "javascript:alert(1)", "https:example.com", "https://person@example.com/",
        "https://example.com/a b", "https://example.com\\@evil.example/", "https://example.com/\"x",
        "https://example.com/\r\nx", " https://example.com/"}) {
    Check(!IsPageAddress(address), std::string("no page for a browser: ") + address);
  }
  Check(!IsPageAddress("https://example.com/" + std::string(kPageAddressLimit, 'a')), "one that would be cut short");

  // the ui's queue, turned on another thread as the sdk's thread waits
  std::vector<std::string> launched;
  std::vector<std::thread> turns;
  const Post ui = [&turns](Task task) {
    turns.emplace_back(std::move(task));
    return true;
  };
  const auto launches = [&launched](bool opens) {
    return [&launched, opens](const std::string& address, std::function<void(bool)> done) {
      launched.push_back(address);
      done(opens);
    };
  };
  const std::string page = "https://example.com/sign-in";
  Check(OpenPageOn(ui, page, milliseconds(60'000), launches(true)), "the browser took it");
  Check(!OpenPageOn(ui, page, milliseconds(60'000), launches(false)), "no browser took it");
  for (std::thread& turn : turns) turn.join();
  Check(launched == std::vector<std::string>{page, page}, "each opened once");
  turns.clear();
  launched.clear();
  Check(!OpenPageOn(ui, "http://example.com/sign-in", milliseconds(60'000), launches(true)) && turns.empty(),
        "http never reaches the launcher");
  Check(!OpenPageOn([](Task) { return false; }, page, milliseconds(60'000), launches(true)), "the app is quitting");
  Check(!OpenPageOn({}, page, milliseconds(60'000), launches(true)), "no thread to open on");

  // the UI thread didn't come to it: the sdk says that nothing opened, so nothing does later
  std::vector<Task> queue;
  const Post slow = [&queue](Task task) {
    queue.push_back(std::move(task));
    return true;
  };
  Check(!OpenPageOn(slow, page, milliseconds(0), launches(true)), "not in time");
  queue.at(0)();
  Check(launched.empty(), "and not after it");
  // it was given to the browser, which only doesn't answer
  const Post now = [](Task task) {
    task();
    return true;
  };
  Check(OpenPageOn(now, page, milliseconds(0), [](const std::string&, std::function<void(bool)>) {}),
        "a browser that is slow to say so");
}

// A field whose text the controller holds too: what was typed is never taken back by an
// older snapshot, and what the controller chose itself stands there.
void TypedTextCases() {
  TypedText text;
  text.Take("node");
  Check(text.text() == "node" && text.fill() == 1, "the controller's first text");
  text.Take("node");
  Check(text.fill() == 1, "the same one again");
  text.Typed("nod");
  text.Typed("no");
  text.Take("node");
  text.Take("nod");
  Check(text.text() == "no" && text.fill() == 1, "an older one of the person's");
  text.Take("no");
  Check(text.text() == "no" && text.fill() == 1, "the person's last");
  text.Typed("n");
  text.Take("docs");
  Check(text.text() == "docs" && text.fill() == 2, "one that the controller chose while they typed");
  text.Take("n");
  Check(text.text() == "n" && text.fill() == 3, "and what it says after that");
  text.Clear();
  Check(text.text().empty() && text.fill() == 4, "another form");
  text.Take("");
  Check(text.fill() == 4, "which begins with nothing");
}

int main() {
  PageOpeningCases();
  TypedTextCases();
  AccountSignInCases();
  StateWordsCases();
  NetworkStateCases();
  DaemonWordsCases();
  ConnectionCases();
  GateCases();
  WorkerCases();
  HolderCases();
  ListWindowCases();
  TextGrowthCases();
  ListEdgeCases();
  NavigatorCases();
  ComputeBarCases();
  RefundCases();
  PaygoCases();
  SectionDrawingCases();
  SpiralCases();
  WheelCases();
  InSightCases();
  SecretCases();
  CoverCases();
  ReadStateCases();
  KeyedViewsCases();
  StoredSizeCases();
  CodeLinesCases();
  MarkedTextCases();
  TabCases();
  LeftToRightCases();
  EndSeenCases();
  SaidPlaceCases();
  ListEndSeenCases();
  OneMoreCases();
  WholeLinesCases();
  std::cout << "sidecar core: " << gChecks << " checks, " << gFailures << " failed\n";
  return gFailures == 0 ? 0 : 1;
}
