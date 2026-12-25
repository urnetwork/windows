// What the steps of an export and of a share show: the model that makes a smaller
// program, what it wrote, and all of what leaves.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "Sidecar/Areas/Programs/ProgramRules.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// What the model that makes the smaller one is sent.
void AddEditorTerms(std::vector<kit::Item>& items, const urnet::SidecarProgramEditorTerms& terms);

struct ProposalActs {
  std::function<void(const std::string& agent)> edit;
  std::function<void(const std::string& agent, bool accepted)> acceptPlan;
  std::function<void(const std::string& key, bool included)> citation;
};
// A smaller program as a model wrote it: each agent with what changed in its words, or all
// of them. `open` off: a decision on it is on its way.
// What is accepted with it, by its words: a proposal that says something else is read again.
std::string AskedOf(const urnet::SidecarProgramProposal& proposal);
void AddProposal(std::vector<kit::Item>& items, const urnet::SidecarProgramProposal& proposal, bool open,
                 const ProposalActs& acts);

// All of what leaves. `history` off: a switch above says it. `binary` chooses a file that
// no scan can read, empty where nothing can be chosen now.
void AddContents(std::vector<kit::Item>& items, const urnet::SidecarProgramContents& contents, bool history,
                 const std::function<void(const std::string& key, bool included)>& binary);
// Whom a link is for, "" where this build has no word for it.
kit::hstring AudienceWords(LinkFor audience);
// Whether anything answers the link.
kit::hstring AnswersWords(const urnet::SidecarProgramContents& contents);
// Who can open the link, and whether anything answers it.
void AddAudience(std::vector<kit::Item>& items, const urnet::SidecarProgramContents& contents);

}  // namespace urnw::sidecar::bot
