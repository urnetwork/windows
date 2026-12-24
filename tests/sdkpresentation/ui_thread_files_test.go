// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The UI thread's file work and lock waits the owner asked fixed (2026-12-06,
// Question 99), each run here through the real code over fakes that tell when
// the UI thread waits:
//   - the saved settings the pages read (StoredKillSwitch,
//     StoredProvideControlMode, StoredPerformanceSettings, CurrentAppRules)
//     read their LocalState files on the UI thread; they answer from the
//     stored settings a read off the UI thread published now;
//   - the instant account's confirm took mutex_, which a pass holds through a
//     bring-up, and started the registration, which takes it again, on the UI
//     thread; it runs on the write worker;
//   - a network's first connect (MainWindow::NoteConnected, on every stats
//     push while connected) and the referral celebration's count
//     (SubscriptionBalanceStore::MaybeCelebrateReferrals) read and wrote the
//     app preferences file on the UI thread, and the balance store handed every
//     plan response to the re-engagement's file there (ReengageInApp::SetPlan);
//     they run on SdkHost's file worker (PostFileWork) and what they decide
//     comes back to the UI thread;
//   - a save of the app preferences, now made from that worker too, could lose
//     another thread's save between its read and its write; a load and a save
//     hold the preferences' lock (Paths.cpp AppPrefsLock);
//   - the Bittensor key sheet's reveal, and the two words a keep or a delete
//     asks, read the stored phrase (BittensorKeyStore: the key file and DPAPI's
//     unprotect) on the UI thread; they run on the file worker (StepOffUi);
//   - the favorites and the excluded exit locations (FavoriteLocations,
//     ExcludedExitLocations: the star and the chooser on every locations push,
//     the excluded-locations sheet) were read, and written, on the UI thread
//     under the sdk's auth lock; the reads answer from the stored settings, the
//     writes run on the file worker, and a read that changed them tells the
//     page (SetExitLocationPreferencesHandler).

// ---- the app preferences' lock ---------------------------------------------

// A save is held between its read and its write (its second ask for the file:
// a barrier), and another save starts: it must wait for the first, not read the
// file meanwhile, and both keys must be kept.
const appPrefsLockFixture = `#include <condition_variable>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

namespace urnw {
// the preferences file and what the threads asking for it do
struct PrefsFile {
  std::filesystem::path path;
  std::mutex lock;
  std::condition_variable changed;
  std::thread::id first;  // the save held between its read and its write
  int firstAsks = 0;
  bool firstHeld = false;
  bool released = false;
  bool otherRead = false;      // another thread asked for the file meanwhile
  int lockWaiting = 0;         // threads waiting on the preferences' lock
};
PrefsFile file;

std::filesystem::path AppPrefsFile() {
  std::unique_lock<std::mutex> guard(file.lock);
  if (std::this_thread::get_id() == file.first) {
    if (++file.firstAsks == 2) {
      file.firstHeld = true;
      file.changed.notify_all();
      file.changed.wait(guard, [] { return file.released; });
      file.firstHeld = false;
    }
  } else if (file.firstHeld) {
    file.otherRead = true;
    file.changed.notify_all();
  }
  return file.path;
}

// the preferences' lock, telling a wait
struct WatchedLock {
  std::mutex held;
  void lock() {
    if (held.try_lock()) return;
    {
      std::lock_guard<std::mutex> guard(file.lock);
      ++file.lockWaiting;
    }
    file.changed.notify_all();
    held.lock();
    std::lock_guard<std::mutex> guard(file.lock);
    --file.lockWaiting;
  }
  void unlock() { held.unlock(); }
};
WatchedLock& AppPrefsLock() {
  static WatchedLock lock;
  return lock;
}

/*definitions*/
}  // namespace urnw

int main(int, char** argv) {
  urnw::file.path = argv[0] + std::string(".json");
  std::filesystem::remove(urnw::file.path);
  int failures = 0;
  std::thread first([] {
    {
      std::lock_guard<std::mutex> guard(urnw::file.lock);
      urnw::file.first = std::this_thread::get_id();
    }
    urnw::SaveAppPref("first", 1);
  });
  {
    std::unique_lock<std::mutex> guard(urnw::file.lock);
    if (!urnw::file.changed.wait_for(guard, std::chrono::seconds(30), [] { return urnw::file.firstHeld; })) {
      std::printf("the first save never reached its write in 30 s\n");
      return 1;
    }
  }
  std::thread second([] { urnw::SaveAppPref("second", 2); });
  {
    std::unique_lock<std::mutex> guard(urnw::file.lock);
    urnw::file.changed.wait_for(guard, std::chrono::seconds(30),
                                [] { return urnw::file.otherRead || 0 < urnw::file.lockWaiting; });
    if (urnw::file.otherRead) {
      std::printf("a save read the preferences while another save was between its read and its write\n");
      ++failures;
    } else if (urnw::file.lockWaiting == 0) {
      std::printf("the second save neither waited nor read in 30 s\n");
      ++failures;
    } else {
      std::printf("a save waits for the save between its read and its write\n");
    }
    urnw::file.released = true;
  }
  urnw::file.changed.notify_all();
  first.join();
  second.join();
  // Two saves writing at once, as the unlocked control's do, can leave a torn
  // file: read it without throwing, so the run reports it rather than aborting
  // with its findings still unflushed.
  const nlohmann::json kept = nlohmann::json::parse(std::ifstream(urnw::file.path), nullptr, false);
  if (!kept.is_object() || !kept.contains("first") || !kept.contains("second")) {
    std::printf("a save lost another save's key: %s\n", kept.dump().c_str());
    ++failures;
  }
  std::filesystem::remove(urnw::file.path);
  return failures == 0 ? 0 : 1;
}
`

func TestAppPrefsSavesDoNotLoseEachOther(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	jsonDir := jsonIncludeDir(t, root)
	data, err := os.ReadFile(filepath.Join(root, "app", "src", "Common", "Paths.cpp"))
	if err != nil {
		t.Fatal(err)
	}
	paths := tests.StripComments(string(data))
	definitions := []string{}
	if strings.Contains(paths, "nlohmann::json ReadAppPrefsWithLock() {") {
		definitions = append(definitions, tests.DefinitionBody(t, "Paths.cpp", paths, "nlohmann::json ReadAppPrefsWithLock() {"))
	}
	for _, signature := range []string{"nlohmann::json LoadAppPrefs() {", "void SaveAppPref(const char* key, const nlohmann::json& value) {"} {
		definitions = append(definitions, tests.DefinitionBody(t, "Paths.cpp", paths, signature))
	}
	extra := []string{"-isystem", jsonDir}
	run := func(definitions []string) (string, error) {
		return tests.RunUiWaitFixture(t, "app-prefs-lock",
			tests.FillFixture(appPrefsLockFixture, map[string]string{"/*definitions*/": strings.Join(definitions, "\n")}), extra...)
	}
	output, err := run(definitions)
	if err != nil {
		t.Fatalf("the app preferences' saves: %v\n%s", err, output)
	}
	t.Logf("%s", output)

	// the control: the saves without the lock are caught, by the read between
	// another's read and write or by one of a file half written
	unlocked := []string{}
	for _, definition := range definitions {
		unlocked = append(unlocked, strings.ReplaceAll(definition, "std::scoped_lock lock(AppPrefsLock());", ""))
	}
	output, err = run(unlocked)
	caught := strings.Contains(output, "a save read the preferences while another save was between its read and its write") ||
		strings.Contains(output, "json.exception.parse_error")
	if err == nil || !caught {
		t.Errorf("saves without the lock were not caught: %v\n%s", err, output)
	}
}
