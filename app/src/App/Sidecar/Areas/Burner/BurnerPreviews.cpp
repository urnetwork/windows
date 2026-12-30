// Burner's screens with values written here, to look at with no account and no
// network: --preview-ui=sidecar.burner.<name>. The names and what each shows are the
// Linux app's (sidecar/burner/BurnerPreviews.cpp, PagePreviews.cpp). Nothing here is
// reached any other way.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <ctime>
#include <functional>
#include <string>
#include <utility>

#include "Sidecar/Areas/Burner/BurnerRules.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"
#include "Sidecar/Areas/Burner/OutgoingRules.h"

namespace urnw::sidecar::burner {
namespace {

constexpr const char* kContent = R"("read":{"state":"content","stale":"none"})";

// A list of so many rows, each of them new, and more after them where `older` says so.
std::string List(int added, bool older = false) {
  const std::string count = std::to_string(added);
  return R"({"count":)" + count + R"(,"total_count":)" + count + R"(,"reset":true,"has_older":)" +
         (older ? "true" : "false") +
         R"(,"older":"idle","newer":"idle","edits":[{"start":0,"removed":0,"added":)" + count +
         "}]}";
}

std::string FullHome() {
  return std::string("{\"version\":1,") + kContent + R"(,"body":"mail","indexer":"standing",
    "can_add_inbox":true,"can_write":true,"inbox_count":4,"group_count":2,"category_count":4,"burned_count":2,
    "inbox_list":)" +
         List(4) + R"(,"inboxes":[
      {"key":"all","version":1,"kind":"all","receives":true,"unread":{"count":14}},
      {"key":"sam@lee.ur.xyz","version":1,"kind":"main","address":"sam@lee.ur.xyz","name":"sam@lee.ur.xyz","receives":true,"unread":{"count":9}},
      {"key":"news@lee.ur.xyz","version":1,"kind":"own","address":"news@lee.ur.xyz","name":"Newsletters","receives":true,"unread":{"count":999,"more":true}},
      {"key":"admin@lee.ur.xyz","version":1,"kind":"admin","address":"admin@lee.ur.xyz","name":"admin@lee.ur.xyz","receives":true,"unread":{"count":0}}],
    "group_list":)" +
         List(2) + R"(,"groups":[
      {"key":"family@lee.ur.xyz","version":1,"kind":"group","address":"family@lee.ur.xyz","name":"Family","receives":true,"unread":{"count":2},"you":true,"people":["dana","mo"],"others_count":2,"manages":true},
      {"key":"club@lee.ur.xyz","version":1,"kind":"group","address":"club@lee.ur.xyz","name":"club@lee.ur.xyz","receives":true,"unread":{"count":0},"you":true}],
    "category_list":)" +
         List(4) + R"(,"categories":[
      {"key":"p4k2.lee.ur.xyz","version":1,"address":"shop@p4k2.lee.ur.xyz","sites":["shop.example","market.example"],"more_sites_count":3,"site_count":5,"has_password":true,"has_code":true,"has_notes":true,"unread":{"count":3}},
      {"key":"t9m1.lee.ur.xyz","version":1,"address":"bank@t9m1.lee.ur.xyz","sites":["bank.example"],"site_count":1,"has_password":true,"has_passkey":true,"unread":{"count":0}},
      {"key":"w3q8.lee.ur.xyz","version":1,"address":"travel@w3q8.lee.ur.xyz","sites":["trains.example"],"site_count":1,"has_password":true,"paused":true},
      {"key":"z5r7.lee.ur.xyz","version":1,"address":"z5r7.lee.ur.xyz","site_count":0}],
    "burned_list":)" +
         List(0) + R"(,"burned":[],
    "codes":[{"category_key":"p4k2.lee.ur.xyz","code":"418302","code_text":"418 302"}]})";
}

// Saved logins that no category holds: with a site's name, without one, without an
// address or a username, and one of a burned category.
const char* const kLogins = R"("logins":[
      {"key":"e7","version":1,"page_key":"login:e7","name":"Library","username":"sam.lee","has_password":true,"has_notes":true,"group":"current"},
      {"key":"e8","version":1,"page_key":"login:e8","username":"sam@example.com","has_password":true,"has_code":true,"group":"current"},
      {"key":"e9","version":1,"page_key":"login:e9","address":"old@h7d3.lee.ur.xyz","has_password":true,"group":"archived"}])";

std::string OffHome(const std::string& more) {
  return std::string("{\"version\":1,") + kContent + R"(,"body":"off")" + more + "}";
}

const char* const kOutbox = R"({"version":1,"count":2,"state":"waiting"})";
const char* const kRecords = R"({"version":1,"need_count":1,"can_turn_on":false})";

void AddHome(Areas& areas, const std::string& name, const std::string& home,
             const std::string& outbox = {}, const std::string& records = {}) {
  areas.AddPreview("burner." + name, {Section::Burner,
                                      [home, outbox, records](const ScreenContext& context) {
                                        return PreviewHome(context, home, outbox, records);
                                      },
                                      {}});
}

// So many minutes ago, in milliseconds.
std::string Ago(int64_t minutes) {
  return std::to_string((static_cast<int64_t>(std::time(nullptr)) - minutes * 60) * 1000);
}

std::string With(const std::string& more) {
  return std::string("{\"version\":1,") + kContent + "," + more + "}";
}
std::string Only(const std::string& read) { return R"({"version":1,"read":)" + read + "}"; }

const char* const kReading = R"({"state":"loading","stale":"none"})";
const char* const kEmpty = R"({"state":"empty","stale":"none"})";
const char* const kFailed = R"({"state":"failed","stale":"none","can_retry":true})";
const char* const kRefused = R"({"state":"not_allowed","stale":"none"})";

// ---- mail ------------------------------------------------------------------------------

std::string MailRowOf(int at, const std::string& sender, const std::string& subject,
                      const std::string& snippet, int64_t minutes, const std::string& more = {}) {
  return R"({"key":"m)" + std::to_string(at) + R"(","version":1,"sender_name":")" + sender +
         R"(","sender_address":"hello@example.com","sender_initial":")" + sender.substr(0, 1) +
         R"(","sender_color":)" + std::to_string(at) + R"(,"subject":")" + subject +
         R"(","snippet":")" + snippet + R"(","time_millis":)" + Ago(minutes) + more + "}";
}

const char* const kChips = R"("chips":[{"address":"sam@lee.ur.xyz","name":"sam@lee.ur.xyz"},
  {"address":"news@lee.ur.xyz","name":"Newsletters"},{"address":"family@lee.ur.xyz","name":"Family"}])";

std::string AllMail() {
  std::string rows =
      MailRowOf(
          1, "Shop Example", "418 302 is your sign-in code",
          "Enter this code to finish signing in. It works for ten minutes.", 4,
          R"(,"unread":true,"code":"418302","code_text":"418 302","inbox_name":"shop@p4k2.lee.ur.xyz")") +
      "," +
      MailRowOf(
          2, "Dana Lee", "Saturday", "Shall we take the early train? I can bring the tickets.", 38,
          R"(,"unread":true,"flagged":true,"attachment_count":2,"inbox_name":"sam@lee.ur.xyz")") +
      "," +
      MailRowOf(3, "Trains Example with a very long name for a sender", "Your booking is changed",
                "The 08:14 now leaves from platform 4. Nothing else changes.", 60 * 26,
                R"(,"inbox_name":"travel@w3q8.lee.ur.xyz")") +
      "," + MailRowOf(4, "", "", "", 60 * 27, R"(,"inbox_name":"sam@lee.ur.xyz")");
  for (int at = 5; at < 45; ++at) {
    rows += "," + MailRowOf(at, "Newsletter " + std::to_string(at),
                            "This week, number " + std::to_string(at),
                            "Five things to read, and one to skip.", 60 * 24 * at,
                            R"(,"inbox_name":"Newsletters")");
  }
  return rows;
}

std::string MailList(const std::string& read, const std::string& more = {}) {
  return R"({"version":1,"read":)" + read +
         R"(,"place":"all","folder":"inbox","unread":{"count":14},"can_manage":true,)" + kChips +
         R"(,"list":)" + List(44, true) + R"(,"rows":[)" + AllMail() +
         R"(],"days":[{"day":"today","count":2},{"day":"yesterday","count":2},{"day":"week","count":2},{"day":"2025-12","count":38}])" +
         more + "}";
}

std::string Message(const std::string& more, const std::string& last = R"({"block":2,"text":"Dana"})") {
  return With(
      R"("id":"m2","message":{"id":"m2","sender_name":"Dana Lee","sender_address":"dana@example.com",
    "sender_initial":"D","sender_color":3,"subject":"Saturday, and the tickets for the early train","time_millis":)" +
      Ago(38) + R"(,"address":"sam@lee.ur.xyz","unread":false,"flagged":true,"label":"validated")" +
      more + R"(},
    "content":{"parts":[
      {"block":0,"text":"Shall we take the early train? I can bring the tickets."},
      {"block":1,"text":"The times are on "},{"block":1,"text":"the station's page","url":"https://trains.example/times?day=saturday","host":"trains.example"},{"block":1,"text":", and the café opens at seven."},
      )" + last + R"(],
      "headers":[{"name":"From","value":"Dana Lee <dana@example.com>"},{"name":"To","value":"sam@lee.ur.xyz"},{"name":"Message-ID","value":"<4f2a@example.com>"}]},
    "file_count":2,"file_byte_count":1240000,"file_list":)" +
      List(2) + R"(,"files":[
      {"key":"f1","version":1,"number":1,"name":"tickets.pdf","type":"application/pdf","kind":"document","byte_count":240000,"format":"PDF","can_save":true,"can_open":true},
      {"key":"f2","version":1,"number":2,"name":"a photo with a long name from the station.jpg","type":"image/jpeg","kind":"image","byte_count":1000000,"format":"JPEG","can_save":true,"can_open":true}],
    "bar":[{"act":"reply"},{"act":"archive","leaves":true},{"act":"trash","leaves":true},{"act":"unread"}],
    "menu":[{"act":"forward"},{"act":"unflag"},{"act":"spam","leaves":true}])");
}

// A message as it was sent: its blocks, and what else its snapshot says.
std::string Sent(const std::string& blocks, const std::string& more,
                 const std::string& leftOut = {}, const std::string& files = {}) {
  return With(
      R"("id":"m2","message":{"id":"m2","sender_name":"Trains Example","sender_address":"news@trains.example",
    "sender_initial":"T","sender_color":1,"subject":"Your journey on Saturday","time_millis":)" +
      Ago(38) + R"(,"address":"sam@lee.ur.xyz","label":"validated"},"content":{"left_out":")" +
      leftOut + R"(","blocks":[)" + blocks +
      R"(],"headers":[{"name":"From","value":"Trains Example <news@trains.example>"}]},
    "bar":[{"act":"reply"},{"act":"archive","leaves":true},{"act":"trash","leaves":true},{"act":"unread"}],
    "menu":[{"act":"forward"},{"act":"flag"},{"act":"spam","leaves":true}],"can_show_as_text":true)" +
      more + files);
}

const char* const kSentBlocks = R"(
  {"kind":"heading","level":1,"spans":[{"text":"Your journey on Saturday"}]},
  {"kind":"paragraph","spans":[{"text":"Hello Sam, your train leaves at "},{"text":"08:14","bold":true},{"text":" from "},{"text":"platform 4","italic":true},{"text":", not "},{"text":"platform 2","strike":true},{"text":". See "},{"text":"trains.example/times","link":{"number":1,"url":"https://click.mailer.example/r/77","host":"click.mailer.example","other_host":"trains.example"}},{"text":" for more."}]},
  {"kind":"picture","picture":{"number":1,"text":"The station in the morning","width":480,"height":270,"inside":true}},
  {"kind":"heading","level":3,"spans":[{"text":"What to bring"}]},
  {"kind":"item","list":1,"number":1,"spans":[{"text":"Your ticket, on paper or on your phone"}]},
  {"kind":"item","list":1,"number":2,"spans":[{"text":"The code "},{"text":"KX-41 7","code":true}]},
  {"kind":"item","list":2,"spans":[{"text":"It opens the gate, and it works for the whole day, also if you leave the station and come back later"}]},
  {"kind":"paragraph","list":1,"spans":[{"text":"The gate closes two minutes before."}]},
  {"kind":"rule"},
  {"kind":"pre","spans":[{"text":"08:14  Northgate\n09:02  Lakeside\n09:41  Harbour"}]},
  {"kind":"picture","picture":{"number":5,"text":"A map of the way to platform 4","inside":false,"host":"img.trains.example"}},
  {"kind":"paragraph","quote":1,"spans":[{"text":"On Monday you wrote:"}]},
  {"kind":"paragraph","quote":2,"spans":[{"text":"Is the early train still running?"}]},
  {"kind":"paragraph","quote":1,"spans":[{"text":"I would like two seats by the window."}]},
  {"kind":"paragraph","spans":[{"text":"Questions? "},{"text":"Write to us","link":{"number":2,"url":"","mail_to":{"to":["help@trains.example"],"subject":"My journey"}}}]})";
const char* const kSentRightBlocks = R"(
  {"kind":"heading","level":2,"right_to_left":true,"spans":[{"text":"رحلتك يوم السبت"}]},
  {"kind":"paragraph","right_to_left":true,"spans":[{"text":"مرحبا سام، يغادر قطارك في الساعة "},{"text":"08:14","bold":true},{"text":" من الرصيف 4."}]},
  {"kind":"paragraph","right_to_left":true,"spans":[{"text":"418 302"}]},
  {"kind":"item","list":1,"number":1,"right_to_left":true,"spans":[{"text":"تذكرتك"}]},
  {"kind":"item","list":1,"number":2,"right_to_left":true,"spans":[{"text":"بطاقة هويتك"}]},
  {"kind":"paragraph","quote":1,"right_to_left":true,"spans":[{"text":"هل ما زال القطار المبكر يعمل؟"}]},
  {"kind":"paragraph","quote":1,"spans":[{"text":"Is the early train still running?"}]},
  {"kind":"paragraph","spans":[{"text":"Trains Example"}]})";
const char* const kSentPictures = R"(
  {"kind":"paragraph","spans":[{"text":"Three pictures from the platform."}]},
  {"kind":"picture","picture":{"number":3,"text":"The clock","width":320,"height":200,"inside":true}},
  {"kind":"picture","picture":{"number":2,"text":"The old engine","inside":true}},
  {"kind":"picture","picture":{"number":4,"text":"The new timetable","inside":false,"host":"img.trains.example"},"link":{"number":1,"url":"https://trains.example/times","host":"trains.example"}})";
const char* const kOddFiles = R"(,"file_count":2,"file_byte_count":2240000,"files":[
      {"key":"f1","version":1,"number":1,"name":"tickets.pdf","type":"application/pdf","kind":"document","byte_count":240000,"format":"PDF","can_save":true,"can_open":true},
      {"key":"f2","version":1,"number":2,"name":"invoice.pdf","type":"application/pdf","kind":"program","byte_count":2000000,"format":"EXE","name_format":"PDF","disagrees":true,"runs":true,"can_save":true}],"file_list":)";

// ---- compose ------------------------------------------------------------------------------

std::string Form(const std::string& more) {
  return With(R"("kind":"new","state":"form","start_number":1,"from":"sam@lee.ur.xyz",
    "froms":["sam@lee.ur.xyz","news@lee.ur.xyz"],"recipient_max_count":100)" +
              more);
}

// What was typed: with an address that is wrong the message can't go out.
std::string Typed(bool bad = false) {
  return R"(,
    "to":{"entered":[{"address":"dana@example.com"},)" +
         std::string(bad ? R"({"address":"mo@example","bad":true})" : R"({"address":"mo@mail.example"})") +
         R"(],"typed":{"text":"","number":1}},
    "cc":{"entered":[],"typed":{"text":"","number":1}},"bcc":{"entered":[],"typed":{"text":"","number":1}},
    "subject":{"text":"Saturday","given":true,"number":1},
    "text":{"text":"The early train suits me.\n\nSam","given":true,"number":1})";
}

// ---- categories and groups ----------------------------------------------------------------

std::string Category(const std::string& more) {
  return With(
      R"("label":"p4k2.lee.ur.xyz","name":"p4k2.lee.ur.xyz","state":"live","created_millis":)" +
      Ago(60 * 24 * 70) + R"(,"can_manage":true,"can_add_login":true,"can_edit_logins":true,
    "addresses":[{"address":"shop@p4k2.lee.ur.xyz","label":"p4k2.lee.ur.xyz","current":true,"receives":true},
      {"address":"shop@h7d3.lee.ur.xyz","label":"h7d3.lee.ur.xyz","receives":true,"rotated_millis":)" +
      Ago(60 * 24 * 3) + R"(,"ends_millis":)" + Ago(-60 * 24 * 27) + R"(}],
    "login_count":2,"login_list":)" +
      List(2) + R"(,"logins":[
      {"key":"e1","version":1,"name":"Shop","url":"https://shop.example","username":"sam","address":"shop@p4k2.lee.ur.xyz","has_password":true,"has_notes":true,"has_code":true,"can_rotate":true,"can_end":true},
      {"key":"e2","version":1,"name":"Market","url":"https://market.example","address":"shop@p4k2.lee.ur.xyz","has_passkey":true}],
    "mail_read":{"state":"content","stale":"none"},"mail_unread":{"count":3},"mail_list":)" +
      List(1) + R"(,"mail":[)" +
      MailRowOf(1, "Shop Example", "418 302 is your sign-in code", "Enter this code to finish signing in.", 4,
                R"(,"unread":true,"code":"418302","code_text":"418 302")") +
      "]" + more);
}

const char* const kPeople =
    R"("people":{"scope":"team","read":{"state":"content","stale":"none"},"can_invite":true,"count":3,"chosen_count":2})";

std::string PeopleRows() {
  return R"("people_list":)" + List(3) + R"(,"people_rows":[
      {"key":"u4","version":1,"name":"Ana Ruiz","address":"ana@lee.ur.xyz","role":"admin","chosen":true},
      {"key":"u5","version":1,"name":"Ben","address":"ben@lee.ur.xyz","role":"member","chosen":true},
      {"key":"u6","version":1,"address":"kit@lee.ur.xyz","role":"guest"}])";
}

std::string GroupPage(const std::string& more) {
  return With(
      R"("address":"family@lee.ur.xyz","name":"Family","repo_id":"r1","receives":true,"manages":true,"can_manage":true,
    "person_count":3,"person_list":)" +
      List(3) + R"(,"persons":[
      {"key":"u1","version":1,"name":"Sam Lee","address":"sam@lee.ur.xyz","role":"owner","me":true},
      {"key":"u2","version":1,"name":"Dana Lee","address":"dana@lee.ur.xyz","role":"member","can_remove":true},
      {"key":"u3","version":1,"address":"mo@lee.ur.xyz","role":"guest","can_remove":true}],
    "mail_read":{"state":"content","stale":"none"},"mail_unread":{"count":2},"mail_list":)" +
      List(1) + R"(,"mail":[)" +
      MailRowOf(1, "Dana Lee", "Saturday", "Shall we take the early train?", 38,
                R"(,"unread":true)") +
      "]" + more);
}

std::string NewGroup(const std::string& more) {
  return With(
      R"("receiver":{"mode":"store","name":"sam-desktop","online":true},"offered":true,"private":true,
    "form":{"text":"family","fill_number":1,"suffix":"@lee.ur.xyz","check":"available","can_create":true},)" +
      std::string(kPeople) + "," + PeopleRows() + R"(,"can_create":true)" + more);
}

// ---- tools ----------------------------------------------------------------------------------

std::string Tools(const std::string& more) {
  return With(R"("target":"available","address":"sam@lee.ur.xyz","can_clean":true,)" + more);
}
const char* const kCalendars = R"("calendar_read":{"state":"content","stale":"none"},"calendars":[
      {"repo_id":"c1","label":"Home","calendar":"sam","host":"calendar.example","writable":true,"default":true},
      {"repo_id":"c2","label":"Work, with a name that is longer than the row has room for","host":"work.example"}])";

std::string SenderCards() {
  return R"("cards":[
      {"key":"list:news.example","name":"News Example","kind":"list","verified":true,"message_count":42,"opened_count":0,
       "subjects":["This week, number 42","This week, number 41","Our prices change in January"],
       "reason_ids":["mailing_list","never_opened"],"choice":"unsubscribe_block","primary":"unsubscribe_block"},
      {"key":"address:win@prize.example","name":"Prize Office","kind":"spam","message_count":7,"opened_count":0,
       "subjects":["You have won"],"reason_ids":["in_spam","sender_checks"],"why_id":"spam","choice":"block","primary":"block"},
      {"key":"address:lee@example.com","name":"Lee","kind":"person","verified":true,"message_count":3,"opened_count":3,
       "why_id":"not_a_list","choice":"keep","primary":"block"}])";
}

std::string Blocked(const std::string& more) {
  return With(
      R"("can_change":true,"blocked_count":2,"kept_count":1,"unblocked_count":1,"can_search":true,"max_count":5000,"list":)" +
      List(4, true) + R"(,"rows":[
      {"key":"list:news.example","version":1,"name":"News Example","kind":"list","state":"unsubscribed","time_millis":)" +
      Ago(300) + R"(,"can_unblock":true,"change_to":"keep"},
      {"key":"list:deals.example","version":1,"name":"Deals","kind":"list","state":"unsubscribe_failed","failure_id":"timeout","unsubscribe_url":"https://deals.example/stop","can_unblock":true},
      {"key":"address:lee@example.com","version":1,"name":"Lee","kind":"person","state":"kept","change_to":"block"},
      {"key":"address:mo@example.com","version":1,"name":"Mo","kind":"person","state":"unblocked"}])" +
      more);
}

// ---- the indexer ------------------------------------------------------------------------------

// A cloud computer that receives the network's mail, as a member is told of it.
std::string Notice(const std::string& more) {
  return R"({"key":"n1:1","enclave_id":"n1","provider":"cathedral","provider_name":"Cathedral","readers":"cathedral",
    "set_up_at_millis":)" +
         Ago(60 * 4) + "," + more + "}";
}
std::string Setup(const std::string& more) {
  return With(R"("indexer":"none","ask":"set_up","options_read":{"state":"content","stale":"none"},
    "options":[{"id":"computer"},{"id":"cloud"},{"id":"sellers"},{"id":"pair"},{"id":"move"}],
    "store":{"read":{"state":"content","stale":"none"},"sidecar_id":"s1","name":"sam-desktop","free_bytes":412000000000})" +
              more);
}

std::string Standing(const std::string& more) {
  return With(
      R"("indexer":"standing","domains":["lee.ur.xyz","example.com"],"inbox_count":4,"receiving":true,"serving":true,
    "can_change":true,"machine_read":{"state":"content","stale":"none"},"machines":[
      {"enclave_id":"n1","name":"mail-indexer","state":"running","shape":"cpu-1","provider":"Cathedral","label":"US East",
       "tier_id":"enterprise",
       "month_nano_usd":4320000000,"keeper_id":"s1","keeper_name":"sam-desktop","reserved_until_millis":)" +
      Ago(-60 * 24 * 21) + R"(,"reserve_renews":true,"reserve_known":true}],
    "search_read":{"state":"content","stale":"none"},"search":[
      {"sidecar_id":"s1","name":"sam-desktop","state":"online","own":true},
      {"sidecar_id":"s2","name":"sam-laptop","state":"unreachable","own":true},
      {"sidecar_id":"s3","name":"dana-desktop","state":"online","member_id":"u2","member":"Dana Lee","allowed":true}])" +
      more);
}

// ---- mail records
// --------------------------------------------------------------------------------

std::string Records(const std::string& more) {
  return With(
      R"("mail_state":"on","can_check":true,"receiver":{"mode":"store","name":"sam-desktop"},"need_count":1,"domain_list":)" +
      List(3) + R"(,"domains":[
      {"key":"example.com","version":1,"kind":"custom","prompt_id":"fix","fix_count":2,"checked_millis":)" +
      Ago(125) + R"(},
      {"key":"lee.ur.xyz","version":1,"kind":"label","prompt_id":"set","checked_millis":)" +
      Ago(125) + R"(},
      {"key":"lee.ur.network","version":1,"kind":"alias","prompt_id":"another_device","device":"sam-laptop"}])" +
      more);
}

const char* const kRecordRows = R"(
      {"key":"mx","version":1,"purpose_id":"delivery","state_id":"set","owner":"example.com","type":"MX","want":"10 mail.lee.ur.xyz","can_copy":true},
      {"key":"spf","version":1,"purpose_id":"sender_checks","state_id":"missing","owner":"example.com","type":"TXT","want":"v=spf1 include:lee.ur.xyz -all","can_copy":true},
      {"key":"dkim","version":1,"purpose_id":"signing","state_id":"unexpected","owner":"sam._domainkey.example.com","type":"TXT","want":"v=DKIM1; k=ed25519; p=c2FtcGxlLWtleS1vbmU=","have":"v=DKIM1; k=ed25519; p=c2FtcGxlLWtleS10d28=","can_copy":true},
      {"key":"dmarc","version":1,"purpose_id":"policy","state_id":"note","owner":"_dmarc.example.com","type":"TXT","want":"v=DMARC1; p=none","can_copy":true},
      {"key":"tls","version":1,"purpose_id":"tls_reports","state_id":"unreachable","owner":"_smtp._tls.example.com","type":"TXT"})";

// Of a domain whose DNS host doesn't point its mail at URnetwork yet.
const char* const kUnsetRows = R"(
      {"key":"mx","version":1,"purpose_id":"delivery","state_id":"missing","owner":"example.com","type":"MX","want":"10 mx.lee.ur.xyz","can_copy":true},
      {"key":"ns","version":1,"purpose_id":"signing","state_id":"missing","owner":"_domainkey.example.com","type":"NS","want":"ns1.ur.xyz\nns2.ur.xyz","can_copy":true},
      {"key":"sts","version":1,"purpose_id":"secure_delivery","state_id":"missing","owner":"mta-sts.example.com","type":"CNAME","want":"mta-sts.lee.ur.xyz","can_copy":true},
      {"key":"dmarc","version":1,"purpose_id":"policy","state_id":"note","owner":"_dmarc.example.com","type":"TXT","want":"v=DMARC1; p=none","can_copy":true})";

// The person's own domain has a policy, and its records are set at its DNS host. One of the
// network's has neither, and Fix sets its records.
std::string DomainPage(const std::string& page, const std::string& more = {}, bool own = true,
                       const std::string& rows = kRecordRows, int count = 5) {
  return Records(
      std::string(R"(,"page":{"domain":{"key":"example.com","version":1,"kind":")") +
      (own ? "custom" : "scope") + R"(","prompt_id":"fix","fix_count":2,"checked_millis":)" +
      Ago(125) + (own ? R"(},"can_change":true)" : R"(},"can_fix":true)") + R"(,"record_list":)" +
      List(count) + R"(,"records":[)" + rows + R"(],"events":[
      {"purpose_id":"tls_reports","action_id":"fixed","time_millis":)" +
      Ago(400) +
      (own ? R"(},{"purpose_id":"policy","action_id":"managed","stage":"quarantine","time_millis":)" +
                 Ago(60 * 24 * 9)
           : "") +
      "}]" + page + "}" + more);
}

// ---- search ------------------------------------------------------------------------------------

std::string Found(const std::string& more) {
  return With(R"("text":"train","done":true,"scope_list":)" + List(2) + R"(,"scopes":[
      {"key":"a1","version":1,"address":"sam@lee.ur.xyz","name":"sam@lee.ur.xyz"},
      {"key":"a2","version":1,"category":"w3q8.lee.ur.xyz","name":"trains.example"}],
    "categories":[{"key":"w3q8.lee.ur.xyz","version":1,"category":"w3q8.lee.ur.xyz","name":"trains.example"}],
    "list":)" +
              List(3) + R"(,"matches":[
      {"key":"h1","version":1,"message_id":"m2","sender_name":"Dana Lee","sender_initial":"D","sender_color":3,"subject":"Saturday","snippet":"Shall we take the early train?","state":"confirmed","inbox_name":"sam@lee.ur.xyz","time_millis":)" +
              Ago(38) + R"(},
      {"key":"h2","version":1,"message_id":"m3","sender_name":"Trains Example","sender_initial":"T","sender_color":1,"subject":"Your booking is changed","snippet":"The 08:14 now leaves from platform 4.","state":"verified","by":"sam-desktop","inbox_name":"sam@lee.ur.xyz","time_millis":)" +
              Ago(60 * 26) + R"(},
      {"key":"h3","version":1,"message_id":"m9","sender_address":"events@example.com","sender_initial":"E","sender_color":5,"subject":"","snippet":"A day of training","state":"near","correction":"training","inbox_name":"Newsletters","time_millis":)" +
              Ago(60 * 24 * 40) + "}]" + more);
}

using Preview = std::function<ScreenPtr(const ScreenContext& context, const std::string& snapshot)>;

}  // namespace

void AddPreviews(Areas& areas) {
  AddHome(areas, "home", FullHome(), kOutbox, kRecords);
  AddHome(areas, "home-loading", R"({"version":1,"read":{"state":"loading","stale":"none"}})");
  AddHome(areas, "home-failed",
          R"({"version":1,"read":{"state":"failed","stale":"none","can_retry":true}})");
  AddHome(
      areas, "home-first",
      std::string("{\"version\":1,") + kContent +
          R"(,"body":"mail","indexer":"none","indexer_ask":"set_up",
    "offers_send_when_approved":true,"send_when_approved":false,"inbox_count":1,
    "create":{"text":"sam","fill_number":1,"suffix":"@lee.ur.xyz","check":"available","can_create":true},
    "inbox_list":)" +
          List(1) +
          R"(,"inboxes":[{"key":"admin@lee.ur.xyz","version":1,"kind":"admin","address":"admin@lee.ur.xyz","name":"admin@lee.ur.xyz","receives":true,"unread":{"count":0}}]})");
  AddHome(areas, "home-first-taken",
          std::string("{\"version\":1,") + kContent +
              R"(,"body":"mail","indexer":"unknown","indexer_ask":"set_up",
    "create":{"text":"info","fill_number":1,"suffix":"@a-long-network-name-of-a-company.ur.xyz","check":"failed","result":"waiting","can_create":true}})");
  AddHome(areas, "home-elsewhere",
          std::string("{\"version\":1,") + kContent + R"(,"body":"elsewhere",
    "receiver":{"mode":"elsewhere","name":"sam-laptop","can_pair":true,"can_store_indexer":true}})");
  const char* const canTurnOn = R"({"version":1,"need_count":0,"can_turn_on":true})";
  AddHome(areas, "home-off", OffHome(R"(,"logins_need_mail":true)"), {}, canTurnOn);
  AddHome(areas, "home-rules",
          OffHome(R"(,"rules":{"state_id":"turn_on","is_admin":true,"can_turn_on":true,"pausing_count":2,"error_id":"failed"})"),
          {}, canTurnOn);
  AddHome(areas, "home-rules-ask", OffHome(R"(,"rules":{"state_id":"ask_admin"})"));
  const std::string saved = R"(,"add_login_key":"login:","login_count":3,"login_list":)" + List(3) + "," + kLogins;
  AddHome(areas, "home-off-logins", OffHome(saved), {}, canTurnOn);
  AddHome(areas, "home-turned-off", OffHome(R"(,"turned_off":true)" + saved), {}, canTurnOn);
  AddHome(areas, "home-turned-off-ask", OffHome(R"(,"turned_off":true)" + saved));
  // off for the whole network, with the addresses and the saved mail still there
  const std::string kept = std::string("{\"version\":1,") + kContent + R"(,"body":"mail","turned_off":true,"indexer":"standing",
    "inbox_count":1,"inbox_list":)" + List(1) + R"(,"inboxes":[
      {"key":"sam@lee.ur.xyz","version":1,"kind":"main","address":"sam@lee.ur.xyz","name":"sam@lee.ur.xyz","unread":{"count":9}}]})";
  AddHome(areas, "home-turned-off-mail", kept, {}, canTurnOn);
  AddHome(areas, "home-turned-off-mail-ask", kept);
  AddHome(areas, "home-off-no-match",
          OffHome(R"(,"query":"zebra","add_login_key":"login:","login_count":40,"login_list":)" + List(0)));
  AddHome(areas, "home-off-unread", OffHome(R"(,"logins_error_id":"vault_failed")"), {}, canTurnOn);
  std::string own = FullHome();
  own.insert(own.size() - 1, R"(,"login_count":3,"login_list":)" + List(3) + "," + kLogins);
  AddHome(areas, "home-logins", own);
  std::string told = FullHome();
  told.insert(told.size() - 1, R"(,"indexer_notice":)" + Notice(R"("set_up_by":"Dana Lee","receives_from_millis":)" + Ago(-60 * 20)));
  AddHome(areas, "home-indexer-notice", told);
  std::string offline = FullHome();
  offline.replace(
      offline.find(kContent), std::string(kContent).size(),
      R"("read":{"state":"content","stale":"offline","can_retry":true,"updated_at_millis":)" + Ago(190) +
          R"(},"receiver":{"mode":"paired","name":"sam-laptop","online":false})");
  AddHome(areas, "home-offline", offline);
  std::string sheet = FullHome();
  sheet.insert(
      sheet.size() - 1,
      R"(,"offers_send_when_approved":true,"new_inbox":{"form":{"text":"info","fill_number":1,
    "suffix":"@lee.ur.xyz","check":"taken"},"display_name":"Work","in_all_inboxes":true})");
  AddHome(areas, "home-new-inbox", sheet);

  const auto add = [&areas](const std::string& name, const Route& route, Preview preview, const std::string& snapshot) {
    // a message, what is done with it and a search inside it stand over the inbox
    const bool inside = route.screen == place::kMessage || route.screen == place::kReply ||
                        route.screen == place::kBlockSender || route.screen == place::kMailTools ||
                        route.screen == place::kSpam;
    areas.AddPreview(
        "burner." + name,
        {.section = Section::Burner,
         .first = [](const ScreenContext& context) { return PreviewHome(context, FullHome(), kOutbox, kRecords); },
         .detail = [preview, snapshot](const ScreenContext& context) { return preview(context, snapshot); },
         .at = inside ? std::vector<Route>{{place::kAllInboxes, ""}, route} : std::vector<Route>{route}});
  };
  add("find-login", {place::kQuickLogin}, [](const ScreenContext& context, const std::string&) { return MakeQuickLogin(context); }, {});
  add("passkeys-in-windows", {place::kPasskeysInWindows},
      [](const ScreenContext& context, const std::string&) { return MakePasskeysInWindows(context); }, {});
  const Route all{place::kAllInboxes};
  const Route inbox{place::kInbox, "sam@lee.ur.xyz"};
  const auto drawMail = [](const ScreenContext& context, const std::string& snapshot) {
    return PreviewMailList(context, snapshot);
  };
  add("mail", all, drawMail, MailList(R"({"state":"content","stale":"none"})"));
  // what the person's storage takes nothing of now: over the list, and nothing to press
  add("mail-waits", all, drawMail,
      MailList(R"({"state":"content","stale":"none"})",
               R"(,"waiting_more":true,"waiting":[)" +
                   MailRowOf(1, "Shop Example", "Your order is on its way", "", 6,
                             R"(,"inbox_name":"shop@p4k2.lee.ur.xyz")") +
                   "," +
                   MailRowOf(2, "Dana Lee", "The tickets, and the map of the station for Saturday", "", 52,
                             R"(,"attachment_count":2,"inbox_name":"sam@lee.ur.xyz")") +
                   "]"));
  add("mail-loading", all, drawMail, Only(kReading));
  add("mail-empty", inbox, drawMail,
      R"({"version":1,"place":"inbox","address":"sam@lee.ur.xyz","name":"sam@lee.ur.xyz","receives":true,"folder":"inbox","read":)" +
          std::string(kEmpty) + "}");
  add("mail-failed", inbox, drawMail, Only(kFailed));
  add("mail-offline", all, drawMail,
      MailList(
          R"({"state":"content","stale":"offline","can_retry":true,"updated_at_millis":)" +
              Ago(190) + "}",
          R"(,"receiver":{"mode":"paired","name":"sam-laptop","online":false})"));
  add("mail-notice", all, drawMail,
      MailList(R"({"state":"content","stale":"none"})",
               R"(,"notice":{"number":1,"change":"archive","state":"done","can_undo":true})"));
  add("mail-spam-report", all, drawMail,
      MailList(R"({"state":"content","stale":"none"})",
               R"(,"notice":{"number":1,"change":"spam","state":"done","can_undo":true,"asks_report":true,"report_to":"network"})"));
  const auto reported = [&](const char* name, const std::string& notice) {
    add(name, all, drawMail, MailList(R"({"state":"content","stale":"none"})", R"(,"notice":{"number":1,)" + notice + "}"));
  };
  reported("mail-spam-report-provider", R"("change":"report","state":"done","asks_report":true,"report_to":"provider")");
  reported("mail-spam-report-offer",
           R"("change":"spam","state":"done","can_undo":true,"asks_report":true,"report_to":"network","report_notice_seen":true)");
  reported("mail-spam-report-again",
           R"("change":"report","state":"done","asks_report":true,"report_to":"provider","report_notice_seen":true)");
  reported("mail-spam-report-waiting",
           R"("change":"report","state":"done","report_notice_seen":true,"report_state":"waiting","report_approval_id":"a1")");
  reported("mail-spam-report-failed",
           R"("change":"spam","state":"done","can_undo":true,"asks_report":true,"report_to":"network","report_notice_seen":true,"report_state":"failed")");
  reported("mail-spam-report-nobody", R"("change":"report","state":"done","report_state":"nobody")");
  add("mail-spam", inbox, drawMail,
      With(R"("place":"inbox","address":"sam@lee.ur.xyz","name":"sam@lee.ur.xyz","receives":true,"can_manage":true,"folder":"spam","list":)" + List(3) + R"(,"rows":[)" +
           MailRowOf(1, "Prize Office", "You have won", "Send us your details today.", 50,
                     R"(,"spam_reason":"filter","spam_percent":97,"can_not_spam":true)") +
           "," +
           MailRowOf(2, "Bank Example", "Your account", "Sign in here to keep it.", 90,
                     R"(,"spam_reason":"sender_check","can_not_spam":true)") +
           "," +
           MailRowOf(3, "Parcel Desk", "Your parcel waits", "Pay the fee to get it.", 95,
                     R"(,"spam_reason":"model","spam_model_name":"Qwen3 30B","spam_reported":true,"can_not_spam":true)") +
           R"(],"days":[{"day":"today","count":3}])"));
  const std::string news =
      With(R"("place":"inbox","address":"news@lee.ur.xyz","name":"Newsletters","receives":true,"folder":"inbox","can_edit_inbox":true,"list":)" +
           List(1) + R"(,"rows":[)" + MailRowOf(5, "Newsletter 5", "This week, number 5", "Five things to read.", 90) +
           R"(],"days":[{"day":"today","count":1}])");
  const auto edits = [](const std::string& more) {
    return [more](const ScreenContext& context, const std::string& snapshot) {
      return PreviewMailList(
          context, snapshot,
          With(R"("address":"news@lee.ur.xyz","kind":"own","name":"Newsletters","fill_number":1,"in_all_inboxes":true,"can_edit":true,"can_delete":true,"only":true)" +
               more));
    };
  };
  add("inbox-edit", {place::kInbox, "news@lee.ur.xyz"}, edits({}), news);
  add("inbox-edit-failed", {place::kInbox, "news@lee.ur.xyz"},
      edits(R"(,"can_save":true,"act":"save","task":{"state":"refused","error_id":"MAIL_UNAVAILABLE"})"), news);
  add("mail-elsewhere", all, drawMail,
      R"({"version":1,"place":"all","read":{"state":"unavailable","stale":"none"},"receiver":{"mode":"elsewhere","name":"sam-laptop","can_pair":true,"can_store_indexer":true}})");

  const Route message{place::kMessage, "m2"};
  add("message", message, PreviewMessage, Message({}));
  add("message-rule", message, PreviewMessage, R"({"unsubscribed_rule_id":"unopened_lists",)" + Message({}).substr(1));
  add("message-code", message, PreviewMessage,
      Message(
          R"(,"code":"418302","code_text":"418 302","category":"p4k2.lee.ur.xyz","category_name":"shop.example","can_block_sender":true)",
          // a code on a line of its own, and a line that reads from the right
          R"({"block":2,"text":"418 302"},{"block":3,"text":"شكرًا\n418 302\n+1 555 010 0199\nدانا"})"));
  add("message-category-paused", message, PreviewMessage,
      Message(R"(,"category":"w3q8.lee.ur.xyz","category_name":"trains.example","reply_from":"travel@w3q8.lee.ur.xyz","reply_blocked":"category_paused")"));
  add("message-spam", message, PreviewMessage,
      Message(
          R"(,"in_spam":true,"spam_reason":"filter","spam_percent":97,"can_block_sender":true)"));
  const std::string sentLetter = Sent(kSentBlocks, R"(,"web_pictures":"offered")", "parts");
  add("message-sent", message, PreviewMessage, sentLetter);
  add("message-sent-right", message, PreviewMessage, Sent(kSentRightBlocks, {}));
  add("message-sent-pictures", message, PreviewMessage,
      Sent(kSentPictures, R"(,"web_pictures":"failed","web_picture_load":1)", "end", kOddFiles + List(2)));
  add("message-as-text", message, PreviewMessage,
      Message({}).insert(1, R"("can_show_as_text":true,"as_text":true,)"));
  const auto addFile = [&](const char* name, const char* file, const char* copy) {
    add(
        name, message,
        [file, copy](const ScreenContext& context, const std::string& snapshot) {
          return PreviewMessageFile(context, snapshot, file, copy);
        },
        sentLetter);
  };
  addFile(
      "message-file",
      R"({"key":"f1","number":1,"name":"a photo with a long name from the station.jpg","format":"JPEG","byte_count":1000000,"can_save":true,"can_open":true})",
      "");
  addFile(
      "message-file-runs",
      R"({"key":"f2","number":2,"name":"invoice.pdf","format":"EXE","name_format":"PDF","byte_count":2000000,"disagrees":true,"runs":true,"can_save":true})",
      "");
  addFile(
      "message-file-offline",
      R"({"key":"f3","number":3,"name":"notes.txt","format":"","byte_count":1200,"disagrees":true,"can_save":true})",
      R"({"number":3,"error_id":"file_offline","receiver":"sam-laptop"})");
  add(
      "message-link-other", message,
      [](const ScreenContext& context, const std::string& snapshot) {
        return PreviewMessageLink(
            context, snapshot,
            R"({"number":1,"url":"https://click.mailer.example/r/77","host":"click.mailer.example","other_host":"trains.example"})");
      },
      sentLetter);
  add("message-loading", message, PreviewMessage, Only(kReading));
  add("message-failed", message, PreviewMessage, Only(kFailed));

  const Route compose{place::kCompose, "sam@lee.ur.xyz"};
  add("compose", compose, PreviewCompose,
      Form(
          Typed(true) +
          R"(,"bad_count":1,"can_discard":true,"lines":[{"domain":"example.com","kind":"slow","delay_minute_count":20}])"));
  add("compose-empty", compose, PreviewCompose, Form({}));
  add("compose-sending", compose, PreviewCompose, Form(Typed() + R"(,"locked":true,"sending":true)"));
  add("compose-refused", compose, PreviewCompose,
      Form(Typed() + R"(,"refused":true,"error_id":"MAIL_INVALID","can_send":true,"can_discard":true)"));
  add("compose-busy", compose, PreviewCompose,
      Form(Typed() + R"(,"refused":true,"error_id":"MAIL_BUSY","can_send":true,"can_discard":true)"));
  add("compose-sent-before", compose, PreviewCompose,
      Form(Typed() +
           R"(,"refused":true,"error_id":"MAIL_SENT_BEFORE","sent_before_ms":1797000000000,"can_send":true,"can_discard":true)"));
  add("compose-waiting", compose, PreviewCompose,
      Form(
          Typed() +
          R"(,"locked":true,"waiting":true,"offers_send_when_approved":true,"can_send":true,"can_edit":true,"can_discard":true)"));
  add("compose-on-approval", compose, PreviewCompose,
      Form(
          Typed() +
          R"(,"locked":true,"on_approval":true,"offers_send_when_approved":true,"send_when_approved":true,"can_edit":true)"));
  add("compose-gone", {place::kReply, "m2"}, PreviewCompose,
      With(R"("kind":"reply","state":"gone")"));
  add("compose-sent", compose, PreviewCompose,
      With(
          R"("kind":"new","state":"sent","sent":{"state":"sent","from":"sam@lee.ur.xyz","subject":"Saturday",
    "recipients":["dana@example.com","mo@mail.example"],"read":{"state":"content","stale":"none"},"domains":[
      {"domain":"example.com","recipients":["dana@example.com"],"outcome":"sent"},
      {"domain":"mail.example","recipients":["mo@mail.example"],"outcome":"deferred","retry_at_millis":)" +
          Ago(-30) + "}]}"));

  const auto sent = [](const std::string& state, const std::string& outcome, const std::string& more,
                       const std::string& ofDomain = {}) {
    return With(R"("kind":"new","state":"sent","sent":{"state":")" + state +
                R"(","from":"sam@lee.ur.xyz","subject":"Saturday","recipients":["dana@example.com"],
    "read":{"state":"content","stale":"none"},"domains":[
      {"domain":"example.com","recipients":["dana@example.com"],"outcome":")" +
                outcome + "\"" + ofDomain + "}]" + more + "}");
  };
  // a mail server that can't be authenticated: the question, its wait for the approval, and
  // the message again once the domain is allowed
  const auto addAllowing = [&](const char* name, const std::string& shown, const char* asked) {
    add(
        name, compose,
        [shown, asked](const ScreenContext& context, const std::string& snapshot) {
          return PreviewAllowing(context, snapshot,
                                 With(R"("domains":[)" + (*asked ? std::string{} : shown) + R"(],"shown":)" + shown),
                                 asked);
        },
        sent("sent", "tls_refused", R"(,"can_remove":true)", R"(,"can_allow":true)"));
  };
  addAllowing("compose-allow", R"({"domain":"example.com","can_allow":true})", "example.com");
  addAllowing("compose-allow-waiting",
              R"({"domain":"example.com","can_allow":true,"act":"allow","task":{"state":"waiting","approval_id":"a1"}})",
              "example.com");
  addAllowing("compose-allow-full",
              R"({"domain":"example.com","can_allow":true,"act":"allow","task":{"state":"refused","error_id":"allowed_full"}})",
              "example.com");
  addAllowing("compose-allowed", R"({"domain":"example.com","allowed":true,"can_end":true,"end_millis":1767744000000})",
              "");
  add("compose-waits", compose, PreviewCompose,
      sent("on_way", "queued_needs_computer", R"(,"can_cancel":true,"cancel_error_id":"MAIL_NOT_WAITING")"));
  add("compose-unconfirmed", compose, PreviewCompose,
      sent("unconfirmed", "unconfirmed", R"(,"can_send_again":true,"can_remove":true)"));
  add("compose-cancelled", compose, PreviewCompose, sent("cancelled", "cancelled", R"(,"can_remove":true)"));
  add("compose-again", compose, PreviewCompose,
      Form(Typed() + R"(,"can_send":true,"again":true,"needs_computer":true)"));

  const std::string takesFiles = R"(,"kept":true,"can_discard":true,"can_attach":true,"files_max_byte_count":35000000,"file_max_count":50)";
  add("compose-files", compose, PreviewCompose,
      Form(Typed() + takesFiles + R"(,"files_byte_count":240000,"files":[
      {"id":"a1","name":"tickets.pdf","kind":"document","format":"PDF","byte_count":240000},
      {"id":"a2","name":"a photo with a long name from the station.jpg","reading":true},
      {"id":"a3","name":"the way to the platform.png","missing":true}])"));
  add("compose-files-large", compose, PreviewCompose,
      Form(
          Typed() + takesFiles +
          R"(,"can_send":true,"attach_error_id":"files_too_large","attach_error_name":"the whole film.mp4","files":[
      {"id":"a1","name":"tickets.pdf","kind":"document","format":"PDF","byte_count":240000}])"));
  add("compose-files-not-copied", {place::kForward, "m2"}, PreviewCompose,
      Form(Typed() + takesFiles + R"(,"can_copy_files_again":true,"files_byte_count":240000,"files":[
      {"id":"a1","name":"tickets.pdf","kind":"document","format":"PDF","byte_count":240000},
      {"id":"a3","name":"the way to the platform.png","missing":true}])"));
  add("compose-from-link", {place::kFromLink, JoinParts({"m2", "2"})}, PreviewCompose,
      Form(Typed() + takesFiles + R"(,"from_link":true,"can_send":true)"));
  add("compose-as-category", {place::kReply, "m2"}, PreviewCompose,
      Form(Typed() + takesFiles + R"(,"from":"shop@p4k2.lee.ur.xyz","froms":["shop@p4k2.lee.ur.xyz"],"from_category":true,"can_send":true)"));
  add("compose-category-paused", {place::kReply, "m2"}, PreviewCompose, With(R"("kind":"reply","state":"category_paused")"));
  add("compose-category-ended", {place::kReply, "m2"}, PreviewCompose, With(R"("kind":"reply","state":"category_ended")"));

  const Route outbox{place::kOutbox};
  add("outbox", outbox, PreviewOutbox,
      R"({"version":1,"count":6,"state":"waiting","list":)" + List(6) + R"(,"rows":[
      {"key":"o1","version":1,"state":"waiting","kind":"new","recipients":["dana@example.com"],"recipient_count":1,"subject":"Saturday","can_remove":true},
      {"key":"o2","version":1,"state":"maybe_sent","kind":"reply","recipients":["mo@mail.example","lee@example.com"],"recipient_count":4,"subject":"Re: The keys","can_remove":true},
      {"key":"o3","version":1,"state":"problem","kind":"new","recipients":["events@example.com"],"recipient_count":1,"subject":"","can_remove":true},
      {"key":"o4","version":1,"state":"draft","kind":"new","subject":"Prices","can_remove":true},
      {"key":"o5","version":1,"state":"unconfirmed","kind":"new","recipients":["dana@example.com"],"recipient_count":1,"subject":"The invoice","can_remove":true},
      {"key":"o6","version":1,"state":"cancelled","kind":"new","recipients":["mo@mail.example"],"recipient_count":1,"subject":"Lunch","can_remove":true}]})");
  add("outbox-empty", outbox, PreviewOutbox, R"({"version":1,"count":0})");

  const Route category{place::kCategory, "p4k2.lee.ur.xyz"};
  const auto drawCategory = [](const ScreenContext& context, const std::string& snapshot) {
    return PreviewCategory(context, snapshot, {});
  };
  add("category", category, drawCategory, Category({}));
  add(
      "category-shown", category,
      [](const ScreenContext& context, const std::string& snapshot) {
        return PreviewCategory(context, snapshot, "correct horse battery");
      },
      Category(
          R"(,"reveal":{"number":1,"entry_id":"e1","secret":"password","read":{"state":"content","stale":"none"}})"));
  add("category-unavailable", category, drawCategory,
      Category(
          R"(,"reveal":{"number":1,"entry_id":"e1","secret":"password","read":{"state":"unavailable","stale":"none"}})"));
  add("category-locked", category, drawCategory,
      With(
          R"("label":"p4k2.lee.ur.xyz","name":"p4k2.lee.ur.xyz","state":"paused","can_manage":true,"vault_error_id":"vault_locked",
    "addresses":[{"address":"shop@p4k2.lee.ur.xyz","current":true}],"mail_read":{"state":"empty","stale":"none"})"));
  add("category-login", category, drawCategory,
      Category(
          R"(,"form":{"entry_id":"e1","address":"shop@p4k2.lee.ur.xyz","name":"Shop","username":"sam","has_password":true,"can_save":true})"));
  add("category-rotate", category, drawCategory,
      Category(
          R"(,"address_rotation":{"can_rotate":true,"previous_address":"shop@p4k2.lee.ur.xyz"})"));
  add(
      "category-password", category,
      [](const ScreenContext& context, const std::string& snapshot) {
        return PreviewCategory(context, snapshot, "Vq7-mTz2_kR9xLw4!pHs8Ncd");
      },
      Category(
          R"(,"password_rotation":{"entry_id":"e1","name":"Shop","drawn":{"state":"content","stale":"none"},"has_password":true,"draw_number":0,"can_draw":true,"can_rotate":true,"length":24,"capital":true,"digits":true,"symbols":true})"));
  const auto end = [](const std::string& more) {
    return Category(R"(,"end":{"entry_id":"e1","version":1,"read":{"state":"content","stale":"none"},"site":"Shop",
      "site_url":"https://shop.example/account","address":"shop@p4k2.lee.ur.xyz","list_count":1,)" +
                    more + "}");
  };
  add("category-end", category, drawCategory,
      end(R"("can_end":true,"unsubscribe":"waiting","burn":"waiting","delete":"waiting")"));
  add("category-end-working", category, drawCategory,
      end(R"("unsubscribe":"failed","unsubscribe_reason_id":"no_answer","burn":"working","delete":"waiting","task":{"state":"running"})"));
  add("category-end-done", category, drawCategory,
      end(R"("unsubscribe":"done","burn":"done","delete":"done","task":{"state":"done"})"));
  add("category-end-kept", category, drawCategory,
      end(R"("can_end":true,"kept_for":["Library","Forum"],"unsubscribe":"skipped","burn":"skipped","delete":"waiting")"));
  add("category-trash", category, drawCategory,
      Category(R"(,"trash":[{"key":"t1","version":1,"name":"Forum","address":"forum@p4k2.lee.ur.xyz","can_put_back":true,"ends_millis":)" +
               Ago(-60 * 24 * 12) + "}]"));
  const char* const alone = R"("label":"login:e7","name":"Library","state":"logins","can_edit_logins":true,
    "login_count":1,"login_list":)";
  const char* const library = R"(,"logins":[
      {"key":"e7","version":1,"name":"Library","username":"sam.lee","has_password":true,"has_notes":true,"can_rotate":true}])";
  add("login", {place::kCategory, "login:e7"}, drawCategory, With(alone + List(1) + library));
  add("login-gone", {place::kCategory, "login:e7"}, drawCategory,
      R"({"version":1,"read":{"state":"empty","stale":"none"},"state":"logins"})");
  add("logins-add", {place::kCategory, "login:"}, drawCategory,
      With(R"("label":"login:","state":"logins","can_add_login":true,"can_edit_logins":true,"login_count":3,"login_list":)" +
           List(3) + "," + kLogins + R"(,"form":{"can_save":false})"));
  add("category-loading", category, drawCategory, Only(kReading));
  add("category-failed", category, drawCategory, Only(kFailed));

  const Route newCategory{place::kNewCategory};
  add("new-category", newCategory, PreviewNewCategory,
      With(R"("can_create":true,"choice_list":)" + List(2) + R"(,"choices":[
      {"key":"p4k2.lee.ur.xyz","version":1,"name":"shop.example","address":"shop@p4k2.lee.ur.xyz"},
      {"key":"t9m1.lee.ur.xyz","version":1,"name":"bank.example","address":"bank@t9m1.lee.ur.xyz"}])"));
  add("new-category-made", newCategory, PreviewNewCategory,
      With(R"("created":{"label":"k2n8.lee.ur.xyz","address":"forum@k2n8.lee.ur.xyz"})"));
  add("new-category-partial", newCategory, PreviewNewCategory,
      With(
          R"("can_create":true,"created":{"label":"k2n8.lee.ur.xyz","address":"forum@k2n8.lee.ur.xyz","login_missing":true},"task":{"state":"refused","error_id":"not_consented"})"));

  const Route group{place::kGroup, "family@lee.ur.xyz"};
  add("group", group, PreviewGroup, GroupPage({}));
  add("group-add", group, PreviewGroup,
      GroupPage("," + std::string(kPeople) + "," + PeopleRows() + R"(,"can_add":true)"));
  add("group-deleted", group, PreviewGroup, With(R"("name":"Family","deleted":true)"));
  add("group-refused", group, PreviewGroup, Only(kRefused));
  const Route newGroup{place::kNewGroup};
  add("new-group", newGroup, PreviewNewGroup, NewGroup({}));
  add("new-group-made", newGroup, PreviewNewGroup,
      NewGroup(R"(,"created":{"address":"family@lee.ur.xyz","failed_count":1})"));

  const Route tools{place::kMailTools, "sam@lee.ur.xyz"};
  add("tools", tools, PreviewMailTools,
      Tools(R"("cleanup_read":{"state":"content","stale":"none"},"cleanup_count":12,"can_rule":true,"rules_on_count":1,"can_forward":true,"forwarding_id":"on","events_mode_id":"ask",)" +
            std::string(kCalendars)));
  const auto toolsWithSpam = [](const ScreenContext& context, const std::string& snapshot) {
    return PreviewMailToolsWithSpam(context, snapshot, With(R"("choices":[],"chosen_id":"m2","chosen_name":"Qwen3 30B")"));
  };
  add("tools-spam", tools, toolsWithSpam,
      Tools(R"("cleanup_read":{"state":"content","stale":"none"},"cleanup_count":12,"can_rule":true)"));
  add("tools-counting", tools, PreviewMailTools,
      Tools(
          R"("cleanup_read":{"state":"loading","stale":"none"},"calendar_read":{"state":"failed","stale":"none","can_retry":true})"));
  add("tools-checking", tools, PreviewMailTools, With(R"("target":"checking")"));
  add("tools-inboxes", {place::kMailTools}, PreviewMailTools,
      With(R"("list":)" + List(3) + R"(,"inboxes":[
      {"key":"i1","version":1,"address":"sam@lee.ur.xyz"},
      {"key":"i2","version":1,"name":"Newsletters","address":"news@lee.ur.xyz"},
      {"key":"i3","version":1,"name":"Family","address":"family@lee.ur.xyz","group_repo_id":"r1"}])"));

  const Route browsers{place::kBrowsers};
  constexpr const char* kStores =
      R"("stores":[{"name":"Chrome","url":"https://example.com/a"},{"name":"Firefox","url":"https://example.com/b"}])";
  add("browsers", browsers, PreviewBrowsers,
      With(std::string(R"("browsers":[{"id":"1","name":"Firefox","paired_millis":1766000000000,"can_act":true,"used_millis":1766700000000},
      {"id":"2","name":"Edge","paired_millis":1766000000000,"can_act":true}],)") + kStores));
  add("browsers-none", browsers, PreviewBrowsers,
      With(std::string(R"("read":{"state":"empty","stale":"none"},)") + kStores));
  const Route passkey{place::kPasskeyUse, "l1"};
  add("passkey-use", passkey, PreviewPasskeyUse,
      With(R"("site":"shop.example","username":"sam@lee.ur.xyz","url":"https://shop.example","ready":false,"can_connect":true)"));

  const Route forwarding{place::kForwarding};
  const auto addForwarding = [&](const char* name, const std::string& more) {
    add(name, forwarding, PreviewForwarding,
        With(R"("limit_count":200,"list":)" + List(3) + R"(,"sources":[
      {"key":"s1","version":1,"kind":"address","address":"sam@lee.ur.xyz","on":true},
      {"key":"s2","version":1,"kind":"address","name":"Newsletters","address":"news@lee.ur.xyz"},
      {"key":"s3","version":1,"kind":"category","name":"trains.example","address":"travel@w3q8.lee.ur.xyz"}],)" + more));
  };
  addForwarding("forwarding", R"("state_id":"off","address":"sam@example.com","can_send_code":true)");
  addForwarding("forwarding-address-wrong", R"("state_id":"off","address":"sam@example","address_invalid":true)");
  addForwarding("forwarding-waiting",
                R"("state_id":"off","address":"sam@example.com","can_send_code":true,"task_kind":"send_code","task":{"state":"waiting","approval_id":"a1"})");
  addForwarding("forwarding-code",
                R"("state_id":"off","address":"sam@example.com","code_to":"sam@example.com","code_expires_millis":1766000000000,"tries_left":3,"can_confirm":true,"can_send_code":true,"task_kind":"confirm","task":{"state":"refused","error_id":"MAIL_FORWARD_CODE"})");
  addForwarding("forwarding-on",
                R"("state_id":"on","to":"sam@example.com","address":"sam@example.com","today_count":200,"left_count":12,"can_save":true,"can_turn_off":true)");
  addForwarding("forwarding-paused",
                R"("state_id":"paused","to":"sam@example.com","address":"sam@example.com","paused_reason_id":"refused","can_send_code":true,"can_turn_off":true)");
  addForwarding("forwarding-stopped",
                R"("state_id":"paused","to":"sam@example.com","address":"sam@example.com","paused_reason_id":"stopped","can_send_code":true,"can_turn_off":true)");

  const Route cleanup{place::kCleanup};
  add("cleanup", cleanup, PreviewCleanup,
      With(R"("page":"card","index":0,"resumed":true,"can_back":true,)" + SenderCards()));
  add("cleanup-summary", cleanup, PreviewCleanup,
      With(
          R"("page":"summary","blocked_count":2,"kept_count":1,"later_count":0,"unsubscribing_count":1,"review":"v1","can_finish":true,"can_back":true,)" +
          SenderCards()));
  add("cleanup-done", cleanup, PreviewCleanup,
      With(R"("page":"done","blocked_count":2,"left_count":9)"));
  add("cleanup-empty", cleanup, PreviewCleanup, Only(kEmpty));
  add("block-sender", {place::kBlockSender, "m2"}, PreviewCleanup,
      With(R"("page":"sender","index":1,)" + SenderCards()));
  const Route blocked{place::kBlocked};
  add("blocked", blocked, PreviewBlocked, Blocked({}));
  add("blocked-full", blocked, PreviewBlocked,
      Blocked(
          R"(,"full":true,"oldest":[{"key":"list:old.example","version":1,"name":"Old News","kind":"list","state":"blocked","can_unblock":true}])"));

  add("blocked-rule", {place::kBlocked, urnet::SidecarMailBlockedFilterRule}, PreviewBlocked,
      With(
          R"("can_change":true,"blocked_count":2,"kept_count":1,"rule_count":2,"filter":"rule","can_search":true,"max_count":5000,"list":)" +
          List(2) + R"(,"rows":[
      {"key":"list:digest.example","version":1,"name":"Daily Digest","kind":"list","state":"unsubscribed","rule_id":"unopened_lists","can_subscribe":true,"subscribe_url":"https://digest.example/join","can_keep":true,"time_millis":)" +
          Ago(500) + R"(},
      {"key":"list:shop.example","version":1,"name":"Shop","kind":"list","state":"kept","rule_id":"unopened_lists","kept":true}])"));

  const Route rules{place::kRules};
  const auto rule = [](const std::string& more) {
    return R"("rules":[{"key":"r1","version":1,"id":"unopened_lists","message_min_count":4,"window_days":60,"day_max_count":10)" +
           more + "}]";
  };
  add("rules", rules, PreviewRules,
      With(rule(R"(,"on":true,"can_turn_off":true,"done_count":14,"today_count":3,"last_run_millis":)" + Ago(180))));
  add("rules-off", rules, PreviewRules, With(rule(R"(,"can_turn_on":true,"done_count":14)")));
  add("rules-no-model", rules, PreviewRules, With(rule(R"(,"not_here_id":"model_not_ready","can_get_model":true)")));
  const auto preview = [&rule](const std::string& more) {
    return With(rule(R"(,"can_turn_on":true)") +
                R"(,"preview":{"rule_id":"unopened_lists","version":1,"read":{"state":"content","stale":"none"},"list":)" +
                List(3) + R"(,"rows":[
      {"key":"l1","version":1,"name":"Daily Digest","address":"digest@example.com","message_count":41,"leave":true,"last_millis":)" +
                Ago(60 * 24 * 4) + R"(},
      {"key":"l2","version":1,"name":"Deals","address":"deals@example.org","message_count":12,"leave":true,"last_millis":)" +
                Ago(60 * 24 * 9) + R"(},
      {"key":"l3","version":1,"address":"club@example.net","message_count":5,"leave":false,"last_millis":)" +
                Ago(60 * 24 * 20) + "}]" + more + "}");
  };
  add("rules-preview", rules, PreviewRules, preview(R"(,"leave_count":2,"today_count":2,"can_turn_on":true)"));
  add("rules-checking", rules, PreviewRules, preview(R"(,"leave_count":2,"checked_count":3,"to_check_count":14)"));

  const Route spam{place::kSpam};
  const auto choices = [](const std::string& more) {
    return With(std::string(R"("choices":[
      {"key":"filter","id":"","kind_id":"filter","selected":true,"can_choose":true},
      {"key":"device","id":"device","kind_id":"device","model_name":"Gemma 3 4B","can_choose":false,"not_here_id":"model_not_ready","can_get_model":true},
      {"key":"m1","id":"m1","kind_id":"sealed","model_name":"Qwen3 30B","tier_id":"enterprise","can_choose":true},
      {"key":"m2","id":"m2","kind_id":"provider","model_name":"A model with a long name of its own 480B","provider_name":"Example AI","tier_id":"not_private","can_choose":true},
      {"key":"m3","id":"m3","kind_id":"key","model_name":"Small","provider_name":"Example AI","tier_id":"not_private","can_choose":true}],"has_reports":true,"can_set_reports":true,"provider_reports":true)") +
                more);
  };
  const auto asks = [](const char* id) {
    return [id](const ScreenContext& context, const std::string& snapshot) { return PreviewSpam(context, snapshot, id); };
  };
  add("spam", spam, asks(""), choices(R"(,"reports":true)"));
  add("spam-wait", spam, asks(""), choices(R"(,"reports":true,"reports_wait":true)"));
  add("spam-ask", spam, asks("m2"), choices(R"(,"reports":true)"));
  add("spam-disclosure", spam, asks(""),
      choices(R"(,"refused_model_id":"m2","refused_id":"disclosure","disclosure_id":"d1")"));
  add("spam-refused", spam, asks(""), choices(R"(,"refused_model_id":"m3","refused_id":"no_balance")"));
  add("spam-failed", spam, asks(""), choices(R"(,"error_id":"offline")"));

  const Route indexer{place::kIndexer};
  add("indexer-setup", indexer, PreviewIndexer, Setup({}));
  add("indexer-ask", indexer, PreviewIndexer,
      With(
          R"("indexer":"none","ask":"ask_admin","receiver":"sam-laptop","options_read":{"state":"content","stale":"none"})"));
  // a network that keeps its own storage: an Owner, and somebody else
  add("indexer-own-storage", indexer, PreviewIndexer,
      With(
          R"("indexer":"none","ask":"set_up","computer_ask":"set_up","options_read":{"state":"content","stale":"none"},"options":[{"id":"pair"}])"));
  add("indexer-own-storage-ask", indexer, PreviewIndexer,
      With(
          R"("indexer":"none","ask":"ask_admin","computer_ask":"ask_owner","options_read":{"state":"empty","stale":"none"})"));
  add("indexer", indexer, PreviewIndexer, Standing({}));
  add("indexer-notice", indexer, PreviewIndexer,
      Standing(R"(,"saved_mail":"not_shared","can_share_mail":true,"notice":)" +
               Notice(R"("set_up_by_me":true,"receiving":true,"restarted":true,"started_by_device":"sam-laptop","answered_at_millis":)" +
                      Ago(3))));
  // a member with no machine to see
  add("indexer-notice-member", indexer, PreviewIndexer,
      With(R"("indexer":"standing","domains":["example.com"],"search_read":{"state":"content","stale":"none"},
    "saved_mail":"shared","can_share_mail":true,"notice":)" +
           Notice(R"("set_up_by":"Dana Lee","receiving":true)")));
  add("indexer-full", indexer, PreviewIndexer,
      Standing(
          R"(,"storage_full":true,"receiver_problem":true,"mailbox_task":{"state":"refused","error_id":"indexer_pending"})"));
  add("indexer-review", indexer, PreviewIndexer,
      Standing(
          R"(,"review":{"number":4,"kind":"mailbox","on":true,"enclave_id":"n1","name":"mail-indexer","provider":"Cathedral","readers":"cathedral","label":"US East","shape":"cpu-1","commitment_known":true,"commitment_nano_usd":4320000000,"can_confirm":true})"));
  // the notice went missing: the review names the readers itself
  add("indexer-review-readers", indexer, PreviewIndexer,
      Standing(
          R"(,"review":{"number":5,"kind":"mailbox","on":true,"enclave_id":"n1","name":"mail-indexer","provider":"Cathedral","readers":"cathedral","shape":"cpu-1","can_confirm":true})"));
  add("indexer-review-keeper", indexer, PreviewIndexer,
      Standing(
          R"(,"review":{"number":6,"kind":"keeper","on":true,"enclave_id":"n1","name":"mail-indexer","provider":"Cathedral","shape":"cpu-1","keeper_id":"s1","terms":"In English.","can_confirm":true})"));
  add("indexer-mail-off", indexer, PreviewIndexer, With(R"("indexer":"unknown","mail_off":true,"mail_off_ask":"set_up")"));
  add("indexer-mail-turned-off", indexer, PreviewIndexer,
      With(R"("indexer":"unknown","mail_off":true,"mail_off_ask":"ask_admin","mail_turned_off":true)"));
  add("indexer-unknown", indexer, PreviewIndexer, With(R"("indexer":"unknown")"));

  const Route records{place::kRecords};
  const Route domain{place::kRecords, "example.com"};
  add("records", records, PreviewRecords, Records({}));
  add("records-off", records, PreviewRecords, With(R"("mail_state":"off","can_turn_on":true)"));
  add("records-turn-off", records, PreviewRecords,
      Records(R"(,"can_turn_off":true,"own_domains":["example.com"],"here_state":"on","can_turn_off_here":true)"));
  add("records-turned-off", records, PreviewRecords,
      With(R"("mail_state":"off","turned_off":true,"can_turn_on":true,"own_domains":["example.com"])"));
  add("records-turned-off-ask", records, PreviewRecords, With(R"("mail_state":"off","turned_off":true)"));
  add("records-turn-off-sign-in", records, PreviewRecords,
      Records(R"(,"can_turn_off":true,"here_state":"on","act":"turn_off","task":{"state":"refused","error_id":"sign_in_again"})"));
  add("records-starts-at", records, PreviewRecords,
      Records(R"(,"here_state":"on","can_turn_off_here":true,"others":"none","starts_at_millis":)" + Ago(-90)));
  add("records-here", records, PreviewRecords,
      Records(R"(,"here_state":"on","can_turn_off_here":true,"others":"none")"));
  add("records-off-here", records, PreviewRecords,
      Records(R"(,"here_state":"off","can_turn_on_here":true,"others":"none")"));
  // the device that has the mail is gone for good, or can only not be reached
  add("records-receive-here", records, PreviewRecords,
      Records(R"(,"here_state":"off","can_receive_here":true,"others":"")"));
  add("records-receive-here-refused", records, PreviewRecords,
      Records(
          R"(,"here_state":"off","can_receive_here":true,"others":"some","act":"receive_here","task":{"state":"refused","error_id":"receive_here"})"));
  const auto addAllowed = [&](const char* name, const std::string& allowed) {
    add(
        name, records,
        [allowed](const ScreenContext& context, const std::string& snapshot) {
          return PreviewAllowedDomains(context, snapshot, allowed);
        },
        Records({}));
  };
  addAllowed("records-allowed",
             With(R"("domains":[{"domain":"example.com","allowed":true,"can_end":true,"end_millis":1767744000000},
    {"domain":"a-very-long-name-for-a-domain.mail.example","allowed":true,"act":"end","task":{"state":"running"}},
    {"domain":"mail.example","allowed":true,"can_end":true}])"));
  addAllowed("records-allowed-failed", Only(kFailed));
  add("records-begun", records, PreviewRecords,
      With(R"("mail_state":"off","unfinished":{"id":"d2","device":"sam-desktop","can_start_again":true})"));
  add("records-begun-elsewhere", records, PreviewRecords,
      With(R"("mail_state":"off","unfinished":{"id":"d2","device":"","can_start_again":false})"));
  add("domain", domain, PreviewRecords,
      DomainPage(
          R"(,"policy":{"managed":true,"stage":"quarantine","hold_id":"unsigned","hold_count":14,"hold_network":"192.0.2.0/24","since_millis":)" +
          Ago(60 * 24 * 9) + R"(},"can_stop_managing":true)"));
  add("domain-setup", domain, PreviewRecords,
      DomainPage(R"(,"needs_set_up":true,"can_add_delivery":true,"host":{"state":"strict"},
    "policy":{"managed":false,"stage":"none"})",
                 {}, true, kUnsetRows, 4));
  add("domain-host", domain, PreviewRecords,
      DomainPage(
          R"(,"host":{"state":"review","review_id":"h1","host":"mta-sts.example.com","owner":"_acme-challenge.mta-sts.example.com","disclosure_id":"weak_host"},
    "policy":{"managed":false,"stage":"none"})"));
  add("domain-step", domain, PreviewRecords,
      DomainPage(
          R"(,"host":{"state":"approved","host":"mta-sts.example.com"},"policy":{"managed":false,"stage":"none"},
    "step":{"id":"p1","owner":"_dmarc.example.com.","current":"none","next":"quarantine"})"));
  add("domain-step-loading", domain, PreviewRecords,
      DomainPage(
          R"(,"host":{"state":"approved","host":"mta-sts.example.com"},"policy":{"managed":false,"stage":"none"},
    "step":{"loading":true})"));
  // approved, and nothing pressed here that copied it
  add("domain-step-record", domain, PreviewRecords,
      DomainPage(
          R"(,"host":{"state":"approved","host":"mta-sts.example.com"},"policy":{"managed":false,"stage":"none"},
    "step":{"id":"p1","owner":"_dmarc.example.com.","current":"none","next":"quarantine",
      "record":"v=DMARC1; p=quarantine; adkim=s; rua=mailto:reports@example.com"})"));
  add("domain-fix", domain, PreviewRecords, DomainPage({}, {}, false));
  add("records-fix-key", domain, PreviewRecords,
      DomainPage(
          {},
          R"(,"fix":{"read":{"state":"content","stale":"none"},"id":"x1","step":"key","key_number":1,"key_count":2,"can_replace":true,
    "key":{"key":"dkim","version":1,"purpose_id":"signing","state_id":"unexpected","owner":"sam._domainkey.example.com","type":"TXT","want":"v=DKIM1; k=ed25519; p=c2FtcGxlLWtleS1vbmU="}})",
          false));
  add("records-fix", domain, PreviewRecords,
      DomainPage(
          {},
          R"(,"fix":{"read":{"state":"content","stale":"none"},"id":"x1","step":"changes","can_apply":true,"changes":[
      {"key":"spf","version":1,"purpose_id":"sender_checks","state_id":"missing","owner":"example.com","type":"TXT","want":"v=spf1 include:lee.ur.xyz -all","have":"v=spf1 -all"}]})",
          false));
  add("records-copy", domain, PreviewRecords,
      DomainPage(
          R"(,"needs_set_up":true,"can_add_delivery":true,"host":{"state":"strict"},
    "policy":{"managed":false,"stage":"none"})",
          R"(,"copy":{"act":"set_up","provider":"DNS Example","apply_url":"https://dns.example/apply","apply_host":"dns.example","rows":[
      {"key":"ns","version":1,"purpose_id":"signing","state_id":"missing","owner":"mail.example.com","type":"NS","want":"ns1.ur.xyz\nns2.ur.xyz","can_copy":true}]})",
          true, kUnsetRows, 4));

  const Route search{place::kSearch};
  add("search", search, PreviewSearch,
      Found(R"(,"remote":"answered","remote_by":"sam-desktop","can_search_older":true)"));
  add("search-place", search, PreviewSearch,
      Found(
          R"(,"grouped":true,"category":"w3q8.lee.ur.xyz","scope_name":"trains.example","time":"month","limited":true,"indexer_offline":true,"indexer_offline_name":"sam-desktop")"));
  add("search-none", search, PreviewSearch,
      With(R"("text":"zebra","done":true,"can_search_older":true)"));
  add("search-start", search, PreviewSearch, With(R"("text":"")"));
  add("search-ask", search, PreviewSearch,
      With(
          R"("text":"train","older":true,"notice":{"number":2,"device":"dana-desktop","member":"Dana Lee","inbox":"family@lee.ur.xyz","can_allow":true},
    "download":{"number":3,"byte_count":48000000})"));
  add("search-off", search, PreviewSearch,
      Only(R"({"state":"unavailable","stale":"none","can_retry":true})"));
}

}  // namespace urnw::sidecar::burner
