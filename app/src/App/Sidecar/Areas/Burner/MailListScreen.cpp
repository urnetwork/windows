// A list of mail: every inbox together (B3), one inbox or a group's (B4, B20), a
// category's (B14). Its folders, what it can be narrowed to, and what became of the
// last change with its undo. A press opens a message (B12).
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"
#include "Sidecar/Areas/Burner/InboxEdit.h"
#include "Sidecar/Areas/Burner/MailRow.h"
#include "Sidecar/Kit/WindowedList.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;

using Mail = urnet::SidecarMailListViewController;
using MailSnapshot = urnet::SidecarMailListSnapshot;

constexpr const wchar_t* kGlyphSearch = L"\xE721";
constexpr const wchar_t* kGlyphWrite = L"\xE70F";
constexpr double kReadableWidth = kit::kReadableWidth;

hstring FirstTitle(const Route& route) {
  if (route.screen == place::kAllInboxes) return Loc("burner_all_inboxes");
  if (route.screen == place::kCategoryInbox) return Loc("burner_folder_inbox");
  return AddressText(PartOf(route.argument, 0));
}

// A message on its day's card.
class ListedMail final : public kit::WindowRow {
 public:
  // A message and the day it stands under; null for a row that is not held.
  using RowAt = std::function<std::pair<const urnet::SidecarMailRow*, std::string>(size_t index)>;

  ListedMail(std::shared_ptr<const MailRowActs> acts, RowAt rowAt)
      : rowAt_(std::move(rowAt)), row_(std::move(acts)), card_(row_.root()) {}

  kit::FrameworkElement root() const override { return card_.root(); }
  void Show(const kit::RowPlace& at) override {
    card_.Show(at);
    const auto [mail, day] = rowAt_(at.index);
    if (mail) row_.Show(*mail, day, at.onCard, false);
  }
  bool Focus() override { return row_.Focus(); }
  hstring Name() const override { return row_.Name(); }

 private:
  const RowAt rowAt_;
  MailRow row_;
  kit::CardRow card_;
};

class MailListScreen final : public ControllerScreen<Mail, MailSnapshot> {
 public:
  MailListScreen(const ScreenContext& context, SharedPtr shared)
      : ControllerScreen(context, FirstTitle(context.route)), shared_(std::move(shared)) {
    LoadLook();
    const auto acts = std::make_shared<const MailRowActs>(MailRowActs{
        .open = [this](const std::string& key) { this->context().open({place::kMessage, key}); },
        .notSpam =
            [this](const std::string& key) {
              Act([key](const Mail& mail) { mail.change(urnet::SidecarMailChangeNotSpam, key); });
            },
        .copyCode = [this](const hstring& code) { Copy(code, true); }});
    const ListedMail::RowAt rowAt = [this](size_t index) {
      const auto& rows = window_.rows();
      if (rows.size() <= index) return std::pair{static_cast<const urnet::SidecarMailRow*>(nullptr), std::string()};
      return std::pair{rows[index].get(), days_[index]};
    };
    list_ = kit::WindowedList::Make(
        NewestAt::Start,
        {.makeRow = [acts, rowAt] { return std::make_shared<ListedMail>(acts, rowAt); },
         .loadOlder = [this] { Act([](const Mail& mail) { mail.loadOlder(); }); },
         .loadNewer = [this] { Act([](const Mail& mail) { mail.loadNewer(); }); },
         .atNewest = [this](bool atNewest) { Act([atNewest](const Mail& mail) { mail.setAtNewest(atNewest); }); }},
        FirstTitle(context.route), Loc("burner_more_failed"));
    notice_ = NoticeBar::Make(
        root(), this->context(),
        {.undo = [this](int64_t number) { Act([number](const Mail& mail) { mail.undo(number); }); },
         .dismiss = [this](int64_t number) { Act([number](const Mail& mail) { mail.dismissNotice(number); }); },
         .answer =
             [this](int64_t number, bool report) {
               Act([number, report](const Mail& mail) { mail.answerSpamReport(number, report); });
             }});
    further_ = kit::MakeButton({.label = Loc("burner_look_further"),
                                .run = [this] { Act([](const Mail& mail) { mail.lookFurther(); }); }},
                               kit::Weight::Secondary);
    further_.HorizontalAlignment(xaml::HorizontalAlignment::Stretch);
    further_.MaxWidth(kReadableWidth);

    edit_ = std::make_unique<InboxEditSheet>(
        root(), this->context(),
        InboxEditSheet::Acts{.act =
                                 [this](std::function<void(const InboxEdit&)> act) {
                                   if (editing_) editing_->Act(std::move(act));
                                 },
                             .closed =
                                 [this](bool deleted) {
                                   if (editing_) editing_->Close();
                                   // the list went with its address
                                   if (deleted) this->context().back();
                                 }});

    body_ = std::make_unique<FootedBody>(list_->root());
    SetBody(body_->root());
  }
  ~MailListScreen() override {
    if (!shared_ || shared_->list != this) return;
    shared_->list = nullptr;
    shared_->neighbor = nullptr;
  }

  void Connect() {
    Open(
        [route = route()](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          Mail mail = sidecar.openMailListViewController(api);
          if (!mail) return mail;
          const std::string first = PartOf(route.argument, 0);
          const std::string repo = PartOf(route.argument, 1);
          if (route.screen == place::kAllInboxes) {
            mail.showAllInboxes();
          } else if (route.screen == place::kCategoryInbox) {
            mail.showCategory(first);
          } else if (repo.empty()) {
            mail.showInbox(first);
          } else {
            mail.showGroup(first, repo);
          }
          return mail;
        },
        [](const Mail& mail) {
          const Zone zone = LocalZone();
          mail.setTimeZone(zone.name, zone.offsetSeconds);
        });
    // the message opened from here asks for the ones beside it
    shared_->list = this;
    shared_->neighbor = [this](const std::string& key, bool older, std::function<void(std::string)> answer) {
      Query<std::string>([key, older](const Mail& mail) { return mail.neighborKey(key, older); },
                         [answer = std::move(answer)](const std::string& beside) { answer(beside); });
    };
  }

  // Edit inbox as a preview wrote it, with no controller behind it.
  void ShowEdit(const InboxEditSnapshot& sample) {
    edit_->Open();
    edit_->Draw(&sample);
  }

  void OnCanGoBack() override { DrawBar(); }

  bool FocusRow(const Route& closed) override {
    return closed.screen == place::kMessage ? list_->Focus(closed.argument) : Screen::FocusRow(closed);
  }

  void Draw(const MailSnapshot* snapshot) override {
    const MailSnapshot now = snapshot ? *snapshot : MailSnapshot{};
    manages_ = now.can_manage && IsInbox();
    folder_ = now.folder;
    chip_ = now.chip;
    if (!now.name.empty() && route().screen != place::kAllInboxes) SetTitle(AddressText(now.name));
    const ReadView view = ViewOf(snapshot ? snapshot->read : std::nullopt, WordsFor(now));
    available_ = snapshot && (!now.read || now.read->state != urnet::SidecarReadUnavailable);
    edits_ = now.can_edit_inbox;
    DrawBar();
    list_->ShowHead(Head(now, view, snapshot != nullptr));
    if (snapshot) ShowRows(now, view.body == ReadBody::Content);

    // several pages held none of this list's mail: the person says whether to look on
    body_->SetFoot(notice_->Show(now.notice) ? notice_->root()
                   : now.paused              ? kit::FrameworkElement(further_)
                                             : nullptr);
    if (shared_ && now.list) {
      // its own copy: one that hears may go
      const auto hearing = shared_->listed;
      for (const auto& [message, hear] : hearing) hear();
    }
  }

 private:
  bool IsInbox() const { return route().screen == place::kInbox; }

  static ReadWords WordsFor(const MailSnapshot& now) {
    ReadWords words;
    words.empty = Localized("burner_no_mail");
    words.failed = Localized("load_failed");
    const std::string errorId = now.read ? now.read->error_id : std::string();
    if (errorId == urnet::SidecarMailErrorGroup) words.unavailable = Localized("burner_group_unavailable");
    if (errorId == urnet::SidecarMailErrorNoMail) words.unavailable = Localized("burner_not_ready");
    return words;
  }

  // what a search from here looks in: an address, a category, a group's repo
  std::string SearchPlace() const {
    const std::string first = PartOf(route().argument, 0);
    if (route().screen == place::kAllInboxes) return {};
    if (route().screen == place::kCategoryInbox) return JoinParts({"", first});
    return JoinParts({first, "", PartOf(route().argument, 1)});
  }

  void DrawBar() {
    // a message from a category's address is the category's own page's to offer, and
    // beside All inboxes the home has New message
    const bool writes = available_ && (IsInbox() || (route().screen == place::kAllInboxes && canGoBack()));
    page().SetAction(writes ? std::optional<kit::Action>(kit::Action{
                                  .label = Loc("burner_new_message"),
                                  .run =
                                      [this] {
                                        context().open({place::kCompose, IsInbox() ? PartOf(route().argument, 0)
                                                                                   : std::string()});
                                      },
                                  .glyph = kGlyphWrite})
                            : std::nullopt);
    std::vector<kit::Action> menu;
    if (edits_) menu.push_back({.label = Loc("burner_edit_inbox"), .run = [this] { EditInbox(); }});
    if (manages_) {
      menu.push_back({.label = Loc("burner_mail_tools"),
                      .run = [this] { context().open({place::kMailTools, route().argument}); }});
    }
    if (available_ && route().screen != place::kAllInboxes) {
      menu.push_back(
          {.label = Loc("burner_folder_trash"), .run = [this] { ShowFolder(urnet::SidecarMailFolderTrash); }});
    }
    page().SetMenu(std::move(menu));
  }

  // What stands over the rows and scrolls with them.
  std::vector<kit::Item> Head(const MailSnapshot& now, const ReadView& view, bool drawn) {
    std::vector<kit::Item> items;
    const std::string shown = !now.name.empty() ? now.name : IsInbox() ? PartOf(route().argument, 0) : std::string();
    items.push_back({.key = "search",
                     .part = kit::Group{{{.key = place::kSearch,
                                          .title = route().screen == place::kAllInboxes || shown.empty()
                                                       ? Loc("burner_search_all")
                                                       : Say("burner_search_one", InSentence(shown)),
                                          .glyph = kGlyphSearch,
                                          .press = [this] { context().open({place::kSearch, SearchPlace()}); }}}}});
    if (drawn) AddPicker(items, now);
    const hstring facts = drawn ? FactsOf(now) : hstring{};
    if (!facts.empty()) items.push_back({.key = "facts", .part = kit::Note{facts}});
    if (folder_ == urnet::SidecarMailFolderSpam && manages_) {
      items.push_back({.key = "senders",
                       .part = kit::Group{{{.key = place::kCleanup,
                                            .title = Loc("burner_cleanup_spam"),
                                            .end = kit::End::Go(),
                                            .press = [this] { context().open({place::kCleanup, "spam"}); }}}}});
    }
    if (now.unreadable) items.push_back({.key = "unreadable", .part = kit::Note{Loc("burner_unreadable")}});
    if (now.trash) {
      if (const char* const key = TrashKey(now.trash->state, now.trash->elsewhere, now.trash->device_name)) {
        items.push_back({.key = "trash", .part = kit::Note{Say(key, InSentence(now.trash->device_name))}});
      }
      if (const int64_t count = now.trash->unerased_count; 0 < count) {
        items.push_back({.key = "trash_unerased",
                         .part = kit::Note{SayCount("burner_trash_unerased", count, std::wstring{CountText(count)})}});
      }
    }
    AddWaiting(items, now);
    items.push_back({.key = "read",
                     .part = kit::Read{.view = view, .skeletonRowCount = 6, .retry = [this] { Refresh(); }}});
    return items;
  }

  // Mail that the person's storage takes nothing of now, over the list and no part of it. It
  // can't be opened before it came in: a row is text, with no press and no unread mark, and
  // its key goes to no call.
  void AddWaiting(std::vector<kit::Item>& items, const MailSnapshot& now) {
    const auto& waiting = ValuesOf(now.waiting);
    if (waiting.empty() && !now.waiting_more) return;
    items.push_back({.key = "waits-title", .part = kit::SectionTitle{Loc("burner_mail_waits")}});
    items.push_back({.key = "waits-note", .part = kit::Note{Loc("burner_mail_waits_note")}});
    MailCard::Rows rows;
    for (const urnet::SidecarMailRow& mail : waiting) {
      rows.push_back(std::make_shared<const urnet::SidecarMailRow>(mail));
    }
    waits_.Add(items, "waits", rows);
    if (now.waiting_more) items.push_back({.key = "waits-more", .part = kit::Note{Loc("burner_mail_waits_more")}});
  }

  // The folders of one list, and the addresses that All inboxes or a category whose
  // address was rotated can be narrowed to.
  void AddPicker(std::vector<kit::Item>& items, const MailSnapshot& now) {
    if (route().screen != place::kAllInboxes) {
      kit::Filters folders{.toggled = [this](const std::string& key, bool) { PickFolder(key); }};
      for (const char* folder : kFolders) {
        // the trash stands with them while it shows
        if (std::string_view(folder) == urnet::SidecarMailFolderTrash && folder_ != folder) continue;
        folders.filters.push_back({folder, WordsOf(FolderKey(folder)), folder_ == folder});
      }
      items.push_back({.key = "folders", .part = std::move(folders)});
    }
    const auto& chips = ValuesOf(now.chips);
    if (chips.empty()) return;
    kit::Filters addresses{.toggled = [this](const std::string& key, bool) { PickAddress(key); }};
    addresses.filters.push_back({"", Loc("burner_all"), chip_.empty()});
    for (const auto& chip : chips) {
      addresses.filters.push_back({chip.address, AddressText(chip.name), chip_ == chip.address});
    }
    items.push_back({.key = "addresses", .part = std::move(addresses)});
  }

  void PickAddress(const std::string& key) {
    list_->GoToNewest();
    Act([address = key == chip_ ? std::string() : key](const Mail& mail) { mail.narrow(address); });
  }

  void PickFolder(const std::string& key) {
    if (key != folder_) {
      ShowFolder(key);
      return;
    }
    // the one that shows goes back to its newest mail
    list_->GoToNewest();
    Act([](const Mail& mail) { mail.goToNewest(); });
  }

  // Edit inbox (B9), over the list. Each time it opens anew, with nothing typed before.
  void EditInbox() {
    const auto open = [address = PartOf(route().argument, 0)](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      InboxEdit edit = sidecar.openMailInboxEditViewController(api);
      if (edit) edit.showInbox(address);
      return edit;
    };
    if (editing_) {
      const auto attached = host().attached();
      if (!attached) return;
      editing_->Open([attached, open] { return open(attached->sidecar, *attached->api); });
    } else {
      editing_ = &Hold<InboxEdit, InboxEditSnapshot>(
          open, [this](const InboxEditSnapshot* snapshot) { edit_->Draw(snapshot); });
    }
    edit_->Open();
  }

  void ShowFolder(const std::string& folder) {
    list_->GoToNewest();
    Act([folder](const Mail& mail) { mail.showFolder(folder); });
  }

  static hstring FactsOf(const MailSnapshot& now) {
    hstring kind;
    if (now.inbox_kind == urnet::SidecarMailInboxMain) kind = Loc("burner_inbox_main");
    if (now.inbox_kind == urnet::SidecarMailInboxAgent) kind = Loc("burner_inbox_agent");
    const bool unread = now.unread && (0 < now.unread->count || now.unread->more);
    return FactsLine({now.receiver ? ReceiverText(*now.receiver) : hstring{}, kind,
                      now.receives || now.place.empty() ? hstring{} : Loc("burner_not_receiving"),
                      unread ? Loc("burner_unread_mark") + L" " + UnreadText(*now.unread) : hstring{}});
  }

  void ShowRows(const MailSnapshot& now, bool shown) {
    if (!now.list) return;
    window_.Apply(*now.list, now.rows);
    const auto& rows = window_.rows();
    days_ = DaysOfRows(ValuesOf(now.days), rows.size());
    std::vector<kit::WindowedList::RowId> ids;
    if (shown) {
      ids.reserve(rows.size());
      for (size_t i = 0; i < rows.size(); ++i) {
        ids.push_back({.key = rows[i]->key,
                       .version = DatedVersion(static_cast<uint64_t>(rows[i]->version), days_[i]),
                       .group = days_[i],
                       .title = MailDayText(days_[i])});
      }
    }
    using Edge = kit::WindowedList::Edge;
    const auto edge = [](bool hasMore, const std::string& state) {
      return Edge{.hasMore = hasMore || state == urnet::SidecarListLoading, .failed = state == urnet::SidecarListFailed};
    };
    // it goes on when the person says so, and not as the end comes into view
    list_->Show(ids, now.paused ? Edge{} : edge(now.list->has_older, now.list->older),
                edge(now.list->has_newer, now.list->newer));
  }

  const SharedPtr shared_;
  ListWindow<urnet::SidecarMailRow> window_;
  // each row's day, in the rows' order
  std::vector<std::string> days_;
  // what the bar offers
  bool available_ = false;
  bool edits_ = false;
  bool manages_ = false;
  std::string folder_ = urnet::SidecarMailFolderInbox;
  std::string chip_;

  std::shared_ptr<kit::WindowedList> list_;
  std::shared_ptr<NoticeBar> notice_;
  controls::Button further_{nullptr};
  // the list, over the notice or the button that looks further
  std::unique_ptr<FootedBody> body_;

  // what waits to come in: with nothing to press
  MailCard waits_{MailRowActs{}};

  std::unique_ptr<InboxEditSheet> edit_;
  ControllerHolder<InboxEdit, InboxEditSnapshot>* editing_ = nullptr;
};

}  // namespace

ScreenPtr MakeMailList(const ScreenContext& context, const SharedPtr& shared) {
  auto screen = std::make_shared<MailListScreen>(context, shared);
  screen->Connect();
  return screen;
}

ScreenPtr PreviewMailList(const ScreenContext& context, const std::string& mail, const std::string& edit) {
  auto screen = std::make_shared<MailListScreen>(context, nullptr);
  screen->ShowSample(SnapshotOf<MailSnapshot>(mail).value_or(MailSnapshot{}));
  if (const auto inbox = SnapshotOf<InboxEditSnapshot>(edit)) screen->ShowEdit(*inbox);
  return screen;
}

}  // namespace urnw::sidecar::burner
