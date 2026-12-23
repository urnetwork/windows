// The words for the ids of the sdk's Support controller
// (sidecar_support_view_controller.go).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <string>

#include "Sidecar/Kit/Kit.h"

namespace urnw::sidecar::support {

using kit::hstring;

// An item's number as support writes it.
hstring NumberText(const std::string& entry);
// "" for a status this build has no words for.
hstring StatusWords(const std::string& status, const std::string& fixedVersion = {});
kit::Tone StatusTone(const std::string& status);
// How a message that isn't the person's own came, "" for theirs.
hstring SenderWords(const std::string& sender);
// Why support takes no messages, "" where nobody closed it: it is not open yet.
hstring ClosedWords(const std::string& reason);
// Why the message wasn't sent. "" for none.
hstring RefusalWords(const std::string& refusal);
// Today, Yesterday, else the date.
hstring DayWords(int64_t atMillis);

}  // namespace urnw::sidecar::support
