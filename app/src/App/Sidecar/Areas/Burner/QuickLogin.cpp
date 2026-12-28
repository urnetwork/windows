// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Burner/QuickLogin.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include <microsoft.ui.xaml.window.h>  // IWindowNative
#include <winrt/Microsoft.UI.Interop.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.System.h>

#include "BittensorKeyPlatform.h"
#include "Localization.h"
#include "Log.h"
#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Core/ControllerHolder.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"
#include "Strings.h"
#include "Theme.h"

namespace urnw::sidecar::burner {
namespace {

namespace controls = winrt::Microsoft::UI::Xaml::Controls;
namespace windowing = winrt::Microsoft::UI::Windowing;
namespace xaml = winrt::Microsoft::UI::Xaml;

using pages::Loc;
using winrt::Microsoft::UI::Dispatching::DispatcherQueue;
using winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer;

using Quick = urnet::SidecarQuickLoginViewController;
using QuickSnapshot = urnet::SidecarQuickLoginSnapshot;
using Login = urnet::SidecarQuickLogin;

constexpr double kWidthDips = 520;
constexpr double kHeightDips = 460;
constexpr double kEdgeDips = kit::kSpaceL;
// for as long as the line that says it was copied is read
constexpr std::chrono::milliseconds kCopiedShown{1600};
constexpr std::chrono::milliseconds kTypingLook{20};
// the clipboard was in use as its time was over
constexpr std::chrono::seconds kClearAgain{1};

constexpr const char* kSearchItem = "search";

QuickLogin* current = nullptr;

DispatcherQueueTimer MakeTimer(std::chrono::milliseconds after, bool repeats, std::function<void()> run) {
  DispatcherQueueTimer timer = DispatcherQueue::GetForCurrentThread().CreateTimer();
  timer.Interval(after);
  timer.IsRepeating(repeats);
  timer.Tick([run = std::move(run)](const auto&, const auto&) { run(); });
  return timer;
}

void Stop(DispatcherQueueTimer& timer) {
  if (timer) timer.Stop();
  timer = nullptr;
}

}  // namespace

// The window itself, made at the first press and kept hidden after that: the app ends with
// its last window, and this one may be the only one.
class QuickLogin::Window {
 public:
  struct Acts {
    // onto the clipboard; false where it was refused
    std::function<bool(std::wstring_view text, bool secret, int64_t seconds)> copy;
  };

  Window(SidecarHost& host, Acts acts)
      : host_(host),
        acts_(std::move(acts)),
        loops_(host.MakeLoops()),
        holder_(loops_, [this](const std::shared_ptr<const QuickSnapshot>& snapshot) { Draw(snapshot); }) {
    Build();
  }
  ~Window() {
    Hide();
    closes_.revoke();
    activated_.revoke();
    kept_.reset();
    window_.Close();
  }

  void Come(quick::FrontWindow front) {
    if (!hwnd_) return;
    if (!shown_) {
      front_ = std::move(front);
      query_.clear();
      chosen_ = 0;
      // anew each time: nothing of the last search is in it
      head_ = kit::Column::MakeHead();
      headPlace_.Child(head_->root());
      list_ = kit::Column::Make();
      listPlace_.Child(list_->root());
      Attach();
      Draw(nullptr);
      Place();
      shown_ = true;
    }
    Show();
  }

  void Hide() {
    if (!shown_) return;
    shown_ = false;
    Stop(closing_);
    Stop(typing_);
    quick::Wipe(text_);
    holder_.Close();
    snapshot_.reset();
    logins_.clear();
    quick::Wipe(query_);
    said_ = {};
    // the person goes on where they were, and what they copied goes there
    if (::GetForegroundWindow() == hwnd_) front_.BringBack();
    appWindow_.Hide();
    front_ = {};
    headPlace_.Child(nullptr);
    listPlace_.Child(nullptr);
    head_.reset();
    list_.reset();
  }

  // The sidecar went, or is another now.
  void OnHost() {
    if (shown_ && attachedTo_ != host_.generation()) Attach();
  }

 private:
  void Build() {
    kit::Load();
    LoadLook();
    window_.Title(Localized("quick_login_title"));
    root_.Style(kit::StyleOf(L"KitPageStyle"));
    root_.Padding(xaml::ThicknessHelper::FromUniformLength(kEdgeDips));
    root_.RowSpacing(kEdgeDips / 2);
    root_.FlowDirection(kit::LaidOutFromRight() ? xaml::FlowDirection::RightToLeft : xaml::FlowDirection::LeftToRight);
    for (const auto unit : {xaml::GridUnitType::Auto, xaml::GridUnitType::Star}) {
      controls::RowDefinition row;
      row.Height(xaml::GridLengthHelper::FromValueAndType(1, unit));
      root_.RowDefinitions().Append(row);
    }
    controls::Grid::SetRow(listPlace_, 1);
    root_.Children().Append(headPlace_);
    root_.Children().Append(listPlace_);
    xaml::Automation::AutomationProperties::SetAutomationId(root_, L"sidecar.quick-login");
    // before the field has them, for which Up and Down move the cursor
    root_.PreviewKeyDown([this](const auto&, const xaml::Input::KeyRoutedEventArgs& args) {
      if (OnKey(args.Key())) args.Handled(true);
    });
    theme::Track(root_);
    window_.Content(root_);

    if (const auto native = window_.try_as<::IWindowNative>()) native->get_WindowHandle(&hwnd_);
    if (!hwnd_) {
      LogError("burner: Find a login has no window");
      return;
    }
    appWindow_ = windowing::AppWindow::GetFromWindowId(winrt::Microsoft::UI::GetWindowIdFromWindow(hwnd_));
    if (const auto presenter = appWindow_.Presenter().try_as<windowing::OverlappedPresenter>()) {
      presenter.SetBorderAndTitleBar(true, false);
      presenter.IsAlwaysOnTop(true);
      presenter.IsResizable(false);
      presenter.IsMaximizable(false);
      presenter.IsMinimizable(false);
    }
    appWindow_.IsShownInSwitchers(false);
    kept_ = std::make_unique<btkeyplatform::CaptureExclusion>(hwnd_);
    // Alt+F4
    closes_ = appWindow_.Closing(winrt::auto_revoke, [this](const auto&, const windowing::AppWindowClosingEventArgs& args) {
      args.Cancel(true);
      Hide();
    });
    activated_ = window_.Activated(winrt::auto_revoke, [this](const auto&, const xaml::WindowActivatedEventArgs& args) {
      OnActive(args.WindowActivationState() != xaml::WindowActivationState::Deactivated);
    });
  }

  void OnActive(bool active) {
    // the daemon's prompt stands over the window that is in front
    host_.SetForeground(active, hwnd_);
    if (!shown_ || typing_) return;
    if (active) {
      if (head_) head_->Focus(kSearchItem);
    } else if (!IsAsking()) {
      // a press beside it. The unlock's prompt takes the front too, and the window waits for it
      Hide();
    }
  }

  // In the middle of the screen that the person looks at.
  void Place() {
    const HMONITOR screen = ::MonitorFromWindow(front_ ? front_.handle() : hwnd_, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info{.cbSize = sizeof(info)};
    if (!::GetMonitorInfoW(screen, &info)) return;
    const RECT& work = info.rcWork;
    // there first: only then does Windows give that screen's scale
    appWindow_.Move({work.left, work.top});
    const UINT dpi = ::GetDpiForWindow(hwnd_);
    const double scale = (dpi == 0 ? 96u : dpi) / 96.0;
    const int32_t width = std::min(static_cast<int32_t>(kWidthDips * scale), static_cast<int32_t>(work.right - work.left));
    const int32_t height =
        std::min(static_cast<int32_t>(kHeightDips * scale), static_cast<int32_t>(work.bottom - work.top));
    appWindow_.MoveAndResize({work.left + (work.right - work.left - width) / 2,
                              work.top + (work.bottom - work.top - height) / 2, width, height});
  }

  void Show() {
    appWindow_.Show(true);
    window_.Activate();
    ::SetForegroundWindow(hwnd_);
    if (head_) head_->Focus(kSearchItem);
  }

  void Attach() {
    attachedTo_ = host_.generation();
    const auto attached = host_.attached();
    if (!attached) {
      holder_.Close();
      Draw(nullptr);
      return;
    }
    holder_.Open([attached, query = query_] {
      Quick quick = attached->sidecar.openQuickLoginViewController(*attached->api);
      if (quick && !query.empty()) quick.setQuery(query);
      return quick;
    });
  }

  // ---- what it shows ----

  void Draw(const std::shared_ptr<const QuickSnapshot>& snapshot) {
    const bool asked = IsAsking();
    snapshot_ = snapshot;
    logins_ = snapshot ? ValuesOf(snapshot->logins) : std::vector<Login>{};
    chosen_ = logins_.empty() ? 0 : std::min(chosen_, logins_.size() - 1);
    TakeTask();
    Redraw();
    // the unlock's prompt had the front, and may have left it to nobody
    if (asked && !IsAsking() && shown_ && !typing_ && ::GetForegroundWindow() != hwnd_) Show();
  }

  bool IsAsking() const { return snapshot_ && IsRunning(snapshot_->task); }

  void TakeTask() {
    if (!snapshot_ || !snapshot_->task || closing_ || typing_) return;
    if (snapshot_->task->state == urnet::SidecarMailTaskDone) {
      TakeUse();
    } else if (snapshot_->task->state == urnet::SidecarMailTaskRefused) {
      const char* why = quick::UnlockRefusalKey(snapshot_->task->error_id);
      Say(Loc(why ? why : "load_failed"), kit::Tone::Caution);
    } else {
      Say({});
    }
  }

  void Say(const kit::hstring& words, kit::Tone tone = kit::Tone::Neutral) {
    said_ = words;
    tone_ = tone;
  }

  void Redraw() {
    if (!head_ || !list_) return;
    std::vector<kit::Item> head;
    head.push_back({.key = kSearchItem,
                    .part = kit::Search{.name = Loc("burner_autofill_search"),
                                        .changed = [this](std::string query) {
                                          query_ = query;
                                          chosen_ = 0;
                                          holder_.Act([query](const Quick& quick) { quick.setQuery(query); });
                                        }}});
    AddSaid(head, "said", said_, tone_);
    head_->Show(std::move(head));

    std::vector<kit::Item> items;
    ReadWords words;
    words.empty = Localized("quick_login_empty");
    words.failed = Localized("load_failed");
    // on its way, or no sidecar to ask
    std::optional<urnet::SidecarReadState> read = snapshot_ ? snapshot_->read : std::nullopt;
    if (!snapshot_ && host_.attached()) {
      read.emplace();
      read->state = urnet::SidecarReadLoading;
    }
    const bool content = read && read->state == urnet::SidecarReadContent;
    items.push_back({.key = "read", .part = kit::Read{.view = ViewOfRead(read, words), .retry = [this] {
                                                        holder_.Act([](const Quick& quick) { quick.refresh(); });
                                                      }}});
    std::vector<kit::Row> rows;
    for (size_t i = 0; i < logins_.size(); ++i) rows.push_back(RowOf(i));
    if (content && rows.empty()) items.push_back({.key = "none", .part = kit::Note{Loc("burner_autofill_search_none")}});
    if (!rows.empty()) items.push_back({.key = "logins", .part = kit::Group{std::move(rows)}});
    if (snapshot_ && snapshot_->more) items.push_back({.key = "more", .part = kit::Note{Loc("quick_login_more")}});
    list_->Show(std::move(items));
  }

  kit::Row RowOf(size_t i) {
    const Login& login = logins_[i];
    const bool asks = IsAsking() && snapshot_->entry_id == login.entry_id;
    return {.key = login.entry_id,
            .title = NameText(login.title),
            .supporting = FactsLine({login.username == login.title ? kit::hstring{} : AddressText(login.username),
                                     login.site == login.title ? kit::hstring{} : AddressText(login.site)}),
            .end = asks ? kit::End::Busy(Loc("quick_login_title")) : kit::End::Menu(UsesOf(login)),
            .selected = i == chosen_,
            .press = [this, i] {
              chosen_ = i;
              Enter();
            }};
  }

  std::vector<kit::Action> UsesOf(const Login& login) {
    std::vector<kit::Action> uses;
    const auto add = [&](bool has, const char* what, const char* words, const char* how) {
      if (!has) return;
      uses.push_back({.label = Loc(words), .run = [this, entry = login.entry_id, what = std::string(what), how = std::string(how)] {
                        Use(entry, what, how);
                      }});
    };
    const bool name = !login.username.empty();
    add(login.has_password, urnet::SidecarMailSecretPassword, "quick_login_copy_password", urnet::SidecarQuickCopy);
    add(name, urnet::SidecarQuickUserName, "quick_login_copy_name", urnet::SidecarQuickCopy);
    add(login.has_code, urnet::SidecarMailSecretCode, "burner_copy_code", urnet::SidecarQuickCopy);
    if (!front_.CanTypeInto()) return uses;
    add(login.has_password, urnet::SidecarMailSecretPassword, "quick_login_type_password", urnet::SidecarQuickType);
    add(name, urnet::SidecarQuickUserName, "quick_login_type_name", urnet::SidecarQuickType);
    add(login.has_code, urnet::SidecarMailSecretCode, "quick_login_type_code", urnet::SidecarQuickType);
    return uses;
  }

  // ---- what the person does ----

  bool OnKey(winrt::Windows::System::VirtualKey key) {
    using winrt::Windows::System::VirtualKey;
    if (key == VirtualKey::Escape) {
      Hide();
      return true;
    }
    // on a row or its button they are that one's own
    if (!xaml::Input::FocusManager::GetFocusedElement(root_.XamlRoot()).try_as<controls::TextBox>()) return false;
    if (key == VirtualKey::Enter) {
      Enter();
      return true;
    }
    if (key != VirtualKey::Up && key != VirtualKey::Down) return false;
    chosen_ = quick::Step(chosen_, key == VirtualKey::Down ? 1 : -1, logins_.size());
    Redraw();
    if (chosen_ < logins_.size()) {
      if (const auto row = list_->At(logins_[chosen_].entry_id)) row.StartBringIntoView();
    }
    return true;
  }

  void Enter() {
    if (logins_.size() <= chosen_) return;
    const Login& login = logins_[chosen_];
    const quick::Copies what = quick::EnterCopies(login.has_password, login.has_code);
    Use(login.entry_id,
        what == quick::Copies::Password ? urnet::SidecarMailSecretPassword
        : what == quick::Copies::Code   ? urnet::SidecarMailSecretCode
                                        : urnet::SidecarQuickUserName,
        urnet::SidecarQuickCopy);
  }

  void Use(const std::string& entry, const std::string& what, const std::string& how) {
    if (typing_) return;
    Stop(closing_);
    holder_.Act([entry, what, how](const Quick& quick) { quick.use(entry, what, how); });
  }

  // What Use made ready, which the controller gives once.
  void TakeUse() {
    holder_.Act([this, main = loops_.main, alive = std::weak_ptr<bool>(alive_)](const Quick& quick) {
      std::optional<urnet::SidecarQuickUse> ready = quick.takeUse();
      if (!ready) return;
      const auto use = std::make_shared<urnet::SidecarQuickUse>(std::move(*ready));
      quick::Wipe(ready->text);
      main([this, alive, use] {
        if (!alive.expired() && shown_) Used(*use);
        quick::Wipe(use->text);
      });
    });
  }

  void Used(const urnet::SidecarQuickUse& use) {
    std::wstring text = Widen(use.text);
    if (use.how == urnet::SidecarQuickType) {
      quick::Wipe(text_);
      text_ = std::move(text);
      BeginTyping();
      return;
    }
    const auto copy = [&] { return acts_.copy(text, use.secret, use.clear_seconds); };
    // one that is cleared again says when, and any other what every copy says
    const bool clears = 0 < use.clear_seconds;
    const bool copied = clears ? copy() : CopyAndSay(copy, [this](const kit::hstring& words) { Say(words); });
    quick::Wipe(text);
    if (!copied) {
      Say(Loc("something_went_wrong"), kit::Tone::Caution);
      Redraw();
      return;
    }
    if (clears) Say(kit::hstring{sidecar::Say("quick_login_copied", use.clear_seconds)});
    Redraw();
    closing_ = MakeTimer(kCopiedShown, false, [this] { Hide(); });
    closing_.Start();
  }

  // ---- typing ----

  // Back to the window that was in front, and the letters once it is there and no key is
  // held. This window is out of the way meanwhile, and comes back where that failed.
  void BeginTyping() {
    if (!front_.CanTypeInto() || !front_.IsThere() || !quick::CanType(text_)) {
      EndTyping(false);
      return;
    }
    typingWait_ = {};
    typing_ = MakeTimer(kTypingLook, true, [this] {
      const auto now = typingWait_.Look(front_.IsInFront(), quick::HoldsKeys());
      if (now == quick::TypingWait::Now::Wait) return;
      EndTyping(now == quick::TypingWait::Now::Type && quick::TypeText(text_));
    });
    typing_.Start();
    front_.BringBack();
    appWindow_.Hide();
  }

  void EndTyping(bool typed) {
    Stop(typing_);
    quick::Wipe(text_);
    if (typed) {
      Hide();
      return;
    }
    Say(Loc("quick_login_type_failed"), kit::Tone::Caution);
    Redraw();
    Show();
  }

  SidecarHost& host_;
  const Acts acts_;
  const Loops loops_;
  const std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);

  xaml::Window window_;
  windowing::AppWindow appWindow_{nullptr};
  windowing::AppWindow::Closing_revoker closes_;
  xaml::Window::Activated_revoker activated_;
  HWND hwnd_ = nullptr;
  // out of every picture of the screen
  std::unique_ptr<btkeyplatform::CaptureExclusion> kept_;
  controls::Grid root_;
  controls::Border headPlace_;
  controls::Border listPlace_;
  std::shared_ptr<kit::Column> head_;
  std::shared_ptr<kit::Column> list_;

  bool shown_ = false;
  // where the person was
  quick::FrontWindow front_;
  std::shared_ptr<const QuickSnapshot> snapshot_;
  std::vector<Login> logins_;
  std::string query_;
  size_t chosen_ = 0;
  kit::hstring said_;
  kit::Tone tone_ = kit::Tone::Neutral;
  uint64_t attachedTo_ = 0;

  DispatcherQueueTimer closing_{nullptr};
  // while it types: the text, and the looks at the window it goes to
  DispatcherQueueTimer typing_{nullptr};
  quick::TypingWait typingWait_;
  std::wstring text_;

  // last, so it closes before what its callbacks use
  ControllerHolder<Quick, QuickSnapshot> holder_;
};

QuickLogin::QuickLogin(SidecarHost& host)
    : host_(host), kept_(quick::KeptShortcut()), hidden_([this] { Open(); }), clipboard_(hidden_.handle()) {
  current = this;
  OnHost();
}

QuickLogin::~QuickLogin() {
  current = nullptr;
  Stop(clearing_);
}

QuickLogin* QuickLogin::Current() { return current; }

void QuickLogin::OnHost() {
  const bool on = host_.attached() != nullptr;
  if (on != on_) {
    on_ = on;
    if (!on && window_) window_->Hide();
    Register();
  }
  if (window_) window_->OnHost();
}

void QuickLogin::OnLocked() {
  if (window_) window_->Hide();
}

void QuickLogin::Open() {
  if (!on_) return;
  const quick::FrontWindow front = quick::FrontWindow::Now();
  if (!window_) {
    window_ = std::make_unique<Window>(host_, Window::Acts{.copy = [this](std::wstring_view text, bool secret, int64_t seconds) {
                                         Stop(clearing_);
                                         if (!clipboard_.Put(text, secret)) return false;
                                         if (0 < seconds) ClearLater(seconds);
                                         return true;
                                       }});
  }
  window_->Come(front);
}

void QuickLogin::ClearLater(int64_t seconds) {
  clearing_ = MakeTimer(std::chrono::seconds(seconds), true, [this] {
    if (clipboard_.Clear()) {
      Stop(clearing_);
    } else if (clearing_) {
      clearing_.Interval(kClearAgain);
    }
  });
  clearing_.Start();
}

// ---- the shortcut --------------------------------------------------------------

std::vector<const quick::Shortcut*> QuickLogin::shortcuts() const {
  return quick::OfferedShortcuts(kept_, quick::WritesCharacter);
}

const quick::Shortcut* QuickLogin::shortcut() const { return quick::ShortcutNow(kept_, shortcuts()); }

void QuickLogin::SetShortcut(const std::string& id) {
  if (id != quick::kNoShortcut && !quick::ShortcutOf(id)) return;
  kept_ = id;
  quick::KeepShortcut(id);
  Register();
}

void QuickLogin::Register() { taken_ = !hidden_.SetShortcut(on_ ? shortcut() : nullptr); }

}  // namespace urnw::sidecar::burner
