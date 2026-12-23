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

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace urnw::sidecar::burner {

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
inline constexpr const char* kBlocked = "B25";
inline constexpr const char* kBlockSender = "B26";          // a message's id
inline constexpr const char* kChangeSender = "B25-change";  // a decision's key, its choice
inline constexpr const char* kCompose = "compose";          // the address it goes out from
inline constexpr const char* kReply = "reply";              // a message's id
inline constexpr const char* kForward = "forward";
inline constexpr const char* kKept = "kept";  // its key in the Outbox
inline constexpr const char* kOutbox = "outbox";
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
  if (result == "waiting") return {"burner_waiting", Shade::Caution};
  if (result == "on_approval") return {"burner_approval_creates", Shade::Caution};
  if (result != "refused") return {"burner_create_unreadable", Shade::Caution};
  if (errorId == "MAIL_INVALID") return {"burner_check_invalid", Shade::Danger};
  if (errorId == "MAIL_NO_MAILBOX") return {"burner_create_no_mailbox", Shade::Danger};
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
  if (state == "waiting") return {"burner_waiting", Shade::Caution};
  if (state == "on_approval") return {"waiting_for_approval", Shade::Caution};
  if (state == "draft") return {"burner_state_draft"};
  if (state == "sending") return {"burner_state_sending"};
  if (state == "on_way") return {"burner_state_on_way"};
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
  if (state == "waiting") return "burner_waiting";
  if (change == "archive") return "burner_done_archived";
  if (change == "to_inbox") return "burner_done_inbox";
  if (change == "trash") return "burner_done_trash";
  if (change == "put_back") return "burner_done_put_back";
  if (change == "spam") return "burner_done_spam";
  if (change == "not_spam") return "burner_done_not_spam";
  return nullptr;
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
  if (state == "waiting") return "burner_waiting";
  if (state == "refused") return "burner_cleanup_refused";
  if (state == "unknown") return "burner_cleanup_timeout";
  if (errorId == "MAIL_UNSUBSCRIBE_SIGNATURE") return "burner_spam_sender";
  if (errorId == "MAIL_UNSUBSCRIBE_EGRESS") return "burner_cleanup_delivery";
  return "burner_cleanup_unsafe";
}

// Why a message is in Spam (SidecarMailSpam*); null for one that is not. The
// filter's own words with how sure it was take that number.
inline const char* SpamKey(std::string_view reason, int64_t percent) {
  if (reason.empty()) return nullptr;
  if (reason == "verdict") return "burner_spam_you";
  if (reason == "sender_check") return "burner_spam_sender";
  if (reason == "filter") return percent < 0 ? "burner_spam_filter_plain" : "burner_spam_filter";
  return "burner_folder_spam";
}

// Why a login can't be read here (SidecarMailError*).
inline const char* VaultKey(std::string_view errorId) {
  return errorId == "MAIL_NOT_CONSENTED" ? "burner_logins_not_consented" : "burner_logins_failed";
}

// Why a change to a category or a login was refused.
inline const char* CategoryRefusalKey(std::string_view errorId) {
  if (errorId == "login_unavailable") return "burner_category_login_unavailable";
  if (errorId == "MAIL_NOT_CONSENTED") return "burner_logins_not_consented";
  return "burner_unavailable";
}

// A person's part in the network.
inline const char* RoleKey(std::string_view role) {
  if (role == "owner") return "team_people_role_owner";
  if (role == "admin") return "team_people_role_admin";
  if (role == "guest") return "guest";
  return "team_people_role_member";
}

}  // namespace urnw::sidecar::burner
