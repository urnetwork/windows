// A category (B6): its address and the ones before it, the login of each site with its
// password, code and notes, and the latest of its mail. Rotate address (B13), rotate a
// password (B7), a login's form (B8), who sent to a login's address, pause and burn.
//
// A secret is shown one at a time, and its text is here only while it shows: the
// controller forgets it as the screen leaves, and the snapshot after that clears it.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <chrono>
#include <string>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"
#include "Sidecar/Areas/Burner/LoginEnd.h"
#include "Sidecar/Areas/Burner/MailRow.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

using Category = urnet::SidecarMailCategoryViewController;
using CategorySnapshot = urnet::SidecarMailCategorySnapshot;
using Login = urnet::SidecarMailLogin;

int64_t NowMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
}

class CategoryScreen final : public ControllerScreen<Category, CategorySnapshot> {
 public:
  explicit CategoryScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("burner_category")), adds_(PartOf(context.route.argument, 1) == "add") {
    LoadLook();
  }

  void Connect() {
    Open(
        [label = PartOf(route().argument, 0)](const urnet::Sidecar& sidecar, const urnet::Api& api) {
          Category category = sidecar.openMailCategoryViewController(api);
          if (category) category.showCategory(label);
          return category;
        },
        [](const Category& category) {
          const Zone zone = LocalZone();
          category.setTimeZone(zone.name, zone.offsetSeconds);
        });
  }
  // The text a preview shows of a secret, which no controller gives it.
  void ShowSecret(const hstring& text) { secret_ = drawnPassword_ = text; }

  void HideSecret() override {
    // not one that is still asked for: Windows' own prompt comes in front of this window
    if (!secret_.empty()) {
      secret_ = {};
      held_.reveal.reset();
      Redraw();
      Act([](const Category& category) { category.hideReveal(); });
    }
    if (!drawnPassword_.empty() && held_.password_rotation) {
      hidesPassword_ = true;
      DrawPasswordRotation(*held_.password_rotation);
    }
    TellSecret();
  }

  void Draw(const CategorySnapshot* snapshot) override {
    if (!snapshot) {
      // what the last controller gave goes, and the sheet that may show it
      held_ = {};
      ReadSecret();
      ReadPassword();
      DrawSheet();
      TellSecret();
      page().SetMenu({});
      Show({{.key = "read", .part = kit::Read{.view = ViewOf(std::optional<urnet::SidecarReadState>{}, {})}}});
      return;
    }
    // every snapshot is taken, for its lists are only what changed
    held_ = *snapshot;
    logins_.Take(snapshot->login_list, snapshot->logins);
    mail_.Take(snapshot->mail_list, snapshot->mail);
    if (Uncategorized()) {
      SetTitle(snapshot->name.empty() ? Loc("burner_logins") : NameText(snapshot->name));
    } else if (!snapshot->name.empty()) {
      SetTitle(AddressText(snapshot->name));
    }
    ReadSecret();
    ReadPassword();
    Redraw();
    DrawSheet();
    TellSecret();
    // the form of a new login over it, where the person came for one
    if (adds_ && snapshot->can_add_login) {
      adds_ = false;
      OpenLogin({});
    }
  }

 private:
  // No category, but one saved login without one, or with no name the list of them
  // (owner decision 1159): no address, no mail, and nothing to pause, rotate or burn.
  bool Uncategorized() const { return held_.state == urnet::SidecarMailCategoryLogins; }

  void TellSecret() {
    ShowsSecret(!secret_.empty() || (!drawnPassword_.empty() && !hidesPassword_) || (held_.form && notes_ && !notes_->empty()));
  }

  void Redraw() {
    ReadWords words;
    words.empty = Localized(Uncategorized() ? "burner_category_login_unavailable" : "burner_category_unavailable");
    words.failed = Localized("load_failed");
    const ReadView view = ViewOf(held_.read, words);
    const bool shown = view.body == ReadBody::Content;
    DrawMenu(shown);
    std::vector<kit::Item> items;
    AddSaid(items, "said", CategoryTaskText(held_.task), kit::Tone::Caution);
    items.push_back({.key = "read",
                     .part = kit::Read{.view = view, .skeletonRowCount = 4, .retry = [this] { Refresh(); }}});
    if (shown) {
      AddAddresses(items);
      AddLogins(items);
      if (!Uncategorized()) AddMail(items);
    }
    Show(std::move(items));
  }

  void DrawMenu(bool shown) {
    if (!shown || !held_.can_manage || held_.state == urnet::SidecarMailCategoryBurned) {
      page().SetMenu({});
      return;
    }
    const bool paused = held_.state == urnet::SidecarMailCategoryPaused;
    page().SetMenu(
        {{.label = Loc("burner_category_rotate_address"),
          .run = [this] { Act([](const Category& category) { category.openAddressRotation(); }); }},
         {.label = Loc(paused ? "burner_category_resume" : "burner_category_pause"),
          .run = [this, paused] { Act([paused](const Category& category) { category.setPaused(!paused); }); }},
         {.label = Loc("burner_category_burn"), .run = [this] { AskBurn(); }, .danger = true}});
  }

  void AskBurn() {
    // the one the person confirms, whatever its label is by then
    Ask({.title = Loc("burner_category_burn"),
         .text = Loc("burner_category_burn_line") + L"\n" + Loc("burner_address_bounces"),
         .action = {.label = Loc("burner_category_burn"),
                    .run = [this, label = held_.label] {
                      Act([label](const Category& category) { category.burn(label); });
                    },
                    .danger = true}});
  }

  // The address now, with its Copy, and the ones before it with how long each still
  // receives.
  void AddAddresses(std::vector<kit::Item>& items) {
    const bool paused = held_.state == urnet::SidecarMailCategoryPaused;
    const bool burned = held_.state == urnet::SidecarMailCategoryBurned;
    std::vector<kit::Row> rows;
    for (const auto& address : ValuesOf(held_.addresses)) {
      hstring state;
      if (address.current && paused) {
        state = Loc("burner_paused");
      } else if (address.current && !burned) {
        state = {};
      } else if (!address.receives) {
        state = Loc("burner_category_burned");
      } else if (address.ends_millis != 0) {
        state = Say("burner_address_receives_until", InSentence(DayText(address.ends_millis)));
      }
      rows.push_back({.key = "address:" + address.address,
                      .title = AddressText(address.address),
                      .supporting = state,
                      .end = CopyEnd(winrt::to_hstring(address.address), false)});
    }
    if (!rows.empty()) items.push_back({.key = "addresses", .part = kit::Group{std::move(rows)}});
    if (paused) items.push_back({.key = "paused", .part = kit::Note{Loc("burner_category_pause_line")}});
  }

  kit::End CopyEnd(const hstring& text, bool secret) {
    return kit::End::Act({.label = Loc("copy"), .run = [this, text, secret] { Copy(text, secret); }});
  }

  // ---- logins ----

  void AddLogins(std::vector<kit::Item>& items) {
    // the page of one login is that login, and counts nothing
    if (!Uncategorized() || held_.name.empty()) {
      items.push_back(
          {.key = "sites",
           .part = kit::SectionTitle{
               .text = SayCount("burner_sites", held_.login_count, std::wstring{CountText(held_.login_count)}),
               .action = held_.can_add_login
                             ? std::optional<kit::Action>(kit::Action{.label = Loc("burner_category_add_site"),
                                                                      .run = [this] { OpenLogin({}); }})
                             : std::nullopt}});
    }
    if (!held_.vault_error_id.empty()) {
      items.push_back(MessageItem("vault", WordsOf(VaultKey(held_.vault_error_id)),
                                  kit::Action{.label = Loc("retry"), .run = [this] { Refresh(); }}));
      return;
    }
    if (held_.can_search_logins) {
      items.push_back({.key = "logins-search",
                       .part = kit::Search{.name = Loc("burner_search_title"),
                                           .query = winrt::to_hstring(held_.login_query),
                                           .changed = [this](std::string query) {
                                             Act([query](const Category& category) { category.searchLogins(query); });
                                           }}});
    }
    // a card for each site: its secrets and what is open of them are its own. Many stand
    // under when they last changed.
    const auto& logins = logins_.rows();
    const std::vector<std::string> days = DaysOfRows(ValuesOf(held_.login_days), logins.size());
    for (size_t i = 0; i < logins.size(); ++i) {
      const auto& login = logins[i];
      if (!days[i].empty() && (i == 0 || days[i] != days[i - 1])) {
        items.push_back({.key = "day:" + days[i],
                         .part = kit::SectionTitle{.text = days[i] == urnet::SidecarMailLoginArchived
                                                               ? Loc("burner_category_burned")
                                                               : MailDayText(days[i])}});
      }
      items.push_back({.key = "login:" + login->key, .part = kit::Group{LoginRows(*login)}});
    }
    AddMore(items, "logins-more", logins_.end(),
            [this] { Act([](const Category& category) { category.loadMoreLogins(); }); });
    AddSaid(items, "put-back", PutBackText(), kit::Tone::Caution);
    AddTrash(items, ValuesOf(held_.trash), trashOpen_, IsRunning(held_.trash_task),
             {.toggle =
                  [this] {
                    trashOpen_ = !trashOpen_;
                    Redraw();
                  },
              .putBack =
                  [this](const std::string& key) {
                    putBack_ = key;
                    Act([key](const Category& category) { category.putBack(key); });
                  }});
  }

  // Why a login didn't come back, or that the one which did stands at a burned address and
  // gets no mail there.
  hstring PutBackText() const {
    if (const hstring said = CategoryTaskText(held_.trash_task); !said.empty()) return said;
    for (const auto& login : logins_.rows()) {
      if (login->key == putBack_ && login->group == urnet::SidecarMailLoginArchived) return Loc("burner_login_back_burned");
    }
    return {};
  }

  std::vector<kit::Row> LoginRows(const Login& login) {
    const bool archived = login.group == urnet::SidecarMailLoginArchived;
    const LoginWords words = WordsOfLogin(login.name, login.username, login.address);
    std::vector<kit::Action> menu = LoginMenu(login);
    std::vector<kit::Row> rows;
    rows.push_back({.key = "login:" + login.key,
                    .title = words.isAddress ? AddressText(words.title) : NameText(words.title),
                    .supporting = FactsLine({AddressText(words.under),
                                             archived ? Loc("burner_category_burned") : hstring{}}),
                    .end = menu.empty() ? kit::End{} : kit::End::Menu(std::move(menu))});
    if (login.group == urnet::SidecarMailLoginEarlier) {
      rows.push_back({.key = "earlier:" + login.key,
                      .title = Loc("burner_rotate_update_site"),
                      .supporting = AddressText(login.address),
                      .end = kit::End::Act({.label = Loc("done"), .run = [this, key = login.key] {
                                              Act([key](const Category& category) { category.moveLogin(key); });
                                            }})});
    }
    if (login.has_password) AddSecret(rows, login.key, urnet::SidecarMailSecretPassword, Loc("password_label"));
    if (login.has_code && !archived) AddSecret(rows, login.key, urnet::SidecarMailSecretCode, Loc("burner_code"));
    if (login.has_passkey) {
      rows.push_back({.key = "passkey:" + login.key,
                      .title = Loc("burner_category_passkey"),
                      .end = kit::End::Go(),
                      .press = [this, key = login.key] { context().open({place::kPasskeyUse, key}); }});
    }
    if (Reveals(login.key, urnet::SidecarMailSecretNotes)) {
      AddSecret(rows, login.key, urnet::SidecarMailSecretNotes, Loc("burner_notes"));
    }
    if (login.can_end) {
      rows.push_back({.key = "end:" + login.key,
                      .title = Loc("burner_login_done"),
                      .end = kit::End::Go(),
                      .press = [this, key = login.key] { ReviewEnd(key); }});
    }
    return rows;
  }

  std::vector<kit::Action> LoginMenu(const Login& login) {
    std::vector<kit::Action> menu;
    if (login.has_notes) {
      menu.push_back({.label = Loc("burner_notes"),
                      .run = [this, key = login.key] { Toggle(key, urnet::SidecarMailSecretNotes); }});
    }
    if (held_.can_edit_logins) {
      menu.push_back({.label = Loc("burner_category_edit_login"), .run = [this, key = login.key] { OpenLogin(key); }});
    }
    if (held_.can_edit_logins && login.can_rotate) {
      menu.push_back({.label = Loc("burner_category_rotate_password"), .run = [this, key = login.key] {
                        Act([key](const Category& category) { category.openPasswordRotation(key); });
                      }});
    }
    // without an address no mail came for it
    if (!login.address.empty()) {
      menu.push_back({.label = Loc("burner_login_mail_from"), .run = [this, key = login.key] {
                        Act([key](const Category& category) { category.showUses(key); });
                      }});
    }
    return menu;
  }

  void OpenLogin(const std::string& key) {
    Act([key](const Category& category) { category.openLoginForm(key); });
  }

  bool AsksHere(const std::string& login, std::string_view secret) const {
    return held_.unlock && held_.unlock->entry_id == login && held_.unlock->secret == secret;
  }
  bool Reveals(const std::string& login, std::string_view secret) const {
    return held_.reveal && held_.reveal->entry_id == login && held_.reveal->secret == secret;
  }

  // A secret's row, with Show or Hide, and the text itself under it while it shows. On
  // this computer the daemon asks for the unlock and gives the one text (owner decision 1102):
  // the row waits for it, and says so where the device can't show one.
  void AddSecret(std::vector<kit::Row>& rows, const std::string& login, const std::string& secret,
                 const hstring& name) {
    const std::string key = secret + ":" + login;
    kit::Row row{.key = key, .title = name};
    const auto toggle = [this, login, secret] { Toggle(login, secret); };
    if (AsksHere(login, secret)) {
      // the daemon asks for the unlock on this computer. An ask of the app's is one it can't put.
      row.supporting = Loc("sidecar_state_unavailable");
      row.enabled = false;
      rows.push_back(std::move(row));
      return;
    }
    if (!Reveals(login, secret)) {
      row.end = kit::End::Act({.label = Loc("burner_category_show"), .run = toggle});
      rows.push_back(std::move(row));
      return;
    }
    const std::string state = held_.reveal->read ? held_.reveal->read->state : urnet::SidecarReadUnavailable;
    if (state == urnet::SidecarReadLoading) {
      row.end = kit::End::Busy(name);
    } else if (state == urnet::SidecarReadContent) {
      row.end = kit::End::Act({.label = Loc("bittensor_key_hide"), .run = toggle});
    } else if (state == urnet::SidecarReadFailed) {
      row.supporting = Loc("load_failed");
      row.end = kit::End::Act({.label = Loc("retry"), .run = toggle});
    } else {
      row.supporting =
          Loc(state == urnet::SidecarReadEmpty ? "burner_category_secret_unavailable" : "sidecar_state_unavailable");
      row.enabled = false;
    }
    rows.push_back(std::move(row));
    if (state != urnet::SidecarReadContent || secret_.empty()) return;
    // notes stand as they were written
    rows.push_back({.key = key + ":text",
                    .title = secret_,
                    .code = secret != urnet::SidecarMailSecretNotes,
                    .end = CopyEnd(secret_, true)});
  }

  void Toggle(const std::string& login, const std::string& secret) {
    // the controller hides the one that shows
    Act([login, secret](const Category& category) { category.reveal(login, secret); });
  }

  // The text that shows is asked for once for each reveal, and gone with it.
  void ReadSecret() {
    const auto& reveal = held_.reveal;
    if (!reveal || !reveal->read || reveal->read->state != urnet::SidecarReadContent) {
      if (secretNumber_ != 0) secret_ = {};
      secretNumber_ = 0;
      return;
    }
    if (secretNumber_ == reveal->number) return;
    if (secretNumber_ != 0) secret_ = {};
    secretNumber_ = reveal->number;
    Query<std::string>([number = reveal->number](const Category& category) { return category.revealedText(number); },
                       [this, number = reveal->number](const std::string& text) {
                         if (secretNumber_ != number) return;
                         secret_ = winrt::to_hstring(text);
                         Redraw();
                         TellSecret();
                       });
  }

  // ---- mail ----

  void AddMail(std::vector<kit::Item>& items) {
    items.push_back({.key = "inbox", .part = kit::SectionTitle{.text = Loc("burner_folder_inbox")}});
    mailCard_.Add(items, "mail", mail_.rows());
    items.push_back(AllMailItem(held_.mail_read, held_.mail_unread, {place::kCategoryInbox, held_.label},
                                [this](const Route& route) { context().open(route); }));
  }

  // ---- the step that is open over it: the controller holds one of each, and a sheet
  // takes the window, so a person can open only one ----

  void DrawSheet() {
    const int open = held_.form                ? 1
                     : held_.address_rotation  ? 2
                     : held_.password_rotation ? 3
                     : held_.used_read         ? 4
                     : held_.end               ? 5
                                               : 0;
    if (open_ != open) sheet_.Close();
    open_ = open;
    if (held_.form) {
      DrawLoginForm(*held_.form);
    } else if (held_.address_rotation) {
      DrawAddressRotation(*held_.address_rotation);
    } else if (held_.password_rotation) {
      DrawPasswordRotation(*held_.password_rotation);
    } else if (held_.used_read) {
      DrawUses();
    } else if (held_.end) {
      DrawEnd(*held_.end);
    }
  }

  void ReviewEnd(const std::string& key) {
    Act([key](const Category& category) { category.reviewEnd(key); });
  }

  // Done with a login: what that does, and then how far it is. Closing it stops nothing.
  void DrawEnd(const urnet::SidecarMailLoginEnd& end) {
    const auto close = [this] { Act([](const Category& category) { category.closeEnd(); }); };
    sheet_.Show(root(), context(),
                LoginEndSheet(end, AsksHere(end.entry_id, urnet::SidecarMailSecretEnd),
                              {.review = [this, key = end.entry_id] { ReviewEnd(key); },
                               .end =
                                   [this, key = end.entry_id](int64_t version) {
                                     Act([key, version](const Category& category) { category.endLogin(key, version); });
                                   },
                               .close = close,
                               .openSite =
                                   [this, close](const std::string& url) {
                                     // the page is read before it is opened, in the sheet's place
                                     sheet_.Close([this, url] {
                                       AskLink(context(), root().XamlRoot(), url, {},
                                               [this](const hstring& text) { Copy(text); });
                                     });
                                     close();
                                   }}),
                close);
  }

  // A login's fields (B8). What is typed goes to the controller, and what changed is all
  // that is saved.
  void DrawLoginForm(const urnet::SidecarMailLoginForm& form) {
    const bool enabled = !IsRunning(form.task);
    std::vector<kit::Item> items;
    if (!form.address.empty()) items.push_back({.key = "address", .part = kit::Note{AddressText(form.address)}});
    const auto add = [&](const char* key, const char* label, const std::string& text,
                         void (Category::*edit)(const std::string&) const) {
      items.push_back({.key = key,
                       .part = kit::Field{.label = Loc(label),
                                          .text = winrt::to_hstring(text),
                                          .enabled = enabled,
                                          .edited = [this, edit](std::string typed) {
                                            Act([edit, typed](const Category& category) { (category.*edit)(typed); });
                                          }}});
    };
    add("site", "burner_category_site", form.name, &Category::editLoginName);
    add("username", "hotspot_proxy_username", form.username, &Category::editLoginUsername);
    items.push_back({.key = "password",
                     .part = kit::Field{.label = Loc("password_label"),
                                        .secret = true,
                                        .enabled = enabled,
                                        .line = form.has_password ? Loc("burner_category_password_keep") : hstring{},
                                        .edited = [this](std::string typed) {
                                          Act([typed](const Category& category) { category.editLoginPassword(typed); });
                                        }}});
    AddNotes(items, form, enabled);
    AddSaid(items, "said", CategoryTaskText(form.task), kit::Tone::Caution);
    sheet_.Show(root(), context(),
                Loc(form.entry_id.empty() ? "burner_category_add_site" : "burner_category_edit_login"),
                std::move(items),
                {.label = Loc("save"),
                 .run = [this] { Act([](const Category& category) { category.saveLogin(); }); },
                 .enabled = form.can_save || !enabled,
                 .busy = !enabled},
                [this] { Act([](const Category& category) { category.closeLoginForm(); }); });
  }

  // A login's notes are changed only once the person saw them.
  void AddNotes(std::vector<kit::Item>& items, const urnet::SidecarMailLoginForm& form, bool enabled) {
    const auto show = [this] { Act([](const Category& category) { category.showLoginNotes(); }); };
    const bool added = form.entry_id.empty();
    if (!added && !form.notes) {
      notes_.reset();
      if (AsksHere(form.entry_id, urnet::SidecarMailSecretNotes)) {
        items.push_back(MessageItem("notes-unavailable", Loc("sidecar_state_unavailable")));
        return;
      }
      items.push_back(
          {.key = "edit-notes", .part = kit::Actions{{{.label = Loc("burner_category_edit_notes"), .run = show}}}});
      return;
    }
    const bool hasNotes = !added && form.notes->state != urnet::SidecarReadEmpty;
    if (hasNotes) {
      ReadWords words;
      words.failed = Localized("load_failed");
      ReadView view = ViewOf(form.notes, words);
      if (view.body == ReadBody::Content && !notes_) {
        AskNotes();
        view = ReadView{};
      }
      if (view.body != ReadBody::Content) {
        items.push_back({.key = "notes-read",
                         .part = kit::Read{.view = view, .skeletonRowCount = 1, .retry = show, .inCard = true}});
        return;
      }
    }
    items.push_back({.key = "notes",
                     .part = kit::Field{.label = Loc("burner_notes"),
                                        .text = hasNotes ? *notes_ : hstring{},
                                        .lines = 3,
                                        .enabled = enabled,
                                        .edited = [this](std::string typed) {
                                          Act([typed](const Category& category) { category.editLoginNotes(typed); });
                                        }}});
  }

  void AskNotes() {
    Query<std::string>([](const Category& category) { return category.loginNotes(); },
                       [this](const std::string& text) {
                         if (!held_.form || notes_) return;
                         notes_ = winrt::to_hstring(text);
                         DrawLoginForm(*held_.form);
                         TellSecret();
                       });
  }

  // Rotate address (B13): what becomes of the old one, and after it which sites are to be
  // told.
  void DrawAddressRotation(const urnet::SidecarMailAddressRotation& rotation) {
    const auto close = [this] { Act([](const Category& category) { category.closeAddressRotation(); }); };
    const bool running = IsRunning(rotation.task);
    std::vector<kit::Item> items;
    kit::Action action{.label = Loc("done"), .run = close};
    if (!rotation.address.empty()) {
      const hstring until = rotation.ends_millis == 0
                                ? Loc("burner_category_burned")
                                : Say("burner_address_receives_until", InSentence(DayText(rotation.ends_millis)));
      items.push_back({.key = "addresses",
                       .part = kit::Group{{{.key = "now",
                                            .title = AddressText(rotation.address),
                                            .end = CopyEnd(winrt::to_hstring(rotation.address), false)},
                                           {.key = "before",
                                            .title = AddressText(rotation.previous_address),
                                            .supporting = until}}}});
      items.push_back({.key = "line", .part = kit::Note{Loc("burner_rotate_update_sites")}});
    } else {
      items.push_back({.key = "line", .part = kit::Note{Loc("burner_rotate_address_line")}});
      items.push_back({.key = "mode",
                       .part = kit::Group{{{.key = "stop-now",
                                            .title = Loc("burner_rotate_stop_now"),
                                            .end = kit::End::Switch(rotation.stop_now,
                                                                    [this](bool now) {
                                                                      Act([now](const Category& category) {
                                                                        category.setStopNow(now);
                                                                      });
                                                                    }),
                                            .enabled = !rotation.mode_locked && !running}}}});
      if (rotation.stop_now) items.push_back({.key = "bounces", .part = kit::Note{Loc("burner_address_bounces")}});
      AddSaid(items, "said", CategoryTaskText(rotation.task), kit::Tone::Caution);
      action = {.label = Loc("burner_category_rotate_address"),
                .run =
                    [this, label = held_.label] {
                      Act([label](const Category& category) { category.rotateAddress(label); });
                    },
                .danger = rotation.stop_now,
                .enabled = rotation.can_rotate || running,
                .busy = running};
    }
    sheet_.Show(root(), context(), Loc("burner_category_rotate_address"), std::move(items), std::move(action), close);
  }

  // Rotate password (B7). The new one shows, since the person types it on the site.
  void DrawPasswordRotation(const urnet::SidecarMailPasswordRotation& rotation) {
    const auto close = [this] { Act([](const Category& category) { category.closePasswordRotation(); }); };
    const auto redraw = [this] { Act([](const Category& category) { category.redrawPassword(); }); };
    const bool done = rotation.task && rotation.task->state == urnet::SidecarMailTaskDone;
    const bool running = IsRunning(rotation.task);
    std::vector<kit::Item> items;
    ReadWords words;
    words.failed = Localized("load_failed");
    ReadView view = ViewOf(rotation.drawn, words);
    // one that was sent keeps its outcome over a page that went, and not its password
    const bool gone = view.body == ReadBody::Content && !rotation.has_password;
    if (!gone && view.body == ReadBody::Content && drawnPassword_.empty()) view = ReadView{};
    items.push_back(
        {.key = "read", .part = kit::Read{.view = view, .skeletonRowCount = 1, .retry = redraw, .inCard = true}});
    if (!gone && view.body == ReadBody::Content) {
      std::vector<kit::Row> rows;
      kit::Row label{.key = "password", .title = Loc("password_label")};
      if (rotation.can_draw) {
        label.end = kit::End::Act({.label = Loc("burner_rotate_another"), .run = redraw});
      }
      rows.push_back(std::move(label));
      if (hidesPassword_) {
        rows.push_back({.key = "hidden-password",
                        .title = Loc("password_label"),
                        .end = kit::End::Act({.label = Loc("burner_category_show"), .run = [this] {
                                                hidesPassword_ = false;
                                                if (held_.password_rotation) DrawPasswordRotation(*held_.password_rotation);
                                                TellSecret();
                                              }})});
      } else {
        rows.push_back({.key = "new-password",
                        .title = drawnPassword_,
                        .code = true,
                        .end = CopyEnd(drawnPassword_, true)});
      }
      items.push_back({.key = "drawn", .part = kit::Group{std::move(rows)}});
    }
    if (rotation.can_draw && !rules_) {
      // most sites take the one drawn first
      items.push_back({.key = "change-rules",
                       .part = kit::Actions{{{.label = Loc("burner_password_rules"), .run = [this] {
                                                rules_ = true;
                                                if (held_.password_rotation) DrawPasswordRotation(*held_.password_rotation);
                                              }}}}});
    } else if (rotation.can_draw) {
      kit::Filters lengths{.toggled = [this](const std::string& key, bool) { SetLength(std::stoi(key)); }};
      for (const int length : {12, 16, 24, 32}) {
        lengths.filters.push_back({std::to_string(length), CountText(length), rotation.length == length});
      }
      items.push_back({.key = "length-title", .part = kit::Note{Loc("burner_password_length")}});
      items.push_back({.key = "length", .part = std::move(lengths)});
      items.push_back({.key = "rules",
                       .part = kit::Filters{.filters = {{"capital", Loc("burner_password_capitals"), rotation.capital},
                                                        {"digits", Loc("burner_password_numbers"), rotation.digits},
                                                        {"symbols", Loc("burner_password_symbols"), rotation.symbols}},
                                            .toggled = [this](const std::string& key, bool on) { SetRule(key, on); }}});
    }
    items.push_back({.key = "line",
                     .part = kit::Note{Say(done ? "burner_rotate_password_update" : "burner_rotate_password_line",
                                           InSentence(rotation.name))}});
    AddSaid(items, "said", CategoryTaskText(rotation.task), kit::Tone::Caution);
    kit::Action action{.label = Loc("done"), .run = close};
    if (!done) {
      action = {.label = Loc("burner_category_rotate_password"),
                .run =
                    [this] {
                      // it goes into the login's notes, before the password it replaced, so it is
                      // plain text, without the marks a sentence on the screen has
                      const std::string note =
                          winrt::to_string(Format("burner_rotate_password_note", std::wstring{DayText(NowMillis())}));
                      Act([note](const Category& category) { category.rotatePassword(note); });
                    },
                .enabled = rotation.can_rotate || running,
                .busy = running};
    }
    sheet_.Show(root(), context(), Loc("burner_category_rotate_password"), std::move(items), std::move(action), close);
  }

  void SetLength(int length) {
    if (!held_.password_rotation) return;
    const urnet::SidecarMailPasswordRotation& now = *held_.password_rotation;
    Act([length, capital = now.capital, digits = now.digits, symbols = now.symbols](const Category& category) {
      category.setPasswordRules(length, capital, digits, symbols);
    });
  }

  void SetRule(const std::string& key, bool on) {
    if (!held_.password_rotation) return;
    const urnet::SidecarMailPasswordRotation& now = *held_.password_rotation;
    Act([length = now.length, capital = key == "capital" ? on : now.capital, digits = key == "digits" ? on : now.digits,
         symbols = key == "symbols" ? on : now.symbols](const Category& category) {
      category.setPasswordRules(length, capital, digits, symbols);
    });
  }

  // The password drawn, asked for once for each.
  void ReadPassword() {
    const auto& rotation = held_.password_rotation;
    if (!rotation) rules_ = false;
    if (!rotation || !rotation->has_password) {
      if (drawNumber_) drawnPassword_ = {};
      drawNumber_.reset();
      return;
    }
    if (drawNumber_ == rotation->draw_number) return;
    drawNumber_ = rotation->draw_number;
    Query<std::string>([](const Category& category) { return category.newPassword(); },
                       [this, number = rotation->draw_number](const std::string& text) {
                         if (drawNumber_ != number || !held_.password_rotation) return;
                         drawnPassword_ = winrt::to_hstring(text);
                         hidesPassword_ = false;
                         DrawPasswordRotation(*held_.password_rotation);
                         TellSecret();
                       });
  }

  // Where a login's address got mail from.
  void DrawUses() {
    ReadWords words;
    words.empty = Localized("burner_no_mail");
    words.failed = Localized("load_failed");
    std::vector<kit::Item> items;
    items.push_back({.key = "read",
                     .part = kit::Read{.view = ViewOf(held_.used_read, words),
                                       .skeletonRowCount = 2,
                                       .retry =
                                           [this, key = held_.used_entry_id] {
                                             Act([key](const Category& category) { category.showUses(key); });
                                           },
                                       .inCard = true}});
    std::vector<kit::Row> rows;
    for (const auto& use : ValuesOf(held_.used)) rows.push_back({.key = use.domain, .title = AddressText(use.domain)});
    if (!rows.empty()) items.push_back({.key = "domains", .part = kit::Group{std::move(rows)}});
    sheet_.Show(root(), context(), Loc("burner_login_mail_from"), std::move(items), {},
                [this] { Act([](const Category& category) { category.hideUses(); }); });
  }

  CategorySnapshot held_;
  HeldList<Login> logins_;
  HeldList<urnet::SidecarMailRow> mail_;
  bool adds_ = false;
  // the text of the reveal that shows
  hstring secret_;
  int64_t secretNumber_ = 0;
  // the password that Rotate password drew
  hstring drawnPassword_;
  std::optional<int64_t> drawNumber_;
  // it is behind its Show
  bool hidesPassword_ = false;
  // the person is changing how it is drawn
  bool rules_ = false;
  // the notes of the login whose form is open, once the person asked for them
  std::optional<hstring> notes_;

  MailCard mailCard_{{.open = [this](const std::string& key) { context().open({place::kMessage, key}); },
                      .copyCode = [this](const hstring& code) { Copy(code, true); }}};
  // the logins in Trash show, and the one that was put back last
  bool trashOpen_ = false;
  std::string putBack_;
  int open_ = 0;
  SheetSlot sheet_;
};

}  // namespace

ScreenPtr MakeCategory(const ScreenContext& context) {
  auto screen = std::make_shared<CategoryScreen>(context);
  screen->Connect();
  return screen;
}

ScreenPtr PreviewCategory(const ScreenContext& context, const std::string& category, const std::string& secret) {
  auto screen = std::make_shared<CategoryScreen>(context);
  screen->ShowSecret(winrt::to_hstring(secret));
  screen->ShowSample(SnapshotOf<CategorySnapshot>(category).value_or(CategorySnapshot{}));
  return screen;
}

}  // namespace urnw::sidecar::burner
