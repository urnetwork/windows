// The views of a changing list of parts, each under its key. A part that is still
// there keeps its view, so a refresh moves no focus, no scroll and no reader; only
// what came or went is made or dropped.
//
// Pure and header-only: tools/sidecar-core-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstddef>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace urnw::sidecar {

template <class View>
class KeyedViews {
 public:
  struct Entry {
    std::string key;
    View view;
  };

  const std::vector<Entry>& entries() const { return entries_; }

  View* Find(const std::string& key) {
    for (Entry& entry : entries_) {
      if (entry.key == key) return &entry.view;
    }
    return nullptr;
  }

  View& ViewAt(size_t index) { return entries_[index].view; }

  // Brings the views to `parts`, in order. `keyOf` names a part, and two of one
  // name are told apart by their order. `make` makes a part's view, `insert` puts
  // one at an index of the container and `remove` takes the one at an index out:
  // a view that moved is taken out and put back.
  template <class Part, class KeyOf, class Make, class Insert, class Remove>
  void Show(const std::vector<Part>& parts, KeyOf keyOf, Make make, Insert insert, Remove remove) {
    std::unordered_set<std::string> wanted;
    for (const Part& part : parts) wanted.insert(keyOf(part));
    for (size_t i = entries_.size(); 0 < i; --i) {
      if (wanted.contains(entries_[i - 1].key)) continue;
      remove(i - 1);
      entries_.erase(At(i - 1));
    }
    std::unordered_set<std::string> held;
    for (const Entry& entry : entries_) held.insert(entry.key);
    for (size_t i = 0; i < parts.size(); ++i) {
      const std::string key = keyOf(parts[i]);
      if (i < entries_.size() && entries_[i].key == key) continue;
      size_t at = entries_.size();
      if (held.contains(key)) {
        at = i;
        while (at < entries_.size() && entries_[at].key != key) ++at;
      }
      if (at < entries_.size()) {
        Entry moved = std::move(entries_[at]);
        remove(at);
        entries_.erase(At(at));
        insert(i, moved.view);
        entries_.insert(At(i), std::move(moved));
      } else {
        Entry made{key, make(parts[i])};
        insert(i, made.view);
        entries_.insert(At(i), std::move(made));
      }
    }
    while (parts.size() < entries_.size()) {
      remove(entries_.size() - 1);
      entries_.pop_back();
    }
  }

 private:
  auto At(size_t index) { return entries_.begin() + static_cast<std::ptrdiff_t>(index); }

  std::vector<Entry> entries_;
};

}  // namespace urnw::sidecar
