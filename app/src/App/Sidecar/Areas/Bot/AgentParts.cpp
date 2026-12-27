// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/AgentParts.h"

#include <utility>

namespace urnw::sidecar::bot {

namespace {

void AddMessage(std::vector<kit::Item>& items, const std::string& key, const hstring& sender, bool verified,
                int64_t atMillis, const std::string& text, bool withheld) {
  const hstring who = FactsLine({sender, UnverifiedWords(verified), AgoText(atMillis)});
  items.push_back({.key = key + "-sender", .part = kit::SectionTitle{who}});
  items.push_back({.key = key, .part = kit::Words{MessageWords(text, withheld)}});
}

}  // namespace

hstring AgentStateWords(const std::string& state, bool retired, bool stopped) {
  if (retired) return Loc("bot_agent_retired");
  if (stopped && state == urnet::SidecarAgentStateIdle) return Loc("bot_run_stopped");
  if (state == urnet::SidecarAgentStateWorking) return Loc("bot_agent_status_working");
  if (state == urnet::SidecarAgentStateWaiting) return Loc("bot_agent_status_waiting");
  if (state == urnet::SidecarAgentStateIdle) return Loc("bot_agent_status_idle");
  if (state == urnet::SidecarAgentStateBlocked) return Loc("bot_agent_status_blocked");
  if (state == urnet::SidecarAgentStateOffline) return Loc("bot_agent_status_offline");
  return Loc("bot_agent_status_unknown");
}

kit::Dot AgentDot(const std::string& state, bool retired) {
  if (retired) return kit::Dot::Idle;
  if (state == urnet::SidecarAgentStateWorking) return kit::Dot::Working;
  if (state == urnet::SidecarAgentStateWaiting) return kit::Dot::Waiting;
  if (state == urnet::SidecarAgentStateBlocked) return kit::Dot::Caution;
  if (state == urnet::SidecarAgentStateOffline) return kit::Dot::Offline;
  return kit::Dot::Idle;
}

kit::End AgentStatus(const std::string& state, bool retired, bool stopped) {
  return kit::End::Status(AgentDot(state, retired), AgentStateWords(state, retired, stopped));
}

hstring UnverifiedWords(bool verified) { return verified ? hstring{} : Loc("bot_agents_unverified"); }

hstring NamesText(const std::optional<urnet::StringList>& names) {
  std::wstring line;
  for (const std::string& name : ValuesOf(names)) {
    if (!line.empty()) line += L", ";
    line += InSentence(name);
  }
  return hstring{line};
}

hstring SenderWords(const urnet::SidecarFeedRow& row) {
  return row.person ? Loc("bot_agents_you") : NameText(row.agent_name);
}
hstring SenderWords(const urnet::SidecarFeedReply& reply) {
  return reply.person ? Loc("bot_agents_you") : NameText(reply.agent_name);
}

hstring MessageWords(const std::string& text, bool withheld) {
  return withheld ? Loc("bot_agents_message_withheld") : NameText(text);
}

hstring ThreadFacts(const urnet::SidecarFeedRow& row) {
  hstring to = NamesText(row.to_names);
  if (to.empty()) to = row.person ? Loc("bot_agents_all_agents") : Loc("bot_agents_you");
  return FactsLine({Say("bot_agents_goes_to", InSentence(to)), row.closed ? Loc("bot_agents_closed") : hstring{},
                    UnverifiedWords(row.verified)});
}

SheetParts ThreadSheet(const urnet::SidecarFeedRow& thread) {
  SheetParts sheet{.title = Loc("bot_agent_thread")};
  sheet.items.push_back({.key = "facts", .part = kit::Note{ThreadFacts(thread)}});
  AddMessage(sheet.items, "first", SenderWords(thread), thread.verified, thread.at_millis, thread.text,
             thread.withheld);
  const std::vector<urnet::SidecarFeedReply>& replies = ValuesOf(thread.replies);
  // the replies between the first message and these are not read here
  const int64_t unread = thread.reply_count - static_cast<int64_t>(replies.size());
  if (0 < unread) sheet.items.push_back({.key = "more", .part = kit::Note{CountOf("bot_agents_more_replies", unread)}});
  for (const auto& reply : replies) {
    AddMessage(sheet.items, "reply-" + reply.key, SenderWords(reply), reply.verified, reply.at_millis, reply.text,
               reply.withheld);
  }
  return sheet;
}

}  // namespace urnw::sidecar::bot
