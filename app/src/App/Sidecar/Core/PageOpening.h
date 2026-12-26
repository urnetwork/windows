// A sign-in's page on its way to the person's browser. The sdk asks for it on a thread of
// its own and wants to know whether anything opened; the app's launcher runs on the UI
// thread and answers later. The address is the person's sign-in: it is in no log.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>

#include "Sidecar/Core/Posting.h"

namespace urnw::sidecar {

// The longest address that a browser gets whole: Chromium refuses more than 2,048
// characters from another program (BridgeTrampoline.h).
inline constexpr size_t kPageAddressLimit = 2000;

// Whether a browser may be sent to `address`: https, on a host, with nobody's name in it
// and nothing that a browser reads as something else.
inline bool IsPageAddress(std::string_view address) {
  constexpr std::string_view kHttps = "https://";
  if (address.size() <= kHttps.size() || kPageAddressLimit < address.size()) return false;
  for (size_t i = 0; i < kHttps.size(); ++i) {
    const char letter = address[i];
    if ((('A' <= letter && letter <= 'Z') ? static_cast<char>(letter - 'A' + 'a') : letter) != kHttps[i]) return false;
  }
  for (const char letter : address) {
    const auto code = static_cast<unsigned char>(letter);
    if (code <= 0x20 || code == 0x7f || letter == '\\' || letter == '"') return false;
  }
  const std::string_view rest = address.substr(kHttps.size());
  const std::string_view host = rest.substr(0, rest.find_first_of("/?#"));
  return !host.empty() && host.front() != ':' && host.find('@') == std::string_view::npos;
}

// Opens `address` with `launch`, which runs on the thread of `ui` and calls its second
// argument with whether the browser took it. False where nothing was opened: another kind of
// address, an app that is quitting, a launcher that refused, or a UI thread that didn't come
// to it within `limit`, after which it isn't opened any more. Not on the UI thread.
inline bool OpenPageOn(const Post& ui, const std::string& address, std::chrono::milliseconds limit,
                       std::function<void(const std::string& address, std::function<void(bool opened)> done)> launch) {
  if (!ui || !launch || !IsPageAddress(address)) return false;
  struct Opening {
    std::mutex lock;
    std::condition_variable changed;
    bool begun = false;
    bool given_up = false;
    bool ended = false;
    bool opened = false;
  };
  const auto opening = std::make_shared<Opening>();
  const bool queued = ui([opening, address, launch = std::move(launch)] {
    {
      std::scoped_lock lock(opening->lock);
      if (opening->given_up) return;
      opening->begun = true;
    }
    launch(address, [opening](bool opened) {
      std::scoped_lock lock(opening->lock);
      opening->ended = true;
      opening->opened = opened;
      opening->changed.notify_all();
    });
  });
  if (!queued) return false;
  std::unique_lock lock(opening->lock);
  if (opening->changed.wait_for(lock, limit, [&opening] { return opening->ended; })) return opening->opened;
  opening->given_up = true;
  // the browser has it, and is only slow to say so
  return opening->begun;
}

}  // namespace urnw::sidecar
