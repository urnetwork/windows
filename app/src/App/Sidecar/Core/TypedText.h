// What a field shows whose text a controller holds too. The person's letters go there and
// come back in a later snapshot, while they type on: those are theirs already. Only a text
// that the controller chose by itself takes the place of what stands in the field.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace urnw::sidecar {

class TypedText {
 public:
  // The person typed it, and it is on its way to the controller.
  void Typed(std::string text) {
    text_ = text;
    sent_.push_back(std::move(text));
  }
  // The controller's, of a snapshot.
  void Take(const std::string& text) {
    if (text == known_) return;
    known_ = text;
    if (const auto sent = std::find(sent_.begin(), sent_.end(), text); sent != sent_.end()) {
      sent_.erase(sent_.begin(), sent + 1);
      return;
    }
    sent_.clear();
    text_ = text;
    ++fill_;
  }
  // Another form: nothing of the last one stands in it.
  void Clear() {
    sent_.clear();
    known_.clear();
    text_.clear();
    ++fill_;
  }
  const std::string& text() const { return text_; }
  // moves when the field has to take text()
  int64_t fill() const { return fill_; }

 private:
  std::string text_;
  // the controller's last, and what was typed after it, the oldest first
  std::string known_;
  std::vector<std::string> sent_;
  int64_t fill_ = 0;
};

}  // namespace urnw::sidecar
