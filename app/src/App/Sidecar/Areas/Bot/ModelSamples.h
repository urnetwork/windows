// Models to look at with no account: made-up ones, the same as in Android's pictures.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

// T4: a list, all of it, what a search found, and the read that failed.
urnet::SidecarModelPickerSnapshot SampleModels();
urnet::SidecarModelPickerSnapshot SampleModelsAll();
urnet::SidecarModelPickerSnapshot SampleModelsFound();
urnet::SidecarModelPickerSnapshot SampleModelsFailed();
urnet::SidecarModelPickerSnapshot SampleModelsLocalNone();
// a person who has no model, and each way to one
urnet::SidecarNoModel SampleNoModel();
urnet::SidecarModelPickerSnapshot SampleModelsNoModel();
// T48: a pair with its figures, and this device's own model with its file
urnet::SidecarModelPickerSnapshot SampleModelsCombination();
urnet::SidecarModelPickerSnapshot SampleModelsOwn();
// what a pick's companies are told
urnet::SidecarModelPickerSnapshot SampleModelsConfirm();

// T49, with the allowed models, and with what Reset picks
urnet::SidecarModelSettingsSnapshot SampleModelSettings();
urnet::SidecarModelSettingsSnapshot SampleModelsAllowed();
urnet::SidecarModelSettingsSnapshot SampleModelsReset();

// T86, accepted and with every tier on
urnet::SidecarModelTiersSnapshot SampleTiers();

}  // namespace urnw::sidecar::bot
