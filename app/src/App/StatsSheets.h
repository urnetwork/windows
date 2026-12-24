// Detail sheets opened from the connect drawer stats cards, as ContentDialogs
// (macOS parity: client contracts, split rules + rule editor, custom DNS
// editor, transport settings editor). Plain C++ helpers (no runtime classes);
// all methods run on the UI thread. The window forwards live store pushes into
// the open sheet.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>

#include "ConnectionRegionSheet.h"  // ConnectionRegionBlock: the DNS editor's region picker
#include "InstalledApps.h"
#include "Localization.h"  // DnsKeyText: the store's text of an sdk key
#include "SdkHost.h"
#include "UrColors.h"

namespace urnw {

// ---- Client / provider contracts -------------------------------------------
// Which traffic feed the sheet renders (macOS ContractDetailsMode parity).
enum class ContractDetailsMode { Client, Provider };

// Live per-contract details: one row per peer client, each row two independent
// newest-first stacks -- send (green) and receive (pink). Every circle is ONE
// contract: the outer ring is its total (area-proportional to the largest
// contract in that stack), the inner disc is the used fraction, and a contract
// moving bytes brightens its ring. Contracts slide off / drop in as they close
// and open. Grouping, the FINAL row ordering (the at-top activity sort and the
// scrolled-away freeze), the activity signal, the closing lifecycle, and the
// pending "N new" count all live in the shared SDK view controller (macOS
// ContractDetailsView / ContractDetailsStore parity); the sheet holds no
// ordering state -- it renders the rows in the order given, reports its scroll
// position via SdkHost::SetContractsAtTop, and reads SdkHost::ContractsPendingCount
// for the chip.
class ClientContractsSheet : public std::enable_shared_from_this<ClientContractsSheet> {
 public:
  static std::shared_ptr<ClientContractsSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, SdkHost& sdk,
      ContractDetailsMode mode = ContractDetailsMode::Client);

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }
  // The SDK's already-ordered rows. Renders them in order as-is and refreshes
  // the "N new" chip; the SDK owns the ordering and the scrolled-away freeze.
  void Update(const std::vector<ContractPeerRow>& rows);
  // ~10 fps while the dialog is open: eases ring/disc sizes and advances the
  // contract slide-off / drop-in animations.
  void Tick();

 private:
  explicit ClientContractsSheet(SdkHost& sdk, ContractDetailsMode mode)
      : sdk_(sdk), mode_(mode) {}

  // One contract in a stack: a fixed-height slot with the contract circle and
  // the used/total counts beside it. Keyed by contract id for its whole life.
  struct BlockUi {
    std::string contractId;
    // horizontal [stats,circle] (send) / [circle,stats] (receive), fixed height
    winrt::Microsoft::UI::Xaml::Controls::StackPanel root{nullptr};
    winrt::Microsoft::UI::Xaml::Media::TranslateTransform shift{nullptr};  // slide in/out
    winrt::Microsoft::UI::Xaml::Shapes::Ellipse ring{nullptr};   // outer total ring
    // stream contracts only: a 2nd concentric ring just outside the main ring
    // (null for direct contracts); AnimateStack keeps it in step with the ring
    winrt::Microsoft::UI::Xaml::Shapes::Ellipse streamRing{nullptr};
    winrt::Microsoft::UI::Xaml::Shapes::Ellipse inner{nullptr};  // used-fraction disc
    winrt::Microsoft::UI::Xaml::Controls::TextBlock used{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock total{nullptr};
    int64_t usedByteCount = 0;
    int64_t totalByteCount = 0;
    int64_t bitRate = 0;
    // eased outer diameter (rescales when the stack max changes) and inner disc
    double diaFrom = 0, diaTo = 0, diaStart = 0;
    double innerFrom = 0, innerTo = 0, innerStart = 0;
    bool entering = false;  // dropping in at the top (fade + slide down)
    bool leaving = false;   // sliding off to the edge + fading, then removed
    double animStart = 0;
  };

  // One direction's stack: the header (title, arrow, summed bit rate), the pile
  // of contract circles (newest on top), and the "max N" scale anchor below.
  struct StackUi {
    winrt::Microsoft::UI::Xaml::Controls::StackPanel root{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBlock rate{nullptr};   // header bit rate
    winrt::Microsoft::UI::Xaml::Controls::StackPanel pile{nullptr};  // the circles
    winrt::Microsoft::UI::Xaml::Controls::TextBlock maxLabel{nullptr};
    colors::ThemeColor color{};  // a token, so its brushes follow the theme
    bool mirrored = false;        // send: stats outside, circle toward the row center
    bool removalLeading = false;  // slide-off direction (send=left, receive=right)
    std::vector<BlockUi> blocks;  // on-screen, newest first; leavers hold their slot
  };

  struct RowUi {
    winrt::Microsoft::UI::Xaml::Controls::StackPanel root{nullptr};
    StackUi send;
    StackUi receive;
  };

  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  RowUi BuildRow(const std::string& clientId);
  StackUi BuildStack(bool mirrored, winrt::hstring const& title,
                     colors::ThemeColor color);
  BlockUi BuildBlock(StackUi const& stack, const ContractEntry& entry);
  // reconcile a stack's circles with the truth: update values live, admit
  // arrivals at the top, mark departures leaving
  void SyncStack(StackUi& stack, const std::vector<ContractEntry>& entries,
                 int64_t byteCount, double now);
  // advance eases + slide/fade animations; drop finished leavers (the survivors
  // settle via the pile's RepositionThemeTransition)
  static void AnimateStack(StackUi& stack, double now);
  void CopyClientId(const std::string& clientId);

  // ---- scroll reporting + "N new" chip -------------------------------------
  // the SDK VC owns the ordering, the freeze, and the pending count; the sheet
  // only reports at-top and renders/refreshes from what the VC hands back
  void OnScrollViewChanged();  // report at-top to the SDK VC
  void RenderList();           // reconcile list_ children to the SDK row order
  void UpdateChip();           // drive from SdkHost::ContractsPendingCount
  void ScrollToTop();          // chip tap: report at-top + scroll to the top

  SdkHost& sdk_;
  ContractDetailsMode mode_;
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ScrollViewer scroll_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel list_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel empty_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button chip_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock chipText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock copiedNote_{nullptr};

  std::unordered_map<std::string, RowUi> rowUis_;
  std::vector<std::string> renderedIds_;    // current list_ child order
  std::vector<ContractPeerRow> rows_;       // latest rows, already ordered by the SDK
  bool atTop_ = true;                       // last scroll state reported to the SDK VC
};

// ---- Split rules -----------------------------------------------------------
// Live routing decisions with the split rules pinned on top; tapping a row
// opens the in-dialog rule editor (checklist of host values routed locally).
// The feed can run long, so a search row filters the activity rows by host/ip
// substring as you type (rules stay unfiltered: they are few and pinned).
class SplitRulesSheet : public std::enable_shared_from_this<SplitRulesSheet> {
 public:
  static std::shared_ptr<SplitRulesSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, SdkHost& sdk);

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }
  void Update(std::vector<SplitRule> rules, std::vector<BlockActionItem> actions,
              int64_t allowed, int64_t blocked);
  void RefreshTimes();  // 1s cadence: relative "Ns ago" labels

 private:
  explicit SplitRulesSheet(SdkHost& sdk) : sdk_(sdk) {}

  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  void RenderRules();
  void RenderActivity();
  void OpenEditorForRule(const SplitRule& rule);
  // routeLocally is the "Route locally" offer: every host value pre-checked;
  // the row tap checks what the sdk's choices check. Either creates a bypass
  // rule (the hosts routed locally and allowed, the offer's shape).
  void OpenEditorForAction(const BlockActionItem& action, bool routeLocally = false);
  void OpenEditor(std::string ruleId, std::vector<std::string> candidates,
                  std::set<std::string> selected);
  void ShowList();
  void ApplyEditor();

  SdkHost& sdk_;
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  // list page
  winrt::Microsoft::UI::Xaml::Controls::ScrollViewer listPage_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel rulesList_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel activityList_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock countsText_{nullptr};
  // search row over the activity feed; TextChanged re-renders the rows through
  // the substring filter (RenderActivity reads the box, so SDK pushes keep the
  // filter applied too)
  winrt::Microsoft::UI::Xaml::Controls::TextBox activitySearchBox_{nullptr};
  // editor page
  winrt::Microsoft::UI::Xaml::Controls::StackPanel editorPage_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel checklist_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button applyButton_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Button removeButton_{nullptr};

  std::vector<SplitRule> rules_;
  std::vector<BlockActionItem> actions_;
  int64_t allowed_ = 0;
  int64_t blocked_ = 0;
  // activity rows are rebuilt only when the data changes; the time labels
  // refresh in place between pushes
  std::vector<std::pair<int64_t, winrt::Microsoft::UI::Xaml::Controls::TextBlock>>
      actionTimeLabels_;
  // editor state
  bool editing_ = false;
  // the mode the editor writes: the edited rule's own, bypass for a new one
  std::string editMode_;
  std::string editRuleId_;
  std::vector<std::string> candidates_;
  std::set<std::string> selected_;
};

// ---- Per-app split tunnel (the sdk's AppSplitViewController) ---------------
// Installed apps with the ruled apps pinned on top in a "Configured" group,
// each row showing its mode's chip (the same Local chip the split rules sheet
// uses -- app splits and split rules share the same local language; palette
// rule: urGreen = included/pinned/protected, amber = bypassed/local; muted
// while the mode is not applied). A search row filters the list by name/path
// substring as you type. Each row's combo offers Default and the platform's
// modes in the sdk's order (bypass, include, pin), as the sdk's row offers
// them, and writes through SdkHost::SetAppMode: the sdk's controller while a
// session runs, the stored rules in the sdk's shape with none.
//
// The rules take effect only where the driver loads (SdkHost::CurrentAppSplit,
// Common/AppSplit.h). While it does not, the summary says per-app split
// tunneling is not available on this PC and why (AppSplitPresentation.h); the
// sdk's rows add no rule, and keep a rule already set to clear.
class AppRulesSheet : public std::enable_shared_from_this<AppRulesSheet> {
 public:
  static std::shared_ptr<AppRulesSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, SdkHost& sdk);
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }
  // The availability changed while the sheet shows (SettingsPage::ApplyAppSplit,
  // on the UI thread): the summary, the chips and the combos follow it in place.
  void ApplyAvailability();

 private:
  explicit AppRulesSheet(SdkHost& sdk) : sdk_(sdk) {}
  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  void RenderList();
  void RefreshRuleState();
  struct RowControlsUi;
  // one row (labels + state chip slot + rule combo); built once per app path
  // and cached, so search re-renders keep the row's combo state
  winrt::Microsoft::UI::Xaml::Controls::Grid BuildRow(const InstalledApp& app);
  // the combo index of `mode` in a row (0 is Default)
  static int ChoiceFor(const RowControlsUi& row, const std::string& mode);
  // the app's mode in the sdk's reading ("" for none); the last of several
  // in different cases, as RefreshRuleState reads them
  std::string ModeOf(const std::string& path) const;
  // whether the sdk's reading offers `mode` for the app now
  bool Offers(const std::string& path, const std::string& mode) const;

  SdkHost& sdk_;
  // set while a combo is put back to its stored rule, so the selection change
  // that raises writes nothing
  bool revertingChoice_ = false;
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel appsList_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBox searchBox_{nullptr};
  // summary card: the active app-split behavior (include / exclude / none), or
  // that it is not available on this PC with the reason's note in place of the
  // include-precedence note
  winrt::Microsoft::UI::Xaml::Controls::Border statusDot_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock statusText_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock unavailableNote_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock precedenceNote_{nullptr};
  // One built row's controls, keyed by its RowKey: its state chip slot, and its
  // rule combo with an item per mode (the sdk's order) the row's modes gate.
  // RefreshRuleState re-fills the chips + summary and gates the combos in place
  // after a combo change or an availability change (pinned order only re-sorts
  // on the next open)
  struct RowControlsUi {
    std::string key;
    winrt::Microsoft::UI::Xaml::Controls::Border chipSlot{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::ComboBox combo{nullptr};
    std::vector<std::string> modes;
    std::vector<winrt::Microsoft::UI::Xaml::Controls::ComboBoxItem> modeItems;
  };
  // the sdk's reading of the rules, as the last render read it
  AppSplitSheetState state_;
  std::vector<RowControlsUi> rowControls_;
  std::vector<InstalledApp> installed_;
  // built rows keyed by lowercased exe path; RenderList reconciles which of
  // them are on screen (the ClientContractsSheet move-in-place idiom) so the
  // search filter animates inserts/removals instead of rebuilding every row
  std::unordered_map<std::string, winrt::Microsoft::UI::Xaml::Controls::Grid> rowUis_;
  // group headers + the two empty-state lines, appended/removed as the filter
  // fills/empties their group -- a header over nothing reads as a bug, and a
  // search that matches nothing must still say so (never a blank dialog)
  winrt::Microsoft::UI::Xaml::Controls::TextBlock configuredHeader_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock appsHeader_{nullptr};
  winrt::Microsoft::UI::Xaml::FrameworkElement searchEmptyLine_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock noAppsLine_{nullptr};
};

// ---- DNS editor ------------------------------------------------------------
// The store's text for a DNS key this build knows (DnsPresetPresentation.h),
// formatted with the arguments its kind takes; empty for "", a key the sdk
// named that this build does not know, and for a text that does not format.
// The editor below and the connect drawer's DNS card show the sdk's keys
// through it.
template <typename... Args>
winrt::hstring DnsKeyText(const char* known, const Args&... args) {
  if (known == nullptr || *known == '\0') return {};
  try {
    return winrt::hstring{Format(known, args...)};
  } catch (...) {
    return {};
  }
}

// The label of a DoH server a user names whose resolver is not post-quantum
// (the sdk's getDnsResolverPostQuantumKey, a table lookup with no I/O), or
// empty when it settles on a hybrid key exchange or is not known: the DNS
// editor's DoH rows and the bootstrap DoH servers show it.
winrt::hstring DnsResolverPostQuantumText(std::string const& dohUrl);

// A preset's name (DnsPreset.NameKey with NameProvider; the summary's and the
// status's): the store's text of its key with the adblock provider's short
// name, as it is, "AdGuard Family" (owner, 2026-11-09). The lines that name the
// selected preset take it as their argument; the lines that name the adblock
// provider take its ProviderName. A key this build does not know shows the
// adblock provider's name alone.
std::wstring DnsPresetName(std::string const& nameKey, std::string const& nameProvider);

// The traffic DNS editor, titled Custom DNS (connect ADBLOCK3RD.md F1, F2).
// Under the connection region and the Traffic DNS heading: the notice of a
// provider an update removed (A7), then the sdk's picks in its order
// (urnet::getDnsPicks for the exit's country) -- URnetwork (default), the
// preset groups, Custom, and the country's Regional pick -- each with its line,
// a preset with its jurisdiction and privacy policy. Under the selected pick: a
// preset's disclosure with its Privacy policy and Help links (H2), a Use my
// account pick's id field (D3), and while the pick is the one in force the
// resolver's status with its actions, the verification and the blocked
// lookups count (C6, C8, I3); under Custom, today's resolver switches,
// suggested servers and server lists. Then Fast DNS on connect, with the
// preset note (C7), and the footnote. Last, the device's recent lookups, live
// while the sheet shows, as the split rules sheet lists the routing activity.
// While their title is scrolled out above, the sdk's view controller holds them
// still and counts the newer ones, which the contracts sheet's "N new" chip
// shows; its tap scrolls back to their title.
//
// The draft is an sdk DnsResolverSettings, changed only through the sdk's
// helpers -- urnet::dnsResolverSettingsWithPreset for a pick,
// dnsResolverSettingsAsCustom for Custom, dnsResolverSettingsWithFallback for
// Fast DNS on connect -- and under Custom by its own switches and lists, never
// one built from scratch, so an Update keeps every field: the selection, the
// personal id and the mask (ADBLOCK3RD 3.8, E3). Update applies it over the
// reading the editor opened on (EditorApply.h); "Use URnetwork DNS" and the
// removed provider's Got it save default at once and close. Which picks, their
// copy, the status and what shows when are the sdk's; the sheet renders them.
// The window has no hosted device, which takes no resolver settings (E6), so
// the picker always shows.
class DnsEditorSheet : public std::enable_shared_from_this<DnsEditorSheet> {
 public:
  // `current` is the reading in force (none: unknown, nothing to edit) and
  // `status` the resolver's last status push.
  static std::shared_ptr<DnsEditorSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, SdkHost& sdk,
      std::optional<urnet::DnsResolverSettings> const& current,
      std::optional<urnet::DnsResolverStatus> const& status, std::string countryCode,
      std::string countryName);

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }
  // A status push while the sheet is open.
  void SetStatus(std::optional<urnet::DnsResolverStatus> status);
  // A blocked count read (SdkHost::RequestDnsBlockedCount) while it is open.
  void SetBlockedCount(int64_t count);
  // A live lookups push while it is open, newest first, with the count of the
  // newer ones held back (SdkHost::SetDnsLookupsShown, SetDnsLookupsAtTop).
  void SetLookups(std::vector<DnsLookupItem> const& lookups, int64_t pendingCount);
  // Whether the blocked count shows, so the page reads it on its clock while
  // the sheet is open (I3).
  bool ShowsBlockedCount() const { return static_cast<bool>(blockedCountText_); }
  // "Change location" was chosen: the dialog closed for the page to open the
  // location chooser.
  bool ChangeLocationChosen() const { return changeLocationChosen_; }

 private:
  using ListMember = std::optional<urnet::StringList> urnet::DnsResolverSettings::*;
  using FlagMember = bool urnet::DnsResolverSettings::*;

  // one pick: its radio, and the panel under it that the selected pick fills
  struct PickUi {
    urnet::DnsPick pick;
    winrt::Microsoft::UI::Xaml::Controls::RadioButton radio{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::StackPanel details{nullptr};
  };
  // one editable value sublist of Custom (IPv4 or IPv6 of a section)
  struct ListUi {
    ListMember member = nullptr;
    bool doh = false;  // validation: https URL vs IP address
    winrt::Microsoft::UI::Xaml::Controls::StackPanel rows{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::TextBox input{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::Button add{nullptr};
  };
  struct SuggestionUi {
    urnet::RegionalDnsServer server;
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch toggle{nullptr};
  };

  static constexpr size_t kNoPick = static_cast<size_t>(-1);

  explicit DnsEditorSheet(SdkHost& sdk) : sdk_(sdk) {}

  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  void BuildDroppedNotice(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& parent);
  void BuildPicker(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& parent);
  void BuildPick(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& parent,
                 urnet::DnsPick const& pick);
  void BuildFastDnsSection(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& parent);
  void BuildCustomSection(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& parent);
  void BuildResolverSection(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& parent);
  void BuildSuggestionSection(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& parent);
  // titles/labels/placeholders are localized strings (Localization.h), not literals
  void BuildListSection(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& parent,
                        winrt::hstring const& title, winrt::hstring const& placeholder,
                        bool doh, ListMember ipv4, ListMember ipv6);
  size_t AddSublist(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& parent,
                    winrt::hstring const& label, winrt::hstring const& placeholder, bool doh,
                    ListMember member);
  void BuildPersonalIdField(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& parent,
                            urnet::DnsPreset const& preset);
  // The recent lookups: the title, the privacy note, and the rows, or the line
  // shown while there are none.
  void BuildLookupsSection(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& parent);
  // A lookup's three lines, built once: a lookup never changes.
  winrt::Microsoft::UI::Xaml::Controls::StackPanel BuildLookupRow(
      DnsLookupItem const& lookup) const;
  // Who answered a lookup, named as the picker names it; empty for a key this
  // build does not know.
  std::wstring LookupSourceLabel(DnsLookupItem const& lookup) const;
  // ---- the lookups' top + "N new" chip (the contracts sheet's) ----
  // where their title starts in the scrolled content; none when that cannot be
  // told
  std::optional<double> LookupsTop() const;
  void OnScrollViewChanged(bool settled);
  void UpdateLookupsAtTop();  // report a change of at-top to the SDK VC
  void UpdateLookupsChip();   // drive from the last push's pending count
  void ScrollToLookups();     // chip tap: report at-top + scroll to the title
  // A pick was chosen: the draft takes it through the sdk, a Use my account
  // pick once its id validates (OnPersonalIdChanged).
  void SelectPick(size_t index);
  // Checks the radio of a pick, which selects it.
  void CheckPick(size_t index);
  void OnPersonalIdChanged();
  // The selected pick's panel filled, every other one emptied.
  void RenderDetails();
  // The status, verification and blocked count of the selection in force, in
  // the selected pick's panel while the draft selects it.
  void RenderStatus();
  void RenderFastDnsNote();
  void RenderListRows(ListUi& list);
  void UpdateAddEnabled(ListUi& list);
  void AddValue(ListUi& list);
  // A helper's settings as the draft; none (a failed sdk call) keeps it.
  void SetDraft(std::optional<urnet::DnsResolverSettings> draft);
  void SyncFromDraft();   // draft -> the Custom and Fast DNS controls (guarded)
  void OnDraftChanged();  // dirty state, the Fast DNS note
  // Saves URnetwork's default DNS over the reading in force, at once, and
  // closes: "Use URnetwork DNS" and the removed provider's Got it.
  void SaveDefaultAndClose();
  // The draft selects what is in force, so the resolver's status is its.
  bool DraftIsApplied() const;
  // The draft's list of `member`, present to edit.
  urnet::StringList& DraftList(ListMember member);
  // A country's name for a pick: the exit's name, else its code, else "this
  // region".
  std::wstring CountryDisplayName(std::string const& countryCode) const;

  SdkHost& sdk_;
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ScrollViewer scroll_{nullptr};
  // the connection region, above the Traffic DNS controls (saves on its own)
  std::shared_ptr<ConnectionRegionBlock> regionBlock_;
  std::vector<PickUi> picks_;
  size_t selected_ = kNoPick;
  // under Custom, built once and shown while Custom is the selected pick
  winrt::Microsoft::UI::Xaml::Controls::StackPanel customPanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch remoteDohToggle_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch localDohToggle_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch remoteDnsToggle_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch localDnsToggle_{nullptr};
  std::vector<SuggestionUi> suggestions_;
  std::vector<std::unique_ptr<ListUi>> lists_;
  winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch fallbackToggle_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock fastDnsNote_{nullptr};
  // the selected pick's panel parts that change after it is filled
  winrt::Microsoft::UI::Xaml::Controls::TextBox personalIdBox_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock personalIdError_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel statusPanel_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock blockedCountText_{nullptr};
  // the preset's name the blocked count names
  std::wstring blockedCountPresetName_;
  // the recent lookups' title, and their rows, newest first, each kept by its
  // lookup's id for as long as the lookup is listed; the line shown while there
  // are none
  winrt::Microsoft::UI::Xaml::Controls::TextBlock lookupsTitle_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel lookupsList_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock lookupsEmpty_{nullptr};
  std::unordered_map<std::string, winrt::Microsoft::UI::Xaml::Controls::StackPanel>
      lookupRows_;
  // the "N new" chip over the sheet, and what it shows by
  winrt::Microsoft::UI::Xaml::Controls::Button lookupsChip_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock lookupsChipText_{nullptr};
  int64_t lookupsPendingCount_ = 0;  // the last push's
  bool lookupsAtTop_ = true;         // last reported to the SDK VC
  bool scrollingToLookups_ = false;  // the chip's scroll is on its way

  // an sdk-edited copy of the reading, what Update applies
  std::optional<urnet::DnsResolverSettings> draft_;
  std::optional<urnet::DnsResolverSettings> original_;
  // the reading the editor opened on: none takes no Update, and an Update
  // writes only while it is still the device's (EditorApply.h)
  std::optional<urnet::DnsResolverSettings> opened_;
  std::optional<urnet::DnsResolverStatus> status_;
  // the newest blocked count: a status push's (SetStatus), then each read's
  // (SetBlockedCount); none until either, when the opening status's shows
  std::optional<int64_t> blockedCount_;
  // the selected pick is not in the draft: a Use my account pick with no valid
  // id yet, or a pick the sdk could not apply; Update stays off meanwhile
  bool pickPending_ = false;
  bool changeLocationChosen_ = false;
  std::string countryCode_;  // lowercased
  std::string countryName_;
  bool updating_ = false;
};

// ---- Transport settings editor (TRANSPORTSTATS) -----------------------------
// Editor for the device transport policy -- one carrier, or Auto with a
// per-carrier enable -- opened from the transport distribution bar under the
// Remote chart (client policy) or a provider surface (provider policy). Same
// shape as DnsEditorSheet: a draft, Update applies the draft together via
// SdkHost::ApplyTransportSettings and the dialog closes; live pushes do not
// reset the open editor.
//
// The draft is an SDK TransportSettings value edited ONLY through the SDK's
// by-value helpers (urnet::transportSettingsWithMode /
// transportSettingsWithAutoModeEnabled; dirty via transportSettingsEqual; the
// mode list from urnet::selectableTransportModes; the defaults from
// urnet::defaultTransportSettings / defaultProviderTransportSettings), so the
// editing rules -- a newly enabled carrier takes its default priority, the
// preference order is fixed, the last enabled carrier cannot be disabled, an
// empty Auto policy normalizes to the full default -- live in one place for
// every platform. This sheet holds no policy rule of its own.
class TransportSettingsSheet : public std::enable_shared_from_this<TransportSettingsSheet> {
 public:
  // `current` is the policy in force (SdkHost::CurrentTransportSettings); nullopt
  // (no device, never edited) opens on the SDK default policy for the kind.
  static std::shared_ptr<TransportSettingsSheet> Create(
      winrt::Microsoft::UI::Xaml::XamlRoot const& root, SdkHost& sdk,
      TransportSettingsKind kind, std::optional<urnet::TransportSettings> const& current);

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog Dialog() const { return dialog_; }

 private:
  // one selectable row of the mode list; mode "" is Auto
  struct ModeRowUi {
    std::string mode;
    winrt::Microsoft::UI::Xaml::Controls::Button button{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::FontIcon check{nullptr};
  };
  // one enable switch of the "Enabled under Auto" section
  struct AutoRowUi {
    std::string mode;
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch toggle{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::FontIcon constrained{nullptr};
  };

  TransportSettingsSheet(SdkHost& sdk, TransportSettingsKind kind) : sdk_(sdk), kind_(kind) {}

  void Build(winrt::Microsoft::UI::Xaml::XamlRoot const& root);
  void BuildModeRow(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& parent,
                    std::string const& mode);
  void BuildAutoRow(winrt::Microsoft::UI::Xaml::Controls::StackPanel const& parent,
                    std::string const& mode);
  // replace the draft (already an SDK-edited copy) and re-sync every control
  void SetDraft(std::optional<urnet::TransportSettings> draft);
  void SyncFromDraft();  // draft -> checks / switches / restore / Update (guarded)
  // the draft's selected single mode ("" = Auto), through the SDK vocabulary
  std::string SelectedMode() const;
  bool IsDirty() const;
  bool IsDefault() const;

  SdkHost& sdk_;
  TransportSettingsKind kind_;
  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  std::vector<ModeRowUi> modeRows_;
  std::vector<AutoRowUi> autoRows_;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel autoSection_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock degradedNotice_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel restoreSection_{nullptr};

  std::optional<urnet::TransportSettings> draft_;
  std::optional<urnet::TransportSettings> original_;
  // the reading the editor opened on (none: the default in force, as far as
  // the page knows); an Update writes only while it still is (EditorApply.h)
  std::optional<urnet::TransportSettings> opened_;
  std::optional<urnet::TransportSettings> defaults_;
  std::optional<urnet::TransportStatus> status_;
  std::vector<std::string> selectableModes_;  // the SDK's list, in its order
  bool updating_ = false;
};

}  // namespace urnw
