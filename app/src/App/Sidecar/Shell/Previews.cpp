// The kit and the shell with values written here, to look at with no account and no
// network: --preview-ui=sidecar.kit, .controls, .reads, .list, .home or .shell (Startup.h).
// The names and what each shows are the Linux app's (sidecar/Previews.cpp). Nothing
// here is reached any other way.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Kit/WindowedList.h"
#include "Sidecar/Shell/AccountList.h"
#include "Sidecar/Shell/Areas.h"
#include "Sidecar/Shell/Screen.h"

namespace urnw::sidecar {
namespace {

using kit::Dot;
using kit::End;
using kit::Row;
using kit::Tone;

void Nothing() {}

// A team's list, with each value it can show.
urnet::SidecarAccountRowsSnapshot AccountRows() {
  urnet::SidecarAccountRowsSnapshot snapshot;
  snapshot.version = 1;
  std::vector<urnet::SidecarAccountRow> rows;
  const auto add = [&rows](const char* id, const char* groupId, const char* valueId = "", int64_t count = 0,
                           bool enabled = true) {
    urnet::SidecarAccountRow row;
    row.id = id;
    row.group_id = groupId;
    row.enabled = enabled;
    row.value_id = valueId;
    row.count = count;
    rows.push_back(std::move(row));
  };
  add("account", "account");
  add("team", "account", "waiting", 2);
  add("bridge", "account", "devices", 4);
  add("leaderboard", "account", "projected", 1'173);
  add("compute_balance", "account");
  add("connected_apps", "account");
  add("plans", "account", "", 0, false);
  add("storage", "account");
  add("network", "app");
  add("earnings", "app");
  add("settings", "app");
  add("developer", "app");
  snapshot.rows = std::move(rows);
  urnet::SidecarAccountRow domains;
  domains.id = urnet::SidecarAccountRowDomains;
  domains.group_id = "account";
  domains.enabled = true;
  snapshot.page_rows = urnet::SidecarAccountRowList{domains};
  return snapshot;
}

kit::Item Title(const std::string& key, const wchar_t* text) {
  return {.key = key, .part = kit::SectionTitle{.text = text}};
}

kit::Question SampleQuestion() {
  return {.title = L"Delete limiter-fix?",
          .text = L"Its 3 sessions go too. The files stay.",
          .action = {.label = L"Delete", .run = Nothing, .danger = true}};
}

// More words than a low window holds: Delete waits for their end.
kit::Question LongQuestion() {
  kit::Question question = SampleQuestion();
  std::wstring text{question.text};
  for (int i = 1; i <= 12; ++i) text += L"\nSession " + std::to_wstring(i) + L" goes with all that was said in it.";
  question.text = text + L"\nThis can't be undone.";
  return question;
}

// How far a run is, under the row of what it belongs to.
kit::Under UnderRow(const kit::hstring& name, bool waits) {
  kit::Under under{.progress = kit::ProgressOfCount(9, 1, 20),
                   .words = L"10 of 20 · 1 failed",
                   .activity = L"Running go test",
                   .spoken = L"10 of 20, 1 failed, " + name,
                   .press = Nothing};
  if (waits) {
    under.chip = L"Needs you (1)";
    under.chipSpoken = L"Needs you (1), " + name;
    under.chipPress = Nothing;
  }
  return under;
}

std::vector<Row> StateRows() {
  return {
      {.key = "api", .title = L"api", .supporting = L"This device · 9 min. ago", .glyph = L"\xE7F8",
       .end = End::Go(L"1.2 GB"), .press = Nothing},
      {.key = "working", .title = L"Working", .supporting = L"3 of 7 steps",
       .end = End::Status(Dot::Working, L"Fixing the limiter")},
      {.key = "waiting", .title = L"Waiting", .end = End::Status(Dot::Waiting, L"Waits for you")},
      {.key = "offline", .title = L"Offline", .end = End::Status(Dot::Offline, L"Offline")},
      {.key = "failed", .title = L"Failed", .end = End::Status(Dot::Failed, L"Stopped with an error")},
      {.key = "chip", .title = L"Pro", .end = End::Chip(L"Needs you", Tone::Caution)},
      {.key = "switch", .title = L"Keep mail on this device", .supporting = L"Up to 2 GB",
       .end = End::Switch(true, [](bool) {})},
      {.key = "long", .title = L"Long value",
       .end = End::Value(L"A value far too long to stand beside the title of its row, which goes whole under it")},
      {.key = "off", .title = L"Not here", .supporting = L"Only an owner can change this", .end = End::Go(),
       .enabled = false},
      {.key = "selected", .title = L"Selected", .supporting = L"Its page shows beside the list", .end = End::Go(),
       .selected = true, .press = Nothing},
      {.key = "act", .title = L"One action", .end = End::Act({.label = L"Open", .run = Nothing})},
      {.key = "menu", .title = L"Menu",
       .end = End::Menu({{.label = L"Move", .run = Nothing}, {.label = L"Delete", .run = Nothing, .danger = true}})},
      {.key = "busy", .title = L"Busy", .end = End::Busy(L"Moving")},
      {.key = "under", .title = L"Something under it", .supporting = L"With a press of its own",
       .end = End::Menu({{.label = L"Stop", .run = Nothing, .danger = true}}), .press = Nothing,
       .under = UnderRow(L"Something under it", true)},
  };
}

class KitPreview final : public Screen {
 public:
  explicit KitPreview(const ScreenContext& context) : Screen(context, L"Kit") {
    ShowsWithoutSidecar();
    page().SetAction(kit::Action{.label = L"New session", .run = Nothing, .glyph = L"\xE710"});
    page().SetMenu({{.label = L"Rename", .run = Nothing},
                    {.label = L"Send when approved", .run = Nothing, .checked = true},
                    {.label = L"Delete", .run = Nothing, .danger = true}});
    page().SetFoot({{.label = L"Start", .run = Nothing}});
    Show({
        {.key = "attention",
         .part = kit::Attention{.title = L"limiter-fix wants to run a command",
                                .text = L"It has no permission for this folder.",
                                .command = L"rm -rf ~/work/api/.cache/very-long-folder-name/build-output",
                                .actions = {{.label = L"Allow once", .run = Nothing},
                                            {.label = L"Refuse", .run = Nothing, .danger = true},
                                            {.label = L"Always allow here", .run = Nothing}}}},
        Title("rows-title", L"Rows"),
        {.key = "rows", .part = kit::Group{StateRows()}},
        {.key = "note",
         .part = kit::Note{L"A note says what follows from the card over it, in full, on as many lines as it takes."}},
        Title("facts-title", L"Facts"),
        {.key = "facts",
         .part = kit::Facts{{{L"Model", L"claude-sonnet"},
                             {L"Spent", kit::MoneyText(12'400'000'000, kit::MoneyForm::Balance)},
                             {L"Folder", L"C:\\Users\\sam\\work\\api\\services\\limiter\\internal\\window"}}}},
        Title("progress-title", L"Progress"),
        {.key = "steps",
         .part = kit::ProgressLines{.progress = kit::ProgressOfSteps({{1, 0}, {1, 1}, {0.4, 0}, {0, 0}}),
                                    .words = L"2 of 4 steps",
                                    .activity = L"Running the tests"}},
        {.key = "strip",
         .part = kit::Strip{{{Tone::Info, 12, L"working"}, {Tone::Caution, 3, L"waiting"}, {Tone::Danger, 1, L"failed"}}}},
    });
  }
};

class ControlsPreview final : public Screen {
 public:
  explicit ControlsPreview(const ScreenContext& context) : Screen(context, L"Controls") {
    ShowsWithoutSidecar();
    Draw();
  }

 private:
  void Draw() {
    Show({
        {.key = "search", .part = kit::Search{.name = L"Search messages", .changed = [](std::string) {}}},
        {.key = "filters",
         .part = kit::Filters{.filters = {{"unread", L"Unread", unread_}, {"files", L"With files", files_}},
                              .toggled =
                                  [this](const std::string& key, bool on) {
                                    (key == "unread" ? unread_ : files_) = on;
                                    Draw();
                                  }}},
        {.key = "sheet",
         .part = kit::Actions{.actions = {{.label = L"A sheet", .run = [this] { ShowSheet(); }}}}},
        {.key = "period",
         .part = kit::Choice{.name = L"Period",
                             .options = {{"day", L"Day"}, {"week", L"Week"}, {"month", L"Month"}},
                             .chosenKey = period_,
                             .chosen =
                                 [this](const std::string& key) {
                                   period_ = key;
                                   Draw();
                                 }}},
        {.key = "where",
         .part = kit::Choice{.name = L"Where it runs",
                             .options = {{"here", L"This computer", L"Stops when it sleeps"},
                                         {"cloud", L"A cloud computer", L"Costs money while it runs"}},
                             .chosenKey = where_,
                             .chosen =
                                 [this](const std::string& key) {
                                   where_ = key;
                                   Draw();
                                 }}},
        {.key = "actions",
         .part = kit::Actions{.actions = {{.label = L"Ask first",
                                           .run =
                                               [this] { Ask(SampleQuestion()); }},
                                          {.label = L"Copy", .run = [this] { Copy(L"rm -rf .cache"); }},
                                          {.label = L"Third", .run = Nothing}}}},
        {.key = "address",
         .part = kit::Field{.label = L"Address",
                            .text = L"lena",
                            .suffix = L"@example.com",
                            .line = L"Lena has this one already",
                            .tone = Tone::Danger,
                            .help = kit::Action{.label = L"Suggest", .run = Nothing},
                            .edited = [](std::string) {}}},
        {.key = "secret",
         .part = kit::Field{.label = L"Password", .text = L"not a real one", .secret = true,
                            .edited = [](std::string) {}}},
        {.key = "message",
         .part = kit::Field{.label = L"Message", .placeholder = L"What it should do", .lines = 3,
                            .line = L"It reads this before each run", .edited = [](std::string) {}}},
        {.key = "answer", .part = kit::Custom{.make = [this] { return Answer(); }}},
    });
  }

  // it works until it is pressed again
  void ShowSheet() {
    const auto column = kit::Column::Make(kit::Surface::Sheet);
    column->Show({{.key = "name", .part = kit::Field{.label = L"Name", .edited = [](std::string) {}}}});
    const auto working = std::make_shared<std::weak_ptr<kit::Sheet>>();
    const auto sheet = kit::Sheet::Make(root().XamlRoot(), L"New folder", column,
                                        {.label = L"Create", .run = [working] {
                                           if (const auto self = working->lock()) {
                                             self->SetAction({.label = L"Create", .busy = true});
                                           }
                                         }});
    *working = sheet;
    context().show(sheet->dialog());
  }

  // a text as it comes in, in pieces
  kit::FrameworkElement Answer() {
    ListText text{"The limiter counts", 1};
    answer_.Show("answer", text);
    for (const char* piece : {" each request twice", ", so a client is stopped at half its rate."}) {
      text.text += piece;
      answer_.Show("answer", text);
    }
    return answer_.root();
  }

  kit::StreamedText answer_;
  bool unread_ = true;
  bool files_ = false;
  std::string period_ = "week";
  std::string where_ = "here";
};

// The question before something goes, as it stands open.
class QuestionPreview final : public Screen {
 public:
  explicit QuestionPreview(const ScreenContext& context, kit::Question question = SampleQuestion())
      : Screen(context, L"Question") {
    ShowsWithoutSidecar();
    Show({Title("title", L"Behind a question")});
    // a dialog needs the window its page is in
    loaded_ = root().Loaded(winrt::auto_revoke, [this, question](const auto&, const auto&) { Ask(question); });
  }

 private:
  kit::FrameworkElement::Loaded_revoker loaded_;
};

// A safety number as a plain text, with nothing of what the kit's exact text does: laid out
// from the right, its groups are turned. No page may draw one so. The test of the drawn
// order (safety-number, in the Windows VM) has to refuse this one.
class PlainNumberPreview final : public Screen {
 public:
  explicit PlainNumberPreview(const ScreenContext& context) : Screen(context, L"Plain number") {
    ShowsWithoutSidecar();
    Show({{.key = "number", .part = kit::Custom{.make = [] {
             const auto number = kit::MakeText(L"KitBodyTextStyle");
             number.Text(L"04271 55830 19962 70418\n88105 32764 90031 45527\n61390 07745 22816 53904");
             return kit::FrameworkElement(number);
           }}}});
  }
};

class ReadsPreview final : public Screen {
 public:
  explicit ReadsPreview(const ScreenContext& context) : Screen(context, L"Reads") {
    ShowsWithoutSidecar();
    const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
    const auto read = [](ReadView view, std::optional<kit::Action> action = {}) {
      return kit::Read{.view = std::move(view), .action = std::move(action), .retry = Nothing, .inCard = true};
    };
    Show({
        Title("loading-title", L"Loading"),
        {.key = "loading", .part = read({})},
        Title("empty-title", L"Empty"),
        {.key = "empty",
         .part = read({.body = ReadBody::Message, .message = L"No sessions yet."},
                      kit::Action{.label = L"New session", .run = Nothing})},
        Title("failed-title", L"Failed"),
        {.key = "failed",
         .part = read({.body = ReadBody::Message, .message = L"Sessions couldn't be read.", .canRetry = true})},
        Title("offline-title", L"Offline, with what was kept"),
        {.key = "offline",
         .part = read({.body = ReadBody::Content, .stale = Staleness::Offline, .updatedAtMillis = now - 3 * 3'600'000})},
        {.key = "kept", .part = kit::Group{{{.key = "kept-row", .title = L"Kept from the last read"}}}},
    });
  }
};

class ListPreview final : public Screen {
 public:
  // `redraws`: every row is drawn a second time as the one after it was, so the picture
  // shows elements that lost what stood under them, and others that got it.
  explicit ListPreview(const ScreenContext& context, bool redraws = false) : Screen(context, L"List") {
    ShowsWithoutSidecar();
    constexpr int kRowCount = 200;
    list_ = kit::WindowedList::Make(
        NewestAt::End,
        {.makeRow = kit::KitWindowRows([shift = shift_](size_t index) {
           Row row{.key = std::to_string(index), .title = L"Row " + winrt::to_hstring(static_cast<uint64_t>(index))};
           if (index % 7 == 0) row.supporting = L"A longer row, whose words take more than the one line of its neighbours, so rows differ in height.";
           // some have a part under them, some of those with a chip: an element draws one after another
           const size_t kind = (index + *shift) % 20;
           if (kind % 5 == 2) {
             // where the row itself has no press, or is off, the part under it is the way in
             if (kind != 7) row.press = Nothing;
             row.enabled = kind != 17;
             row.under = UnderRow(row.title, kind % 2 == 0);
           }
           return row;
         }),
         .loadOlder = Nothing,
         .loadNewer = Nothing,
         .atNewest = [](bool) {}},
        L"Rows", L"The next rows couldn't be read.");
    SetBody(list_->root());
    std::vector<kit::WindowedList::RowId> rows;
    for (int i = 0; i < kRowCount; ++i) rows.push_back({std::to_string(i), 1});
    list_->Show(rows, {.hasMore = true, .failed = true}, {});
    if (!redraws) return;
    list_->root().Loaded([shift = shift_, weak = std::weak_ptr(list_)](const auto&, const auto&) {
      if (const auto list = weak.lock()) {
        list->root().DispatcherQueue().TryEnqueue(
            winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [shift, weak] {
              *shift = 1;
              if (const auto shown = weak.lock()) shown->RedrawRows();
            });
      }
    });
  }

 private:
  const std::shared_ptr<size_t> shift_ = std::make_shared<size_t>(0);
  std::shared_ptr<kit::WindowedList> list_;
};

template <class Shown>
Areas::Factory Make() {
  return [](const ScreenContext& context) { return std::make_shared<Shown>(context); };
}

}  // namespace

void AddPreviews(Areas& areas) {
  areas.AddPreview("kit", {.section = Section::Bot, .first = Make<KitPreview>(), .detail = Make<ControlsPreview>()});
  areas.AddPreview("controls", {.section = Section::Bot, .first = Make<ControlsPreview>(), .detail = Make<KitPreview>()});
  areas.AddPreview("question", {.section = Section::Bot, .first = Make<QuestionPreview>()});
  areas.AddPreview("question-long", {.section = Section::Bot, .first = [](const ScreenContext& context) {
                     return std::make_shared<QuestionPreview>(context, LongQuestion());
                   }});
  areas.AddPreview("number-plain", {.section = Section::Bot, .first = Make<PlainNumberPreview>()});
  areas.AddPreview("reads", {.section = Section::Bot, .first = Make<ReadsPreview>(), .detail = Make<ListPreview>()});
  areas.AddPreview("list", {.section = Section::Bot, .first = Make<ListPreview>(), .detail = Make<ReadsPreview>()});
  areas.AddPreview("list-redrawn",
                   {.section = Section::Bot,
                    .first = [](const ScreenContext& context) { return std::make_shared<ListPreview>(context, true); },
                    .detail = Make<ReadsPreview>()});

  // a tab's home with nothing open beside its list
  areas.AddPreview("home", {.section = Section::Burner, .first = Make<KitPreview>()});

  // and one while an agent is at work and mail comes in
  Areas::Preview busy{.section = Section::Burner, .first = Make<KitPreview>()};
  busy.shell.open = true;
  busy.shell.tabs = std::vector<urnet::SidecarShellTab>(2);
  (*busy.shell.tabs)[0].id = "burner";
  (*busy.shell.tabs)[0].working = true;
  (*busy.shell.tabs)[1].id = "bot";
  (*busy.shell.tabs)[1].working = true;
  areas.AddPreview("busy", std::move(busy));

  Areas::Preview update{.section = Section::Burner, .first = Make<KitPreview>()};
  update.shell.open = true;
  update.shell.update_required = true;
  areas.AddPreview("update-required", std::move(update));

  Areas::Preview held{.section = Section::Burner, .first = Make<KitPreview>()};
  held.shell.open = true;
  urnet::SidecarLimitText devices;
  devices.fact_key = "limit_fact_devices";
  devices.offer_key = "limit_help_disconnect_plan";
  devices.used = devices.limit = 4;
  held.shell.device_limit = devices;
  areas.AddPreview("device-limit", std::move(held));

  const Areas::Factory account = [](const ScreenContext& context) {
    return std::make_shared<AccountList>(context, AccountRows());
  };
  Areas::Preview shell{.section = Section::Account, .first = account};
  shell.shell.open = true;
  shell.shell.tabs = std::vector<urnet::SidecarShellTab>(2);
  (*shell.shell.tabs)[0].id = "burner";
  (*shell.shell.tabs)[0].has_badge = true;
  (*shell.shell.tabs)[0].badge_count = 99;
  (*shell.shell.tabs)[0].badge_over = true;
  (*shell.shell.tabs)[1].id = "bot";
  (*shell.shell.tabs)[1].has_badge = true;
  (*shell.shell.tabs)[1].badge_count = 2;
  urnet::SidecarShellBar bar;
  bar.kind_id = "waiting";
  bar.repo_count = 3;
  bar.byte_count = 5'400'000'000;
  bar.holder_name = "laptop";
  bar.destination_name = "desktop";
  bar.action_id = "move";
  bar.screen_id = "storage_move";
  shell.shell.bar = std::move(bar);
  Areas::Preview needsYou = shell;
  needsYou.shell.bar.reset();
  urnet::SidecarShellTab& bot = (*needsYou.shell.tabs)[1];
  bot.has_badge = false;
  bot.needs_you = bot.working = true;
  areas.AddPreview("shell-needs-you", std::move(needsYou));
  areas.AddPreview("shell", std::move(shell));

  // today's Settings with the sidecar's rows
  Areas::Preview settings{.section = Section::Account, .open = "settings"};
  settings.shell.open = true;
  settings.shell.settings_rows.emplace();
  for (const auto& [group, id] : std::initializer_list<std::pair<const char*, const char*>>{
           {"approvals", "pending_approvals"},
           {"approvals", "automatic_approvals"},
           {"approvals", "lasting_approvals"},
           {"approvals", "model_providers"},
           {"privacy", "privacy"},
           {"privacy", "disclosures"},
           {"devices", "other_devices"},
           {"devices", "connected_services"},
           {"devices", "calendars"},
           {"agents", "agents"},
           {"agents", "models"},
           {"agents", "memory"},
           {"agents", "skills"},
           {"agents", "default_mentor"}}) {
    urnet::SidecarShellRow row;
    row.id = id;
    row.group_id = group;
    row.enabled = true;
    settings.shell.settings_rows->push_back(std::move(row));
  }
  areas.AddPreview("settings", std::move(settings));
  areas.SetPreviewList(Section::Account, account);
}

}  // namespace urnw::sidecar
