// The release's skills, one before it is imported and one import, as the previews show
// them. Written here: no account, no daemon and no repository is behind them.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

urnet::SidecarSkillsSnapshot SampleSkills();
// Of which neither read came through.
urnet::SidecarSkillsSnapshot SampleFailedSkills();
// While nobody can get one, and so of a person who has none.
urnet::SidecarSkillsSnapshot SampleSkillsNotYet();
// A search, with how it stands in SkillHub's library: a SidecarRead* value.
urnet::SidecarSkillsSnapshot SampleSkillSearch(const char* libraryState);

urnet::SidecarSkillGetSnapshot SampleSkillGet();
urnet::SidecarSkillGetSnapshot SampleSkillReview();
urnet::SidecarSkillGetSnapshot SampleSkillLink();
urnet::SidecarSkillGetSnapshot SampleSkillFound();
urnet::SidecarSkillGetSnapshot SampleSkillReceipt();
urnet::SidecarSkillGetSnapshot SampleSkillNotYet();
urnet::SidecarSkillGetSnapshot SampleSkillLinkNotYet();

urnet::SidecarSkillImportSnapshot SampleSkillImport();
urnet::SidecarSkillImportSnapshot SampleWarnedImport();
urnet::SidecarSkillImportSnapshot SampleImportPull();
urnet::SidecarSkillImportSnapshot SampleImportRaise();
urnet::SidecarSkillImportSnapshot SampleImportRemoval();
urnet::SidecarSkillImportSnapshot SampleImportUpdate();

}  // namespace urnw::sidecar::bot
