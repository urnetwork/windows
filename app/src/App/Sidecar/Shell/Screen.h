// The frame of every sidecar screen: the kit's page with its title and Back, one
// scrolling column, and its controller. A screen says its words and draws each
// snapshot; it opens no thread, keeps no handle and writes no size:
//
//   class StorageScreen final : public Screen {
//    public:
//     explicit StorageScreen(const ScreenContext& context)
//         : Screen(context, Loc("account_storage")) {
//       storage_ = &Hold<urnet::SidecarStorageViewController, urnet::SidecarStorageSnapshot>(
//           [](const urnet::Sidecar& sidecar, const urnet::Api& api) {
//             return sidecar.openStorageViewController(api);
//           },
//           [this](const urnet::SidecarStorageSnapshot* snapshot) { Draw(snapshot); });
//     }
//   };
//
// Hold ties a controller to the screen: open while there is a sidecar, stopped
// while the screen is out of sight, opened again for another sidecar, closed with
// the screen. Where there is no sidecar the screen shows one line in the content's
// place, why, and the one thing that helps; a screen adds none of that. The Linux
// app's sidecar/Screen.hpp has the same calls.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Localization.h"
#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Core/ReadState.h"
#include "Sidecar/Host/SidecarHost.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Areas.h"

namespace urnw::sidecar {

// The person's time zone, for a controller that groups by day. On any thread.
struct Zone {
  // IANA's, as in "Europe/Berlin"
  std::string name;
  int64_t offsetSeconds = 0;
};
Zone LocalZone();

class Screen : public std::enable_shared_from_this<Screen> {
 public:
  Screen(const ScreenContext& context, const kit::hstring& title);
  virtual ~Screen();

  Screen(const Screen&) = delete;
  Screen& operator=(const Screen&) = delete;

  // ---- the shell's ----
  kit::FrameworkElement root() const { return page_.root(); }
  // Whether Back leads anywhere: not beside the list it was opened from.
  void SetCanGoBack(bool can);
  // Back, where a page of the screen's own is open over its first: asks to close it
  // and answers true. False where Back is the shell's.
  bool GoBack();
  // In sight, in a window that shows.
  void SetShown(bool shown);
  // The host's state, its sidecar or the shell's snapshot changed.
  void OnHost();
  // It was opened: the keyboard and a screen reader start here.
  void TakeFocus() { page_.FocusTitle(); }
  // On a section's first screen: what was opened from it, beside it or over it, whose
  // row it marks. It stays that while another screen is open over that one.
  virtual void OnDetail(const std::optional<Route>& detail) { (void)detail; }
  // Back closed `closed`: the row it was opened from takes the focus. A row's key is
  // the route's argument, or its screen where that is empty.
  virtual bool FocusRow(const Route& closed);

 protected:
  const ScreenContext& context() const { return context_; }
  const Route& route() const { return context_.route; }
  SidecarHost& host() const { return context_.host; }

  // ---- its parts ----
  // Its action, menu and foot, which are the screen's whichever of its pages shows.
  kit::Page& page() { return page_; }
  // The first page's.
  void SetTitle(const kit::hstring& title);
  // The column, from top to bottom.
  void Show(std::vector<kit::Item> items) { column_->Show(std::move(items)); }
  // A body that scrolls itself, a WindowedList's root, in the column's place.
  void SetBody(const kit::FrameworkElement& body);
  // A page of the screen's own over its first: a row's detail or a step, which the
  // same controller holds. The first keeps its scroll, and the focus comes back to
  // the row it left. `back` asks for the page's end, and the snapshot that follows
  // calls CloseInner. `body` is one that scrolls itself; without one the page is a
  // column, drawn with ShowInner. Again while it is open sets the title and Back.
  void OpenInner(const kit::hstring& title, std::function<void()> back,
                 const kit::FrameworkElement& body = nullptr);
  void ShowInner(std::vector<kit::Item> items);
  void CloseInner();
  // For a screen that draws from host().shell().
  virtual void OnShell() {}
  // It reads nothing of the sidecar, so it shows without one.
  void ShowsWithoutSidecar();
  // Asks before what can't be undone. The screen may be gone by the answer, and
  // then nothing runs.
  void Ask(kit::Question question);
  // Copies, and says "Copied!": Windows itself says nothing.
  void Copy(const kit::hstring& text, bool secret = false);

  // ---- its data ----
  // `open` gets the sidecar and the signed-in member's Api, off the UI thread. `draw`
  // gets each snapshot, or null where there is no controller to be had. `beforeStart`
  // runs off the UI thread each time the screen comes into sight, for what a
  // controller is told anew, as for LocalZone().
  template <class Controller, class Snapshot>
  ControllerHolder<Controller, Snapshot>& Hold(
      std::function<Controller(const urnet::Sidecar&, const urnet::Api&)> open,
      std::function<void(const Snapshot*)> draw, std::function<void(const Controller&)> beforeStart = {}) {
    auto held = std::make_unique<Held<Controller, Snapshot>>(host().MakeLoops(), std::move(open),
                                                             std::move(draw), std::move(beforeStart));
    ControllerHolder<Controller, Snapshot>& holder = held->holder;
    held->SetShown(shown_);
    held->Attach(host().attached());
    held_.push_back(std::move(held));
    return holder;
  }
  // For a controller that is there without a sidecar: `open` gets the Api alone, and
  // the controller's attachSidecar is told of the sidecar as it comes and goes.
  template <class Controller, class Snapshot>
  ControllerHolder<Controller, Snapshot>& HoldWithoutSidecar(std::function<Controller(const urnet::Api&)> open,
                                                             std::function<void(const Snapshot*)> draw) {
    auto held = std::make_unique<HeldWithoutSidecar<Controller, Snapshot>>(host().MakeLoops(), std::move(draw));
    ControllerHolder<Controller, Snapshot>& holder = held->holder;
    holder.SetShown(shown_);
    holder.Open([openApi = host().ApiOpener(), open = std::move(open)] {
      const urnet::Api api = openApi();
      return api ? open(api) : Controller{};
    });
    held->Attach(host().attached());
    held_.push_back(std::move(held));
    return holder;
  }
  // What a snapshot's `read` shows in the content's place, or beside it.
  template <class Read>
  static ReadView ViewOf(const std::optional<Read>& read, const ReadWords& words) {
    return ReadViewOf(read ? *read : Read{}, words, Localized("sidecar_state_unavailable"),
                      Localized("sidecar_state_locked"));
  }

 private:
  struct HeldBase {
    virtual ~HeldBase() = default;
    virtual void Attach(const std::shared_ptr<const Attached>& attached) = 0;
    virtual void SetShown(bool shown) = 0;
  };
  template <class Controller, class Snapshot>
  struct Held final : HeldBase {
    using Opener = std::function<Controller(const urnet::Sidecar&, const urnet::Api&)>;

    Held(Loops loops, Opener opener, std::function<void(const Snapshot*)> draw,
         std::function<void(const Controller&)> beforeStart)
        : open(std::move(opener)),
          holder(
              std::move(loops),
              [draw = std::move(draw)](const std::shared_ptr<const Snapshot>& snapshot) { draw(snapshot.get()); },
              std::move(beforeStart)) {}
    void Attach(const std::shared_ptr<const Attached>& attached) override {
      if (attached) {
        holder.Open([attached, open = open] { return open(attached->sidecar, *attached->api); });
      } else {
        holder.Close();
      }
    }
    void SetShown(bool shown) override { holder.SetShown(shown); }

    const Opener open;
    ControllerHolder<Controller, Snapshot> holder;
  };

  template <class Controller, class Snapshot>
  struct HeldWithoutSidecar final : HeldBase {
    HeldWithoutSidecar(Loops loops, std::function<void(const Snapshot*)> draw)
        : holder(std::move(loops),
                 [draw = std::move(draw)](const std::shared_ptr<const Snapshot>& snapshot) { draw(snapshot.get()); }) {}
    void Attach(const std::shared_ptr<const Attached>& attached) override {
      holder.Act([attached](const Controller& controller) {
        if (attached) {
          controller.attachSidecar(attached->sidecar);
        } else {
          controller.attachSidecar(urnet::Sidecar{});
        }
      });
    }
    void SetShown(bool shown) override { holder.SetShown(shown); }

    ControllerHolder<Controller, Snapshot> holder;
  };

  void ShowHostState();
  void ShowBack();
  void DropInner();

  const ScreenContext context_;
  kit::Page page_;
  const std::shared_ptr<kit::Column> column_;
  // why there is no sidecar, in the content's place
  const std::shared_ptr<kit::Column> hostState_;
  kit::hstring title_;
  // the first page and the one over it, each in its place while the other shows
  winrt::Microsoft::UI::Xaml::Controls::Grid pages_;
  winrt::Microsoft::UI::Xaml::Controls::Border first_;
  winrt::Microsoft::UI::Xaml::Controls::Border over_;
  // while a page is open over the first
  std::function<void()> closeInner_;
  std::shared_ptr<kit::Column> inner_;
  winrt::weak_ref<winrt::Microsoft::UI::Xaml::Controls::Control> openedFrom_;
  bool canGoBack_ = false;
  bool needsSidecar_ = true;
  bool shown_ = false;
  // the host's, when the controllers were opened
  uint64_t generation_ = 0;
  // last, so the controllers close while what they draw still stands
  std::vector<std::unique_ptr<HeldBase>> held_;
};

// The words for where the daemon stands, and what helps, as a page's body.
// `restart` is asked first: it stops what `ur` runs.
std::vector<kit::Item> HostStateItems(SidecarHost& host, std::function<void()> restart);

}  // namespace urnw::sidecar
