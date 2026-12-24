// A run's thread (T1), or a session's of another device (T9), however long it is: only
// the rows in view have elements, a word that comes is written into the one row it
// belongs to, older rows come in above without moving the one being read, and the
// newest is followed only while the person is at it (Kit/WindowedList.h). What a
// snapshot draws again is ThreadRows.h's to say.
//
//   thread_ = std::make_unique<ThreadList>(name, asks, links);
//   thread_->Show(snapshot.list, snapshot.rows, snapshot.texts);
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/ThreadRows.h"
#include "Sidecar/Areas/Bot/ThreadViews.h"
#include "Sidecar/Kit/WindowedList.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

class ThreadList : private Lives {
 public:
  struct Asks {
    std::function<void()> loadOlder;
    std::function<void()> loadNewer;
    // the person came to the newest row, or left it
    std::function<void(bool atNewest)> atNewest;
    // the way back to it was pressed: the controller may hold older rows alone
    std::function<void()> goToNewest;
  };

  // `name` says what the list is to a screen reader. `links.fold`, `hasCall` and `call` are
  // this list's own.
  ThreadList(const hstring& name, Asks asks, ThreadLinks links);
  ThreadList(const ThreadList&) = delete;
  ThreadList& operator=(const ThreadList&) = delete;

  kit::FrameworkElement root() const { return root_; }

  // A snapshot's list, with what changed of its rows and their texts.
  void Show(const std::optional<urnet::SidecarListWindow>& list,
            const std::optional<urnet::SidecarThreadRowList>& rows,
            const std::optional<urnet::SidecarTextEditList>& texts);
  // What stands over the rows and scrolls with them.
  void ShowHead(std::vector<kit::Item> items) { list_->ShowHead(std::move(items)); }
  // Drops every row and its text: they are of another session, or another person.
  void Clear();
  // Something the rows show that is in no row changed, such as a disclosure's words.
  void Redraw() { list_->RedrawRows(); }
  void RedrawRow(const std::string& key) { list_->RedrawRow(key); }
  void GoToNewest() { list_->GoToNewest(); }

  size_t count() const { return rows_.rows().size(); }
  // How many times a row was drawn, for the preview that shows how little a word draws.
  int64_t drawnCount() const { return drawnCount_; }

 private:
  void Fold(const std::string& key);
  // The key of the row with this call's card, "" while there is none.
  std::string RowOfCall(const std::string& callId) const;
  void ShowNewest();

  const Asks asks_;
  ThreadLinks links_;
  ThreadRows<ThreadRow> rows_;
  // the rows the person unfolded
  std::set<std::string> open_;
  int64_t drawnCount_ = 0;
  bool atNewest_ = true;
  std::shared_ptr<kit::WindowedList> list_;
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  winrt::Microsoft::UI::Xaml::Controls::Button newest_;
};

}  // namespace urnw::sidecar::bot
