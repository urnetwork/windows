// SdkHost is the app's DeviceManager equivalent: it owns the NetworkSpace, Api,
// LocalState, and the DeviceRemote, and coordinates the service to bring up the
// tunnel. Auth results and tunnel/connection state are surfaced to the UI via
// handlers (invoked on background threads; the UI marshals to its thread).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "AddSignIn.h"
#include "ApiErrorKind.h"
#include "AppSplit.h"
#include "BalanceGate.h"
#include "ClientEvents.h"
#include "ClientLimitNotice.h"
#include "CoalescedWorker.h"
#include "EditorApply.h"
#include "OrderedWorker.h"
#include "SplitRuleBadges.h"
#include "SplitTunnelAdapter.h"
#include "ConnectAction.h"
#include "ConnectionHealth.h"
#include "ExitDrain.h"
#include "ExtenderPresentation.h"
#include "ExtenderReset.h"
#include "HotspotProxyPresentation.h"
#include "MobileBroadband.h"
#include "NewAccountSignIn.h"
#include "NetworkMenuPresentation.h"
#include "FeedbackLogUpload.h"
#include "IngressDnsSync.h"
#include "NetworkCountryWatch.h"
#include "PostQuantumIdentity.h"
#include "ProvideLifecycle.h"
#include "ProvideSharePresentation.h"
#include "ProviderLocations.h"
#include "ProviderStatusPresentation.h"
#include "ReengageInApp.h"
#include "RemoteFeed.h"
#include "ReportedValue.h"
#include "Sdk.h"
#include "ServiceClient.h"
#include "ServiceRecoveryPolicy.h"
#include "SignOut.h"
#include "SignOutConnectFence.h"
#include "SignOutRun.h"
#include "SignUpFlow.h"
#include "SlowInternet.h"
#include "SsoStack.h"
#include "StartConnectWait.h"
#include "TapHold.h"
#include "VerifySendNotice.h"
#include "Version.h"
#include "WalletBridgeRoute.h"
#include "WalletConnect.h"

namespace urnw {

enum class AuthState { LoggedOut, Authenticating, LoggedIn, Error };

struct AuthResult {
  bool ok = false;
  bool verification_required = false;
  std::string error;
  // A wallet signed in but isn't linked to a network yet: the signed wallet
  // auth is retained (see CreateNetwork), and the UI routes to the
  // create-network step (name + terms, no password).
  bool wallet_needs_network = false;
  // The same situation for an SSO identity (Google): the id token is retained
  // (see CreateNetwork{useAuthJwt}) and the UI routes to the same step. Kept
  // SEPARATE from wallet_needs_network rather than folded into it, because the
  // create step has to know which credential it is finishing — the two write
  // different fields of NetworkCreateArgs.
  bool auth_needs_network = false;
  // With verification_required: whether the server sent the code (send_error).
  VerifySendNotice verify_send;
  // With auth_needs_network: the network name the sign-up's name field starts
  // with, the server's (AuthLoginResult.network_name): for a new X account its
  // handle, or the closest free name to it. "" for every other provider, and
  // from an api before 2026-12-06.
  std::string network_name;
  // The api call failed or refused the sign-in (SdkHost's SignInCallFailed and
  // SignInRefused): a screen shows refusalText, or its own line for "", never
  // `error`, which keeps the raw words, Go's or the server's, for the log, the
  // can't-reach check and the machine tokens. False for a failure of the app's
  // own flow (a wallet bridge's, a browser return's), which carries its words.
  bool apiFailed = false;
  // With apiFailed: the server's words for its refusal, by the sdk's one rule
  // for a failed sign-in's words on every app (urnet::signInErrorText); "" when
  // it sent none a person can read and when the call itself failed (offline, a
  // timeout, a refusal by HTTP status). A single sign-on's refusal carries the
  // server's words or the provider's own line (SignInRefusalWords).
  std::string refusalText;
  // With apiFailed, a call that failed (SignInCallFailed): the sdk's sign-in
  // kind of its error (urnet::signInFailureKindForError), read in its callback:
  // too many tries (a 429: the api's attempt limit or the edge's own), no
  // answer, busy (a 503), else failed; "" for a refusal and for the app's own
  // failures. The steps word it (LoginPage::SignInFailureLine) when the server
  // sent no words.
  std::string signInFailureKind;
  // A failed verify (SdkHost::VerifyCode): the sdk's kind for it
  // (urnet::verifyRefusalKindForError), which the verify step words in this app's
  // line, never the server's English (owner 2026-12-08). "" otherwise.
  std::string verifyRefusalKind;
  // The call's own failure by the sdk's kind (ApiErrorKind.h), read in its
  // callback (SignInCallFailed): what a step words when the call ended
  // without the server's answer. None for an answer, and for the app's own
  // failures.
  apierror::ApiFailure failure;
  // A network exists for this sign-in (a sign-up, a verify or a sign-in
  // answered its token), but this device's client step failed: the token is
  // kept (HasUnregisteredSignIn), and only that step runs again
  // (RetryRegistration), never the create or the verify, whose key the
  // success retired (windows audit WIN-1).
  bool registrationPending = false;
};

// Outcome of the authLogin account discovery (macOS LoginInitialViewModel
// routing): an existing password account goes to the password step, an unknown
// user auth goes to sign-up, an unverified account goes to the verify step.
enum class LoginRoute {
  Login,          // the discovery itself yielded a session (jwt)
  Password,       // existing account: prompt for the password
  Create,         // no account: create a network
  Verify,         // account exists but is unverified: enter the code
  IncorrectAuth,  // the user auth belongs to another sign-in method
  Error,
};

struct LoginRouting {
  LoginRoute route = LoginRoute::Error;
  std::string userAuth;     // echoed user auth (password / create / verify)
  std::string authAllowed;  // comma-joined methods (IncorrectAuth)
  std::string error;        // raw, never shown: for the log and the can't-reach check
  // Error: the server's words for its refusal (AuthResult::refusalText), "" for
  // the screen's own line
  std::string refusalText;
  // Error: a call that failed, its sign-in kind (AuthResult::signInFailureKind)
  std::string signInFailureKind;
};

// Everything the create-network form collects (macOS CreateNetworkView).
struct CreateNetworkParams {
  std::string userAuth;      // empty in wallet mode
  std::string password;      // empty in wallet mode
  std::string networkName;
  bool terms = false;
  std::string referralCode;  // optional bonus referral code
  // create with the retained wallet auth from the wallet sign-in instead of
  // user_auth + password
  bool useWalletAuth = false;
  // create with the retained Google id token from the SSO sign-in instead of
  // user_auth + password (SdkHost::HasPendingAuthJwt)
  bool useAuthJwt = false;
};

// Snapshot of live connection / throughput / provide stats. Pushed to the UI on
// SDK listener callbacks (macOS parity: listener-push, not polling).
struct LiveStats {
  // The read's place in the order reads began (SdkHost::ReadStats), from 1:
  // the UI applies a snapshot only when it is newer than every one it applied
  // (StatsReadOrder.h), since reads on different threads finish out of order.
  std::uint64_t readSequence = 0;
  // The newest user gesture through which every gesture had run or gone when
  // this read began (TapHold.h SettledThrough): a view holding a tap's state
  // lets it go only for a snapshot with this at or past the tap's number.
  std::uint64_t gestureSettled = 0;
  // connectionStatus is the device's location alone, a destination set no
  // presented controller has reported on: the window is hidden, so no
  // controller is open (ReadStats). The health tracker reads a location so set
  // over an active capture as connected (ConnectionHealth.h), as the tray
  // always meant to.
  bool statusFromLocation = false;
  // getConnectionStatus() (CONNECTED/CONNECTING/DESTINATION_SET/DISCONNECTED)
  // -- EXCEPT in an rpc-only session, where it is forced to the deliberately
  // unrecognised "RPC_ONLY" so the connect page renders as disconnected. There
  // is no tunnel in that mode and nothing may claim otherwise. See the clamp at
  // the end of SdkHost::ReadStats.
  std::string connectionStatus;
  bool connected = false;         // forced false in an rpc-only session
  int64_t providerCount = 0;      // grid window current size (providers in window)
  int64_t downBitsPerSecond = 0;  // remote (tunneled) ingress bit rate
  int64_t upBitsPerSecond = 0;    // remote (tunneled) egress bit rate
  // This snapshot came from an rpc-only session: no tunnel exists, nothing is
  // carried, and the four fields above have been clamped to say so.
  bool rpcOnly = false;
  // What the SDK actually reported before the clamp. For the developer surface
  // (P2), which is the one place that should see through it. Empty/false unless
  // rpcOnly.
  std::string rawConnectionStatus;
  bool rawConnected = false;
  bool insufficientBalance = false;
  bool provideEnabled = false;
  bool providePaused = false;
  int64_t provideClients = 0;     // connected peers while providing
  // the LIVE effective provide mode (protocol values: 0 none, 1 network,
  // 2 friends-and-family, 3 public — a bit set, compare per-case)
  int64_t provideMode = 0;
  // the provider holds a Network-mode provide key: with provideEnabled this
  // means the device is discoverable/connectable as a same-network peer
  bool provideHasNetworkKey = false;
  // provideClients is unknown, not zero, and nothing may render it as a count.
  // Only while the service's provider-only device provides (no session, so no
  // DeviceRemote: SdkHost::ReconcileProviderLocked): its status says its tier
  // and key, and its peers come only from get_provider_stats, which an older
  // service does not answer and which is read while the window presents
  // (SdkHost::ProviderOnlyStatsLoop).
  bool provideClientsUnknown = false;
  // selected connect location (empty = best available); a selected network
  // peer by its device's name (PeerLocation.h SelectedLocationName)
  std::string locationName;
  // the selection locationName names (the connect page's favorite star)
  std::optional<urnet::ConnectLocation> selectedLocation;
  // The connect page's peers line (req1), read here so a stats push makes no
  // SdkHost read on the UI thread: the device's rpc to the service is
  // attached (RemoteConnected), and how many devices are connected, providing
  // or not (ConnectedPeerCount's figure, from the device itself).
  bool remoteConnected = false;
  int64_t connectedPeerCount = 0;
  // With no session: the service's provider-only device said how many devices
  // are connected (get_provider_stats), and connectedPeerCount is its count.
  // Its peers are discovered with no DeviceRemote, so the line counts them
  // rather than saying discovery is disabled until connected.
  bool providerOnlyPeers = false;
  std::string countryCode;        // selected location country code (dns recommendations)
  std::string countryName;

  // ---- provider grid (ConnectGrid) ----
  // The grid listener has been subscribed since the first build and
  // getProviderGridPointList() had NO consumer anywhere in the app: ReadStats
  // fetched the grid and kept only getWindowCurrentSize(). These three carry it
  // to the connect hero canvas, which is what finally reads it.
  //
  // An EMPTY list is a normal state, not a failure: no session, an rpc-only
  // session, or a connection that has not placed a provider yet all report one,
  // and the Go side marshals a nil slice as the four-byte document `null`, which
  // ReadSdkList turns into nullopt. The hero renders that as its bare lattice.
  std::vector<urnet::ProviderGridPoint> gridPoints;
  int64_t gridWidth = 0;   // grid columns; 0 until the grid has a point
  int64_t gridHeight = 0;  // grid rows

  // ---- aggregate connection health (#27) ----
  // The presented controller's display state (ConnectSnapshot.DisplayState,
  // a ConnectDisplay* value): the sdk's one verdict on the connection, which
  // every app draws (owner, 2026-12-08: "Extras for all apps") — connected by
  // the count-based rule, finding providers, the degrade hold and degraded
  // after it, failed. Empty with no controller presented, and cleared by the
  // rpc-only and service-down clamps.
  std::string displayState;
  // THE state every user-facing surface renders — status line, strip, tray.
  // Derived in ReadStats by the one Tracker in SdkHost from the display state
  // and this platform's own facts (ConnectionHealth.h), so every snapshot
  // carries a health reading consistent with the other fields in the SAME
  // snapshot. Defaults to NoService, the state that claims least. The sdk's
  // controller tells its snapshot listener when its degrade hold runs out, so
  // no clock here has to ask again.
  urnw::health::State health = urnw::health::State::NoService;

  // ---- window honesty (connect-flow reliability, track 2) ----
  // The SDK's stall diagnosis for a still-forming window (WindowStatus.
  // StallReason over the device RPC): "evaluating" | "platform-unreachable" |
  // "providers-unresponsive" | "rate-limited" | "auth-failing". Empty when the
  // service predates the field or nothing is being attempted. ConnectPage
  // renders it as the reason line under the hero while yellow and in the
  // failure state.
  std::string windowStallReason;
  // WindowStatus.Failed: zero providers Added past both of the window's
  // outcome deadlines (45s to one automatic silent rebuild, 45s more to
  // this). Feeds health::Signals::windowFailed, which is what renders it.
  // Clamped false with everything else in rpc-only and service-down.
  bool windowFailed = false;
  // The device clock (sdk device_clock.go): WindowStatus.DeviceClockWrong
  // while URnetwork measures this device's clock more than 5 minutes off, and
  // WindowStatus.DeviceClockSkewMillis, how far, to the minute, positive when
  // the device is ahead (0 unless wrong). Over the same rpc getter as the stall
  // reason; an old service omits them and they stay false and 0. ConnectPage
  // hands them to the device clock notice (Common/DeviceClock.h). Cleared
  // with the stall reason in rpc-only and service-down.
  bool deviceClockWrong = false;
  int64_t deviceClockSkewMillis = 0;

  // ---- no post-quantum exits (owner, 2026-11-24) ----
  // The SDK's notice that the selected location has no post-quantum exits
  // right now (ConnectViewController.getPostQuantumUnavailable): set only
  // while post-quantum encryption is on, the selection is a location or a
  // group, the connection is not CONNECTED, and the SDK's check found exits
  // there without post-quantum but none with it. ConnectPage says so in place
  // of the connecting headline, with its two choices. With no controller open
  // (the window hidden) it is the device's same notice
  // (Device.getPostQuantumUnavailable), so the tray says it then too. Cleared
  // with everything else in rpc-only and service-down.
  bool postQuantumUnavailable = false;
  // the notice's location, by its name as the location list shows it
  std::string postQuantumUnavailableLocation;
};

// ---- selection identity ----------------------------------------------------
// The tests for "is this location the selected one", against
// ConnectViewController.getSelectedLocation(): best-available when nothing is
// selected or the id flags it; a location/peer by comparing the
// connect_location_id parts. These lived in LocationSheets.cpp's anonymous
// namespace for the chooser sheet's and the Network pane's check glyphs; they
// moved here when SdkHost's row-click coalescer became a third consumer of the
// same question (ConnectFromRow's re-select no-op) — three copies of an
// identity predicate is how surfaces drift into disagreeing about what is
// selected.
bool SameId(std::optional<std::string> const& a, std::optional<std::string> const& b);
bool IsBestAvailableSelected(std::optional<urnet::ConnectLocation> const& selected);
bool IsLocationSelected(std::optional<urnet::ConnectLocation> const& selected,
                        urnet::ConnectLocation const& location);

// ---- connect drawer snapshots (macOS ConnectStatsSections parity) ----------

// Connection mode segmented control state (device performance profile).
enum class ConnectionMode { Auto, Web, Streaming };

struct PerformanceSettings {
  ConnectionMode mode = ConnectionMode::Auto;
  bool fixedIp = false;       // window size pinned to [1,1]
  bool allowDirect = false;   // inverse of the "Strong Anonymization" toggle
  bool postQuantum = false;   // "Post Quantum Encryption" toggle (not inverted)
};

// The sdk's window type for a mode: Web is quality, Streaming speed, Auto auto.
std::string WindowTypeFor(ConnectionMode mode);
// Whether the connect drawer's Fixed IP switch applies in a mode, as the sdk
// says (urnet::canUseFixedIp; owner, 2026-12-08: "Allow it in Auto"). The app
// keeps no mode rule of its own; until the sdk's Advanced settings view
// controller gives the switch's state, this is the switch's enabling.
bool CanUseFixedIp(ConnectionMode mode);

// The connect drawer's settings that only the device knows, read off the UI
// thread for a window that is built or signed in (SdkHost::RequestDrawerSeed):
// each getter can wait on the device's state lock behind a held command for
// the rpc timeout. Their listeners push later changes (SeedOrder.h).
struct DrawerSeed {
  std::optional<urnet::DnsResolverSettings> dns;
  // the dns resolver's status (connect ADBLOCK3RD C5, C6)
  std::optional<urnet::DnsResolverStatus> dnsStatus;
  std::optional<urnet::TransportSettings> clientTransport;
  std::optional<urnet::TransportSettings> providerTransport;
  bool blockerEnabled = false;
  // the always use extenders setting (sdk EXTENDER-ALWAYS.md): the session's
  // device's answer, else the account's saved setting
  bool alwaysUseExtenders = false;
};

// One contract, un-aggregated: its own used/total byte counts and bit rate.
// Contracts are never paired -- a peer's send and receive contracts are
// fundamentally many-to-many, so each is presented on its own (SDK
// ContractEntry parity).
struct ContractEntry {
  std::string contractId;  // stable identity a circle keeps for its whole life
  int64_t usedByteCount = 0;
  int64_t totalByteCount = 0;
  int64_t bitRate = 0;
  // a stream contract (its transfer path carries a stream id): the circle is
  // drawn with a second concentric outer ring so streams read as distinct from
  // direct contracts (SDK ContractEntry.HasStream)
  bool hasStream = false;
};

inline bool operator==(const ContractEntry& a, const ContractEntry& b) {
  return a.contractId == b.contractId && a.usedByteCount == b.usedByteCount &&
         a.totalByteCount == b.totalByteCount && a.bitRate == b.bitRate &&
         a.hasStream == b.hasStream;
}
inline bool operator!=(const ContractEntry& a, const ContractEntry& b) { return !(a == b); }

// One peer client's open contracts, as two independent stacks (newest first):
// contracts sending to the peer and contracts receiving from it. The per-peer
// grouping, ordering, activity signal, and closing lifecycle all live in the
// SDK ContractDetailsViewController, shared by every platform (macOS
// ContractDetailsStore parity); the sheet just renders these rows.
struct ContractPeerRow {
  std::string clientId;
  std::vector<ContractEntry> send;     // newest first
  std::vector<ContractEntry> receive;  // newest first
  // cumulative bytes moved to / from this peer in the current run (accumulated
  // across the peer's contracts, reset when it goes idle), for the direction headers
  int64_t sendByteCount = 0;
  int64_t receiveByteCount = 0;
  // unix-millis of this peer's last byte movement (any contract with a positive
  // bit rate), or 0 if it has not moved bytes since appearing. The list floats
  // rows with recent activity above idle ones; freshness is judged against the
  // device clock (the view controller runs in-app, same wall clock as the view).
  int64_t lastActivityMillis = 0;
  // the peer's last contract closed and the row is being ejected: the view
  // controller keeps it briefly (empty stacks) so the circles slide off, then
  // removes it
  bool closing = false;
};

inline bool operator==(const ContractPeerRow& a, const ContractPeerRow& b) {
  return a.clientId == b.clientId && a.send == b.send && a.receive == b.receive &&
         a.sendByteCount == b.sendByteCount && a.receiveByteCount == b.receiveByteCount &&
         a.lastActivityMillis == b.lastActivityMillis && a.closing == b.closing;
}
inline bool operator!=(const ContractPeerRow& a, const ContractPeerRow& b) {
  return !(a == b);
}

// A recent routing decision (block action), flattened for the UI. Newest first.
struct BlockActionItem {
  std::string id;
  int64_t timeMillis = 0;
  std::vector<std::string> hosts;
  std::vector<std::string> ips;
  // the exact hosts/ips that matched an override (disjoint from hosts/ips), shown
  // as green chips at the front of the row (iOS BlockActionItem.matchedHosts/Ips)
  std::vector<std::string> matchedHosts;
  std::vector<std::string> matchedIps;
  bool block = false;
  bool local = false;
  std::string overrideId;  // deciding override id ("" when none)
  bool hasBlockOverride = false;
  bool hasRouteOverride = false;
  int64_t packetCount = 0;
  int64_t byteCount = 0;
  // the split rules row's reading, the sdk's (BlockActionViewController rows'
  // BlockAction.SafetyRule and .OffersRouteLocal): the URnetwork safety rules
  // decided the action (the "Safety rule" chip), and the row offers "Route
  // locally" (a safety drop the kill switch blocked, no override deciding it)
  bool safetyRule = false;
  bool offersRouteLocal = false;
};

inline bool operator==(const BlockActionItem& a, const BlockActionItem& b) {
  return a.id == b.id && a.timeMillis == b.timeMillis && a.hosts == b.hosts &&
         a.ips == b.ips && a.matchedHosts == b.matchedHosts &&
         a.matchedIps == b.matchedIps && a.block == b.block && a.local == b.local &&
         a.overrideId == b.overrideId && a.hasBlockOverride == b.hasBlockOverride &&
         a.hasRouteOverride == b.hasRouteOverride && a.packetCount == b.packetCount &&
         a.byteCount == b.byteCount && a.safetyRule == b.safetyRule &&
         a.offersRouteLocal == b.offersRouteLocal;
}
inline bool operator!=(const BlockActionItem& a, const BlockActionItem& b) {
  return !(a == b);
}

// One dns lookup of the DNS editor's live list (sdk DnsLookup), with the sdk's
// summary of what its row shows (urnet::describeDnsLookup). A lookup never
// changes once the device makes it. Shown only: never logged, saved or sent.
struct DnsLookupItem {
  std::string id;
  int64_t timeMillis = 0;  // unix ms when the result reached the app
  std::string name;
  std::string type;    // the record type's mnemonic: A, AAAA, HTTPS, TYPE<n>
  std::string result;  // urnet::DnsLookupResult*
  std::string rcode;
  std::vector<std::string> addrs;
  std::string server;  // the DoH host that answered now, or ""
  bool cached = false;
  bool stale = false;
  int64_t latencyMillis = 0;
  // urnet::DnsLookupSummary: the result's and the source's key ids, and the
  // source's arguments
  std::string resultKey;
  std::string sourceKey;
  std::string sourceNameProvider;
  std::string sourceCountryCode;
};

inline bool operator==(const DnsLookupItem& a, const DnsLookupItem& b) {
  return a.id == b.id && a.timeMillis == b.timeMillis && a.name == b.name &&
         a.type == b.type && a.result == b.result && a.rcode == b.rcode &&
         a.addrs == b.addrs && a.server == b.server && a.cached == b.cached &&
         a.stale == b.stale && a.latencyMillis == b.latencyMillis &&
         a.resultKey == b.resultKey && a.sourceKey == b.sourceKey &&
         a.sourceNameProvider == b.sourceNameProvider &&
         a.sourceCountryCode == b.sourceCountryCode;
}
inline bool operator!=(const DnsLookupItem& a, const DnsLookupItem& b) {
  return !(a == b);
}

// One host split rule, as the sdk's split rules screen shows it
// (SplitRulesViewController's SplitHostRuleRow): its id, its hosts as shown,
// and its mode (sdk SplitMode*: bypass, tunnel, pin, block, allow).
struct SplitRule {
  std::string overrideId;
  std::vector<std::string> hosts;
  std::string mode;
};

inline bool operator==(const SplitRule& a, const SplitRule& b) {
  return a.overrideId == b.overrideId && a.hosts == b.hosts && a.mode == b.mode;
}
inline bool operator!=(const SplitRule& a, const SplitRule& b) { return !(a == b); }

// One of a connection's two quick actions, as the sdk decides it
// (SplitRulesViewController.QuickActionsFor): whether the click does
// anything, whether a rule is in force (the click removes it), and the label
// naming what the click does (sdk SplitQuickLabel*).
struct SplitQuickActionState {
  bool enabled = false;
  bool active = false;
  std::string label;
};
struct SplitQuickActionsState {
  SplitQuickActionState block;
  SplitQuickActionState route;
};

// The rule editor's choices for a connection (SplitRulesViewController.
// EditorChoicesFor): the host values it offers, exact hosts and the "*."
// wildcards, and the ones checked at the start.
struct SplitEditorChoicesState {
  std::vector<std::string> hosts;
  std::vector<std::string> selected;
};

// A per-app split rule: the app's exe IMAGE PATH and the mode the sdk reads its
// rule in (sdk SplitMode*: bypass, include, pin).
struct AppRule {
  std::string imagePath;
  std::string mode;
};
inline bool operator==(const AppRule& a, const AppRule& b) {
  return a.imagePath == b.imagePath && a.mode == b.mode;
}
inline bool operator!=(const AppRule& a, const AppRule& b) { return !(a == b); }

// The App split rules sheet's reading of the rules, the sdk's: the
// AppSplitViewController's snapshot while a session runs, and with none the
// stored rules read through the sdk's plan the same way.
struct AppSplitRowState {
  std::string mode;  // sdk SplitMode*; "" is Default
  // the platform applies the mode now (false while app rules are
  // unavailable here, and for a bypass while include mode is on)
  bool active = false;
  // the row's choices besides Default (only its own mode while unavailable)
  std::vector<std::string> modes;
};
struct AppSplitSheetState {
  // sdk SplitAppMode*: none, denylist, allowlist
  std::string appMode;
  // allowlist in force: "Included apps take precedence"
  bool includeNotice = false;
  bool canAddRule = true;
  // the platform's app modes, in order (sdk AppModes)
  std::vector<std::string> modes;
  // by the rule's exe path, as stored
  std::vector<std::pair<std::string, AppSplitRowState>> rows;
};

// ---- transport distribution + transport settings (TRANSPORTSTATS) ----------
// One transport's slice of the stats window's REMOTE traffic, ready to render as
// a segment of the transport bar plus its legend entry. A mirror of the SDK
// ContractViewController's TransportShare: every render value -- the byte share,
// the cumulative boundary (the segment's right edge as a fraction of the bar,
// so drawing every segment from its neighbours' boundaries tiles exactly 100%
// at every tween frame), the whole percent (the used ones sum to exactly 100; a
// used sliver can be 0 -> "<1%"), used, enabled -- is computed by the SDK view
// controller so the math is shared and tested once for every platform. The app
// only maps names/colors and draws.
struct TransportShareRow {
  std::string transportType;  // sdk id: h3 | h1 | dns | dnspump | p2p | unknown
  bool h1PlusActive = false;  // live negotiated carrier; H1 retains its sdk id
  int64_t egressByteCount = 0;
  int64_t ingressByteCount = 0;
  double share = 0;     // fraction of the window's remote bytes, 0..1
  double boundary = 0;  // cumulative share through this transport, 0..1
  int64_t percent = 0;  // whole percent for the legend
  bool used = false;    // carried traffic in the window: segment + legend entry
  bool enabled = false; // enabled by the transport settings: unused footer entry when idle
};

inline bool operator==(const TransportShareRow& a, const TransportShareRow& b) {
  return a.transportType == b.transportType && a.egressByteCount == b.egressByteCount &&
         a.ingressByteCount == b.ingressByteCount && a.share == b.share &&
         a.boundary == b.boundary && a.percent == b.percent && a.used == b.used &&
         a.enabled == b.enabled && a.h1PlusActive == b.h1PlusActive;
}
inline bool operator!=(const TransportShareRow& a, const TransportShareRow& b) {
  return !(a == b);
}

// The window's remote traffic partitioned by the transport that carried it, in
// the SDK's stable order (h3, h1, dns, dnspump, p2p, unknown) with every
// transport present. Follows the same window as the throughput points, so it
// drains to inactive as traffic ages out. Empty shares = no feed.
struct TransportDistributionSnapshot {
  std::vector<TransportShareRow> shares;
  int64_t byteCount = 0;
  bool active = false;  // any transport carried traffic in the window
};

inline bool operator==(const TransportDistributionSnapshot& a,
                       const TransportDistributionSnapshot& b) {
  return a.shares == b.shares && a.byteCount == b.byteCount && a.active == b.active;
}
inline bool operator!=(const TransportDistributionSnapshot& a,
                       const TransportDistributionSnapshot& b) {
  return !(a == b);
}

// The Earnings page's statistics feed (EXTENDER.md O5, O8), read on the SAME
// throughput tick as the client points: the provider series (the Local and
// Blocked charts), the extender series (the extender chart, its Remote route),
// whether the device reports provider packet stats (the provider section's
// gate, with the provide mode) and the provider transport distribution (its
// bar). Whether the extender role runs is deliberately NOT here: it is the
// pushed status's `enabled` (ExtenderProvideStatusView), which changes with the
// role rather than on a tick the listener may never send.
struct ProviderThroughputSnapshot {
  std::vector<urnet::ThroughputPoint> providerPoints;
  std::vector<urnet::ThroughputPoint> extenderPoints;
  int64_t windowSeconds = 60;
  // Whether the device reports provider packet stats: the provider section's
  // gate with the provide mode (O8). Engaged when this publish carries a
  // reading: the controller's on a throughput tick, the device's own when a
  // presentation opens (a new controller reports none until it samples), and
  // false when the session ends. Nullopt when the window only hid, so the page
  // keeps the reading it has.
  std::optional<bool> hasProviderStats;
  // Engaged only when the distribution changed since the last publish, the
  // client bar's rule: an idle tick must not rebuild the legend.
  // CurrentProviderThroughput always engages it, for the seed.
  std::optional<TransportDistributionSnapshot> providerDistribution;
};

// The Earnings provider status of the service's provider-only device (no
// session): the readings a ProviderStatusViewController would publish, kept
// from GET /network/provider-status answers read on the api
// (SdkHost::SetProviderOnlyStatusWanted).
using ProviderOnlyStatus = providerstatus::Readings<urnet::ProviderStatus>;

// Which device transport policy a surface reads/edits: the CLIENT policy (the
// carrier this device uses to reach providers) or the PROVIDER policy (the
// carrier it uses when relaying for remote clients). Both are SDK
// TransportSettings; the SDK owns every rule (default priorities, the fixed
// preference order, the last-enabled-mode refusal, normalization).
enum class TransportSettingsKind { Client, Provider };

// ---- reliability / developer surface ---------------------------------------
// One read of everything the developer screen shows, taken under a single lock
// so the four getters cannot disagree with each other about which session they
// came from (iOS ReliabilityStore.refresh parity: one hop, one publish).
struct ReliabilitySnapshot {
  // there is a live DeviceRemote at all
  bool haveDevice = false;
  // the service rpc is attached (device_->getRemoteConnected())
  bool remoteConnected = false;
  // NULLOPT MEANS "NOTHING IS IN FORCE", NOT "EVERYTHING IS OFF".
  //
  // getReliabilitySettings() returns null when the device has no multi client
  // to override — the reliability stack is running on its own defaults. A
  // zero-initialised ReliabilitySettings is a DIFFERENT thing: writing one back
  // installs an all-zero override that disables the whole stack, and the
  // sync re-apply latches it. This bug has shipped once already. Never
  // substitute a default-constructed struct for a nullopt read on the WRITE
  // path; the read path may substitute one for DISPLAY only.
  std::optional<urnet::ReliabilitySettings> settings;
  std::optional<urnet::ReliabilityMetrics> metrics;
  std::vector<urnet::Exit> exits;
  std::vector<urnet::DestinationExit> destinationExits;
  // D6: the probe suite. Running state and the last results ride the same
  // snapshot as everything else so the screen has ONE consistent read per poll
  // rather than a second, separately-timed one that can disagree with the exits
  // table about which session it describes.
  bool probeSuiteRunning = false;
  std::vector<urnet::ProbeResult> probeResults;
};

// The actions on the reliability bridge.
//
// D6 correction: an earlier version of this comment said none of these returns
// anything the C ABI preserves. That was wrong for two of them. migrateExit and
// probeAllExits are declared `int64_t` on DeviceRemote (urnetwork_sdk.hpp:10122,
// 10140) and their exports carry it, so "Migrated N flows" is available and is
// now reported. The other four really are void and "requested" remains the
// ceiling for them.
enum class ReliabilityAction {
  ResetMetrics,
  ResetSettings,
  ProbeAllExits,         // returns a count
  SimulateNetworkChange,
  Sync,
  MigrateExit,  // the only one that reads exitClientId; returns a count
};

// What an action actually did, as opposed to what was asked for.
//
// `issued` is the old bool: the call reached a live device and did not throw.
// `count` is only meaningful when `hasCount` is set, which happens for exactly
// the two actions whose SDK signature returns int64_t. A caller must not render
// a count for the void actions — a hardcoded 0 there reads as "migrated nothing"
// when the truth is "this action has nothing to report".
//
// `declined` is the NEGATIVE return, and it was found by RUNNING this, not by
// reading it: migrateExit against an exit that is not in the window returns -1,
// and the first version of this struct rendered that verbatim as "affected -1".
// A negative is a NOT-FOUND SENTINEL, not a flow count — those are different
// answers and only one of them is a number.
//
// Zero is NOT a sentinel. "Migrated 0 flows" is a real and useful result, so
// the test is `< 0` and must never be relaxed to `<= 0`.
struct ReliabilityActionResult {
  bool issued = false;
  bool hasCount = false;
  bool declined = false;
  int64_t count = 0;
};

class SdkHost {
 public:
  // The epoch follows the event through UI dispatch, so an old queued
  // registration result cannot alter the account signed in after a logout.
  using AuthStateHandler = std::function<void(AuthState, const std::string& error,
                                              std::uint64_t epoch)>;
  // Fired when the sdk finds the stored auth is no longer valid on the server
  // (e.g. the client was removed, or another device signed this session out):
  // the sdk has already cleared its local auth state. `cause` is the sdk's
  // reason, read in its listener (AuthLogoutCause.h): "session_revoked"
  // (urnet::AuthLogoutCauseSessionRevoked) or "". The Api's listener and,
  // with a session up, the device's report one rejection each. Runs on an sdk
  // callback thread and must only marshal -- the ui marshals onto its thread
  // and calls Logout() once for them (AuthLogoutNotice.h).
  using AuthInvalidHandler = std::function<void(std::string cause)>;
  // The server refused the account's own sign-in while this device's client
  // stays signed in: the sdk's AccountSignInRequired, which the Api reports in
  // place of an AuthLogout when the client is not of that sign-in's session,
  // and then signs nothing out. `cause` is the report's, read in its listener
  // (AuthLogoutCause.h AccountSignInCause): "session_revoked" when the server
  // confirmed another device signed the account's sign-in out, else "". Runs
  // on an sdk callback thread and must only marshal; the ui decides
  // (AppController::OnAccountSignInRequired).
  using AccountSignInRequiredHandler = std::function<void(std::string cause)>;
  using JwtRefreshedHandler = std::function<void()>;
  using TunnelStateHandler = std::function<void(const proto::TunnelStatus&)>;
  using StatsHandler = std::function<void(const LiveStats&)>;
  // Connect drawer feeds (invoked on SDK callback threads, or with mutex_ held
  // on the thread of a seed or a write, see SetThroughputHandler; payloads by
  // value so the UI can marshal them onto its thread).
  using ThroughputHandler =
      std::function<void(std::vector<urnet::ThroughputPoint>, int64_t windowSeconds)>;
  using ContractRowsHandler = std::function<void(std::vector<ContractPeerRow>)>;
  using BlockActionsHandler = std::function<void(std::vector<BlockActionItem>)>;
  using BlockStatsHandler = std::function<void(int64_t allowed, int64_t blocked)>;
  using SplitRulesHandler = std::function<void(std::vector<SplitRule>)>;
  using DnsSettingsHandler = std::function<void(std::optional<urnet::DnsResolverSettings>)>;
  // The dns resolver's status (connect ADBLOCK3RD C5, C6): pushed when its
  // state, its verification or the selection it describes changes, never for
  // the blocked lookups count, which RequestDnsBlockedCount reads.
  using DnsStatusHandler = std::function<void(std::optional<urnet::DnsResolverStatus>)>;
  // The sharing limits' feed (sdk provide_share.go; owner, 2026-11-28): the
  // session device's provide share status, the limits in force with this
  // month's data against them, pushed by its listener and read once as the
  // drawer subscribes; nullopt once the session ends.
  using ProvideShareStatusHandler =
      std::function<void(std::optional<urnet::ProvideShareStatus>)>;
  // The Hotspot proxy sheet's feed (sdk hotspot_proxy.go, PROXY-DEVICES.md;
  // Settings > Hotspot proxy): what the sheet's ProxyViewController holds of
  // the proxy the service runs beside the session's device, its status and its
  // devices, read whole from the controller's copy (never an rpc) as it opens
  // and at each change its listener signals; nullopt while the sheet shows with
  // no session, so no device to run a proxy. Pushed under
  // proxyDevicesPublishMutex_, so pushes arrive in the order of their reads:
  // the handler only marshals.
  struct ProxyDevicesSnapshot {
    urnet::HotspotProxyStatus status;
    // the controller's devices, blocked devices, totals, limit and notify
    // setting, gathered in the sdk's own shape
    urnet::HotspotProxyDevices devices;
    // the device a join notification's link opened the sheet on, "" for none
    // (GetFocusDeviceId)
    std::string focusDeviceId;
    // the notify setting is on and Windows blocks the app's notifications
    // (GetNotificationsBlocked)
    bool notificationsBlocked = false;
  };
  using ProxyDevicesHandler = std::function<void(std::optional<ProxyDevicesSnapshot>)>;
  // A device joined the proxy with Notify when a device joins on: the
  // session's device told it, once per join (hotspotproxy::JoinNotices).
  using ProxyDeviceJoinedHandler = std::function<void(hotspotproxy::JoinNotice)>;
  // RequestDnsBlockedCount's answer, on the reader's thread.
  using DnsBlockedCountHandler = std::function<void(int64_t)>;
  // The DNS editor's live lookups, newest first, and the count of the newer
  // ones they hold back away from the list's top (SetDnsLookupsShown,
  // SetDnsLookupsAtTop).
  using DnsLookupsHandler =
      std::function<void(std::vector<DnsLookupItem>, int64_t pendingCount)>;
  using BlockerEnabledHandler = std::function<void(bool)>;
  // The transport bar's feed: the client (remote) distribution, published from
  // the SAME throughput tick as the points and only when it changed.
  using TransportDistributionHandler = std::function<void(TransportDistributionSnapshot)>;
  // The extender panel's feed (EXTENDER.md K4, K5). The SDK coalesces its own
  // change stream to one callback per second; this publishes only when the
  // mapped view actually changed, so an idle network costs the UI thread
  // nothing. A default-constructed view means "no session / nothing known",
  // which the panel draws as a red dot and 0 of 0.
  using ExtenderStatusHandler = std::function<void(ExtenderStatusView)>;
  // The extender panel's always use extenders switch (sdk EXTENDER-ALWAYS.md):
  // the device's answer when a session's drawer subscribes, and the account's
  // saved setting when the session ends. Its later changes ride the extender
  // status.
  using AlwaysUseExtendersHandler = std::function<void(bool)>;
  // The provider extender rows' feed (EXTENDER.md N2, N7): the device's status
  // mapped to the plain view both rows draw, with the setting read beside it,
  // published only when the view changed. A default-constructed view is "no
  // session / unsupported", which hides both rows.
  using ExtenderProvideStatusHandler = std::function<void(ExtenderProvideStatusView)>;
  // The Earnings page's statistics feed (O5, O8), every throughput tick.
  using ProviderThroughputHandler = std::function<void(ProviderThroughputSnapshot)>;
  // The provider-only device's provider status (no session), every change of
  // the readings: a poll answered or failed, or the source gone.
  using ProviderOnlyStatusHandler = std::function<void(ProviderOnlyStatus)>;
  // The client / provider transport policy in force (device change listeners +
  // the initial read); nullopt = no device / no policy known.
  using TransportSettingsHandler =
      std::function<void(TransportSettingsKind, std::optional<urnet::TransportSettings>)>;
  // The slow-internet feed (SlowInternet.h): the device's transport delay
  // while its remote is connected, nullopt while there is no session or the
  // remote is down, so nothing shows a stale level (connect/DELAY.md §10.5).
  // Session-scoped, not presentation-scoped: the tray follows it while the
  // window is hidden. Pushed only when the value changed, on an sdk thread or
  // the reader's, with transportDelayMutex_ held so pushes arrive in the order
  // they were made: the handler only marshals.
  using TransportDelayHandler = std::function<void(std::optional<slow::Reading>)>;
  // The client limit feed (ClientLimitNotice.h): the session device's client
  // limit status (Device.GetClientLimitStatus, the service's DeviceLocal read
  // over the rpc) while its remote is connected, nullopt while there is no
  // session or the remote is down. Gated on the remote because a DeviceRemote
  // that lost the service answers with its last readout, which can be a hold
  // that ended since (client-limit REVIEW.md A1). Session-scoped, not
  // presentation-scoped: the tray's notice follows it while the window is
  // hidden. Pushed only when the value changed, on an sdk thread or the
  // reader's, with clientLimitMutex_ held so pushes arrive in the order they
  // were made: the handler only marshals.
  using ClientLimitHandler = std::function<void(std::optional<clientlimit::Reading>)>;
  // Location/provider chooser feeds (invoked on SDK callback threads; payloads
  // by value so the UI can marshal them onto its thread).
  // The locations feed pushes the controller's snapshot: the rows that show
  // and the notice over them (sdk LocationsSnapshot).
  using LocationsHandler = std::function<void(std::optional<urnet::LocationsSnapshot>)>;
  using PeersHandler = std::function<void(std::optional<urnet::NetworkPeerList>)>;
  using RemoteChangedHandler = std::function<void(bool remoteConnected)>;
  // The connected providers and where they are (the provider-locations sheet).
  using ProviderLocationsHandler = std::function<void(std::vector<ProviderLocationRow>)>;
  // The providers with a verified e2e session (the provider-locations badge).
  using ProviderIdentitiesHandler = std::function<void(std::vector<ProviderIdentityRow>)>;
  // The globe's selection changed. SIGNAL ONLY, like the locations feed: the
  // SDK fires it on the thread that moved the selection (a Set/Step call on the
  // UI thread re-enters here, a removal on the write worker, a window change on
  // the sdk's), so the handler must marshal onto the UI thread and re-read
  // SelectedProviderClientId() there rather than read it in the callback.
  using ProviderSelectionHandler = std::function<void()>;

  SdkHost() = default;
  ~SdkHost();

  // Build the NetworkSpace/Api/LocalState and connect to the service. If a
  // client JWT is already persisted, resumes the session (reattaching to a live
  // tunnel or restarting it). Call once at startup.
  bool Initialize();

  bool IsLoggedIn() const;

  // Auth (async; result delivered on the SDK callback thread).
  void LoginWithPassword(const std::string& userAuth, const std::string& password,
                         std::function<void(AuthResult)> done);
  void LoginWithCode(const std::string& authCode, std::function<void(AuthResult)> done);

  // Account discovery: authLogin{user_auth} routes an email/phone to the
  // password, create or verify step (macOS LoginInitialViewModel parity).
  void StartLogin(const std::string& userAuth, std::function<void(LoginRouting)> done);

  // Sign-up: networkCreate with user_auth + password, or with the retained
  // wallet auth (params.useWalletAuth). verification_required in the result
  // routes the UI to the verify step; a jwt registers this device.
  void CreateNetwork(const CreateNetworkParams& params, std::function<void(AuthResult)> done);

  // Verify-code entry + resend (authVerify / authVerifySend). A successful
  // verify yields the network jwt and registers this device.
  // `newAccount`: the code follows a sign-up, so its network is a new
  // account's (NewAccountSignIn.h SavesOnVerify).
  void VerifyCode(const std::string& userAuth, const std::string& code,
                  std::function<void(AuthResult)> done, bool newAccount = false);
  // The resend asks for result_errors, so a code the server did not send
  // arrives as AuthVerifySendResult.error rather than as a 200 that reads sent.
  void ResendVerifyCode(const std::string& userAuth,
                        std::function<void(VerifySendNotice)> done);

  // Password reset: emails a reset link to the user auth. Asks for
  // result_errors, so a link the server did not send arrives as
  // AuthPasswordResetResult.error rather than as a 200 that reads sent.
  void SendPasswordResetLink(const std::string& userAuth,
                             std::function<void(VerifySendNotice)> done);

  // ---- seedphrase ----------------------------------------------------------
  // A seedphrase is a CREDENTIAL with no recovery path. What is true of it in
  // this app, stated precisely — the previous wording here ("the only copy the
  // app ever holds is the one the display sheet is rendering") was NOT true,
  // and a false claim in a header is worse than no claim:
  //
  //   * Nothing logs one. Canary-tested across the app root: zero hits.
  //   * Nothing persists one. The only outbound copies are the SDK request
  //     body and, when the user asks for it, the clipboard — and that copy is
  //     excluded from Clipboard History and from the cloud clipboard
  //     (SeedphraseDisplaySheet::CopyToClipboard).
  //   * The in-memory copies, and what happens to each:
  //       - SeedphraseDisplaySheet::seedphrase_ — overwritten and cleared on
  //         confirm.
  //       - the by-value parameter of LoginPage::ShowSeedphraseSheet (a
  //         coroutine frame) and the InstantAccount captured by the create
  //         callback — overwritten and cleared once the sheet is done.
  //       - LoginPage's SeedphraseBox on the sign-in step — emptied on submit
  //         and on every reset of the flow. It is UIA-readable while it holds
  //         anything, which is why it is not left populated.
  //       - the SeedWords() vector and the 24 word-grid TextBlock texts.
  //         These are NOT zeroed and CANNOT be: winrt::hstring is immutable
  //         and refcounted, and XAML keeps its own copies inside the text
  //         layout. They die with the dialog's visual tree, whenever the
  //         allocator gets to them.
  //
  //   So: zeroed wherever zeroing is possible, and honest about where it is
  //   not. Do not restore the stronger claim.

  // Sign in with a 12- or 24-word seedphrase (macOS LoginSeedphraseView
  // parity): authLogin{seedphrase}. `seedphrase` is normalized here (lowercase,
  // trimmed, single-spaced) exactly as the other clients do, so a pasted phrase
  // with newlines or double spaces works.
  void LoginWithSeedphrase(const std::string& seedphrase,
                           std::function<void(AuthResult)> done);

  // Instant account (macOS CreateNetworkInstant parity): networkCreate{terms}
  // with NO user auth, password, auth jwt or wallet auth, which is what makes
  // the server mint a network secured only by a seedphrase and return it.
  //
  // Deliberately two steps. The seedphrase is shown exactly once, and the
  // device is not registered until the user confirms they saved it, so
  // dismissing the sheet cannot leave behind a signed-in account whose only
  // credential the user never read. Confirm or Discard must follow a successful
  // Create; the pending jwt is dropped either way.
  struct InstantAccount {
    bool ok = false;
    std::string error;  // raw, never shown: for the log
    // the server's words for its refusal (AuthResult::refusalText), "" for the
    // screen's own line
    std::string refusalText;
    // the call's sign-in kind (AuthResult::signInFailureKind)
    std::string signInFailureKind;
    // the call's own failure by the sdk's kind (AuthResult::failure)
    apierror::ApiFailure failure;
    // shown once by the display sheet; never logged, never persisted here
    std::string seedphrase;
  };
  void CreateInstantAccount(std::function<void(InstantAccount)> done);
  // Register this device under the instant network. Fails with a clear error if
  // no instant account is pending. Returns at once: the confirm takes mutex_,
  // which a pass holds through a bring-up, and starts the registration, which
  // takes it again, so it runs on the write worker; `done` is called there or
  // on an SDK thread, as the registration's.
  void ConfirmInstantAccount(std::function<void(AuthResult)> done);
  // Drop the pending instant network jwt without registering (sheet dismissed).
  void DiscardInstantAccount();

  // ---- a sign-up whose answer was lost, a network whose client step failed --
  // The sdk keeps a sign-up's idempotency key until a definitive answer and,
  // for four minutes, resends the first request with it when networkCreate
  // is called again with the same request, byte for byte (sdk API-FOR-APPS
  // section 5; owner decisions 3, 6, 7). The create step's request is kept
  // here as it was sent, its wallet signature, identity token, referral code
  // and tick included, until its sign-up has a definitive answer, so a resend
  // is that request (windows audit WIN-3). The flow on top is
  // LoginPage's (SignUpFlow.h).
  //
  // What the sdk holds of a sign-up it waits to resume (urnet::PendingSignUp),
  // in plain values: the form is held to them.
  struct WaitingSignUp {
    // how much longer it waits; after it, a call is a new sign-up
    int64_t remainingMillis = 0;
    // the product-updates tick as it was sent
    bool productUpdates = true;
    std::string referralCode;
    // the name a create sent; "" for a recovery-phrase sign-up
    std::string networkName;
  };
  // The recovery-phrase sign-up (`seedphrase`), kept across a restart by the
  // network space, or the other one, kept in this process. None when nothing
  // waits.
  std::optional<WaitingSignUp> WaitingSignUpOf(bool seedphrase);
  // Whether the create step's kept request is for the identity `params` signs
  // up with (the user auth; the retained wallet or identity token), and the
  // sdk still holds it.
  bool CreateWaitsFor(const CreateNetworkParams& params);
  // The kept request, sent again as it was: no new wallet challenge or
  // signature (owner decision 6). `done` as CreateNetwork's.
  void ResendCreateNetwork(std::function<void(AuthResult)> done);
  // A discovery sign-in for the kept request's identity, once the sdk no
  // longer holds it or a refusal followed its lost answer: an email or phone
  // through the account discovery, an identity token through its sign-in, a
  // wallet by signing in with it again. A definitive discovery ends the kept
  // request. `done` on an sdk thread.
  void DiscoverKeptSignUp(std::function<void(signup::Discovery)> done);
  // A network token whose client step failed (AuthResult::registrationPending)
  // is kept, in memory, until that step runs, another sign-in goes through, or
  // a sign-out: true while there is one.
  bool HasUnregisteredSignIn() const;
  // The kept unregistered sign-in is the saved new account's (owner decision
  // 10): Finish signing in finishes a sign-up.
  bool UnregisteredSignInIsNewAccount() const;
  // A keyed sign-in call runs: an auth code's, an identity token's or a
  // wallet's authLogin, which the sdk may run for up to a minute. The sign-in
  // screen keeps its buttons off on a window activation while one may still
  // answer (windows audit WIN-11).
  bool KeyedSignInInFlight() const { return keyedSignIns_.load(std::memory_order_acquire) > 0; }
  // Its client step again, with the same token and epoch. `done` as the
  // first attempt's.
  void RetryRegistration(std::function<void(AuthResult)> done);

  // ---- a new account's saved sign-in (owner decision 10) --------------------
  // A sign-up's network token is saved, DPAPI-protected, as soon as the
  // account is made (NewAccountSignIn.h): a launch that finds one with no
  // device client keeps it as the unregistered sign-in, so the sign-in page
  // offers Finish signing in (RetryRegistration), and a recovery-phrase
  // account whose phrase was never confirmed as saved offers Show recovery
  // phrase once signed in.
  //
  // Signed in to the account whose phrase is unconfirmed.
  bool RecoveryPhraseUnconfirmed();
  // Show recovery phrase's call: the sdk's keyed regenerateSeedphrase, which
  // makes the account a new phrase and ends the old one. `done` once, on an
  // sdk thread: the phrase, shown once and never kept; or none, with the
  // call's failure by the sdk's kind (none for a refusal the server
  // answered). Nothing logs the phrase.
  void RegenerateSeedphrase(
      std::function<void(std::string phrase, apierror::ApiFailure failure)> done);
  // The new phrase's sheet was confirmed: its mark goes.
  void ConfirmRegeneratedPhrase();

  // ---- Google / Apple / Microsoft / X SSO (the provider's web flow, the api's callback)
  // No identity provider has a native desktop flow here, so each runs in the
  // default browser. Google and Apple run against the provider itself:
  // Google's authorize page (code flow) or Apple's, with
  // <api>/auth/<provider>/callback as the redirect. Microsoft and X run through
  // the api (<api>/auth/microsoft/start, <api>/auth/x/start), whose own client
  // and secret talk to the provider; the sdk's attempt
  // (urnet::MicrosoftSignInAttempt, urnet::XSignInAttempt, platform "windows")
  // holds its state and nonce, builds the start url and checks the return. X
  // issues no identity token of its own, so the api's X callback hands back one
  // the server signs. The api hands the identity token back on
  // urnetwork://oauth/<provider>, which HandleDeepLink routes here (the same
  // client ids the ur.io login dialog uses, so the server accepts the token
  // exactly as it does for the web). The attempt's `state` must be echoed and
  // the token must carry the attempt's `nonce` claim before the token goes to
  // authLogin{auth_jwt_type:<provider>}; an identity with no network yet routes
  // to the create-network step the same way a wallet does, with the name the
  // server has for a new X account (AuthResult::network_name). `provider` is a
  // single sign-on stack name (sso::MethodName): "google", "apple",
  // "microsoft" (urnet::AuthJwtTypeMicrosoft) or "x" (urnet::AuthJwtTypeX).
  void SignInWithSso(const std::string& provider, std::function<void(AuthResult)> done);
  // An SSO identity authenticated but has no network: the id token is retained
  // for CreateNetwork (name + terms, no password), like a wallet.
  bool HasPendingAuthJwt();

  // ---- the single sign-on stack (SsoStack.h, sdk sso_sign_in_methods.go) ----
  // The stack both screens show: the sdk's SignInStack with no api list
  // (urnet::signInStack(nullopt, ...)), its default providers that this build
  // runs (sso::BuildMethods), in the stack's order: Google, Apple, Microsoft
  // and X once the sdk's default lists all four. No screen asks the api which
  // providers it completes (owner, 2026-12-07: "assume microsoft and x will be
  // there on the next app release. we can't ping the api when the app
  // opens"). Empty if the sdk answers nothing (logged once).
  static std::vector<sso::Provider> SignInStack();

  // ---- network server (iOS NetworkServerSheet parity) ----------------------
  // Which network API this client talks to. On a fork this is the difference
  // between the official bringyour.com and a self-hosted deployment.
  struct NetworkServer {
    std::string hostName;
    std::string apiUrl;      // live, derived or overridden
    std::string connectUrl;  // live platform (connect) url
    // the EXPLICIT overrides in force, or empty when the urls are derived
    std::string configuredApiUrl;
    std::string configuredConnectUrl;
    // What "the default network" means for THIS process: normally the
    // compiled-in ids::kNetworkSpaceHostName, but URNETWORK_NETWORK_HOST
    // when that is set. The sheet's "Use default network" hardcoded the
    // compiled-in host, so pressing it in a test-network session silently moved
    // the client to PRODUCTION — the one place a mistake is unrecoverable.
    std::string defaultHostName;
    bool managerAvailable = false;
  };
  NetworkServer CurrentNetworkServer();
  // Point the client at `hostName`, with optional explicit api/connect url
  // overrides (empty = derive from the host). Mirrors iOS
  // DeviceManager.applyNetworkSpace / android NetworkServerSelector.
  //
  // This changes which LocalState — and so which stored jwt — is in force, so
  // it tears the live session down and re-derives Api/LocalState. It is offered
  // from the SIGNED-OUT screen only, matching iOS. Returns false if the space
  // manager is unavailable or the update failed.
  bool ApplyNetworkServer(const std::string& hostName, const std::string& apiUrl,
                          const std::string& connectUrl);

  // The sign-up form's network name check, which the sdk's
  // NetworkNameValidationViewController runs: it debounces, checks, times out
  // and re-runs a failed check, and decides whether the name allows create
  // (sdk network_name_check.go). The form reports each edit of its name field
  // (SetCreateNetworkName, "" to start the form over), draws
  // CreateNetworkNameCheck, and hears each change through the one listener it
  // sets, which runs on an sdk thread.
  void SetCreateNetworkName(const std::string& networkName);
  urnet::NetworkNameCheckSnapshot CreateNetworkNameCheck();
  void SetCreateNetworkNameListener(std::function<void()> changed);

  // A wallet signed in without a linked network and its signed auth is waiting
  // for CreateNetwork{useWalletAuth}.
  bool HasPendingWalletAuth();

  // the stored account's reads below take no mutex_, so the ui thread gets an
  // answer while a pass holds mutex_ through a bring-up. The jwt's two answer
  // from the stored sign-in as a read off the ui thread last found it
  // (StoredSignIn), never from the LocalState: the sdk reads its auth state
  // under the auth lock, which every write of it (a sign-in, a jwt refresh, a
  // sign-out's wipe) holds through its sync to disk. Each asks the reader to
  // read it again, so a change nothing reports (the api's renewal of the
  // network jwt) is in a later answer. The low data warnings are decided off
  // the ui thread (DecideLowDataWarning).

  // The claims baked into the stored network jwt (Pro, GuestMode, network
  // name) — readable offline. Empty when logged out.
  std::optional<urnet::ByJwt> ParsedJwt();
  // The stored network jwt itself, which the sdk's Pro decision reads its
  // claim from (urnet::SubscriptionProTracker); "" when logged out. Never
  // logged.
  std::string StoredClaimsJwt();
  // The low-data warning's two decisions for a balance just loaded, asked in
  // this order for the same balance: the warning to show (nullopt for none,
  // and while logged out; LowDataWarningForBalance) and whether the warning
  // that showed last is over (false while logged out;
  // LowDataWarningEndedForBalance). Returns at once: the sdk decides and
  // stores them under the LocalState's auth lock, which every write of the
  // stored sign-in holds through its sync to disk, so they are made on a
  // worker of their own (lowDataDecider_), one balance at a time in the order
  // asked. `done` runs on that worker and only marshals.
  using LowDataWarningDecided =
      std::function<void(std::optional<urnet::LowDataWarning> warning, bool ended)>;
  void DecideLowDataWarning(urnet::SubscriptionBalanceResult result, LowDataWarningDecided done);
  // Refresh the device token when the sdk's Pro decision asks for it (macOS
  // device.refreshToken(0)). It renews the client token, not the stored jwt.
  // Returns at once: the ask runs on the write worker, under mutex_, which a
  // pass holds through a bring-up. The ui thread asks it.
  void RefreshJwt();

  // Sign in with a Solana wallet (Phantom/Solflare) via the ur.io/wallet-connect
  // browser bridge: connect -> sign a challenge -> authLogin{wallet_auth}. The
  // urnetwork:// callback must be routed back in via HandleDeepLink.
  void SignInWithSolana(WalletConnect::Provider provider, std::function<void(AuthResult)> done);

  // Sign in with a Bittensor wallet (`walletId`: a bittensor::kChooserWallets
  // id, BittensorWalletFlow.h). The SDK session helper
  // (urnet::BittensorWalletSession) runs the proof through the ur.io bridge in
  // the browser. The proof goes to authLogin{wallet_auth{blockchain=TAO}}; a
  // wallet with no network yet keeps its wallet for the create step.
  void SignInWithBittensor(const std::string& walletId, std::function<void(AuthResult)> done);

  // Sign `message` with a Solana wallet through the same browser bridge and hand
  // the address and signature back without authenticating. Adding a Solana
  // sign-in method is the caller (SignSolanaForAdd): it hands the signed pair to
  // addAuth rather than logging in with it.
  //
  // Only one wallet flow can be in flight, because the bridge exposes a single
  // pair of callbacks: starting a sign-in supersedes a pending signature request
  // and vice versa. `done` runs on whichever thread delivered the deep link, so
  // a UI caller marshals.
  void SignWithSolanaWallet(WalletConnect::Provider provider, const std::string& message,
                            std::function<void(bool ok, std::string address,
                                               std::string signature, std::string error)> done);

  // ---- adding a sign-in method (Settings' add sheet, AddSignIn.h) -----------
  // Each produces a credential for addAuth on the CURRENT network and nothing
  // else: no SetAuthState, no authLogin, no retained pending auth, no jwt. They
  // share the browser bridge's single flow with the sign-ins (starting one
  // supersedes whatever is in flight, which is told), and `done` runs on an SDK
  // or deep-link thread, so a UI caller marshals. An error starting with
  // "superseded by " is a quiet cancel, and so is add_sign_in::kProviderCancelled.
  //
  // The provider's identity token from its web flow, like SignInWithSso, but
  // the attempt is owned by the add sheet (add_sign_in::SsoPurpose::Add): its
  // urnetwork://oauth/<provider> return is answered here and never reaches
  // authLogin. `provider` is "google", "apple", "microsoft" or "x".
  void SsoTokenForAdd(const std::string& provider,
                      std::function<void(std::string idToken, std::string error)> done);
  // A fresh SOL /auth/wallet-challenge signed by the Solana wallet through the
  // bridge, as a bare signature request (SignWithSolanaWallet).
  void SignSolanaForAdd(WalletConnect::Provider provider,
                        std::function<void(std::string address, std::string signature,
                                           std::string message, std::string error)> done);
  // A Bittensor proof through the bridge under the session helper's add purpose
  // (bittensor::kPurposeAdd).
  void SignBittensorForAdd(const std::string& walletId,
                           std::function<void(std::string address, std::string signature,
                                              std::string message, std::string error)> done);
  // The add sheet closed or switched method: answer and drop its flow.
  void CancelAddSignIn();

  // Sign a server-issued TAO challenge with a Bittensor wallet WITHOUT
  // authenticating: the signed triple attaches the coldkey to the provider
  // (Api.snSetWallet / Device.connectSnWallet, Earnings). The challenge is
  // fetched for `walletAddress` when the user pasted one (the session then
  // refuses any other signing account), or for whichever account the wallet
  // picks when it is empty. `purpose` is the session's ("connect"). `done`
  // gets the address, the hex sr25519 signature and the exact message that
  // was signed, or a localized error (a superseded flow's starts with
  // bridge::kSupersededPrefix); same threading caveat as above.
  void SignWithBittensorWallet(const std::string& walletId, const std::string& walletAddress,
                               const std::string& purpose,
                               std::function<void(bool ok, std::string address,
                                                  std::string signature, std::string message,
                                                  std::string error)> done);

  // Sign the network payout consent (Api.snNetworkConsentChallenge's result)
  // with a Bittensor wallet through the same session helper and bridge page as
  // the coldkey connect, under the consent purpose
  // (bittensor::kPurposeConsent). No challenge is fetched: the session takes
  // the server's message verbatim, bound to the coldkey and the expiry it names
  // (setNetworkConsentChallenge), and refuses a hand-back for another message,
  // another account or after the expiry. `done` gets the address, the hex
  // sr25519 signature and the exact message signed; or the session's refusal
  // code (never the SDK's text, which can name the address) and a localized
  // error (a superseded flow's starts with bridge::kSupersededPrefix).
  // Same single-flow rule and threading caveat as above.
  void SignNetworkConsent(const std::string& walletId,
                          const urnet::SnNetworkConsentChallengeResult& challenge,
                          std::function<void(bool ok, std::string address, std::string signature,
                                             std::string message, std::string code,
                                             std::string error)> done);

  // Sign the approval of the network's Top 200 spot key with a Bittensor
  // wallet, as SignNetworkConsent does its consent: `message` is the sdk's
  // (the claim snapshot's wallet_message), taken verbatim and bound to
  // `coldkeySs58`, under bittensor::kPurposeFleet. `done` gets the hex
  // signature, or the refusal's code and a localized error; while the bridge
  // page doesn't sign this purpose (bittensor::kBridgeSignsFleet) it is told so
  // at once and no browser opens. Same single-flow rule and threading as above.
  void SignFleetAuthorization(const std::string& walletId, const std::string& message,
                              const std::string& coldkeySs58,
                              std::function<void(bool ok, std::string signature, std::string code,
                                                 std::string error)> done);

  // Route a urnetwork:// deep link (wallet callback; later OAuth) into the host.
  // Called from the app's protocol-activation handler.
  void HandleDeepLink(const std::string& url);

  // ---- signing in through a Team's own provider (TeamSignIn.h) ----
  // The sign-in's controller, and an Owner's repair of it, on this server's Api. They take
  // mutex_, so never on the UI thread. The caller closes them. The second is there once,
  // for the refused sign-in or the person who asked, else empty.
  urnet::TeamLoginViewController OpenTeamLogin();
  urnet::TeamRepairViewController OpenTeamRepair();
  // The epoch of a sign-in that starts now.
  std::uint64_t BeginTeamSignIn() const { return AttemptEpoch(); }
  // Signs in with a credential of the sign-in screen's own: the Team's, or the person's own
  // that waited for it (SetOwnSignInLink).
  void FinishSignIn(const std::string& byJwt, std::uint64_t authEpoch, std::function<void(AuthResult)> done);
  // The one that waited was none any more: the screen says so.
  void RefuseSignIn(std::uint64_t authEpoch, const std::function<void(AuthResult)>& done);
  // Asked for each sign-in that the person makes on the sign-in screen, before the app
  // signs in with it, on the sdk's threads: true where it is linked to the Team's first,
  // and FinishSignIn or RefuseSignIn follows. A code, a link, a kept sign-in and a switch
  // of networks never ask. Before Initialize.
  void SetOwnSignInLink(
      std::function<bool(const std::string& byJwt, std::uint64_t authEpoch, const std::function<void(AuthResult)>& done)>
          links) {
    linksOwnSignIn_ = std::move(links);
  }
  // A Team refused its Owner's own sign-in, and OpenTeamRepair has its repair. Any thread.
  void SetTeamRepairHandler(std::function<void()> handler) { onTeamRepair_ = std::move(handler); }

  // Sign out of URnetwork (owner decisions 2026-10-05: the tunnel and the
  // provider stop as on Quit, the app keeps running, signed out; and each
  // network starts fresh). In order:
  //   0. the browser and wallet flows the account started are answered and
  //      forgotten (CancelPendingWalletFlows), so a late add-sign-in return
  //      cannot add a method to the next account signed in, and a start
  //      waiting on its balance is cancelled (StartConnectWait.h);
  //   1. the session-request slot is emptied: a connect, a settling row click
  //      or a reconcile queued for the signed-out account never runs;
  //   2. the app is signed out (loggedIn_) before the lock, so a pass that
  //      takes mutex_ first starts nothing for the account: BootstrapSession
  //      and ReconcileProviderLocked read it before the stored jwt, a pass
  //      that took a connect skips it, and a connect request is refused
  //      (SignOutConnectFence.h) until the next sign-in;
  //   3. under mutex_, so after any pass in flight: the local credentials are
  //      logged out and the api's credential cleared (the next sign-in's calls
  //      would otherwise carry it), then the sign-out is recorded as owed
  //      (Common/SignOut.h) and delivered: the control channel is dialled when
  //      it is down, then Quit's stop_tunnel and stop_provider, in Quit's
  //      order, then the service's logout, which severs the device identity
  //      and clears what the service's sdk stored for the account;
  //   4. the DeviceRemote, its feeds and the saved rpc session go.
  // A delivery that does not complete (no service, a refused request) leaves
  // the sign-out owed in a marker that outlives the app: the service watchdog
  // retries it, every later pass delivers it first, and nothing is started
  // until it has been delivered. The sign-out completes in the app either way.
  // The kill switch is treated as Quit treats it: stop_tunnel lifts any
  // firewall policy, the armed floor included.
  //
  // UI thread, and it returns at once: 0 to 2 are the click's, and 3 and 4,
  // which wait on mutex_ behind a pass in flight and on the pipe, run on a
  // thread of their own (SignOutTail, SignOutRun.h), ending with LoggedOut.
  // The window shows the sign-out running meanwhile (SetSignOutProgressHandler).
  // A click while one runs joins it. A sign-in whose registration would
  // install its credential while the tail runs waits and runs after it, and
  // one that began before the click installs nothing, so the tail never signs
  // out an account that signed in after it began.
  void Logout();
  // To another of the person's networks, by the token the server gave this session for it:
  // signs this network out as Logout does, and that one in once the sign-out has ended.
  // UI thread. `done` as a sign-in's, on an sdk thread; a client step that failed is kept
  // like any other (HasUnregisteredSignIn, HasRefusedSignIn).
  void SwitchNetwork(const std::string& byJwt, std::function<void(AuthResult)> done);

  // ---- the account's sign-in, once a run (sdk api_account_sign_in.go) ----
  // This device is signed in and the app holds no sign-in to the account, so what
  // administers it is refused before it is sent. From memory, on any thread.
  bool AccountSignInNeeded();
  // Until the end, every sign-in that starts goes to the account beside this device's
  // client: nothing signs out, no client is made and no auth state is told. `told` hears
  // what the sdk made of each token, urnet::AccountSignInKept or why it isn't kept, after
  // the sign-in's own callback and on its thread. An answer that comes after the end changes nothing.
  void BeginAccountSignIn(std::function<void(std::string outcome)> told);
  void EndAccountSignIn() { accountSignIn_.store(0, std::memory_order_release); }

  // The user closed the account sign-in notice: the sdk keeps the notice in
  // the device's local state, and reports it again after a restart, until this
  // ends it there (Api::dismissAccountSignInNotice). Asked on the UI thread and
  // returns at once: the sdk writes the dismissal into the stored sign-in under
  // its auth lock, through a sync to disk, so it runs on the write worker, under
  // mutex_.
  void DismissAccountSignInNotice();
  // Told true as a sign-out begins and false once its tail has ended, after
  // LoggedOut; on the clicking thread or the tail's, and it only marshals.
  void SetSignOutProgressHandler(std::function<void(bool signingOut)> handler) {
    onSignOutProgress_ = std::move(handler);
  }
  // A sign-out's tail is still running. Any thread.
  bool SigningOut() const { return signOutRun_.Running(); }

  // The tray's Quit and the end of the Windows session, the service half
  // (owner decision 2026-10-05, AppLifetime.h): the service ends with no
  // session and no provider-only device, and nothing in this process starts
  // either again. In order, on a thread of its own (QuitInOrder):
  //   1. the session-request slot is closed for good, so the failsafe edge, a
  //      mode change or the watchdog's recovery cannot reach start_tunnel or
  //      start_provider afterwards; of what it holds only the user's
  //      Disconnect is kept (ExitDrain.h), and the wait for it and for a pass
  //      in flight ends at exitdrain::kCommandsCap;
  //   2. a pass still holding mutex_ inside an rpc at that cap does not hold
  //      the service stop: stop_tunnel and stop_provider go without the lock
  //      (StopServiceWithoutLock), and the locked stop below follows if the
  //      pass returns before the process ends;
  //   3. this object's own threads are stopped and joined: the service
  //      watchdog, the presentation worker, the rpc-sync watchdog, the
  //      provider-only statistics loop with its provider status poll, and the
  //      stats publish worker;
  //   4. under mutex_, so after any pass in flight: stop_tunnel, which ends
  //      the session (tunnel or rpc-only) and lifts any firewall policy, the
  //      kill switch's armed floor included, as Disconnect does; then
  //      stop_provider; then the DeviceRemote and the saved rpc session go.
  // The control channel is dialled first when it is down, because a service
  // that is running still runs what it ran. The stored kill-switch setting, the
  // provide mode and the auth are untouched: quitting is not signing out, and
  // the next launch reconciles from them.
  //
  // Returns once that is done, or at exitdrain::kQuitCap whatever is still
  // running: AppController::Shutdown calls it from the UI thread after the
  // window and the tray are gone, and from inside WM_ENDSESSION for a sign-out
  // of Windows or a shutdown, which must not hang. Not undone: the process is
  // ending. ExitSettled says whether anything still runs in this object.
  void Quit();
  // Every other ending's wait (a close request: taskkill, an installer): the
  // service keeps what it runs, but the user's Disconnect still queued runs
  // first, and anything else queued is dropped (ExitDrain.h). Returns true
  // once the session worker is idle, false at `deadline`. Waits on
  // pendingMutex_ alone, never on mutex_: the UI thread for a close request,
  // Quit's own thread for a quit.
  bool SettleCommandsForExit(std::chrono::steady_clock::time_point deadline);
  // Every ending's wait for a sign-out's tail, which an exit would otherwise
  // cut short after the click signed the app out but before the local state
  // was: true once none runs, false at `deadline`. Takes no lock of the tail's.
  bool SettleSignOutForExit(std::chrono::steady_clock::time_point deadline) {
    return signOutRun_.WaitIdleUntil(deadline);
  }
  // Whether nothing runs inside this object any more: the session worker is
  // idle, no sign-out's tail runs, and Quit, if it ran, finished. Destroyed
  // otherwise, a pass or a tail still inside an rpc would wake into freed
  // members, so AppController leaves it to the process exit
  // (exitdrain::HostDestroyableAtExit). UI thread.
  bool ExitSettled();

  // ---- connect ------------------------------------------------------------
  //
  // CONNECT STARTS THE TUNNEL. It used to only ask the SDK to pick providers,
  // on the assumption that a session already existed — and the ONLY thing that
  // ever created one was BootstrapSession, called from the resume thread in
  // Initialize() and from a fresh sign-in. Every way of arriving signed-in
  // WITHOUT either of those (the service was down at launch, the app relaunched
  // into a network space with no stored jwt and the user re-picked their server,
  // the service was restarted under a running app) left the app with no
  // DeviceRemote and nothing to re-create one — so Connect was a permanent
  // no-op with no user-visible reason. Measured: a service started in tunnel
  // mode sat idle for 91 s and never received a start_tunnel.
  //
  // All three of these are now "connect to X, bringing a session up first if
  // there is not a live one". They are:
  //   * NON-BLOCKING. The intent is recorded and a worker does the work, so a
  //     press never waits on BootstrapSession (which holds mutex_ across
  //     several synchronous service rpcs, up to the 30 s pipe timeout).
  //   * IDEMPOTENT and RE-ENTRANT. At most one session worker runs at a time;
  //     a second press while one is in flight REPLACES the intent rather than
  //     starting a second bootstrap. Last press wins.
  //   * LOUD ON FAILURE. Every path that cannot produce a session publishes the
  //     reason on the notice channel (PublishSessionFailure) and pushes a stats
  //     snapshot, so the button does not sit on "Connecting" forever.
  //
  // OUT OF BALANCE, NONE OF THEM STARTS. Every connect entry point (these, the
  // urnet::ConnectLocation overload and the two row variants below) first asks
  // the start-connect gate (SetStartConnectGate, BalanceGate.h): blocked, it
  // records nothing and shows the upgrade path instead. EnsureSession is a
  // reattach, not a connect, and Disconnect is always admitted, so a session
  // that runs out of balance is never dropped by this.
  void ConnectBestAvailable();
  void Connect(const std::string& connectLocationJson);
  // Connect to what the user picked: the presented controller's selection,
  // else the device's location, best available when that is none or flagged
  // so (IsBestAvailableSelected). Resolved on the session worker, because
  // SelectedLocation takes mutex_ (held across whole bootstraps) and, with no
  // presented controller, reads the device: the connect button and the
  // balance recovery's rebuild read nothing on the caller's thread. With no
  // session nothing is selected, so it is best available, as SelectedLocation
  // answered then.
  void ConnectSelected();
  void Disconnect();
  // The start-connect gate's app side; the decision is the sdk's (StartGate).
  // upgrade shows the upgrade path in place of a blocked connect, and is
  // handed the refused gesture (the same gesture, asked anew) so the balance
  // recovery can run it once data is back; it is called on the UI thread.
  // post runs a function on the UI thread: the sdk answers a gesture that
  // waited on a stale balance on its own thread.
  void SetStartConnectGate(std::function<void(std::function<void()>)> upgrade,
                           std::function<void(std::function<void()>)> post) {
    startConnectUpgrade_ = std::move(upgrade);
    startConnectPost_ = std::move(post);
  }
  // The network space's start gate (sdk connect_start_gate.go): whether a
  // connect gesture may start, the out-of-balance latch that outlives a
  // Disconnect and every session's DeviceRemote, and the start that waits on a
  // stale balance. One per space, taken again wherever the space is replaced.
  // Null before the sdk starts. The sdk object is safe for concurrent use;
  // startGateMutex_ guards only which one is current, so the UI thread never
  // waits on mutex_.
  std::shared_ptr<urnet::ConnectStartGate> StartGate() const;
  // The user's connect gestures, for the balance recovery (BalanceGate.h,
  // BalanceRecovery): admitted runs when the gate lets a connect gesture
  // start (it replaces a connect still waiting on the balance), disconnected
  // when the user disconnects (nothing is reconnected by itself after it).
  // Called on the caller's thread, the UI thread.
  void SetConnectGestureObserver(std::function<void()> admitted,
                                 std::function<void()> disconnected) {
    connectAdmitted_ = std::move(admitted);
    onUserDisconnect_ = std::move(disconnected);
  }
  // A start waiting on its balance (StartConnectWait.h): told Waiting as it
  // begins, and how it ended at the moment the gate answers it again, before
  // its upgrade path opens; Ended when a disconnect or a sign-out cancels it.
  // Called on the UI thread, inside the gesture or the fetch's settle.
  void SetStartWaitHandler(std::function<void(StartWaitChange)> handler) {
    onStartWait_ = std::move(handler);
  }
  // Whether a start waits on its balance now, for a window that shows after
  // it began. UI thread.
  bool StartConnectWaiting() const { return startWait_.Waiting(); }
  // A user gesture the session-request slot recorded (TapHold.h): its number,
  // and whether it connects or disconnects. Called on the caller's thread as
  // the gesture is recorded, outside every lock: the UI thread for every
  // connect entry point and Disconnect.
  void SetGestureHandler(std::function<void(std::uint64_t, taphold::Kind)> handler) {
    onGesture_ = std::move(handler);
  }
  // Whether a connect gesture may start now, as the sdk's start gate answers
  // for `gesture` (urnet::ConnectGesture*): when not, shows the upgrade path,
  // or, while the sdk reads a stale balance, waits and runs `again` (the same
  // gesture) past the gate once the answer admits it, unless a newer tap, a
  // disconnect or a sign-out came first (StartConnectWait.h). A blocked
  // gesture leaves the current connection as it is. `what` names the entry
  // point in the log.
  bool AdmitStartConnect(const char* gesture, const char* what, std::function<void()> again);
  // Runs a connect gesture the gate refused earlier (the one upgrade was
  // handed) past the gate, and not as a new gesture: the balance recovery
  // decided on a fresh balance that data is back. Also how it rebuilds a
  // connection held out of balance, which the latched gate would refuse. UI
  // thread.
  void RetryRefusedConnect(const std::function<void()>& connect);

  // TURN THE SERVICE'S TUNNEL OFF. Not the same thing as Disconnect(), and the
  // difference is the whole of the owner's "kill the app and my internet stays
  // blocked" report.
  //
  // Disconnect() asks the SDK's connect controller to stop connecting. It does
  // NOT touch the service: the capture routes stay installed and the WFP policy
  // stays in its Connected state, because the SERVICE owns the tunnel and only a
  // stop_tunnel takes it down. That ownership is correct and standard — it is
  // what keeps a tunnel alive across an app crash — but it means the app has to
  // offer a way to reach it that does not depend on the main window existing, or
  // a tunnel that stops working strands the user with no escape short of an
  // elevated `urnetworkd revert`.
  //
  // Synchronous and BLOCKING (one pipe rpc): the caller is a tray menu item, the
  // service's own Stop() is bounded at ~3 s by design, and an asynchronous
  // "turning it off, probably" is not what someone with no internet needs to be
  // told. Safe with no service connection — there is then nothing to stop.
  proto::TunnelStatus StopServiceTunnel();

  // ATTACH to a live service session if one is running, off the calling
  // thread, WITHOUT connecting to anything — and WITHOUT starting a session
  // that is not already there (D8, owner decision: the tunnel starts only on
  // an explicit Connect gesture; a reattach is not a start). `reason` names
  // the caller in the log. Same worker, same guarantees as the connect entry
  // points above.
  //
  // Called from: the resume path in Initialize(), a network-server change that
  // lands on a signed-in space, the service-reconnect watchdog, and an
  // unexpected drop (the service's dead-tunnel failsafe), whose pass drops the
  // stale DeviceRemote and hands providing to the provider-only device.
  void EnsureSession(const char* reason, bool automaticRecovery = false);
  // The service holds this machine's traffic for a reconnect
  // (TunnelStatus::held_for_reconnect): a teardown the service or this app
  // began by itself while the user was connected (owner rule, 2026-12-16:
  // "Restarts the app starts on its own keep traffic held"). Reconnect to the
  // destination the session last had (best available when it had none), after
  // the service recovery's capped backoff (ServiceRecoveryPolicy.h, counted
  // until the tunnel is up again), unless the user has disconnected. This is
  // the one start that is not a Connect gesture (D8): it continues a session
  // the user never ended. A Disconnect pressed meanwhile replaces it.
  void ReconnectHeldSession(const char* reason);
  // The user is connected through a tunnel session the service runs: not
  // disconnected by them, a tunnel (not rpc-only) mode, and a live session.
  // What an app-initiated teardown holds the floor for. Caller holds mutex_.
  bool UserConnectedTunnelLocked() const;

  // Whether a live service session exists, LOCK-FREE.
  //
  // Deliberately an atomic rather than a `device_.has_value()` under mutex_:
  // that lock is held by the session worker across a whole bootstrap, and this
  // is read from the UI thread inside a layout pass. (There used to be such a
  // locking variant, HasDeviceSession(); its one caller was the Network pane's
  // "no session, so no provider list" gate, and both went away when that gate
  // turned out to be wrong.) The strip is the caller — with no session at all it
  // used to
  // render "Session rpc-only" and "RPC none", because sessionMode_ defaults to
  // RpcOnly (the mode that claims less) and nothing distinguished "no session"
  // from "an rpc-only one". A status field must not name a state the app is not
  // in.
  bool HasSession() const { return hasSession_.load(std::memory_order_acquire); }

  // Whether the control channel to the service is up. Distinct from HasSession:
  // the service can be perfectly reachable with no session on it, and — the case
  // that matters — a status the app is still rendering can belong to a service
  // that has since gone away. The tray's recovery gates need to tell those
  // apart. PipeClient's flag is atomic; this takes no lock of ours.
  bool ServiceConnected() const { return service_.IsConnected(); }

  // The tunnel's state as the service last told this process, by a push or by
  // an answer to a query (AdoptServiceFacts), or nullopt before it has told it
  // anything. A copy that is signed out may get no push at all; an update's
  // note of the VPN starts from this then (UpdateMarker.h VpnNote). Any
  // thread.
  std::optional<proto::TunnelState> AdoptedServiceState() const {
    if (!serviceStateKnown_.load(std::memory_order_acquire)) return std::nullopt;
    return lastServiceState_.load();
  }

  // ---- location/provider chooser -------------------------------------------
  // THE PROVIDER LIST IS ALWAYS AVAILABLE. It does not need a tunnel, a service
  // session, a DeviceRemote or elevation - GET /network/provider-locations is a
  // plain 200 with no authorization at all. Two sources feed the same pair of
  // handler slots, and exactly one of them writes at a time:
  //
  //   1. locationsVc_ (LocationsViewController, owned by the service's
  //      DeviceRemote). AUTHORITATIVE WHENEVER IT EXISTS. It pushes live
  //      updates, owns the server-side search, and is the only source that can
  //      see the network's own view of a signed-in device.
  //   2. api_ (the in-process Api built in Initialize, reachability class A -
  //      the same object that drives sign-in, alive from launch with or without
  //      a service). Used ONLY while there is no view controller.
  //
  // The single-writer rule is enforced by deviceFeedOpen_: the api path checks
  // it before every push and stays silent while the view controller is open, so
  // the two can never race into the same UI state. There is no reverse gate,
  // because there is nothing to gate - the view controller does not consult the
  // api cache.
  //
  // Both sources are presentation-scoped in the sense that they are (re)armed
  // from the same three places, and the view controller half is torn down WITH
  // THE PRESENTATION, not with the session; reads are graceful (empty) before
  // either source has answered.
  //
  // Idempotent, and cheap when it is a no-op. Call it from anywhere the
  // preconditions can newly become true - the failure it exists to prevent is a
  // torn-down feed that nothing puts back, and the snapshot getters CANNOT
  // recover from that on their own (both the SDK's initial load and the api
  // fetch are async; a read taken right after either starts is always empty).
  //
  // Returns at once: the work runs on locationsOpener_, because it takes
  // mutex_, which the session worker holds across whole bootstraps, and opens
  // the device's view controllers, whose rpcs wait behind a held command. Its
  // callers are on the UI thread (a window built, a sheet opened, the Network
  // destination shown); what it opens reaches them through the handlers.
  void EnsureLocations();
  // Set the provider-list search query. Returns at once. locationsOpener_ runs
  // the latest query on the view controller when one exists, otherwise the SAME
  // two-endpoint dispatch against the in-process Api, so search works identically
  // with and without a session. The query outlives a feed: a view controller
  // opened later (a session starting, the window coming back) runs it too.
  //
  // urnet::getFilteredLocationsFromResult does NOT do text matching - MEASURED,
  // after a first cut of this assumed otherwise and shipped a search box that
  // silently returned every country for every query. Its `filter` argument only
  // changes BUCKETING (sdk/locations_view_controller.go:205-262): a zero
  // MatchDistance goes to BestMatches instead of its type bucket, and the
  // cities/regions buckets are populated only when the filter is non-empty. The
  // narrowing itself is done SERVER-SIDE, which is why
  // LocationsViewController::FilterLocations dispatches on the query
  // (locations_view_controller.go:186-193) and why this does too:
  //
  //     query empty     -> Api::getProviderLocations      (the whole list)
  //     query non-empty -> Api::findProviderLocations{query}
  //
  // then buckets whichever result came back with that same query.
  void SetLocationFilter(const std::string& query);
  // The query the last SetLocationFilter asked for.
  std::string WantedLocationQuery();
  std::optional<urnet::NetworkPeerList> ConnectedProvidePeers();
  // count of ALL connected peers (online, provide or not)
  int64_t ConnectedPeerCount();
  // Whether the service rpc is attached. The peers state lives in the
  // service's device: while this is false the peer count is unavailable
  // (not zero) and the peers status line shows a disabled-discovery state.
  bool RemoteConnected();
  // The selected connect location (the chooser's and the Network pane's check
  // glyphs, the provider-locations sheet). The presented controller's
  // selection as its listener last reported it (selectedLocation_), taken
  // under a leaf lock: the sheets read it on every render, on the UI thread,
  // and the controller and the device sat behind mutex_, which the session
  // worker holds through a whole connect. Best available (nullopt) before the
  // first presentation and once the session ends.
  std::optional<urnet::ConnectLocation> SelectedLocation();
  // ---- exit location preferences (sdk exit_location_preferences.go) ----
  // The favorite places, collections and exits, and the excluded exit
  // locations (countries, regions and cities a connection's picks avoid), the
  // newest first; empty while signed out. LocalState files the sdk reads and
  // writes under its auth lock, which every write of the stored sign-in holds
  // through its sync to disk: the reads answer as StoredProvideControlMode does,
  // from the stored settings a read off the UI thread published.
  std::vector<urnet::ConnectLocation> FavoriteLocations();
  std::vector<urnet::ConnectLocation> ExcludedExitLocations();
  // Keeps or forgets a favorite. Returns at once: the write runs on the file
  // worker (PostFileWork), the lists are read again there, and `done` follows
  // on that worker, for the caller to marshal its redraw. A favorite the sdk
  // refuses (best available, or past its bound) is not kept, as before.
  void SetFavoriteLocation(const urnet::ConnectLocation& location, bool favorite,
                           std::function<void()> done);
  // Excludes or includes a place, the same way, then has the connect
  // controller apply the change to a connection in place, on writer_
  // (excludedExitLocationsChanged), unless the sdk refused it.
  void SetExcludedExitLocation(const urnet::ConnectLocation& location, bool excluded,
                               std::function<void()> done);
  // Tells the page that shows them (ConnectPage: the star, the chooser's
  // favorites) that a read published other favorites or excluded exit
  // locations than the last: after a write of either, a sign-out's wipe, a
  // server switch, or a read again that found them changed. Called on the
  // thread that published, under no lock of this host's: the page marshals to
  // its own. A read that finds them as they were tells no one, so a render,
  // which reads them again, does not set off another.
  void SetExitLocationPreferencesHandler(std::function<void()> handler);
  // Connect to a chosen provider location as-is: the chooser holds the typed
  // ConnectLocation (an SDK one, or one it built from a peer), so skip the json
  // round-trip that Connect(const std::string&) does.
  void Connect(const urnet::ConnectLocation& location);
  // The ROW-CLICK variants of the two connects above, for the chooser sheet's
  // and the Network pane's select-and-connect rows. Same connect, two extra
  // rules (debounce + idempotence only — the rows keep their one meaning):
  //
  //   * COALESCED. Every row click is a real connect, and every connect makes
  //     the SDK tear down the current exit's provider window and queue a
  //     rebuild behind the connect repo's shared dial-pacing staircase
  //     (NextConnectTime reserves 100ms-1s of shared dial budget per cold dial
  //     and never rolls a reservation back when the waiter is cancelled). A
  //     burst of clicks therefore runs the staircase minutes ahead of `now`,
  //     and every exit born after that sits "transport down: verdicts held"
  //     until its evaluation expires — the owner's stuck pending-yellows. The
  //     staircase is the SDK's bug to fix; the app's share is to stop
  //     machine-gunning destination changes at it. A row click records the
  //     intent immediately but the session worker does not act until it has
  //     sat still for ~1.2s; a later click replaces it and restarts the clock.
  //   * IDEMPOTENT. Re-clicking the row the session is already driving at
  //     (selected AND connecting/connected) is a no-op instead of a rebuild of
  //     a window the user is happily inside — though it still cancels any
  //     newer pending row intent, so "click away, think better of it, click
  //     back" ends where it started.
  //
  // A pending row intent is CANCELLED by Disconnect and superseded by the
  // immediate entry points above (the connect page's button, the tray toggle):
  // all of them go through the same last-request-wins slot with no settle
  // delay. There is deliberately no UI timer behind this — the settle is the
  // session worker waiting on the request slot's condition variable, so it
  // works identically from every surface and thread that can issue a connect.
  void ConnectFromRow(const urnet::ConnectLocation& location);
  void ConnectBestAvailableFromRow();
  // Own presentation-only view controllers only while the WinUI window is
  // visible. The DeviceRemote and service tunnel remain alive in the tray.
  //
  // NON-BLOCKING (D4). The caller is the XAML thread on every window
  // show/hide/minimize, and the work behind this — listener unsubscribes and
  // view-controller closes on the way down, subscribes on the way up — is a
  // series of synchronous session rpcs behind mutex_, a lock the session
  // worker holds across whole bootstraps. Against a DYING service each of
  // those rpcs blocks until the transport notices, which is how Windows came
  // to kill this app as AppHangB1 three times, 4-5s after each daemon death.
  // This records the desired state and returns; the presentation worker
  // applies it (last write wins).
  void SetPresentationActive(bool active);

  void SetAuthStateHandler(AuthStateHandler h) { onAuth_ = std::move(h); }
  bool AuthEventIsCurrent(std::uint64_t epoch) const {
    return (IsAccountSignIn(epoch) ? accountSignIn_.load(std::memory_order_acquire)
                                   : signOutRun_.Epoch()) == epoch;
  }
  void SetAuthInvalidHandler(AuthInvalidHandler h) { onAuthInvalid_ = std::move(h); }
  void SetAccountSignInRequiredHandler(AccountSignInRequiredHandler h) {
    onAccountSignInRequired_ = std::move(h);
  }
  void SetJwtRefreshedHandler(JwtRefreshedHandler h) { onJwtRefreshed_ = std::move(h); }
  void SetTunnelStateHandler(TunnelStateHandler h) { toldTunnel_.SetTell(std::move(h)); }
  // Live stats push (connection/throughput/provide). Fired on SDK listener
  // callbacks and on this object's own threads, never on the UI thread; the UI
  // marshals to its thread, applies the snapshots in read order
  // (LiveStats::readSequence) and applies visibility gating.
  void SetStatsHandler(StatsHandler h) { onStats_ = std::move(h); }
  // Read a fresh snapshot and push it through the stats handler, exactly like
  // an SDK listener firing, and return at once: the read runs on the stats
  // publish worker, since its DeviceRemote getters wait on the device's state
  // lock, which a connect write holds through its rpc for up to the rpc
  // timeout. Requests while a read runs fold into one more read. For the
  // window's resync when it shows, reaching every consumer (window AND tray)
  // through the one existing path instead of a side-channel that could
  // disagree with it. Any thread.
  void RepublishStats() { statsPublisher_.Request(); }

  // ---- connect drawer (stats cards + sheets) -------------------------------
  // Push handlers, set once by the window; fired on SDK callback threads, and
  // with mutex_ held on the caller's thread for SubscribeDrawer's seeds and for
  // a write the caller made: a DeviceRemote tells a write's listeners from the
  // setter (sdk device_remote_setting_state.go), so SetBlockerEnabled fires the
  // blocker handler on the UI thread. A handler only marshals.
  void SetThroughputHandler(ThroughputHandler h) { onThroughput_ = std::move(h); }
  void SetContractRowsHandler(ContractRowsHandler h) { onContractRows_ = std::move(h); }
  void SetBlockActionsHandler(BlockActionsHandler h) { onBlockActions_ = std::move(h); }
  void SetBlockStatsHandler(BlockStatsHandler h) { onBlockStats_ = std::move(h); }
  void SetSplitRulesHandler(SplitRulesHandler h) { onSplitRules_ = std::move(h); }
  void SetDnsSettingsHandler(DnsSettingsHandler h) { onDnsSettings_ = std::move(h); }
  void SetDnsStatusHandler(DnsStatusHandler h) { onDnsStatus_ = std::move(h); }
  void SetProvideShareStatusHandler(ProvideShareStatusHandler h) {
    onProvideShareStatus_ = std::move(h);
  }
  // The Hotspot proxy sheet's ProxyViewController (sdk proxy_view_controller.go):
  // open, and started, so the device pushes the usage about once a second,
  // while the sheet shows and the window presents with a session, the DNS
  // editor's lookups' twin; closed with the sheet, a hide or the session, and
  // opened again on the next session's device while the sheet still shows. Each
  // change is read whole and pushed through the handler. Returns at once: the
  // open and the close run off the caller's thread.
  void SetProxyDevicesHandler(ProxyDevicesHandler h) { onProxyDevices_ = std::move(h); }
  void SetProxyDevicesShown(bool shown);
  // A join notification's link (urnetwork://hotspot-proxy/devices, with a
  // device or without), from the tray's notification or protocol activation:
  // kept for the sheet's controller and handed to it (OpenLink) as it opens,
  // or at once while it is open, which brings the link's device first. A
  // sheet that closes first drops it. It only opens the screen and names a
  // device; it never acts on one. Returns at once.
  void OpenHotspotProxyLink(const std::string& link);
  // Windows' answer for the app's notifications (the tray's are toasts),
  // read now and told to the sheet's controller (SetSystemNotificationsAllowed),
  // which decides the warning: as it opens, as the window comes to the front,
  // and at the sheet's re-reads, since Windows tells no change of its switches.
  // Nothing with no controller open. Returns at once.
  void ReportHotspotProxyNotificationsAllowed();
  // The join notification's feed: session-scoped, so it follows joins while the
  // window is hidden; the app posts it (AppController).
  void SetProxyDeviceJoinedHandler(ProxyDeviceJoinedHandler h) {
    onProxyDeviceJoined_ = std::move(h);
  }
  // The DNS editor's blocked lookups count (connect ADBLOCK3RD I3), read while
  // the editor shows it: off the caller's thread, by the session's device
  // handle through the c abi, and answered through the handler. Requests
  // coalesce into one read; with no session nothing is read.
  void SetDnsBlockedCountHandler(DnsBlockedCountHandler h) { onDnsBlockedCount_ = std::move(h); }
  void RequestDnsBlockedCount() { dnsBlockedCountReader_.Request(); }
  // The DNS editor's live lookups (sdk DnsLookupViewController), the twin of
  // the local traffic list's block actions: the view controller is open while
  // the editor shows and the window presents with a session, opened beside the
  // block action view controller and closed with it, and its lookups are
  // pushed through the handler as the block actions are. Returns at once: the
  // open and the close run off the caller's thread. A close pushes an empty
  // list.
  void SetDnsLookupsHandler(DnsLookupsHandler h) { onDnsLookups_ = std::move(h); }
  void SetDnsLookupsShown(bool shown);
  // Whether the editor's list is at the top of its lookups, which the view
  // controller is told: away from the top it holds the list still and counts
  // the newer lookups, which the pushes carry as the pending count, and back
  // at the top it shows them all. The editor reports it as it opens, at the
  // top, and at each change. Returns at once, as above.
  void SetDnsLookupsAtTop(bool atTop);
  void SetBlockerEnabledHandler(BlockerEnabledHandler h) { onBlockerEnabled_ = std::move(h); }
  // RequestDrawerSeed's answer, on the seed reader's thread; it only marshals.
  using DrawerSeedHandler = std::function<void(DrawerSeed)>;
  void SetDrawerSeedHandler(DrawerSeedHandler h) { onDrawerSeed_ = std::move(h); }
  // Reads the DrawerSeed off the caller's thread and hands it to the handler;
  // returns at once. Requests coalesce into one read, which answers the last.
  void RequestDrawerSeed() { drawerSeedReader_.Request(); }
  // The kill switch, the provide control mode and the performance settings as
  // the app last stored them: its own setters keep LocalState first, and the
  // session bootstrap restores the device from it, so a window that shows
  // reads them here instead of from the device (CurrentKillSwitch and its
  // siblings ask the DeviceRemote, which a held command keeps for the rpc
  // timeout). No rpc, no mutex_ and no file read: each answers from the
  // stored settings as a read off the UI thread last found them
  // (StoredSettings), and asks that read again, so a change no read follows is
  // in a later answer. Safe on the UI thread.
  bool StoredKillSwitch();
  // Tells the connect page's kill switch notice the stored kill switch a read
  // published, when it differs from the one before: after the app's own write
  // (SetKillSwitch: the Settings toggle, the tray's lift), a sign-out's wipe,
  // or a read again that found it changed. Called on the thread that
  // published, under no lock of this host's: the page marshals to its own.
  void SetStoredKillSwitchHandler(std::function<void(bool killSwitch)> handler);
  // The system stop as the service's last status said it
  // (TunnelStatus::system_stopped; owner decision 2026-12-18): an administrator
  // stopped the service, and the kill switch holds nothing until the user
  // connects. The connect page's notice shows it in the kill switch notice's
  // place (urnet::systemStopNoticeVisible). Lock-free; safe on the UI thread.
  bool ServiceSystemStopped() const { return lastServiceSystemStopped_.load(); }
  // Tells the connect page each change of it, on the thread that adopted the
  // status, under no lock of this host's: the page marshals to its own.
  void SetServiceSystemStoppedHandler(std::function<void(bool systemStopped)> handler);
  // ---- the Appearance setting (Theme.h) ----
  // The appearance the local state keeps (urnet::AppearanceAuto, Dark or
  // Light), across a sign-out and signed out too; Auto before Initialize or
  // when it does not read. The sdk reads one small file and takes no lock for
  // it, and this host takes only the read handle's, so the UI thread asks it,
  // once, before the window is built.
  std::string StoredAppearance() const;
  // Stores the appearance on the file worker (PostFileWork): the sdk's write
  // takes its auth state lock, which a sign-in's write holds through its sync
  // to disk, so the UI thread never waits for it.
  void SetAppearance(std::string appearance);
  // Tells the theme the appearance the local state keeps when it changes under
  // the app: the sdk's listener (on the writer's thread; the app's own writes
  // are not told back), and the local state a new network space brings
  // (ApplyNetworkServer). Under no lock of this host's; the caller marshals.
  void SetAppearanceHandler(std::function<void(std::string appearance)> handler);

  // ---- the exit filter status (sdk Device.GetExitFilterStatus) ----
  // What the session's device says of the exits the Advanced settings allow
  // (urnet::ExitFilterStatus*), for the Advanced row's line: "" with no
  // session, read when a session starts (off its pass: the getter is an rpc)
  // and kept by the device's listener.
  std::string ExitFilterStatus() const;
  // Told each change, on the thread that saw it, under no lock of this host's.
  void SetExitFilterStatusHandler(std::function<void(std::string status)> handler);
  // X's hand-back of a claim on a network's name, whole: for the page of the name
  // (Sidecar/Areas/Account/NameScreen.cpp).
  void SetNameReturnHandler(std::function<void(std::string url)> handler);

  // ---- the Advanced panel (sdk Device.OpenAdvancedSettingsViewController) ----
  // One controller, open while the window presents with a session, as the
  // connect screen is (SubscribeDrawer, ClosePresentationLocked): the connect
  // pane's Advanced row draws its chips from it, and the editor all of it while
  // it shows. Every rule of the panel is the controller's: the settings with
  // their steppers' bounds and the row's chips, which rows pick and why one is
  // greyed, the carriers (asked only while the picker wants them), Fixed IP's
  // backup, the exit filter status, and the speed check with its button and
  // its rows as they draw; nothing here decides. Kept open it asks nothing of
  // the api: the settings, their bounds and chips are local reads made as it
  // opens, so its snapshot read right after is loaded, and goes to the page at
  // once. Then each snapshot its listener hears, on the sdk's thread, under no
  // lock of this host's: the page marshals. A session that ends closes it, and
  // the page hears an empty snapshot (not Loaded).
  void SetAdvancedSettingsHandler(std::function<void(urnet::AdvancedSettingsSnapshot)> handler);
  // The newest snapshot handed on, empty (not Loaded) with none: a copy, safe
  // on the UI thread, for a row or an editor built before the next push.
  urnet::AdvancedSettingsSnapshot AdvancedSnapshot();
  // Runs `action` on the open controller on the write worker, in the order
  // posted; dropped, and logged by `what`, with none open. Each action returns
  // at once and runs on the controller's own goroutine; its snapshot follows.
  void PostAdvancedAction(const char* what,
                          std::function<void(urnet::AdvancedSettingsViewController const&)> action);
  // Whether the panel's carrier picker shows: the controller asks for the
  // carriers only then (sdk SetCarriersWanted). Kept here, so a controller
  // opened again under the picker (the drawer's bring-up, a new session)
  // wants them too. Posted only when it changes. Any thread.
  void SetAdvancedCarriersWanted(bool wanted);

  // ---- the earnings email row (sdk Api.OpenAccountPreferencesViewController) ----
  // The account Settings switch for the epoch earnings email, beside product
  // updates (owner, 2026-12-09: "Keep it, add a toggle (Recommended)"). One
  // controller per sign-in, on the Api, not the device, so the row reads with
  // no tunnel up: providers who run disconnected are the ones the email goes
  // to. The page's first read while signed in opens and starts it, which reads
  // the setting (RefreshEarningsEmail); a sign-out closes it, and so does a new
  // Api (another network server), the next read opening one on that. Every
  // rule is the controller's: whether the row is drawn, one change at a time,
  // the switch moving only with the server's answer, a read that lands during
  // a change dropped, and the error a change ends with; nothing here decides.
  // Its calls return at once (the reads and changes run on its goroutines), so
  // all of these are safe on the UI thread, where they run, as the opens and
  // closes do.
  //
  // The handler is told each change of the row on the thread that saw it (an
  // sdk goroutine, or the caller of UpdateEarningsEmail for the change's first
  // push), and the controller's open and close on theirs, under no lock of
  // this host's but the mutex_ a network switch holds. It only marshals, and
  // the page reads the row back (EarningsEmail): the controller tells changes
  // from more than one goroutine, so a push can land after a newer one, and a
  // read draws the row as it is.
  void SetEarningsEmailHandler(std::function<void()> handler);
  // what the row draws, as the controller holds it
  struct EarningsEmailRow {
    urnet::EarningsEmailView view;
    // the last change's error (urnet::EarningsEmailError*), "" for none
    std::string error;
  };
  // the row now; not drawn before the first read lands, or signed out
  EarningsEmailRow EarningsEmail();
  // reads the setting again, opening the controller first when none is open
  // on this Api; signed out, closes it
  void RefreshEarningsEmail();
  // the switch moved: nothing changes unless the row is drawn and no change is
  // on its way
  void UpdateEarningsEmail(bool checked);
  std::string StoredProvideControlMode();
  PerformanceSettings StoredPerformanceSettings();
  void SetExtenderStatusHandler(ExtenderStatusHandler h) {
    onExtenderStatus_ = std::move(h);
  }
  void SetAlwaysUseExtendersHandler(AlwaysUseExtendersHandler h) {
    onAlwaysUseExtenders_ = std::move(h);
  }
  void SetExtenderProvideStatusHandler(ExtenderProvideStatusHandler h) {
    onExtenderProvideStatus_ = std::move(h);
  }
  void SetProviderThroughputHandler(ProviderThroughputHandler h) {
    onProviderThroughput_ = std::move(h);
  }
  void SetProviderOnlyStatusHandler(ProviderOnlyStatusHandler h) {
    onProviderOnlyStatus_ = std::move(h);
  }
  void SetTransportDistributionHandler(TransportDistributionHandler h) {
    onTransportDistribution_ = std::move(h);
  }
  void SetTransportSettingsHandler(TransportSettingsHandler h) {
    onTransportSettings_ = std::move(h);
  }
  // Set once, before Initialize (AppController::Start).
  void SetTransportDelayHandler(TransportDelayHandler h) { onTransportDelay_ = std::move(h); }
  // Reads the device's transport delay again, off the caller's thread, and
  // pushes it if it changed. The listener carries the numbers only with a
  // change of level or fallback (connect/DELAY.md §10.3), so a surface that
  // shows the numbers asks for fresh ones. Coalesced; returns at once.
  void RefreshTransportDelay() { transportDelayReader_.Request(); }
  // Set once, before Initialize (AppController::Start).
  void SetClientLimitHandler(ClientLimitHandler h) { onClientLimit_ = std::move(h); }
  // Ends the session device's client limit hold so it dials the platform again
  // at once (Device.RetryClientLimit, over the rpc to the service's device),
  // off the caller's thread: the notice's Retry, and the plan turning Pro after
  // an upgrade. The sdk ends at most one hold per ClientLimitRetryMinInterval
  // (30 s) and none with no hold in force, so a repeated press cannot become a
  // retry storm against the limit; a refusal starts a new hold, which the feed
  // reports. Nothing with no session. Coalesced; returns at once.
  void RetryClientLimit() { clientLimitRetrier_.Request(); }
  // Ends the hold at once after a change that raised the limit: the plan
  // turning Pro after an upgrade (Device.RetryClientLimitAfterChange). Unlike
  // RetryClientLimit, the sdk starts its retry floor over, so retries refused
  // before the purchase never keep a paid plan waiting out the hold; it allows
  // one such retry per 30 s. A service on an older sdk gets RetryClientLimit
  // instead (the sdk's remote device falls back). Coalesced; returns at once.
  void RetryClientLimitAfterChange() { clientLimitChangeRetrier_.Request(); }

  // ---- the device list (ManageDevicesSheet; client limit SDK-API.md) ----
  // What the sheet renders: every snapshot of the list it has open.
  struct ManageDevicesUpdate {
    urnet::ManageDevicesSnapshot snapshot;
    // the list holds a network credential to list and remove devices with
    bool canManage = false;
  };
  using ManageDevicesHandler = std::function<void(ManageDevicesUpdate)>;
  // Opens the sdk's device list for the sheet, one at a time (a second
  // replaces the first): on the session's device while there is one, so a
  // removal that frees a slot ends the device's client limit hold at once (the
  // sdk retries it); else on the in-process Api with the stored sign-in token,
  // where there is no device to add again. `forSignIn`: the list of the sign-in
  // the network's client limit refused last (HasRefusedSignIn), on the Api with
  // that sign-in's token, whose removal runs its registration again; nothing
  // without one. Every snapshot goes to `handler` on an sdk thread (it only
  // marshals), the first as soon as the list is open. A teardown of the session
  // a list was opened on opens it again on the Api, so the sheet keeps a list.
  // Opened on the writer worker: the device is read under mutex_.
  void OpenManageDevices(bool forSignIn, ManageDevicesHandler handler);
  // The open list's Refresh and RemoveDevice: the sdk runs each on a goroutine
  // of its own, so both return at once.
  void RefreshManageDevices();
  void RemoveManagedDevice(const std::string& clientId);
  // The open list's search, filter ("all", "connected") and the rows past an end of what
  // it holds: the sdk waits for the typing to rest and makes one read at a time.
  void SearchManagedDevices(const std::string& search);
  void FilterManagedDevices(const std::string& filterId);
  void LoadManagedDevices(bool after);
  // The sheet closed: the open list is closed, and its handler hears nothing
  // more.
  void CloseManageDevices();
  // ---- the tray menu's network rows (NetworkMenuPresentation.h) ------------
  //
  // The sdk's NetworkMenuViewController on the account api (owner,
  // 2026-12-01): this device, the network's other devices and its listeners,
  // which it reads only while the menu shows, at most once a minute. It opens
  // at a signed-in menu's first opening, again for a new Api, and closes at
  // the sign-out. These take networkMenuMutex_ alone, never mutex_, which a
  // session pass holds through its rpcs: the tray calls them on the UI thread.
  // `sidecar` is the app's open sidecar, or null: with one the menu has its
  // listeners too (the sdk's OpenNetworkMenuViewControllerWithSidecar), and
  // without one it is the network's devices alone. Another one, or none after
  // one, opens the controller again. The sdk's own daemon form does not serve
  // this menu: it says "unavailable" until the daemon answers and again at each
  // close, and this menu takes its submenus once, as it opens.
  void NetworkMenuOpened(const std::shared_ptr<const urnet::Sidecar>& sidecar);
  void NetworkMenuClosed();
  // The newest snapshot in plain values; inactive signed out.
  networkmenu::Snapshot NetworkMenu();
  // ---- the sidecar (Sidecar/Host/SidecarHost.h) -----------------------------
  //
  // Whether the sidecar's screens show, and their shell, for the sign-in of `epoch`:
  // the sdk's one rule for every app, closed until the network's answer opens it. A
  // developer's build opens it with URNETWORK_SIDECAR_SHELL=1. Empty where the
  // sign-in has passed meanwhile.
  urnet::SidecarShellViewController OpenSidecarShell(std::uint64_t epoch);
  // This computer's sidecar daemon for the sign-in of `epoch`: the sdk runs it in
  // this process where the person's own `ur` runs none, so this is called only behind
  // the sidecar's gate. Empty where the sign-in has passed meanwhile. These four take
  // mutex_, which a session pass holds through its rpcs: never on the UI thread. The
  // caller closes it. With it the member's Api, which the sidecar's controllers open
  // on too.
  std::pair<urnet::SidecarDaemon, urnet::Api> OpenSidecarDaemon(std::uint64_t epoch);
  // The same while nobody is signed in, for the page of a deleted account alone. It runs
  // nothing by itself. Empty where somebody is signed in. The caller closes it.
  urnet::SidecarDaemon OpenSignedOutDaemon();
  // The Api of the sign-in of `epoch`, for the sidecar controllers that need no
  // daemon. Empty where the sign-in has passed meanwhile.
  urnet::Api OpenMemberApi(std::uint64_t epoch);
  // Gives the sidecar the session's device, whose service forwards for it; without
  // a session this does nothing, and SetSidecarDeviceHandler says when there is one.
  void BindForwardingDevice(const urnet::Sidecar& sidecar);
  // The same device for a message to support, whose service adds its own logs; without a
  // session, nothing.
  void GiveLogDevice(const urnet::SidecarSupportViewController& controller);
  // A session's device was made; called on the thread that made it, inside mutex_.
  void SetSidecarDeviceHandler(std::function<void()> handler) { onSidecarDevice_ = std::move(handler); }
  // A sign-in the network's client limit refused is kept, so its device list
  // can run its registration again after a removal (RegisterNetworkClient):
  // true while there is one. A sign-in that goes through, another sign-in and
  // a sign-out end it.
  bool HasRefusedSignIn() const;
  void SetLocationsHandler(LocationsHandler h) { onLocations_ = std::move(h); }
  void SetPeersHandler(PeersHandler h) { onPeers_ = std::move(h); }
  // The network has too many devices for the live list of peers: it stays empty, and
  // Manage devices lists them. Read with each push of the peers.
  bool PeersListOff() const { return peersListOff_.load(); }
  // R4: a SECOND, independent subscriber to the same two feeds.
  //
  // The chooser sheet owns the handlers above, and the Network destination is a
  // second live consumer of exactly the same pushes - it IS the chooser, as a
  // page. One slot cannot serve both: whichever of the two set it last would
  // silently unsubscribe the other, and the failure mode is a location list that
  // never updates, which reads as a hang rather than as a bug.
  //
  // Deliberately a second SLOT rather than a subscription list. There are
  // exactly two consumers, both owned by the window for the window's lifetime,
  // and a list would need removal tokens and a lock for no behaviour anyone
  // wants. Both are invoked on the SDK callback thread, observer first, with the
  // payload COPIED to the observer and moved into the handler - so neither can
  // observe the other's move.
  void SetLocationsObserver(LocationsHandler h) { onLocationsObserver_ = std::move(h); }
  void SetPeersObserver(PeersHandler h) { onPeersObserver_ = std::move(h); }
  void SetRemoteChangedHandler(RemoteChangedHandler h) { onRemoteChanged_ = std::move(h); }
  void SetProviderLocationsHandler(ProviderLocationsHandler h) {
    onProviderLocations_ = std::move(h);
  }
  void SetProviderIdentitiesHandler(ProviderIdentitiesHandler h) {
    onProviderIdentities_ = std::move(h);
  }
  void SetProviderSelectionHandler(ProviderSelectionHandler h) {
    onProviderSelection_ = std::move(h);
  }

  // ---- provider locations (the "Connected to N providers" detail sheet) -----
  // The rows come from ProviderLocationsViewController::getProviderLocations:
  // the same window Device::getConnectedProviderLocations reports, in the SDK's
  // shared DISPLAY ORDER (west to east about the providers' centroid, then the
  // ones with no coordinates), so the list reads left to right in the order the
  // globe's wheel steps through. The change listener is signal-only -- so the
  // getter is re-read on every notify and the result compared BY VALUE before
  // anything is published (the SDK re-emits on every window event, and the rows
  // also carry a per-second duration clock, so an identity compare would thrash
  // the UI).
  std::vector<ProviderLocationRow> CurrentProviderLocations();
  // The providers with an identity-verified e2e session, joined by egress
  // client id onto the provider-locations rows to badge the encrypted ones.
  // Same signal-only-listener + value-compare discipline as the locations feed.
  // The rows are the sdk PostQuantumIdentityViewController's, with the
  // canonical hash and its display forms.
  std::vector<ProviderIdentityRow> CurrentProviderIdentities();
  // The SDK's PostQuantumIdentityViewController for this session: the device's
  // own identity row and the providers' (getOwnIdentity,
  // getProviderIdentityRows), whose hash forms every app draws as they are,
  // and the listener Settings > Post-quantum identity follows while it shows.
  // A SHARED reference, as ExtenderController's: its getters are DeviceRemote
  // rpcs a caller makes off the UI thread, and the teardown may drop the
  // host's reference meanwhile. Null with no presented session.
  std::shared_ptr<urnet::PostQuantumIdentityViewController> PostQuantumIdentityController();
  // Drop a provider by its EGRESS client id and stop it being re-discovered for
  // the rest of this connection. Returns at once, as the drawer mutations do:
  // the removal is an rpc to the service, so it runs on the write worker
  // (OrderedWorker.h), after every write made before it. A removed selection
  // moves there, and comes back through SetProviderSelectionHandler.
  void RemoveConnectedProvider(const std::string& clientId);

  // ---- the globe's selection and scroll wheel ------------------------------
  // The SDK's shared ProviderLocationsViewController, which every URnetwork app
  // binds so they all traverse the globe identically. StepProviderSelection
  // moves along the plottable providers ordered west to east relative to their
  // centroid and CLAMPS at the ends: stepping past the extreme west or east
  // sticks there instead of cycling round the globe. Removing the selected
  // provider hands the selection to the NEAREST one left. Changes arrive
  // through SetProviderSelectionHandler; "" means nothing is selected.
  //
  // Safe on the UI thread: they reach the view controller through
  // ProviderLocationsController(), never under mutex_, which a session pass
  // holds through a whole bring-up, and the selection is the controller's own
  // state, so they make no rpc.
  std::string SelectedProviderClientId();
  void SetSelectedProviderClientId(const std::string& clientId);
  void StepProviderSelection(int steps);

  // ---- "Stay on this exit" (connect EXTENDER.md K10) ------------------------
  // The SDK's decision, through the same controller and on the same terms as
  // the selection calls above (the device getters they read answer at once):
  // what the provider's row shows (urnet::StayOnExit*, and the extender the
  // stay goes through), the location a stay connects to (the provider alone,
  // by client id, as a public exit, through the extender the stay pins;
  // nullopt when the connection already stays on it), and the extender the
  // current location's stay pins ("" for none).
  struct StayOnExitView {
    std::string state;
    std::string extenderIp;
  };
  StayOnExitView StayOnExitOf(const std::string& clientId);
  std::optional<urnet::ConnectLocation> StayOnExitLocation(const std::string& clientId);
  std::string StayingExtenderIp();

  // Snapshots on demand (seed / resync when the window shows).
  std::vector<urnet::ThroughputPoint> CurrentThroughputPoints(int64_t& windowSeconds);
  std::vector<ContractPeerRow> CurrentContractRows();
  // Contract-details sheet surface into the single-feed view controller, which
  // owns the ordering, the scrolled-away freeze, and the pending count. The
  // sheet reports its scroll position and reads the "N new" count; the ordered
  // rows arrive via SetContractRowsHandler / CurrentContractRows.
  void SetContractsAtTop(bool atTop);
  int64_t ContractsPendingCount();
  std::vector<BlockActionItem> CurrentBlockActions();
  void CurrentBlockCounts(int64_t& allowed, int64_t& blocked);
  std::vector<SplitRule> CurrentSplitRules();
  std::optional<urnet::DnsResolverSettings> CurrentDnsSettings();
  std::optional<urnet::DnsResolverStatus> CurrentDnsStatus();
  bool CurrentBlockerEnabled();
  // The always use extenders setting: the session's device's, else the
  // account's saved setting (StoredAlwaysUseExtenders).
  bool CurrentAlwaysUseExtenders();
  // The account's saved always use extenders setting, which the next session's
  // device starts with. A LocalState read: no rpc, no mutex_.
  bool StoredAlwaysUseExtenders();
  // The last published transport distribution (TRANSPORTSTATS). A cache read
  // like CurrentSplitRules, no rpc: the value is refreshed by PublishThroughput
  // on every throughput tick.
  TransportDistributionSnapshot CurrentTransportDistribution();
  // The last published extender status (K4). A cache read like the
  // distribution above: the value is refreshed by the SDK's once-a-second
  // change listener, never by polling.
  ExtenderStatusView CurrentExtenderStatus();
  // The last published provider extender status (N7), the same kind of cache
  // read: refreshed by the device's change listener, never by polling. With no
  // session it is the provider-only device's, as the last get_provider_stats
  // answer said (providerOnly).
  ExtenderProvideStatusView CurrentExtenderProvideStatus();
  // The last published statistics feed (O8), with the distribution and the
  // provider-stats reading engaged: the seed when the Earnings page is built and
  // when it shows. A cache read under the drawer lock, no rpc.
  ProviderThroughputSnapshot CurrentProviderThroughput();
  // ---- the provider-only device's provider status (P008, no session) --------
  //
  // With no session the Earnings provider status cannot come from a
  // ProviderStatusViewController: the sdk opens one only on a device, and the
  // provider is the service's provider-only device. So this reads the same
  // GET /network/provider-status on the api, at the controller's cadence, and
  // keeps the row whose client id the service reports for its device
  // (get_provider_stats): providerstatus::Readings.
  //
  // Wanted while the Earnings destination shows with providing enabled, the
  // window presents and there is no session — the controller's started state.
  // A want polls at once and then about once a minute; an unwant drops the poll
  // in flight and keeps the snapshot, as the controller's stop() does. The
  // readings reset when the provider-only device stops being the provider (a
  // session, or no device), and say the status is unavailable while the
  // service reports no statistics (an older service, or no device running).
  // Both calls take only a light lock: safe on the UI thread.
  void SetProviderOnlyStatusWanted(bool wanted);
  ProviderOnlyStatus CurrentProviderOnlyStatus();
  // The SDK's ExtenderViewController for this session (K6, K7): the settings
  // form, the share payload and the import all go through it, so every app
  // applies one implementation of those rules. Null with no session -- the
  // controller is opened from the device, and the account section shows the
  // NoDevice state rather than an editable form backed by nothing.
  // A SHARED reference, not a raw pointer into the host's own storage.
  //
  // This is the one view controller a caller uses from a BACKGROUND thread: the
  // account section's settings read and save, and the share/import sheets, all
  // hop off the UI thread for what are DeviceRemote rpcs. Handing out a raw
  // pointer meant the teardown could run `urnet_release` on the handle between
  // the caller's null check and its call. Holding the shared_ptr for the
  // duration of the call keeps the C handle registered; ClosePresentationLocked
  // still close()s the controller, which is what stops the Go side, and the
  // last reference releases the handle when the call in flight returns.
  //
  // Null with no session -- the controller is opened from the device, and the
  // account section shows the NoDevice state rather than an editable form
  // backed by nothing.
  // The LEGACY single private extender (K6: "stays as an advanced field with
  // its exclusive override") is read and saved through this controller too
  // (getPrivateExtender, setPrivateExtender): the sdk's one save, in place on
  // the device's space, with nothing written for an unchanged value.
  std::shared_ptr<urnet::ExtenderViewController> ExtenderController();
  // "Reset extenders" (Account > Extenders; connect EXTENDER.md E7): this
  // installation's extender state back to a fresh install's. The app's own
  // space resets first (NetworkSpace::resetExtenders): everything it learned
  // about extenders is cleared, the extenders a user added go -- the manual
  // hosts, the private extender above, the dns name, gossip url and root keys
  // back to their defaults -- and the values are persisted with the reset's
  // id, which the service imports with the space at its next start. Then the
  // service is handed the id (reset_extenders), so the space its session's
  // device and its provider-only device run in resets at once. Like the
  // private extender it needs no session. A live extender path keeps running;
  // every new extender dial draws from the fresh directory.
  //
  // Synchronous: the space's reset joins its extender network client and the
  // pipe call can wait behind a start_tunnel, so callers run it off the UI
  // thread. False when the app's own space could not be reset (no space, or
  // the call threw). The service's answer is logged rather than returned: a
  // service busy with a tunnel operation is sent the reset once more when that
  // operation ends (Common/ExtenderReset.h, QueueExtenderResetResend), and the
  // next import of the space carries the reset to a service that did not take
  // it.
  bool ResetExtenders();
  // ---- VLESS (Settings > VLESS and the login screen's network sheet) -------
  // One VLESS server in the ACTIVE network space's values, which the space's
  // client strategy dials through while it is on and valid (sdk
  // vless_settings.go). Like the private extender above it needs no session:
  // the login screen edits it before sign-in. A save applies in place -- the
  // space, a DeviceRemote bound to it and everything derived from it stay
  // valid -- and the service imports the space at its next tunnel start
  // (StartTunnel.network_space_json), which is why the sheet says so.
  //
  // The space calls take mutex_, which a session bootstrap holds for its whole
  // length, and every call crosses the C ABI, so callers run them off the UI
  // thread (VlessSheet).
  //
  // The space's settings, or the sdk's new-form defaults when it has none;
  // nullopt with no space or when the read failed.
  std::optional<urnet::VlessSettings> CurrentVlessSettings();
  // Saves them to the space: "" when saved, a vless_error_* id when the sdk
  // refused enabled settings that do not validate (nothing is saved then),
  // nullopt when the call could not run (no space, or it threw).
  std::optional<std::string> SetVlessSettings(const urnet::VlessSettings& settings);
  // A vless:// share link read into settings (enabled), or its error id;
  // nullopt when the call failed.
  std::optional<urnet::VlessLinkResult> ParseVlessLink(const std::string& link);
  // The share link of the settings; "" when they do not validate or the call
  // failed (ValidateVlessSettings tells the two apart).
  std::string VlessSettingsLink(const urnet::VlessSettings& settings);
  // "" when the settings can be dialed (enabled or not), else the error id of
  // the first problem; nullopt when the call failed.
  std::optional<std::string> ValidateVlessSettings(const urnet::VlessSettings& settings);
  // ---- bootstrap DNS-over-HTTPS servers (Account > Extenders and the login
  //      screen's network sheet; sdk control_doh_ui.go) -----------------------
  // `https://<ip literal>/<path>` servers in the active network space's values,
  // tried ahead of the built-in DoH servers for the lookups of the space's own
  // names, for networks that block the built-in ones. Like VLESS above they
  // need no session -- a fresh install behind such a network cannot sign in
  // without them -- and a save applies in place. Unlike VLESS a save also goes
  // to the service at once (QueueIngressDnsLocked), whose running session takes
  // them in place too; a service that does not take them takes them with the
  // space at its next tunnel start. The same lock and C ABI rule: callers run
  // these off the UI thread (ControlDohBlock).
  //
  // The space's servers, v4 then v6, normalized; empty is the built-in servers
  // alone. nullopt with no space or when the read failed.
  std::optional<std::vector<std::string>> CurrentControlDohUrls();
  // Saves them to the space: "" when saved (an empty list clears them), a
  // control_doh_error_* id when a line does not validate or there are too many
  // (nothing is saved then), nullopt when the call could not run.
  std::optional<std::string> SetControlDohUrls(const std::vector<std::string>& urls);
  // The sdk's preset for a country (ExtenderPresentation.h
  // kControlDohChinaCountryCode), v4 first; empty when there is none or the
  // call failed. Touches no host state.
  std::vector<std::string> RegionalControlDohUrls(const std::string& countryCode);
  // ---- the connection region (ingress country; ConnectionRegion.h) ---------
  // Where the user says they connect from, a value of the active network
  // space: it picks the resolvers for the space's own names (api, connect,
  // extender), never the tunnel's DNS. Local only, applies in place from the
  // next lookup, in this process and, through QueueIngressDnsLocked, in the
  // service's session and provider-only device, which is what the "Can't reach
  // URnetwork" prompt over a stalled session relies on. The same lock and C
  // ABI rule as above: callers run these off the UI thread
  // (ConnectionRegionBlock).
  //
  // The stored lower-case code, "" undisclosed; nullopt with no space or when
  // the read failed.
  std::optional<std::string> GetIngressCountryCode();
  // Stores `code` ("" undisclosed) and answers what was stored (an unknown code
  // stores ""); nullopt when the call could not run.
  std::optional<std::string> SetIngressCountryCode(const std::string& code);
  // Touch no host state: the regions with a recommendation, and a region's
  // encrypted (DoH) resolvers and unencrypted last resort. Empty on failure.
  std::vector<std::string> IngressCountryCodes();
  // The connection region picker's codes in the sdk's order
  // (ConnectionRegionOrder): "" (Other / Undisclosed) first, then `codes` by
  // `names` (UTF-8, paired by index), collated for `languageTag`. Empty on
  // failure.
  std::vector<std::string> ConnectionRegionOrder(const std::vector<std::string>& codes,
                                                 const std::vector<std::string>& names,
                                                 const std::string& languageTag);
  std::vector<std::string> IngressDohUrls(const std::string& code);
  std::vector<std::string> IngressPlainDnsServers(const std::string& code);
  // The client / provider transport policy: the device's when there is a
  // session (offline the DeviceRemote answers with the pending or last known
  // policy), else the app LocalState mirror (see ApplyTransportSettings), else
  // nullopt (never edited -> the SDK default stands; the editor falls back to
  // urnet::defaultTransportSettings()).
  std::optional<urnet::TransportSettings> CurrentTransportSettings(TransportSettingsKind kind);
  // Runtime Auto eligibility reported by the service process that owns the
  // memory budget. There is no app-side fallback: without a live/last-known
  // device status the editor simply omits constraint indicators.
  std::optional<urnet::TransportStatus> CurrentTransportStatus(TransportSettingsKind kind);
  PerformanceSettings CurrentPerformanceSettings();

  // Drawer mutations, called from the UI thread. Each returns at once: the
  // write runs on this object's write worker (OrderedWorker.h), after every
  // write made before it, because it takes mutex_ (held across whole
  // bootstraps and connect passes) and a DeviceRemote setter holds the
  // device's state lock through its rpc, up to the rpc timeout. What a write
  // changes comes back through the handlers below, from that worker.
  // Connection mode / fixed ip / strong anonymization / post quantum -> device
  // performance profile. Always writes a profile — Auto carries window_type
  // "auto" with no window size — so the orthogonal settings (allowDirect,
  // postQuantum) persist and apply in every mode (macOS DeviceManager
  // createPerformanceProfile parity). Persisted in the app LocalState.
  void SetPerformanceSettings(const PerformanceSettings& settings);
  // Ad/tracker blocker: the device applies and persists it; the app stores nothing.
  void SetBlockerEnabled(bool on);
  // Always use extenders (sdk EXTENDER-ALWAYS.md), the extender panel's
  // switch: while it is on the device connects only through extenders. It is
  // always available (owner, 2026-12-04). With a session it goes to the
  // session's device, which applies it, and the DeviceRemote keeps it in the
  // app's local state and replays it to every session's device. With none it
  // is saved with the account (LocalState.SetAlwaysUseExtenders), and the next
  // session's DeviceRemote queues it for its device.
  void SetAlwaysUseExtenders(bool on);
  // Kill switch (settings). The SDK stores the INVERSE: routeLocal=true means
  // "when the tunnel is down, let traffic route out the local interface", so the
  // kill switch is on exactly when routeLocal is off. Kept as the inversion here
  // rather than in the view so no screen has to remember which way it runs.
  //
  // Readable and writable with no tunnel: the preference lives in the app
  // LocalState and DeviceLocal restores it at construction, so a signed-in user
  // with no service session still sees and sets the real value. Without the
  // LocalState leg this control would be permanently dead outside a live tunnel.
  bool CurrentKillSwitch();
  // `done` hears whether the setting fully applied and the value read back
  // after the write, on the write worker. Callers must show that value: a
  // toggle left On over a setting that did not take is the one failure mode
  // here that costs privacy.
  void SetKillSwitch(bool on, std::function<void(bool applied, bool actual)> done = {});
  // Provide/earn control mode: "never"|"always"|"network"|"auto"|"manual".
  // "network" is the private provider: the provider is always on, but provides
  // ONLY to same-network peers — never publicly. Persisted in LocalState like
  // macOS (DeviceLocal does not persist the control mode itself).
  std::string CurrentProvideControlMode();
  void SetProvideControlMode(const std::string& mode);
  // The provider extender setting (EXTENDER.md N4): written through the device,
  // which persists it in its own space and applies it at once; while the device
  // process is out of contact the DeviceRemote queues it and replays it at the
  // next sync. With no session the switch shows over the provider-only
  // device's status only when the service takes its write, and the write goes
  // to the service (set_provide_extender), which persists it in the same space
  // a session's device reads, from ProviderOnlyStatsLoop's thread
  // (ExtenderProvideWriteRouteFor). There is no app-side mirror to keep,
  // unlike the provide mode: the service owns the setting either way. Callers
  // never write while the row is hidden (N1).
  void SetProvideExtender(bool on);
  // The lag.dev measurements setting (lag.dev/PLAN.md C4, decision 18), the
  // speed tests switch under the Extender switch: written as the provide
  // extender setting is, through the device, which persists it in its space
  // and applies it at once, or with no session to the service
  // (set_measurements_enabled) when its status said it takes it
  // (SpeedTestsWriteRouteFor). No app-side mirror; callers never write while
  // the switch is hidden (N1).
  void SetMeasurementsEnabled(bool on);
  // The router port mapping setting (connect EXTENDER.md S8), the "Open a port
  // on my router" switch under the speed tests switch: whether the extender
  // role asks the router, by UPnP, NAT-PMP or PCP, to forward its ports to this
  // device. Off until the user turns it on (owner, 2026-11-11). Written as the
  // measurements setting is, through the device, which persists it in its
  // space and applies it at once, or with no session to the service
  // (set_provide_extender_port_mapping) when its status said it takes it
  // (PortMappingWriteRouteFor). No app-side mirror; callers never write while
  // the switch is hidden (N1).
  void SetProvideExtenderPortMapping(bool on);
  // The sharing limits (sdk provide_share.go; owner, 2026-11-28), the provide
  // group's two pickers: the maximum sharing speed in bytes per second and the
  // monthly data limit in bytes, 0 for no limit. Written through the
  // session's device, which keeps them in its space, where the provider-only
  // device reads them too, and applies them at once; while the device process
  // is out of contact the DeviceRemote queues them for the next sync. A limit
  // passed as nullopt stays as the device holds it, which the sdk sees to
  // (setProvideShareMaxBytesPerSecond). With no session nothing is written: the
  // pickers show only over a session's status, from its first sync on
  // (provideshare::LimitsFeed).
  void SetProvideShareLimits(std::optional<int64_t> maxBytesPerSecond,
                             std::optional<int64_t> monthlyByteCount);
  // The Hotspot proxy sheet's writes (sdk hotspot_proxy.go, PROXY-DEVICES.md),
  // each through the sheet's ProxyViewController, which runs its actions in
  // call order and returns at once; they run on the write worker, in the order
  // asked, after every write made before them. The controller passes each to
  // the session's device and the service's, and what it changes comes back as
  // the next snapshot. With no controller open (no session, or the sheet
  // closed) nothing is written: the sheet's controls are disabled then.
  //
  // The switch: the service's device keeps the choice in its space and binds or
  // closes the proxy's listeners at once; while the service is out of contact
  // the DeviceRemote queues it for the next sync.
  void SetHotspotProxyEnabled(bool enabled);
  // New proxy credentials, which disconnect the devices signed in with the old
  // ones. Never queued: the DeviceRemote drops it while the service is out of
  // contact, and the sheet offers it only while the proxy is running.
  void RegenerateHotspotProxyCredentials();
  // Notify when a device joins, off until turned on: kept in the space with the
  // blocks and the labels; queued, as the switch, while the service is away.
  void SetHotspotProxyNotifyOnJoin(bool notifyOnJoin);
  // Closes every connection of the device and blocks its address until Allow;
  // the sheet asks first. Dropped while the service is out of contact, as New
  // password is.
  void DisconnectHotspotProxyDevice(const std::string& deviceId);
  // Lifts a block: the device can connect again, and joins as new.
  void AllowHotspotProxyDevice(const std::string& deviceId);
  // Names a device, or with an empty label removes its name; the sdk trims the
  // label and cuts it to 64 characters.
  void SetHotspotProxyDeviceLabel(const std::string& deviceId, const std::string& label);
  // The DNS editor's Update: written only while the device's settings are
  // still `opened`, the reading the editor opened on (EditorApply.h); the
  // views take the device's reading either way.
  void ApplyDnsSettings(const std::optional<urnet::DnsResolverSettings>& opened,
                        const urnet::DnsResolverSettings& settings);
  // Apply a transport policy (client or provider) to the device AND mirror it
  // into the app LocalState. The service's DeviceLocal persists the policy in
  // ITS local state and restores it at creation, so a policy set while the
  // tunnel runs survives service restarts with no app involvement -- but the
  // app (%LOCALAPPDATA%\URnetwork\app) and the service (ProgramData) do not
  // share storage, and a DeviceRemote only holds pending state in memory. So an
  // edit made with no session would be lost on relaunch and offline reads would
  // show the default. Hence the mirror, and BootstrapSession seeds the device
  // from it (apple DeviceManager.initDevice parity). The applied policy comes
  // back through the change listener (the service's truth when attached, the
  // queued value when not).
  // Written only while the policy in force is still `opened`, the reading the
  // editor opened on (EditorApply.h); otherwise nothing is written and the
  // views take the policy in force.
  void ApplyTransportSettings(TransportSettingsKind kind,
                              const std::optional<urnet::TransportSettings>& opened,
                              const urnet::TransportSettings& settings);
  // ---- host split rules: the sdk's SplitRulesViewController ----------------
  // Every rule shape, its mode, the editor's choices and the inspector's quick
  // actions are the sdk's (SPLIT-TUNNEL.md); these only reach the controller
  // of the session's device. Reads answer on the caller's thread from the
  // controller's own state; writes run on the write worker.
  //
  // A connection's two quick actions (the block pair, the route pair), by its
  // id in the last published block actions.
  SplitQuickActionsState QuickActionsFor(const std::string& actionId);
  // The click: the sdk's quick action creates the rule (the inverse of the
  // verdict) or removes the one in force. The returned handle fills with the
  // created rule's id once the write lands; UndoSplitRule removes it then.
  std::shared_ptr<std::string> RunQuickAction(const std::string& actionId, bool blockKind);
  void UndoSplitRule(std::shared_ptr<std::string> createdRuleId);
  // The rule editor for a connection: the sdk's host values and wildcard
  // choices, and the ones checked at the start (all of them for the "Route
  // locally" offer).
  SplitEditorChoicesState EditorChoicesFor(const std::string& actionId);
  // A new rule over `hosts` in `mode` (bypass: the hosts routed locally and
  // allowed, as the "Route locally" offer says; owner 2026-12-08).
  void CreateHostRule(const std::vector<std::string>& hosts, const std::string& mode);
  // The rule's hosts and mode replaced; empty hosts remove it.
  void UpdateHostRule(const std::string& ruleId, const std::vector<std::string>& hosts,
                      const std::string& mode);
  void RemoveSplitRule(const std::string& ruleId);

  // Per-app split tunneling: the sdk's AppSplitViewController while a session
  // runs; with none, the stored rules, written in the sdk's shape
  // (NewSplitAppRule) and read through its plan, which the service enforces at
  // once (the kill switch's floor). `mode` is a SplitMode*; "" removes the
  // app's rule (Default).
  void SetAppMode(const std::string& imagePath, const std::string& mode);
  // the stored rules, answered as StoredKillSwitch is: no mutex_, no file read
  std::vector<AppRule> CurrentAppRules();
  // The sheet's reading of the rules (AppSplitSheetState), for the UI thread.
  AppSplitSheetState CurrentAppSplitSheet();
  // Whether those rules can take effect on this PC (Common/AppSplit.h): what the
  // service last reported of the split-tunnel driver, which loads in its process
  // and nowhere else. Unknown until a status of the service's own says, and
  // again once the control channel drops. A lock-free read, for the UI thread.
  // The rules are kept whatever it says; the sheet stops new ones while it is
  // unavailable (App/AppSplitPresentation.h).
  appsplit::State CurrentAppSplit() const { return serviceAppSplit_.load(); }
  // Told on each change of it, on whichever thread adopted the status that
  // changed it (the control pipe's reader, the session worker). A handler only
  // marshals, and the page reads CurrentAppSplit back on its own thread.
  void SetAppSplitHandler(std::function<void()> h);

  // ---- reliability / developer surface -------------------------------------
  // All three take mutex_ and issue synchronous RPCs to the service, so they
  // BLOCK. Never call them from the UI thread; the developer page runs them on
  // a worker and marshals the result back. Taking mutex_ is also what
  // serialises them against each other, which the read-modify-write below
  // depends on (iOS gets the same property from its serial bridgeQueue).
  ReliabilitySnapshot ReadReliability();

  // Read-modify-write of the WHOLE ReliabilitySettings struct from a FRESH
  // read — never from a cached snapshot, because every field the caller does
  // not touch is written back verbatim and a stale snapshot would revert
  // whatever changed underneath it.
  //
  // A NULLOPT fresh read is a NO-OP, not a write of a zeroed struct: see
  // ReliabilitySnapshot::settings. Returns the settings the device actually
  // applied (read back after the write), or nullopt if there was nothing to
  // write to.
  std::optional<urnet::ReliabilitySettings> UpdateReliabilitySettings(
      const std::function<void(urnet::ReliabilitySettings&)>& mutate);

  // `issued` is false when there is no session or the rpc threw. A void version
  // of this let the developer screen render "Requested: sync" on a screen that
  // simultaneously said there was no session.
  //
  // For MigrateExit and ProbeAllExits the result also carries the SDK's own
  // count (hasCount), so those two can report what they DID rather than what
  // was asked. For the other four "issued" is still the ceiling.
  ReliabilityActionResult RunReliabilityAction(ReliabilityAction action,
                                               const std::string& exitClientId = {});

  // ---- D6: fault injection + the probe suite --------------------------------
  //
  // The stale comment these replaced said dropExit/stallExit/shuffleExits and
  // the probe suite were DeviceLocal-only with no DeviceRemote equivalent. They
  // have all seven been on DeviceRemote since S1 (urnetwork_sdk.hpp:10114-10150,
  // exported at urnetwork_sdk.def:334-370), which is why this section exists.
  //
  // These are FAULT INJECTION: they deliberately degrade a live connection.
  // Two rules follow from that and neither is optional:
  //
  //   1. IMMEDIATE-OR-NOTHING. Never queue one into sync state and never retry
  //      client-side. A dropped exit replayed after an RPC reconnect drops a
  //      DIFFERENT, healthy exit minutes later, which is the bug S1 fixed and
  //      which the SDK now pins with TestDeviceRemoteAdvancedModeActionsAreNever
  //      Queued. Every method here is one call under the lock, and a throw is
  //      reported, not retried.
  //   2. The log must NAME the exit. These are destructive by design and
  //      Advanced Mode does not gate them behind a modal, so the log is the only
  //      record of what was done to which exit.
  //
  // Same threading contract as the three above: they take mutex_, they issue a
  // synchronous rpc, they BLOCK. Never call from the UI thread.

  // Force the exit out of the window. Returns false when there was no session,
  // the rpc threw, or the SDK declined (no such exit / no multi client).
  bool DropExit(const std::string& exitClientId);
  // Mark the exit stalled (or clear it). urnet::Exit carries no stalled flag, so
  // the client cannot render current state — the caller offers both directions.
  bool StallExit(const std::string& exitClientId, bool stalled);
  // Reshuffle the whole exit window. Device-wide, not per-exit.
  void ShuffleExits();

  // Start the probe suite. A nullopt config asks the SDK for its own default
  // (urnet::getDefaultProbeSuiteConfig) rather than a zeroed struct, which would
  // be a suite with zero concurrency and zero timeout.
  bool StartProbeSuite(const std::optional<urnet::ProbeSuiteConfig>& config = std::nullopt);
  void StopProbeSuite();
  bool ProbeSuiteRunning();
  // ReadSdkList-guarded: Go marshals a nil slice as the 4-byte document `null`
  // and the unwrap throws type_error.302. Empty, never an exception.
  std::vector<urnet::ProbeResult> GetProbeResults();

  // Accessors for the UI/view models to drive the SDK directly.
  bool apiReady() { return api_.has_value(); }
  urnet::Api& api() { return *api_; }
  // The network space in use, as api() is its Api: for the sdk's controllers
  // that run on the space, with no device too (Top200Claim.h, the convert sheet).
  bool spaceReady() { return networkSpace_.has_value(); }
  urnet::NetworkSpace& space() { return *networkSpace_; }
  // The app-wide client event queue (ClientEvents.h): every product event the
  // onboarding optimization loop reads goes through this one facade. Valid
  // after Initialize().
  bool eventsReady() const { return events_ != nullptr; }
  ClientEventQueue& events() { return *events_; }
  // The in-app re-engagement of the network space in use (ReengageInApp.h),
  // made beside its event queue, whose events it records, and made again for
  // each network space. Null before Initialize, or when the sdk made none. Any
  // thread: it takes only reengageMutex_, never mutex_, so the UI thread may
  // ask while a pass holds the session lock, and the object is the sdk's,
  // safe for concurrent use.
  std::shared_ptr<ReengageInApp> Reengage() const;
  // Runs `job` off the caller's thread, on a worker of its own, after every job
  // posted before it: the small files the UI's flows read and write, the app
  // preferences' read-modify-writes (LoadAppPrefs, SaveAppPref: a network's
  // first connect, the referral celebration's count) and the re-engagement
  // plan (ReengageInApp::SetPlan), the exit location preferences' writes. A
  // job takes no lock of this host's but the leaf locks of what it publishes
  // (the stored settings); what it decides goes back to the UI thread through
  // the caller's queue. `what` names it in the log.
  void PostFileWork(const char* what, std::function<void()> job);
  // The sign-up pages' "Periodic product updates" box, read at submit: the
  // next network create carries product_updates=false when it is off (absent
  // = opted in), and signup.optout_changed records the opt-out.
  void SetProductUpdatesOptOut(bool optOut);
  // urnetwork://onboarding/<step> deep links (the campaign emails' buttons):
  // routed to the window, which owns the destinations. Fired on the caller's
  // thread (AppController marshals to the UI thread).
  void SetOnboardingLinkHandler(std::function<void(const std::string& url)> handler) {
    onOnboardingLink_ = std::move(handler);
  }
  bool hasDevice() { return device_.has_value(); }
  urnet::DeviceRemote& device() { return *device_; }
  // "Send feedback with logs" whether or not a tunnel runs (support inbox
  // 2090), after the server accepted the feedback with the box ticked. The logs
  // that matter are the service's, and the DeviceRemote reaches them only while
  // a session runs, so the app asks the service first (Protocol.h upload_logs)
  // with this session's client credentials as start_provider carries them, and
  // falls back to the DeviceRemote's UploadLogs only when the service did not
  // take it (logupload::AppStepAfterService). Returns at once: the request runs
  // on FeedbackLogUpload's thread, one at a time, and the outcome of an upload
  // the service took comes in its status (FollowServiceLogUpload). Failure is
  // logged, never shown: the feedback itself was accepted. UI thread.
  void UploadFeedbackLogs(const std::string& feedbackId);
  // Account page opens billing/upgrade in the browser at this host.
  std::string linkHostName() const { return "ur.io"; }
  // The version this app reports to the SDK/server: this build's own
  // (urnw::version::kString). Settings shows it because urnet::version() is
  // empty in this SDK build, so it is the only build identifier the version row
  // can actually display.
  std::string appVersion() const { return appVersion_; }

  // ---- start mode ----------------------------------------------------------
  // Which kind of service session this app asks for, and which kind it got.
  //
  // RpcOnly is the development mode (spec P1): the service brings up the
  // DeviceLocal and the mTLS rpc listener and STOPS before it would touch the
  // machine's routes or DNS, so device() below is live and every Class-B
  // surface — developer/reliability screen, connect controls, locations,
  // provide, DNS, split rules — can be driven with no tunnel and no elevation.
  // Nothing is connected in this mode and the UI must not say it is:
  // sessionMode() == RpcOnly means TunnelState::Up is never reported, so the
  // existing `state == Up` tests already read it as "not connected".
  //
  // Requested by the URNETWORK_RPC_ONLY environment variable, read once at
  // Initialize(). The value is an explicit allow-list: "1"/"true"/"yes"/"on"
  // (case-insensitive, surrounding whitespace ignored) turn it ON; empty,
  // "0"/"false"/"no"/"off" turn it off; ANYTHING ELSE is off and logs a
  // warning. Do not assume a value like "enable" works — it does not.
  //
  // Setting it is NOT required to get an rpc-only session. A service started
  // with `urnetworkd console --rpc-only` serves every request as rpc-only, and
  // the app ADOPTS that (see BootstrapSession) and raises a persistent notice.
  // The env var is for asking explicitly when the service is unclamped.
  proto::StartMode requestedStartMode() const { return requestedMode_; }
  // The mode the live session actually runs in, as reported by the service.
  // It can differ from the requested one: a service clamped with `urnetworkd
  // console --rpc-only` serves rpc-only whatever was asked, and the app adopts
  // it. (Reattaching cannot cause a difference — reattach requires an exact
  // mode match.) Defaults to RpcOnly, the mode that claims less, so a read with
  // no session in force can never render as connected.
  proto::StartMode sessionMode() const { return sessionMode_.load(); }

  // ---- persistent session notice -------------------------------------------
  // The standing reason this app is NOT carrying traffic. A property of the
  // current state rather than an event: whatever renders it keeps it visible
  // until it is replaced, and must NOT offer a dismiss control. `active ==
  // false` means there is nothing to show, and is the normal case.
  //
  // THREADING: invoked on the bootstrap thread, and MAY be called while
  // SdkHost's internal lock is held. Marshal to the UI thread and return
  // immediately — a handler that calls back into SdkHost synchronously
  // deadlocks. Every other handler on this class already does that through
  // AppController::OnUi / DispatcherQueue; do the same.
  struct ModeNotice {
    enum class Kind {
      // A live session that deliberately carries no traffic (rpc-only).
      RpcOnly,
      // The service is unreachable/too old/refused, or a constructed session
      // has not completed its authenticated control channel by the bounded
      // deadline. The user remains SIGNED IN, and the pending case is
      // non-destructive: its tunnel is left running while observation continues.
      SessionFailed,
    };
    bool active = false;
    Kind kind = Kind::RpcOnly;
    // RpcOnly only: the app asked for a real tunnel and the service refused to
    // build one (it is clamped). Worth saying separately — the user did not
    // choose this.
    bool requestedTunnel = false;
    // A complete sentence, already self-describing. Render it as-is; do NOT
    // add a "Developer mode" title on top, or the words appear twice.
    std::string message;
  };
  using ModeNoticeHandler = std::function<void(const ModeNotice&)>;
  // Guarded by its OWN small lock, not mutex_, for two reasons that pull in
  // opposite directions:
  //
  //   - It cannot be unguarded. The bootstrap thread calls PublishSessionFailure
  //     OUTSIDE mutex_ (SdkHost::Initialize), so it reads and invokes this
  //     std::function while the view is assigning it from the UI thread. That is
  //     a concurrent write and copy of a std::function: undefined behaviour, and
  //     the trigger is the default dev-box state — signed in, service not
  //     running, so the bootstrap fails fast — plus a tray click at startup.
  //   - It must not be mutex_. The bootstrap thread holds mutex_ across the
  //     WHOLE of BootstrapSession, which is several synchronous service rpcs; a
  //     setter that waited on it would block the UI thread inside MainWindow's
  //     constructor and the first tray click would produce a frozen window.
  //
  // noticeMutex_ is therefore held only for the assignment and for copying the
  // handler out before it is invoked — never across the invocation, and never
  // together with mutex_ in the other order.
  void SetModeNoticeHandler(ModeNoticeHandler h);
  // A SECOND, independent subscriber to the same notices, for the same reason
  // SetLocationsObserver exists (see the R4 note there).
  //
  // THIS CHANNEL HAD TWO CONSUMERS AND ONE SLOT, and which of them won was a
  // THREAD RACE. MainWindow's constructor binds the window-level snackbar
  // (MainWindow.xaml.cpp) and DeveloperPage's constructor binds the Developer
  // InfoBar; the page is constructed FIRST, so the window's binding replaces it
  // — except that the page also asks for a replay on its own bridge thread, and
  // whichever of the two got there first is the one that rendered. Observed
  // live: "developer: mode notice cleared" in the log from a run whose snackbar
  // never fired. A channel whose whole job is "never fail silently" cannot have
  // a delivery that depends on which thread woke up first.
  //
  // Both slots are invoked, observer first, on the publishing thread. Same
  // threading contract as SetModeNoticeHandler: marshal and return.
  void SetModeNoticeObserver(ModeNoticeHandler h);
  // Re-push the current notice. Safe at any time, including from an ordinary
  // logged-out launch: with no session it publishes an INACTIVE notice. (It
  // used to derive purely from sessionMode_, whose default is RpcOnly, so
  // calling it without a session fabricated a claim that the service was
  // running with --rpc-only.)
  //
  // Takes the lock: this is a public entry point, it reads `device_`, and a
  // session teardown can be running concurrently on the bootstrap thread —
  // observed in testing, where a logout destroyed the session while a refresh
  // was in flight. The handler is therefore invoked with the lock held on this
  // path as well as from bootstrap; see the threading note above.
  void RefreshModeNotice() {
    std::scoped_lock lock(mutex_);
    PublishModeNotice();
  }

  // ---- Advanced Mode (D5) ---------------------------------------------------
  //
  // The persisted app-wide toggle: Normal assumes the VPN just works and hides
  // everything that operating it would need; Advanced reveals raw values, ids,
  // the tuning surface and the Developer destination on EVERY page. Not a page —
  // a reading that every page has two of.
  //
  // IT IS STANDING STATE, NOT AN EVENT, and that is the whole design of this
  // block. The value is loaded from disk in Initialize(), which runs at startup;
  // the main window is not built until the first tray click, which on this
  // machine has been observed 25 SECONDS later. A pure "advanced mode changed"
  // notification produced at load time has no handler to receive it, is dropped,
  // and the window then builds its NORMAL reading over a preference the user set
  // days ago — with no second event ever coming to correct it, because nothing
  // changed. That is precisely the failure sessionFailure_ / PublishModeNotice
  // exist to prevent (read the field comment on sessionFailure_ for the
  // timestamps), and this project has now been bitten by that shape twice.
  //
  // So the contract is the mode notice's contract:
  //   CurrentAdvancedMode()      valid at ANY time, including before any view
  //                              exists. This is the authority.
  //   SetAdvancedModeHandler()   an optimisation for changes AFTER a view binds.
  //   RefreshAdvancedMode()      replays the standing value to a view that was
  //                              built later. A new surface binds, then refreshes
  //                              — the same two-line pair MainWindow already uses
  //                              with SetModeNoticeHandler/RefreshModeNotice.
  //
  // THREADING: advancedMode_ is atomic, so the read costs nothing and needs no
  // lock; the handler has its own small lock (advancedMutex_) which is NEVER
  // held across the invocation and NEVER taken together with mutex_, for the
  // reasons spelled out on SetModeNoticeHandler. Handlers are invoked on the
  // caller's thread and must marshal.
  bool CurrentAdvancedMode() const {
    return advancedMode_.load(std::memory_order_acquire);
  }
  // Persist and publish. Writing the same value still publishes: a caller that
  // has just built a surface may be using this as its seed.
  void SetAdvancedMode(bool on);
  using AdvancedModeHandler = std::function<void(bool)>;
  void SetAdvancedModeHandler(AdvancedModeHandler h);
  void RefreshAdvancedMode();

  // ---- the service keeps stopping (sdk TunnelStartBackoff) ------------------
  //
  // Whether the URnetwork service has gone away soon after it came up several
  // times in a row and none is up now: the connect page's "keeps stopping" line
  // (localizations vpn_tunnel_keeps_stopping), the line apple and android show
  // when their tunnel keeps stopping as it starts (owner 2026-12-15: every app
  // change goes to every app).
  //
  // On this platform the tunnel lives in the service, and the app never starts
  // it again on its own (D8: a start is the user's click). What starts again by
  // itself is the service process, which the scm restarts at the sdk's pace
  // (install::kFailureActions). So the rule is the sdk's, TunnelStartBackoff's
  // Failing, over the service's runs instead of the tunnel's: a run starts and
  // connects when this app reaches a service (ServiceClient's connect handler),
  // and stops when that service goes away without the app asking
  // (OnServiceDisconnected). Three runs in a row that went away within the
  // sdk's stable uptime (5 min) show the line while no service is reachable; a
  // service that comes up hides it, and one that stays up 5 min ends the
  // failures in a row. The backoff wants the service always, signed in or not:
  // a signed-out app still needs it (the provider-only device, an owed
  // sign-out), and the line is drawn only on the connect page.
  //
  // Standing state, with the advanced mode's contract: Current... is valid at
  // any time; the handler is for changes after a view binds, and Refresh...
  // replays the standing value to a view built later. The handler has its own
  // small lock, never held across the invocation; like noticeMutex_ it may be
  // taken while mutex_ is held (a dial reports its run), never the other way.
  // It is invoked on the thread that saw the change (the pipe reader, or a
  // thread holding mutex_ around a dial), so it must marshal and return.
  bool CurrentServiceKeepsStopping() const;
  using ServiceKeepsStoppingHandler = std::function<void(bool)>;
  void SetServiceKeepsStoppingHandler(ServiceKeepsStoppingHandler h);
  void RefreshServiceKeepsStopping();

 private:
  urnet::NetworkSpace BuildNetworkSpace();
  // The values the space manager holds for `key`, read out of the space's own
  // json (the getters return EFFECTIVE values); nullopt when the manager has no
  // such space or its json could not be read. BuildNetworkSpace and
  // ApplyNetworkServer write a space's values whole, so they write their own
  // values over these (NetworkSpaceStartup.h BundledSpaceValuesOver,
  // ServerSpaceValuesOver). Needs mutex_, like everything else that touches
  // spaceManager_.
  std::optional<urnet::NetworkSpaceValues> StoredSpaceValuesLocked(
      const urnet::NetworkSpaceKey& key);

  // ---- the session worker (one bootstrap at a time) -------------------------
  //
  // What a caller wants done once there is a session. `kind` is deliberately
  // separate from `location`: "best available" is also a nullopt location, so a
  // bare optional could not tell the two apart.
  //
  // Provider is not a session request at all: "keep the provider-only device in
  // step" (ReconcileProviderLocked), with no gesture, no bootstrap and no attach.
  // Every pass of the worker that leaves no session ends with that reconcile, so
  // a Provider request is covered by whatever else is pending.
  //
  // Selected is the connect button's "what the user picked", resolved by the
  // worker under mutex_ (ConnectLocked): the press itself reads nothing.
  enum class ConnectKind { None, BestAvailable, Location, Selected, Disconnect, Provider };
  struct SessionRequest {
    ConnectKind kind = ConnectKind::None;
    std::optional<urnet::ConnectLocation> location;
    // Static string, for the log. Never user-facing.
    const char* reason = "";
    // Row clicks only (ConnectFromRow / ConnectBestAvailableFromRow): the
    // worker must not consume this request before `notBefore`, and every
    // replacement carries its own deadline — so a click burst keeps pushing
    // the one pending intent forward and only the last click ever fires.
    // Immediate requests leave it at the epoch, which is always in the past.
    std::chrono::steady_clock::time_point notBefore{};
    // Eligible for CancelPendingRowConnect: only a settling row click may be
    // silently discarded. An explicit press or a Disconnect never is.
    bool coalesced = false;
    // Watchdog retries retain the already-published standing failure instead
    // of re-publishing it on every backoff attempt.
    bool automaticRecovery = false;
    // The user gesture's number (TapHold.h), given as the slot records it; 0
    // for an ensure or a provider reconcile.
    std::uint64_t gesture = 0;
  };
  // A connect of any kind or a Disconnect: what a tap's state is held for.
  static constexpr bool IsGesture(ConnectKind kind) {
    return kind == ConnectKind::BestAvailable || kind == ConnectKind::Location ||
           kind == ConnectKind::Selected || kind == ConnectKind::Disconnect;
  }
  // The queued intent in the vocabulary the pure decision table speaks
  // (Common/ConnectAction.h). Location covers both the immediate "connect to
  // this one" and the coalesced row click: they reach the same worker and want
  // the same plan, and the table pins them as separate rows so that a future
  // divergence has to be a deliberate one.
  // The request in the sign-out fence's terms (SignOutConnectFence.h).
  static constexpr signoutfence::Work FenceWorkOf(ConnectKind kind) {
    switch (kind) {
      case ConnectKind::BestAvailable: return signoutfence::Work::Connect;
      case ConnectKind::Location:      return signoutfence::Work::Connect;
      case ConnectKind::Selected:      return signoutfence::Work::Connect;
      case ConnectKind::Disconnect:    return signoutfence::Work::Disconnect;
      case ConnectKind::Provider:      return signoutfence::Work::Provider;
      case ConnectKind::None:          break;
    }
    return signoutfence::Work::Ensure;
  }
  static constexpr gesture::Gesture GestureOf(ConnectKind kind) {
    switch (kind) {
      case ConnectKind::BestAvailable: return gesture::Gesture::Connect;
      case ConnectKind::Location:      return gesture::Gesture::ConnectRow;
      case ConnectKind::Selected:      return gesture::Gesture::Connect;
      case ConnectKind::Disconnect:    return gesture::Gesture::Disconnect;
      case ConnectKind::None:          break;
      case ConnectKind::Provider:      break;  // never reaches the table
    }
    return gesture::Gesture::EnsureSession;
  }
  // The queued request in the words an ending decides by (ExitDrain.h).
  static constexpr exitdrain::Queued QueuedOf(ConnectKind kind) {
    switch (kind) {
      case ConnectKind::Disconnect:    return exitdrain::Queued::Disconnect;
      case ConnectKind::BestAvailable: return exitdrain::Queued::Connect;
      case ConnectKind::Location:      return exitdrain::Queued::Connect;
      case ConnectKind::Selected:      return exitdrain::Queued::Connect;
      case ConnectKind::Provider:      return exitdrain::Queued::Provider;
      case ConnectKind::None:          break;
    }
    return exitdrain::Queued::Ensure;
  }
  // Record the request and make sure a worker is running. Takes ONLY
  // pendingMutex_ — never mutex_ — so it is safe from the UI thread while a
  // bootstrap is in flight.
  void RequestSession(SessionRequest request);
  // Drain and service requests until there are none left, then exit. The
  // "worker is alive" flag is cleared under pendingMutex_, the same lock a
  // producer holds while it tests it, so a request that lands as the worker is
  // finishing cannot be dropped.
  void SessionWorkerLoop();
  // Apply the request's connect intent, reading the selection for a Selected
  // one (ConnectSelected). Caller holds mutex_.
  void ConnectLocked(const SessionRequest& request);
  // Row-click support (see ConnectFromRow). Whether the session is already
  // driving at the clicked target: `matches` is handed the SDK's own selected
  // location, and the answer is AND-ed with the connection status being
  // active (connecting or connected) — a selection the user has since
  // disconnected from must reconnect, not no-op. Deliberately lock-free, the
  // same pattern as ReadStats: it runs on the UI thread inside a click, and
  // mutex_ can be held across a whole bootstrap.
  bool RowClickIsCurrent(
      const std::function<bool(const std::optional<urnet::ConnectLocation>&)>& matches);
  // Discard a pending, still-settling row intent (and only that kind). Called
  // when a re-click of the current location makes the pending intent moot.
  void CancelPendingRowConnect(const char* why);

  // ---- keep providing while disconnected (Common/ProvideLifecycle.h) --------
  //
  // With no session the service's provider-only device is the provider. This
  // keeps it in step with the stored provide mode and provider transport policy
  // — started, adopted or re-moded (start_provider is idempotent) or stopped,
  // as provide::DisconnectedProviderStep says from one get_state — and leaves a
  // session alone: its own device provides. A signed-out app counts as mode
  // "never". Asks the service nothing for a mode that does not provide once its
  // status is known to run nothing. Caller holds mutex_. The session worker runs
  // it at the end of every pass that leaves no session (a Disconnect, a launch
  // or a service recovery that found nothing to reattach to, a failed Connect)
  // and for every RequestProviderReconcile.
  void ReconcileProviderLocked(const char* reason);
  // Queue that reconcile on the session worker, off the calling thread — the
  // write worker for a mode, policy or kill-switch change: start_provider
  // builds a DeviceLocal in the service, and the writes behind it must not
  // wait on it.
  void RequestProviderReconcile(const char* reason);
  // The provide fields of a snapshot with no DeviceRemote: the provider-only
  // device as the service's last status said, and its client count as the
  // last get_provider_stats answer said. Lock-free, for ReadStats and the
  // control-pipe reader.
  void FillProviderOnlyStats(LiveStats& stats) const;

  // ---- the provider-only device's statistics (no session) -------------------
  //
  // get_provider_stats, asked every kProviderOnlyStatsInterval by one thread of
  // its own, and only while it can matter: no session, the service reports a
  // provider-only device, the control channel is up and the window presents.
  // An answer feeds what a session's DeviceRemote feeds — the Earnings provider
  // plots, their gate and the "no traffic yet" line (the drawer caches and
  // onProviderThroughput_), the Earnings extender row and extender plot and
  // the Connect page's Extender switch (the extender points and
  // onExtenderProvideStatus_, as the provider-only device's status, with
  // whether the service takes the switch's write), the Connect page's client
  // count (serviceProviderClients_) — and names the client whose provider
  // status the api read above keeps. It also sends that switch's write
  // (set_provide_extender), first in its pass, so the answer after it already
  // carries it. Off the UI thread because the pipe serializes calls: a poll
  // can wait behind a start_tunnel for as long as that takes. Started by
  // Initialize, joined by the destructor.
  static constexpr std::chrono::seconds kProviderOnlyStatsInterval{2};
  // the sdk's ProviderStatusViewController poll interval
  static constexpr std::chrono::seconds kProviderOnlyStatusInterval{60};
  void ProviderOnlyStatsLoop();
  void StopProviderOnlyStats();  // called from the destructor; joins the thread
  // Re-evaluate now rather than at the next tick: a presentation, a want or a
  // provider that started or stopped.
  void KickProviderOnlyStats();
  // Put one answer on screen; take what this loop showed off it again,
  // forgetting the count and the gate too when the provider is gone (a hide
  // keeps them, ClearDrawer's rule, and the extender status with them; the
  // loop forgets that status wherever the provider stops being the source).
  // Caller holds mutex_, with no session.
  void ShowProviderOnlyStatsLocked(const proto::ProviderStats& stats);
  void ClearProviderOnlyStatsLocked(bool providerGone);
  // The provider-only device's connectable peers (ConnectablePeers) on the
  // peers feed, as a session's PeerViewController pushes its own: only when
  // they changed since this last pushed. Caller holds mutex_, with no session,
  // so the controller is never a second writer. Forgetting what was pushed
  // (the feed was emptied, or a session took it over) makes the next answer
  // push again.
  void PublishProviderOnlyPeersLocked(urnet::NetworkPeerList peers);
  void ForgetProviderOnlyPeers();
  // One GET /network/provider-status on the api, applied to the readings when
  // it answers unless they moved on meanwhile. Caller holds mutex_ (api_).
  void FetchProviderOnlyStatusLocked(const std::string& clientId);
  // The readings changed hands: forget them (the source is gone) or mark them
  // unavailable (the service reports no statistics), publishing a change.
  void ResetProviderOnlyStatus();
  void ProviderOnlyStatusUnavailable();
  // The Extender switch's write with no session: queued by SetProvideExtender
  // (the write worker) and sent by ProviderOnlyStatsLoop, outside mutex_. Written
  // or refused, the next published status replaces the switch's guess.
  void QueueProviderOnlyExtenderWrite(bool on);
  void WriteProviderOnlyExtender(bool on);
  // The speed tests switch's write with no session, queued and sent the same
  // way (set_measurements_enabled).
  void QueueProviderOnlyMeasurementsWrite(bool on);
  void WriteProviderOnlyMeasurements(bool on);
  // The router port mapping switch's write with no session, queued and sent
  // the same way (set_provide_extender_port_mapping).
  void QueueProviderOnlyPortMappingWrite(bool on);
  void WriteProviderOnlyPortMapping(bool on);
  // A reset_extenders the service refused as busy (Common/ExtenderReset.h):
  // owed by ResetExtenders, made due by the first pushed status that ends the
  // operation which held the service's lock (the state handler, on the pipe's
  // reader thread, which must stay free to read the answer), and sent once
  // more by ProviderOnlyStatsLoop, outside mutex_. Its answer is only logged,
  // and an app that exits first drops it: the next import carries the reset.
  void QueueExtenderResetResend(proto::ResetExtenders request);
  void ResendExtenderReset(const proto::ResetExtenders& request);
  // The network space's ingress dns -- the connection region and the
  // bootstrap DNS-over-HTTPS servers -- handed to the service
  // (Common/IngressDnsSync.h, Protocol.h set_ingress_dns), whose session and
  // provider-only device run in the space it imported at their start. Queued
  // after every save (SetIngressCountryCode, SetControlDohUrls) and after a
  // reattach to a running session (BootstrapSession), from the values
  // networkSpace_ holds, so the newest values replace any not yet sent; sent by
  // ProviderOnlyStatsLoop, outside mutex_, because the pipe call can wait
  // behind a start_tunnel. A busy refusal is owed until the first pushed status
  // that ends the operation which held the service's lock (the state handler),
  // which queues the owed values again unless newer ones are queued already.
  // An app that exits first drops them: the next import carries the values.
  void QueueIngressDnsLocked(const char* reason);
  void QueueIngressDnsResend(proto::SetIngressDns request);
  void SendIngressDns(const proto::SetIngressDns& request);

  std::thread providerOnlyThread_;
  std::mutex providerOnlyMutex_;
  std::condition_variable providerOnlyCv_;
  bool providerOnlyStop_ = false;
  bool providerOnlyKick_ = false;
  bool providerOnlyStatusWanted_ = false;
  // The switch's last write not yet sent; a newer flip replaces it.
  std::optional<bool> providerOnlyExtenderWrite_;
  // The speed tests switch's last write not yet sent; a newer flip replaces it.
  std::optional<bool> providerOnlyMeasurementsWrite_;
  // The router port mapping switch's last write not yet sent; a newer flip
  // replaces it.
  std::optional<bool> providerOnlyPortMappingWrite_;
  // The owed reset made due and not yet sent again.
  std::optional<proto::ResetExtenders> extenderResetResend_;
  // The reset the service last refused as busy, until a pushed status ends
  // the operation that refused it. Its own lock, innermost.
  extenderreset::Owed owedExtenderReset_;
  // The ingress dns not yet sent to the service; newer values replace it.
  std::optional<proto::SetIngressDns> ingressDnsSend_;
  // The ingress dns the service last refused as busy, until a pushed status
  // ends the operation that refused it. Its own lock, innermost.
  ingressdns::Owed owedIngressDns_;
  // Bumped whenever the readings stop belonging to the polls in flight (an
  // unwant, a reset), so a late answer is dropped, the controller's rule.
  uint64_t providerOnlyStatusGeneration_ = 0;
  ProviderOnlyStatus providerOnlyStatus_;

  std::mutex pendingMutex_;
  // Signalled on every RequestSession and on CancelPendingRowConnect, so a
  // worker sleeping out a row click's settle deadline re-reads the slot the
  // moment a replacement (possibly an IMMEDIATE one, e.g. Disconnect) lands.
  std::condition_variable pendingCv_;
  SessionRequest pending_;
  bool pendingRequested_ = false;
  bool sessionWorkerAlive_ = false;
  // The last gesture number handed out, and the gesture of the pass the worker
  // runs now (0 for none or a request that is no gesture). Under pendingMutex_,
  // with pending_, so SettledThrough reads the three at one instant.
  std::uint64_t gestureIssued_ = 0;
  std::uint64_t gestureInFlight_ = 0;
  std::function<void(std::uint64_t, taphold::Kind)> onGesture_;
  // Set once by Quit, under pendingMutex_, and never cleared: from then on
  // RequestSession records nothing and ReconcileProviderLocked asks the service
  // nothing. Atomic because the reconcile reads it under mutex_ alone.
  std::atomic<bool> quitting_{false};
  // Quit's steps after the slot is closed, on the quit's own thread; `start`
  // is when Quit began, which the commands' cap counts from.
  void QuitInOrder(std::chrono::steady_clock::time_point start);
  // stop_tunnel, then stop_provider, without mutex_: a pass still holds it
  // inside an rpc. The pipe serializes the calls behind the pass's own
  // (PipeClient::Call), as it does the tray's force-stop (StopServiceTunnel).
  void StopServiceWithoutLock();
  // Quit's thread, finished once its steps are done; null until Quit runs.
  // UI thread only.
  std::shared_ptr<exitdrain::Completion> quitCompletion_;

  // ---- the sign-out the service is owed (Common/SignOut.h) -------------------
  //
  // Recorded by Logout and delivered by it when it can be; otherwise by the
  // head of every session pass (SettleSignOutLocked), which the service
  // watchdog keeps asking for while it is owed, signed in or not. Neither
  // BootstrapSession nor ReconcileProviderLocked starts or adopts anything
  // while it is owed.
  //
  // The service as a delivery sees it: the channel dialled when it is down, and
  // each request on service_, its status adopted. Caller holds mutex_.
  signout::Service SignOutServiceLocked();
  // Deliver an owed sign-out at the head of a pass, and keep the watchdog
  // retrying while it stays owed. `reason` names the pass in the log. Caller
  // holds mutex_.
  void SettleSignOutLocked(const char* reason);
  // The marker file (Paths.h SignOutOwedFile).
  static signout::Marker SignOutMarker();
  // Loaded by Initialize. Owed() is read without mutex_ by the watchdog.
  signout::Obligation signOut_{SignOutMarker()};

  // ---- the service-reconnect watchdog ---------------------------------------
  //
  // The control channel dropping is the app's only notice that the service (and
  // with it the tun, its routes and the whole WFP session) is gone, and NOTHING
  // used to schedule a retry: PipeClient never reconnects by design, and the
  // only thing that called ServiceClient::Connect() was BootstrapSession, which
  // only ran at launch and at sign-in. So a service restarted under a running
  // app was invisible to it forever.
  //
  // This waits for the pipe to come back and asks the session worker for a
  // quiet recovery attempt. It also survives a listening pipe whose hello is
  // temporarily unusable (notably an installer replacing a protocol-v2
  // service with v3). Attempts use ServiceRecoveryPolicy's capped exponential
  // schedule, and never re-publish the standing failure on each attempt.
  void ScheduleServiceRetry();
  void ServiceWatchdogLoop();
  void StopServiceWatchdog();  // called from the destructor; joins the thread

  std::thread watchdog_;
  std::mutex watchdogMutex_;
  std::condition_variable watchdogCv_;
  bool watchdogStop_ = false;
  bool watchdogRunning_ = false;
  std::atomic<bool> serviceRecoveryNeeded_{false};

  // ---- the presentation worker (D4) -----------------------------------------
  //
  // Applies SetPresentationActive off the XAML thread. One desired value, last
  // write wins; the worker drains it and exits, and a write that lands while it
  // is finishing either sets `dirty` before the exit check (same lock) or finds
  // `running` false and starts a fresh worker — never dropped, never two.
  void PresentationWorkerLoop();
  void StopPresentationWorker();  // called from the destructor; joins the thread

  std::thread presentationWorker_;
  std::mutex presentationMutex_;
  bool presentationStop_ = false;
  bool presentationWorkerRunning_ = false;
  bool presentationDesired_ = false;
  bool presentationDirty_ = false;

  // ---- the rpc-sync watchdog (does the session we built actually PAIR?) -----
  //
  // WHY THIS EXISTS AT ALL, and why it matters more than the pairing fix it
  // ships beside. Every C++ call in BootstrapSession succeeds OFFLINE: the
  // DeviceRemote constructor, setRpcServer, every addXListener and every getter
  // return without ever needing the service to answer. So "session bootstrapped"
  // was logged, the app rendered, and NOTHING in this process could tell that
  // DeviceLocalRpc.Sync was refusing all of it — the owner's app sat reading
  // Disconnected over a live tunnel for a whole session while the SDK logged
  // "device instance mismatch" 59 times where no app surface would ever see it.
  // A refusal is permanent by construction (the remote retries the same rejected
  // pairing every 500ms forever), so there is no amount of waiting that fixes it.
  //
  // The design is therefore: inspect immediately, then keep a small bounded
  // poll alive for the lifetime of the generation. Pending sync is warned once
  // after the settle interval; a refusal is terminal and handled immediately;
  // a healthy session is checked less frequently so a later transport refusal
  // cannot become invisible.
  //
  // Generation, not a pointer: a session torn down and rebuilt while a check was
  // pending could hand back a DeviceRemote at the same address, and acting on
  // the WRONG session here means stopping a tunnel that is working.
  static constexpr std::chrono::milliseconds kSyncSettleDeadline{5000};
  static constexpr std::chrono::milliseconds kSyncFailureDeadline{20000};
  static constexpr std::chrono::milliseconds kSyncPendingPoll{500};
  static constexpr std::chrono::milliseconds kSyncHealthyPoll{2000};
  enum class RpcSyncState { Stale, Healthy, Pending, Refused };
  void ArmSyncWatchdogLocked(std::uint64_t generation, bool reattached);
  void SyncWatchdogLoop();
  // One observation. Caller must not hold mutex_; this serializes with the
  // current bootstrap and may tear down only the matching generation.
  RpcSyncState CheckSessionSync(std::uint64_t generation, bool reattached);
  void StopSyncWatchdog();  // called from the destructor; joins the thread

  std::thread syncWatchdog_;
  std::mutex syncMutex_;
  std::condition_variable syncCv_;
  bool syncStop_ = false;
  bool syncRunning_ = false;
  std::uint64_t syncGeneration_ = 0;
  bool syncReattached_ = false;
  std::chrono::steady_clock::time_point syncDeadline_{};
  std::chrono::steady_clock::time_point syncPendingSince_{};
  bool syncPendingWarned_ = false;
  bool syncPendingFailurePublished_ = false;
  std::uint64_t syncPendingFailureGeneration_ = 0;
  void PublishPendingSyncFailure(std::uint64_t generation);
  // Bumped under mutex_ every time device_ is created or destroyed. A watchdog
  // holding a stale value has nothing to say about the session that is live now.
  std::uint64_t sessionGeneration_ = 0;
  // Lock-free guards for the SDK's remote-change callback. It may run while
  // BootstrapSession holds mutex_, so taking that lock merely to mark the
  // encrypted credential envelope confirmed would risk a callback deadlock.
  std::atomic<std::uint64_t> activeRpcPersistenceGeneration_{0};
  std::atomic<std::uint64_t> confirmedRpcPersistenceGeneration_{0};
  std::mutex rpcPersistenceMutex_;
  // After obtaining a network JWT, register this device and store the client JWT.
  // A live session (guest upgrade) is torn down first: the new jwt invalidates
  // the running device, and the next Connect rebuilds under the new auth.
  // The epoch comes from before the first auth API call and is never recaptured here.
  void RegisterNetworkClient(const std::string& byJwt, std::function<void(AuthResult)> done,
                             std::uint64_t authEpoch);
  // Whether the person's own sign-in waits to be linked first (SetOwnSignInLink).
  bool LinkedFirst(const std::string& byJwt, std::uint64_t authEpoch, const std::function<void(AuthResult)>& done);
  // A sign-in route's refusal for the screens, and the Owner's repair of the Team's
  // provider where it comes with one.
  AuthResult SignInRefused(const std::string& error);
  // Its place for an account sign-in (BeginAccountSignIn).
  void KeepAccountSignIn(const std::string& byJwt, const std::function<void(AuthResult)>& done,
                         std::uint64_t authEpoch);
  // An account sign-in has an epoch of its own, above every sign-out's, so its answers and
  // the device's sign-in never meet.
  static constexpr std::uint64_t kAccountSignInEpochs = std::uint64_t{1} << 63;
  static constexpr bool IsAccountSignIn(std::uint64_t epoch) {
    return (epoch & kAccountSignInEpochs) != 0;
  }
  // the epoch of a sign-in that starts now
  std::uint64_t AttemptEpoch() const {
    const std::uint64_t account = accountSignIn_.load(std::memory_order_acquire);
    return account != 0 ? account : signOutRun_.Epoch();
  }
  // `apply` where the sign-in still counts (SignOutRun::ApplyIfCurrent).
  template <class Apply>
  bool ApplyToAttempt(std::uint64_t epoch, Apply&& apply) {
    if (!IsAccountSignIn(epoch)) return signOutRun_.ApplyIfCurrent(epoch, std::forward<Apply>(apply));
    if (!AuthEventIsCurrent(epoch)) return false;
    std::forward<Apply>(apply)();
    return true;
  }
  // the one that runs, or 0
  std::atomic<std::uint64_t> accountSignIn_{0};
  // UI thread
  std::uint64_t accountSignIns_ = 0;
  std::mutex accountSignInMutex_;
  std::function<void(std::string outcome)> accountSignInTold_;
  // Tear down the live session — listeners, view controllers, drawer caches,
  // the device, the service tunnel, and the saved RPC session — without
  // touching the stored auth or the service-persisted device identity (the
  // key material is device-scoped and survives re-registration). Logout
  // clears the auth and severs the identity on top of this;
  // RegisterNetworkClient replaces the auth. Caller holds mutex_.
  //
  // `stopTunnel` is the ORDERING FIX as well as a switch. When true the
  // stop_tunnel goes out FIRST, before device_->close() — the app-side mirror
  // of the rule StopBudget.h established in the service: the cheap, local,
  // safety-critical half (routes, dns, firewall — 133 ms, measured) must never
  // be sequenced behind the half that can block indefinitely. It used to be the
  // other way round here, so a wedged DeviceRemote::close() held the machine's
  // routes hostage on the logout path.
  //
  // The session worker passes FALSE, because it sequences the stop itself
  // (gesture::Plan::stopTunnel) and because Connect needs the opposite of a
  // stop: dropping a stale DeviceRemote must NOT lift the firewall policy, or
  // a reconnect with the kill switch on would open the machine for the length
  // of a bring-up. start_tunnel is the reconciler there.
  // `hold`: this app's own teardown while the user is connected (a new
  // credential, a refused control link): the stop asks the service to keep the
  // armed floor for the reconnect, kill switch on or off (stop_tunnel with
  // hold; owner rule, 2026-12-16).
  void TeardownSessionLocked(bool stopTunnel = true, bool hold = false);
  // The Api Initialize created or ApplyNetworkServer replaced: the client info
  // its requests and connect auths carry, "windows" and this build's version
  // (server session/REVOKE-UI-FINAL.md §1.13, the last use the Sessions page
  // lists), and its confirmed rejection of the account's credential routed,
  // with the rejection's cause, to the sign-out the device's rejection takes
  // (onAuthInvalid_), or, when the sdk kept the device's client, to the
  // account sign-in handler (onAccountSignInRequired_). Caller holds mutex_.
  void BindApiLocked();
  // The space's in-app re-engagement, over the space and the event queue in
  // use now (events_), told the device's region; it replaces the last space's.
  // Caller holds mutex_.
  void OpenReengageLocked();
  // The sign-up name check over the api in use now (api_), with the form's
  // listener; it closes the last one. Caller holds mutex_.
  void OpenNetworkNameVcLocked();
  // sets the read handle to the state localState_ now names; called right
  // after each write of localState_, with mutex_ held
  void PublishLocalStateReadLocked();
  // the read handle, copied out under its own lock; null before Initialize.
  // the sdk call that follows runs after the lock
  std::shared_ptr<const urnet::LocalState> LocalStateForRead() const;
  // ---- the stored sign-in (ParsedJwt, StoredClaimsJwt) ----
  // What the ui reads of the LocalState's stored sign-in, from one read of its
  // auth state. An unreadable state reads as none, as the sdk's getters answer.
  struct StoredSignIn {
    // the network jwt; "" for none
    std::string byJwt;
    // the device's client jwt, which says this device is signed in; "" for none
    std::string byClientJwt;
    // the claims of the network, the name and the person, of byJwt or, where the store
    // keeps none, of byClientJwt; nullopt for neither, or a jwt they cannot be read from
    std::optional<urnet::ByJwt> parsedJwt;
    const std::string& claimsJwt() const { return byJwt.empty() ? byClientJwt : byJwt; }
  };
  // One snapshot of the auth state (LocalState::getAuthStateSnapshot), so the
  // three agree. It waits on the sdk's auth lock: never on the ui thread, but
  // at Initialize and ApplyNetworkServer (see there).
  static StoredSignIn ReadStoredSignInFrom(const urnet::LocalState& localState);
  // A read of the stored sign-in begins: its revision. Taken before the read
  // takes its LocalState, so a read that begins after a network switch
  // published its handle reads the new space.
  std::uint64_t BeginStoredSignInRead();
  // Shows `read` to ParsedJwt and StoredClaimsJwt, unless a read begun after it
  // has shown its own: a read that lands after a newer one, a sign-out's among
  // them, is dropped.
  void PublishStoredSignIn(std::uint64_t revision, StoredSignIn read);
  // Reads the stored sign-in through LocalStateForRead and publishes it, on
  // the caller's thread, which is never the ui thread: where the stored sign-in
  // changes, before the ui is told (a sign-in's credentials stored, a
  // sign-out's wipe, and what the sdk's listeners report: a device jwt refresh,
  // a rejected sign-in, the account's sign-in required), and as the reader's
  // job (storedSignInReader_).
  void ReadStoredSignIn();
  // ---- the low-data warning (DecideLowDataWarning) ----
  // The warning to show for a balance just loaded, from the sdk's decision
  // (urnet::lowDataWarningForBalance over this sign-in's LocalState, where it
  // remembers each threshold once per balance period); nullopt for none, and
  // while logged out. On lowDataDecider_ only: it waits on the sdk's auth lock.
  std::optional<urnet::LowDataWarning> LowDataWarningForBalance(
      urnet::SubscriptionBalanceResult const& result);
  // Whether the warning that showed last is over for a balance just loaded:
  // new data arrived since (urnet::lowDataWarningEndedForBalance, the one rule
  // every app uses). Asked after LowDataWarningForBalance with the same
  // balance; false while logged out. On lowDataDecider_ only, as above.
  bool LowDataWarningEndedForBalance(urnet::SubscriptionBalanceResult const& result);
  // ---- the stored settings (StoredKillSwitch, StoredProvideControlMode,
  // StoredPerformanceSettings, CurrentAppRules, FavoriteLocations,
  // ExcludedExitLocations) ----
  // What the UI reads of the LocalState's saved settings, each a file the sdk
  // reads on the caller's thread (the exit location preferences under its auth
  // lock). One that cannot be read, or no LocalState, is what its getter
  // answered then: the kill switch off, the provide control mode "never", no
  // profile, no rules, no favorites, nothing excluded.
  struct StoredSettings {
    // !routeLocal
    bool killSwitch = false;
    std::string provideControlMode = "never";
    std::optional<urnet::PerformanceProfile> performanceProfile;
    std::optional<urnet::BlockActionOverrideList> blockActionOverrides;
    std::vector<urnet::ConnectLocation> favoriteLocations;
    std::vector<urnet::ConnectLocation> excludedExitLocations;
  };
  // One read of each. It reads files: never on the UI thread, but at
  // Initialize and ApplyNetworkServer, which read the stored sign-in there too
  // (see there).
  static StoredSettings ReadStoredSettingsFrom(const urnet::LocalState& localState);
  // A read of the stored settings begins: its revision, taken before the read
  // takes its LocalState, as BeginStoredSignInRead's.
  std::uint64_t BeginStoredSettingsRead();
  // Shows `read` to the getters, unless a read begun after it has shown its
  // own: a read that lands after a newer one is dropped.
  void PublishStoredSettings(std::uint64_t revision, StoredSettings read);
  // Reads them through LocalStateForRead and publishes them, on the caller's
  // thread, which is never the UI thread: after each of the app's own writes
  // of them (SetKillSwitch, SetProvideControlMode, SetPerformanceSettings,
  // SetAppMode, on the write worker; SetFavoriteLocation and
  // SetExcludedExitLocation, on the file worker), after a sign-out's wipe, and
  // as the reader's job (storedSettingsReader_). Nothing else in this process
  // writes them.
  void ReadStoredSettings();
  void SetupWalletCallbacks();
  // POST /auth/wallet-challenge on api_, which sends the signed-in network's
  // credential when there is one. `purpose` is empty for a sign-in or a network
  // creation, and bittensor::kPurposeAdd when adding a sign-in method.
  void RequestWalletChallenge(
      const std::string& blockchain, const std::string& walletAddress,
      const std::string& purpose,
      std::function<void(std::optional<std::string> message, std::string error)> done);
  void SubmitCreateNetwork(const CreateNetworkParams& params,
                           std::optional<urnet::WalletAuthArgs> walletAuth,
                           std::function<void(AuthResult)> done,
                           std::uint64_t authEpoch);
  // The wallet signed the challenge: authLogin{wallet_auth}. `signature` is what
  // the chain's verifier expects (base64 for SOL, hex for TAO).
  void AuthLoginWithWallet(const std::string& address, const std::string& signature,
                           const std::string& message, WalletConnect::Provider provider,
                           std::uint64_t authEpoch);
  // The bridge returned an identity token: authLogin{auth_jwt_type:provider}.
  // An identity with no network yet is retained in pendingAuthJwt_ (with its
  // provider in pendingAuthJwtType_) and the UI routes to the create-network
  // step, exactly as the wallet path does.
  void AuthLoginWithSso(const std::string& provider, const std::string& idToken,
                        std::function<void(AuthResult)> done, std::uint64_t authEpoch);
  // Bring up the controlling DeviceRemote — by reattaching to a session the
  // service already holds (the saved-blob path), or by asking the service to
  // start one. `reason` is the gesture's static reason string; the one
  // start_tunnel site logs it, so no session start can appear in a log without
  // saying who asked (D8's missing space-switch line).
  //
  // `attachOnly` is the D8 owner decision as a parameter: true means "adopt a
  // running session if there is one, start NOTHING otherwise" — the resume
  // path, a network-server change and the service-reconnect watchdog, none of
  // which is a person asking for a VPN. A decline sets bootstrapDeclined_ and
  // returns false with bootstrapError_ empty; it is policy, not failure.
  bool BootstrapSession(const char* reason, bool attachOnly);
  // ASK THE SERVICE WHAT IS ACTUALLY INSTALLED. One get_state rpc, once per
  // gesture, and the ONLY admissible answer to "is there a tunnel right now" —
  // see the contract in Common/ConnectAction.h.
  //
  // `answered` is the whole point of the signature. On no channel or a failed
  // call this returns a DEFAULT-CONSTRUCTED status, which reads as "nothing is
  // installed on this machine" — a sentence nobody said. The decision must be
  // able to tell that apart from a service that really has nothing running, and
  // no field of the reply can carry that distinction: they all have legitimate
  // defaults. (The first version tried `service_version`, which is empty in
  // every build of this SDK, so `known` was false forever and Connect never
  // took the branch that starts a tunnel.) Caller holds mutex_.
  proto::TunnelStatus CurrentServiceStatusLocked(bool& answered);
  void SetAuthState(AuthState s, const std::string& error = {});
  bool SetRegistrationAuthState(std::uint64_t epoch, AuthState s,
                                const std::string& error = {});
  bool ContinueAuthAttempt(std::uint64_t epoch, const std::function<void(AuthResult)>& done);
  void SubscribeStats();          // caller holds mutex_; opens presentation controllers
  LiveStats ReadStats();          // read the current snapshot from the SDK getters
  void PublishStats();            // ReadStats() -> onStats_
  // PublishStats as statsPublisher_'s job: a throw is logged, not propagated
  void PublishStatsOnWorker();
  void ClampCaptureStats(LiveStats& stats) const;
  // Drawer feeds: subscribe listeners (in BootstrapSession) and publish
  // snapshots, only on change (block actions storm per routing decision).
  void SubscribeDrawer();
  // EnsureLocations without the lock: the third presentation-scoped subscribe,
  // alongside SubscribeStats and SubscribeDrawer, so the three can be re-armed
  // together from BootstrapSession and SetPresentationActive. mutex_ is not
  // recursive, so the public EnsureLocations() cannot be called from either.
  void EnsureLocationsLocked();  // caller holds mutex_
  // The no-device half of the above: the sdk's LocationsViewController opened
  // on api_ (apiLocationsVc_), told the stored profile's post-quantum setting,
  // running its filter when the wanted query moved or its last answer failed,
  // else pushing what it holds. Caller holds mutex_ and must NOT hold
  // apiLocationsMutex_.
  void EnsureApiLocationsLocked();  // caller holds mutex_
  // apiLocationsVc_, read under apiLocationsMutex_; nullptr before it opens.
  std::shared_ptr<urnet::LocationsViewController> ApiLocationsController();
  // Closes the no-device controller, which belongs to the Api it was opened
  // on: a new Api opens its own at the next arming. Caller holds mutex_.
  void CloseApiLocationsLocked();
  // Pushes a controller's snapshot to both handler slots. Callable from any
  // thread, holding no leaf lock: a listener calls it from setQuery.
  void PublishLocationsSnapshot(const urnet::LocationsViewController& controller);
  // `sessionEnding`: a teardown's close forgets the provider extender status and
  // the provider-stats reading; a hide's close keeps both, so a re-shown window
  // draws what it drew (EXTENDER.md O8).
  void ClosePresentationLocked(bool sessionEnding);
  // `deviceHasProviderStats`: the device's answer when the caller asked it
  // (SubscribeDrawer); otherwise the controller's (a throughput tick).
  void PublishThroughput(std::optional<bool> deviceHasProviderStats = std::nullopt);
  // Whether the device reports provider packet stats, asked of the device: one
  // rpc, caller holds mutex_ (EXTENDER.md O8).
  bool DeviceHasProviderStatsLocked();
  void PublishContractRows();
  void PublishBlockActions();
  void PublishBlockStats();
  void PublishSplitRules();
  void PublishProviderLocations();
  void PublishProviderIdentities();
  // The extender status listener's payload, mapped and pushed when it changed
  // (K4, K5). Called on an SDK callback thread.
  void PublishExtenderStatus(std::optional<urnet::ExtenderStatus> status);
  // The provider extender status listener's payload (N2, N7), with the setting
  // read beside it, mapped and pushed when it changed. Called on an SDK callback
  // thread.
  void PublishExtenderProvideStatus(std::optional<urnet::ExtenderProvideStatus> status);
  // Push one mapped view when it changed: a session's device's
  // (PublishExtenderProvideStatus) or, with no session, the provider-only
  // device's as get_provider_stats reported it (ShowProviderOnlyStatsLocked).
  // One dedup baseline for both, so a session that takes over with the same
  // reading still publishes (the view's providerOnly differs).
  void PublishExtenderProvideView(ExtenderProvideStatusView view);
  // Take the provider-only device's extender status off the screens when that
  // device stops being the source (a session, or no provider), publishing
  // the unsupported view. A session's own status is never touched.
  void ForgetProviderOnlyExtenderStatus();
  // --- the split tunnel adapter (sdk SplitTunnelAdapter; SplitTunnelAdapter.h)
  // This PC's split tunnel capabilities: the sdk's Windows matrix (bypass,
  // include, children; no app pin yet), the driver's availability and the
  // app's own images.
  urnet::SplitTunnelCapabilities SplitCapabilities() const;
  // A plan to the service, which enforces it in every state (the driver, the
  // firewall with the plan's bypass host routes, the pin lookup).
  void ApplySplitPlan(const urnet::SplitTunnelPlan& plan);
  // With no session: the plan of `overrides`, the stored rules, to the service,
  // which holds the kill switch's floor with it. Caller holds mutex_.
  void PushStoredSplitPlan(const urnet::BlockActionOverrideList& overrides);
  // The two split screens over the space's stored rules (sdk
  // LocalState.OpenSplitRulesViewController/OpenAppSplitViewController, phase
  // 1b), for the times no session's device runs: the screens open, list and
  // write the rules with no device, and the next session's device applies
  // them. Opened with each space's LocalState; a session's own controllers
  // take over while it runs. A change of the stored rules with no session
  // sends their plan to the service (the kill switch's floor). Caller holds
  // mutex_.
  void OpenStoredSplitControllersLocked();
  void OnStoredSplitRulesChanged();
  // logout or hide: reset caches and push empty snapshots. `sessionEnding` also
  // forgets what a hide keeps (see ClosePresentationLocked).
  void ClearDrawer(bool sessionEnding);
  static std::string RandomLoopbackHostPort();
  std::string DeviceSpec();
  std::string DeviceDescription();

  std::mutex mutex_;
  // the tray menu's network controller and the Api handle it was opened on;
  // never held with mutex_ (NetworkMenuOpened)
  std::mutex networkMenuMutex_;
  std::optional<urnet::NetworkMenuViewController> networkMenuVc_;
  uint64_t networkMenuApi_ = 0;
  // the sidecar's handle it was opened on, 0 for none
  uint64_t networkMenuSidecar_ = 0;
  void CloseNetworkMenu();
  std::optional<urnet::NetworkSpaceManager> spaceManager_;
  std::optional<urnet::NetworkSpace> networkSpace_;
  std::optional<urnet::Api> api_;
  std::unique_ptr<ClientEventQueue> events_;
  // OpenReengageLocked's object, under its own lock (Reengage). Lock order is
  // mutex_ -> reengageMutex_, never the reverse.
  mutable std::mutex reengageMutex_;
  std::shared_ptr<ReengageInApp> reengage_;
  std::function<void(const std::string& url)> onOnboardingLink_;
  std::function<bool(const std::string&, std::uint64_t, const std::function<void(AuthResult)>&)> linksOwnSignIn_;
  std::function<void()> onTeamRepair_;
  // SetStartConnectGate
  std::function<void(std::function<void()>)> startConnectUpgrade_;
  std::function<void(std::function<void()>)> startConnectPost_;
  // StartGate(): the current space's gate, taken by RenewStartGateLocked,
  // which requires mutex_ (it reads networkSpace_)
  void RenewStartGateLocked();
  mutable std::mutex startGateMutex_;
  std::shared_ptr<urnet::ConnectStartGate> startGate_;
  // SetConnectGestureObserver (not userDisconnected_: that name is the session
  // worker's own fact, below)
  std::function<void()> connectAdmitted_;
  std::function<void()> onUserDisconnect_;
  // RetryRefusedConnect is running the refused gesture: the gate admits it
  bool retryingRefusedConnect_ = false;
  // the one start waiting on its balance, its gesture and log name, and its
  // handler (SetStartWaitHandler); UI thread only, as every connect entry point
  StartConnectWait startWait_;
  std::function<void()> startWaitAgain_;
  const char* startWaitWhat_ = "";
  std::function<void(StartWaitChange)> onStartWait_;
  // The sdk reads a stale balance: the start waits, and its answer
  // (StartGateAnswered) runs it, unless a newer tap, a disconnect or a
  // sign-out came first. Returns the wait's token.
  std::uint64_t WaitForGate(const char* what, std::function<void()> again);
  // The sdk's answer to the start that waited with `token`, on the UI thread.
  void StartGateAnswered(std::uint64_t token, const std::string& admission);
  // A gesture the gate blocked: the views go back to the reported status, and
  // the upgrade path opens with the refused gesture.
  void BlockedByBalance(const char* what, std::function<void()> again);
  // THE WAIT HOLDS THE USER'S TRAFFIC (owner 2026-12-18, "Fix all closable").
  // Connect has been pressed, so while the gate reads the balance the service
  // holds the traffic (hold_start, TunnelController::HoldForStartGate), kill
  // switch on or off. Admitted, the start takes the hold over; refused, it is
  // given back (release_start_hold) and the machine is as it was before
  // Connect, with nothing new armed; the user's Disconnect or sign-out end it by
  // their own rule. startWaitHeld_ is on the UI thread with startWait_; the
  // calls go out on the write worker, in order.
  void HoldForStartWait(const char* what);
  void ReleaseStartWaitHold(const char* why);
  bool startWaitHeld_ = false;
  // Tells the views how a start that waited was answered (admitted or not),
  // when the gate answers it; nothing for a gesture that did not wait.
  void TellStartWaitOutcome(bool admitted);
  // Ends a waiting start for a disconnect or a sign-out.
  void CancelStartWait(const char* why);
  bool productUpdatesOptOut_ = false;  // the next create's product_updates
  // the sign-up pages' opt-out onto a create's args (absent = opted in)
  void ApplySignupPreferences(urnet::NetworkCreateArgs& args) const;
  // POST /network/auth-client with the device's time zone (IANA) and locale
  // (BCP 47) on the args: the campaign engine schedules its emails in the
  // user's local time. Sent as extra json fields until the C ABI's
  // AuthNetworkClientArgs carries them.
  void AuthNetworkClientWithLocale(const urnet::AuthNetworkClientArgs& args,
                                   urnet::AuthNetworkClientCallback callback);
  std::optional<urnet::AsyncLocalState> asyncLocalState_;
  std::optional<urnet::LocalState> localState_;
  // a second handle on the state localState_ names, for the stored account's
  // reads (the low data warnings, the app rules) and the stored sign-in's
  // (ReadStoredSignIn), under a lock of its own: a pass holds mutex_ through a
  // whole bring-up, and the ui thread must not wait that out. the sdk's
  // AsyncLocalState has one LocalState, so what a sign-in, a sign-out or the
  // sdk stores reads here at once. set with localState_ (Initialize,
  // ApplyNetworkServer), as loggedIn_ is. lock order is mutex_ ->
  // localStateReadMutex_, never the reverse; no sdk call runs under it
  mutable std::mutex localStateReadMutex_;
  std::shared_ptr<const urnet::LocalState> localStateRead_;
  // SetAppearanceHandler's, and the sdk's appearance listener on the state
  // localState_ names (WatchAppearanceLocked, set with it), under a leaf lock:
  // no sdk call runs under it.
  mutable std::mutex appearanceMutex_;
  std::function<void(std::string appearance)> appearanceHandler_;
  std::optional<urnet::Sub> appearanceSub_;
  // listens for the appearance on the state localState_ names; called right
  // after each PublishLocalStateReadLocked, with mutex_ held
  void WatchAppearanceLocked();
  // hands `appearance` to SetAppearanceHandler's handler, under no lock
  void TellAppearance(std::string appearance);
  // The sdk's listener for the Advanced settings on the state localState_
  // names (WatchAdvancedLocked), under a leaf lock: no sdk call runs under it.
  mutable std::mutex advancedSettingsMutex_;
  std::optional<urnet::Sub> advancedSub_;
  // listens for the Advanced settings on the state localState_ names; called
  // right after each WatchAppearanceLocked, with mutex_ held
  void WatchAdvancedLocked();
  // builds the performance profile again from the stored one, on the write
  // worker: the Advanced settings it carries changed
  void RebuildPerformanceProfile();
  // builds the profile for `settings` with the Advanced settings and sets it
  // on the local state and the device; caller holds mutex_
  void WritePerformanceProfileLocked(const PerformanceSettings& settings);
  // The exit filter status, the session device's handle the reader asks, and
  // its session, under a leaf lock: no sdk call runs under it.
  mutable std::mutex exitFilterMutex_;
  std::string exitFilterStatus_;
  std::uint64_t exitFilterDevice_ = 0;
  std::uint64_t exitFilterGeneration_ = 0;
  std::function<void(std::string status)> exitFilterHandler_;
  // a session's device: its status is read; the session ended: ""
  void BeginExitFilterStatus(std::uint64_t generation, std::uint64_t device);
  void EndExitFilterStatus();
  // `status` from session `generation`, published unless that session ended
  void NoteExitFilterStatus(std::uint64_t generation, std::string status);
  // Device::getExitFilterStatus by the handle, off the pass and off mutex_
  void ReadExitFilterStatusOnWorker();
  // The Advanced panel's controller, its listener and the page's handler,
  // under a leaf lock: no sdk call runs under it.
  std::mutex advancedVcMutex_;
  std::shared_ptr<urnet::AdvancedSettingsViewController> advancedVc_;
  std::optional<urnet::Sub> advancedVcSub_;
  std::function<void(urnet::AdvancedSettingsSnapshot)> advancedVcHandler_;
  // Each open takes the next: a snapshot of a controller closed since is not
  // handed on. And whether the open one's listener has handed one on, so the
  // snapshot read at its open, which may be older, is not handed on after it;
  // and the newest handed on (AdvancedSnapshot). Under advancedVcPublishMutex_,
  // which orders the pushes.
  std::mutex advancedVcPublishMutex_;
  std::uint64_t advancedVcGeneration_ = 0;
  bool advancedVcHeard_ = false;
  urnet::AdvancedSettingsSnapshot advancedSnapshot_;
  // whether the carrier picker shows (SetAdvancedCarriersWanted): an open
  // tells its controller
  std::atomic<bool> advancedCarriersWanted_{false};
  // opens it on the session's device, closing one before it; caller holds
  // mutex_ (SubscribeDrawer)
  void OpenAdvancedSettingsLocked();
  // closes the open one, and with `tellPage` hands the page an empty
  // snapshot; caller holds mutex_ (ClosePresentationLocked, an open)
  void CloseAdvancedSettingsLocked(bool tellPage);
  // hands the page `snapshot` of the controller of `generation`, unless it
  // closed since; `heard` is the listener's, the open's read is not
  void PushAdvancedSettings(std::uint64_t generation, urnet::AdvancedSettingsSnapshot snapshot, bool heard);
  std::shared_ptr<urnet::AdvancedSettingsViewController> AdvancedController();
  // The earnings email row's controller, the Api it was opened on, its
  // listener and the page's handler, under a leaf lock. No sdk call runs under
  // it: the controller tells a change's first push on the caller's thread,
  // inside the call.
  std::mutex earningsEmailMutex_;
  std::shared_ptr<urnet::AccountPreferencesViewController> earningsEmailVc_;
  // api_'s handle when it opened: a different one is a new Api
  std::uint64_t earningsEmailApi_ = 0;
  std::optional<urnet::Sub> earningsEmailSub_;
  std::function<void()> earningsEmailHandler_;
  // opens it on api_ (whose handle is `apiHandle`) and starts it, closing one
  // before it (RefreshEarningsEmail)
  void OpenEarningsEmail(std::uint64_t apiHandle);
  // closes the open one, and the page hears the row is gone (Logout,
  // BindApiLocked, a read signed out, an open)
  void CloseEarningsEmail();
  // calls the page's handler, outside earningsEmailMutex_
  void TellEarningsEmail();
  // the open controller, or none; the reference keeps its handle through a
  // call that a close overtakes
  std::shared_ptr<urnet::AccountPreferencesViewController> EarningsEmailController();
  // The stored sign-in as the newest read shown found it (PublishStoredSignIn),
  // and the revisions of the reads begun and of the read shown. A leaf lock:
  // nothing else is taken and no sdk call runs under it.
  mutable std::mutex storedSignInMutex_;
  StoredSignIn storedSignIn_;
  std::uint64_t storedSignInBegun_ = 0;
  std::uint64_t storedSignInPublished_ = 0;
  // ParsedJwt's and StoredClaimsJwt's read again, off the ui thread
  // (CoalescedWorker.h). Stopped with statsPublisher_: its read is a call into
  // the sdk.
  CoalescedWorker storedSignInReader_{[this] { ReadStoredSignIn(); }};
  // DecideLowDataWarning's worker (OrderedWorker.h): every balance asked is
  // decided, one at a time, in the order asked, so the sdk's once per threshold
  // holds as it did on the caller's thread. Stopped with statsPublisher_: its
  // jobs call into the sdk.
  OrderedWorker lowDataDecider_;
  // The stored settings as the newest read shown found them
  // (PublishStoredSettings), and the revisions of the reads begun and of the
  // read shown. A leaf lock, as storedSignInMutex_.
  mutable std::mutex storedSettingsMutex_;
  StoredSettings storedSettings_;
  std::uint64_t storedSettingsBegun_ = 0;
  std::uint64_t storedSettingsPublished_ = 0;
  // SetExitLocationPreferencesHandler's, under storedSettingsMutex_: it is set
  // on the UI thread while a reader may publish
  std::function<void()> onExitLocationPreferences_;
  // SetStoredKillSwitchHandler's, under storedSettingsMutex_ as the one above
  std::function<void(bool killSwitch)> storedSettingsKillSwitchHandler_;
  // The getters' read again, off the UI thread. Stopped with statsPublisher_.
  CoalescedWorker storedSettingsReader_{[this] { ReadStoredSettings(); }};
  // PostFileWork's worker (OrderedWorker.h). Stopped with statsPublisher_; the
  // jobs posted still run first, so a preference a flow wrote is saved.
  OrderedWorker fileWorker_;
  std::optional<urnet::DeviceRemote> device_;
  std::function<void()> onSidecarDevice_;
  // whether a network-visible provide key exists, pushed by
  // addProvideSecretKeysListener (DeviceRemote has no secret-keys getter --
  // the controller subscribes and caches the derived bit)
  std::atomic<bool> provideHasNetworkKey_{false};
  // The service's provider-only device as its last adopted status said
  // (AdoptServiceFacts): whether any status has been adopted at all, and the
  // device's running bit, live tier and network-key bit. Atomic for the reason
  // provideHasNetworkKey_ is: ReadStats reads them lock-free.
  std::atomic<bool> serviceProviderKnown_{false};
  std::atomic<bool> serviceProviderRunning_{false};
  std::atomic<int64_t> serviceProviderMode_{0};
  std::atomic<bool> serviceProviderNetworkKey_{false};
  // Its connected network peers as the last get_provider_stats answer said
  // (ProviderOnlyStatsLoop); -1 while unknown (no answer yet, an older service,
  // or a provider that stopped), which hides the count.
  std::atomic<int64_t> serviceProviderClients_{-1};
  std::optional<urnet::ConnectViewController> connectVc_;
  std::optional<urnet::ContractViewController> contractVc_;  // live throughput feed
  // K6/K7's one implementation of the settings, share and import rules.
  // shared_ptr and guarded by drawerMutex_ rather than mutex_: see
  // ExtenderController(). drawerMutex_ is the light lock the UI thread already
  // takes for cache reads, and the ordering mutex_ -> drawerMutex_ is the one
  // every Publish* already uses, so this adds no new lock order.
  std::shared_ptr<urnet::ExtenderViewController> extenderVc_;
  // the post quantum identity rows; shared_ptr under drawerMutex_, as
  // extenderVc_ is: see PostQuantumIdentityController()
  std::shared_ptr<urnet::PostQuantumIdentityViewController> pqiVc_;
  // per-peer contract rows: this single-feed VC (the client feed) owns the
  // egress+ingress coalescing, renewal atomicity, per-peer aggregation, the
  // closing/eject lifecycle, the at-top activity sort, the scrolled-away freeze,
  // and the pending count -- getContractRows() returns the FINAL ordered rows
  std::optional<urnet::ContractDetailsViewController> contractDetailsVc_;
  std::optional<urnet::BlockActionViewController> blockVc_;  // block actions + stats
  // provider chooser feed; shared, so its listener holds it weakly
  std::shared_ptr<urnet::LocationsViewController> locationsVc_;
  std::optional<urnet::PeerViewController> peerVc_;  // connected provide-enabled peers
  std::atomic<bool> peersListOff_{false};
  // the provider globe's selection + scroll wheel, shared across every app.
  // shared_ptr under drawerMutex_, as extenderVc_ is: the provider-locations
  // sheet calls it on the UI thread, which must not wait on mutex_, the sdk's
  // thread reads its window (PublishProviderLocations), and the write worker
  // removes through it. Set and reset with mutex_ held too, so the session code
  // reads it under mutex_ alone; everyone else takes a reference through
  // ProviderLocationsController(), which keeps the C handle registered for the
  // call while a teardown drops the host's.
  std::shared_ptr<urnet::ProviderLocationsViewController> providerLocationsVc_;
  // A reference to providerLocationsVc_, null with no presented session; holds
  // drawerMutex_ only for the copy.
  std::shared_ptr<urnet::ProviderLocationsViewController> ProviderLocationsController();
  // the sign-up form's name check listener (SetCreateNetworkNameListener),
  // copied out under its own lock by the sdk thread that calls it. Declared
  // before the Sub below, so the Sub is destroyed first.
  std::mutex networkNameListenerMutex_;
  std::function<void()> networkNameChanged_;
  // guards networkNameVc_ and networkNameSub_: the form calls the check on the
  // UI thread, which must not wait on mutex_. Taken after mutex_, never before.
  std::mutex networkNameVcMutex_;
  // network-name availability at sign-up; api-scoped, so it survives logout
  std::optional<urnet::NetworkNameValidationViewController> networkNameVc_;
  std::mutex nameReturnMutex_;
  std::function<void(std::string url)> nameReturnHandler_;
  // its listener, which calls the form's (networkNameChanged_)
  std::optional<urnet::Sub> networkNameSub_;
  std::vector<urnet::Sub> subs_;
  std::vector<urnet::Sub> presentationSubs_;
  bool presentationActive_ = false;

  // ---- the Hotspot proxy sheet's controller (SetProxyDevicesShown) ----------
  //
  // Whether the sheet shows: written on the UI thread, read under mutex_.
  std::atomic<bool> proxyDevicesShown_{false};
  // The open controller, set and reset with mutex_ held (the opener's job, the
  // presentation's open and close) and under drawerMutex_ too, so the write
  // worker reaches it through ProxyController() without mutex_, which a
  // bring-up holds for seconds. The listener holds it weakly, so a close never
  // releases it under a read.
  std::shared_ptr<urnet::ProxyViewController> proxyVc_;
  // the session it was opened on, to close it through that session's device
  std::uint64_t proxyVcSession_ = 0;
  // its listener, under mutex_
  std::optional<urnet::Sub> proxyDevicesSub_;
  // Moved by every open and close: a read of a controller closed since, or of
  // an older open, is dropped.
  std::atomic<std::uint64_t> proxyDevicesGeneration_{0};
  // A link waiting for the controller (OpenHotspotProxyLink), behind its own
  // leaf lock: set on the UI thread, taken by the opener's job.
  std::mutex proxyDevicesLinkMutex_;
  std::string proxyDevicesLink_;
  // The waiting link, cleared; "" for none.
  std::string TakeProxyDevicesLink();
  // Held across one read of the controller and its push, so the pushes arrive
  // in the order of their reads; takes no other lock, so the controller may
  // call its listener from anywhere, inside start() included.
  std::mutex proxyDevicesPublishMutex_;
  ProxyDevicesHandler onProxyDevices_;
  // Opens or closes the controller for proxyDevicesShown_, under mutex_, as
  // proxyDevicesOpener_'s job: a throw is logged, not propagated.
  void ApplyProxyDevicesShownOnWorker();
  // While the sheet shows, from the job and SubscribeDrawer; pushes the first
  // snapshot itself. Caller holds mutex_.
  void OpenProxyDevicesLocked();
  // From the job and ClosePresentationLocked; never throws. With the sheet
  // showing and no session left (`noSession`), pushes nullopt. Caller holds
  // mutex_.
  void CloseProxyDevicesLocked(bool noSession);
  // The controller's status and devices, pushed: on the controller's thread, or
  // for the first snapshot with mutex_ held.
  void PublishProxyDevices(urnet::ProxyViewController const& controller, std::uint64_t generation);
  // A reference to proxyVc_, null with none open; holds drawerMutex_ only for
  // the copy.
  std::shared_ptr<urnet::ProxyViewController> ProxyController();
  // Runs `write` on the write worker with the open controller, if any.
  void PostProxyWrite(const char* what, std::function<void(urnet::ProxyViewController&)> write);
  // Stopped with statsPublisher_ for the same reason: its job takes mutex_.
  CoalescedWorker proxyDevicesOpener_{[this] { ApplyProxyDevicesShownOnWorker(); }};

  // ---- the hotspot proxy's join notification (SetProxyDeviceJoinedHandler) --
  //
  // The session whose joins are told and the joins it has told, behind their
  // own leaf lock: never mutex_, because the listener runs on an sdk thread
  // while a bootstrap holds mutex_ for seconds. Begun by BootstrapSession with
  // the listener, ended by TeardownSessionLocked; a join of a session that
  // ended or was replaced is dropped. The handler only marshals, so it runs
  // under the lock, and no join of an ended session is told after the end.
  std::mutex proxyDeviceEventMutex_;
  // the sessionGeneration_ the listener belongs to; 0: none
  std::uint64_t proxyDeviceEventGeneration_ = 0;
  hotspotproxy::JoinNotices proxyDeviceJoins_;
  ProxyDeviceJoinedHandler onProxyDeviceJoined_;
  void BeginProxyDeviceEvents(std::uint64_t generation);
  void EndProxyDeviceEvents();
  void NoteProxyDeviceEvent(std::uint64_t generation, urnet::HotspotProxyDeviceEvent const& event);

  // ---- provider locations with NO service session (class A) -----------------
  //
  // Guarded by their OWN mutex, not mutex_: the UI thread reads them
  // (CurrentFilteredLocations), and mutex_ is held across a whole
  // BootstrapSession (service connect, hello, start_tunnel - seconds). Lock
  // order is mutex_ -> apiLocationsMutex_ and never the reverse, and no sdk call
  // that can call back is made holding it.
  std::mutex apiLocationsMutex_;
  // The sdk's LocationsViewController on api_ (Api::openLocationsViewController),
  // the list while there is no device feed. Shared, so a reader keeps its handle
  // across a close (CloseApiLocationsLocked).
  std::shared_ptr<urnet::LocationsViewController> apiLocationsVc_;
  std::optional<urnet::Sub> apiLocationsSub_;
  // What the user wants (the search box): the query both feeds run.
  std::string apiLocationsQuery_;
  // THE SINGLE-WRITER GATE. True for exactly as long as locationsVc_ is open.
  // Atomic because the no-device controller's listener reads it from an SDK
  // thread while the view controller is opened and closed under mutex_ on
  // another. While it is
  // set, the api path pushes NOTHING: the device feed is the better source (it
  // is live and it drives server-side search) and two writers into one UI state
  // is the bug this exists to prevent.
  std::atomic<bool> deviceFeedOpen_{false};

  // Drawer caches (change detection + on-demand snapshots), guarded by
  // drawerMutex_ because the SDK listeners fire on their own threads.
  std::mutex drawerMutex_;
  // held by one push of the app split sets, over its read and its send; taken
  // inside mutex_ by the drawer's first push, and alone by a change's
  std::mutex appSplitPushMutex_;
  // The session's split tunnel enforcement (SubscribeDrawer). Under mutex_.
  std::optional<urnet::SplitTunnelEnforcement> splitEnforcement_;
  std::vector<urnet::ThroughputPoint> lastThroughputPoints_;
  int64_t throughputWindowSeconds_ = 60;
  std::vector<ContractPeerRow> lastContractRows_;
  std::vector<BlockActionItem> lastBlockActions_;
  int64_t lastAllowedCount_ = 0;
  int64_t lastBlockedCount_ = 0;
  std::vector<SplitRule> lastSplitRules_;
  // The session's split rules controller (SubscribeDrawer), read from the UI
  // thread through SplitRulesController(); and the last block actions by id,
  // which the controller's editor and quick actions take. Under drawerMutex_.
  std::shared_ptr<urnet::SplitRulesViewController> splitRulesVc_;
  // The session's app split controller (SubscribeDrawer), the same way.
  std::shared_ptr<urnet::AppSplitViewController> appSplitVc_;
  // The two screens over the stored rules (OpenStoredSplitControllersLocked),
  // used while no session's controllers are open, and their listeners.
  std::shared_ptr<urnet::SplitRulesViewController> storedSplitRulesVc_;
  std::shared_ptr<urnet::AppSplitViewController> storedAppSplitVc_;
  std::vector<urnet::Sub> storedSplitSubs_;
  std::unordered_map<std::string, urnet::BlockAction> lastBlockActionsById_;
  // the dedup baseline for the transport bar feed (PublishThroughput)
  TransportDistributionSnapshot lastTransportDistribution_;
  ExtenderStatusView lastExtenderStatus_;
  ExtenderProvideStatusView lastExtenderProvideStatus_;
  // Set by SetProvideExtender, and for the provider-only device's status by
  // WriteProviderOnlyExtender once the service answered: the next status
  // publishes even when it equals the last one. The row painted a local guess
  // after the write (N7), and only a pushed status replaces it.
  bool extenderProvideRepublish_ = false;
  // the statistics feed's caches (O8), refreshed by PublishThroughput
  std::vector<urnet::ThroughputPoint> lastProviderPoints_;
  std::vector<urnet::ThroughputPoint> lastExtenderPoints_;
  bool lastHasProviderStats_ = false;
  TransportDistributionSnapshot lastProviderDistribution_;
  // What PublishProviderOnlyPeersLocked last pushed; nullopt once forgotten.
  std::optional<urnet::NetworkPeerList> lastProviderOnlyPeers_;
  // The value-compare baselines for the two signal-only provider feeds; see
  // CurrentProviderLocations() for why an identity compare is not enough.
  std::vector<ProviderLocationRow> lastProviderLocations_;
  std::vector<ProviderIdentityRow> lastProviderIdentities_;

  // The session status to report for "we have a device, and it is/isn't on a
  // location" — derived from sessionMode_ so an rpc-only session can never
  // surface TunnelState::Up. Every place that used to hand-build such a status
  // goes through here.
  proto::TunnelStatus SessionStatus(bool haveLocation) const;
  // Take the two facts only the SERVICE can observe out of ANY status it sent —
  // an event, or the reply to hello/get_state. It used to be done only for
  // events, so a reattach (app restarted over a live session) adopted neither:
  // hello carries both and they were read for `state`/`mode` and dropped, and
  // the first thing the reattached session then pushed was a synthesised
  // SessionStatus carrying the DEFAULTS — dns_applied=false, wfp_state=off —
  // which renders a healthy protected tunnel as degraded and unguarded until
  // some later start/stop event happens to correct it.
  void AdoptServiceFacts(const proto::TunnelStatus& st);
  // Holds per-app split tunneling's availability (serviceAppSplit_) and tells
  // onAppSplit_ when it changed. From AdoptServiceFacts for a status the
  // service sent, and with unknown when the control channel drops.
  void AdoptAppSplit(const appsplit::State& split);

  // ---- R1 SELF-EXCLUSION FOR *THIS* PROCESS --------------------------------
  //
  // Pin this process's SDK sockets to the physical NIC while the service's
  // tunnel is up, and unpin when it is not.
  //
  // WHY THIS EXISTS AT ALL. The service solved R1 for itself at step 2/8 —
  // EgressMonitor -> urnet::setEgressInterfaceIndex, i.e. IP_UNICAST_IF on every
  // socket the SDK opens — so its own platform traffic never follows the routes
  // it is about to install into the tun. That setter is PROCESS-GLOBAL inside
  // one loaded copy of URnetworkSdk.dll, and this app loads its OWN copy with
  // its OWN Go runtime for its OWN Api/LocalState/DeviceRemote. So the service's
  // bind covers urnetworkd and cannot reach here, and both mechanisms that were
  // supposed to keep our platform traffic out of our own tunnel — the egress
  // bind and the WFP app-id permit — were designed around the service and never
  // covered the UI. Measured 2026-08-08: "[dtm]failed to refresh JWT: Timeout."
  // from URnetwork.exe (pid 2584) while a tunnel was up.
  //
  // THE INDEX COMES FROM THE SERVICE (TunnelStatus::egress_index4). It is not
  // recomputed here on purpose: the correct answer requires excluding the tun's
  // LUID, only the service knows it, and EgressMonitor already implements the
  // retain-last-good-rather-than-unbind rule that R1 depends on. Two
  // implementations of that rule would eventually disagree, and the failure mode
  // of disagreeing is a socket that silently follows the tun.
  //
  // IT IS HALF OF A PAIR. On its own it would make things WORSE, not better: the
  // baseline WFP floor blocks everything that is not urnetworkd, loopback, LAN
  // or the tun, so an app socket moved onto the physical NIC would be blocked
  // outright. The other half is the app-id permit the service installs in
  // every state with a policy, Armed included (WfpConfig::app_image_path; P20,
  // owner 2026-12-15). Do not land one without the other.
  //
  // Name resolution uses connect's Windows in-process resolver while this bind
  // is active. Its query socket is therefore also owned by URnetwork.exe and
  // pinned to this interface; the service's Connected policy repeats the exact
  // app-id exemption at UDP/TCP port 53 in the DNS sublayer for that reason.
  //
  // A bind that MOVES to an interface — the first one under a tunnel, and every
  // move after it, which the service pushes as it happens (Wi-Fi to ethernet, a
  // phone hotspot) — also tells this process's sdk the network moved
  // (urnet::networkChanged, on sdkNetworkKick_). Its pooled api connections
  // were made unbound or pinned to the interface just left, and without that
  // they wait out their timeouts on it. Unbinding tells it nothing: a socket
  // pinned to the physical NIC still leaves through it.
  //
  // Idempotent and change-gated; safe from the pipe reader thread.
  void ApplySdkEgressBind(int64_t index4, int64_t index6, const char* why);

  // ---- the network country (Common/NetworkCountry.h; open bug P052) ---------
  //
  // The country of the mobile broadband network carrying the default route, ""
  // for none: what the sdk's extender dials fall back to while the extender
  // hint cannot be fetched. Like the egress binding above it is process-global
  // inside one copy of the sdk (urnet::setNetworkCountryCode), and two
  // processes dial: this one (sign-in, account, the api) and the service, whose
  // devices are the tunnel session's and the provider-only one. So this
  // process reads it, applies it to its own sdk before the network spaces are
  // built, and hands it to the service — in start_tunnel and start_provider,
  // which apply it before their device is built, and in set_network_country
  // whenever it changes and whenever this process greets a service
  // (BootstrapSession), whose running devices may hold an older one.

  // Start the watch (NetworkCountryWatch.h), subscribe it to the OS's route and
  // interface changes, and wait briefly for its first report. Once, from
  // Initialize, before the space manager exists.
  void StartNetworkCountryWatch();
  // The watch's report, on its thread: this process's sdk first, then the
  // service. Never takes mutex_: Initialize holds it while it waits for the
  // first report.
  void ApplyNetworkCountry(const netcountry::Reading& reading);
  // set_network_country with the current reading, read under the push lock so
  // the last push the service hears carries the last reading. A service too old
  // for the verb answers "unknown request type" and keeps no country, as before
  // it existed. Safe from any thread; takes no mutex_.
  void PushNetworkCountry(const char* why);
  // After a start_tunnel or start_provider that carried `sent`: the push above,
  // when the reading is no longer `sent`. A start carries the reading it was
  // built with, outside the push lock, so a change the watch pushed meanwhile
  // can reach the service first and the start then puts the older country
  // back; this puts the newer one back in turn. Takes no mutex_.
  void PushNetworkCountryIfMoved(const netcountry::Reading& sent, const char* why);
  // The reading last applied to this process's sdk; empty before the first.
  netcountry::Reading CurrentNetworkCountry() const;

  // The control channel dropped. Runs on the pipe reader thread.
  void OnServiceDisconnected();
  // Build and push the persistent notice from the CURRENT session state.
  // Caller holds mutex_ (it reads device_).
  void PublishModeNotice();
  // Push a "there is no usable app control session, and here is why" notice.
  // The user stays signed in; see ModeNotice::Kind::SessionFailed.
  void PublishSessionFailure(const std::string& why);
  // Copies of the two handlers, taken under noticeMutex_. Invoke the COPIES, so
  // the lock is never held across the calls.
  ModeNoticeHandler ModeNoticeHandlerCopy() const;
  ModeNoticeHandler ModeNoticeObserverCopy() const;
  // Deliver `notice` to both slots, observer first.
  void DeliverModeNotice(const ModeNotice& notice) const;

  ServiceClient service_;
  // Set once in Initialize() from URNETWORK_RPC_ONLY; never changes after.
  proto::StartMode requestedMode_ = proto::StartMode::Tunnel;
  // Set from the service's reply/hello whenever a session is established, and
  // reset here when one is torn down. Defaults to RpcOnly — the mode that
  // CLAIMS LESS — matching the policy TunnelStatus::from_json states for an
  // unreadable mode. With no session there is certainly no tunnel, so a stray
  // read before or after one must not be able to render "connected".
  std::atomic<proto::StartMode> sessionMode_{proto::StartMode::RpcOnly};
  // "There is a session AND the service that holds it is still there." Written
  // wherever device_ is created or destroyed and cleared when the control
  // channel drops (the service owns the tunnel: its process dying takes the
  // session with it, whatever this side still holds). Atomic because the strip
  // reads it from the UI thread — see HasSession().
  std::atomic<bool> hasSession_{false};
  // The rpc endpoint of the LIVE session, so the statuses this process
  // SYNTHESISES (SessionStatus) carry it too. Without this the advanced strip's
  // RPC field read "none" for the whole life of a healthy session, because the
  // only statuses that ever carried a host:port were the ones the service sent.
  //
  // Guarded by wfpStateMutex_, not mutex_: SessionStatus() runs both with
  // mutex_ held and without it (a listener callback can be either, see there),
  // and this is already the lock over "the last facts we know about the
  // session".
  std::string sessionRpcHostPort_;
  // The last values the SERVICE reported for the two facts only it can observe:
  // whether the tun's resolvers actually took, and whether the WFP
  // leak-prevention policy is in force. Cached so SessionStatus() — which this
  // process synthesises — reports what is true instead of the struct defaults.
  // Both default to the DEGRADED reading, so a status pushed before the service
  // has ever spoken understates protection rather than overstating it.
  std::atomic<bool> lastServiceDnsApplied_{false};
  // ...and the third, which used to be SYNTHESISED from the mode flag
  // (`mode == Tunnel && service_.IsConnected()`). That inference is the class
  // of belief the disconnect bug was made of: after a Disconnect the mode flag
  // and the pipe were both still exactly as they had been, so every synthesised
  // status went on asserting "routes are installed right now" — the field
  // Protocol.h nominates as THE answer to "is my traffic going through the
  // tunnel" — with no idea whether they were. Carried from the service like its
  // two neighbours instead; the service is the process that owns the routes.
  std::atomic<bool> lastServiceRoutesInstalled_{false};
  // TunnelStatus::held_for_reconnect, carried like its neighbours: the service
  // holds the floor while the session reconnects, which reads as a connect in
  // progress (ClampCaptureStats), never as the kill switch's block.
  std::atomic<bool> lastServiceHeldForReconnect_{false};
  // TunnelStatus::system_stopped, as the last real status said it
  // (AdoptServiceFacts), and the connect page's handler for its changes, under
  // systemStoppedHandlerMutex_, a leaf.
  std::atomic<bool> lastServiceSystemStopped_{false};
  std::mutex systemStoppedHandlerMutex_;
  std::function<void(bool systemStopped)> onServiceSystemStopped_;
  // Held reconnects since the tunnel was last up (ReconnectHeldSession): the
  // index into the service recovery's backoff, so a device that keeps wedging
  // is not restarted in a tight loop.
  std::atomic<std::size_t> heldReconnectAttempt_{0};
  std::atomic<proto::TunnelState> lastServiceState_{proto::TunnelState::Stopped};
  // Whether lastServiceState_ is the service's word: set, after it, by the
  // first status adopted (AdoptedServiceState).
  std::atomic<bool> serviceStateKnown_{false};
  // "THE LAST THING THE USER ASKED FOR WAS OFF." Written by the session worker
  // from the gesture it just dequeued, read by gesture::Decide for EnsureSession
  // alone (see AppFacts::userDisconnected).
  //
  // Deliberately NOT persisted. It is about this run of the app: a launch is a
  // fresh start and its resume path should bring the session up as it always
  // has. What it protects is the window in between — the service dying and
  // coming back, or a network-space change, silently re-installing the capture
  // routes on a machine whose owner pressed Disconnect and walked away. Before
  // Disconnect tore the DeviceRemote down, `if (device_)` made that impossible
  // by accident; it is a rule now instead.
  std::atomic<bool> userDisconnected_{false};
  mutable std::mutex wfpStateMutex_;
  std::string lastServiceWfpState_ = "off";
  // Per-app split tunneling's availability as the service last reported it
  // (CurrentAppSplit): the driver loads in the service's process, so only its
  // own status can say. Written by AdoptAppSplit alone, which tells
  // onAppSplit_ on a change. The handler has its own lock, held only to set it
  // or copy it out: it is set on the UI thread and told from the others.
  std::atomic<appsplit::State> serviceAppSplit_{};
  std::mutex appSplitHandlerMutex_;
  std::function<void()> onAppSplit_;
  // ---- aggregate connection health (#27) ------------------------------------
  // The one Tracker (ConnectionHealth.h) behind its own SMALL lock, never
  // mutex_: ReadStats is deliberately lock-free against mutex_ (it runs on SDK
  // callback threads and the stats publish worker while a bootstrap can hold
  // mutex_ for seconds, and with mutex_ already held, for SubscribeStats' snapshot
  // and for the listeners ConnectLocked's write tells inline on the session
  // worker), and the tracker is folded in at the end of ReadStats. The
  // lock covers Update and NoteNewAttempt from the session worker; it is held
  // across nothing else.
  mutable std::mutex healthMutex_;
  health::Tracker healthTracker_;
  // The last read sequence ReadStats handed out (LiveStats::readSequence).
  std::atomic<std::uint64_t> statsReadSequence_{0};
  // RepublishStats' reads, off the caller's thread (CoalescedWorker.h). Stopped
  // with this object's other threads, above mutex_, by Quit and the destructor:
  // a read in flight is waited out, and none starts after.
  CoalescedWorker statsPublisher_{[this] { PublishStatsOnWorker(); }};
  // EnsureLocations' work, off the caller's thread, stopped with
  // statsPublisher_ for the same reason.
  CoalescedWorker locationsOpener_{[this] { EnsureLocationsOnWorker(); }};
  // RequestDrawerSeed's reads, stopped with statsPublisher_ for the same reason.
  DrawerSeedHandler onDrawerSeed_;
  CoalescedWorker drawerSeedReader_{[this] { ReadDrawerSeedOnWorker(); }};
  // ---- the DNS blocked lookups count (RequestDnsBlockedCount) ----
  // The session's device handle and the session it belongs to, behind their
  // own leaf lock, as the client limit feed keeps them: the reader asks the
  // device by its handle through the c abi, never through device_, so it takes
  // no mutex_, and a read behind a held command waits on its own thread. Set by
  // BootstrapSession and cleared by TeardownSessionLocked, both under mutex_;
  // a handle the teardown has released since answers 0, and a count read for a
  // session that ended or was replaced meanwhile is dropped. Stopped with
  // statsPublisher_ for the same reason.
  mutable std::mutex dnsBlockedCountMutex_;
  std::uint64_t dnsBlockedCountDevice_ = 0;
  // the sessionGeneration_ the handle belongs to; 0: none
  std::uint64_t dnsBlockedCountGeneration_ = 0;
  DnsBlockedCountHandler onDnsBlockedCount_;
  void ReadDnsBlockedCountOnWorker();
  CoalescedWorker dnsBlockedCountReader_{[this] { ReadDnsBlockedCountOnWorker(); }};
  // ---- the DNS editor's live lookups (SetDnsLookupsShown) ----
  // Whether the editor shows, and whether its list is at the top of its
  // lookups: written on the UI thread, read under mutex_.
  std::atomic<bool> dnsLookupsShown_{false};
  std::atomic<bool> dnsLookupsAtTop_{true};
  // The open view controller and its listener, under mutex_. The listener
  // holds the controller weakly, so a close never releases it under a read.
  std::shared_ptr<urnet::DnsLookupViewController> dnsLookupVc_;
  std::optional<urnet::Sub> dnsLookupsSub_;
  // Held across one read of the controller and its push, so the pushes arrive
  // in the order of their reads: a new lookup and a moved top are told on
  // different threads, and an older read pushed last would hide the rows the
  // top just showed. Only drawerMutex_ is taken while it is held, and it comes
  // after mutex_ when both are held (the seed).
  std::mutex dnsLookupsPublishMutex_;
  // Under drawerMutex_: the open controller's generation, which drops a read
  // of a closed one, and the last list and pending count pushed.
  std::uint64_t dnsLookupsGeneration_ = 0;
  std::vector<DnsLookupItem> lastDnsLookups_;
  int64_t lastDnsLookupsPendingCount_ = 0;
  DnsLookupsHandler onDnsLookups_;
  // Opens or closes the view controller for dnsLookupsShown_ and tells an open
  // one dnsLookupsAtTop_, under mutex_, as dnsLookupsOpener_'s job: a throw is
  // logged, not propagated.
  void ApplyDnsLookupsShownOnWorker();
  // While the editor shows, from the job and SubscribeDrawer; seeds its own
  // list. Caller holds mutex_.
  void OpenDnsLookupsLocked();
  // From the job and ClosePresentationLocked; pushes an empty list, and never
  // throws. Caller holds mutex_.
  void CloseDnsLookupsLocked();
  // The controller's lookups, newest first, and its pending count, pushed when
  // either changed: on an sdk callback thread, or for the seed with mutex_ held.
  void PublishDnsLookups(urnet::DnsLookupViewController const& controller,
                         std::uint64_t generation);
  // Stopped with statsPublisher_ for the same reason: its job takes mutex_.
  CoalescedWorker dnsLookupsOpener_{[this] { ApplyDnsLookupsShownOnWorker(); }};
  // ---- the slow-internet feed (SetTransportDelayHandler) ----
  // The session's device handle, the session it belongs to, the last reading
  // and whether the remote is connected, behind their own leaf lock: never
  // mutex_, because the listeners and the reader run on sdk threads while a
  // bootstrap holds mutex_ for seconds. The reader asks the device by its
  // handle through the c abi, as AuthLogoutCause.h does, so it reads nothing
  // of device_; a handle a teardown has released since answers nothing.
  mutable std::mutex transportDelayMutex_;
  std::uint64_t transportDelayDevice_ = 0;
  // the last reading and the remote's presence, for the sessionGeneration_ they
  // belong to
  RemoteFeed<slow::Reading> transportDelayFeed_;
  // what the handler was last told: nullopt, unavailable, until a session
  // has a reading over a connected remote
  std::optional<slow::Reading> transportDelayPublished_;
  TransportDelayHandler onTransportDelay_;
  // The listener's reading or the remote's presence, for the session
  // `generation`; a stale session's is dropped.
  void NoteTransportDelay(std::uint64_t generation, slow::Reading reading);
  void NoteTransportDelayRemote(std::uint64_t generation, bool remoteConnected);
  // Starts the session's feed (BootstrapSession, mutex_ held) and ends it
  // (TeardownSessionLocked): the ended feed publishes unavailable.
  void BeginTransportDelay(std::uint64_t generation, std::uint64_t device);
  void EndTransportDelay();
  // Pushes the gated value when it changed. Caller holds transportDelayMutex_.
  void PublishTransportDelayLocked();
  // RefreshTransportDelay's reads, stopped with statsPublisher_ for the same
  // reason.
  void ReadTransportDelayOnWorker();
  CoalescedWorker transportDelayReader_{[this] { ReadTransportDelayOnWorker(); }};
  // The exit filter status's read, off the UI thread and off mutex_: its
  // getter is an rpc. Stopped with statsPublisher_.
  CoalescedWorker exitFilterReader_{[this] { ReadExitFilterStatusOnWorker(); }};
  // ---- the client limit feed (SetClientLimitHandler) ----
  // The slow-internet feed's shape, for the same reasons: the session's device
  // handle, the session it belongs to, the last reading and whether the remote
  // is connected, behind their own leaf lock, and the reader and the retry ask
  // the device by its handle through the c abi, never through device_.
  mutable std::mutex clientLimitMutex_;
  std::uint64_t clientLimitDevice_ = 0;
  // the last reading and the remote's presence, for the sessionGeneration_ they
  // belong to
  RemoteFeed<clientlimit::Reading> clientLimitFeed_;
  // what the handler was last told: nullopt until a session has a reading over
  // a connected remote
  std::optional<clientlimit::Reading> clientLimitPublished_;
  ClientLimitHandler onClientLimit_;
  // The listener's reading or the remote's presence, for the session
  // `generation`; a stale session's is dropped.
  void NoteClientLimit(std::uint64_t generation, clientlimit::Reading reading);
  void NoteClientLimitRemote(std::uint64_t generation, bool remoteConnected);
  // Starts the session's feed (BootstrapSession, mutex_ held) and ends it
  // (TeardownSessionLocked): the ended feed publishes nullopt.
  void BeginClientLimit(std::uint64_t generation, std::uint64_t device);
  void EndClientLimit();
  // Pushes the gated value when it changed. Caller holds clientLimitMutex_.
  void PublishClientLimitLocked();
  // The bootstrap's one read (registration does not replay the current
  // value), and RetryClientLimit's call, each on its worker: both are rpcs that
  // can wait out the rpc timeout. Stopped with statsPublisher_.
  void ReadClientLimitOnWorker();
  CoalescedWorker clientLimitReader_{[this] { ReadClientLimitOnWorker(); }};
  void RetryClientLimitOnWorker();
  CoalescedWorker clientLimitRetrier_{[this] { RetryClientLimitOnWorker(); }};
  void RetryClientLimitAfterChangeOnWorker();
  CoalescedWorker clientLimitChangeRetrier_{[this] { RetryClientLimitAfterChangeOnWorker(); }};
  // ---- the device list (OpenManageDevices) ----
  // What the open list was opened on.
  enum class ManageDevicesOwner { None, Device, Api, SignIn };
  // The open list, behind its own leaf lock (order: mutex_, then this one).
  // Every call on the list returns at once (the sdk works on goroutines), and
  // its listener takes no lock of this host's, so the lock is never held across
  // a wait, and a listener the list calls from inside Refresh or RemoveDevice
  // cannot deadlock against it.
  mutable std::mutex manageDevicesMutex_;
  urnet::ManageDevicesViewController manageDevicesVc_;
  ManageDevicesOwner manageDevicesOwner_ = ManageDevicesOwner::None;
  // the sessionGeneration_ a device's list belongs to
  std::uint64_t manageDevicesSession_ = 0;
  urnet::Sub manageDevicesSub_;
  // the sheet's, shared with the listener, which copies it
  std::shared_ptr<ManageDevicesHandler> manageDevicesHandler_;
  bool manageDevicesForSignIn_ = false;
  // Moved by every open and close, outside any lock: a list opened, or a
  // snapshot sent, for an older open is dropped.
  std::atomic<std::uint64_t> manageDevicesGeneration_{0};
  // Opens the list of open `generation` (the writer's job, mutex_ held).
  void OpenManageDevicesLocked(std::uint64_t generation);
  // Closes the open list: through the device it was opened on while that
  // device is still the session's, else by itself. Caller holds mutex_ and
  // manageDevicesMutex_.
  void CloseManageDevicesVcLocked();
  // Opens the list on the Api (no device): with the refused sign-in's token
  // and its retry, or the stored sign-in token and none. Caller holds mutex_
  // and manageDevicesMutex_; false when there is no token to open it with.
  bool OpenManageDevicesOnApiLocked(bool forSignIn);
  // Subscribes the open list's listener and hands the sheet its first snapshot.
  // Caller holds manageDevicesMutex_.
  void StartManageDevicesLocked(std::uint64_t generation);
  // The session tears down under a device's list: open it again on the Api.
  // Caller holds mutex_; device_ is still the session's.
  void ReopenManageDevicesOffDeviceLocked();
  // ---- the refused sign-in (RegisterNetworkClient) ----
  // The sign-in token and auth epoch of the sign-in the network's client limit
  // refused last, behind its own leaf lock. In memory only, as the Api already
  // holds the token.
  struct RefusedSignIn {
    std::string byJwt;
    std::uint64_t epoch = 0;
  };
  mutable std::mutex refusedSignInMutex_;
  std::optional<RefusedSignIn> refusedSignIn_;
  // The device list freed a slot for it (ManageDevicesSignInRetry): its
  // registration again, with the same token and epoch. Its outcome reaches the
  // window through the auth state, as the first attempt's did.
  void RetryRefusedSignIn();
  // ---- the unregistered sign-in (RegisterNetworkClient, RetryRegistration) --
  // The network token and auth epoch of the last sign-in whose client step
  // failed, behind refusedSignInMutex_, a leaf lock. In memory only.
  struct UnregisteredSignIn {
    std::string byJwt;
    std::uint64_t epoch = 0;
  };
  std::optional<UnregisteredSignIn> unregisteredSignIn_;
  // the keyed sign-in calls running (KeyedSignInInFlight): each adds one as
  // it is sent and takes it back first thing in its callback
  std::atomic<int> keyedSignIns_{0};
  // ---- the new account's saved sign-in (NewAccountSignIn.h) ----
  // The record as it is on disk, and the space it belongs to, behind
  // newAccountMutex_, a leaf lock that also serializes the file's writes.
  mutable std::mutex newAccountMutex_;
  std::optional<newaccount::Record> newAccount_;
  std::string newAccountHostName_;
  // A sign-up answered the network token `byJwt`: saved at once, a
  // recovery-phrase account's phrase marked unconfirmed.
  void SaveNewAccountSignIn(const std::string& byJwt, bool phraseUnconfirmed);
  // This device's client step went through with `byJwt`: the token goes, the
  // mark stays for its account; another account drops the record.
  void NoteNewAccountSignedIn(const std::string& byJwt);
  // The phrase of the account `byJwt` signs was confirmed as saved.
  void NoteRecoveryPhraseConfirmed(const std::string& byJwt);
  // A sign-out or a network switch: the record and its file go.
  void ClearNewAccountSignIn();
  // A launch, or a new space: the space's name and the record on disk, whose
  // token with no client stored (`clientStored`) becomes the unregistered
  // sign-in; with one stored (`storedByJwt`), its account's client step went
  // through. Caller holds mutex_.
  void LoadNewAccountSignInLocked(const std::string& hostName, bool clientStored,
                                  const std::string& storedByJwt);
  // Writes newAccount_, or removes the file for none. Caller holds
  // newAccountMutex_.
  void StoreNewAccountLocked();
  // ---- the create step's kept request (SendNetworkCreate) ----
  // The networkCreate args a create step sent, with what names its identity,
  // behind refusedSignInMutex_, until its sign-up has a definitive answer, a
  // discovery ends it, or a sign-out or a network switch. In memory only: it
  // holds a password, an identity token or a wallet's signature.
  struct KeptSignUp {
    urnet::NetworkCreateArgs args;
    // a sign-up with an identity token: its provider, for the refusal's words
    std::string ssoProvider;
    std::uint64_t epoch = 0;
    // the identity: the user auth, the identity token or the wallet address
    std::string userAuth;
    std::string authJwt;
    std::string walletAddress;
    // which request this is, so an older one's answer leaves a newer one kept
    std::uint64_t serial = 0;
  };
  std::optional<KeptSignUp> keptSignUp_;
  std::uint64_t keptSignUpSerial_ = 0;
  // Send `args`, kept as `kept` until a definitive answer, and answer `done`
  // as CreateNetwork does: the client step after a network.
  void SendNetworkCreate(KeptSignUp kept, std::function<void(AuthResult)> done);
  // ---- the sign-out's tail (Logout, SignOutRun.h) ----
  // A registration waiting for the tail: RegisterNetworkClient's arguments.
  struct DeferredSignIn {
    std::string byJwt;
    std::function<void(AuthResult)> done;
    std::uint64_t epoch;
  };
  signoutrun::SignOutRun<DeferredSignIn> signOutRun_;
  std::function<void(bool)> onSignOutProgress_;
  // Logout's steps 3 and 4 under mutex_, then the sign-in that waited for them.
  // Stopped with statsPublisher_, above mutex_: a tail in flight is waited out.
  void SignOutTail();
  void SignOutTailLocked();
  // The server half of a sign-out, and of a sign-in abandoned after the server
  // created its client: while api_ still holds the network credential. The
  // server does not deactivate a client when its session is revoked, so a
  // client left behind counts toward the network's active top-level clients
  // until the idle reap. Callers hold mutex_.
  void ServerSignOutLocked();
  void RemoveAbandonedClientLocked(const std::optional<std::string>& clientId);
  CoalescedWorker signOutWorker_{[this] { SignOutTail(); }};
  // ApplySdkEgressBind's "the network moved" for this process's own sdk, off
  // the caller's thread: that is the pipe reader, which must stay free to read,
  // or the bootstrap thread holding mutex_. Moves coalesce into the last one.
  // Stopped with statsPublisher_.
  CoalescedWorker sdkNetworkKick_{[] { urnet::networkChanged(); }};
  void ReadDrawerSeedOnWorker();
  // SelectedLocation's value: kept by the presented controller's selection
  // listener and seeded as it opens (SubscribeStats), cleared when the session
  // ends (ClosePresentationLocked). A leaf, held across nothing.
  std::mutex selectedLocationMutex_;
  std::optional<urnet::ConnectLocation> selectedLocation_;
  // The last destination the session's device reported (its connect location
  // listener), under the same mutex: what ReconnectHeldSession reconnects to.
  // A destination removed is not recorded, so a held reconnect returns to the
  // last place the user was connected to. Cleared on sign-out with the rest of
  // the account's state.
  std::optional<urnet::ConnectLocation> lastConnectLocation_;
  void KeepSelectedLocation(std::optional<urnet::ConnectLocation> location);
  // The session device's notice that the selected location has no
  // post-quantum exits right now, as its listener last said, and the
  // sessionGeneration_ it belongs to (0: none): set by BootstrapSession,
  // cleared by TeardownSessionLocked. ReadStats carries it while no connect
  // view controller is open, so the tray says it with the window hidden. A
  // leaf, held across nothing: the listener writes on an sdk thread while a
  // bootstrap can hold mutex_.
  std::mutex devicePostQuantumMutex_;
  std::uint64_t devicePostQuantumGeneration_ = 0;
  std::optional<urnet::PostQuantumUnavailable> devicePostQuantumUnavailable_;
  // EnsureLocationsLocked under mutex_, as locationsOpener_'s job: a throw is
  // logged, not propagated.
  void EnsureLocationsOnWorker();
  // The drawer mutations' writes, in the order made (OrderedWorker.h). Stopped
  // with the stats publisher, above mutex_: the writes still queued run first.
  OrderedWorker writer_;
  // Queues a drawer mutation's write on writer_; `what` names it in the log.
  void PostWrite(const char* what, std::function<void()> job);
  // The session's split rules controller, or none, for a call on any thread;
  // the handle stays registered while the caller holds it.
  std::shared_ptr<urnet::SplitRulesViewController> SplitRulesController();
  // The same for the app split screen.
  std::shared_ptr<urnet::AppSplitViewController> AppSplitController();
  // The last published block action with `actionId`, as the sdk gave it.
  std::optional<urnet::BlockAction> BlockActionFor(const std::string& actionId);
  // The egress binding currently in force on THIS process's SDK instance, as a
  // packed (index4, index6) pair, and the lock that keeps the compare and the
  // SDK call together.
  //
  // -1 means "never applied", which is distinct from 0 ("applied, and it is the
  // unbound state"): without that distinction the first status carrying 0 would
  // be a no-op and a stale bind from a previous session could survive.
  //
  // ITS OWN LOCK, AND NOT AN ATOMIC. There are two writers — the pipe reader
  // thread (pushed status) and the bootstrap thread (hello, and the start_tunnel
  // reply) — and with a bare compare-and-swap they can interleave so that the
  // LAST call into the SDK carries the FIRST thread's value. The state that
  // leaves behind is a process pinned to a stale interface with nothing left to
  // correct it, which is the exact failure this whole mechanism exists to
  // prevent. Held only across the compare and the setter, never across a
  // handler, and never together with mutex_ — the bootstrap thread holds mutex_
  // when it gets here, so taking them in the other order anywhere would be a
  // deadlock.
  std::mutex egressMutex_;
  int64_t sdkEgressBound_ = -1;
  // The network country last applied to this process's sdk, under its own
  // lock: written by the watch's thread, read by the bootstrap and the provider
  // reconcile for their requests.
  mutable std::mutex networkCountryMutex_;
  netcountry::Reading networkCountry_;
  // Serializes the pushes (PushNetworkCountry). mutex_ may be held when it is
  // taken, never the other way round.
  std::mutex networkCountryPushMutex_;
  // The watch's notifications are torn down before the watch (~SdkHost), so
  // nothing records into it once it is ending.
  std::unique_ptr<NetworkCountryWatch> networkCountryWatch_;
  std::unique_ptr<DefaultRouteChanges> networkCountryChanges_;

  // ---- send feedback with logs ----------------------------------------------
  // FeedbackLogUpload's host steps: ask the service (the pipe call, mutex_
  // held only to read the session), and read the DeviceRemote's handle for
  // the old path (under mutex_), returning its call, which touches nothing of
  // this object.
  logupload::ServiceAnswer AskServiceToUploadLogs(const std::string& feedbackId);
  std::function<void()> PrepareDeviceRemoteLogUpload(const std::string& feedbackId);
  // The outcome of the upload the service took, once its status names it
  // finished (logupload::CompletionFor): logged, and the wait ends. From
  // AdoptServiceFacts, on whatever thread brought the status.
  void FollowServiceLogUpload(const proto::TunnelStatus& st);
  // The service's id of the upload this process waits on, 0 for none.
  std::atomic<int64_t> pendingLogUploadId_{0};
  // The request's thread. Stopped first in ~SdkHost: its steps take mutex_
  // and the pipe, and its old path's call is left past the exit budget.
  std::unique_ptr<FeedbackLogUpload> feedbackLogUpload_ = std::make_unique<FeedbackLogUpload>(
      [this](const std::string& feedbackId) { return AskServiceToUploadLogs(feedbackId); },
      [this](const std::string& feedbackId) { return PrepareDeviceRemoteLogUpload(feedbackId); });
  // The STANDING reason there is no session, in words a user can act on, or
  // empty when there is nothing to report. Distinct from bootstrapError_, which
  // is per-attempt scratch: this survives the attempt so that a view created
  // LATER can still be told.
  //
  // It has to. The bootstrap runs on a background thread from Initialize(),
  // which is well before the first tray click — and the main window, and
  // therefore the notice handler, does not exist until that click. Observed
  // live: bootstrap failed at 18:01:58 with the service unreachable,
  // PublishSessionFailure found no handler bound and dropped the message, and
  // the window created 25 seconds later published an EMPTY notice from
  // RefreshModeNotice() and showed the user nothing at all. That is exactly the
  // "the app can fail to reach the service and say nothing on screen" this
  // notice channel exists to prevent, reintroduced by the ordering.
  //
  // Guarded by mutex_. Cleared on a successful bootstrap and on teardown.
  std::string sessionFailure_;
  // Why the last BootstrapSession() returned false, in words a user can act on.
  // Set on every failure path and read by the session worker; guarded by
  // mutex_, which BootstrapSession's caller already holds.
  std::string bootstrapError_;
  // Per-attempt classification: a missing/restarting/incompatible service can
  // recover without user input and keeps the capped service watchdog alive.
  // Credential/identity refusals are not retried blindly.
  bool bootstrapServiceRetryable_ = false;
  // The last BootstrapSession() returned false because the click-only rule
  // (D8) declined a cold start on an attach-only request — not because
  // anything failed. The worker reads it to log the outcome at INFO and skip
  // the failure notice. Guarded by mutex_ like bootstrapError_.
  bool bootstrapDeclined_ = false;
  // this build's version (Common/Version.h): what the sdk's client info, the
  // service's devices, the product events and the log uploads report. It was
  // a hard-coded "0.0.1", which every one of them sent for every build.
  std::string appVersion_ = urnw::version::kString;
  // The Api's logout listener (BindApiLocked), replaced with the Api.
  std::optional<urnet::Sub> apiLogoutSub_;
  // The Api's account sign-in listener (BindApiLocked), replaced with the Api.
  std::optional<urnet::Sub> apiAccountSignInSub_;

  // Answer and clear whichever wallet-bridge flow is outstanding. Called when a
  // new one starts: the bridge has a single pair of callbacks, so the new flow
  // takes them over and the old one has to be TOLD rather than abandoned - an
  // abandoned callback is a busy flag nothing will ever clear. Returns the new
  // flow's number (walletFlows_), which a challenge continuation checks before
  // it opens the bridge.
  uint64_t CancelPendingWalletFlows(const char* reason);

  WalletConnect wallet_;
  std::function<void(AuthResult)> walletAuthDone_;
  std::uint64_t walletAuthEpoch_ = 0;

  // ---- the Bittensor proof in flight (one at a time, like every bridge flow)
  struct BittensorProofOutcome {
    bool ok = false;
    urnet::BittensorWalletProof proof;
    std::string error;  // localized, or a superseded reason
    // the refusal's code: the session's (BittensorWalletResult::ErrorCode or
    // errorCode()), never the SDK's text; "" when there is none
    std::string code;
  };
  // Start a proof for `flow` (walletFlows_): fetch the session's challenge,
  // then open the bridge. `done` runs once: with the proof, a refusal, or a
  // superseding flow's reason.
  void BeginBittensorProof(uint64_t flow, const std::string& walletId, const std::string& purpose,
                           const std::string& expectedAddress,
                           std::function<void(BittensorProofOutcome)> done);
  // A session for `walletId` under `purpose` (with the app's WalletConnect
  // project id where the wallet needs it), made the proof in flight, which
  // `done` answers; `serial` is the proof's. Null, with `done` answered, when
  // the SDK refuses the wallet or the purpose.
  std::shared_ptr<urnet::BittensorWalletSession> BeginBittensorSession(
      const std::string& walletId, const std::string& purpose,
      std::function<void(BittensorProofOutcome)> done, uint64_t& serial);
  // The wallet hop once the session holds its message: the bridge page, for
  // proof `serial`, which any other transport answers with a failure.
  void OpenBittensorWallet(uint64_t serial,
                           std::shared_ptr<urnet::BittensorWalletSession> const& session);
  // the urnetwork://bittensor-sign-message hand-back (WalletConnect)
  void HandleBittensorReturn(const std::string& url);
  // Answer proof `serial` if it is still the one in flight.
  void FinishBittensorProof(uint64_t serial, BittensorProofOutcome outcome);
  // guards the three members below; never held while a callback runs
  std::mutex bittensorLock_;
  uint64_t bittensorSerial_ = 0;
  std::shared_ptr<urnet::BittensorWalletSession> bittensorSession_;
  std::function<void(BittensorProofOutcome)> bittensorDone_;
  // The wallet a Bittensor sign-in used: its network-create step (a fresh
  // challenge bound to the same address) goes through the same wallet.
  std::string pendingBittensorWalletId_;
  // A bare signature request (SignWithSolanaWallet) rather than a sign-in. Non-
  // null is what tells the shared bridge callbacks which flow they are in, so
  // both are cleared whenever the other starts.
  std::function<void(bool, std::string, std::string, std::string)> walletSignDone_;
  std::string walletSignMessage_;
  // The number of the wallet-bridge flow that started last. A flow superseded
  // while its challenge was being fetched must not open the bridge afterwards:
  // on Windows that would open a stray tab, overwrite walletSignMessage_ and
  // reset the session the current flow depends on.
  bridge::FlowSerial walletFlows_;
  // Exact single-use server challenge being signed by an authentication flow.
  // Kept separate from walletSignMessage_, which also serves signed-in utility
  // signature requests.
  std::string walletAuthMessage_;
  // the instant network's jwt, held between CreateInstantAccount and
  // ConfirmInstantAccount so the seedphrase is read before the session exists
  std::optional<std::string> pendingInstantJwt_;
  std::uint64_t pendingInstantEpoch_ = 0;
  // an SSO identity token whose identity has no network yet, held for the
  // create-network step (the auth-jwt analogue of pendingWalletAuth_), with
  // the provider it came from ("google" | "apple" | "microsoft" | "x") for
  // auth_jwt_type
  std::optional<std::string> pendingAuthJwt_;
  std::uint64_t pendingAuthEpoch_ = 0;
  std::string pendingAuthJwtType_;
  // The Google / Apple / Microsoft / X sign-in attempt in flight: its
  // provider, the state the api's callback must echo and the nonce the
  // returned token must carry. Cleared by its answer or by a superseding flow
  // (CancelPendingWalletFlows).
  struct SsoAttempt {
    std::string provider;
    // Google and Apple: this app's own state and nonce (on_sso checks them)
    std::string state;
    std::string nonce;
    // who started it: a login (authLogin) or the add sheet (addAuth)
    add_sign_in::SsoPurpose purpose = add_sign_in::SsoPurpose::SignIn;
    // Microsoft and X: the sdk's attempt, which holds its own state and nonce
    // and checks the return itself (HandleBrowserSignInReturn); the one of
    // `provider` is set
    std::shared_ptr<urnet::MicrosoftSignInAttempt> microsoft;
    std::shared_ptr<urnet::XSignInAttempt> x;
  };
  std::optional<SsoAttempt> ssoAttempt_;
  // An add-owned sso attempt's answer (SsoTokenForAdd): the identity token or
  // an error. Like walletAuthDone_, CancelPendingWalletFlows answers and
  // clears it whenever another flow starts.
  std::function<void(std::string, std::string)> ssoAddDone_;
  // Open the provider's web flow for a fresh attempt (state + nonce).
  void OpenSsoAttempt(const std::string& provider, add_sign_in::SsoPurpose purpose);
  // The urnetwork://oauth/microsoft or urnetwork://oauth/x hand-back
  // (WalletConnect), `provider` "microsoft" or "x": the attempt in flight for
  // that provider reads it (urnet::MicrosoftSignInAttempt::finish,
  // urnet::XSignInAttempt::finish), so a Microsoft return never answers an X
  // attempt or the reverse. A return of another attempt is ignored and the
  // attempt keeps waiting; any other answer ends it: the token goes where
  // on_sso sends a Google or Apple one, and a refusal is answered in the
  // app's words (a cancel quietly).
  void HandleBrowserSignInReturn(const std::string& provider, const std::string& url);
  // The words a refused single sign-on shows (owner 2026-12-06, Question 90: a
  // refusal says what to do): the server's, urnet::signInRefusalText of its
  // message, else the provider's own line (sso::RefusalLineKey) for a message
  // with none a person can read (a bare code, a status). The session cap's
  // token is not one: callers keep it.
  static std::string SignInRefusalWords(const std::string& provider, const std::string& message);
  // Identity of a wallet that has no network yet. The discovery signature has
  // already been consumed; create-network always requests a fresh bound
  // challenge before this value can be submitted.
  std::optional<urnet::WalletAuthArgs> pendingWalletAuth_;
  std::uint64_t pendingWalletEpoch_ = 0;

  AuthStateHandler onAuth_;
  AuthInvalidHandler onAuthInvalid_;
  AccountSignInRequiredHandler onAccountSignInRequired_;
  JwtRefreshedHandler onJwtRefreshed_;
  // The tunnel's state as the handler was told it last (ReportedValue.h): told
  // on the control-pipe reader and on the SDK's threads.
  ToldState<proto::TunnelStatus> toldTunnel_;
  StatsHandler onStats_;
  ThroughputHandler onThroughput_;
  ContractRowsHandler onContractRows_;
  BlockActionsHandler onBlockActions_;
  BlockStatsHandler onBlockStats_;
  SplitRulesHandler onSplitRules_;
  // See SetModeNoticeHandler: this one is written from the UI thread and read
  // from the bootstrap thread, so it has its own lock. Read it through
  // ModeNoticeHandlerCopy(), never directly.
  mutable std::mutex noticeMutex_;
  ModeNoticeHandler onModeNotice_;
  // The Developer page's copy of the same notices (SetModeNoticeObserver).
  ModeNoticeHandler onModeNoticeObserver_;
  // sessionFailure_ is declared above with the field it belongs to. P2 and P5
  // arrived at the same design independently -- a bootstrap failure is standing
  // state, not an event, because it happens before any window exists to receive
  // it -- and the merge briefly carried both declarations.
  // ---- Advanced Mode (D5) ----
  // THE STANDING VALUE. Loaded from app_prefs.json in Initialize(), which runs
  // long before the main window exists, and read by every surface that has two
  // readings. Atomic rather than mutex_-guarded on purpose: it is read on the UI
  // thread from inside layout passes, and a getter that could block behind a
  // BootstrapSession holding mutex_ across several synchronous rpcs would freeze
  // the window. It is one bool and it is never read together with anything else.
  std::atomic<bool> advancedMode_{false};
  // The handler's own lock, on the same reasoning as noticeMutex_: never held
  // across the invocation, and never taken together with mutex_ in either order.
  // Read the handler through AdvancedModeHandlerCopy(), never directly.
  mutable std::mutex advancedMutex_;
  AdvancedModeHandler onAdvancedMode_;
  AdvancedModeHandler AdvancedModeHandlerCopy() const;

  // ---- the service's runs (CurrentServiceKeepsStopping) ----
  // This app reached a service (ServiceClient's connect handler), or the one it
  // reached went away (OnServiceDisconnected). Report to the backoff, then
  // publish. Neither takes mutex_.
  void NoteServiceRunReached();
  void NoteServiceRunGone();
  // The sdk's decision over the service's runs, made once in Initialize before
  // the first dial and never replaced; null before then, which reads as not
  // failing. The sdk object is safe for concurrent use. Read it through
  // ServiceRunBackoff(), which copies the pointer under serviceRunMutex_.
  std::shared_ptr<urnet::TunnelStartBackoff> serviceRunBackoff_;
  std::shared_ptr<urnet::TunnelStartBackoff> ServiceRunBackoff() const;
  // Whether a reached run has not yet been seen to go away. Connect() answers
  // true again for a channel that is already up, and the app's own Close of
  // the pipe is not a stop, so a later dial of a still running service is the
  // same run, never a second start. The pipe says nothing about which process
  // answered, so a service that died while this app held no channel to it is
  // not counted, which only errs toward not showing the line.
  bool serviceRunOpen_ = false;
  // Orders the reports: a service that dies as the dial returns has its stop
  // seen on the pipe reader while the dial's thread reports the start, and the
  // backoff must hear them as start then stop. Held only around the flag and
  // the backoff's calls, which take the sdk's own lock and nothing else; taken
  // under mutex_ by a dial, never the other way.
  mutable std::mutex serviceRunMutex_;
  // The handler's own lock: held only to assign or copy the handler, never
  // across the invocation, and never together with serviceRunMutex_.
  mutable std::mutex keepsStoppingMutex_;
  ServiceKeepsStoppingHandler onServiceKeepsStopping_;

  DnsSettingsHandler onDnsSettings_;
  DnsStatusHandler onDnsStatus_;
  ProvideShareStatusHandler onProvideShareStatus_;
  // The sharing limits' status, and whether this session's limits are known
  // (provideshare::LimitsFeed). A leaf lock: the status comes on an sdk thread,
  // and the handler, called under it, only posts to the UI queue.
  mutable std::mutex provideShareMutex_;
  provideshare::LimitsFeed<urnet::ProvideShareStatus> provideShareFeed_;
  // A session's feed begins (BootstrapSession, mutex_ held); 0 is none
  // (TeardownSessionLocked).
  void BeginProvideShare(std::uint64_t generation);
  void NoteProvideShareStatus(std::uint64_t generation,
                              std::optional<urnet::ProvideShareStatus> status);
  void NoteProvideShareRemote(std::uint64_t generation, bool remoteConnected);
  BlockerEnabledHandler onBlockerEnabled_;
  TransportDistributionHandler onTransportDistribution_;
  ExtenderStatusHandler onExtenderStatus_;
  AlwaysUseExtendersHandler onAlwaysUseExtenders_;
  ExtenderProvideStatusHandler onExtenderProvideStatus_;
  ProviderThroughputHandler onProviderThroughput_;
  ProviderOnlyStatusHandler onProviderOnlyStatus_;
  TransportSettingsHandler onTransportSettings_;
  LocationsHandler onLocations_;
  PeersHandler onPeers_;
  // R4: the Network destination's copy of the two feeds above (SetLocationsObserver)
  LocationsHandler onLocationsObserver_;
  PeersHandler onPeersObserver_;
  RemoteChangedHandler onRemoteChanged_;
  ProviderLocationsHandler onProviderLocations_;
  ProviderIdentitiesHandler onProviderIdentities_;
  ProviderSelectionHandler onProviderSelection_;
  // Written by SetAuthState, from any thread.
  std::atomic<AuthState> authState_{AuthState::LoggedOut};
  // "Is there a stored device session?" — cached so IsLoggedIn() does not have
  // to take mutex_, which on a resume meant waiting out the whole tunnel
  // bootstrap before the main window could be created. Written wherever the
  // stored client jwt changes; see IsLoggedIn().
  std::atomic<bool> loggedIn_{false};
};

}  // namespace urnw
