// What is typed for one more of a list, such as a path or an address: it stays in its field
// until the list took it.
//
// No WinRT: app/tools/sidecar-core-tests.cpp runs it on Linux.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

namespace urnw::sidecar {

class OneMore {
 public:
  // What the person typed since. What was asked for before that is not this any more.
  void Type(std::string text) {
    typed_ = std::move(text);
    asked_ = false;
  }
  // It was asked for. False where there is nothing to ask for.
  bool Ask() {
    asked_ = !empty();
    return asked_;
  }
  // The list holds so many now. More than before, once it was asked for, and it was taken.
  // The list can get longer or shorter by itself, or as another one is removed: then the
  // person is still typing.
  void Held(size_t count) {
    const bool more = std::exchange(held_, count) < count;
    if (!asked_ || !more) return;
    asked_ = false;
    typed_.clear();
    ++fill_;
  }

  const std::string& typed() const { return typed_; }
  bool empty() const { return typed_.find_first_not_of(" \t\r\n") == std::string::npos; }
  // moves when the field is to show typed() in place of what is in it
  int64_t fill() const { return fill_; }

 private:
  std::string typed_;
  bool asked_ = false;
  size_t held_ = 0;
  int64_t fill_ = 1;
};

}  // namespace urnw::sidecar
