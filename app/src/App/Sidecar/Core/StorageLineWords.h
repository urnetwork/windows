// What the sdk's lines and buttons of a storage's move and of a plan's end are here
// (sidecar_storage_home.go): which of a line's numbers and names its words take, how a tone
// is drawn, and what an action does. Which lines there are, and when, is the sdk's to say.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <array>
#include <string_view>

namespace urnw::sidecar {

// What stands in a place of a sentence.
enum class StorageSays {
  Nothing,
  Size,      // byte_count
  Total,     // total_byte_count
  Count,     // count
  Name,      // name: a device, a session, a folder
  Names,     // names
  Duration,  // millis
  Day,       // at_millis as a day
  Time,      // at_millis with its hour
  Amount,    // nano_usd
  Button,    // the words of button_word_id
  Place,     // where the storage goes to
  From,      // where it comes from
};

struct StorageLineWords {
  std::string_view id;
  // in the order in which the words name them
  std::array<StorageSays, 2> says{};
  // its words are in the form that the count takes
  bool counted = false;
};

// Every line that a computer gets. A phone and a browser have some more.
inline constexpr StorageLineWords kStorageLineWords[] = {
    {"other_device_signs_out"},
    {"other_device_signs_out_unless"},
    {"storage_device_blocked_away", {StorageSays::Name}},
    {"storage_device_blocked_none"},
    {"storage_device_choose"},
    {"storage_device_offer_admin", {StorageSays::Name}},
    {"storage_device_offer_enclave", {StorageSays::Name}},
    {"storage_device_offer_enclave_ends", {StorageSays::Name, StorageSays::Day}},
    {"storage_device_offer_enclave_ends_title", {StorageSays::Day}},
    {"storage_device_offer_enclave_keep_on"},
    {"storage_device_offer_enclave_locks", {StorageSays::Name}},
    {"storage_device_offer_enclave_restart", {StorageSays::Name}},
    {"storage_device_offer_enclave_two_devices"},
    {"storage_device_offer_one_copy", {StorageSays::Name}},
    {"storage_device_offer_reach", {StorageSays::Name}},
    {"storage_device_offer_reach_phone", {StorageSays::Name}},
    {"storage_device_offer_servers"},
    {"storage_device_offer_size", {StorageSays::Name, StorageSays::Size}},
    {"storage_device_row"},
    {"storage_device_wait", {StorageSays::Name}},
    {"storage_end_days", {StorageSays::Count}, true},
    {"storage_end_deleted"},
    {"storage_end_held"},
    {"storage_end_kept", {StorageSays::Day}},
    {"storage_end_moving"},
    {"storage_end_read_only"},
    {"storage_end_title"},
    {"storage_end_today"},
    {"storage_end_what"},
    {"storage_export_open_app"},
    {"storage_home_blocked_device"},
    {"storage_home_blocked_plan"},
    {"storage_home_done"},
    {"storage_home_done_there", {StorageSays::Name}},
    {"storage_home_offer_admin"},
    {"storage_home_offer_one_copy"},
    {"storage_home_offer_proof"},
    {"storage_home_offer_reach"},
    {"storage_home_offer_reach_phone"},
    {"storage_home_offer_size", {StorageSays::Size}},
    {"storage_home_offer_time", {StorageSays::Duration}},
    {"storage_home_row"},
    {"storage_home_second_copy"},
    {"storage_home_second_title"},
    {"storage_move_account"},
    {"storage_move_ask_body", {StorageSays::Size}},
    {"storage_move_ask_title"},
    {"storage_move_blocked_busy"},
    {"storage_move_blocked_device", {StorageSays::Name}},
    {"storage_move_blocked_device_pro", {StorageSays::Name, StorageSays::Button}},
    {"storage_move_blocked_let_in", {StorageSays::Name}},
    {"storage_move_blocked_owner"},
    {"storage_move_blocked_refused"},
    {"storage_move_blocked_room", {StorageSays::Size}},
    {"storage_move_blocked_update", {StorageSays::Name}},
    {"storage_move_cancel_body"},
    {"storage_move_cancel_title"},
    {"storage_move_changing_over"},
    {"storage_move_checking"},
    {"storage_move_clearing"},
    {"storage_move_closed", {StorageSays::Name}},
    {"storage_move_copying"},
    {"storage_move_depositing", {StorageSays::Names}},
    {"storage_move_freeing", {StorageSays::Name, StorageSays::From}},
    {"storage_move_freeing_here", {StorageSays::Name}},
    {"storage_move_device_progress", {StorageSays::Size, StorageSays::Total}},
    {"storage_move_done", {StorageSays::Size, StorageSays::Place}},
    {"storage_move_done_by", {StorageSays::Name}},
    {"storage_move_done_by_phone", {StorageSays::Name}},
    {"storage_move_enclave_back"},
    {"storage_move_enclave_gone", {StorageSays::Name}},
    {"storage_move_enclave_unconfirmed", {StorageSays::Name}},
    {"storage_move_heard", {StorageSays::Time}},
    {"storage_move_kept", {StorageSays::Size}},
    {"storage_move_kept_until"},
    {"storage_move_left_ask"},
    {"storage_move_left_body", {StorageSays::Name}},
    {"storage_move_listed_first"},
    {"storage_move_lost_body", {StorageSays::Name, StorageSays::Time}},
    {"storage_move_lost_changes", {StorageSays::Time}},
    {"storage_move_lost_gone", {StorageSays::Name}},
    {"storage_move_lost_title", {StorageSays::Name}},
    {"storage_move_no_room"},
    {"storage_move_now", {StorageSays::Name}},
    {"storage_move_offer_cost", {StorageSays::Amount}},
    {"storage_move_offer_files"},
    {"storage_move_offer_files_pro"},
    {"storage_move_offer_files_time", {StorageSays::Duration}},
    {"storage_move_offer_files_time_pro", {StorageSays::Duration}},
    {"storage_move_offer_follows", {StorageSays::Name}},
    {"storage_move_offer_here", {StorageSays::Size}},
    {"storage_move_offer_here_pro", {StorageSays::Total, StorageSays::Size}},
    {"storage_move_offer_included", {StorageSays::Total}},
    {"storage_move_offer_keep_on"},
    {"storage_move_offer_keep_open"},
    {"storage_move_offer_let_in", {StorageSays::Name}},
    {"storage_move_offer_no_charge", {StorageSays::Button}},
    {"storage_move_offer_nothing_yet", {StorageSays::Button}},
    {"storage_move_offer_paired", {StorageSays::Day}},
    {"storage_move_offer_plan_end"},
    {"storage_move_offer_second"},
    {"storage_move_offer_settings"},
    {"storage_move_offer_there", {StorageSays::Name}},
    {"storage_move_offer_there_pro", {StorageSays::Total, StorageSays::Name}},
    {"storage_move_offer_title"},
    {"storage_move_offer_title_pro"},
    {"storage_move_offer_way_back"},
    {"storage_move_open_there", {StorageSays::Name}},
    {"storage_move_paused"},
    {"storage_move_place_lost", {StorageSays::Name}},
    {"storage_move_readers", {StorageSays::Names}},
    {"storage_move_readmit"},
    {"storage_move_reconnect", {StorageSays::Names}},
    {"storage_move_removed_body", {StorageSays::Name}},
    {"storage_move_removed_title", {StorageSays::Name}},
    {"storage_move_still_works"},
    {"storage_move_still_works_there", {StorageSays::Name}},
    {"storage_move_stopped"},
    {"storage_move_stopped_there", {StorageSays::Name}},
    {"storage_move_switch"},
    {"storage_move_then_servers"},
    {"storage_move_time_left", {StorageSays::Duration}},
    {"storage_move_title"},
    {"storage_move_together"},
    {"storage_move_trash", {StorageSays::Names}},
    {"storage_move_unpaid"},
    {"storage_move_unpaid_there", {StorageSays::Name}},
    {"storage_move_wait_approval"},
    {"storage_move_wait_connection"},
    {"storage_move_wait_credit", {StorageSays::Amount}},
    {"storage_move_wait_enclave", {StorageSays::Name}},
    {"storage_move_wait_first"},
    {"storage_move_wait_payment"},
    {"storage_move_wait_room"},
    {"storage_move_wait_room_there", {StorageSays::Name}},
    {"storage_move_wait_server"},
    {"storage_move_wait_session", {StorageSays::Name}},
    {"storage_move_wait_session_more", {StorageSays::Name, StorageSays::Count}},
    {"storage_move_whole_arrival", {StorageSays::Names}},
    {"storage_part_done", {StorageSays::Name}},
    {"storage_part_done_urnetwork"},
    {"storage_part_moving", {StorageSays::Name}},
    {"storage_part_moving_urnetwork"},
    {"storage_ready", {StorageSays::Size, StorageSays::Name}},
    {"storage_stays_devices", {StorageSays::Names}},
    {"storage_stays_devices_device", {StorageSays::Name, StorageSays::Names}},
    {"storage_stays_devices_unnamed"},
    {"storage_stays_devices_unnamed_device", {StorageSays::Name}},
    {"storage_stays_keep_on", {StorageSays::Name}},
    {"storage_stays_lost", {StorageSays::Names}},
    {"storage_stays_lost_device", {StorageSays::Name, StorageSays::Names}},
    {"storage_stays_lost_unnamed"},
    {"storage_stays_lost_unnamed_device", {StorageSays::Name}},
    {"storage_stays_people", {StorageSays::Names}},
    {"storage_stays_people_device", {StorageSays::Name, StorageSays::Names}},
    {"storage_stays_people_unnamed"},
    {"storage_stays_people_unnamed_device", {StorageSays::Name}},
    {"storage_stays_until", {StorageSays::Day}},
};

// Null for a line that a later sdk adds, which this version has no words for.
constexpr const StorageLineWords* StorageLineWordsOf(std::string_view id) {
  for (const StorageLineWords& words : kStorageLineWords) {
    if (words.id == id) return &words;
  }
  return nullptr;
}

// What a button can say; {button} in a sentence is one of them.
inline constexpr std::string_view kStorageButtonWords[] = {
    "account_compute_balance",
    "cancel",
    "done",
    "enclave_reopen_unlock",
    "not_now",
    "retry",
    "storage_copy_title",
    "storage_device_offer_enclave_add_device",
    "storage_end_renew",
    "storage_home_row",
    "storage_home_second_export",
    "storage_move_ask_action",
    "storage_move_cancel",
    "storage_move_lost_go_on",
    "storage_move_lost_wait",
    "storage_move_offer_action",
    "storage_move_pause",
    "storage_move_pause_session",
    "storage_move_removed_keep",
    "storage_move_removed_remove",
    "storage_move_support",
    "storage_move_title",
    "storage_move_to_urnetwork",
    "storage_move_unpaid_action",
    "takeout_title",
    "templates_resume",
    "try_again",
};

constexpr bool IsStorageButtonWord(std::string_view id) {
  for (const std::string_view word : kStorageButtonWords) {
    if (word == id) return true;
  }
  return false;
}

// How a line is drawn. A tone that isn't known is text.
enum class StorageTone { Text, Title, Caution, Quiet, Good, Waiting, Progress, Card };

constexpr StorageTone StorageToneOf(std::string_view id) {
  if (id == "title") return StorageTone::Title;
  if (id == "caution") return StorageTone::Caution;
  if (id == "quiet") return StorageTone::Quiet;
  if (id == "good") return StorageTone::Good;
  if (id == "waiting") return StorageTone::Waiting;
  if (id == "progress") return StorageTone::Progress;
  if (id == "card") return StorageTone::Card;
  return StorageTone::Text;
}

// What a button does: the sdk's own work (Press), or a page of this app's. Unlock opens the
// enclave that a move waits for, by that enclave's own controller. A button whose action isn't
// known here isn't drawn.
enum class StorageAct {
  Unknown,
  Press,
  Leave,
  Plan,
  Payment,
  Credit,
  Home,
  Takeout,
  Export,
  Support,
  Devices,
  Copies,
  Unlock,
};

constexpr StorageAct StorageActOf(std::string_view id) {
  for (const std::string_view own : {"start", "pause", "resume", "cancel", "refresh", "mobile_data", "pause_session",
                                     "remove_device", "keep_device", "go_on_without"}) {
    if (id == own) return StorageAct::Press;
  }
  if (id == "leave") return StorageAct::Leave;
  if (id == "open_plan") return StorageAct::Plan;
  if (id == "open_payment") return StorageAct::Payment;
  if (id == "open_credit") return StorageAct::Credit;
  if (id == "open_home") return StorageAct::Home;
  if (id == "open_takeout") return StorageAct::Takeout;
  if (id == "open_export") return StorageAct::Export;
  if (id == "open_support") return StorageAct::Support;
  if (id == "open_devices") return StorageAct::Devices;
  if (id == "open_copies") return StorageAct::Copies;
  if (id == "unlock_enclave") return StorageAct::Unlock;
  return StorageAct::Unknown;
}

}  // namespace urnw::sidecar
