// What a template would do in a repository, whole: what stops it, what the person
// accepts by itself, its checks, each file, its instructions, where and when it runs, and
// every amount the approval allows. And what came of installing it.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Sidecar/Areas/Bot/ReviewParts.h"
#include "Sidecar/Kit/Kit.h"
#include "Sidecar/Shell/Parts.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

struct PlanActs {
  // each opens a sheet
  std::function<void(const std::string& check)> openCheck;
  std::function<void(const std::string& file)> openFile;
  std::function<void()> openInstructions;
  // turns the model that drafts on or off, unset where one is needed, and picks another
  std::function<void(bool on)> drafts;
  std::function<void()> draftModel;
  std::function<void()> reviewer;
};
void AddTemplatePlan(std::vector<kit::Item>& items, const urnet::SidecarTemplatePlan& plan, const std::string& change,
                     const urnet::SidecarReview& review, const ReviewActs& asks, const PlanActs& acts);

// Whether a template has a model that drafts changes to the rules.
bool HasDrafts(const urnet::SidecarTemplatePlan& plan, const std::string& change);
bool HasDrafts(const urnet::SidecarTemplateForm& form);
// The switch, and under it the model while it is on. Without a switch, the model alone.
void AddDraftRows(kit::Group& group, const std::string& model, const std::string& label, bool open, const PlanActs& acts);

// A check's key in this plan, for its sheet.
std::string KeyOf(const urnet::SidecarTemplateCheck& check);
SheetParts CheckSheet(const urnet::SidecarTemplateCheck& check);
SheetParts TemplateFileSheet(const urnet::SidecarTemplateFileText& file);

void AddTemplateReceipt(std::vector<kit::Item>& items, const urnet::SidecarTemplateReceipt& receipt);

}  // namespace urnw::sidecar::bot
