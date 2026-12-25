// The templates, the plan of one, its checks and its report as the previews show them.
// Written here: no account, no daemon and no repository is behind them.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

urnet::SidecarTemplatesSnapshot SampleTemplates();
urnet::SidecarTemplatesSnapshot SampleTemplateForm();
urnet::SidecarTemplatesSnapshot SampleTemplatePlan();
// With one file's lines open.
urnet::SidecarTemplatesSnapshot SampleTemplateFile();
// That has no enclave to run on.
urnet::SidecarTemplatesSnapshot SampleBlockedPlan();
urnet::SidecarTemplatesSnapshot SampleTemplateReceipt();
urnet::SidecarTemplatesSnapshot SampleTemplateUpdate();
urnet::SidecarTemplatesSnapshot SampleTemplateDrafts();
// While nobody can install one.
urnet::SidecarTemplatesSnapshot SampleTemplateNotYet();
// the eval suite, which writes a first skill for a library
urnet::SidecarTemplatesSnapshot SampleTeachForm();
urnet::SidecarTemplatesSnapshot SampleTeachPlan();
urnet::SidecarTemplatesSnapshot SampleTeachTooFew();

urnet::SidecarTemplateResultsSnapshot SampleTemplateChecks();
urnet::SidecarTemplateResultsSnapshot SampleNoChecks();
urnet::SidecarTemplateResultsSnapshot SampleTemplateReport();
// a skill that few of its runs opened
urnet::SidecarTemplateResultsSnapshot SampleSkillReport();
// `state` is a SidecarTemplateTeach* value
urnet::SidecarTemplateResultsSnapshot SampleLibraryReport(const char* state);

}  // namespace urnw::sidecar::bot
