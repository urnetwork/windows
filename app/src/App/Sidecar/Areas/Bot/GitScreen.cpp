// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/GitScreen.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/GitKeyForm.h"
#include "Sidecar/Areas/Bot/GitWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Links.h"

namespace urnw::sidecar::bot {

using kit::hstring;
using pages::Loc;

namespace {

using Controller = urnet::SidecarGitViewController;
using Snapshot = urnet::SidecarGitSnapshot;
using Key = urnet::SidecarGitKey;
using Host = urnet::SidecarGitHost;
using Repository = urnet::SidecarGitRepository;
// not Ask, which is the screen's own question
using GitAsk = urnet::SidecarGitAsk;

// The rows of the list, by what they are of.
constexpr char kKeyRow[] = "key-";
constexpr char kRepositoryRow[] = "repository-";
constexpr char kHostRow[] = "host-";

// What the person opened over the page.
constexpr char kPersonForm[] = "person";
constexpr char kAddKey[] = "add-key";
constexpr char kReplaceKey[] = "replace-key";
constexpr char kRemoveKey[] = "remove-key";
constexpr char kAddRepository[] = "add-repository";
constexpr char kChooseKey[] = "choose-key";
constexpr char kCloudComputers[] = "cloud-computers";
constexpr char kRemoveRepository[] = "remove-repository";
constexpr char kAddHost[] = "add-host";
constexpr char kRemoveHost[] = "remove-host";
// What the controller opened: a question on the way, and a new key's way to its host.
constexpr std::string_view kAskSheet = "ask\n";
constexpr std::string_view kStepsSheet = "steps\n";

// The form an address has: nobody's own, and the same in every language.
constexpr wchar_t kAddressExample[] = L"git@git.example:owner/name";
constexpr wchar_t kHostExample[] = L"git.example";

bool IsBlank(const std::string& text) { return text.find_first_not_of(" \t\r\n") == std::string::npos; }

// An address as two of them are compared: without the space around it, in small letters.
std::string Folded(const std::string& text) {
  const size_t first = text.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return {};
  std::string folded = text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
  for (char& letter : folded) {
    if ('A' <= letter && letter <= 'Z') letter = static_cast<char>(letter - 'A' + 'a');
  }
  return folded;
}

// Names of repositories, each whole and on a line of its own.
hstring PathLines(const std::vector<std::string>& names) {
  std::wstring lines;
  for (const std::string& name : names) {
    if (!lines.empty()) lines += L"\n";
    lines += PathText(name);
  }
  return hstring{lines};
}

// Where this device stands with a host.
hstring HostWords(const Host& host) {
  if (host.known) return Loc("git_host_known");
  if (0 < host.confirmed_at_millis) return Say("git_host_confirmed", InSentence(AgoText(host.confirmed_at_millis)));
  return Loc("git_refused_host_unknown");
}

class GitScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit GitScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("git_title")),
        toPerson_(context.route.argument == kGitPerson),
        sheet_([this](const std::string& sheet) { return DrawSheet(sheet); },
               [this](const std::string& sheet) { LeftSheet(sheet); }) {
    LoadLook();
  }

  void OpenController() {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openGitViewController(api); });
  }

  // A preview with `row`'s page, or with `form` about it, open.
  void ShowGitSample(const Snapshot& sample, const std::string& row, const std::string& form) {
    detail_ = row;
    ShowSample(sample);
    if (!form.empty()) OpenForm(form);
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    shown_ = snapshot ? std::optional(*snapshot) : std::nullopt;
    const std::string notice = shown_ ? shown_->notice_id : std::string();
    // a form closes once what it asked for is done, and stays with why where it wasn't
    if (notice != notice_ && GitNoticeIsDone(notice)) form_.clear();
    notice_ = notice;
    if (toPerson_ && shown_ && shown_->can_change) {
      toPerson_ = false;
      OpenForm(kPersonForm);
      return;
    }
    DrawAll();
  }

 private:
  static ReadWords Words(const Snapshot* now) {
    ReadWords words{.failed = std::wstring(Loc("load_failed"))};
    if (now && now->read && !now->read->error_id.empty()) {
      words.unavailable = std::wstring(GitRefusalWords(now->read->error_id));
    }
    return words;
  }

  void DrawAll() {
    Show(ListItems());
    DrawDetail();
    const std::string wanted = Wanted();
    // the form of a key is there as long as its sheet
    if (!IsOfKey(wanted)) {
      keyForm_.reset();
      keyFormOf_.clear();
    } else if (keyFormOf_ != wanted) {
      keyFormOf_ = wanted;
      const Key* replaced = wanted == kReplaceKey ? KeyOf(detail_) : nullptr;
      keyForm_ = std::make_unique<GitKeyForm>(
          GitKeyForm::Calls{.act = [this](std::function<void(const Controller&)> act) { Act(std::move(act)); },
                            .changed = [this] { DrawAll(); }},
          replaced ? replaced->key : std::string(), replaced ? replaced->name : std::string());
    }
    sheet_.Show(root(), context(), wanted);
    // a picked file's name and a passphrase's length are nobody else's either
    ShowsSecret(keyForm_ != nullptr);
  }

  // ---- what is open ----

  bool IsIdle() const { return shown_->act_id.empty(); }

  template <class One>
  static const One* Find(const std::optional<std::vector<One>>& all, std::string One::*name, std::string_view row,
                         std::string_view kind) {
    if (!row.starts_with(kind)) return nullptr;
    row.remove_prefix(kind.size());
    const auto& ones = ValuesOf(all);
    const auto found = std::ranges::find(ones, row, name);
    return found == ones.end() ? nullptr : &*found;
  }
  const Key* KeyOf(const std::string& row) const { return Find(shown_->keys, &Key::key, row, kKeyRow); }
  const Repository* RepositoryOf(const std::string& row) const {
    return Find(shown_->repositories, &Repository::name, row, kRepositoryRow);
  }
  const Host* HostOf(const std::string& row) const { return Find(shown_->hosts, &Host::name, row, kHostRow); }

  // Whether what the person's form is about is still there.
  bool HasFormSubject() const {
    if (form_ == kReplaceKey || form_ == kRemoveKey) return KeyOf(detail_) != nullptr;
    if (form_ == kChooseKey || form_ == kCloudComputers || form_ == kRemoveRepository) {
      return RepositoryOf(detail_) != nullptr;
    }
    if (form_ == kRemoveHost) return HostOf(detail_) != nullptr;
    return true;
  }
  // The sheet that is to be open. The controller's own come first: a question, then the
  // key that goes to a host.
  std::string Wanted() const {
    if (!shown_) return {};
    if (shown_->ask) {
      const GitAsk& ask = *shown_->ask;
      std::string sheet = std::string(kAskSheet) + ask.id + "\n" + ask.host_name + "\n" + ask.repository_name;
      // another key is another question
      if (ask.fingerprint) sheet += "\n" + AskedBy(*ask.fingerprint);
      return sheet;
    }
    if (shown_->new_key) return std::string(kStepsSheet) + shown_->new_key->key;
    return HasFormSubject() ? form_ : std::string();
  }
  bool IsOfKey(const std::string& sheet) const {
    return sheet == kAddKey || sheet == kReplaceKey ||
           (sheet.starts_with(kAskSheet) && shown_->ask->id == urnet::SidecarGitAskNoKey);
  }

  // What is said of the last act isn't said of the next one.
  void ForgetNotice() {
    if (shown_) {
      shown_->notice_id.clear();
      shown_->refusal_id.clear();
    }
    Act([](const Controller& c) { c.dismissNotice(); });
  }

  void OpenForm(const std::string& form) {
    form_ = form;
    typed_.clear();
    if (form == kPersonForm && shown_) {
      const auto& offered = shown_->person ? shown_->person : shown_->suggested;
      name_ = offered ? offered->name : std::string();
      email_ = offered ? offered->email : std::string();
      makes_ = true;
    }
    ForgetNotice();
    DrawAll();
  }
  std::function<void()> Opens(const char* form) {
    return [this, form] { OpenForm(form); };
  }

  void OpenDetail(const std::string& row) {
    detail_ = row;
    form_.clear();
    ForgetNotice();
    DrawAll();
  }

  void LeftSheet(const std::string& sheet) {
    if (keyForm_) keyForm_->Clear();
    if (sheet.starts_with(kAskSheet)) {
      Act([](const Controller& c) { c.cancelAsk(); });
    } else if (sheet.starts_with(kStepsSheet)) {
      Act([](const Controller& c) { c.dismissNotice(); });
    } else {
      OpenForm({});
    }
  }

  // ---- the page (T78) ----

  std::vector<kit::Item> ListItems() {
    std::vector<kit::Item> items;
    const Snapshot* now = shown_ ? &*shown_ : nullptr;
    // an open page says it itself
    if (now && !IsDetailOpen()) AddNotice(items);
    kit::Item read = ReadItem(now, Words(now));
    std::get<kit::Read>(read.part).skeletonRowCount = 4;
    items.push_back(std::move(read));
    if (now && HasContent(*now)) {
      if (!now->off_id.empty()) items.push_back(MessageItem("off", GitRefusalWords(now->off_id)));
      AddPerson(items);
      AddKeys(items);
      AddRepositories(items);
      AddHosts(items);
      if (0 < now->unread_count) {
        items.push_back({.key = "unread", .part = kit::Note{CountOf("git_unread_count", now->unread_count)}});
      }
    }
    AddSignIns(items);
    return items;
  }

  // A sheet that is open says what came of its own act.
  void AddNotice(std::vector<kit::Item>& items) {
    if (!Wanted().empty()) return;
    const hstring words = GitNoticeWords(*shown_);
    if (words.empty()) return;
    items.push_back(NoticeItem("notice", words, GitNoticeIsDone(shown_->notice_id) ? kit::Tone::Good : kit::Tone::Danger,
                               [this] { Act([](const Controller& c) { c.dismissNotice(); }); }));
  }

  // The same in a sheet, of the act that wasn't done.
  void AddFormNotice(std::vector<kit::Item>& items) const {
    if (!GitNoticeIsDone(shown_->notice_id)) AddSaid(items, "refused", GitNoticeWords(*shown_), kit::Tone::Danger);
  }

  void AddPerson(std::vector<kit::Item>& items) {
    const auto& person = shown_->person;
    kit::Row row{.key = "person-row",
                 .title = Loc("git_person"),
                 .supporting = person ? FactsLine({NameText(person->name), PathText(person->email)})
                                      : Loc("git_person_none")};
    if (shown_->can_change) {
      row.end = kit::End::Go();
      row.press = Opens(kPersonForm);
    }
    if (!person && !shown_->ask_person_id.empty()) {
      row.end = kit::End::Chip(Loc("git_person_needed"), kit::Tone::Caution);
    }
    items.push_back({.key = "person", .part = kit::Group{{std::move(row)}}});
  }

  void AddTitle(std::vector<kit::Item>& items, const std::string& key, const hstring& text, const char* add) {
    kit::SectionTitle title{.text = text};
    if (shown_->can_change) title.action = kit::Action{.label = Loc("add"), .run = Opens(add)};
    items.push_back({.key = key, .part = std::move(title)});
  }

  // Leads to its page, and shows what is on its way with it.
  void Leads(kit::Row& row, const std::string& name) {
    row.end = !shown_->act_key.empty() && shown_->act_key == name ? kit::End::Busy(row.title) : kit::End::Go();
    row.press = [this, key = row.key] { OpenDetail(key); };
  }

  void AddKeys(std::vector<kit::Item>& items) {
    AddTitle(items, "keys-title", Loc("git_keys"), kAddKey);
    kit::Group group;
    for (const Key& key : ValuesOf(shown_->keys)) {
      kit::Row row{.key = kKeyRow + key.key, .title = GitKeyName(key), .supporting = GitKeyLine(key)};
      if (row.supporting.empty() && key.fingerprint) row.supporting = GitFingerprintText(*key.fingerprint);
      Leads(row, key.key);
      group.rows.push_back(std::move(row));
    }
    items.push_back(group.rows.empty() ? MessageItem("keys-none", Loc("git_refused_no_key"))
                                       : kit::Item{.key = "keys", .part = std::move(group)});
    items.push_back({.key = "keys-note", .part = kit::Note{Loc("git_keys_note")}});
  }

  void AddRepositories(std::vector<kit::Item>& items) {
    AddTitle(items, "repositories-title", Loc("git_repositories"), kAddRepository);
    kit::Group group;
    for (const Repository& repository : ValuesOf(shown_->repositories)) {
      // two of them differ at the end of the name, so it is never cut
      kit::Row row{.key = kRepositoryRow + repository.name, .title = PathText(repository.name), .whole = true};
      if (!repository.blocked_id.empty()) {
        row.supporting = GitRefusalWords(repository.blocked_id, repository.host_name);
      }
      Leads(row, repository.name);
      group.rows.push_back(std::move(row));
    }
    items.push_back(group.rows.empty() ? MessageItem("repositories-none", Loc("git_repositories_none"))
                                       : kit::Item{.key = "repositories", .part = std::move(group)});
    items.push_back({.key = "repositories-note", .part = kit::Note{Loc("git_repositories_note")}});
  }

  void AddHosts(std::vector<kit::Item>& items) {
    AddTitle(items, "hosts-title", Loc("git_hosts"), kAddHost);
    kit::Group group;
    for (const Host& host : ValuesOf(shown_->hosts)) {
      const bool away = host.needs_own_connection && !host.own_connection;
      kit::Row row{.key = kHostRow + host.name,
                   .title = PathText(host.name),
                   .whole = true,
                   .supporting = away ? Loc("git_refused_own_connection") : HostWords(host)};
      Leads(row, host.name);
      group.rows.push_back(std::move(row));
    }
    if (!group.rows.empty()) items.push_back({.key = "hosts", .part = std::move(group)});
    items.push_back({.key = "hosts-note", .part = kit::Note{Loc("git_hosts_note")}});
  }

  // The other credentials an agent's tools use, each on the page that has it already. They
  // stay whatever becomes of git.
  void AddSignIns(std::vector<kit::Item>& items) {
    items.push_back({.key = "sign-ins-title", .part = kit::SectionTitle{Loc("git_sign_ins")}});
    const auto leads = [this](const char* key, const hstring& title, const Route& route) {
      return kit::Row{.key = key, .title = title, .end = kit::End::Go(), .press = [this, route] {
                        this->context().open(route);
                      }};
    };
    items.push_back(
        {.key = "sign-ins",
         .part = kit::Group{{leads("to-services", Loc("settings_connected_services"), {"connected_services", ""}),
                             leads("to-provider-keys", Loc("git_provider_keys"), {"A6", ArgumentOf({"key", ""})}),
                             leads("to-plans", Loc("account_plans"), {"A6", ""})}}});
  }

  // ---- one key, repository or host (T82, T84) ----

  bool IsDetailOpen() const {
    return shown_ && (KeyOf(detail_) || RepositoryOf(detail_) || HostOf(detail_));
  }

  void DrawDetail() {
    if (!IsDetailOpen()) {
      CloseInner();
      // what was removed has no page any more; without a snapshot nothing is known of it
      if (shown_) detail_.clear();
      return;
    }
    const Key* key = KeyOf(detail_);
    const Repository* repository = RepositoryOf(detail_);
    const Host* host = HostOf(detail_);
    OpenInner(detail_, key ? GitKeyName(*key) : repository ? Loc("programs_repository") : PathText(host->name),
              [this] { OpenDetail({}); });
    std::vector<kit::Item> items;
    AddNotice(items);
    std::vector<kit::Action> foot;
    const auto removes = [this](const char* form) {
      return kit::Action{.label = Loc("remove"), .run = Opens(form), .danger = true, .enabled = IsIdle(), .plain = true};
    };
    if (key) {
      AddKey(items, *key);
      if (shown_->can_change && !key->unread) {
        foot.push_back(
            {.label = Loc("git_key_replace"), .run = Opens(kReplaceKey), .enabled = IsIdle(), .plain = true});
      }
      if (shown_->can_change) foot.push_back(removes(kRemoveKey));
    } else if (repository) {
      AddRepository(items, *repository);
      if (shown_->can_change) foot.push_back(removes(kRemoveRepository));
    } else {
      AddHost(items, *host);
      // those that come with the app stay
      if (shown_->can_change && !host->known) foot.push_back(removes(kRemoveHost));
    }
    ShowInner(std::move(items));
    inner().SetFoot(std::move(foot));
  }

  void AddKey(std::vector<kit::Item>& items, const Key& key) {
    if (const hstring line = GitKeyLine(key); !line.empty()) items.push_back(MessageItem("line", line));
    if (key.unread) return;
    kit::Facts facts;
    if (key.fingerprint) facts.facts.push_back({Loc("git_fingerprint"), GitFingerprintText(*key.fingerprint), true});
    if (0 < key.saved_at_millis) facts.facts.push_back({Loc("git_added_at"), AgoText(key.saved_at_millis)});
    if (const auto& names = ValuesOf(key.repository_names); !names.empty()) {
      facts.facts.push_back({Loc("git_opens"), PathLines(names)});
    }
    if (!facts.facts.empty()) items.push_back({.key = "facts", .part = std::move(facts)});
    if (key.brought) items.push_back({.key = "brought", .part = kit::Note{Loc("git_key_brought")}});
    items.push_back({.key = "steps-title", .part = kit::SectionTitle{Loc("git_key_steps")}});
    AddSteps(items, key, {}, false);
  }

  // How a key gets to its host (T81): the public half to copy, and where it goes.
  void AddSteps(std::vector<kit::Item>& items, const Key& key, const std::string& hostName, bool replaced) {
    const hstring line = winrt::to_hstring(key.public_line);
    items.push_back({.key = "step-copy", .part = kit::Words{Loc("git_key_step_copy")}});
    items.push_back({.key = "public", .part = kit::Words{line, kit::WordsUse::Code}});
    items.push_back({.key = "copy", .part = kit::Actions{{{.label = Loc("copy"), .run = [this, line] { Copy(line); }}}}});
    items.push_back({.key = "step-open",
                     .part = kit::Words{hostName.empty() ? Loc("git_key_step_open")
                                                         : Say("git_key_step_open_at", InSentence(PathText(hostName)))}});
    kit::Group pages;
    for (const Host& host : ValuesOf(shown_->hosts)) {
      if (host.keys_page_url.empty() || (!hostName.empty() && host.name != hostName)) continue;
      pages.rows.push_back({.key = "page-" + host.name,
                            .title = PathText(host.name),
                            .whole = true,
                            .end = kit::End::Go(),
                            .press = [url = host.keys_page_url] { OpenLink(url); }});
    }
    if (!pages.rows.empty()) items.push_back({.key = "pages", .part = std::move(pages)});
    items.push_back({.key = "step-paste", .part = kit::Words{Loc("git_key_step_paste")}});
    // the old one opens everything still
    if (replaced) items.push_back({.key = "step-old", .part = kit::Words{Loc("git_key_step_old")}});
  }

  void AddRepository(std::vector<kit::Item>& items, const Repository& repository) {
    if (!repository.blocked_id.empty()) {
      items.push_back(MessageItem("blocked", GitRefusalWords(repository.blocked_id, repository.host_name)));
    }
    items.push_back({.key = "address", .part = kit::Words{PathText(repository.address), kit::WordsUse::Code}});
    kit::Row key{.key = "key-row", .title = Loc("git_key"), .supporting = NameText(repository.key_name)};
    if (shown_->can_change && std::ranges::any_of(ValuesOf(shown_->keys), [](const Key& one) { return !one.unread; })) {
      key.end = kit::End::Go();
      key.press = Opens(kChooseKey);
    }
    items.push_back({.key = "key", .part = kit::Group{{std::move(key)}}});
    AddCloud(items, repository);
    if (0 < repository.allowed_at_millis) {
      items.push_back(
          {.key = "facts", .part = kit::Facts{{{Loc("git_added_at"), AgoText(repository.allowed_at_millis)}}}});
    }
    items.push_back({.key = "about", .part = kit::Note{Loc("git_repositories_note")}});
  }

  void AddHost(std::vector<kit::Item>& items, const Host& host) {
    items.push_back({.key = "stands", .part = kit::Words{HostWords(host)}});
    kit::Facts facts;
    for (const auto& fingerprint : ValuesOf(host.fingerprints)) {
      facts.facts.push_back({Loc("git_fingerprint"), GitFingerprintText(fingerprint), true});
    }
    if (const auto& names = ValuesOf(host.repository_names); !names.empty()) {
      facts.facts.push_back({Loc("git_repositories"), PathLines(names)});
    }
    if (!facts.facts.empty()) items.push_back({.key = "facts", .part = std::move(facts)});
    if (host.own_connection) {
      items.push_back({.key = "own", .part = kit::Note{Loc("git_own_used")}});
    } else if (host.needs_own_connection) {
      items.push_back({.key = "own", .part = kit::Note{Loc("git_refused_own_connection")}});
    }
  }

  // ---- the sheets ----

  SheetParts DrawSheet(const std::string& sheet) {
    if (sheet.starts_with(kAskSheet)) return AskSheet(*shown_->ask);
    if (sheet.starts_with(kStepsSheet)) return StepsSheet();
    if (sheet == kPersonForm) return PersonSheet();
    if (sheet == kAddKey) return KeySheet(Loc("git_key_add"), {});
    if (sheet == kReplaceKey) return KeySheet(Loc("git_key_replace"), {});
    if (sheet == kAddRepository || sheet == kAddHost) return AddSheet(sheet == kAddRepository);
    if (sheet == kChooseKey) {
      const Repository& repository = *RepositoryOf(detail_);
      return ChooseSheet({}, repository.key_key, [this, name = repository.name](const std::string& key) {
        Act([name, key](const Controller& c) { c.setRepositoryKey(name, key); });
      });
    }
    if (sheet == kCloudComputers) return CloudSheet(*RepositoryOf(detail_));
    if (sheet == kRemoveKey) {
      const Key& key = *KeyOf(detail_);
      return RemoveSheet(Loc("git_key_remove_ask"), Loc("git_key_remove_note"), Loc("git_stops_opening"),
                         ValuesOf(key.repository_names), {},
                         [this, id = key.key] { Act([id](const Controller& c) { c.removeKey(id); }); });
    }
    if (sheet == kRemoveRepository) {
      const Repository& repository = *RepositoryOf(detail_);
      return RemoveSheet(Loc("git_repository_remove_ask"), Loc("git_repository_remove_note"), {}, {repository.name},
                         Loc("git_repository_remove_copies"), [this, name = repository.name] {
                           Act([name](const Controller& c) { c.removeRepository(name); });
                         });
    }
    const Host& host = *HostOf(detail_);
    return RemoveSheet(Loc("git_host_remove_ask"), Loc("git_host_remove_note"), Loc("git_stops_opening"),
                       ValuesOf(host.repository_names), {},
                       [this, name = host.name] { Act([name](const Controller& c) { c.removeHost(name); }); });
  }

  // A button that agrees to what the sheet says, once all of that was in view.
  kit::Action Agrees(const hstring& label, std::function<void()> run) const {
    return {.label = label, .run = std::move(run), .enabled = IsIdle(), .busy = !IsIdle(), .agrees = true};
  }

  // What adding a repository or a host asks on its way (T83).
  SheetParts AskSheet(const GitAsk& ask) {
    const std::wstring host = InSentence(PathText(ask.host_name));
    SheetParts sheet;
    if (ask.id == urnet::SidecarGitAskNoKey) {
      return KeySheet(Loc("git_key_first"), Say("git_key_first_note", InSentence(PathText(ask.repository_name))));
    }
    if (ask.id == urnet::SidecarGitAskKey) {
      return ChooseSheet(PathText(ask.repository_name), {}, [this](const std::string& key) {
        Act([key](const Controller& c) { c.chooseKey(key); });
      });
    }
    if (ask.id == urnet::SidecarGitAskOwnConnection) {
      sheet.title = Loc("git_own_ask");
      sheet.items.push_back({.key = "asks", .part = kit::Words{Say("git_own_note", host)}});
      sheet.action = Agrees(Loc("hotspot_proxy_allow"), [this, name = ask.host_name] {
        Act([name](const Controller& c) { c.allowOwnConnection(name); });
      });
      sheet.asked = ask.id + "\n" + ask.host_name;
    } else if (ask.id == urnet::SidecarGitAskHostKey && ask.fingerprint) {
      // comparing it is what makes the host the right one, so it stands whole
      const auto& shown = *ask.fingerprint;
      sheet.title = Loc("git_host_key_ask");
      sheet.items.push_back({.key = "asks", .part = kit::Words{Say("git_host_key_note", host)}});
      sheet.items.push_back(
          {.key = "type", .part = kit::SectionTitle{Say("git_host_key_of", InSentence(shown.type_name))}});
      sheet.items.push_back({.key = "shown", .part = kit::Words{PathText(shown.text), kit::WordsUse::Code}});
      // the yes names the key that was read: one that changed meanwhile isn't agreed to
      sheet.action = Agrees(Loc("git_host_key_yes"), [this, text = shown.text] {
        Act([text](const Controller& c) { c.confirmHost(text); });
      });
      sheet.asked = ask.host_name + "\n" + shown.type_name + "\n" + shown.text;
    } else {
      // a question of a later sdk can only be left
      sheet.title = Loc("git_title");
      sheet.items.push_back({.key = "asks", .part = kit::Words{Loc("git_refused_cant_read")}});
      sheet.action = {.label = Loc("got_it"), .run = [this] { Act([](const Controller& c) { c.cancelAsk(); }); }};
      sheet.leave = sheet.action.label;
    }
    return sheet;
  }

  SheetParts StepsSheet() {
    SheetParts sheet{.title = Loc("git_key_steps")};
    AddSteps(sheet.items, *shown_->new_key, shown_->notice_host_name,
             shown_->notice_id == urnet::SidecarGitNoticeKeyReplaced);
    sheet.action = {.label = Loc("done"), .run = [this] { Act([](const Controller& c) { c.dismissNotice(); }); }};
    sheet.leave = sheet.action.label;
    return sheet;
  }

  SheetParts KeySheet(const hstring& title, const hstring& before) {
    SheetParts sheet{.title = title};
    keyForm_->AddTo(sheet.items, *shown_, before);
    sheet.action = keyForm_->SendAction(*shown_);
    return sheet;
  }

  // The person's keys, to choose one of.
  SheetParts ChooseSheet(const hstring& of, const std::string& chosen,
                         const std::function<void(const std::string&)>& choose) {
    SheetParts sheet{.title = Loc("git_key_choose")};
    if (!of.empty()) sheet.items.push_back({.key = "of", .part = kit::Words{of}});
    kit::Group group;
    for (const Key& key : ValuesOf(shown_->keys)) {
      if (key.unread) continue;
      group.rows.push_back({.key = "choose-" + key.key,
                            .title = GitKeyName(key),
                            .supporting = key.fingerprint ? GitFingerprintText(*key.fingerprint) : hstring{},
                            .end = kit::End::Choice(key.key == chosen),
                            .enabled = IsIdle(),
                            .press = [choose, id = key.key] { choose(id); }});
    }
    sheet.items.push_back({.key = "keys", .part = std::move(group)});
    AddFormNotice(sheet.items);
    return sheet;
  }

  // Whether agents on the person's cloud computers may use it too. Letting them in asks
  // first; ending it takes a right away and asks nothing.
  void AddCloud(std::vector<kit::Item>& items, const Repository& repository) {
    const hstring title = Loc("approvals_lasting_cloud");
    kit::Row row{.key = "cloud-row", .title = title, .whole = true};
    if (shown_->act_id == urnet::SidecarGitActSetRepositoryCloud && shown_->act_key == repository.name) {
      row.end = kit::End::Busy(title);
    } else if (shown_->can_change) {
      row.end = kit::End::Switch(repository.cloud_computers, [this, name = repository.name](bool on) {
        if (on) {
          OpenForm(kCloudComputers);
        } else {
          Act([name](const Controller& c) { c.setRepositoryCloudComputers(name, false); });
        }
      });
      row.enabled = IsIdle();
    } else if (!repository.cloud_computers) {
      return;
    }
    items.push_back({.key = "cloud", .part = kit::Group{{std::move(row)}}});
  }
  // What letting them in does, before it does. What became of it stands on the page.
  SheetParts CloudSheet(const Repository& repository) {
    SheetParts sheet{.title = Loc("approval_act_git_repository_use")};
    sheet.asked = winrt::to_string(sheet.title) + "\n" + repository.name;
    sheet.items.push_back({.key = "does", .part = kit::Words{Loc("approval_note_does_git_cloud")}});
    sheet.items.push_back({.key = "name", .part = kit::Words{PathText(repository.name), kit::WordsUse::Code}});
    sheet.action = Agrees(Loc("turn_on"), [this, name = repository.name] {
      // another address, or no right to change it any more: nobody said yes to that
      const Repository* now = shown_ && shown_->can_change ? RepositoryOf(detail_) : nullptr;
      if (now && now->name == name) {
        Act([name](const Controller& c) { c.setRepositoryCloudComputers(name, true); });
      }
      form_.clear();
      DrawAll();
    });
    return sheet;
  }

  // Asks before something goes: with what stops opening without it, or the thing itself
  // where `stops` is "", and with what stays.
  SheetParts RemoveSheet(const hstring& ask, const hstring& note, const hstring& stops,
                         const std::vector<std::string>& names, const hstring& stays, std::function<void()> remove) {
    SheetParts sheet{.title = ask};
    sheet.asked = winrt::to_string(ask);
    sheet.items.push_back({.key = "note", .part = kit::Words{note}});
    if (!names.empty()) {
      if (!stops.empty()) sheet.items.push_back({.key = "stops", .part = kit::Words{stops}});
      sheet.items.push_back({.key = "names", .part = kit::Words{PathLines(names), kit::WordsUse::Code}});
      for (const std::string& name : names) sheet.asked += "\n" + name;
    }
    if (!stays.empty()) sheet.items.push_back({.key = "stays", .part = kit::Words{stays}});
    AddFormNotice(sheet.items);
    sheet.action = Agrees(Loc("remove"), std::move(remove));
    sheet.action.danger = true;
    return sheet;
  }

  // ---- the name and address (T79) ----

  // What is known is of the offered address alone, so it says nothing of another.
  std::string AddressId() const {
    const auto& offered = shown_->suggested;
    return offered && Folded(email_) == Folded(offered->email) ? shown_->address_id : std::string();
  }
  bool CanSavePerson() const { return !IsBlank(name_) && !IsBlank(email_); }

  std::function<void(std::string)> TypesPerson(std::string& held) {
    return [this, &held](std::string text) {
      if (!shown_) {
        held = std::move(text);
        return;
      }
      const bool could = CanSavePerson();
      const std::string address = AddressId();
      held = std::move(text);
      if (could != CanSavePerson() || address != AddressId()) DrawAll();
    };
  }
  void SavePerson() {
    if (!shown_ || !IsIdle() || !CanSavePerson()) return;
    Act([name = name_, email = email_, makes = makes_](const Controller& c) { c.setPerson(name, email, makes); });
  }

  SheetParts PersonSheet() {
    const std::string address = AddressId();
    const bool unready = address == urnet::SidecarGitAddressNotReady;
    SheetParts sheet{.title = Loc("git_person")};
    sheet.items.push_back({.key = "note", .part = kit::Words{Loc("git_person_note")}});
    sheet.items.push_back({.key = "name",
                           .part = kit::Field{.label = Loc("name_label"),
                                              .text = winrt::to_hstring(name_),
                                              .edited = TypesPerson(name_),
                                              .entered = [this] { SavePerson(); }}});
    sheet.items.push_back({.key = "email",
                           .part = kit::Field{.label = Loc("site_app_email"),
                                              .text = winrt::to_hstring(email_),
                                              .line = unready ? Loc("git_address_not_ready") : Loc("git_person_mail"),
                                              .tone = unready ? kit::Tone::Danger : kit::Tone::Neutral,
                                              .edited = TypesPerson(email_),
                                              .entered = [this] { SavePerson(); }}});
    if (address == urnet::SidecarGitAddressFree) {
      sheet.items.push_back({.key = "makes",
                             .part = kit::Group{{{.key = "makes-row",
                                                  .title = Loc("git_make_address"),
                                                  .whole = true,
                                                  .end = kit::End::Switch(makes_, [this](bool on) {
                                                    makes_ = on;
                                                    DrawAll();
                                                  })}}}});
    }
    AddFormNotice(sheet.items);
    sheet.action = {.label = Loc("save"),
                    .run = [this] { SavePerson(); },
                    .enabled = CanSavePerson() && IsIdle(),
                    .busy = shown_->act_id == urnet::SidecarGitActSetPerson};
    return sheet;
  }

  // ---- a repository or a host (T83) ----

  void SendTyped(bool repository) {
    if (!shown_ || !IsIdle() || IsBlank(typed_)) return;
    Act([repository, text = typed_](const Controller& c) {
      if (repository) {
        c.addRepository(text, "");
      } else {
        c.addHost(text);
      }
    });
  }

  // Its address, or the host alone. The controller asks for the rest.
  SheetParts AddSheet(bool repository) {
    SheetParts sheet{.title = repository ? Loc("git_repository_add") : Loc("git_host_add")};
    sheet.items.push_back(
        {.key = "note", .part = kit::Words{repository ? Loc("git_repositories_note") : Loc("git_hosts_note")}});
    sheet.items.push_back({.key = "typed",
                           .part = kit::Field{.label = repository ? Loc("git_address") : Loc("git_host"),
                                              .text = winrt::to_hstring(typed_),
                                              .placeholder = repository ? kAddressExample : kHostExample,
                                              .edited =
                                                  [this](std::string text) {
                                                    const bool could = !IsBlank(typed_);
                                                    typed_ = std::move(text);
                                                    if (could == IsBlank(typed_)) DrawAll();
                                                  },
                                              .entered = [this, repository] { SendTyped(repository); }}});
    AddFormNotice(sheet.items);
    sheet.action = {.label = Loc("add"),
                    .run = [this, repository] { SendTyped(repository); },
                    .enabled = !IsBlank(typed_) && IsIdle(),
                    .busy = !IsIdle()};
    return sheet;
  }

  std::optional<Snapshot> shown_;
  // the last snapshot's, so that one notice closes a form once
  std::string notice_;
  bool toPerson_ = false;
  // the list's row whose page is open, and what is open over the page
  std::string detail_;
  std::string form_;
  // what the person typed in it
  std::string typed_;
  std::string name_;
  std::string email_;
  bool makes_ = true;
  std::unique_ptr<GitKeyForm> keyForm_;
  std::string keyFormOf_;
  // last, so it closes while what it draws still stands
  OneSheet sheet_;
};

// ---- previews ------------------------------------------------------------------

// a public key of nothing but zeros, and its fingerprint
constexpr char kZeroKey[] = "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";
constexpr char kZeroFingerprint[] = "SHA256:kmYcvdi2GkPeWxB6XLjrZB8JHsy2Hm8luHMFp9GMvqk";
constexpr int64_t kSampleMillis = 1'765'700'000'000;

urnet::SidecarGitFingerprint SampleFingerprint() {
  urnet::SidecarGitFingerprint fingerprint;
  fingerprint.type_name = "Ed25519";
  fingerprint.text = kZeroFingerprint;
  return fingerprint;
}

Key SampleKey(const char* id, const char* name) {
  Key key;
  key.key = id;
  key.name = name;
  key.public_line = kZeroKey;
  key.fingerprint = SampleFingerprint();
  key.saved_at_millis = kSampleMillis;
  key.here = true;
  return key;
}

Repository SampleRepository(const char* name, const char* address, const char* host) {
  Repository repository;
  repository.name = name;
  repository.address = address;
  repository.host_name = host;
  repository.key_key = "k1";
  repository.key_name = "Work";
  repository.allowed_at_millis = kSampleMillis;
  return repository;
}

Snapshot SampleFirst() {
  Snapshot now;
  now.version = 1;
  now.read = SampleRead(urnet::SidecarReadContent);
  now.can_change = true;
  now.suggested.emplace();
  now.suggested->name = "dana";
  now.suggested->email = "git@dana.example";
  now.address_id = urnet::SidecarGitAddressFree;
  now.ask_person_id = urnet::SidecarGitAskPersonCommit;
  Host known;
  known.name = "code.example";
  known.known = true;
  known.keys_page_url = "https://code.example/settings/keys";
  known.fingerprints = {SampleFingerprint()};
  now.hosts = {known};
  return now;
}

Snapshot Sample() {
  Snapshot now = SampleFirst();
  now.person = now.suggested;
  now.address_id = urnet::SidecarGitAddressThere;
  now.ask_person_id.clear();
  Key work = SampleKey("k1", "Work");
  work.repository_names = urnet::StringList{"code.example/acme/rate-limiter",
                                            "git.example/acme/tools/deployment-scripts"};
  Key brought = SampleKey("k2", "");
  brought.brought = true;
  brought.here = false;
  Key former = SampleKey("k3", "Old laptop");
  former.former_device_names = {"old-laptop"};
  now.keys = {work, brought, former};
  Host own;
  own.name = "git.example";
  own.confirmed_at_millis = kSampleMillis;
  own.needs_own_connection = own.own_connection = true;
  own.fingerprints = {SampleFingerprint()};
  own.repository_names = {"git.example/acme/tools/deployment-scripts"};
  now.hosts->push_back(own);
  Repository blocked = SampleRepository("git.example/acme/tools/deployment-scripts",
                                        "git@git.example:acme/tools/deployment-scripts.git", "git.example");
  blocked.blocked_id = urnet::SidecarGitRefusedHostChanged;
  blocked.cloud_computers = true;
  now.repositories = urnet::SidecarGitRepositoryList{
      SampleRepository("code.example/acme/rate-limiter", "git@code.example:acme/rate-limiter.git", "code.example"),
      blocked};
  now.unread_count = 2;
  return now;
}

Snapshot SampleAsk(const char* id) {
  Snapshot now = Sample();
  now.ask.emplace();
  now.ask->id = id;
  now.ask->host_name = "git.example";
  now.ask->repository_name = "git.example/acme/tools/deployment-scripts";
  if (std::string_view(id) == urnet::SidecarGitAskHostKey) now.ask->fingerprint = SampleFingerprint();
  return now;
}

}  // namespace

void AddGit(Areas& areas) {
  areas.AddScreen("T78", [](const ScreenContext& context) {
    auto screen = std::make_shared<GitScreen>(context);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, Snapshot sample, const char* row = "", const char* form = "") {
    AddBotPreview(areas, name, {}, [sample = std::move(sample), row, form](const ScreenContext& context) {
      auto screen = std::make_shared<GitScreen>(context);
      screen->ShowGitSample(sample, row, form);
      return screen;
    });
  };
  add("bot.git", Sample());
  add("bot.git-first", SampleFirst());
  Snapshot off = Sample();
  off.off_id = urnet::SidecarGitRefusedOff;
  off.can_change = false;
  add("bot.git-off", std::move(off));
  Snapshot unavailable;
  unavailable.version = 1;
  unavailable.read = SampleRead(urnet::SidecarReadUnavailable);
  unavailable.read->error_id = urnet::SidecarGitRefusedNotEnrolled;
  add("bot.git-unavailable", std::move(unavailable));
  Snapshot added = Sample();
  added.notice_id = urnet::SidecarGitNoticeRepositoryAdded;
  added.notice_name = "code.example/acme/rate-limiter";
  add("bot.git-added", std::move(added));
  Snapshot changed = Sample();
  changed.notice_id = urnet::SidecarGitNoticeRefused;
  changed.refusal_id = urnet::SidecarGitRefusedHostChanged;
  changed.notice_host_name = "git.example";
  changed.notice_fingerprint = SampleFingerprint();
  add("bot.git-host-changed", std::move(changed));
  add("bot.git-person", SampleFirst(), "", kPersonForm);
  add("bot.git-key", Sample(), "key-k1");
  add("bot.git-key-former", Sample(), "key-k3");
  add("bot.git-key-add", Sample(), "", kAddKey);
  add("bot.git-key-remove", Sample(), "key-k1", kRemoveKey);
  add("bot.git-repository", Sample(), "repository-git.example/acme/tools/deployment-scripts");
  add("bot.git-repository-key", Sample(), "repository-code.example/acme/rate-limiter", kChooseKey);
  add("bot.git-repository-cloud", Sample(), "repository-code.example/acme/rate-limiter", kCloudComputers);
  add("bot.git-repository-remove", Sample(), "repository-code.example/acme/rate-limiter", kRemoveRepository);
  add("bot.git-repository-add", Sample(), "", kAddRepository);
  add("bot.git-host", Sample(), "host-git.example");
  add("bot.git-host-add", Sample(), "", kAddHost);
  add("bot.git-ask-own", SampleAsk(urnet::SidecarGitAskOwnConnection));
  add("bot.git-ask-host-key", SampleAsk(urnet::SidecarGitAskHostKey));
  add("bot.git-ask-no-key", SampleAsk(urnet::SidecarGitAskNoKey));
  add("bot.git-ask-key", SampleAsk(urnet::SidecarGitAskKey));
  add("bot.git-ask-later", SampleAsk("a later question"));
  Snapshot steps = Sample();
  steps.new_key = steps.keys->front();
  steps.notice_id = urnet::SidecarGitNoticeKeyReplaced;
  steps.notice_host_name = "code.example";
  add("bot.git-steps", std::move(steps));
}

}  // namespace urnw::sidecar::bot
