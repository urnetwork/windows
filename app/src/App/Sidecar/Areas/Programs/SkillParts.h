// Words and parts that the pages of skills share: what an import does now, what one costs,
// its commands, its licences, the values it runs with, and what a value is called.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Areas/Bot/BotWords.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// "$0.12 an hour"
hstring PerHourText(int64_t nanoUsd);
// Where an import stands, by its SidecarSkillPhase* id.
hstring PhaseWords(const std::string& phase);
// One of the person's imports, which opens its page.
kit::Row ImportRow(const urnet::SidecarSkillImport& import, std::function<void()> press);
// The name of a value a person can type or an update can change.
hstring SkillFieldWords(const std::string& key);
// What a source calls its parts: "Skills", "Hooks".
hstring ItemKindWords(const std::string& kind);
// Which version of which source a yes is to, whatever the person sets on it.
std::string AskedOf(const std::optional<urnet::SidecarSkillPreview>& preview);
// A source, its ref and its version, whole.
kit::Row SourceRow(const urnet::SidecarSkillValues& values);

// Names with a text each, all of it another's. Nothing for none.
void AddSkillFacts(std::vector<kit::Item>& items, const std::string& key, const hstring& title,
                   const std::optional<urnet::SidecarSkillFactList>& facts);
// Each licence with what it asks to be shown, whole.
void AddLicences(std::vector<kit::Item>& items, const std::optional<urnet::SidecarSkillLicenceList>& licences);
// What it runs with, and what each part costs: the machine by the hour, the model by the
// token, and the most a month.
kit::Group ValuesOfPreview(const urnet::SidecarSkillPreview& preview);
kit::Row SitesRow(const urnet::SidecarSkillValues& values);
void AddOffer(std::vector<kit::Item>& items, const urnet::SidecarSkillPreview& preview);
// The sites its setup loads from, each with why, and what the source says of itself.
void AddSetup(std::vector<kit::Item>& items, const urnet::SidecarSkillPreview& preview);
// What an import can reach, whole.
void AddReach(std::vector<kit::Item>& items, const std::optional<urnet::SidecarDisclosureText>& reach);

}  // namespace urnw::sidecar::bot
