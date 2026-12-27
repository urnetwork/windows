// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/GoApps/GoAppWords.h"

#include <algorithm>
#include <vector>

#include "Sidecar/Areas/Programs/ProgramParts.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

ReadWords GoAppReadWords(const std::optional<urnet::SidecarReadState>& read, const hstring& empty,
                         const hstring& failed, const hstring& unavailable) {
  // this device can't build or run one
  const bool notHere = read && read->error_id == urnet::SidecarViewNotBuilt;
  return {.empty = std::wstring(empty),
          .failed = std::wstring(failed),
          .unavailable = std::wstring(notHere ? Loc("go_app_not_here") : unavailable),
          .notAllowed = std::wstring(failed)};
}

ReadWords GoAppLogWords(const std::optional<urnet::SidecarReadState>& read, const std::string& deviceName,
                        const std::string& search) {
  const hstring failed = Loc("go_app_log_failed");
  return GoAppReadWords(read,
                        search.empty() ? Loc("go_app_log_empty") : Say("go_app_log_none_found", InSentence(search)),
                        failed, deviceName.empty() ? failed : Say("go_app_log_elsewhere", InSentence(deviceName)));
}

hstring GoAppLogAgeWords(int64_t asOfMillis, const std::string& deviceName) {
  return asOfMillis == 0 ? hstring{}
                         : Say("go_app_log_as_of", InSentence(deviceName), InSentence(AgoText(asOfMillis)));
}

// ---- what it does ----

hstring GoAppRunOnWords(bool runsHere) { return Loc(runsHere ? "go_app_run_on" : "go_app_run_on_other"); }

hstring GoAppStateWords(const std::string& stateId) {
  if (stateId == urnet::SidecarGoAppStateNotRun) return Loc("go_app_state_not_run");
  if (stateId == urnet::SidecarGoAppStateRunning) return Loc("go_app_state_running");
  if (stateId == urnet::SidecarGoAppStateWaiting) return Loc("go_app_state_waiting");
  if (stateId == urnet::SidecarGoAppStateStopped) return Loc("go_app_state_stopped");
  if (stateId == urnet::SidecarGoAppStateFinished) return Loc("go_app_state_finished");
  if (stateId == urnet::SidecarGoAppStateFailed) return Loc("go_app_state_failed");
  return Loc("go_app_state_not_built");
}

kit::Dot GoAppDot(const std::string& stateId, bool away) {
  if (away) return kit::Dot::Offline;
  // it runs by itself and nobody waits for it, so its mark doesn't move
  if (stateId == urnet::SidecarGoAppStateRunning) return kit::Dot::Good;
  if (stateId == urnet::SidecarGoAppStateWaiting) return kit::Dot::Waiting;
  if (stateId == urnet::SidecarGoAppStateFailed) return kit::Dot::Failed;
  return kit::Dot::Idle;
}

hstring GoAppRunWords(const urnet::SidecarGoAppRun& run) {
  return run.state_id == urnet::SidecarGoAppStateWaiting ? Loc("go_app_state_starting") : GoAppStateWords(run.state_id);
}

hstring GoAppDeviceName(const std::string& name, bool thisDevice) {
  return thisDevice || name.empty() ? Loc("manage_devices_this_device") : NameText(name);
}

std::wstring NamesInSentence(const std::optional<urnet::StringList>& names) {
  std::vector<hstring> shown;
  for (const std::string& name : ValuesOf(names)) shown.push_back(NameText(name));
  return InSentence(ListedText(shown));
}

hstring GoAppSeenWords(int64_t seenAtMillis) {
  return seenAtMillis == 0 ? hstring{} : Say("go_app_last_seen", InSentence(AgoText(seenAtMillis)));
}

hstring GoAppUntilWords(int64_t atMillis) {
  return atMillis == 0 ? hstring{} : Say("go_app_until", InSentence(DateTimeText(atMillis)));
}

hstring GoAppErrorsWords(int64_t count) {
  return Say("bot_sessions_group_count", std::wstring(Loc("go_app_errors")), CountIn(count));
}

// ---- what it may do ----

hstring GoAppAreaWords(const std::optional<urnet::SidecarGoAppArea>& area) {
  const std::string id = area ? area->id : std::string();
  if (id == urnet::SidecarGoAppAreaTls) return Loc("go_app_area_tls");
  if (id == urnet::SidecarGoAppAreaEvs) return Loc("go_app_area_evs");
  if (id == urnet::SidecarGoAppAreaMail) return Loc("go_app_area_mail");
  if (id == urnet::SidecarGoAppAreaCalendars) return Loc("go_app_area_calendars");
  if (id == urnet::SidecarGoAppAreaSearch) return Loc("go_app_area_search");
  if (id == urnet::SidecarGoAppAreaFetch) return Loc("go_app_area_fetch");
  if (id == urnet::SidecarGoAppAreaRecord) return Loc("go_app_area_record");
  if (id == urnet::SidecarGoAppAreaDns) return Loc("go_app_area_dns");
  if (id == urnet::SidecarGoAppAreaAgents) return Loc("go_app_area_agents");
  if (id == urnet::SidecarGoAppAreaEnclaves) return Loc("go_app_area_enclaves");
  if (id == urnet::SidecarGoAppAreaModels) return Loc("go_app_area_models");
  if (id == urnet::SidecarGoAppAreaDial) return Loc("go_app_area_dial");
  if (id == urnet::SidecarGoAppAreaInternet) return Loc("go_app_area_internet");
  if (id == urnet::SidecarGoAppAreaListen) return Loc("go_app_area_listen");
  if (id == urnet::SidecarGoAppAreaNet) return Loc("go_app_area_net");
  return Say("go_app_area_other", InSentence(area ? area->name : std::string()));
}

hstring GoAppAccessWords(const std::string& accessId) {
  if (accessId == urnet::SidecarGoAppAccessReadWrite) return Loc("go_app_read_and_write");
  if (accessId == urnet::SidecarGoAppAccessRead) return Loc("calendar_links_read_only");
  if (accessId == urnet::SidecarGoAppAccessAllow) return Loc("hotspot_proxy_allow");
  if (accessId == urnet::SidecarGoAppAccessDeny) return Loc("go_app_dont_allow");
  return NameText(accessId);
}

hstring GoAppPermissionTitle(const urnet::SidecarGoAppPermission& permission) {
  return permission.thing.empty() ? GoAppAreaWords(permission.area) : NameText(permission.thing);
}

// A sentence elsewhere, and in a line of facts one fact of several.
static hstring WithoutFullStop(const hstring& sentence) {
  const std::wstring_view text = sentence;
  return hstring{text.substr(0, text.find_last_not_of(L".\u3002\u0964") + 1)};
}

hstring GoAppPermissionFacts(const urnet::SidecarGoAppPermission& permission) {
  const bool folder = permission.access_id == urnet::SidecarGoAppAccessReadWrite ||
                      permission.access_id == urnet::SidecarGoAppAccessRead;
  const hstring allows = folder                     ? GoAppAccessWords(permission.access_id)
                         : permission.thing.empty() ? hstring{}
                                                    : WithoutFullStop(GoAppAreaWords(permission.area));
  return FactsLine({allows, NameText(permission.device_name), GoAppUntilWords(permission.expires_at_millis)});
}

hstring GoAppAudienceWords(const std::string& audienceId) {
  if (audienceId == urnet::SidecarBridgeAudienceMembers) return Loc("bridge_visitor_members");
  if (audienceId == urnet::SidecarBridgeAudienceDevices) return Loc("bridge_visitor_device");
  if (audienceId == urnet::SidecarBridgeAudienceAccounts) return Loc("bridge_visitor_accounts");
  if (audienceId == urnet::SidecarBridgeAudienceInvited) return Loc("bridge_visitor_invited");
  if (audienceId == urnet::SidecarBridgeAudienceLink) return Loc("bridge_visitor_link");
  if (audienceId == urnet::SidecarBridgeAudiencePublic) return Loc("bridge_visitor_public");
  return NameText(audienceId);
}

hstring GoAppAskWords(const std::string& name, const urnet::SidecarGoAppQuestion& question) {
  if (question.kind_id == urnet::SidecarGoAppAskPublish) {
    return Say("go_app_publish_title", InSentence(PathText(question.host)));
  }
  const std::wstring app = InSentence(name);
  const std::wstring thing = InSentence(question.thing);
  const std::string area = question.area ? question.area->id : std::string();
  if (area == urnet::SidecarGoAppAreaEvs) {
    const auto& answers = ValuesOf(question.access_ids);
    const bool writes = std::ranges::find(answers, std::string(urnet::SidecarGoAppAccessReadWrite)) != answers.end();
    return writes ? Say("go_app_ask_folder_write", app, thing) : Say("go_app_ask_folder_read", app, thing);
  }
  if (area == urnet::SidecarGoAppAreaMail) return Say("go_app_ask_mail", app, thing);
  if (area == urnet::SidecarGoAppAreaDial || area == urnet::SidecarGoAppAreaInternet) {
    return Say("go_app_ask_connect", app, thing);
  }
  if (area == urnet::SidecarGoAppAreaListen) return Say("go_app_ask_listen", app, thing);
  return Say("go_app_ask_thing", app, thing);
}

// ---- what went wrong, and what a build does ----

hstring GoAppProblemWords(const urnet::SidecarGoAppSnapshot& page) {
  if (page.failed_id.empty() || page.error_id == urnet::SidecarGoAppErrorAmount) return {};
  if (page.error_id == urnet::SidecarGoAppErrorChanged) return Loc("go_app_error_changed");
  if (page.error_id == urnet::SidecarGoAppErrorGone) return Loc("go_app_error_gone");
  if (page.error_id == urnet::SidecarGoAppErrorDeviceOffline) return Loc("go_app_error_offline");
  if (page.error_id == urnet::SidecarGoAppErrorNameTaken) return Loc("go_app_error_name");
  if (page.error_id == urnet::SidecarGoAppErrorNotAllowed) return Loc("go_app_error_rules");
  if (page.error_id == urnet::SidecarGoAppErrorNewerApp) return Loc("go_app_error_newer");
  if (page.error_id == urnet::SidecarStaleOffline) return Loc("connected_apps_unconfirmed");
  // this device can't build or run one
  if (page.error_id == urnet::SidecarViewNotBuilt) return Loc("go_app_not_here");
  return FactsLine({Loc("go_app_error_failed"), NameText(page.error_text)});
}

hstring GoAppMakeProblemWords(const urnet::SidecarGoAppMake& make) {
  if (make.error_id.empty()) return {};
  if (make.error_id == urnet::SidecarGoAppErrorFull) return Loc("go_app_new_full");
  if (make.error_id == urnet::SidecarGoAppErrorTeamNotReady) return Loc("go_app_new_team");
  if (make.error_id == urnet::SidecarStaleOffline) return Loc("go_app_new_offline");
  if (make.error_id == urnet::SidecarViewNotBuilt) return Loc("go_app_not_here");
  return FactsLine({Loc("go_app_error_failed"), NameText(make.error_text)});
}

hstring GoCompilerProblemWords(const urnet::SidecarGoCompilerSnapshot& compiler) {
  if (compiler.error_id.empty()) return {};
  if (compiler.error_id == urnet::SidecarGoAppErrorNotAllowed) return Loc("go_app_compiler_busy");
  if (compiler.error_id == urnet::SidecarStaleOffline) return Loc("connected_apps_unconfirmed");
  return FactsLine({Loc("go_app_error_failed"), NameText(compiler.error_text)});
}

hstring GoAppPhaseWords(const urnet::SidecarGoAppBuild& build) {
  if (build.phase_id.empty()) return {};
  if (build.phase_id == urnet::SidecarGoAppPhasePrepare) return Loc("go_app_preparing");
  if (build.phase_id == urnet::SidecarGoAppPhaseTools) return Loc("go_app_tools");
  if (build.phase_id == urnet::SidecarGoAppPhaseModules) {
    return build.total_count == 0 ? Loc("go_app_fetching_some")
                                  : SayCount("go_app_fetching", build.total_count, CountIn(build.total_count));
  }
  return Loc("go_app_compiling");
}

}  // namespace urnw::sidecar::bot
