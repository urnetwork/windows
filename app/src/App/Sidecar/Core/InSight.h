// The screens on show: a page, or a list with a page beside it.
//
// A screen has left when neither place has it any more, and only then are its
// controllers stopped. One that a wider or narrower window takes from one place to the
// other goes on: a stop clears what a page shows only once, such as a new key, and the
// reads of a draft.
//
// UI thread only. Header-only: tools/sidecar-core-tests.cpp runs it over the holder.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>
#include <utility>

namespace urnw::sidecar {

template <class Screen>
class InSight {
 public:
  using ScreenPtr = std::shared_ptr<Screen>;

  // The one beside the page; null for none.
  const ScreenPtr& list() const { return list_; }
  const ScreenPtr& page() const { return page_; }

  // `shown`: the window shows.
  void Show(ScreenPtr list, ScreenPtr page, bool shown) {
    for (const ScreenPtr& before : {list_, page_}) {
      if (before && before != list && before != page) before->SetShown(false);
    }
    list_ = std::move(list);
    page_ = std::move(page);
    SetShown(shown);
  }

  // The window came to show, or went from sight.
  void SetShown(bool shown) const {
    for (const ScreenPtr& now : {list_, page_}) {
      if (now) now->SetShown(shown);
    }
  }

 private:
  ScreenPtr list_;
  ScreenPtr page_;
};

}  // namespace urnw::sidecar
