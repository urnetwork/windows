// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/ArchiveParts.h"

#include <algorithm>
#include <utility>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Programs/DiffParts.h"
#include "Sidecar/Areas/Programs/ProgramRules.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

// of a file's id and a session's, enough to tell two apart
constexpr size_t kIdLength = 12;

hstring OnOff(bool on) { return on ? Loc("on") : Loc("off"); }

// What the core counted. A kind this build has no word for keeps the core's own.
hstring CountWord(const std::string& kind) {
  if (kind == "agents") return Loc("bot_agents_title");
  if (kind == "edges") return Loc("connections");
  if (kind == "inputs") return Loc("programs_inputs");
  if (kind == "sessions") return Loc("bot_sessions_title");
  if (kind == "files") return Loc("templates_new_files");
  if (kind == "binary files") return Loc("programs_unread_files");
  if (kind == "messages") return Loc("programs_count_messages");
  if (kind == "untrusted") return Loc("programs_count_untrusted");
  if (kind == "omitted") return Loc("programs_count_omitted");
  if (kind == "private runs") return Loc("programs_count_private");
  if (kind == "outside mail") return Loc("programs_count_mail");
  if (kind == "calendar events") return Loc("programs_count_calendar");
  if (kind == "fetched pages") return Loc("programs_count_pages");
  if (kind == "file reads") return Loc("programs_count_reads");
  if (kind == "web searches") return Loc("programs_count_searches");
  if (kind == "connected services") return Loc("settings_connected_services");
  return NameText(kind);
}

}  // namespace

void AddEditorTerms(std::vector<kit::Item>& items, const urnet::SidecarProgramEditorTerms& terms) {
  items.push_back({.key = "editor",
                   .part = kit::Group{{{.key = "goal", .title = Loc("programs_goal"), .supporting = NameText(terms.goal)},
                                       {.key = "model",
                                        .title = Loc("bot_run_models_title"),
                                        .end = kit::End::Value(NameText(terms.model))},
                                       {.key = "history",
                                        .title = Loc("programs_allow_history"),
                                        .end = kit::End::Value(OnOff(terms.allow_history))}}}});
}

std::string AskedOf(const urnet::SidecarProgramProposal& proposal) {
  std::string asked = proposal.name + "\n" + proposal.description + "\n" + proposal.goal + "\n" + proposal.model;
  for (const auto& agent : ValuesOf(proposal.agents)) {
    asked += "\n" + agent.name + "\n" + agent.role + "\n" + agent.model + "\n" + agent.profile + "\n" +
             (agent.left_out ? "-" : "+") + agent.instructions;
  }
  for (const auto& edge : ValuesOf(proposal.edges)) {
    asked += "\n" + edge.from + (edge.launches ? " > " : " - ") + edge.to;
  }
  return asked;
}

void AddProposal(std::vector<kit::Item>& items, const urnet::SidecarProgramProposal& proposal, bool open,
                 const ProposalActs& acts) {
  const bool changes = open && !proposal.accepted;
  if (proposal.untrusted) items.push_back({.key = "untrusted", .part = kit::Note{Loc("bot_run_untrusted_text")}});
  items.push_back({.key = "proposal",
                   .part = kit::Group{{{.key = "proposal",
                                        .title = NameText(proposal.name),
                                        .whole = true,
                                        .supporting = FactsLine({NameText(proposal.description), NameText(proposal.goal),
                                                                 NameText(proposal.model)})}}}});
  items.push_back({.key = "agents-title", .part = kit::SectionTitle{Loc("bot_agents_title")}});
  for (const auto& agent : ValuesOf(proposal.agents)) {
    const std::string at = "agent:" + agent.name;
    std::vector<hstring> facts{NameText(agent.role), NameText(agent.model), NameText(agent.profile)};
    for (const auto& edge : ValuesOf(proposal.edges)) {
      if (edge.from != agent.name) continue;
      facts.push_back(edge.launches ? Say("programs_node_launches", InSentence(edge.to))
                                    : Say("programs_node_messages", InSentence(edge.to)));
    }
    facts.push_back(CountOf("programs_hidden_characters", agent.hidden_count));
    kit::Group group{{{.key = at, .title = NameText(agent.name), .whole = true, .supporting = FactsLine(facts)}}};
    if (agent.left_out) {
      group.rows.front().end = kit::End::Value(Loc("programs_left_out"));
    } else if (changes) {
      group.rows.front().end =
          kit::End::Act({.label = Loc("programs_edit"), .run = [edit = acts.edit, name = agent.name] { edit(name); }});
    }
    if (agent.needs_plan) {
      group.rows.push_back(
          {.key = at + "-plan",
           .title = Say("programs_choose_plan_model", InSentence(agent.model), InSentence(agent.name), InSentence(proposal.name)),
           .whole = true,
           .end = kit::End::Switch(agent.plan_accepted,
                                   [accept = acts.acceptPlan, name = agent.name](bool on) { accept(name, on); }),
           .enabled = changes});
    }
    items.push_back({.key = at, .part = std::move(group)});
    // what changed, or all of it for one whose words are new
    if (agent.diff) {
      items.push_back(DiffItem(at + "-text", *agent.diff));
    } else if (!agent.left_out && !agent.instructions.empty()) {
      items.push_back(CodeItem(at + "-text", agent.instructions));
    }
  }
  // the history that the model named goes only where it is chosen, once this is accepted
  if (!proposal.accepted || ValuesOf(proposal.citations).empty()) return;
  kit::Group group;
  for (const auto& citation : ValuesOf(proposal.citations)) {
    group.rows.push_back({.key = "citation:" + citation.key,
                          .title = NameText(citation.agent),
                          .whole = true,
                          .supporting = LeftToRight(std::wstring{winrt::to_hstring(citation.key.substr(0, kIdLength))}),
                          .end = kit::End::Switch(citation.included,
                                                  [choose = acts.citation, key = citation.key](bool on) { choose(key, on); }),
                          .enabled = open});
  }
  items.push_back({.key = "history-title", .part = kit::SectionTitle{Loc("epoch_history")}});
  items.push_back({.key = "history", .part = std::move(group)});
}

hstring AudienceWords(LinkFor audience) {
  if (audience == LinkFor::Unsaid) return {};
  return audience == LinkFor::Team ? Loc("your_network") : Loc("bridge_visitor_accounts");
}

hstring AnswersWords(const urnet::SidecarProgramContents& contents) {
  const std::string& warning = contents.warning;
  const hstring answers = warning.empty()                               ? hstring{}
                          : warning == urnet::SidecarShareNoneAlwaysOn ? Loc("programs_share_not_always")
                          : warning == urnet::SidecarShareNone         ? Loc("programs_share_none")
                                                                       : Loc("programs_share_unproved");
  return FactsLine({answers, contents.until_indexer ? Loc("programs_share_until_indexer") : hstring{}});
}

void AddAudience(std::vector<kit::Item>& items, const urnet::SidecarProgramContents& contents) {
  const LinkFor audience = LinkForOf(contents.audience);
  if (audience == LinkFor::Unsaid) return;
  items.push_back({.key = "audience",
                   .part = kit::Group{{{.key = "audience",
                                        .title = Loc("programs_audience"),
                                        .supporting = AnswersWords(contents),
                                        .end = kit::End::Value(AudienceWords(audience))}}}});
}

void AddContents(std::vector<kit::Item>& items, const urnet::SidecarProgramContents& contents, bool history,
                 const std::function<void(const std::string&, bool)>& binary) {
  const auto titled = [&items](const char* at, const hstring& title, kit::Group group) {
    if (group.rows.empty()) return;
    items.push_back({.key = std::string(at) + "-title", .part = kit::SectionTitle{title}});
    items.push_back({.key = at, .part = std::move(group)});
  };

  kit::Group what{{{.key = "name",
                    .title = NameText(contents.name),
                    .whole = true,
                    .supporting = FactsLine({NameText(contents.description), NameText(contents.goal)})}}};
  for (const auto& kind : ValuesOf(contents.counts)) {
    what.rows.push_back(
        {.key = "count:" + kind.id, .title = CountWord(kind.id), .end = kit::End::Value(hstring{CountIn(kind.count)})});
  }
  if (history) {
    what.rows.push_back({.key = "history", .title = Loc("epoch_history"), .end = kit::End::Value(OnOff(contents.history))});
  }
  if (contents.byte_count != 0) {
    what.rows.push_back(
        {.key = "size", .title = Loc("programs_size"), .end = kit::End::Value(SizeText(contents.byte_count))});
  }
  items.push_back({.key = "what", .part = std::move(what)});

  kit::Group agents;
  for (const auto& agent : ValuesOf(contents.agents)) {
    agents.rows.push_back({.key = "agent:" + agent.name,
                           .title = NameText(agent.name),
                           .whole = true,
                           .end = kit::End::Value(NameText(agent.model))});
  }
  titled("agents", Loc("bot_agents_title"), std::move(agents));

  kit::Group removed;
  if (contents.removed_count != 0) {
    for (const auto& rule : ValuesOf(contents.removed)) {
      removed.rows.push_back({.key = "removed:" + rule.id,
                              .title = NameText(rule.id),
                              .whole = true,
                              .end = kit::End::Value(hstring{CountIn(rule.count)})});
    }
  }
  titled("removed", Loc("programs_removed"), std::move(removed));

  kit::Group files;
  for (const auto& file : ValuesOf(contents.binary)) {
    files.rows.push_back({.key = "file:" + file.key,
                          .title = FactsLine({NameText(file.type), SizeText(file.byte_count)}),
                          .whole = true,
                          .supporting = LeftToRight(std::wstring{winrt::to_hstring(file.key.substr(0, kIdLength))}),
                          .end = kit::End::Switch(file.included,
                                                  [binary, key = file.key](bool on) {
                                                    if (binary) binary(key, on);
                                                  }),
                          .enabled = static_cast<bool>(binary)});
  }
  titled("files", Loc("programs_unread_files"), std::move(files));

  kit::Group servers;
  for (const auto& server : ValuesOf(contents.servers)) {
    servers.rows.push_back({.key = "server:" + server.key,
                            .title = NameText(server.name.empty() ? server.key.substr(0, kIdLength) : server.name),
                            .whole = true,
                            .supporting = server.enclave ? Loc("programs_place_enclave") : hstring{}});
  }
  titled("servers", Loc("programs_served_by"), std::move(servers));

  // what the approval will say, in the core's words
  kit::Group lines;
  std::vector<std::string> said;
  for (const std::string& line : ValuesOf(contents.lines)) {
    if (std::find(said.begin(), said.end(), line) != said.end()) continue;
    said.push_back(line);
    lines.rows.push_back({.key = "line-" + std::to_string(said.size()), .title = NameText(line), .whole = true});
  }
  titled("lines", Loc("programs_approval_says"), std::move(lines));
}

}  // namespace urnw::sidecar::bot
