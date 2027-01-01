// The parts Burner's screens share, over the kit's and Shell/Words.h: the words of an
// sdk value in the person's language, the field an address is made in, a sender's
// circle, a sign-in code, and what became of the last change to a message.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Sidecar/Areas/Burner/BurnerRules.h"
#include "Sidecar/Core/ListWindow.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Screen.h"
#include "Sidecar/Shell/Words.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::burner {

using kit::hstring;

// Merges Burner.xaml into the app's resources, once. Before any part here is made.
void LoadLook();

// ---- words ---------------------------------------------------------------------

// A string of the catalog; "" for a null key.
hstring WordsOf(const char* key);
kit::Tone ToneOf(Shade shade);

// An address or a domain, which runs left to right in every language.
hstring AddressText(std::string_view address);

using kit::CountText;
// "999+"
hstring UnreadText(const urnet::SidecarMailCount& unread);
// The unread count as a row's end, and as it is read out. `zero` says whether none is
// worth a word.
kit::End UnreadEnd(const std::optional<urnet::SidecarMailCount>& unread, bool zero);
// The day a row of mail stands under: the sdk's SidecarDay*, or a month "2026-11".
hstring MailDayText(const std::string& day);
// When a message came, or a record was checked: WhenShown. `day` is the heading its row
// stands under, {} for none.
hstring MailTime(int64_t millis, const std::string& day);
// From when mail comes in on a device that was just allowed to receive it; empty for
// nothing to wait for.
hstring StartsAtText(int64_t millis);
// A moment to come, as when a message is tried again: the time today, else its date too.
hstring MomentText(int64_t millis);
hstring MailSizeText(const std::optional<urnet::SidecarMailSize>& size);
// Why a message is in Spam, with whether it was reported. `model`: what found it, "" where that
// isn't known.
hstring SpamText(const std::string& reason, int64_t percent, const std::string& model, bool reported);

// "Live from sam-laptop", or that it is offline and since when.
hstring ReceiverText(const urnet::SidecarMailReceiver& receiver);
// A group's people: "you, dana, 2 others".
hstring GroupPeople(const urnet::SidecarBurnerInboxRow& row);

// What a task that waits, was refused or whose end is unknown came to; "" while
// nothing is to be said. `refused` has the words for an error id.
hstring TaskText(const std::optional<urnet::SidecarMailTask>& task,
                 const std::function<const char*(std::string_view errorId)>& refused, const char* unknown);
bool IsRunning(const std::optional<urnet::SidecarMailTask>& task);
bool IsWaiting(const std::optional<urnet::SidecarMailTask>& task);
// A change to a category or a login (CategoryRefusalKey), and one whose end is unknown.
hstring CategoryTaskText(const std::optional<urnet::SidecarMailTask>& task);
// One with no words of its own for a refusal: a group's, a sender's.
hstring ChangeTaskText(const std::optional<urnet::SidecarMailTask>& task);

// ---- shared with the worker ----------------------------------------------------

// A text the UI thread sets and a controller's opener reads: which message a screen
// shows by the time its controller is opened, or opened again.
class SharedText {
 public:
  explicit SharedText(std::string text = {}) : text_(std::move(text)) {}
  void Set(const std::string& text) {
    const std::lock_guard<std::mutex> lock(mutex_);
    text_ = text;
  }
  std::string Get() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return text_;
  }

 private:
  mutable std::mutex mutex_;
  std::string text_;
};

// A snapshot a preview wrote as JSON.
template <class Snapshot>
std::optional<Snapshot> SnapshotOf(const std::string& json) {
  if (json.empty()) return std::nullopt;
  return nlohmann::json::parse(json).get<Snapshot>();
}

// ---- items ---------------------------------------------------------------------

// What stands under a card that shows part of a list; nothing at its end.
void AddMore(std::vector<kit::Item>& items, const std::string& key, ListEnd end, std::function<void()> more);
// The mail is on another device, which this one can't read yet, and the ways on.
kit::Attention MailElsewhere(const std::optional<urnet::SidecarMailReceiver>& receiver,
                             std::function<void()> pair, std::function<void()> store);
// The row under the latest messages of a category or a group: all of its mail, with what
// is unread of it, and that there is none or that it can't be read.
kit::Item AllMailItem(const std::optional<urnet::SidecarReadState>& read,
                      const std::optional<urnet::SidecarMailCount>& unread, const Route& route,
                      std::function<void(const Route& route)> open);
// The list that a message came from was left by a rule of the person's, and the way to
// undo that; nothing for "".
std::optional<kit::Item> RuleItem(const std::string& ruleId, std::function<void(const Route& route)> open);
// What every member is told of a cloud computer that receives the network's mail
// (NoticeKeysOf), and with it what the person can do.
void AddIndexerNotice(std::vector<kit::Item>& items, const urnet::SidecarMailIndexerNotice& notice,
                      const std::string& savedMail, std::vector<kit::Action> actions);
// Whether something waiting for the person's approval happens as they give it: their
// choice for this device.
kit::Row SendWhenApprovedRow(bool on, std::function<void(bool on)> toggled);

// The rows of one of a screen's lists, and what lies past the last.
template <class Row>
class HeldList {
 public:
  void Take(const std::optional<urnet::SidecarListWindow>& list, const std::optional<std::vector<Row>>& rows) {
    if (!list) return;
    window_.Apply(*list, rows);
    end_ = ListEndOf(list->has_older, list->older);
  }
  const std::vector<std::shared_ptr<const Row>>& rows() const { return window_.rows(); }
  ListEnd end() const { return end_; }

 private:
  ListWindow<Row> window_;
  ListEnd end_ = ListEnd::None;
};

// ---- views ---------------------------------------------------------------------

// Under words that something waits for approval: the page where this computer decides it,
// or says which device does.
kit::Item ToApprovals(const std::string& key, std::function<void()> open);

// The field an address is made in: the name before the @, with the network's domain
// after it and under it what is known of the name. The controller's text is put in when
// its fill number moves; what the person types stays theirs.
class AddressField {
 public:
  struct Acts {
    std::function<void(std::string name)> edit;
    std::function<void()> checkAgain;
    std::function<void()> create;
    // the text is another one, though no snapshot says so: draws the page again
    std::function<void()> redraw;
    std::function<void()> approvals;
  };
  explicit AddressField(Acts acts) : acts_(std::move(acts)) {}

  // Adds the field, and what the last try to make the address came to.
  void Add(std::vector<kit::Item>& items, const std::string& key, const urnet::SidecarAddressForm& form);

 private:
  void OnEdited(std::string typed);

  const Acts acts_;
  hstring text_;
  int64_t fill_ = 0;
  // the controller's, of the text put in last
  std::optional<int64_t> fillNumber_;
};
// The form's button. After the approval the same address is asked for again.
kit::Action CreateAction(const urnet::SidecarAddressForm& form, const char* key, std::function<void()> create);

// A sender's initial on their colour. The name beside it says it, so a screen reader
// passes it.
class SenderCircle {
 public:
  SenderCircle();
  kit::FrameworkElement root() const { return circle_; }
  void Show(const std::string& initial, int64_t color);

 private:
  winrt::Microsoft::UI::Xaml::Controls::Border circle_;
  winrt::Microsoft::UI::Xaml::Controls::TextBlock initial_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::FontIcon icon_{nullptr};
};

// A sign-in code, which a press copies as a secret.
class CodeChip {
 public:
  explicit CodeChip(std::function<void(const hstring& code)> copy);
  kit::FrameworkElement root() const { return button_; }
  void Show(const std::string& code, const std::string& text);

 private:
  winrt::Microsoft::UI::Xaml::Controls::Button button_;
  const std::shared_ptr<hstring> code_ = std::make_shared<hstring>();
};

// What became of the last change to a message, with its undo. It goes by itself after
// a while, but not while the person reads it or is about to press Undo, and not while a
// report of spam goes out. It offers that report, or tells what became of it. Until the
// person has read once what a report sends, a question over the page says all of it first.
// To close it answers nothing, and the next such message asks again.
class NoticeBar : public std::enable_shared_from_this<NoticeBar> {
 public:
  struct Acts {
    std::function<void(int64_t number)> undo;
    std::function<void(int64_t number)> dismiss;
    std::function<void(int64_t number, bool report)> answer;
  };
  // `over`: the screen it stands in.
  static std::shared_ptr<NoticeBar> Make(const kit::FrameworkElement& over, const ScreenContext& context, Acts acts);
  ~NoticeBar();
  kit::FrameworkElement root() const { return card_; }
  // Whether there is something to say.
  bool Show(const std::optional<urnet::SidecarMailNotice>& notice);

 private:
  NoticeBar(const kit::FrameworkElement& over, const ScreenContext& context, Acts acts)
      : over_(over), context_(context), acts_(std::move(acts)) {}
  void Build();
  // The question about the report of `notice`, with all that a report sends; null for none.
  void Ask(const urnet::SidecarMailNotice* notice);
  void Hold(bool held);
  void Wait();

  const kit::FrameworkElement over_;
  const ScreenContext context_;
  const Acts acts_;
  winrt::Microsoft::UI::Xaml::Controls::Border card_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock words_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock more_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock report_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button send_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button review_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button undo_{nullptr};
  winrt::Microsoft::UI::Dispatching::DispatcherQueueTimer timer_{nullptr};
  int64_t number_ = 0;
  bool held_ = false;
  // a report goes out
  bool sends_ = false;
  // the notice asks, in this bar or in the one of the list or the message beside it
  bool asks_ = false;
  // the notice whose question the person closed, in either
  inline static int64_t closed_ = 0;
  SheetSlot sheet_;
};

// ---- a link --------------------------------------------------------------------

// Where a link of a message or a list leads, before the person opens it: whose it is
// and all of its address. `copy` puts the address on the clipboard. `otherHost`: the place
// that the link's own words name, where it opens another.
void AskLink(const ScreenContext& context, const winrt::Microsoft::UI::Xaml::XamlRoot& root, const std::string& url,
             const std::string& host, std::function<void(const hstring& text)> copy, const std::string& otherHost = {});

}  // namespace urnw::sidecar::burner
