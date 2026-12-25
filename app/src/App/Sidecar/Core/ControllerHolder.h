// Holds one of the sdk's view controllers for a page: turns its listener and its
// versioned snapshot into state on the UI thread, and is closed with the page
// (plan/VIEW-CONTROLLERS.md). Every sidecar page uses this one holder, so a
// handle's lifetime, its threads and its last callback are settled here and
// nowhere else. The Linux app's sidecar/ControllerHolder.hpp has the same calls.
//
//   ControllerHolder<urnet::SidecarStorageViewController,
//                    urnet::SidecarStorageSnapshot> storage_{
//       host.loops(), [this](auto const& snapshot) { Draw(*snapshot); }};
//   storage_.Open([sidecar] { return sidecar->openStorageViewController(); });
//   storage_.Act([](auto const& controller) { controller.refresh(); });
//
// - The controller is opened, started, read, acted on, stopped and closed on the
//   holder's worker, in the order asked, and never on the UI thread: each call
//   crosses the C ABI, and a snapshot comes across it as JSON.
// - The listener only marks a change. One snapshot is read for all the changes
//   since the last, and the next is not read before the page drew this one, so a
//   burst costs one read a turn however many changes it has.
// - Each read is asked from the version drawn last (GetSnapshotSince), and gives
//   a long list and a streamed text as what changed since (plan/VC-BASE.md). So
//   every later snapshot read is drawn, in order, and one that is no later than
//   the last is not drawn at all.
// - SetShown(false) stops the controller while its page is out of sight, and
//   SetShown(true) starts it. Each reads once more, so what a stop cleared leaves
//   the page too. The last snapshot stays.
// - SetDrawing(false) leaves the controller going and only marks its changes, for a
//   page nobody sees now. SetDrawing(true) reads and draws once for all of them.
// - After Close, or the holder's destruction, nothing is drawn. The listener goes
//   first, so the sdk calls nobody that is being torn down.
//
// It holds no rule about the product. One that seems to be needed here belongs in
// the controller. Header-only: tools/sidecar-core-tests.cpp runs it over a fake,
// since a controller is any type with addListener, getSnapshotSince (or, for one
// without a list, getSnapshot), start, stop and close, as the sdk's are.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <type_traits>
#include <utility>

#include "Posting.h"

namespace urnw::sidecar {

// Where a holder's work runs.
struct Loops {
  // in order, off the UI thread: a strand of the sdk's threads (Strand.h), one
  // for each holder
  Post worker;
  // on the UI thread
  Post main;
  // a call into the sdk threw: which one, for the log, never what it said
  std::function<void(const char* call)> failed;
};

template <class Controller, class Snapshot>
class ControllerHolder {
 public:
  using SnapshotPtr = std::shared_ptr<const Snapshot>;

  // `onSnapshot` draws on the UI thread. It is given null once where Open had no
  // controller to hold, so the page says it is not available. `beforeStart` runs on
  // the worker ahead of each start: what a controller is told anew when it is shown
  // again, such as the person's time zone.
  ControllerHolder(Loops loops, std::function<void(const SnapshotPtr&)> onSnapshot,
                   std::function<void(const Controller&)> beforeStart = {})
      : loops_(std::move(loops)), onSnapshot_(std::move(onSnapshot)), beforeStart_(std::move(beforeStart)) {}
  ~ControllerHolder() { Close(); }

  ControllerHolder(const ControllerHolder&) = delete;
  ControllerHolder& operator=(const ControllerHolder&) = delete;

  // The snapshot drawn last; null before the first and after a Close.
  const SnapshotPtr& snapshot() const { return snapshot_; }

  // Opens the controller `open` returns, in place of any before it. `open` runs
  // on the worker; one that returns an empty handle leaves the holder empty.
  void Open(std::function<Controller()> open) {
    Close();
    auto held = std::make_shared<Held>(loops_, beforeStart_, drawing_);
    // its own copy of the callback: drawing may close the page, and this with it
    held->deliver = [this, draw = onSnapshot_](const SnapshotPtr& snapshot) {
      snapshot_ = snapshot;
      if (draw) draw(snapshot);
    };
    held_ = held;
    loops_.worker([held, open = std::move(open), shown = shown_] { held->Begin(held, open, shown); });
  }

  // Runs `action` on the controller, after what was asked of it before. The sdk's
  // actions return at once; what they did shows in a later snapshot. Where there is no
  // controller `otherwise` runs in its place: on the worker, or at once with nothing open.
  void Act(std::function<void(const Controller&)> action, std::function<void()> otherwise = {}) {
    if (!held_) {
      if (otherwise) otherwise();
      return;
    }
    loops_.worker([held = held_, action = std::move(action), otherwise = std::move(otherwise)] {
      if (held->controller) {
        held->Try("act", [&] { action(*held->controller); });
      } else if (otherwise) {
        otherwise();
      }
    });
  }

  // The page came into sight or left it.
  void SetShown(bool shown) {
    if (shown_ == shown) return;
    shown_ = shown;
    if (!held_) return;
    loops_.worker([held = held_, shown] {
      if (!held->controller) return;
      if (shown) {
        held->Start();
      } else {
        held->Try("stop", [&] { held->controller->stop(); });
      }
      // stopped too: a secret the controller forgot there leaves the page as well
      Held::Heard(held);
    });
  }

  // Whether a change of the controller is drawn, or waits.
  void SetDrawing(bool drawing) {
    if (drawing_ == drawing) return;
    drawing_ = drawing;
    if (held_) Held::SetDrawing(held_, drawing);
  }

  void Close() {
    snapshot_.reset();
    if (!held_) return;
    const std::shared_ptr<Held> held = std::move(held_);
    held_.reset();
    held->deliver = nullptr;
    loops_.worker([held] {
      held->subscription.reset();
      if (!held->controller) return;
      held->Try("stop", [&] { held->controller->stop(); });
      held->Try("close", [&] { held->controller->close(); });
      held->controller.reset();
    });
  }

 private:
  using Subscription =
      decltype(std::declval<const Controller&>().addListener(std::function<void()>{}));

  // One open controller.
  struct Held {
    Held(Loops loops, std::function<void(const Controller&)> beforeStart, bool drawing)
        : loops(std::move(loops)), beforeStart(std::move(beforeStart)), drawing(drawing) {}

    const Loops loops;
    const std::function<void(const Controller&)> beforeStart;

    // the UI thread's: null once closed
    std::function<void(const SnapshotPtr&)> deliver;
    // of the snapshot drawn last, 0 before the first. The one read under way has
    // it, and the posts between the threads order its uses
    int64_t drawnVersion = 0;

    // the worker's
    std::optional<Controller> controller;
    std::unique_ptr<Subscription> subscription;

    std::mutex stateLock;
    // a snapshot is asked for, being read or on its way to the page
    bool reading = false;
    // the controller changed since that read began, or while nothing is drawn
    bool changed = false;
    bool drawing = true;

    template <class Call>
    void Try(const char* what, Call&& call) {
      try {
        call();
      } catch (...) {
        if (loops.failed) loops.failed(what);
      }
    }

    void Start() {
      if (beforeStart) Try("before start", [&] { beforeStart(*controller); });
      Try("start", [&] { controller->start(); });
    }

    static void Begin(const std::shared_ptr<Held>& held, const std::function<Controller()>& open,
                      bool shown) {
      held->Try("open", [&] {
        Controller opened = open();
        if (opened) held->controller.emplace(std::move(opened));
      });
      if (!held->controller) {
        held->loops.main([held] {
          if (const auto deliver = held->deliver) held->Try("draw", [&] { deliver(nullptr); });
        });
        return;
      }
      held->Try("listen", [&] {
        held->subscription = std::make_unique<Subscription>(
            held->controller->addListener([weak = std::weak_ptr<Held>(held)](auto&&...) {
              if (const std::shared_ptr<Held> living = weak.lock()) Heard(living);
            }));
      });
      if (shown) held->Start();
      Heard(held);
    }

    // The controller changed: on whatever thread the sdk calls from.
    static void Heard(const std::shared_ptr<Held>& held) {
      {
        std::scoped_lock lock(held->stateLock);
        if (held->reading || !held->drawing) {
          held->changed = true;
          return;
        }
        held->reading = true;
      }
      held->loops.worker([held] { Read(held); });
    }

    static void SetDrawing(const std::shared_ptr<Held>& held, bool drawing) {
      {
        std::scoped_lock lock(held->stateLock);
        held->drawing = drawing;
        if (!drawing || held->reading || !held->changed) return;
        held->reading = true;
      }
      held->loops.worker([held] { Read(held); });
    }

    static void Read(const std::shared_ptr<Held>& held) {
      {
        std::scoped_lock lock(held->stateLock);
        // cleared before the read: a change from here on reads again
        held->changed = false;
      }
      SnapshotPtr snapshot;
      if (held->controller) {
        held->Try("read", [&] {
          std::optional<Snapshot> read = ReadSince(*held->controller, held->drawnVersion);
          if (read) snapshot = std::make_shared<const Snapshot>(*std::move(read));
        });
      }
      if (!snapshot) {
        ReadEnded(held);
        return;
      }
      held->loops.main([held, snapshot] {
        const auto deliver = held->deliver;
        if (!deliver) return;
        if (held->drawnVersion < snapshot->version) {
          held->drawnVersion = snapshot->version;
          bool drew = false;
          held->Try("draw", [&] {
            deliver(snapshot);
            drew = true;
          });
          // the page may not have taken what changed: the next read has all of it
          if (!drew) held->drawnVersion = 0;
        }
        ReadEnded(held);
      });
    }

    static std::optional<Snapshot> ReadSince(const Controller& controller, int64_t version) {
      if constexpr (requires { controller.getSnapshotSince(version); }) {
        return controller.getSnapshotSince(version);
      } else {
        return controller.getSnapshot();
      }
    }

    static void ReadEnded(const std::shared_ptr<Held>& held) {
      {
        std::scoped_lock lock(held->stateLock);
        if (!held->changed || !held->drawing) {
          held->reading = false;
          return;
        }
      }
      held->loops.worker([held] { Read(held); });
    }
  };

  const Loops loops_;
  const std::function<void(const SnapshotPtr&)> onSnapshot_;
  const std::function<void(const Controller&)> beforeStart_;
  std::shared_ptr<Held> held_;
  SnapshotPtr snapshot_;
  bool shown_ = true;
  bool drawing_ = true;
};

}  // namespace urnw::sidecar
