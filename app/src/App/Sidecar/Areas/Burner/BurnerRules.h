// What Burner's screens work out for themselves, and it is only how to draw: the
// parts of a route's argument, the day a row of mail stands under, what lies past
// the last row held, and which words go with an id of the sdk's. What is shown,
// allowed or refused is its controller's to say. The words and their cases are the
// Linux app's (sidecar/burner/BurnerRules.hpp) and Android's.
//
// Pure and header-only: tools/sidecar-burner-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Sidecar/Core/LeftToRight.h"

namespace urnw::sidecar::burner {

// ---- a message's text ------------------------------------------------------------

// A piece of a block of text, and the part of the content that it is from.
struct TextPiece {
  std::wstring text;
  size_t part = 0;
};
struct TextRun {
  std::vector<TextPiece> pieces;
  // lines of digits alone, as a code or a phone number
  bool fromLeft = false;
};
// So many texts one block makes at the most, whatever its sender wrote.
inline constexpr size_t kTextRunMaxCount = 100;

// A block, as the texts it is drawn with. Windows gives one text one direction, so in a
// block that reads from the right the line "418 302" would read "302 418": its lines
// without letters stand apart there. Marks would do it too, but a copy would carry them.
inline std::vector<TextRun> RunsOfBlock(const std::vector<std::wstring>& parts, bool fromRight) {
  std::vector<std::vector<TextPiece>> lines(1);
  for (size_t i = 0; i < parts.size(); ++i) {
    for (size_t from = 0;;) {
      const size_t to = parts[i].find(L'\n', from);
      if (std::wstring piece = parts[i].substr(from, to == std::wstring::npos ? to : to - from); !piece.empty()) {
        lines.back().push_back({std::move(piece), i});
      }
      if (to == std::wstring::npos) break;
      lines.emplace_back();
      from = to + 1;
    }
  }
  std::vector<TextRun> runs;
  if (!fromRight) {
    runs.emplace_back();
    for (size_t i = 0; i < parts.size(); ++i) runs.back().pieces.push_back({parts[i], i});
    return runs;
  }
  for (std::vector<TextPiece>& line : lines) {
    std::wstring text;
    for (const TextPiece& piece : line) text += piece.text;
    // a line with nothing in it goes with the one over it
    const bool fromLeft = text.empty() ? !runs.empty() && runs.back().fromLeft
                                       : !HasLetter(text) && text.find_first_of(L"0123456789") != std::wstring::npos;
    if (runs.empty() || (runs.back().fromLeft != fromLeft && runs.size() < kTextRunMaxCount)) {
      // the last one holds all the rest, letters too
      runs.push_back({{}, fromLeft && runs.size() + 1 < kTextRunMaxCount});
    } else if (runs.back().pieces.empty()) {
      runs.back().pieces.push_back({L"\n", 0});
    } else {
      runs.back().pieces.back().text += L'\n';
    }
    for (TextPiece& piece : line) runs.back().pieces.push_back(std::move(piece));
  }
  return runs;
}
// The same of a block that reads as its first letter does.
inline std::vector<TextRun> RunsOfBlock(const std::vector<std::wstring>& parts) {
  std::wstring whole;
  for (const std::wstring& part : parts) whole += part;
  return RunsOfBlock(parts, BeginsFromRight(whole));
}

// ---- a message as it was sent (the sdk's sidecar_mail_sent.go) -----------------

inline constexpr int kBlockGap = 12;
// an item keeps to the one above it
inline constexpr int kItemGap = 6;
inline constexpr int kListStep = 24;
inline constexpr int64_t kListStepMaxCount = 4;

// How one block stands under the one before it, whose own values are 0 for the first.
struct BlockPlace {
  int gap = 0;
  // so many of its quote lines go on from the block above without a break
  int64_t joinedQuotes = 0;
  // before an item's mark; the item's own paragraphs keep the place of the mark
  int indent = 0;
};
template <class Block>
BlockPlace PlaceOfBlock(const Block* before, const Block& block) {
  BlockPlace place;
  if (before) {
    place.gap = 0 < block.list && 0 < before->list ? kItemGap : kBlockGap;
    // where both start on the same side
    if (before->right_to_left == block.right_to_left) place.joinedQuotes = std::min(before->quote, block.quote);
  }
  if (0 < block.list) place.indent = kListStep * static_cast<int>(std::clamp<int64_t>(block.list - 1, 0, kListStepMaxCount));
  return place;
}

// What isn't there of a message (SidecarMailLeftOut*); null for nothing.
inline const char* LeftOutKey(std::string_view leftOut) {
  if (leftOut == "text") return "burner_left_out_text";
  if (leftOut == "end") return "burner_left_out_end";
  if (leftOut == "parts") return "burner_left_out_parts";
  return nullptr;
}

// A message's pictures that are on the web (SidecarMailWebPictures*): what stands over it,
// and what the person can do. Nothing asks for one until they do, and the act never stands
// without what its sender learns.
struct WebPictures {
  const char* line = nullptr;
  const char* act = nullptr;
};
inline WebPictures WebPictureKeys(std::string_view state) {
  if (state == "offered" || state == "loading") return {"burner_load_images_note", "burner_load_images"};
  if (state == "failed") return {"burner_load_images_failed", "retry"};
  if (state == "off") return {"burner_load_images_off", nullptr};
  return {};
}

// A file that isn't what its name says: whether both kinds have a name to tell them by.
inline bool NamesBothKinds(std::string_view format, std::string_view nameFormat) {
  return !format.empty() && !nameFormat.empty() && format != nameFormat;
}

// A file's name as the system's own window for a new file takes it: without its ending, and
// that with its dot. "." for one with no ending, or with one that isn't letters and digits.
struct SaveName {
  std::wstring stem;
  std::wstring extension = L".";
};
inline SaveName SaveNameOf(const std::wstring& name) {
  constexpr size_t kEndingMaxLength = 16;
  const size_t dot = name.rfind(L'.');
  if (dot == std::wstring::npos || dot == 0 || kEndingMaxLength < name.size() - dot) return {name};
  const std::wstring ending = name.substr(dot + 1);
  const auto plain = [](wchar_t letter) {
    return (L'a' <= letter && letter <= L'z') || (L'A' <= letter && letter <= L'Z') || (L'0' <= letter && letter <= L'9');
  };
  if (ending.empty() || !std::all_of(ending.begin(), ending.end(), plain)) return {name};
  return {name.substr(0, dot), L"." + ending};
}

// ---- files that go with a message (sidecar_mail_attach.go) ----------------------

// Why the last file isn't with the message (SidecarMailAttach*); null for none.
inline const char* AttachErrorKey(std::string_view errorId) {
  if (errorId.empty()) return nullptr;
  if (errorId == "files_too_large") return "burner_attach_too_large";
  if (errorId == "files_too_many") return "burner_attach_too_many";
  return "burner_attach_failed";
}

// What is written in the form as the person leaves it: kept on this device, or while the app
// is open alone.
inline const char* KeepsKey(bool kept) { return kept ? "burner_keeps_draft_saved" : "burner_keeps_draft"; }

// ---- places --------------------------------------------------------------------

// Burner's screens, by their DESIGN-UI.md ids, and by a name of their own where the
// design gives none.
namespace place {
inline constexpr const char* kAllInboxes = "B3";
inline constexpr const char* kInbox = "B4";     // address, and a group's repo
inline constexpr const char* kSearch = "B5";    // address, category, repo
inline constexpr const char* kCategory = "B6";  // label
inline constexpr const char* kNewCategory = "B8";
inline constexpr const char* kIndexer = "B10";
inline constexpr const char* kMessage = "B12";        // the message's id
inline constexpr const char* kCategoryInbox = "B14";  // label
inline constexpr const char* kNewGroup = "B15";
inline constexpr const char* kGroup = "B16";      // address
inline constexpr const char* kMailTools = "B18";  // address, and a group's repo
inline constexpr const char* kRecords = "B21";
inline constexpr const char* kCleanup = "B23";  // "spam" for the senders of Spam
inline constexpr const char* kBlocked = "B25";  // the decisions shown first (SidecarMailBlockedFilter*)
inline constexpr const char* kRules = "mail-rules";
inline constexpr const char* kSpam = "mail-spam";
inline constexpr const char* kQuickLogin = "quick-login";
inline constexpr const char* kPasskeysInWindows = "passkeys-in-windows";
inline constexpr const char* kBlockSender = "B26";          // a message's id
inline constexpr const char* kChangeSender = "B25-change";  // a decision's key, its choice
inline constexpr const char* kCompose = "compose";          // the address it goes out from
inline constexpr const char* kReply = "reply";              // a message's id
inline constexpr const char* kForward = "forward";
inline constexpr const char* kFromLink = "from-link";       // a message's id, a link's number
inline constexpr const char* kKept = "kept";                // its key in the Outbox
inline constexpr const char* kOutbox = "outbox";
inline constexpr const char* kBrowsers = "browsers";
inline constexpr const char* kPasskeyUse = "passkey-use";  // a login's key
}  // namespace place

// The parts of a route's one argument, a line each. None of them has a line break:
// they are addresses, labels, ids and keys.
inline std::string JoinParts(const std::vector<std::string>& parts) {
  std::string argument;
  for (size_t i = 0; i < parts.size(); ++i) argument += (i ? "\n" : "") + parts[i];
  while (!argument.empty() && argument.back() == '\n') argument.pop_back();
  return argument;
}

// The part at `index`, "" where the argument has none.
inline std::string PartOf(const std::string& argument, size_t index) {
  size_t from = 0;
  for (; 0 < index; --index) {
    const size_t end = argument.find('\n', from);
    if (end == std::string::npos) return {};
    from = end + 1;
  }
  return argument.substr(from, argument.find('\n', from) - from);
}

// ---- when it was ---------------------------------------------------------------

enum class When { Time, Weekday, Date };

// The days of the calendar from `past` to `now`, below 0 for a day to come.
inline int64_t DaysBetween(std::chrono::year_month_day past, std::chrono::year_month_day now) {
  return (std::chrono::sys_days{now} - std::chrono::sys_days{past}).count();
}

// What a row says of its moment (plan/inventory/burner.md M0.5). Under a heading, which
// says the day, the time for Today and Yesterday, the weekday for This week, else the
// date. With no heading, "", the time for today, which a clock ahead reads as too, the
// weekday for the six days before it, else the date. `daysAgo` counts the person's days.
inline When WhenShown(std::string_view day, int64_t daysAgo) {
  if (day == "today" || day == "yesterday") return When::Time;
  if (day == "week") return When::Weekday;
  if (!day.empty()) return When::Date;
  return daysAgo <= 0 ? When::Time : daysAgo < 7 ? When::Weekday : When::Date;
}

// ---- text the person types -----------------------------------------------------

// What a field shows ahead of its controller while the person types: each edit has a
// number, and a text the controller gives counts only where it answers the last of
// them.
class NumberedText {
 public:
  // The person's edit, and the number it goes to the controller with.
  int64_t Typed(std::string text) {
    text_ = std::move(text);
    return ++number_;
  }
  // The controller's text and the number of the edit it answers.
  void Take(const std::string& text, int64_t number) {
    if (number < number_) return;
    number_ = number;
    if (text_ == text) return;
    text_ = text;
    ++fill_;
  }
  // For a message that another controller fills in, whose numbers begin again.
  void Reset() {
    number_ = 0;
    if (text_.empty()) return;
    text_.clear();
    ++fill_;
  }

  const std::string& text() const { return text_; }
  // moves when the field is to show text() in place of what stands there
  int64_t fill() const { return fill_; }

 private:
  std::string text_;
  int64_t number_ = 0;
  int64_t fill_ = 0;
};

// "sam@", the part of an address that tells a person's own ones apart.
inline std::string LocalPart(const std::string& address) { return address.substr(0, address.find('@')) + "@"; }

// ---- lists ---------------------------------------------------------------------

// What lies past the last row of a card that shows part of a list.
enum class ListEnd { None, More, Loading, Failed };

// `older` is the sdk's SidecarListWindow.Older.
inline ListEnd ListEndOf(bool hasOlder, std::string_view older) {
  if (older == "failed") return ListEnd::Failed;
  if (older == "loading") return ListEnd::Loading;
  return hasOlder ? ListEnd::More : ListEnd::None;
}

// "a, b, +3": the names there is room for and how many more.
inline std::string NamesText(const std::vector<std::string>& names, int64_t more) {
  std::string text;
  for (const std::string& name : names) {
    if (name.empty()) continue;
    text += (text.empty() ? "" : ", ") + name;
  }
  if (0 < more && !text.empty()) text += ", +" + std::to_string(more);
  return text;
}

// The day each row of mail stands under. `days` are the sdk's SidecarMailDay: a day
// and how many of the rows are in it, in the rows' order.
template <class Days>
std::vector<std::string> DaysOfRows(const Days& days, size_t rowCount) {
  std::vector<std::string> rowDays;
  rowDays.reserve(rowCount);
  for (const auto& day : days) {
    for (int64_t i = 0; i < day.count && rowDays.size() < rowCount; ++i) rowDays.push_back(day.day);
  }
  rowDays.resize(rowCount);
  return rowDays;
}

// Changes when the row or its day does: the day says how the row's time is written.
inline uint64_t DatedVersion(uint64_t row, std::string_view day) {
  constexpr uint64_t kPrime = 0x100000001b3;
  uint64_t version = row * kPrime;
  for (const char letter : day) version = (version ^ static_cast<unsigned char>(letter)) * kPrime;
  return version;
}

// ---- words ---------------------------------------------------------------------

// How a word is coloured, as the kit's tones.
enum class Shade { Quiet, Good, Caution, Danger };

struct Line {
  // of the catalog; null for nothing to say
  const char* key = nullptr;
  Shade shade = Shade::Quiet;

  explicit operator bool() const { return key != nullptr; }
  bool operator==(const Line&) const = default;
};

// What is known of a name typed for an address (SidecarAddressCheck*).
inline Line AddressCheck(std::string_view check) {
  if (check.empty()) return {};
  if (check == "checking") return {"burner_check_checking"};
  if (check == "available") return {"available", Shade::Good};
  if (check == "taken") return {"burner_check_taken", Shade::Danger};
  if (check == "reserved") return {"burner_check_reserved", Shade::Danger};
  if (check == "invalid") return {"burner_check_invalid", Shade::Danger};
  if (check == "failed") return {"burner_check_failed", Shade::Caution};
  return {"burner_check_not_available", Shade::Danger};
}

// What the last try to make an address came to (SidecarAddressResult*), by the
// refusal's id where it was refused.
inline Line AddressResult(std::string_view result, std::string_view errorId) {
  if (result.empty()) return {};
  if (result == "waiting") return {"waiting_for_approval", Shade::Caution};
  if (result == "on_approval") return {"burner_approval_creates", Shade::Caution};
  if (result != "refused") return {"burner_create_unreadable", Shade::Caution};
  if (errorId == "MAIL_INVALID") return {"burner_check_invalid", Shade::Danger};
  if (errorId == "MAIL_NO_MAILBOX") return {"burner_create_no_mailbox", Shade::Danger};
  if (errorId == "MAIL_NOT_ALLOWED") return {"burner_create_not_allowed", Shade::Danger};
  if (errorId == "MAIL_UNAVAILABLE") return {"burner_unavailable", Shade::Danger};
  return {"burner_create_refused", Shade::Danger};
}

// Whether an indexer receives the mail (SidecarMailIndexer*).
inline const char* IndexerKey(std::string_view indexer) {
  if (indexer == "standing") return "burner_indexer_standing";
  if (indexer == "none") return "burner_indexer_not_set_up";
  if (indexer.empty() || indexer == "loading") return "burner_indexer";
  return "burner_indexer_unknown";
}

// A message in the Outbox (SidecarMailOutbox*). A state the app does not know may
// have gone, and never reads as one that did not.
inline Line OutboxState(std::string_view state) {
  if (state == "not_sent") return {"burner_not_sent", Shade::Danger};
  if (state == "problem") return {"burner_state_problem", Shade::Danger};
  if (state == "unconfirmed") return {"burner_state_unconfirmed", Shade::Caution};
  if (state == "waiting") return {"waiting_for_approval", Shade::Caution};
  if (state == "on_approval") return {"waiting_for_approval", Shade::Caution};
  if (state == "draft") return {"burner_state_draft"};
  if (state == "sending") return {"burner_state_sending"};
  if (state == "on_way") return {"burner_state_on_way"};
  if (state == "cancelled") return {"burner_state_cancelled"};
  if (state == "sent") return {"burner_state_sent", Shade::Good};
  return {"burner_state_maybe_sent", Shade::Caution};
}

// The folders of a list of mail (SidecarMailFolder*), in the order they stand.
inline constexpr const char* kFolders[] = {"inbox", "sent", "spam", "archive", "trash"};

inline const char* FolderKey(std::string_view folder) {
  if (folder == "sent") return "burner_folder_sent";
  if (folder == "spam") return "burner_folder_spam";
  if (folder == "archive") return "burner_folder_archive";
  if (folder == "trash") return "burner_folder_trash";
  return "burner_folder_inbox";
}

// The receiver's word on a message (SidecarMailLabel*); none for one the app does
// not know.
inline Line LabelWords(std::string_view label) {
  if (label == "validated") return {"burner_label_validated"};
  if (label == "member") return {"burner_label_member"};
  if (label == "opportunistic") return {"burner_label_opportunistic", Shade::Caution};
  return {};
}

// What became of a change to a message; none where it shows on the message itself.
inline const char* NoticeKey(std::string_view state, std::string_view change, bool undoes) {
  if (state == "failed") return undoes ? "burner_undo_failed" : "burner_change_failed";
  if (state == "waiting") return "waiting_for_approval";
  if (change == "archive") return "burner_done_archived";
  if (change == "to_inbox") return "burner_done_inbox";
  if (change == "trash") return "burner_done_trash";
  if (change == "put_back") return "burner_done_put_back";
  if (change == "spam") return "burner_done_spam";
  if (change == "not_spam") return "burner_done_not_spam";
  return nullptr;
}

// What became of a report of spam (SidecarMailReport*); none where none was made.
inline const char* ReportKey(std::string_view state) {
  if (state == "sending") return "burner_spam_report_sending";
  if (state == "sent") return "burner_spam_reported";
  if (state == "waiting") return "burner_spam_report_waiting";
  if (state == "failed") return "burner_spam_report_failed";
  if (state == "refused") return "burner_spam_report_refused";
  if (state == "nobody") return "burner_spam_report_nobody";
  return nullptr;
}

// Whether to report it, by whom the report tells (SidecarMailReportTo*).
inline const char* ReportAskKey(std::string_view to) {
  return to == "provider" ? "burner_spam_report_ask_provider" : "burner_spam_report_ask";
}

// What a thing done to a message is called (SidecarMailAct*, SidecarMailChange*).
inline const char* ActKey(std::string_view act) {
  if (act == "reply") return "burner_reply";
  if (act == "forward") return "burner_forward";
  if (act == "archive") return "burner_archive";
  if (act == "to_inbox") return "burner_move_inbox";
  if (act == "trash") return "delete";
  if (act == "put_back") return "burner_put_back";
  if (act == "not_spam") return "burner_not_spam";
  if (act == "spam") return "burner_mark_spam";
  if (act == "report") return "burner_spam_report_yes";
  if (act == "flag") return "burner_flag";
  if (act == "unflag") return "burner_unflag";
  return "burner_mark_unread";
}

// What became of Unsubscribe (SidecarMailUnsubscribe*); none while it is only
// offered.
inline const char* UnsubscribeKey(std::string_view state, std::string_view errorId) {
  if (state.empty() || state == "offered" || state == "sending") return nullptr;
  if (state == "sent") return "burner_cleanup_sent";
  if (state == "queued") return "burner_cleanup_wait";
  if (state == "waiting") return "waiting_for_approval";
  if (state == "refused") return "burner_cleanup_refused";
  if (state == "unknown") return "burner_cleanup_timeout";
  if (errorId == "MAIL_UNSUBSCRIBE_SIGNATURE") return "burner_spam_sender";
  if (errorId == "MAIL_UNSUBSCRIBE_EGRESS") return "burner_cleanup_delivery";
  return "burner_cleanup_unsafe";
}

// Why a message is in Spam (SidecarMailSpam*); null for one that is not. The
// filter's own words with how sure it was take that number, and a model's its name where
// that is known: it answers yes or no, and says no number.
inline const char* SpamKey(std::string_view reason, int64_t percent, bool named = false) {
  if (reason.empty()) return nullptr;
  if (reason == "verdict") return "burner_spam_you";
  if (reason == "sender_check") return "burner_spam_sender";
  if (reason == "filter") return percent < 0 ? "burner_spam_filter_plain" : "burner_spam_filter";
  if (reason == "model") return named ? "burner_spam_by_model" : "burner_spam_by_model_plain";
  return "burner_folder_spam";
}

// What reads new mail for spam (SidecarMailSpamKind*): the name of the choice, null for one
// that goes by its model's name.
inline const char* SpamChoiceKey(std::string_view kind) {
  if (kind == "filter") return "burner_spam_model_filter";
  if (kind == "device") return "burner_spam_model_device";
  return nullptr;
}

// Who can read the mail that it gets. Null for the filter, which gets none. `names`: the
// words take the provider's name. Of a kind that isn't known here the most is said.
struct SpamLine {
  const char* key = nullptr;
  bool names = false;
};
inline SpamLine SpamChoiceLine(std::string_view kind) {
  if (kind == "filter") return {};
  if (kind == "device") return {"burner_spam_model_device_line", false};
  if (kind == "sealed") return {"burner_spam_model_sealed_line", false};
  if (kind == "key") return {"burner_spam_model_key_line", true};
  return {"burner_spam_model_provider_line", true};
}

// Whether the person is asked before it is chosen: mail leaves the device for it.
inline bool SpamChoiceAsks(std::string_view kind) { return kind != "filter" && kind != "device"; }

// Why a model doesn't answer on this device, or wasn't chosen; null for "" .
inline const char* SpamWhyKey(std::string_view why) {
  if (why.empty()) return nullptr;
  if (why == "no_model") return "burner_spam_why_no_model";
  if (why == "model_not_ready") return "burner_spam_why_model_not_ready";
  if (why == "model_unread") return "burner_rule_model_unread";
  if (why == "disclosure") return "burner_spam_why_disclosure";
  if (why == "no_balance") return "burner_spam_why_no_balance";
  if (why == "not_allowed") return "burner_spam_why_not_allowed";
  if (why == "not_reached") return "burner_spam_why_not_reached";
  if (why == "day_limit") return "burner_spam_why_day_limit";
  return "burner_spam_failed";
}

// Why messages stay in Trash past their 30 days (SidecarMailTrash*), and what helps; null
// where nothing holds them there. The device that empties it may be another one, whose
// name, where it is known, the _device words take.
inline const char* TrashKey(std::string_view state, bool elsewhere, std::string_view device) {
  if (state.empty()) return nullptr;
  if (state == "clock") {
    if (!elsewhere) return "burner_trash_clock";
    return device.empty() ? "burner_trash_clock_other" : "burner_trash_clock_device";
  }
  if (state == "offline") {
    if (!elsewhere) return "burner_trash_offline";
    return device.empty() ? "burner_trash_offline_other" : "burner_trash_offline_device";
  }
  if (state == "busy") return "burner_trash_busy";
  if (state == "queued") return "burner_trash_queued";
  if (state == "unreadable") return "burner_trash_unreadable";
  return "burner_trash_failed";
}

// Why a login can't be read here (SidecarMailError*).
inline const char* VaultKey(std::string_view errorId) {
  return errorId == "MAIL_NOT_CONSENTED" ? "burner_logins_not_consented" : "burner_logins_failed";
}

// What a saved login is called: by its site, else by who signs in with it, else by its
// address. `under` is the username where the title doesn't say it already.
struct LoginWords {
  std::string title;
  bool isAddress = false;
  std::string under;
};
inline LoginWords WordsOfLogin(const std::string& name, const std::string& username, const std::string& address) {
  if (!name.empty()) return {name, false, username == name ? std::string{} : username};
  if (!username.empty()) return {username, false, {}};
  return {address, true, {}};
}

// What a refused change to mail says. MAIL_REFUSED is a no, of a person or of the gate, and
// the id doesn't tell of whom; any other is mail that can't be reached.
inline const char* ChangeRefusalKey(std::string_view errorId) {
  return errorId == "MAIL_REFUSED" ? "storage_act_refused" : "burner_unavailable";
}

// Why a change to a category or a login was refused.
inline const char* CategoryRefusalKey(std::string_view errorId) {
  if (errorId == "login_unavailable") return "burner_category_login_unavailable";
  if (errorId == "MAIL_NOT_CONSENTED") return "burner_logins_not_consented";
  return ChangeRefusalKey(errorId);
}

// Why the site's lists were not left as the person was done with its login
// (SidecarMailEndReason*).
inline const char* EndUnsubscribeKey(std::string_view reasonId) {
  if (reasonId == "no_answer") return "burner_end_unsubscribe_no_answer";
  if (reasonId == "offline") return "burner_end_unsubscribe_offline";
  return "burner_end_unsubscribe_refused";
}

// A person's part in the network.
inline const char* RoleKey(std::string_view role) {
  if (role == "owner") return "team_people_role_owner";
  if (role == "admin") return "team_people_role_admin";
  if (role == "guest") return "guest";
  return "team_people_role_member";
}

// ---- senders (B23 to B26) ------------------------------------------------------

// What a choice about a sender does (SidecarMailCleanup*), on the button that makes it.
inline const char* ChoiceKey(std::string_view choice) {
  if (choice == "keep") return "burner_cleanup_keep";
  if (choice == "later") return "burner_cleanup_later";
  if (choice == "unsubscribe_block") return "burner_cleanup_both";
  return "burner_cleanup_block";
}

// What kind of sender it is, by the mail it sent.
inline const char* SenderKindKey(std::string_view kind) {
  if (kind == "list") return "burner_cleanup_list";
  if (kind == "spam") return "burner_folder_spam";
  if (kind == "person") return "burner_cleanup_person";
  return "burner_cleanup_bulk";
}

// Why a sender is offered.
inline const char* SenderReasonKey(std::string_view reasonId) {
  if (reasonId == "in_spam") return "burner_in_spam";
  if (reasonId == "mailing_list") return "burner_cleanup_list";
  if (reasonId == "sender_checks") return "burner_spam_sender";
  if (reasonId == "never_opened") return "burner_cleanup_unopened";
  if (reasonId == "opened_count") return "burner_cleanup_opened";
  if (reasonId == "personal_address") return "burner_cleanup_person";
  return "burner_cleanup_bulk";
}

// Why the list is asked to stop, with "", or why it is not.
inline const char* UnsubscribeWhyKey(std::string_view whyId) {
  if (whyId.empty()) return "burner_cleanup_signed";
  if (whyId == "sender_authentication") return "burner_spam_sender";
  if (whyId == "spam") return "burner_in_spam";
  if (whyId == "too_few_messages") return "burner_cleanup_few";
  if (whyId == "not_a_list") return "burner_cleanup_person";
  if (whyId == "website") return "burner_cleanup_website";
  return "burner_cleanup_unsafe";
}

// What became of a sender that was decided on (SidecarMailBlocked*).
inline const char* DecisionKey(std::string_view state) {
  if (state == "kept") return "burner_cleanup_kept";
  if (state == "blocked") return "blocked";
  if (state == "unblocked") return "burner_cleanup_unblocked";
  if (state == "unsubscribed") return "burner_cleanup_unsubscribed";
  if (state == "unsubscribe_sent") return "burner_cleanup_sent";
  if (state == "unsubscribe_failed") return "burner_cleanup_failed";
  if (state == "pending" || state == "queued" || state == "approval") return "burner_cleanup_wait";
  return "burner_unavailable";
}

// The name of a rule that works on the person's mail by itself; null for none, and for
// one this app doesn't know.
inline const char* RuleNameKey(std::string_view ruleId) {
  if (ruleId == "unopened_lists") return "burner_rule_unopened_lists";
  return nullptr;
}

// Why the list was not asked to stop, or did not answer.
inline const char* UnsubscribeFailureKey(std::string_view failureId) {
  if (failureId.empty()) return nullptr;
  if (failureId == "timeout") return "burner_cleanup_timeout";
  if (failureId == "approval") return "burner_cleanup_approval";
  if (failureId == "bounce" || failureId == "delivery") return "burner_cleanup_delivery";
  if (failureId == "refused") return "burner_cleanup_refused";
  return "burner_cleanup_unsafe";
}

// ---- mail tools (B18) ----------------------------------------------------------

// How the events found in mail are approved (SidecarAutoApproval*); null while it is
// not known.
inline const char* EventsModeKey(std::string_view modeId) {
  if (modeId == "ask") return "settings_auto_approval_ask";
  if (modeId == "auto") return "auto";
  return nullptr;
}

// ---- mail records (B21, B22) ---------------------------------------------------

// `others` is whether another device receives (SidecarMailOthers*).
inline const char* RecordsRefusalKey(std::string_view errorId, std::string_view others = {}) {
  // this device didn't take the mail over: the other one can be reached after all
  if (errorId == "receive_here" && others == "some") return "burner_mail_off_here_other_receives";
  if (errorId == "records_changed") return "burner_records_changed";
  if (errorId == "records_role") return "burner_records_admin";
  // the sign-in is too old for an act on the whole network, and nothing was done
  if (errorId == "sign_in_again") return "api_error_sign_in_again";
  if (errorId == "MAIL_BEGUN_ELSEWHERE") return "burner_records_unfinished_unnamed";
  // for the whole network, meanwhile or before this device was asked
  if (errorId == "MAIL_TURNED_OFF") return "burner_mail_turned_off";
  return "burner_unavailable";
}

// Mail that an Owner or Admin turned off for the whole network: who can turn it on again,
// said to everybody who can't. Null for the one who can.
inline const char* TurnedOffAskKey(bool canTurnOn) { return canTurnOn ? nullptr : "burner_mail_turned_off_ask"; }

// The network's own domains as the question names them: the first few, and how many more.
template <class Domains>
std::string OwnDomainsText(const Domains& domains) {
  constexpr size_t kNamed = 8;
  std::vector<std::string> named;
  for (const std::string& domain : domains) {
    if (named.size() == kNamed) break;
    named.push_back(domain);
  }
  return NamesText(named, static_cast<int64_t>(domains.size() - named.size()));
}

// What turning mail off on this device alone means for the person's mail
// (SidecarMailOthers*), before it and after it. Null where nobody knows: never a guess.
inline const char* TurnOffHereKey(std::string_view others) {
  if (others == "none") return "burner_mail_turn_off_here_nobody_receives";
  if (others == "some") return "burner_mail_turn_off_here_other_receives";
  return nullptr;
}

inline const char* OffHereKey(std::string_view others) {
  if (others == "none") return "burner_mail_off_here_nobody_receives";
  if (others == "some") return "burner_mail_off_here_other_receives";
  return "burner_mail_off_here";
}

// Why a domain isn't allowed (SidecarMailErrorAllowed*).
inline const char* AllowedRefusalKey(std::string_view errorId) {
  if (errorId == "allowed_full") return "burner_allowed_full";
  return "burner_unavailable";
}

// Whether two texts name one domain: its letters have no case.
inline bool IsSameDomain(std::string_view a, std::string_view b) {
  const auto low = [](char letter) { return 'A' <= letter && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter; };
  return a.size() == b.size() &&
         std::equal(a.begin(), a.end(), b.begin(), [&low](char x, char y) { return low(x) == low(y); });
}

// Why a message that went to a computer couldn't be taken back.
inline const char* CancelRefusalKey(std::string_view errorId) {
  return errorId == "MAIL_NOT_WAITING" ? "burner_cancel_send_late" : "burner_group_write_unknown";
}

// Whether the network's mail is on (SidecarNetworkMail*).
inline const char* NetworkMailKey(std::string_view state) {
  if (state == "on") return "burner_records_on";
  if (state == "off") return "burner_mail_off";
  if (state == "unknown") return "burner_unavailable";
  return "burner_records_checking";
}

// What a domain needs (SidecarMailDomain*). "fix" takes a count, and "another_device"
// the device's name.
inline const char* DomainPromptKey(std::string_view promptId) {
  if (promptId == "set") return "burner_records_ready";
  if (promptId == "fix") return "burner_records_fix_count";
  if (promptId == "another_device") return "burner_records_device";
  if (promptId == "ask_admin") return "burner_records_admin";
  if (promptId == "checking") return "burner_records_checking";
  if (promptId == "ours") return "burner_records_ours";
  if (promptId == "remove") return "burner_records_remove";
  return "burner_unavailable";
}

// How a record stands (SidecarMailRecord*). One that is right is quiet.
inline Line RecordState(std::string_view stateId) {
  if (stateId == "set") return {"burner_cleanup_verified"};
  if (stateId == "missing") return {"burner_records_missing", Shade::Caution};
  if (stateId == "unexpected") return {"burner_records_wrong", Shade::Caution};
  if (stateId == "checking") return {"burner_records_history_pending"};
  if (stateId == "note") return {"burner_records_note"};
  if (stateId == "unreachable") return {"burner_records_history_unreachable"};
  return {"burner_check_failed"};
}

// What a record is for: its short name and what it does, in one sentence.
inline const char* RecordPurposeKey(std::string_view purposeId) {
  if (purposeId == "encrypted_delivery") return "burner_records_encrypted";
  if (purposeId == "sender_checks") return "burner_records_sender";
  if (purposeId == "signing") return "burner_records_signing";
  if (purposeId == "policy") return "burner_records_policy";
  if (purposeId == "secure_delivery") return "burner_records_secure";
  if (purposeId == "tls_reports") return "burner_records_tls";
  return "burner_records_delivery";
}

// "DKIM", "verifies the sender's signature": the two halves of such a sentence.
inline std::pair<std::string, std::string> PurposeParts(const std::string& words) {
  constexpr std::string_view kBetween = " \xC2\xB7 ";
  const size_t at = words.find(kBetween);
  if (at == std::string::npos) return {words, {}};
  return {words.substr(0, at), words.substr(at + kBetween.size())};
}

// What happened to a record (SidecarMailRecordEvent*, else a state of it). "managed" and
// "held" take the policy's stage.
inline const char* RecordEventKey(std::string_view actionId) {
  if (actionId == "fixed") return "burner_records_fixed";
  if (actionId == "managed") return "burner_records_managed";
  if (actionId == "stopped") return "burner_records_stopped";
  if (actionId == "replaced") return "burner_records_replaced";
  if (actionId == "held") return "burner_records_hold";
  if (actionId == "weakened") return "burner_records_history_weakened";
  if (actionId == "bogus") return "burner_records_history_bogus";
  return RecordState(actionId).key;
}

// Why the policy is not stepped up now (SidecarMailPolicyHold*). "unsigned" takes a
// count and a network.
inline const char* PolicyHoldKey(std::string_view holdId) {
  if (holdId.empty()) return nullptr;
  if (holdId == "unsigned") return "burner_records_unsigned";
  if (holdId == "replaced") return "burner_records_replaced";
  if (holdId == "checking") return "burner_records_checking";
  return "burner_records_reports";
}

// The lines of a record's value that say something.
inline std::vector<std::string> LinesOf(const std::string& text) {
  std::vector<std::string> lines;
  for (size_t start = 0; start <= text.size();) {
    const size_t found = text.find('\n', start);
    const size_t end = found == std::string::npos ? text.size() : found;
    const std::string line = text.substr(start, end - start);
    if (line.find_first_not_of(" \t\r") != std::string::npos) lines.push_back(line);
    start = end + 1;
  }
  return lines;
}

// ---- the indexer (B10, B11) ----------------------------------------------------

inline const char* IndexerErrorKey(std::string_view errorId) {
  if (errorId.empty()) return nullptr;
  if (errorId == "indexer_changed") return "burner_records_changed";
  if (errorId == "indexer_disclosure") return "burner_indexer_disclosure";
  if (errorId == "indexer_keeper") return "burner_indexer_keeper_refused";
  if (errorId == "indexer_unfunded") return "burner_indexer_unfunded";
  if (errorId == "indexer_pending") return "burner_indexer_pending";
  return "burner_unavailable";
}

// Where none stands: what the network needs, and who can set it up (SidecarBurnerAsk*). A
// network that keeps its own storage has `computerAsk`: what it needs then stands in the place
// of the ask of an Admin, who can't set that one up.
struct SetupAsk {
  const char* need = nullptr;
  const char* who = nullptr;
};
inline SetupAsk SetupAskKeys(std::string_view ask, std::string_view computerAsk) {
  if (computerAsk.empty()) return {.who = ask == "ask_admin" ? "burner_indexer_ask" : nullptr};
  return {.need = "burner_indexer_own_computer",
          .who = computerAsk == "ask_owner" ? "burner_indexer_own_computer_owner" : nullptr};
}

// What every member is told of a cloud computer that receives the network's mail
// (SidecarMailIndexerNotice), null for what isn't said. No word and no mark there calls that
// computer genuine, checked or secure, for its holder gives no proof of it.
struct NoticeKeys {
  // who else can read the mail there: a warning, never smaller than the lines under it
  const char* readers = nullptr;
  // takes the date, and before it the name where one is known
  const char* setUp = nullptr;
  // the one that is still to come takes its time
  const char* receives = nullptr;
  const char* saved = nullptr;
  // takes the device's name where it has one
  const char* restarted = nullptr;
  const char* unknownDevice = nullptr;
  // takes its time where it ever answered
  const char* answered = nullptr;
};
inline const char* ReadersKey(std::string_view readers) {
  return readers == "cathedral" ? "burner_indexer_readers_cathedral" : nullptr;
}
template <class Notice>
NoticeKeys NoticeKeysOf(const Notice& notice, std::string_view savedMail, int64_t nowMillis) {
  NoticeKeys says{.readers = ReadersKey(notice.readers)};
  if (0 < notice.set_up_at_millis) {
    says.setUp = notice.set_up_by_me           ? "burner_indexer_set_up_by_me"
                 : !notice.set_up_by.empty() ? "burner_indexer_set_up_by"
                                             : "burner_indexer_set_up_on";
  }
  if (notice.receiving) {
    says.receives = "burner_indexer_receives_now";
  } else if (nowMillis < notice.receives_from_millis) {
    says.receives = "burner_indexer_receives_from";
  }
  if (savedMail != "shared") says.saved = "burner_indexer_saved_mail";
  if (notice.restarted) {
    says.restarted =
        notice.started_by_device.empty() ? "burner_indexer_restarted_unnamed" : "burner_indexer_restarted";
    says.unknownDevice = "burner_indexer_restarted_unknown";
  }
  says.answered = 0 < notice.answered_at_millis ? "burner_indexer_answered" : "burner_indexer_not_answered";
  return says;
}

// What the indexer's machine does. A state the device could not say is never said to
// run.
inline const char* MachineKey(std::string_view state, bool unreachable, std::string_view stopCause) {
  if (state == "requested" || state == "provisioning") return "sidecar_state_starting";
  if (state == "running") return unreachable ? "burner_indexer_unreachable" : "burner_indexer_running";
  if (state == "stopping") return "burner_indexer_stopping";
  if (state == "failed") return "burner_indexer_lost";
  if (state != "stopped") return "burner_indexer_unknown";
  if (stopCause == "balance") return "burner_indexer_stopped_balance";
  if (stopCause == "loss") return "burner_indexer_lost";
  return "burner_indexer_stopped";
}

// A device that answers searches; null for a state this app does not know.
inline const char* SearchDeviceKey(std::string_view state) {
  if (state == "online") return "burner_indexer_online";
  if (state == "busy") return "burner_indexer_busy";
  if (state == "unreachable") return "burner_indexer_unreachable";
  return nullptr;
}

}  // namespace urnw::sidecar::burner
