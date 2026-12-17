// What a session's device last said of one thing (its transport delay, its
// client limit hold), as the app may show it: only while the device remote is
// connected, and never a reading from before the remote last came or went. The
// DeviceRemote answers a read from its cache while the service is out of reach,
// so a reading kept across the gap, or read in it, may have stopped being true.
// The sync that reconnects the remote replays the current one, and the feed's
// owner reads it again.
//
// A push is newer than any read that was taken before it, so a read says which
// revision it was taken at and loses to whatever came since. Everything names
// the session it belongs to, and a session that ended or was replaced changes
// nothing.
//
// Pure standard C++ (tools/remote-feed-tests.cpp). Not thread safe: SdkHost
// keeps each feed behind a lock of its own.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <optional>
#include <utility>

namespace urnw {

template <class Reading>
class RemoteFeed {
 public:
  // A session's feed begins, with nothing known and the remote not connected;
  // 0 ends the last one's.
  void Begin(std::uint64_t generation) {
    generation_ = generation;
    remote_ = false;
    reading_.reset();
    ++revision_;
  }

  // The device's push. False for a session that is not this one.
  bool Note(std::uint64_t generation, Reading reading) {
    if (!Of(generation)) return false;
    reading_ = std::move(reading);
    ++revision_;
    return true;
  }

  // The remote came or went: what was said before it is not said now. True as
  // it comes back, when the owner reads again.
  bool NoteRemote(std::uint64_t generation, bool connected) {
    if (!Of(generation) || connected == remote_) return false;
    remote_ = connected;
    if (!connected) reading_.reset();
    ++revision_;
    return connected;
  }

  // A read's answer, taken at `revision`. False when it is older than what the
  // feed holds, or was taken with the remote down.
  bool NoteRead(std::uint64_t generation, std::uint64_t revision, Reading reading) {
    if (!Of(generation) || !remote_ || revision != revision_) return false;
    reading_ = std::move(reading);
    return true;
  }

  std::uint64_t Generation() const { return generation_; }
  std::uint64_t Revision() const { return revision_; }

  // What may be shown; nullopt while the remote is down or nothing is known.
  std::optional<Reading> Current() const { return remote_ ? reading_ : std::nullopt; }

 private:
  bool Of(std::uint64_t generation) const { return generation != 0 && generation == generation_; }

  // the session the feed belongs to; 0: none
  std::uint64_t generation_ = 0;
  // moved by every push and every change of the remote or the session
  std::uint64_t revision_ = 0;
  bool remote_ = false;
  std::optional<Reading> reading_;
};

}  // namespace urnw
