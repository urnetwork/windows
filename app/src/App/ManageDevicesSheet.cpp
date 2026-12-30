// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "ManageDevicesSheet.h"

#include <chrono>
#include <string>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>

#include "DialogDismiss.h"
#include "Localization.h"
#include "Log.h"
#include "ProFeaturesNoticeText.h"
#include "SettingsSheets.h"  // rows::Lookup
#include "Sidecar/Shell/Words.h"  // CountText
#include "SheetFit.h"  // sheetfit: sheets clamp to the window at open time
#include "StatsFormat.h"  // RelativeTime, the sessions screen's "Last used" words; FormatLocalDateTime
#include "Strings.h"
#include "Theme.h"
#include "UrColors.h"
#include "UrComponents.h"  // kit::SanitizeExternalDisplayText

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Media;

namespace urnw {
namespace {

// A UI string from the shared localization store, by key id (Localization.h).
hstring Loc(std::string_view key) { return hstring{Localized(key)}; }

TextBlock MakeLine(hstring const& text, double fontSize, Brush const& brush) {
  TextBlock line;
  line.Text(text);
  line.FontSize(fontSize);
  if (brush) line.Foreground(brush);
  line.TextWrapping(TextWrapping::Wrap);
  return line;
}

int64_t NowUnixMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

// The store's words, for ManageDevicesPresentation.h, against the time now.
managedevices::Text StoreText() {
  managedevices::Text text;
  text.loc = [](const char* key) { return Narrow(Localized(key)); };
  text.format = [](const char* key, const std::string& arg) {
    return Narrow(Format(key, Widen(arg)));
  };
  const int64_t now = NowUnixMillis();
  text.relative = [now](int64_t unixMillis) { return RelativeTime(unixMillis, now); };
  return text;
}

// The sdk's snapshot in the plain values the presentation reads. A device's
// name and spec are external text (a user named the device), filtered as the
// window filters the network's name.
managedevices::Snapshot PlainOf(urnet::ManageDevicesSnapshot const& snapshot) {
  managedevices::Snapshot plain;
  if (snapshot.Devices) {
    for (const urnet::ManagedDevice& device : *snapshot.Devices) {
      managedevices::Device row;
      row.clientId = device.ClientId.value_or("");
      row.kind = device.Kind;
      row.name = kit::SanitizeExternalDisplayText(device.Name);
      row.spec = kit::SanitizeExternalDisplayText(device.Spec);
      row.thisDevice = device.ThisDevice;
      row.connected = device.Connected;
      row.lastSeenMillis = device.LastSeenTime;
      plain.devices.push_back(std::move(row));
    }
  }
  plain.showsSearch = snapshot.ShowsSearch;
  plain.search = snapshot.Search;
  plain.filterId = snapshot.FilterId;
  plain.hasMore = snapshot.HasMore;
  plain.hasBefore = snapshot.HasBefore;
  plain.loadingMore = snapshot.LoadingMore;
  plain.totalCount = snapshot.TotalCount;
  plain.connectedCount = snapshot.ConnectedCount;
  plain.matchCount = snapshot.MatchCount;
  plain.countsMore = snapshot.CountsMore;
  plain.emptyId = snapshot.EmptyId;
  plain.newestDevicesOnly = snapshot.NewestDevicesOnly;
  plain.loaded = snapshot.Loaded;
  plain.loading = snapshot.Loading;
  plain.removingClientId = snapshot.RemovingClientId.value_or("");
  plain.errorId = snapshot.ErrorId;
  // the sdk times "Connecting this device…": a count above 0 kept it up until
  // the sheet closed
  plain.connectingThisDevice = snapshot.ConnectingThisDevice;
  // a device process on an older sdk sends none: no notice
  plain.proFeaturesPrompt = snapshot.ProFeatures ? snapshot.ProFeatures->Prompt : std::string();
  if (snapshot.ProFeatures && snapshot.ProFeatures->HostedProxies) {
    plain.hostedProxiesEndMillis = snapshot.ProFeatures->HostedProxies->EndTime;
  }
  // the same: no warning
  if (snapshot.SmtpWarning && snapshot.SmtpWarning->Show) {
    plain.smtpWarningShown = true;
    plain.smtpWarnMillis = snapshot.SmtpWarning->WarnTime;
    plain.smtpRepeatBanStartMillis = snapshot.SmtpWarning->RepeatBanStartTime;
    plain.smtpRepeatBanEndMillis = snapshot.SmtpWarning->RepeatBanEndTime;
  }
  return plain;
}

}  // namespace

std::shared_ptr<ManageDevicesSheet> ManageDevicesSheet::Create(XamlRoot const& root, SdkHost& sdk,
                                                               bool forSignIn,
                                                               hstring const& message) {
  auto sheet = std::shared_ptr<ManageDevicesSheet>(new ManageDevicesSheet(sdk, forSignIn));
  sheet->Build(root, message);
  sheet->Open();
  return sheet;
}

void ManageDevicesSheet::Build(XamlRoot const& root, hstring const& message) {
  dialog_ = ContentDialog();
  dialog_.XamlRoot(root);
  dialog_.Title(winrt::box_value(Loc(managedevices::kTitleKey)));
  dialog_.CloseButtonText(Loc("done"));
  dialog_.Background(colors::SheetBrush());
  theme::Track(dialog_);
  dismiss::CloseOnDismiss(dialog_);
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAutomationId(
      dialog_, L"acceptance.manage-devices");

  StackPanel content;
  content.Spacing(12);
  content.MinWidth(sheetfit::Width(root, 440));

  // why a refused sign-in opened it: what the refusal said
  messageText_ = MakeLine(message, 14, colors::TextBrush());
  messageText_.Visibility(message.empty() ? Visibility::Collapsed : Visibility::Visible);
  content.Children().Append(messageText_);

  listPanel_ = StackPanel();
  listPanel_.Spacing(8);

  // The network's Pro features in use (ProFeaturesNotice.h), above the rows it
  // is about, and gone with them while a removal asks. The words and Get Pro
  // are Render's; there is no close control here. Collapsed, not only closed,
  // while it says nothing: a closed InfoBar still measures its own box.
  proFeaturesNotice_ = InfoBar();
  proFeaturesNotice_.Severity(InfoBarSeverity::Warning);
  proFeaturesNotice_.IsClosable(false);
  proFeaturesNotice_.IsOpen(false);
  proFeaturesNotice_.Visibility(Visibility::Collapsed);
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAutomationId(
      proFeaturesNotice_, L"acceptance.manage-devices.pro-features");
  proFeaturesUpgrade_ = Button();
  proFeaturesUpgrade_.Content(winrt::box_value(Loc("get_pro")));
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAutomationId(
      proFeaturesUpgrade_, L"acceptance.manage-devices.pro-features.upgrade");
  proFeaturesUpgrade_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->RequestUpgrade();
  });
  proFeaturesNotice_.ActionButton(proFeaturesUpgrade_);
  proFeaturesProxyNeeds_ = profeatures::MakeProxyNeedsLink(L"acceptance.manage-devices.pro-features.proxy-needs");
  proFeaturesNotice_.Content(proFeaturesProxyNeeds_);
  listPanel_.Children().Append(proFeaturesNotice_);

  // A hosted proxy of the network tried to send email over SMTP port 25: the
  // sdk's warning, above the rows, with no close and no action (the user stops
  // the app or tool that sent it). Render's words; collapsed while none.
  smtpWarningNotice_ = InfoBar();
  smtpWarningNotice_.Severity(InfoBarSeverity::Warning);
  smtpWarningNotice_.IsClosable(false);
  smtpWarningNotice_.IsOpen(false);
  smtpWarningNotice_.Visibility(Visibility::Collapsed);
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAutomationId(
      smtpWarningNotice_, L"acceptance.manage-devices.smtp-warning");
  listPanel_.Children().Append(smtpWarningNotice_);

  listPanel_.Children().Append(MakeLine(Loc(managedevices::kHelpKey), 13, colors::MutedBrush()));

  StackPanel status;
  status.Orientation(Orientation::Horizontal);
  status.Spacing(8);
  statusText_ = MakeLine(hstring{}, 13, colors::MutedBrush());
  statusText_.Visibility(Visibility::Collapsed);
  status.Children().Append(statusText_);
  retryLink_ = HyperlinkButton();
  retryLink_.Content(winrt::box_value(Loc("retry")));
  retryLink_.Visibility(Visibility::Collapsed);
  retryLink_.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock(); self && !self->closed_) self->sdk_.RefreshManageDevices();
  });
  status.Children().Append(retryLink_);
  listPanel_.Children().Append(status);

  loadingRing_ = ProgressRing();
  loadingRing_.IsActive(false);
  loadingRing_.Visibility(Visibility::Collapsed);
  loadingRing_.HorizontalAlignment(HorizontalAlignment::Left);
  listPanel_.Children().Append(loadingRing_);

  // A network with many devices: the search, the two filters and how many match. Render
  // shows them once the sdk says so.
  searchPanel_ = StackPanel();
  searchPanel_.Spacing(8);
  searchPanel_.Visibility(Visibility::Collapsed);
  search_ = AutoSuggestBox();
  search_.PlaceholderText(Loc(managedevices::kSearchKey));
  search_.QueryIcon(SymbolIcon(Symbol::Find));
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(search_,
                                                                       Loc(managedevices::kSearchKey));
  search_.TextChanged([weak = weak_from_this()](auto const&, AutoSuggestBoxTextChangedEventArgs const& args) {
    if (args.Reason() != AutoSuggestionBoxTextChangeReason::UserInput) return;
    if (auto self = weak.lock(); self && !self->closed_) {
      self->sdk_.SearchManagedDevices(Narrow(self->search_.Text()));
    }
  });
  searchPanel_.Children().Append(search_);
  StackPanel filters;
  filters.Orientation(Orientation::Horizontal);
  filters.Spacing(4);
  filterAll_ = MakeFilter(managedevices::kFilterAll);
  filterConnected_ = MakeFilter(managedevices::kFilterConnected);
  filters.Children().Append(filterAll_);
  filters.Children().Append(filterConnected_);
  Border filterTrack;
  filterTrack.Style(rows::Lookup(L"UrSegmentTrackStyle"));
  filterTrack.Child(filters);
  searchPanel_.Children().Append(filterTrack);
  matchText_ = MakeLine(hstring{}, 12, colors::MutedBrush());
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetLiveSetting(
      matchText_, winrt::Microsoft::UI::Xaml::Automation::Peers::AutomationLiveSetting::Polite);
  searchPanel_.Children().Append(matchText_);
  listPanel_.Children().Append(searchPanel_);

  emptyText_ = MakeLine(hstring{}, 13, colors::MutedBrush());
  emptyText_.Visibility(Visibility::Collapsed);
  listPanel_.Children().Append(emptyText_);

  // Only the rows in view are drawn, and the row being read keeps its place as others come
  // and go at an end.
  sidecar::kit::Load();
  const std::weak_ptr<ManageDevicesSheet> weak = weak_from_this();
  const auto load = [weak](bool after) {
    return [weak, after] {
      if (auto self = weak.lock(); self && !self->closed_) self->sdk_.LoadManagedDevices(after);
    };
  };
  // above the rows of a network with too many clients to list them all
  newestOnlyText_ = MakeLine(Loc(managedevices::kNewestOnlyKey), 13, colors::MutedBrush());
  newestOnlyText_.Visibility(Visibility::Collapsed);
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAutomationId(
      newestOnlyText_, L"acceptance.manage-devices.newest-only");
  listPanel_.Children().Append(newestOnlyText_);

  rows_ = sidecar::kit::WindowedList::Make(
      sidecar::NewestAt::Start,
      {.makeRow = sidecar::kit::KitWindowRows([weak](size_t index) {
         auto self = weak.lock();
         return self ? self->RowAt(index) : sidecar::kit::Row{};
       }),
       .loadOlder = load(/*after=*/true),
       .loadNewer = load(/*after=*/false)},
      Loc(managedevices::kTitleKey), Loc(managedevices::kLoadMoreFailedKey));
  rows_->root().MaxHeight(sheetfit::Height(root, 360, 260));
  listPanel_.Children().Append(rows_->root());
  content.Children().Append(listPanel_);

  // the confirmation, in the list's place while it asks
  confirmPanel_ = StackPanel();
  confirmPanel_.Spacing(8);
  confirmPanel_.Visibility(Visibility::Collapsed);
  confirmPanel_.Children().Append(
      MakeLine(Loc(managedevices::kRemoveTitleKey), 16, colors::TextBrush()));
  confirmBody_ = MakeLine(hstring{}, 14, colors::MutedBrush());
  confirmPanel_.Children().Append(confirmBody_);
  StackPanel answers;
  answers.Orientation(Orientation::Horizontal);
  answers.Spacing(8);
  Button remove;
  remove.Content(winrt::box_value(Loc("remove")));
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetAutomationId(
      remove, L"acceptance.manage-devices.confirm-remove");
  remove.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->ConfirmRemove();
  });
  answers.Children().Append(remove);
  Button cancel;
  cancel.Content(winrt::box_value(Loc("cancel")));
  cancel.Click([weak = weak_from_this()](auto const&, auto const&) {
    if (auto self = weak.lock()) self->CancelRemove();
  });
  answers.Children().Append(cancel);
  confirmPanel_.Children().Append(answers);
  content.Children().Append(confirmPanel_);

  dialog_.Content(content);
}

void ManageDevicesSheet::Open() {
  auto queue = dialog_.DispatcherQueue();
  std::weak_ptr<ManageDevicesSheet> weak = weak_from_this();
  sdk_.OpenManageDevices(forSignIn_, [queue, weak](SdkHost::ManageDevicesUpdate update) {
    if (!queue) return;
    queue.TryEnqueue([weak, update = std::move(update)] {
      if (auto self = weak.lock()) self->Apply(update);
    });
  });
}

void ManageDevicesSheet::Apply(SdkHost::ManageDevicesUpdate const& update) {
  if (closed_) return;
  snapshot_ = PlainOf(update.snapshot);
  canManage_ = update.canManage;
  // the device being confirmed went (removed elsewhere, or by this sheet): nothing left to
  // ask about. One of many may only have left the window of the rows
  if (confirming_ && !snapshot_.showsSearch) {
    bool listed = false;
    for (const auto& device : snapshot_.devices) {
      if (device.clientId == confirming_->clientId) listed = true;
    }
    if (!listed) CancelRemove();
  }
  Render();
}

void ManageDevicesSheet::Render() {
  const managedevices::Status status = managedevices::StatusOf(snapshot_, canManage_);
  if (status.lineKey) {
    statusText_.Text(Loc(status.lineKey));
    statusText_.Foreground(status.error ? colors::DangerBrush() : colors::MutedBrush());
    statusText_.Visibility(Visibility::Visible);
  } else {
    statusText_.Visibility(Visibility::Collapsed);
  }
  retryLink_.Visibility(status.offersRetry ? Visibility::Visible : Visibility::Collapsed);
  loadingRing_.IsActive(status.loading);
  loadingRing_.Visibility(status.loading ? Visibility::Visible : Visibility::Collapsed);
  newestOnlyText_.Visibility(status.saysNewestOnly ? Visibility::Visible : Visibility::Collapsed);

  // the Pro features notice: about the rows, so only beside them
  const std::optional<profeatures::ListNotice> notice =
      status.showsRows ? profeatures::ListNoticeFor(snapshot_.proFeaturesPrompt, forSignIn_)
                       : std::nullopt;
  if (notice) {
    proFeaturesNotice_.Title(Loc(notice->words.titleKey));
    proFeaturesNotice_.Message(
        profeatures::MessageText(notice->words, snapshot_.hostedProxiesEndMillis));
    proFeaturesProxyNeeds_.Visibility(notice->words.asksProxyNeeds ? Visibility::Visible
                                                                  : Visibility::Collapsed);
    proFeaturesUpgrade_.Visibility(notice->offersUpgrade ? Visibility::Visible
                                                         : Visibility::Collapsed);
  }
  proFeaturesNotice_.IsOpen(notice.has_value());
  proFeaturesNotice_.Visibility(notice ? Visibility::Visible : Visibility::Collapsed);

  // the SMTP warning: about the network's proxies, so only beside the rows;
  // dates and times in the user's locale
  const bool smtpWarning = status.showsRows && snapshot_.smtpWarningShown;
  if (smtpWarning) {
    const std::wstring warn = Widen(FormatLocalDateTime(snapshot_.smtpWarnMillis));
    const std::wstring start = Widen(FormatLocalDateTime(snapshot_.smtpRepeatBanStartMillis));
    const std::wstring end = Widen(FormatLocalDateTime(snapshot_.smtpRepeatBanEndMillis));
    smtpWarningNotice_.Title(Loc(managedevices::kSmtpWarningTitleKey));
    smtpWarningNotice_.Message(hstring{Format(managedevices::kSmtpWarningMessageKey, warn, start) +
                                       L"\n\n" +
                                       Format(managedevices::kSmtpWarningRepeatKey, start, end)});
  }
  smtpWarningNotice_.IsOpen(smtpWarning);
  smtpWarningNotice_.Visibility(smtpWarning ? Visibility::Visible : Visibility::Collapsed);

  RenderSearch(status);

  std::vector<sidecar::kit::WindowedList::RowId> ids;
  if (status.showsRows) {
    for (const managedevices::Device& device : snapshot_.devices) ids.push_back({.key = device.clientId});
  }
  // the rows are few, so those in view are drawn again whenever anything changed
  rows_->Show(ids,
              {.hasMore = snapshot_.hasMore || snapshot_.loadingMore,
               .failed = snapshot_.errorId == managedevices::kErrorLoadMoreFailed},
              {.hasMore = snapshot_.hasBefore});
  rows_->RedrawRows();
  rows_->root().Visibility(ids.empty() ? Visibility::Collapsed : Visibility::Visible);
}

void ManageDevicesSheet::RenderSearch(managedevices::Status const& status) {
  const bool shows = status.showsRows && snapshot_.showsSearch;
  searchPanel_.Visibility(shows ? Visibility::Visible : Visibility::Collapsed);
  if (shows) {
    // the person's own typing is newer than what comes back for it
    if (search_.FocusState() == FocusState::Unfocused && Narrow(search_.Text()) != snapshot_.search) {
      search_.Text(Widen(snapshot_.search));
    }
    const auto show = [this](RadioButton const& button, const char* filter, int64_t count) {
      button.Content(winrt::box_value(
          hstring{Format(managedevices::FilterKey(snapshot_, filter), std::wstring{sidecar::CountText(count)})}));
      button.IsChecked(snapshot_.filterId == filter);
    };
    drawing_ = true;
    show(filterAll_, managedevices::kFilterAll, snapshot_.totalCount);
    show(filterConnected_, managedevices::kFilterConnected, snapshot_.connectedCount);
    drawing_ = false;
    const char* match = managedevices::MatchKey(snapshot_);
    matchText_.Text(match ? hstring{Plural(match, snapshot_.matchCount)} : hstring{});
    matchText_.Visibility(match ? Visibility::Visible : Visibility::Collapsed);
  }
  const char* empty = status.showsRows ? managedevices::EmptyKey(snapshot_.emptyId) : nullptr;
  if (empty) {
    emptyText_.Text(snapshot_.emptyId == managedevices::kEmptyNoMatch
                        ? hstring{Format(empty, Widen(kit::SanitizeExternalDisplayText(snapshot_.search)))}
                        : Loc(empty));
  }
  emptyText_.Visibility(empty ? Visibility::Visible : Visibility::Collapsed);
}

RadioButton ManageDevicesSheet::MakeFilter(const char* filter) {
  RadioButton button;
  button.GroupName(L"manage-devices-filter");
  button.Style(rows::Lookup(L"UrSegmentStyle"));
  button.Checked([weak = weak_from_this(), filter](auto const&, auto const&) {
    if (auto self = weak.lock(); self && !self->closed_ && !self->drawing_) {
      self->sdk_.FilterManagedDevices(filter);
    }
  });
  return button;
}

sidecar::kit::Row ManageDevicesSheet::RowAt(size_t index) {
  if (snapshot_.devices.size() <= index) return {};
  const managedevices::Device& device = snapshot_.devices[index];
  const managedevices::Text text = StoreText();
  sidecar::kit::Row row{.key = device.clientId,
                        .title = hstring{Widen(managedevices::TitleOf(device, text))},
                        .whole = true,
                        .supporting = hstring{Widen(managedevices::DetailOf(device, text))}};
  if (managedevices::Removable(device)) {
    if (snapshot_.removingClientId == device.clientId) {
      row.end = sidecar::kit::End::Busy(Loc("remove"));
    } else {
      row.end = sidecar::kit::End::Act({.label = Loc("remove"),
                                        .run =
                                            [weak = weak_from_this(), device] {
                                              if (auto self = weak.lock()) self->AskRemove(device);
                                            },
                                        .danger = true,
                                        .enabled = managedevices::StatusOf(snapshot_, canManage_).removeEnabled});
    }
  }
  return row;
}

void ManageDevicesSheet::AskRemove(managedevices::Device const& device) {
  if (closed_ || !managedevices::Removable(device)) return;
  confirming_ = device;
  const std::string title = managedevices::TitleOf(device, StoreText());
  confirmBody_.Text(hstring{Format(managedevices::kRemoveBodyKey, Widen(title))});
  listPanel_.Visibility(Visibility::Collapsed);
  confirmPanel_.Visibility(Visibility::Visible);
}

void ManageDevicesSheet::ConfirmRemove() {
  if (closed_ || !confirming_) return;
  const std::string clientId = confirming_->clientId;
  CancelRemove();
  // the sdk removes it, then adds this device again once the slot is free
  sdk_.RemoveManagedDevice(clientId);
}

void ManageDevicesSheet::CancelRemove() {
  confirming_.reset();
  confirmPanel_.Visibility(Visibility::Collapsed);
  listPanel_.Visibility(Visibility::Visible);
}

void ManageDevicesSheet::RequestUpgrade() {
  if (closed_ || !dialog_) return;
  LogInfo("app: the device list's Pro features notice -> Get Pro");
  // the window opens the upgrade flow once this dialog has closed
  // (MainWindow::ShowManageDevicesSheet): one ContentDialog at a time
  upgradeRequested_ = true;
  dialog_.Hide();
}

void ManageDevicesSheet::SetMessage(hstring const& message) {
  if (closed_) return;
  messageText_.Text(message);
  messageText_.Visibility(message.empty() ? Visibility::Collapsed : Visibility::Visible);
}

void ManageDevicesSheet::Dismiss() {
  if (closed_ || !dialog_) return;
  dialog_.Hide();
}

void ManageDevicesSheet::Close() {
  if (closed_) return;
  closed_ = true;
  sdk_.CloseManageDevices();
  LogInfo("app: the device list closed");
}

}  // namespace urnw
