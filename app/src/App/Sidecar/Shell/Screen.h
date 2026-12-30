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
#include "Sidecar/Core/InSight.h"
#include "Sidecar/Core/ReadState.h"
#include "Sidecar/Host/SidecarHost.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar {

class UnlockAsk;

// The person's time zone, for a controller that groups by day. On any thread.
struct Zone {
  // IANA's, as in "Europe/Berlin"
  std::string name;
  int64_t offsetSeconds = 0;
};
Zone LocalZone();

// Copies, and says "Copied!": Windows itself says nothing. False where the clipboard
// refused it, and then nothing says that it was copied.
bool CopyAndSay(const ScreenContext& context, const kit::hstring& text, bool secret = false);
// The same for a window that is no screen and has a clipboard of its own: copy says whether it
// took the text, and say gets the words.
bool CopyAndSay(const std::function<bool()>& copy, const std::function<void(const kit::hstring&)>& say);

// What one of the sdk's reads shows in the content's place, or beside it: in the page's
// words, in the common ones where it has none, and where the person's storage or an older
// `ur` is the reason, in that one's.
template <class Read>
ReadView ViewOfRead(const std::optional<Read>& read, ReadWords words) {
  if constexpr (requires(const Read& it) { it.error_device_name; }) {
    if (read) words.storage = StorageWords(read->error_id, read->error_device_name);
  }
  if constexpr (requires(const Read& it) { it.error_id; }) {
    if (read && read->error_id == urnet::SidecarViewUpdateRequired) words.unavailable = Localized("ur_older_than_app");
  }
  return ReadViewOf(read ? *read : Read{}, words, Localized("sidecar_state_unavailable"),
                    Localized("sidecar_state_locked"));
}

class Screen : public std::enable_shared_from_this<Screen> {
 public:
  Screen(const ScreenContext& context, const kit::hstring& title);
  virtual ~Screen();

  Screen(const Screen&) = delete;
  Screen& operator=(const Screen&) = delete;

  // ---- the shell's ----
  kit::FrameworkElement root() const { return root_; }
  // Whether Back leads anywhere: not beside the list it was opened from.
  void SetCanGoBack(bool can);
  // Back, where a page of the screen's own is open over its first: asks to close it
  // and answers true. False where Back is the shell's.
  bool GoBack();
  // How the window stands that has it in sight, or {} once it has left.
  void SetSight(const Sight& sight);
  // Windows locked the session, was asked for another window or minimized this one. A
  // secret that shows goes from the screen now, and its row has Show. One that can be read
  // only once is kept for that Show, and never asked for again. What a screen has to leave
  // on show, as a field with what the person typed, the shell covers meanwhile.
  virtual void HideSecret() {}
  bool showsSecret() const { return showsSecret_; }
  // The host's state, its sidecar or the shell's snapshot changed.
  void OnHost();
  // It was opened: the keyboard and a screen reader start here.
  void TakeFocus();
  // On a section's first screen: what was opened from it, beside it or over it, whose
  // row it marks. It stays that while another screen is open over that one.
  virtual void OnDetail(const std::optional<Route>& detail) { (void)detail; }
  // It came to stand beside the list it was opened from, or alone.
  virtual void OnCanGoBack() {}
  // Back closed `closed`: the row it was opened from takes the focus. A row's key is
  // the route's argument, or its screen where that is empty.
  virtual bool FocusRow(const Route& closed);

 protected:
  const ScreenContext& context() const { return context_; }
  // False too where the list it was opened from is in view beside it.
  bool canGoBack() const { return canGoBack_; }
  const Route& route() const { return context_.route; }
  SidecarHost& host() const { return context_.host; }

  // ---- its parts ----
  // The first page, with its action, menu and foot.
  kit::Page& page() { return page_; }
  // The one that is open from it (OpenInner), with its own.
  kit::Page& inner() { return *innerPage_; }
  // The first page's.
  void SetTitle(const kit::hstring& title) { page_.SetTitle(title); }
  // The column, from top to bottom.
  void Show(std::vector<kit::Item> items) { column_->Show(std::move(items)); }
  // The keyboard into the item `key` of the column, or of the inner page's, which comes
  // into sight.
  void FocusItem(const std::string& key);
  // A body that scrolls itself, a WindowedList's root, in the column's place.
  void SetBody(const kit::FrameworkElement& body);
  // A page of the screen's own, opened from its first by the row `rowKey`: a detail
  // or a step, which the same controller holds. It stands beside the first where there
  // is room for both, the row marked, and else over it (UI-KIT.md "List beside
  // detail"). That is not the screen's to say, but for InnerBeside, and a change of the
  // window's width moves nothing out of either: the scroll and what is typed stay. The
  // focus comes back to the row it left.
  //
  // `back` asks for the page's end, and the snapshot that follows calls CloseInner.
  // `body` is one that scrolls itself; without one the page is a column, drawn with
  // ShowInner. Again for the same row sets the title and Back; for another row the
  // page starts anew, with none of the last one's fields.
  void OpenInner(const std::string& rowKey, const kit::hstring& title, std::function<void()> back,
                 const kit::FrameworkElement& body = nullptr);
  void ShowInner(std::vector<kit::Item> items);
  void CloseInner();
  // It came into sight, or the window that shows it was minimized, went or is back.
  virtual void OnSight(const Sight& sight) { (void)sight; }
  // Whether an inner page stands beside the first where there is room. False for an
  // editor, which takes the whole width. It stays the same while one is open.
  virtual bool InnerBeside() const { return true; }
  // Back would leave the screen: true where it asks the person first, and leaves by itself
  // once they say so.
  virtual bool AsksToLeave() { return false; }
  // Marks the first page's row whose page is open, "" for none.
  virtual void Mark(const std::string& rowKey) { column_->Mark(rowKey); }
  // For a screen that draws from host().shell().
  virtual void OnShell() {}
  // The sidecar goes, or is another now: what is asked of a controller here comes before
  // it closes.
  virtual void OnLeavingSidecar() {}
  // What stands at the page's foot while there is no sidecar, under why, as Support's
  // form. Its own size: an empty one takes no room.
  void SetHostFoot(const kit::FrameworkElement& foot);
  // It reads nothing of the sidecar, so it shows without one.
  void ShowsWithoutSidecar();
  // The page of a computer that isn't in the person's network yet: it shows where every
  // other one says that, with the way to this one.
  void ShowsBeforeNetwork();
  // The page that also shows on a computer that was removed from the network: what the
  // storage kept here is exported from it.
  void ShowsAfterRemoval();
  // Said by each drawing: a password, a code, a key or the like stands on the screen, or
  // none does any more. While one does, the window is left out of screenshots, recordings
  // and shared screens, and the screen draws on in a minimized window, so that the secret
  // goes at its time.
  void ShowsSecret(bool shows);
  // Asks before what can't be undone. The screen may be gone by the answer, and
  // then nothing runs.
  // What it gives back hides the question again, where what it asks about has gone.
  winrt::weak_ref<winrt::Microsoft::UI::Xaml::Controls::ContentDialog> Ask(kit::Question question);
  // CopyAndSay, on this screen.
  bool Copy(const kit::hstring& text, bool secret = false);

  // ---- its data ----
  // `open` gets the sidecar and the signed-in member's Api, off the UI thread. `draw`
  // gets each snapshot, or null where there is no controller to be had. `beforeStart`
  // runs off the UI thread each time the screen comes into sight, for what a
  // controller is told anew, as for LocalZone().
  template <class Controller, class Snapshot>
  ControllerHolder<Controller, Snapshot>& Hold(
      std::function<Controller(const urnet::Sidecar&, const urnet::Api&)> open,
      std::function<void(const Snapshot*)> draw, std::function<void(const Controller&)> beforeStart = {}) {
    return HoldOn<Controller, Snapshot>(std::move(open), {}, std::move(draw), std::move(beforeStart));
  }
  // For a controller that is on the sidecar where there is one, and on the Api alone
  // where there is none: the other opens in its place as the sidecar comes and goes.
  template <class Controller, class Snapshot>
  ControllerHolder<Controller, Snapshot>& HoldAnywhere(
      std::function<Controller(const urnet::Sidecar&, const urnet::Api&)> open,
      std::function<Controller(const urnet::Api&)> openAlone, std::function<void(const Snapshot*)> draw,
      std::function<void(const Controller&)> beforeStart = {}) {
    return HoldOn<Controller, Snapshot>(
        std::move(open),
        [openApi = host().ApiOpener(), openAlone = std::move(openAlone)] {
          const urnet::Api api = openApi();
          return api ? openAlone(api) : Controller{};
        },
        std::move(draw), std::move(beforeStart));
  }
  // For a controller that is there without a sidecar: `open` gets the Api alone, and
  // the controller's attachSidecar, where it has one, is told of the sidecar as it comes
  // and goes.
  template <class Controller, class Snapshot>
  ControllerHolder<Controller, Snapshot>& HoldWithoutSidecar(std::function<Controller(const urnet::Api&)> open,
                                                             std::function<void(const Snapshot*)> draw) {
    return HoldAlone<Controller, Snapshot>(
        [openApi = host().ApiOpener(), open = std::move(open)] {
          const urnet::Api api = openApi();
          return api ? open(api) : Controller{};
        },
        std::move(draw));
  }
  // The same for one that is there with nobody signed in: `open` finds what it opens on. It
  // runs once, off the UI thread.
  template <class Controller, class Snapshot>
  ControllerHolder<Controller, Snapshot>& HoldAlone(std::function<Controller()> open,
                                                    std::function<void(const Snapshot*)> draw) {
    auto held = std::make_unique<HeldWithoutSidecar<Controller, Snapshot>>(host().MakeLoops(), std::move(draw));
    ControllerHolder<Controller, Snapshot>& holder = held->holder;
    held->SetSight(sight_, showsSecret_);
    holder.Open(std::move(open));
    held->Attach(host().attached());
    held_.push_back(std::move(held));
    return holder;
  }
  // For a controller that opens from the daemon, whether or not there is a sidecar, as on a
  // computer whose keys are lost. It opens again with another daemon. A page that is for
  // nothing else says ShowsWithoutSidecar too.
  template <class Controller, class Snapshot>
  ControllerHolder<Controller, Snapshot>& HoldFromDaemon(
      std::function<Controller(const urnet::SidecarDaemon&)> open, std::function<void(const Snapshot*)> draw,
      std::function<void(const Controller&)> beforeStart = {}) {
    auto held = std::make_unique<HeldFromDaemon<Controller, Snapshot>>(host().MakeLoops(), std::move(open),
                                                                       std::move(draw), std::move(beforeStart));
    ControllerHolder<Controller, Snapshot>& holder = held->holder;
    held->SetSight(sight_, showsSecret_);
    held->Follow(host().daemon().daemon);
    held_.push_back(std::move(held));
    return holder;
  }
  // What a snapshot's `read` shows in the content's place, or beside it.
  template <class Read>
  static ReadView ViewOf(const std::optional<Read>& read, const ReadWords& words) {
    return ViewOfRead(read, words);
  }

 private:
  // `openAlone` is for where there is no sidecar, null for a controller that has to have one.
  template <class Controller, class Snapshot>
  ControllerHolder<Controller, Snapshot>& HoldOn(
      std::function<Controller(const urnet::Sidecar&, const urnet::Api&)> open, std::function<Controller()> openAlone,
      std::function<void(const Snapshot*)> draw, std::function<void(const Controller&)> beforeStart) {
    auto held = std::make_unique<Held<Controller, Snapshot>>(
        host().MakeLoops(), std::move(open), std::move(openAlone), std::move(draw), std::move(beforeStart));
    ControllerHolder<Controller, Snapshot>& holder = held->holder;
    held->SetSight(sight_, showsSecret_);
    held->Attach(host().attached());
    held_.push_back(std::move(held));
    return holder;
  }

  struct HeldBase {
    virtual ~HeldBase() = default;
    // the sidecar went, or is another now
    virtual void Attach(const std::shared_ptr<const Attached>& attached) = 0;
    // each time the host changed, mostly with the same daemon
    virtual void Follow(const std::shared_ptr<const urnet::SidecarDaemon>& daemon) { (void)daemon; }
    virtual void SetSight(const Sight& sight, bool showsSecret) = 0;
  };
  template <class Holder>
  static void Tell(Holder& holder, const Sight& sight, bool showsSecret) {
    // the drawing first: what a stop clears is drawn
    holder.SetDrawing(DrawsIn(sight, showsSecret));
    holder.SetShown(sight.shown);
  }
  template <class Controller, class Snapshot>
  struct Held final : HeldBase {
    using Opener = std::function<Controller(const urnet::Sidecar&, const urnet::Api&)>;

    Held(Loops loops, Opener opener, std::function<Controller()> aloneOpener, std::function<void(const Snapshot*)> draw,
         std::function<void(const Controller&)> beforeStart)
        : open(std::move(opener)),
          openAlone(std::move(aloneOpener)),
          holder(
              std::move(loops),
              [draw = std::move(draw)](const std::shared_ptr<const Snapshot>& snapshot) { draw(snapshot.get()); },
              std::move(beforeStart)) {}
    void Attach(const std::shared_ptr<const Attached>& attached) override {
      if (attached) {
        holder.Open([attached, open = open] { return open(attached->sidecar, *attached->api); });
      } else if (openAlone) {
        holder.Open(openAlone);
      } else {
        holder.Close();
      }
    }
    void SetSight(const Sight& sight, bool showsSecret) override { Tell(holder, sight, showsSecret); }

    const Opener open;
    const std::function<Controller()> openAlone;
    ControllerHolder<Controller, Snapshot> holder;
  };

  template <class Controller, class Snapshot>
  struct HeldWithoutSidecar final : HeldBase {
    HeldWithoutSidecar(Loops loops, std::function<void(const Snapshot*)> draw)
        : holder(std::move(loops),
                 [draw = std::move(draw)](const std::shared_ptr<const Snapshot>& snapshot) { draw(snapshot.get()); }) {}
    void Attach(const std::shared_ptr<const Attached>& attached) override {
      if constexpr (requires(const Controller& controller) { controller.attachSidecar(urnet::Sidecar{}); }) {
        holder.Act([attached](const Controller& controller) {
          if (attached) {
            controller.attachSidecar(attached->sidecar);
          } else {
            controller.attachSidecar(urnet::Sidecar{});
          }
        });
      }
    }
    void SetSight(const Sight& sight, bool showsSecret) override { Tell(holder, sight, showsSecret); }

    ControllerHolder<Controller, Snapshot> holder;
  };

  template <class Controller, class Snapshot>
  struct HeldFromDaemon final : HeldBase {
    using Opener = std::function<Controller(const urnet::SidecarDaemon&)>;

    HeldFromDaemon(Loops loops, Opener opener, std::function<void(const Snapshot*)> draw,
                   std::function<void(const Controller&)> beforeStart)
        : open(std::move(opener)),
          holder(
              std::move(loops),
              [draw = std::move(draw)](const std::shared_ptr<const Snapshot>& snapshot) { draw(snapshot.get()); },
              std::move(beforeStart)) {}
    void Attach(const std::shared_ptr<const Attached>& attached) override { (void)attached; }
    void Follow(const std::shared_ptr<const urnet::SidecarDaemon>& daemon) override {
      if (daemon == followed) return;
      followed = daemon;
      if (daemon) {
        holder.Open([daemon, open = open] { return open(*daemon); });
      } else {
        holder.Close();
      }
    }
    void SetSight(const Sight& sight, bool showsSecret) override { Tell(holder, sight, showsSecret); }

    const Opener open;
    std::shared_ptr<const urnet::SidecarDaemon> followed;
    ControllerHolder<Controller, Snapshot> holder;
  };

  void ShowHostState();
  // The two pages side by side, or the one that shows, each with the Back it needs.
  void Arrange();
  // The open page stands over the first.
  bool Covers() const;
  bool HoldsFocus(const kit::FrameworkElement& part) const;
  void DropInner();
  void Later(std::shared_ptr<void> closed);

  const ScreenContext context_;
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  winrt::Microsoft::UI::Xaml::Controls::ColumnDefinition pageColumn_;
  winrt::Microsoft::UI::Xaml::Controls::ColumnDefinition innerColumn_;
  // between the two
  winrt::Microsoft::UI::Xaml::Controls::Border line_;
  kit::Page page_;
  const std::shared_ptr<kit::Column> column_;
  // why there is no sidecar, in the content's place
  const std::shared_ptr<kit::Column> hostState_;
  // only while the keys are locked, so nothing that was typed is left after it
  std::shared_ptr<UnlockAsk> unlock_;
  // it with a foot, where the screen has one
  kit::FrameworkElement hostPage_{nullptr};
  // the first page's body
  winrt::Microsoft::UI::Xaml::Controls::Border first_;
  // while a page is open from the first
  std::function<void()> closeInner_;
  // the row it was opened by
  std::string openRow_;
  std::shared_ptr<kit::Page> innerPage_ = std::make_shared<kit::Page>();
  // its body, where the screen gives none
  std::shared_ptr<kit::Column> innerColumnBody_;
  winrt::weak_ref<winrt::Microsoft::UI::Xaml::Controls::Control> openedFrom_;
  bool canGoBack_ = false;
  winrt::Microsoft::UI::Xaml::FrameworkElement::SizeChanged_revoker sizeChanged_;
  bool needsSidecar_ = true;
  bool needsNetwork_ = true;
  bool showsAfterRemoval_ = false;
  Sight sight_;
  bool showsSecret_ = false;
  // the host's, when the controllers were opened
  uint64_t generation_ = 0;
  // last, so the controllers close while what they draw still stands
  std::vector<std::unique_ptr<HeldBase>> held_;
};

// The words for where the daemon, or with a sidecar this computer, stands, and what helps, as
// a page's body.
struct HostStateActs {
  // gets the id of what helps
  std::function<void(const std::string& actionId)> act;
  // opens the page where the person goes on: the set-up, the wait, lost keys or a Team's plan
  std::function<void(const std::string& screen)> open;
};
// `unlock` draws the way to open this computer's keys, where they are locked.
std::vector<kit::Item> HostStateItems(const DaemonView& daemon, HostStateActs acts,
                                      UnlockAsk* unlock = nullptr);
// `body`, which scrolls itself, over `foot`.
kit::FrameworkElement OverFoot(const kit::FrameworkElement& body, const kit::FrameworkElement& foot);

}  // namespace urnw::sidecar
