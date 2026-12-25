// A message to support that another page wrote for the person.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>

namespace urnw::sidecar::support {

// Set right before Support is opened. Support's page puts it into its field, once, and the
// person reads and sends it there: nothing goes out by itself. It is dropped when that page
// is left before its field was there. UI thread only.
inline std::string& ProposedDraft() {
  static std::string draft;
  return draft;
}

// The field's text with `proposed` under what the person had written already, or the text
// as it is where it says that too.
inline std::string WithProposed(const std::string& text, const std::string& proposed) {
  if (text.find(proposed) != std::string::npos) return text;
  return text.find_first_not_of(" \t\r\n") == std::string::npos ? proposed : text + "\n\n" + proposed;
}

}  // namespace urnw::sidecar::support
