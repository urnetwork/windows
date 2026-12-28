// A screen that draws one of the sdk's controllers, and one that draws a
// controller's list under a head. As Screen's, plain values in and no rule about
// the product. The names are the Linux app's (sidecar/Page.hpp).
//
//   class PairScreen final : public ListScreen<urnet::SidecarStoragePairingViewController,
//                                              urnet::SidecarStoragePairingSnapshot,
//                                              urnet::SidecarStoragePairingRow> {
//    public:
//     explicit PairScreen(const ScreenContext& context);  // its draws, then Open(...)
//    protected:
//     void Draw(const urnet::SidecarStoragePairingSnapshot* snapshot) override;
//   };
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Shell/RowList.h"
#include "Sidecar/Shell/Screen.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar {

// The values of one of the sdk's lists, which are absent where they are empty.
template <class T>
const std::vector<T>& ValuesOf(const std::optional<std::vector<T>>& list) {
  static const std::vector<T> none;
  return list ? *list : none;
}

// All that a part of a snapshot says, as one text: which request a button agrees to
// (Shell/ReadThrough.h). A field that a later sdk adds counts from the start. `but` names
// what isn't asked: what the person sets on it, and how the act goes.
template <class Part>
std::string AskedBy(const Part& part, std::initializer_list<const char*> but = {}) {
  nlohmann::json asked = part;
  for (const char* name : but) asked.erase(name);
  return asked.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

// One sentence on a card, with what may be done about it: what came of an act, or
// what can't be done now.
inline kit::Item MessageItem(std::string key, const kit::hstring& text, std::optional<kit::Action> action = {}) {
  kit::Read read{.action = std::move(action), .inCard = true};
  read.view.body = ReadBody::Message;
  read.view.message = std::wstring(text);
  return {.key = std::move(key), .part = std::move(read)};
}

// On top of Storage while nothing brings back what is on the person's only device, and of
// Burner where a recovery code would. `warning` is the sdk's SidecarShellWarning*.
// `devices` leads to the person's devices, for a storage in an enclave that this device alone
// can unlock: no code opens that one.
inline void AddOnlyDevice(std::vector<kit::Item>& items, const std::string& warning, std::function<void()> createCode,
                          std::function<void()> devices = {}) {
  if (warning == urnet::SidecarShellWarningOnlyDevice) {
    kit::Action create{.label = pages::Loc("recovery_code_create"), .run = std::move(createCode)};
    items.push_back(MessageItem("only-device", pages::Loc("only_device_hosted"), std::move(create)));
  } else if (warning == urnet::SidecarShellWarningOnlyStore) {
    items.push_back(MessageItem("only-device", pages::Loc("only_device_store_computer")));
  } else if (warning == urnet::SidecarShellWarningOnlyEnclave && devices) {
    kit::Action open{.label = pages::Loc("other_device_title"), .run = std::move(devices)};
    items.push_back(MessageItem("only-device", pages::Loc("only_device_enclave"), std::move(open)));
  }
}

// A sign-in whose page the person's own browser has. Nobody can tell that its window was
// closed, so the page here says that it waits, and `again` opens the same page once more.
inline kit::Action OpenSignInPageAgain(std::function<void()> again) {
  return {.label = pages::Loc("sign_in_open_page_again"), .run = std::move(again), .plain = true};
}
inline kit::Item SignInPageItem(std::function<void()> again) {
  return MessageItem("sign-in-page", pages::Loc("sign_in_finish_in_browser"), OpenSignInPageAgain(std::move(again)));
}

template <class Controller, class Snapshot>
class ControllerScreen : public Screen {
 public:
  using Screen::Screen;

  // Draws a snapshot written in a preview, with no controller behind it.
  void ShowSample(const Snapshot& sample) {
    sample_ = true;
    ShowsWithoutSidecar();
    Draw(&sample);
  }

 protected:
  using Opener = std::function<Controller(const urnet::Sidecar&, const urnet::Api&)>;

  // Each snapshot, or null where there is no controller to be had.
  virtual void Draw(const Snapshot* snapshot) = 0;

  // Once, when the screen is made.
  void Open(Opener open, std::function<void(const Controller&)> beforeStart = {}) {
    holder_ = &Hold<Controller, Snapshot>(
        std::move(open), [this](const Snapshot* snapshot) { DrawHeld(snapshot); }, std::move(beforeStart));
  }
  // The same for a controller that is on the sidecar, and on the Api where there is none:
  // its page is there in either case.
  void OpenAnywhere(Opener open, std::function<Controller(const urnet::Api&)> openAlone,
                    std::function<void(const Controller&)> beforeStart = {}) {
    this->ShowsWithoutSidecar();
    holder_ = &this->template HoldAnywhere<Controller, Snapshot>(
        std::move(open), std::move(openAlone), [this](const Snapshot* snapshot) { DrawHeld(snapshot); },
        std::move(beforeStart));
  }
  // The same for a controller of the sign-in alone: its page is there without a sidecar.
  void OpenWithoutSidecar(std::function<Controller(const urnet::Api&)> open) {
    this->ShowsWithoutSidecar();
    holder_ = &this->template HoldWithoutSidecar<Controller, Snapshot>(
        std::move(open), [this](const Snapshot* snapshot) { DrawHeld(snapshot); });
  }
  // The same for a page that is there with nobody signed in: `open` finds what it opens on.
  void OpenAlone(std::function<Controller()> open) {
    this->ShowsWithoutSidecar();
    holder_ = &this->template HoldAlone<Controller, Snapshot>(
        std::move(open), [this](const Snapshot* snapshot) { DrawHeld(snapshot); });
  }
  // The same for a controller of the daemon's, as on a computer whose keys are lost.
  void OpenFromDaemon(std::function<Controller(const urnet::SidecarDaemon&)> open,
                      std::function<void(const Controller&)> beforeStart = {}) {
    this->ShowsWithoutSidecar();
    holder_ = &this->template HoldFromDaemon<Controller, Snapshot>(
        std::move(open), [this](const Snapshot* snapshot) { DrawHeld(snapshot); }, std::move(beforeStart));
  }
  void Act(std::function<void(const Controller&)> action) {
    if (holder_) holder_->Act(std::move(action));
  }
  // Asks the controller for a value, which `then` gets on the UI thread while this
  // screen is there.
  template <class Value>
  void Query(std::function<Value(const Controller&)> ask, std::function<void(const Value&)> then) {
    Act([ask = std::move(ask), then = std::move(then), main = main_,
         weak = this->weak_from_this()](const Controller& controller) {
      main([value = ask(controller), then, weak] {
        if (weak.lock()) then(value);
      });
    });
  }

  // What the read shows in the content's place or beside it, with Retry.
  kit::Item ReadItem(const Snapshot* snapshot, const ReadWords& words, std::optional<kit::Action> empty = {}) {
    using Read = std::decay_t<decltype(*std::declval<Snapshot>().read)>;
    return PartReadItem("read", snapshot ? snapshot->read : std::optional<Read>{}, words, std::move(empty));
  }
  // The same of one part of the page, which has a read of its own.
  template <class Read>
  kit::Item PartReadItem(std::string key, const std::optional<Read>& read, const ReadWords& words,
                         std::optional<kit::Action> empty = {}) {
    return {.key = std::move(key),
            .part = kit::Read{
                .view = ViewOf(read, words), .action = std::move(empty), .retry = [this] { Refresh(); }}};
  }
  // Whether what the page is about is there to draw, new or kept from before.
  static bool HasContent(const Snapshot& snapshot) {
    return snapshot.read && snapshot.read->state == urnet::SidecarReadContent;
  }
  void Refresh() {
    Act([](const Controller& controller) {
      if constexpr (requires { controller.refresh(); }) {
        controller.refresh();
      } else if constexpr (requires { controller.retry(); }) {
        controller.retry();
      }
    });
  }

 private:
  // A page that needs no sidecar opens its controller in a preview too, where nobody is
  // signed in: what that says would take the sample's place.
  void DrawHeld(const Snapshot* snapshot) {
    if (!sample_) Draw(snapshot);
  }

  const Post main_ = host().MakeLoops().main;
  ControllerHolder<Controller, Snapshot>* holder_ = nullptr;
  bool sample_ = false;
};

template <class Controller, class Snapshot, class RowT>
class ListScreen : public ControllerScreen<Controller, Snapshot> {
 public:
  using Draws = typename RowList<RowT>::Draws;
  using Asks = typename RowList<RowT>::Asks;

  // `failedLine` stands where rows at an edge couldn't be read.
  ListScreen(const ScreenContext& context, const kit::hstring& title, const kit::hstring& failedLine, Draws draws,
             Asks asks = {})
      : ControllerScreen<Controller, Snapshot>(context, title),
        list_(title, failedLine, std::move(draws), WithLoads(std::move(asks))) {
    this->SetBody(list_.root());
  }

 protected:
  RowList<RowT>& list() { return list_; }
  void Mark(const std::string& rowKey) override { list_.Mark(rowKey); }

  // The head's parts, among them ReadItem, and the snapshot's rows.
  void ShowList(const Snapshot* snapshot, std::vector<kit::Item> head) {
    list_.ShowHead(std::move(head));
    if (snapshot) list_.Show(snapshot->list, snapshot->rows);
  }

 private:
  Asks WithLoads(Asks asks) {
    // a list that isn't in the order of time says more and earlier for the same ends
    asks.loadOlder = [this] {
      this->Act([](const Controller& c) {
        if constexpr (requires { c.loadOlder(); }) {
          c.loadOlder();
        } else {
          c.loadMore();
        }
      });
    };
    asks.loadNewer = [this] {
      this->Act([](const Controller& c) {
        if constexpr (requires { c.loadNewer(); }) {
          c.loadNewer();
        } else {
          c.loadEarlier();
        }
      });
    };
    return asks;
  }

  RowList<RowT> list_;
};

// ---- making them ---------------------------------------------------------------

template <class Made>
Areas::Factory MakesScreen() {
  return [](const ScreenContext& context) { return std::make_shared<Made>(context); };
}

// `Made` with a snapshot written in a preview.
template <class Made, class Snapshot>
Areas::Factory MakesSample(Snapshot sample) {
  return [sample = std::move(sample)](const ScreenContext& context) {
    auto screen = std::make_shared<Made>(context);
    screen->ShowSample(sample);
    return screen;
  };
}

// The read of a sample: its state, and whether it is old or can be asked again.
inline urnet::SidecarReadState SampleRead(const char* state, const char* stale = "none", bool canRetry = false) {
  urnet::SidecarReadState read;
  read.state = state;
  read.stale = stale;
  read.can_retry = canRetry;
  if (std::string_view(stale) != "none") read.updated_at_millis = 1'766'000'000'000;
  return read;
}

// The list of a sample: every row at once.
template <class Rows>
void SampleRows(std::optional<urnet::SidecarListWindow>& list, std::optional<Rows>& held, Rows rows) {
  list = urnet::SidecarListWindow{};
  list->reset = true;
  list->count = list->total_count = static_cast<int64_t>(rows.size());
  urnet::SidecarListEditList edits(1);
  edits[0].added = static_cast<int64_t>(rows.size());
  list->edits = std::move(edits);
  held = std::move(rows);
}

}  // namespace urnw::sidecar
