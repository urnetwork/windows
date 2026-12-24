// The one way a sidecar screen shows a read: from the sdk's read state (every
// controller's Read: its state, whether what is held is old, and whether a retry
// helps) to which body takes the content's place, and in which words. The state
// is the controller's decision. Here it only finds its words, and one this app
// does not know reads as unavailable, never as empty.
//
// A screen gives the words that name its own content (ReadWords); the rest have a
// common line. The names are the Linux app's (sidecar/ReadState.hpp).
//
// Pure and header-only: tools/sidecar-core-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>

namespace urnw::sidecar {

// A screen's own words, in the person's language. An empty one takes the common
// line, except `empty` and `failed`, which only the screen can say.
struct ReadWords {
  // "No sessions yet. Start a new one on this device."
  std::wstring empty;
  // "Sessions couldn't be read."
  std::wstring failed;
  std::wstring unavailable;
  // who can: "Only an admin can see this"
  std::wstring notAllowed;
  std::wstring locked;
  // why the person's storage can't be used now, "" where that isn't it. It is said in place
  // of `failed` and `unavailable`, and no screen gives it (Screen.h's ViewOfRead)
  std::wstring storage = {};
};

enum class ReadBody { Loading, Content, Message };

// Why content kept from an earlier read is old.
enum class Staleness { None, Offline, RefreshFailed };

struct ReadView {
  ReadBody body = ReadBody::Loading;
  // of ReadBody::Message
  std::wstring message;
  bool canRetry = false;
  Staleness stale = Staleness::None;
  // when the content is from; 0 where that is not known
  int64_t updatedAtMillis = 0;

  bool operator==(const ReadView&) const = default;
};

// `Read` is the sdk's SidecarReadState. `unavailableLine` and `lockedLine` are the
// common words.
template <class Read>
ReadView ReadViewOf(const Read& read, const ReadWords& words, const std::wstring& unavailableLine,
                    const std::wstring& lockedLine) {
  const auto orElse = [](const std::wstring& own, const std::wstring& common) {
    return own.empty() ? common : own;
  };
  ReadView view;
  view.canRetry = read.can_retry;
  view.updatedAtMillis = read.updated_at_millis;
  if (read.stale == "offline") view.stale = Staleness::Offline;
  if (read.stale == "refresh_failed") view.stale = Staleness::RefreshFailed;
  if (read.state == "loading") return view;
  if (read.state == "content") {
    view.body = ReadBody::Content;
    return view;
  }
  view.body = ReadBody::Message;
  if (read.state == "empty") {
    view.message = words.empty;
  } else if (read.state == "failed") {
    view.message = orElse(words.storage, words.failed);
  } else if (read.state == "locked") {
    view.message = orElse(words.locked, lockedLine);
  } else if (read.state == "not_allowed") {
    view.message = orElse(words.notAllowed, unavailableLine);
  } else {
    view.message = orElse(words.storage, orElse(words.unavailable, unavailableLine));
  }
  return view;
}

}  // namespace urnw::sidecar
