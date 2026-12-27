// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "CrashReports.h"

#include <filesystem>
#include <string>
#include <utility>

#include "CrashRecord.h"
#include "Log.h"
#include "Paths.h"
#include "Startup.h"
#include "Strings.h"
#include "Version.h"

namespace urnw {

std::shared_ptr<urnet::CrashReportStore> TakeCrashReports() {
  try {
    const std::filesystem::path dir = StorageRoot(/*isService=*/false) / L"crash-reports";
    auto store = std::make_shared<urnet::CrashReportStore>(
        urnet::newCrashReportStore(Narrow(dir.wstring()), urnet::EventPlatformWindows));
    if (!*store) {
      LogWarn("crash reports: the sdk opened no store");
      return nullptr;
    }
    // what a report says of the app and the system; a computer has no model to name
    urnet::CrashReportFacts facts;
    facts.AppVersion = version::kString;
    if (version::kCode != 0) facts.AppBuild = std::to_string(version::kCode);
    facts.OsVersion = crash::SystemName(WindowsVersion());
    const auto count = store->takeCrashFiles(Narrow(LogDir(/*isService=*/false).wstring()), facts);
    if (0 < count) LogInfo("crash reports: {} kept from an earlier run", count);
    return store;
  } catch (const std::exception& e) {
    LogWarn("crash reports: the earlier runs' were not taken: {}", e.what());
  }
  return nullptr;
}

CrashReportPrompt::CrashReportPrompt(std::shared_ptr<urnet::CrashReportStore> store,
                                     std::function<void()> changed)
    : store_(std::move(store)), changed_(std::move(changed)) {}

void CrashReportPrompt::Follow(urnet::Api const& api) {
  if (!store_ || api.handle() == api_) return;
  Close();
  // whatever comes of it: a controller that did not open is not tried on every
  // push, and the next start asks
  api_ = api.handle();
  try {
    urnet::CrashReportViewController vc = api.openCrashReportViewController(*store_);
    if (!vc) {
      LogWarn("crash reports: the sdk opened no controller");
      return;
    }
    sub_.emplace(vc.addCrashReportListener(
        [changed = changed_](std::optional<urnet::CrashReportSnapshot>) { changed(); }));
    vc.start();
    vc_.emplace(std::move(vc));
  } catch (const std::exception& e) {
    LogWarn("crash reports: opening the controller failed: {}", e.what());
  }
}

bool CrashReportPrompt::Asks() const {
  if (!vc_) return false;
  try {
    const std::optional<urnet::CrashReportSnapshot> snapshot = vc_->getSnapshot();
    return snapshot && snapshot->ShowPrompt;
  } catch (const std::exception& e) {
    LogWarn("crash reports: the question did not read: {}", e.what());
  }
  return false;
}

void CrashReportPrompt::Send() {
  if (!vc_) return;
  try {
    vc_->send();
  } catch (const std::exception& e) {
    LogWarn("crash reports: Send failed: {}", e.what());
  }
}

void CrashReportPrompt::DontSend() {
  if (!vc_) return;
  try {
    vc_->dontSend();
  } catch (const std::exception& e) {
    LogWarn("crash reports: Don't send failed: {}", e.what());
  }
}

void CrashReportPrompt::Close() {
  sub_.reset();
  api_ = 0;
  if (!vc_) return;
  try {
    vc_->close();
  } catch (const std::exception& e) {
    LogWarn("crash reports: closing the controller failed: {}", e.what());
  }
  vc_.reset();
}

}  // namespace urnw
