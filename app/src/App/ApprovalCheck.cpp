// SPDX-License-Identifier: MPL-2.0
// Built without the precompiled header (App.vcxproj): plain Win32, no WinRT.
#include "ApprovalCheck.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>

#include <nlohmann/json.hpp>
#include <urnetwork_sdk.h>

#include "ApprovalDescriptor.h"
#include "Config.h"
#include "Log.h"
#include "Version.h"

#pragma comment(lib, "advapi32.lib")

namespace urnw {
namespace {

// The one answer of this run. Written by the worker thread, read from the UI thread.
std::atomic<int> g_state{static_cast<int>(ApprovalPage::NotChecked)};
// The contract versions the page listed (ApprovalDescriptor.h, Listing): written before g_state says Live, so a reader that
// sees Live sees them.
std::atomic<std::uint32_t> g_contracts{0};

// The closed word of a fetch that did not get the descriptor (the sdk's ApprovalPageFetch outcomes), as one of the
// static words Probe returns. An outcome this build doesn't know reads as no-connection.
std::string_view FetchWord(const std::string& outcome) {
  for (const std::string_view word : {"bad-url", "no-connection", "too-slow", "bad-status", "unreadable"}) {
    if (outcome == word) return word;
  }
  return "no-connection";
}

// "offered", or the closed word for why the page is not offered. Nothing about the
// response is in the word, let alone the response. `listed` is the versions the page
// lists (bit n for version n) when it is offered, and the caller reads it only then.
//
// The descriptor is fetched by the sdk over Go's TLS (FetchApprovalPageDescriptor), with
// the rules WinHTTP was given: no redirect followed, no cookie or credential, the app's
// user agent, Accept application/json, and one budget for the whole exchange. WinHTTP's
// Schannel has no TLS 1.3 on Windows 10, and the page's name is to be TLS 1.3 only.
std::string_view Probe(std::uint32_t& listed) {
  const std::string userAgent = std::string("URnetwork-Windows/") + version::kString;
  char* fetchJson = urnet_fetch_approval_page_descriptor(config::kApprovalDescriptorUrl, userAgent.c_str(),
                                                         static_cast<std::int64_t>(approval::kCheckBudget.count()),
                                                         static_cast<std::int64_t>(approval::kMaxDescriptorBytes));
  if (!fetchJson) return "no-connection";
  std::string outcome;
  std::string contentType;
  std::string body;
  try {
    const nlohmann::json fetch = nlohmann::json::parse(fetchJson);
    outcome = fetch.value("Outcome", std::string());
    contentType = fetch.value("ContentType", std::string());
    body = fetch.value("Body", std::string());
  } catch (const nlohmann::json::exception&) {
    outcome.clear();
  }
  urnet_free_string(fetchJson);
  if (outcome != "fetched") return FetchWord(outcome);

  const approval::Listing answer = approval::ReadDescriptor(contentType, body);
  listed = answer.contracts;
  return approval::ToString(answer.verdict);
}

void Run() {
  std::uint32_t listed = 0;
  const std::string_view word = Probe(listed);
  const bool live = word == approval::ToString(approval::DescriptorVerdict::Offered);
  // success and failure alike are kept for the run: nothing asks again
  g_contracts.store(live ? listed : 0U, std::memory_order_release);
  g_state.store(static_cast<int>(live ? ApprovalPage::Live : ApprovalPage::Down), std::memory_order_release);
  LogInfo("approval: the page check: {}", word);
}

}  // namespace

bool ProcessIsElevated() {
  HANDLE token = nullptr;
  if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token)) return true;
  TOKEN_ELEVATION elevation{};
  DWORD size = 0;
  const bool read = ::GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size) != FALSE;
  ::CloseHandle(token);
  return !read || elevation.TokenIsElevated != 0;
}

void StartApprovalPageCheck() {
  int expected = static_cast<int>(ApprovalPage::NotChecked);
  if (!g_state.compare_exchange_strong(expected, static_cast<int>(ApprovalPage::Checking))) return;
  try {
    std::thread(Run).detach();
  } catch (const std::system_error&) {
    g_state.store(static_cast<int>(ApprovalPage::Down), std::memory_order_release);
    LogWarn("approval: the page check could not start");
  }
}

ApprovalPage ApprovalPageState() {
  return static_cast<ApprovalPage>(g_state.load(std::memory_order_acquire));
}

bool ApprovalPageLists(std::int64_t contract) {
  if (ApprovalPageState() != ApprovalPage::Live) return false;
  approval::Listing answer;
  answer.contracts = g_contracts.load(std::memory_order_acquire);
  return answer.Lists(contract);
}

}  // namespace urnw
