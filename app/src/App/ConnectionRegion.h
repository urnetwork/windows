// The connection region (code name: ingress country): where the user says they
// connect from, which picks the resolvers the app looks URnetwork's own names
// (api, connect, extender) up through. It is a value of the active network
// space (sdk control_doh_ui.go NetworkSpace.Get/SetIngressCountryCode), local
// only, never sent to the server, and applies in place from the next lookup.
// It is separate from the tunnel's (egress) DNS settings: changing one never
// changes the other.
//
// Three doors read and write the same stored value through SdkHost: the login
// screen's optional "Connecting from" control, the "Connection region" picker
// at the top of the DNS editor, and the "Can't reach URnetwork" prompt that a
// network-level failure to reach the platform raises. None of them ever picks
// a region by itself.
//
// Everything here is pure and runs off-Windows
// (tools/connection-region-tests.cpp): the picker's rows, the stored value a
// selection writes and the resolver summary. Which failures raise the
// can't-reach prompt is the sdk's rule (see the end of this file).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <cctype>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace urnw::connection_region {

// store keys (localizations keys/, generated into Strings/*/Resources.resw)
inline constexpr std::string_view kTitleKey = "connection_region";
inline constexpr std::string_view kDescriptionKey = "connection_region_description";
inline constexpr std::string_view kConnectingFromKey = "connecting_from";
inline constexpr std::string_view kUndisclosedKey = "connection_region_undisclosed";
inline constexpr std::string_view kCantReachKey = "cant_reach_urnetwork_choose_region";
inline constexpr std::string_view kPickerTitleKey = "where_are_you_connecting_from";
inline constexpr std::string_view kEncryptedResolversKey = "connection_region_encrypted_resolvers";
inline constexpr std::string_view kDefaultResolversKey = "connection_region_default_resolvers";
inline constexpr std::string_view kFallbackResolversKey = "connection_region_fallback_resolvers";
inline constexpr std::string_view kTrafficDnsKey = "traffic_dns";

// "Other / Undisclosed" is stored as no region.
inline constexpr std::string_view kUndisclosed = "";

inline std::string Lower(std::string_view code) {
  std::string out(code);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

// The value a selection stores: the row's code, lower case; Undisclosed is "".
inline std::string StoredValueForSelection(std::string_view code) { return Lower(code); }

struct Row {
  std::string code;   // "" for Other / Undisclosed
  std::wstring label;
};

// A region's name in the picker: `nameOf` its code, the platform's localized
// country name (the app passes Windows.Globalization.GeographicRegion), or the
// upper-case code when the platform has none.
inline std::wstring RegionRowLabel(const std::string& code,
                                   const std::function<std::wstring(const std::string&)>& nameOf) {
  std::wstring label = nameOf ? nameOf(code) : std::wstring{};
  if (label.empty()) {
    for (char c : code) label.push_back(static_cast<wchar_t>(std::toupper(static_cast<unsigned char>(c))));
  }
  return label;
}

// The picker's rows in the sdk's order (sdk ConnectionRegionOrder over the
// regions with a recommendation, IngressCountryCodes, and their RegionRowLabel
// names): Other / Undisclosed first, then the regions by name, collated for
// the app's language. Other / Undisclosed leads even when the sdk answered
// nothing; a repeated or empty code is listed once / not at all.
inline std::vector<Row> PickerRows(const std::vector<std::string>& sdkOrder,
                                   const std::wstring& undisclosedLabel,
                                   const std::function<std::wstring(const std::string&)>& nameOf) {
  std::vector<Row> rows;
  rows.push_back({std::string(kUndisclosed), undisclosedLabel});
  for (const auto& raw : sdkOrder) {
    std::string code = Lower(raw);
    if (code.empty()) continue;
    if (std::any_of(rows.begin(), rows.end(),
                    [&code](const Row& row) { return row.code == code; })) {
      continue;
    }
    std::wstring label = RegionRowLabel(code, nameOf);
    rows.push_back({std::move(code), std::move(label)});
  }
  return rows;
}

// The name the location list shows for a location (support inbox 8621). A
// country reads in the app's language: `nameOf` its code, the platform's name
// the picker rows use, so the list and the picker name a country alike. The
// server's name stays the fallback, for a code the platform does not name
// (`nameOf` answers "") and for every region, city, group and device, which
// the platform cannot name.
inline std::wstring LocationDisplayName(bool isCountry, std::string_view countryCode,
                                        const std::wstring& serverName,
                                        const std::function<std::wstring(const std::string&)>& nameOf) {
  if (!isCountry || countryCode.size() != 2 || !nameOf) return serverName;
  std::wstring name = nameOf(Lower(countryCode));
  return name.empty() ? serverName : name;
}

// The row a stored value selects; a value the picker does not list (a region
// whose recommendation a later sdk dropped) shows as Other / Undisclosed, row 0.
inline size_t SelectedRow(const std::vector<Row>& rows, std::string_view stored) {
  const std::string code = Lower(stored);
  for (size_t i = 0; i < rows.size(); ++i) {
    if (rows[i].code == code) return i;
  }
  return 0;
}

// What the picker says a selection resolves through: the encrypted (DoH)
// servers tried ahead of the defaults, and the unencrypted last resort for
// URnetwork names only. Neither -> "Default resolvers".
struct ResolverSummary {
  std::vector<std::string> encrypted;
  std::vector<std::string> fallback;
  bool Defaults() const { return encrypted.empty() && fallback.empty(); }
};

// The region store the doors share: SdkHost in the app, a fake in the tests.
// Get answers the stored code ("" undisclosed); Set stores and answers what
// was stored (an unknown code stores ""). SdkHost answers std::optional, empty
// when the call could not run.
template <class Store>
class RegionSelection {
 public:
  explicit RegionSelection(Store& store) : store_(store) {}
  auto Current() const { return store_.GetIngressCountryCode(); }
  auto Select(const Row& row) {
    return store_.SetIngressCountryCode(StoredValueForSelection(row.code));
  }

 private:
  Store& store_;
};

// Which failures mean URnetwork could not be reached is the sdk's one rule for
// every app (sdk cant_reach.go; support inbox 7956, 7973): a failed call's
// text (urnet::isCantReachError, which MainWindow::NoteReachFailure asks),
// and, signed in, the connect window's diagnosis turning to the platform being
// unreachable (urnet::cantReachOnStall, which ConnectPage asks on each stats
// snapshot). The apps used to keep a list of failure texts each, and the
// lists drifted. The prompt only opens the picker; it never changes the
// region.

// When the prompt is over. A prompt that the window's diagnosis raised goes when
// the diagnosis turns to anything else, which the end of the connection does too
// (Android's CantReachPrompt has the same rule). Any prompt goes once URnetwork
// was reached: a sign-in landed (MainWindow::ApplyAuthState), or a connection
// turned connected with its window's diagnosis not the platform being
// unreachable. It stayed open over a working connection, and hid the slow
// internet pill, until it was closed by hand.
class PromptEnd {
 public:
  // The prompt is raised, by the window's diagnosis or by a call that failed.
  // `open`: it showed already.
  void NoteRaised(bool byDiagnosis, bool open) {
    if (!byDiagnosis || !open) byDiagnosis_ = byDiagnosis;
  }

  // A stats snapshot. True when the prompt is over now.
  bool NoteConnection(bool connected, bool platformUnreachable) {
    const bool wasReached = reached_;
    reached_ = connected && !platformUnreachable;
    const bool ends = (reached_ && !wasReached) || (byDiagnosis_ && !platformUnreachable);
    if (ends) byDiagnosis_ = false;
    return ends;
  }

 private:
  // the window's diagnosis alone raised the prompt
  bool byDiagnosis_ = false;
  bool reached_ = false;
};

}  // namespace urnw::connection_region
