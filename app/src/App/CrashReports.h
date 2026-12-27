// The crash reports the app keeps until the user says what becomes of them. The
// sdk does all of it (crash_reports.go, crash_report_view_controller.go): its
// store takes what the last run left in the log directory, its controller says
// when to ask, and it sends a report only after the user's Send. The app names
// the directories, opens the controller once its first screen shows, and draws
// the question (MainWindow::OfferCrashQuestion).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

#include <urnetwork_sdk.hpp>

namespace urnw {

// Opens the store in the app's own storage and hands it the crash files of the
// runs before this one. Before SdkInit, which points the sdk's logs, and with
// them the file a Go panic writes, at the log directory. nullptr when it could
// not be done: the app starts all the same, and asks nothing.
std::shared_ptr<urnet::CrashReportStore> TakeCrashReports();

// Whether to ask, and the answer: the sdk's controller on the network space in
// use. UI thread; its calls return at once, the sdk reads and sends on threads
// of its own.
class CrashReportPrompt {
 public:
  // `changed` is told of every change, on an sdk thread.
  CrashReportPrompt(std::shared_ptr<urnet::CrashReportStore> store, std::function<void()> changed);
  ~CrashReportPrompt() { Close(); }
  CrashReportPrompt(const CrashReportPrompt&) = delete;
  CrashReportPrompt& operator=(const CrashReportPrompt&) = delete;

  // The first screen shows, with this api in use: the controller opens on it
  // and starts. The same api again changes nothing; another one, of a network
  // space that replaced the last, closes the controller open before.
  void Follow(urnet::Api const& api);

  // the question is to be on screen
  bool Asks() const;
  // the answers; nothing when nothing is asked
  void Send();
  void DontSend();

  // Without an answer: the next start asks again.
  void Close();

 private:
  std::shared_ptr<urnet::CrashReportStore> store_;
  std::function<void()> changed_;
  std::uint64_t api_ = 0;
  std::optional<urnet::CrashReportViewController> vc_;
  std::optional<urnet::Sub> sub_;
};

}  // namespace urnw
