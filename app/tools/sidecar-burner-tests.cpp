// Executable spec for what Burner's screens work out for themselves
// (App/Sidecar/Areas/Burner/BurnerRules.h): a route's parts, a field that is ahead of
// its controller, the day a row of mail stands under, and the words of an id. The
// cases are the Linux app's (tests/SidecarBurnerTest.cpp) and more.
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sidecar-burner-tests.cpp -o /tmp/t
//   /tmp/t
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

// windows.h's own names, so that one used for a variable fails here too
#define near
#define far
#define small char
#define interface struct

#include "Sidecar/Areas/Burner/BurnerRules.h"

namespace {

using namespace urnw::sidecar::burner;

int gFailures = 0;
int gChecks = 0;

#define CHECK(condition) Check((condition), #condition, __LINE__)

void Check(bool condition, const char* what, int line) {
  ++gChecks;
  if (condition) return;
  ++gFailures;
  std::cout << "  FAIL line " << line << ": " << what << "\n";
}

bool Is(const char* key, const char* expected) { return key && std::string(key) == expected; }

using Lines = std::vector<std::string>;

void TestRoutes() {
  const std::string argument = JoinParts({"family@lee.ur.xyz", "", "repo-1"});
  CHECK(PartOf(argument, 0) == "family@lee.ur.xyz");
  CHECK(PartOf(argument, 1).empty());
  CHECK(PartOf(argument, 2) == "repo-1");
  CHECK(PartOf(argument, 3).empty());
  // the same place is the same route, with or without its empty parts
  CHECK(JoinParts({"sam@lee.ur.xyz", ""}) == JoinParts({"sam@lee.ur.xyz"}));
  CHECK(PartOf("", 0).empty());
}

void TestTypedText() {
  NumberedText text;
  text.Take("Saturday", 0);
  const int64_t shown = text.fill();
  CHECK(shown == 1 && text.text() == "Saturday");
  const int64_t first = text.Typed("Saturday,");
  const int64_t second = text.Typed("Saturday, early");
  CHECK(second == first + 1);
  // the answer to an edit that another has followed never takes the person's text back
  text.Take("Saturday,", first);
  CHECK(text.text() == "Saturday, early" && text.fill() == shown);
  // nor does the same text again move the caret
  text.Take("Saturday, early", second);
  CHECK(text.fill() == shown);
  // what the controller made of the last edit does show
  text.Take("Saturday early", second);
  CHECK(text.text() == "Saturday early" && text.fill() == shown + 1);
  text.Reset();
  CHECK(text.text().empty() && text.fill() == shown + 2);
  text.Reset();
  CHECK(text.fill() == shown + 2);
  text.Take("A new one", 1);
  CHECK(text.text() == "A new one");
}

struct Day {
  std::string day;
  int64_t count = 0;
};

void TestLists() {
  CHECK(ListEndOf(true, "idle") == ListEnd::More);
  CHECK(ListEndOf(false, "idle") == ListEnd::None);
  CHECK(ListEndOf(true, "loading") == ListEnd::Loading);
  CHECK(ListEndOf(false, "failed") == ListEnd::Failed);
  CHECK(NamesText({"shop.example", "market.example"}, 3) == "shop.example, market.example, +3");
  CHECK(NamesText({"", "market.example"}, 0) == "market.example");
  CHECK(NamesText({}, 3).empty());

  const std::vector<Day> days{{"today", 2}, {"yesterday", 1}};
  CHECK((DaysOfRows(days, 3) == Lines{"today", "today", "yesterday"}));
  // a row the days say nothing of has no day, and no day is given to a row that isn't there
  CHECK((DaysOfRows(days, 4) == Lines{"today", "today", "yesterday", ""}));
  CHECK((DaysOfRows(days, 1) == Lines{"today"}));
  CHECK(DatedVersion(7, "today") == DatedVersion(7, "today"));
  CHECK(DatedVersion(7, "today") != DatedVersion(8, "today"));
  CHECK(DatedVersion(7, "today") != DatedVersion(7, "yesterday"));
  CHECK(LocalPart("sam@lee.ur.xyz") == "sam@");
}

// Why messages stay in Trash: the table of every app (Android's MailTrashWordsTest.kt).
void TestTrash() {
  CHECK(!TrashKey("", false, ""));
  CHECK(!TrashKey("", true, "Desk"));
  CHECK(Is(TrashKey("clock", false, ""), "burner_trash_clock"));
  CHECK(Is(TrashKey("clock", true, "Desk"), "burner_trash_clock_device"));
  CHECK(Is(TrashKey("clock", true, ""), "burner_trash_clock_other"));
  CHECK(Is(TrashKey("offline", false, ""), "burner_trash_offline"));
  CHECK(Is(TrashKey("offline", true, "Desk"), "burner_trash_offline_device"));
  CHECK(Is(TrashKey("offline", true, ""), "burner_trash_offline_other"));
  CHECK(Is(TrashKey("busy", true, "Desk"), "burner_trash_busy"));
  CHECK(Is(TrashKey("queued", false, ""), "burner_trash_queued"));
  CHECK(Is(TrashKey("unreadable", false, ""), "burner_trash_unreadable"));
  CHECK(Is(TrashKey("failed", true, ""), "burner_trash_failed"));
}

// Mail that wasn't confirmed or was taken back, and mail on this device alone.
void TestTakenBack() {
  CHECK(Is(OutboxState("unconfirmed").key, "burner_state_unconfirmed"));
  CHECK(OutboxState("unconfirmed").shade == Shade::Caution);
  CHECK(Is(OutboxState("cancelled").key, "burner_state_cancelled"));
  CHECK(Is(CancelRefusalKey("MAIL_NOT_WAITING"), "burner_cancel_send_late"));
  CHECK(Is(CancelRefusalKey("new_id"), "burner_group_write_unknown"));
  CHECK(Is(TurnOffHereKey("none"), "burner_mail_turn_off_here_nobody_receives"));
  CHECK(Is(TurnOffHereKey("some"), "burner_mail_turn_off_here_other_receives"));
  CHECK(!TurnOffHereKey(""));
  CHECK(!TurnOffHereKey("new_state"));
  CHECK(Is(OffHereKey("none"), "burner_mail_off_here_nobody_receives"));
  CHECK(Is(OffHereKey("some"), "burner_mail_off_here_other_receives"));
  CHECK(Is(OffHereKey(""), "burner_mail_off_here"));
  CHECK(Is(RecordsRefusalKey("MAIL_BEGUN_ELSEWHERE"), "burner_records_unfinished_unnamed"));
  CHECK(Is(RecordsRefusalKey("MAIL_TURNED_OFF"), "burner_mail_turned_off"));
  CHECK(Is(RecordsRefusalKey("sign_in_again"), "api_error_sign_in_again"));
  // taking the mail over failed: only a device that was reached is said to receive it
  CHECK(Is(RecordsRefusalKey("receive_here", "some"), "burner_mail_off_here_other_receives"));
  CHECK(Is(RecordsRefusalKey("receive_here", "none"), "burner_unavailable"));
  CHECK(Is(RecordsRefusalKey("receive_here"), "burner_unavailable"));
  CHECK(Is(AllowedRefusalKey("allowed_full"), "burner_allowed_full"));
  CHECK(Is(AllowedRefusalKey("another"), "burner_unavailable"));
  CHECK(IsSameDomain("Example.COM", "example.com"));
  CHECK(!IsSameDomain("example.com", "example.com.example"));
  CHECK(!IsSameDomain("example.com", "example.org"));
  // who can turn the network's mail on again gets the button, and everybody else the way
  CHECK(!TurnedOffAskKey(true));
  CHECK(Is(TurnedOffAskKey(false), "burner_mail_turned_off_ask"));
  CHECK(OwnDomainsText(std::vector<std::string>{}).empty());
  CHECK(OwnDomainsText(std::vector<std::string>{"shop.example", "team.example"}) == "shop.example, team.example");
  CHECK(OwnDomainsText(std::vector<std::string>(10, "a.example")).ends_with(", +2"));
}

// A change that somebody said no to didn't go through; mail itself is there.
void TestRefusedChanges() {
  for (const auto key : {ChangeRefusalKey, CategoryRefusalKey}) {
    CHECK(Is(key("MAIL_REFUSED"), "storage_act_refused"));
    CHECK(Is(key("MAIL_UNAVAILABLE"), "burner_unavailable"));
    CHECK(Is(key("new_state"), "burner_unavailable"));
    CHECK(Is(key(""), "burner_unavailable"));
  }
  CHECK(Is(CategoryRefusalKey("MAIL_NOT_CONSENTED"), "burner_logins_not_consented"));
  CHECK(Is(CategoryRefusalKey("login_unavailable"), "burner_category_login_unavailable"));
}

// An id this app does not know is never said to be done, sent, running or nothing.
void TestUnknownIds() {
  const char* const kNew = "new_state";
  CHECK(Is(OutboxState(kNew).key, "burner_state_maybe_sent"));
  CHECK(Is(IndexerKey(kNew), "burner_indexer_unknown"));
  CHECK(Is(AddressResult(kNew, "").key, "burner_create_unreadable"));
  CHECK(Is(AddressCheck(kNew).key, "burner_check_not_available"));
  CHECK(!LabelWords(kNew));
  CHECK(!NoticeKey("done", kNew, false));
  CHECK(Is(UnsubscribeKey(kNew, ""), "burner_cleanup_unsafe"));
  CHECK(Is(SpamKey(kNew, -1), "burner_folder_spam"));
  CHECK(Is(TrashKey(kNew, false, ""), "burner_trash_failed"));
  CHECK(Is(TrashKey(kNew, true, "Desk"), "burner_trash_failed"));
  CHECK(Is(RoleKey(kNew), "team_people_role_member"));
  CHECK(Is(DecisionKey(kNew), "burner_unavailable"));
  CHECK(Is(EndUnsubscribeKey("no_answer"), "burner_end_unsubscribe_no_answer"));
  CHECK(Is(EndUnsubscribeKey("offline"), "burner_end_unsubscribe_offline"));
  CHECK(Is(EndUnsubscribeKey("refused"), "burner_end_unsubscribe_refused"));
  CHECK(Is(EndUnsubscribeKey(kNew), "burner_end_unsubscribe_refused"));
  CHECK(Is(RuleNameKey("unopened_lists"), "burner_rule_unopened_lists"));
  // no rule, and one of a newer sdk: nothing is said of either
  CHECK(!RuleNameKey(""));
  CHECK(!RuleNameKey(kNew));
  CHECK(Is(UnsubscribeFailureKey(kNew), "burner_cleanup_unsafe"));
  CHECK(Is(DomainPromptKey(kNew), "burner_unavailable"));
  CHECK(Is(RecordState(kNew).key, "burner_check_failed"));
  CHECK(Is(RecordEventKey(kNew), "burner_check_failed"));
  CHECK(Is(PolicyHoldKey(kNew), "burner_records_reports"));
  CHECK(Is(RecordsRefusalKey(kNew), "burner_unavailable"));
  CHECK(Is(IndexerErrorKey(kNew), "burner_unavailable"));
  CHECK(Is(MachineKey(kNew, false, ""), "burner_indexer_unknown"));
  CHECK(!SearchDeviceKey(kNew));
}

// The time today and under Yesterday, the weekday while it names one day, else the date.
// The table of plan/inventory/burner.md M0.5, with each moment's day in its own zone.
void TestWhen() {
  using namespace std::chrono_literals;
  using Day = std::chrono::year_month_day;
  constexpr Day kNow = 2026y / 12 / 23;
  const auto shown = [](Day now, Day mail, std::string_view day) { return WhenShown(day, DaysBetween(mail, now)); };
  CHECK(shown(kNow, kNow, "") == When::Time);
  CHECK(shown(kNow, 2026y / 12 / 24, "") == When::Time);  // a clock ahead
  CHECK(shown(kNow, 2026y / 12 / 22, "") == When::Weekday);
  CHECK(shown(kNow, 2026y / 12 / 17, "") == When::Weekday);
  CHECK(shown(kNow, 2026y / 12 / 16, "") == When::Date);
  CHECK(shown(kNow, 2025y / 12 / 23, "") == When::Date);
  CHECK(shown(2026y / 12 / 22, 2026y / 12 / 22, "") == When::Time);
  CHECK(shown(2026y / 3 / 8, 2026y / 3 / 2, "") == When::Weekday);  // over a change of the clock
  CHECK(shown(2026y / 3 / 8, 2026y / 3 / 1, "") == When::Date);
  CHECK(shown(kNow, kNow, "today") == When::Time);
  CHECK(shown(kNow, 2026y / 12 / 22, "yesterday") == When::Time);
  CHECK(shown(kNow, 2026y / 12 / 20, "week") == When::Weekday);
  CHECK(shown(kNow, 2026y / 12 / 2, "2026-12") == When::Date);
  CHECK(shown(kNow, 2025y / 11 / 2, "2025-11") == When::Date);
  // the heading's day counts, not one worked out again
  CHECK(shown(kNow, 2026y / 12 / 22, "today") == When::Time);
  CHECK(shown(kNow, 2026y / 12 / 16, "week") == When::Weekday);
  CHECK(shown(kNow, 2026y / 12 / 22, "2026-12") == When::Date);
}

// A network that keeps its own storage hears what it needs, and never that an Admin could set
// it up; every other one hears what it did before.
void TestSetupAsk() {
  const SetupAsk admin = SetupAskKeys("ask_admin", "");
  CHECK(!admin.need);
  CHECK(Is(admin.who, "burner_indexer_ask"));
  CHECK(!SetupAskKeys("set_up", "").need);
  CHECK(!SetupAskKeys("set_up", "").who);
  const SetupAsk member = SetupAskKeys("ask_admin", "ask_owner");
  CHECK(Is(member.need, "burner_indexer_own_computer"));
  CHECK(Is(member.who, "burner_indexer_own_computer_owner"));
  const SetupAsk owner = SetupAskKeys("set_up", "set_up");
  CHECK(Is(owner.need, "burner_indexer_own_computer"));
  CHECK(!owner.who);
  CHECK(!SetupAskKeys("ask_admin", "new_state").who);
}

struct FakeNotice {
  std::string readers = "cathedral";
  bool set_up_by_me = false;
  std::string set_up_by;
  int64_t set_up_at_millis = 1'000;
  int64_t receives_from_millis = 5'000;
  bool receiving = false;
  bool restarted = false;
  std::string started_by_device;
  int64_t answered_at_millis = 0;
};

// Who can read the mail is said to everybody and first; a time that is past and not true is
// not said at all.
void TestIndexerNotice() {
  FakeNotice notice;
  NoticeKeys says = NoticeKeysOf(notice, "", 2'000);
  CHECK(Is(says.readers, "burner_indexer_readers_cathedral"));
  CHECK(Is(says.setUp, "burner_indexer_set_up_on"));
  CHECK(Is(says.receives, "burner_indexer_receives_from"));
  CHECK(Is(says.saved, "burner_indexer_saved_mail"));
  CHECK(Is(says.answered, "burner_indexer_not_answered"));
  CHECK(!says.restarted);
  CHECK(!says.unknownDevice);
  CHECK(!NoticeKeysOf(notice, "shared", 6'000).receives);
  CHECK(!NoticeKeysOf(notice, "shared", 6'000).saved);
  CHECK(Is(NoticeKeysOf(notice, "not_shared", 6'000).saved, "burner_indexer_saved_mail"));
  notice.receiving = notice.restarted = true;
  notice.set_up_by = "Dana Lee";
  notice.answered_at_millis = 3'000;
  says = NoticeKeysOf(notice, "shared", 2'000);
  CHECK(Is(says.setUp, "burner_indexer_set_up_by"));
  CHECK(Is(says.receives, "burner_indexer_receives_now"));
  CHECK(Is(says.answered, "burner_indexer_answered"));
  CHECK(Is(says.restarted, "burner_indexer_restarted_unnamed"));
  CHECK(Is(says.unknownDevice, "burner_indexer_restarted_unknown"));
  notice.set_up_by_me = true;
  notice.started_by_device = "sam-laptop";
  notice.readers = {};
  says = NoticeKeysOf(notice, "", 2'000);
  CHECK(!says.readers);
  CHECK(Is(says.setUp, "burner_indexer_set_up_by_me"));
  CHECK(Is(says.restarted, "burner_indexer_restarted"));
  notice.set_up_at_millis = 0;
  CHECK(!NoticeKeysOf(notice, "", 2'000).setUp);
}

// Nothing to say has no words.
void TestNothingToSay() {
  CHECK(!AddressCheck(""));
  CHECK(!AddressResult("", "MAIL_INVALID"));
  CHECK(!UnsubscribeKey("offered", ""));
  CHECK(!SpamKey("", 97));
  CHECK(!UnsubscribeFailureKey(""));
  CHECK(!PolicyHoldKey(""));
  CHECK(!IndexerErrorKey(""));
  // a mode that is not known says nothing of how events are approved
  CHECK(!EventsModeKey(""));
  CHECK(!EventsModeKey("new_state"));
}

// The page Spam. What isn't known here is said at its widest, and asked about first.
void TestSpamPage() {
  constexpr const char* kNew = "new_state";
  CHECK(Is(SpamChoiceKey("filter"), "burner_spam_model_filter"));
  CHECK(Is(SpamChoiceKey("device"), "burner_spam_model_device"));
  CHECK(!SpamChoiceKey("sealed"));
  CHECK(!SpamChoiceLine("filter").key);
  CHECK(Is(SpamChoiceLine("device").key, "burner_spam_model_device_line"));
  CHECK(Is(SpamChoiceLine("sealed").key, "burner_spam_model_sealed_line"));
  CHECK(Is(SpamChoiceLine("key").key, "burner_spam_model_key_line"));
  CHECK(SpamChoiceLine("key").names && SpamChoiceLine("provider").names && !SpamChoiceLine("sealed").names);
  CHECK(Is(SpamChoiceLine(kNew).key, "burner_spam_model_provider_line"));
  CHECK(!SpamChoiceAsks("filter"));
  CHECK(!SpamChoiceAsks("device"));
  for (const char* away : {"sealed", "provider", "key", "new_state"}) CHECK(SpamChoiceAsks(away));
  CHECK(!SpamWhyKey(""));
  CHECK(Is(SpamWhyKey("model_unread"), "burner_rule_model_unread"));
  CHECK(Is(SpamWhyKey("disclosure"), "burner_spam_why_disclosure"));
  CHECK(Is(SpamWhyKey("day_limit"), "burner_spam_why_day_limit"));
  CHECK(Is(SpamWhyKey(kNew), "burner_spam_failed"));
}

void TestWords() {
  CHECK(Is(EventsModeKey("ask"), "settings_auto_approval_ask"));
  CHECK(Is(EventsModeKey("auto"), "auto"));
  CHECK(Is(AddressResult("refused", "MAIL_NO_MAILBOX").key, "burner_create_no_mailbox"));
  CHECK(Is(AddressResult("refused", "another").key, "burner_create_refused"));
  // a failed change that Undo made is not the change that failed
  CHECK(Is(NoticeKey("failed", "archive", true), "burner_undo_failed"));
  CHECK(Is(NoticeKey("failed", "archive", false), "burner_change_failed"));
  CHECK(Is(NoticeKey("done", "not_spam", false), "burner_done_not_spam"));
  // a report says what became of itself, never that something was done to the message
  CHECK(!NoticeKey("done", "report", false));
  CHECK(!ReportKey(""));
  CHECK(Is(ReportKey("waiting"), "burner_spam_report_waiting"));
  CHECK(Is(ReportKey("sent"), "burner_spam_reported"));
  CHECK(Is(ReportAskKey("network"), "burner_spam_report_ask"));
  CHECK(Is(ReportAskKey("provider"), "burner_spam_report_ask_provider"));
  CHECK(Is(ActKey("report"), "burner_spam_report_yes"));
  // the filter's word takes its number only where there is one
  CHECK(Is(SpamKey("filter", 97), "burner_spam_filter"));
  CHECK(Is(SpamKey("filter", -1), "burner_spam_filter_plain"));
  // a model answers yes or no: it goes by its name, and never by a number
  CHECK(Is(SpamKey("model", 97, true), "burner_spam_by_model"));
  CHECK(Is(SpamKey("model", 97), "burner_spam_by_model_plain"));
  CHECK(Is(ChoiceKey("keep"), "burner_cleanup_keep"));
  CHECK(Is(ChoiceKey("unsubscribe_block"), "burner_cleanup_both"));
  CHECK(Is(UnsubscribeWhyKey(""), "burner_cleanup_signed"));
  CHECK(Is(MachineKey("running", true, ""), "burner_indexer_unreachable"));
  CHECK(Is(MachineKey("stopped", false, "balance"), "burner_indexer_stopped_balance"));
  // a record that is right is quiet, one that is not is not
  CHECK(RecordState("set").shade == Shade::Quiet);
  CHECK(RecordState("missing").shade == Shade::Caution);
  // an event may name a state of the record
  CHECK(Is(RecordEventKey("missing"), "burner_records_missing"));

  const auto [name, line] = PurposeParts("DKIM \xC2\xB7 signs what you send \xC2\xB7 always");
  CHECK(name == "DKIM" && line == "signs what you send \xC2\xB7 always");
  CHECK((PurposeParts("DKIM") == std::pair<std::string, std::string>{"DKIM", ""}));
  CHECK((LinesOf("ns1.ur.xyz\n\n \t\nns2.ur.xyz\n") == Lines{"ns1.ur.xyz", "ns2.ur.xyz"}));
  CHECK(LinesOf("").empty());
}

void TestLoginWords() {
  const LoginWords named = WordsOfLogin("Library", "sam.lee", "a@lee.ur.xyz");
  CHECK(named.title == "Library" && !named.isAddress && named.under == "sam.lee");
  CHECK(WordsOfLogin("sam.lee", "sam.lee", "").under.empty());
  const LoginWords who = WordsOfLogin("", "sam.lee", "a@lee.ur.xyz");
  CHECK(who.title == "sam.lee" && !who.isAddress && who.under.empty());
  const LoginWords address = WordsOfLogin("", "", "a@lee.ur.xyz");
  CHECK(address.title == "a@lee.ur.xyz" && address.isAddress && address.under.empty());
}

// A message's block as its texts, "<" before those that read from the left.
std::vector<std::wstring> Drawn(const std::vector<std::wstring>& parts) {
  std::vector<std::wstring> texts;
  for (const TextRun& run : RunsOfBlock(parts)) {
    texts.push_back(run.fromLeft ? L"<" : L"");
    for (const TextPiece& piece : run.pieces) texts.back() += piece.text;
  }
  return texts;
}

void TestMessageText() {
  using Texts = std::vector<std::wstring>;
  const std::wstring arabic = L"\x0634\x0643\x0631";
  // in English, and a code alone, one text has it right
  CHECK((Drawn({L"Your code:\n418 302\nBye"}) == Texts{L"Your code:\n418 302\nBye"}));
  CHECK((Drawn({L"418 302"}) == Texts{L"418 302"}));
  CHECK((Drawn({arabic + L"\n418 302\n+1 555 010 0199\n" + arabic}) ==
         Texts{arabic, L"<418 302\n+1 555 010 0199", arabic}));
  // a line without digits, or with nothing, stands apart from nothing
  CHECK((Drawn({arabic + L"\n---\n\n" + arabic}) == Texts{arabic + L"\n---\n\n" + arabic}));
  CHECK((Drawn({arabic + L"\n418 302\n\n" + arabic}) == Texts{arabic, L"<418 302\n", arabic}));
  // a line made of parts, one of them a link, keeps which is which
  const std::vector<TextRun> runs = RunsOfBlock({arabic + L"\n418 ", L"302", L"\n" + arabic});
  CHECK(runs.size() == 3 && runs[1].fromLeft && runs[1].pieces.size() == 2 && runs[1].pieces[1].part == 1);
  CHECK(runs.size() == 3 && runs[2].pieces.size() == 1 && runs[2].pieces[0].part == 2);
  CHECK(Drawn({}).size() == 1);
  // a sender who changes sides at every line
  std::wstring many;
  for (int i = 0; i < 1000; ++i) many += arabic + L"\n1 2\n";
  const std::vector<TextRun> all = RunsOfBlock({many});
  CHECK(all.size() == kTextRunMaxCount && !all.back().fromLeft);
  std::wstring back;
  for (const TextRun& run : all) {
    if (!back.empty()) back += L"\n";
    for (const TextPiece& piece : run.pieces) back += piece.text;
  }
  CHECK(back == many);
}

// A block as the sdk gives it, in the names its header has.
struct SentBlock {
  int64_t quote = 0;
  int64_t list = 0;
  bool right_to_left = false;
};

void TestSentMessage() {
  // the first stands at the top, whatever it is
  const SentBlock text;
  CHECK(PlaceOfBlock<SentBlock>(nullptr, text).gap == 0);
  CHECK(PlaceOfBlock<SentBlock>(nullptr, {.quote = 2}).joinedQuotes == 0);
  CHECK(PlaceOfBlock(&text, text).gap == kBlockGap && PlaceOfBlock(&text, text).indent == 0);
  // an item keeps to the one above it, and the one after the list doesn't
  const SentBlock item{.list = 1};
  const SentBlock inner{.list = 2};
  CHECK(PlaceOfBlock(&item, item).gap == kItemGap && PlaceOfBlock(&item, text).gap == kBlockGap);
  CHECK(PlaceOfBlock(&item, inner).indent == kListStep);
  CHECK(PlaceOfBlock<SentBlock>(nullptr, {.list = 90}).indent == kListStep * kListStepMaxCount);
  // a quote's line goes on where the next block is inside it too, and on the same side
  const SentBlock quote{.quote = 1};
  const SentBlock deep{.quote = 3};
  CHECK(PlaceOfBlock(&deep, quote).joinedQuotes == 1 && PlaceOfBlock(&quote, deep).joinedQuotes == 1);
  const SentBlock right{.quote = 1, .right_to_left = true};
  CHECK(PlaceOfBlock(&quote, right).joinedQuotes == 0 && PlaceOfBlock(&right, right).joinedQuotes == 1);

  // a code alone, in a message that reads from the right, still reads from the left
  const std::vector<TextRun> code = RunsOfBlock({L"418 302"}, true);
  CHECK(code.size() == 1 && code[0].fromLeft);
  CHECK(!RunsOfBlock({L"418 302"}, false)[0].fromLeft);

  CHECK(Is(LeftOutKey("end"), "burner_left_out_end"));
  CHECK(!LeftOutKey("") && !LeftOutKey("another"));
  // no act without what the sender learns by it
  for (const char* state : {"offered", "loading", "failed", "off", "loaded", "", "browser", "another"}) {
    const WebPictures said = WebPictureKeys(state);
    CHECK(said.line || !said.act);
  }
  CHECK(Is(WebPictureKeys("offered").act, "burner_load_images") && Is(WebPictureKeys("failed").act, "retry"));
  CHECK(WebPictureKeys("off").line && !WebPictureKeys("off").act && !WebPictureKeys("loaded").line);
}

void TestFiles() {
  const auto saved = [](const std::wstring& name, const std::wstring& stem, const std::wstring& extension) {
    const SaveName is = SaveNameOf(name);
    return is.stem == stem && is.extension == extension;
  };
  CHECK(saved(L"tickets.pdf", L"tickets", L".pdf"));
  CHECK(saved(L"backup.tar.gz", L"backup.tar", L".gz"));
  // no ending, or one that the system's window takes for none
  CHECK(saved(L"README", L"README", L"."));
  CHECK(saved(L".profile", L".profile", L"."));
  CHECK(saved(L"minutes of 4.11. final", L"minutes of 4.11. final", L"."));
  CHECK(saved(L"notes.", L"notes.", L"."));
  CHECK(saved(L"a.abcdefghijklmnopqrstuvwxyz", L"a.abcdefghijklmnopqrstuvwxyz", L"."));
  CHECK(saved(L"", L"", L"."));
  // both kinds are named only where there are two
  CHECK(NamesBothKinds("EXE", "PDF") && !NamesBothKinds("EXE", "") && !NamesBothKinds("", "PDF"));
  CHECK(!NamesBothKinds("PDF", "PDF"));

  CHECK(!AttachErrorKey(""));
  CHECK(Is(AttachErrorKey("files_too_large"), "burner_attach_too_large"));
  CHECK(Is(AttachErrorKey("files_too_many"), "burner_attach_too_many"));
  CHECK(Is(AttachErrorKey("another"), "burner_attach_failed"));
  CHECK(Is(KeepsKey(true), "burner_keeps_draft_saved") && Is(KeepsKey(false), "burner_keeps_draft"));
  // an address that the network's own policy refuses
  CHECK(Is(AddressResult("refused", "MAIL_NOT_ALLOWED").key, "burner_create_not_allowed"));
}

}  // namespace

int main() {
  TestRoutes();
  TestTypedText();
  TestLists();
  TestTrash();
  TestTakenBack();
  TestRefusedChanges();
  TestSetupAsk();
  TestIndexerNotice();
  TestUnknownIds();
  TestWhen();
  TestNothingToSay();
  TestWords();
  TestSpamPage();
  TestMessageText();
  TestSentMessage();
  TestFiles();
  TestLoginWords();
  std::cout << (gChecks - gFailures) << " of " << gChecks << " checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
