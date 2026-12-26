// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Account/TeamRepositoryWords.h"

#include <utility>

#include "PageContext.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Core/RepositoryWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::account {

using kit::hstring;
using pages::Loc;

namespace {

hstring NoticeText(const urnet::SidecarTeamProjectNotice& notice) {
  if (!notice.error_id.empty()) return TeamRepositoryError(notice.error_id, notice.answered_on_name);
  const char* done = TeamRepositoryDoneKey(notice.act_id);
  if (!done) return {};
  if (notice.act_id == urnet::SidecarTeamProjectActEnd) return Say(done, InSentence(PersonName(notice.person_name)));
  if (notice.act_id == urnet::SidecarTeamProjectActAsk) {
    return bot::Paragraphs({Loc(done), AnsweredOnText(notice.answered_on_name)});
  }
  return Loc(done);
}

}  // namespace

hstring SharedAccessText(const std::string& accessId) {
  const char* key = SharedAccessKey(accessId);
  return key ? Loc(key) : hstring{};
}

hstring AccessEndText(int64_t untilMillis) {
  return untilMillis == 0 ? Loc("approvals_lasting_no_end")
                          : Say("bot_thr_until", InSentence(DateTimeText(untilMillis)));
}

hstring AccessHoursText(int64_t hours) {
  const char* key = AccessHoursKey(hours);
  return key ? Loc(key) : bot::MinutesText(hours * 60);
}

hstring AnsweredOnText(const std::string& deviceName) {
  return deviceName.empty() ? hstring{} : Say("repo_access_answered_on", InSentence(deviceName));
}

hstring OneDeviceText(const std::string& deviceName) {
  return Say("repo_access_one_device",
             InSentence(deviceName.empty() ? Loc("remote_harnesses_unnamed") : NameText(deviceName)));
}

hstring TeamRepositoryError(const std::string& errorId, const std::string& answeredOnName) {
  const char* key = TeamRepositoryErrorKey(errorId, !answeredOnName.empty());
  return key ? Say(key, InSentence(answeredOnName)) : hstring{};
}

void AddTeamRepositoryNotice(std::vector<kit::Item>& items,
                             const std::optional<urnet::SidecarTeamProjectNotice>& notice,
                             std::function<void()> dismiss) {
  const hstring words = notice ? NoticeText(*notice) : hstring{};
  if (words.empty()) return;
  items.push_back(
      MessageItem("repository-notice", words, kit::Action{.label = Loc("dismiss"), .run = std::move(dismiss)}));
}

}  // namespace urnw::sidecar::account
