// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/SharedSessionWords.h"

#include <string_view>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/TeamRepositoryWords.h"
#include "Sidecar/Core/SharedSessionWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::account {

using kit::hstring;
using pages::Loc;

namespace {

hstring NoticeText(const urnet::SidecarTeamAgentNotice& notice) {
  if (!notice.error_id.empty()) return SharedSessionError(notice.error_id, notice.answered_on_name);
  const char* done = SharedSessionDoneKey(notice.act_id);
  if (!done) return {};
  // those without a name in them leave it out
  return Say(done, TeammateIn(notice.person_name, {}));
}

}  // namespace

std::wstring TeammateIn(const std::string& personName, const std::string& deviceName) {
  if (!personName.empty()) return InSentence(NameText(personName));
  if (!deviceName.empty()) return InSentence(NameText(deviceName));
  return InSentence(Loc("agent_access_teammate"));
}

std::wstring HarnessIn(const std::string& harnessName) {
  return InSentence(harnessName.empty() ? Loc("agent_access_other_harness") : NameText(harnessName));
}

hstring SessionPlaceText(const std::string& harnessName, const std::string& deviceName) {
  if (harnessName.empty() || deviceName.empty()) return NameText(harnessName.empty() ? deviceName : harnessName);
  return Say("agent_access_on_device", InSentence(NameText(harnessName)), InSentence(NameText(deviceName)));
}

hstring SessionLevelText(const std::string& levelId) {
  const char* key = SessionLevelKey(levelId);
  return key ? Loc(key) : hstring{};
}

hstring SessionAccessText(const std::string& levelId, int64_t untilMillis, const std::string& limitText) {
  return FactsLine({SessionLevelText(levelId), untilMillis == 0 ? hstring{} : AccessEndText(untilMillis),
                    limitText.empty() ? hstring{} : Say("agent_access_up_to", InSentence(limitText))});
}

hstring SharedSessionError(const std::string& errorId, const std::string& answeredOnName) {
  const char* key = SharedSessionErrorKey(errorId, !answeredOnName.empty());
  return key ? Say(key, InSentence(answeredOnName)) : hstring{};
}

void AddSharedSessionNotice(std::vector<kit::Item>& items, const std::optional<urnet::SidecarTeamAgentNotice>& notice,
                            std::function<void()> dismiss) {
  const hstring words = notice ? NoticeText(*notice) : hstring{};
  if (words.empty()) return;
  items.push_back(MessageItem("session-notice", words, kit::Action{.label = Loc("dismiss"), .run = std::move(dismiss)}));
}

hstring QuotedText(const std::string& text) { return hstring{L"\x201C" + std::wstring{NameText(text)} + L"\x201D"}; }

}  // namespace urnw::sidecar::account
