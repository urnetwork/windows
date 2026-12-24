// New category (B8): the site it is for, or one of the categories there are, and the
// address and password that were made.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <string>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

using NewCategory = urnet::SidecarNewCategoryViewController;
using NewCategorySnapshot = urnet::SidecarNewCategorySnapshot;

class NewCategoryScreen final : public ControllerScreen<NewCategory, NewCategorySnapshot> {
 public:
  explicit NewCategoryScreen(const ScreenContext& context) : ControllerScreen(context, Loc("burner_new_category")) {
    LoadLook();
  }

  void Connect() {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      return sidecar.openNewCategoryViewController(api);
    });
  }

  void Draw(const NewCategorySnapshot* snapshot) override {
    if (!snapshot) {
      held_ = {};
      ReadPassword();
      ShowsSecret(false);
      page().SetFoot({});
      Show({{.key = "read", .part = kit::Read{.view = ViewOf(std::optional<urnet::SidecarReadState>{}, {})}}});
      return;
    }
    held_ = *snapshot;
    choices_.Take(snapshot->choice_list, snapshot->choices);
    SetTitle(Loc(held_.created ? "burner_category_created" : "burner_new_category"));
    ReadPassword();
    Redraw();
    TellSecret();
  }
  void HideSecret() override {
    if (password_.empty()) return;
    hidesPassword_ = true;
    Redraw();
    TellSecret();
  }

 private:
  void TellSecret() { ShowsSecret(!password_.empty() && !hidesPassword_); }

  void Redraw() {
    // no address that the mail's own device wouldn't take
    if (held_.receiver && held_.receiver->mode == urnet::SidecarMailPlaceElsewhere) {
      page().SetFoot({});
      Show({{.key = "elsewhere",
             .part = MailElsewhere(
                 held_.receiver, [this] { OpenPairing(context()); }, [this] { OpenStoreIndexer(context()); })}});
      return;
    }
    ReadWords words;
    words.empty = Localized("burner_mail_off");
    words.failed = Localized("load_failed");
    const ReadView view = ViewOf(held_.read, words);
    std::vector<kit::Item> items;
    items.push_back({.key = "read",
                     .part = kit::Read{.view = view, .skeletonRowCount = 4, .retry = [this] { Refresh(); }}});
    if (view.body != ReadBody::Content) {
      page().SetFoot({});
      Show(std::move(items));
      return;
    }
    if (!held_.vault_error_id.empty()) items.push_back(MessageItem("vault", WordsOf(VaultKey(held_.vault_error_id))));
    if (held_.created) {
      AddCreated(items, *held_.created);
    } else {
      AddForm(items);
    }
    AddSaid(items, "said", CategoryTaskText(held_.task), kit::Tone::Caution);
    DrawFoot();
    Show(std::move(items));
  }

  void AddForm(std::vector<kit::Item>& items) {
    const bool running = IsRunning(held_.task);
    items.push_back({.key = "site",
                     .part = kit::Field{.label = Loc("burner_category_site"),
                                        .enabled = !running,
                                        .line = Loc("burner_coming_new_category_line"),
                                        .edited =
                                            [this](std::string text) {
                                              Act([text](const NewCategory& category) { category.editSite(text); });
                                            },
                                        .entered = held_.can_create && !running ? std::function<void()>([this] { Create(); })
                                                                                : std::function<void()>{}}});
    if (choices_.rows().empty() && !held_.can_search) return;
    items.push_back({.key = "existing", .part = kit::SectionTitle{.text = Loc("burner_category_use_existing")}});
    if (held_.can_search) {
      items.push_back({.key = "search",
                       .part = kit::Search{.name = Loc("burner_search_title"),
                                           .query = winrt::to_hstring(held_.query),
                                           .changed = [this](std::string query) {
                                             Act([query](const NewCategory& category) { category.search(query); });
                                           }}});
    }
    std::vector<kit::Row> rows;
    for (const auto& choice : choices_.rows()) {
      rows.push_back({.key = choice->key,
                      .title = NameText(choice->name),
                      .supporting = AddressText(choice->address),
                      .end = kit::End::Go(),
                      // its form for a new login opens over it
                      .press = [this, key = choice->key] {
                        context().open({place::kCategory, JoinParts({key, "add"})});
                      }});
    }
    if (!rows.empty()) items.push_back({.key = "choices", .part = kit::Group{std::move(rows)}});
    AddMore(items, "more", choices_.end(), [this] { Act([](const NewCategory& category) { category.loadMore(); }); });
  }

  // The address that was made and, once drawn, its login's password. A device that can't
  // make or show one says so on the row.
  void AddCreated(std::vector<kit::Item>& items, const urnet::SidecarMailNewCategory& made) {
    std::vector<kit::Row> rows;
    rows.push_back({.key = "address",
                    .title = AddressText(made.address),
                    .end = kit::End::Act({.label = Loc("copy"), .run = [this, text = winrt::to_hstring(made.address)] {
                                            Copy(text);
                                          }})});
    if (made.has_password && !password_.empty() && hidesPassword_) {
      rows.push_back({.key = "password-hidden",
                      .title = Loc("password_label"),
                      .end = kit::End::Act({.label = Loc("burner_category_show"), .run = [this] {
                                              hidesPassword_ = false;
                                              Redraw();
                                              TellSecret();
                                            }})});
    } else if (made.has_password && !password_.empty()) {
      rows.push_back({.key = "password-text",
                      .title = password_,
                      .code = true,
                      .end = kit::End::Act({.label = Loc("copy"), .run = [this] { Copy(password_, true); }})});
    } else if (!made.login_missing) {
      kit::Row row{.key = "password", .title = Loc("password_label")};
      if (IsRunning(made.password_task)) {
        row.end = kit::End::Busy(Loc("password_label"));
      } else if (made.can_add_password) {
        row.end = kit::End::Act({.label = Loc("create"), .run = [this] {
                                   Act([](const NewCategory& category) { category.addPassword(); });
                                 }});
      } else {
        row.supporting = Loc("sidecar_state_unavailable");
        row.enabled = false;
      }
      rows.push_back(std::move(row));
    }
    items.push_back({.key = "made", .part = kit::Group{std::move(rows)}});
    if (made.login_missing) items.push_back({.key = "missing", .part = kit::Note{Loc("burner_category_partial")}});
    AddSaid(items, "made-said", CategoryTaskText(made.password_task), kit::Tone::Caution);
  }

  void DrawFoot() {
    const bool missing = held_.created && held_.created->login_missing;
    if (held_.created && !missing) {
      page().SetFoot({{.label = Loc("burner_category_open"), .run = [this, label = held_.created->label] {
                         context().open({place::kCategory, label});
                       }}});
      return;
    }
    const bool running = IsRunning(held_.task);
    page().SetFoot({{.label = Loc(missing || IsWaiting(held_.task) ? "retry" : "create"),
                     .run = [this] { Create(); },
                     .enabled = held_.can_create || running,
                     .busy = running}});
  }

  void Create() {
    Act([](const NewCategory& category) { category.create(); });
  }

  // The password that was made is asked for once, and goes as the controller forgets it.
  void ReadPassword() {
    if (!held_.created || !held_.created->has_password) {
      asked_ = false;
      password_ = {};
      return;
    }
    if (asked_) return;
    asked_ = true;
    Query<std::string>([](const NewCategory& category) { return category.newPassword(); },
                       [this](const std::string& text) {
                         if (!asked_ || !held_.created) return;
                         password_ = winrt::to_hstring(text);
                         hidesPassword_ = false;
                         Redraw();
                         TellSecret();
                       });
  }

  NewCategorySnapshot held_;
  HeldList<urnet::SidecarMailCategoryChoice> choices_;
  hstring password_;
  // it is behind its Show
  bool hidesPassword_ = false;
  bool asked_ = false;
};

}  // namespace

ScreenPtr MakeNewCategory(const ScreenContext& context) {
  auto screen = std::make_shared<NewCategoryScreen>(context);
  screen->Connect();
  return screen;
}

ScreenPtr PreviewNewCategory(const ScreenContext& context, const std::string& category) {
  auto screen = std::make_shared<NewCategoryScreen>(context);
  screen->ShowSample(SnapshotOf<NewCategorySnapshot>(category).value_or(NewCategorySnapshot{}));
  return screen;
}

}  // namespace urnw::sidecar::burner
