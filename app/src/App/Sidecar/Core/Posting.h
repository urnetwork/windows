// How the sidecar's parts name the thread a piece of work runs on: a Post runs a
// task there, after what is queued there now. The window's is its
// DispatcherQueue, and a spec's is a queue it turns by hand.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>

namespace urnw::sidecar {

using Task = std::function<void()>;

// False once that thread takes no more work, when the task never runs. Safe to
// call from any thread, and for as long as anything holds a copy.
using Post = std::function<bool(Task)>;

}  // namespace urnw::sidecar
