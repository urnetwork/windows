// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "WalletPage.h"
#include "ProvideLifecycle.h"
#include "ProvideModeVisual.h"

#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Text.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <iterator>
#include <limits>
#include <string_view>

#include "ApiErrorKindSdk.h"
#include "BittensorKeyPresentation.h"
#include "BittensorKeySheets.h"
#include "BittensorKeyStore.h"
#include "BittensorKeyViews.h"
#include "BittensorWalletDialogs.h"
#include "BittensorWalletFlow.h"
#include "EarningsSheets.h"
#include "EmojiKeyboard.h"
#include "LeaderboardIndicator.h"
#include "Log.h"
#include "LogText.h"
#include "MainWindow.xaml.h"
#include "PageContext.h"
#include "SettingsSheets.h"
#include "StatsSheets.h"  // TransportSettingsSheet, for the provider transport bar
#include "StatsFormat.h"
#include "Strings.h"
#include "SubscriptionBalance.h"  // Balance(): a guest network gets no key
#include "Top200Claim.h"
#include "UrColors.h"
#include "UrComponents.h"
#include "WalletBridgeRoute.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Media;
using namespace urnw::pages;

// A Claim now whose call failed carries the sdk's code of the failure's kind,
// which is the kind's own value (btkey::ClaimNowFailureFor reads them as
// kinds), and server_error for any other failure.
static_assert(std::string_view(urnet::SnErrorCodeOutcomeUnknown) == urnw::apierror::kOutcomeUnknown);
static_assert(std::string_view(urnet::SnErrorCodeInProgress) == urnw::apierror::kInProgress);
static_assert(std::string_view(urnet::SnErrorCodeNotSent) == urnw::apierror::kNotSent);
static_assert(std::string_view(urnet::SnErrorCodeRetryShortly) == urnw::apierror::kRetryShortly);
static_assert(std::string_view(urnet::SnErrorCodeServer) == urnw::btkey::kClaimNowErrorServer);

namespace urnw {

// winrt::implements makes IInspectable a member typedef of every C++/WinRT
// implementation type, which is why MainWindow could name it unqualified. A
// plain class outside that hierarchy has to bring it in.
using winrt::Windows::Foundation::IInspectable;

namespace {

// The green wash behind the points tile of the sorted dimension, under that
// rank's green words: 18% of the green here; 12% in the light theme, where the
// deep green's words need the lighter wash to read (4.9:1; 18% gives 4.48:1).
constexpr colors::ThemeColor kSortedTileWash{{46, 0x87, 0xFB, 0x67}, {30, 0x18, 0x57, 0x10}};

// The wallet bridge opens a browser and the user may take a while (signing by
// hand on its page included); a plain api call does not. The challenge itself
// lives five minutes, so waiting longer cannot succeed.
constexpr int kBridgeTimeoutMs = 300'000;
constexpr int kApiTimeoutMs = 20'000;

// The session's purpose for a signature that attaches a coldkey to the
// provider (urnet::BittensorWalletPurposeConnect).
constexpr std::string_view kConnectPurpose = bittensor::kPurposeConnect;

// The protocol's site.
constexpr const char* kUrXyzUrl = "https://ur.xyz";

// How long a wallet has to approve the spot's key: the sdk's session lasts as long.
constexpr int kTop200SignTimeoutMs = 30 * 60 * 1000;

int64_t NowMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

// The user's zone's offset from UTC at `millis`, in minutes, by Windows' rules
// for that date (daylight time included); 0 when Windows cannot say.
int32_t LocalUtcOffsetMinutes(int64_t millis) {
  // a FILETIME counts 100 ns ticks from 1601-01-01
  constexpr int64_t kUnixEpochFileTimeMillis = 11'644'473'600'000;
  const uint64_t ticks = static_cast<uint64_t>(millis + kUnixEpochFileTimeMillis) * 10'000;
  FILETIME utcFile{static_cast<DWORD>(ticks & 0xFFFFFFFF), static_cast<DWORD>(ticks >> 32)};
  SYSTEMTIME utc{};
  SYSTEMTIME local{};
  FILETIME localFile{};
  if (!FileTimeToSystemTime(&utcFile, &utc) ||
      !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local) ||
      !SystemTimeToFileTime(&local, &localFile)) {
    return 0;
  }
  const uint64_t localTicks =
      (static_cast<uint64_t>(localFile.dwHighDateTime) << 32) | localFile.dwLowDateTime;
  return static_cast<int32_t>((static_cast<int64_t>(localTicks) - static_cast<int64_t>(ticks)) /
                              600'000'000);
}

// A stat tile's value, in the colour its state deserves. The dash is a
// PLACEHOLDER, not a number: faint for the placeholder, text colour for a real
// figure.
void SetStatValue(TextBlock const& value, hstring const& text, bool loaded) {
  if (!value) return;
  value.Text(text);
  value.Foreground(loaded ? urnw::colors::TextBrush() : urnw::colors::FaintBrush());
}

using ShapeEllipse = winrt::Microsoft::UI::Xaml::Shapes::Ellipse;
using ShapePolyline = winrt::Microsoft::UI::Xaml::Shapes::Polyline;
using ShapePath = winrt::Microsoft::UI::Xaml::Shapes::Path;

// The SDK's stable error codes (SnErrorCode*), in the store's words. A code
// the store has no sentence for shows the SDK's message as it came, so a new
// server state is visible rather than blank.
hstring SnErrorText(std::optional<urnet::SnError> const& error, int64_t epoch = 0) {
  if (!error) return Loc("something_went_wrong");
  const std::string code = error->code.value_or(std::string());
  if (code == "invalid_ss58_address") return Loc("invalid_ss58_address");
  if (code == "wallet_blocked") return Loc("wallet_blocked");
  if (code == "connect_wallet_first") return Loc("connect_wallet_first");
  if (code == "chain_rpc_unreachable" || code == "chain_rpc_error") {
    return Loc("chain_rpc_unreachable");
  }
  if (code == "needs_gas") return Loc("add_tao_for_gas");
  if (code == "claims_for_epoch_expired") {
    return hstring{urnw::Format("claims_for_epoch_expired", epoch)};
  }
  if (code == "already_claimed") return Loc("claim_confirmed");
  if (code == "claim_failed" && error->message.empty()) return Loc("claim_failed");
  if (!error->message.empty()) return H(error->message);
  return code.empty() ? Loc("something_went_wrong") : H(code);
}

// A failed v1 claims read's line: the store's words for the sdk's kind of its
// error (urnet::snClaimsReadErrorKind; owner, 2026-12-08: "Fix now, through
// the SDK"), or the error's own words.
hstring ClaimsReadFailureText(std::optional<urnet::SnError> const& error) {
  const std::string code = error ? error->code.value_or(std::string()) : std::string();
  const std::string message = error ? error->message : std::string();
  const std::string kind = urnet::snClaimsReadErrorKind(code, message);
  if (kind == urnet::SnClaimsReadErrorKindUnreachable) return Loc("chain_rpc_unreachable");
  if (kind == urnet::SnClaimsReadErrorKindConnectWallet) return Loc("connect_wallet_first");
  return H(message);
}

// A transport failure as an SnError, so one path renders both.
urnet::SnError TransportError(std::string const& message) {
  urnet::SnError error;
  error.message = message;
  return error;
}

// SnSetWallet predates the common coded SnError result shape. Adapt its
// code and message explicitly instead of assigning between two unrelated
// optionals (the code reaches ApplyWalletConnectResult as on the device path).
urnet::SnError SetWalletError(urnet::SnSetWalletError const& source) {
  urnet::SnError error;
  error.code = source.code;
  error.message = source.message;
  return error;
}

// A country multiplier at or above this reads as a standout (iOS
// CountryMultiplierList.highlightThreshold).
constexpr double kMultiplierHighlight = 2.0;

TextBlock MakeText(hstring const& text, double fontSize, Brush const& brush = nullptr,
                   bool wrap = false) {
  TextBlock tb;
  tb.Text(text);
  tb.FontSize(fontSize);
  if (brush) tb.Foreground(brush);
  if (wrap) tb.TextWrapping(TextWrapping::Wrap);
  return tb;
}

TextBlock MakeValue(hstring const& text, double fontSize = 22, Brush const& brush = nullptr) {
  auto tb = MakeText(text, fontSize, brush ? brush : colors::TextBrush());
  tb.FontFamily(FontFamily(L"ms-appx:///Assets/Fonts/abcgravity_extra_condensed.otf#ABC "
                           L"Gravity Extra Condensed"));
  return tb;
}

ColumnDefinition StarColumn(double weight = 1) {
  ColumnDefinition col;
  col.Width(GridLengthHelper::FromValueAndType(weight, GridUnitType::Star));
  return col;
}

ColumnDefinition AutoColumn() {
  ColumnDefinition col;
  col.Width(GridLengthHelper::FromValueAndType(1, GridUnitType::Auto));
  return col;
}

// "1.2 GiB" from a MiB float (the leaderboard's unit; iOS formatMiB).
std::wstring FormatMiB(float mib) {
  const double bytes = static_cast<double>(mib) * 1024.0 * 1024.0;
  return urnw::Widen(urnw::FormatByteCountCompact(static_cast<int64_t>(bytes)));
}

// A polyline over `values`, scaled to `host` and normalised against `scaleMax`.
// Returns an empty (invisible) line when there is nothing to draw, so the
// caller never has to special-case a missing series.
ShapePolyline MakeSeries(colors::ThemeColor color, double thickness, bool dashed) {
  ShapePolyline line;
  line.Stroke(colors::MakeBrush(color));
  line.StrokeThickness(thickness);
  if (dashed) {
    auto dashes = line.StrokeDashArray();
    dashes.Append(5);
    dashes.Append(3);
  }
  return line;
}

void PlotSeries(ShapePolyline const& line, std::vector<double> const& values, double scaleMax,
                double width, double height) {
  auto points = line.Points();
  points.Clear();
  if (values.size() < 2 || width <= 0 || height <= 0 || scaleMax <= 0) return;
  const double step = width / static_cast<double>(values.size() - 1);
  for (size_t i = 0; i < values.size(); ++i) {
    const double y = height - (std::clamp(values[i] / scaleMax, 0.0, 1.0) * height);
    points.Append(winrt::Windows::Foundation::Point{static_cast<float>(i * step),
                                                    static_cast<float>(y)});
  }
}

// A stretch of a reliability chart's buckets (urnet::ReliabilityChartRun):
// the first bucket and the one after the last.
using ChartRun = std::pair<size_t, size_t>;

std::vector<ChartRun> ChartRuns(std::optional<urnet::ReliabilityChartRunList> const& runs) {
  std::vector<ChartRun> ranges;
  if (!runs) return ranges;
  for (auto const& run : *runs) {
    if (run.start_index < 0 || run.end_index <= run.start_index) continue;
    ranges.emplace_back(static_cast<size_t>(run.start_index), static_cast<size_t>(run.end_index));
  }
  return ranges;
}

// The narrowest band over an excused stretch, in DIPs: it shows even when the
// buckets are a fraction of a pixel apart.
constexpr double kExcusedBandMinWidth = 3.0;

// A series drawn over a reliability chart's draw runs (PlotRunSeries).
ShapePath MakeRunSeries(colors::ThemeColor color, double thickness) {
  ShapePath line;
  line.Stroke(colors::MakeBrush(color));
  line.StrokeThickness(thickness);
  line.StrokeLineJoin(PenLineJoin::Round);
  line.StrokeStartLineCap(PenLineCap::Round);
  line.StrokeEndLineCap(PenLineCap::Round);
  return line;
}

// `values` as one figure per draw run, so an excused bucket is a gap and never
// a point. A run of one bucket is a zero-length segment, which the round caps
// draw as a dot. Empty when there is nothing to draw, as PlotSeries.
void PlotRunSeries(ShapePath const& line, std::vector<double> const& values,
                   std::vector<ChartRun> const& drawRuns, double scaleMax, double width,
                   double height) {
  PathGeometry geometry;
  if (values.size() >= 2 && width > 0 && height > 0 && scaleMax > 0) {
    const double step = width / static_cast<double>(values.size() - 1);
    auto point = [&](size_t i) {
      const double y = height - (std::clamp(values[i] / scaleMax, 0.0, 1.0) * height);
      return winrt::Windows::Foundation::Point{static_cast<float>(i * step),
                                               static_cast<float>(y)};
    };
    for (auto const& [first, end] : drawRuns) {
      if (values.size() <= first) continue;
      const size_t last = (std::min)(end, values.size()) - 1;
      PathFigure figure;
      figure.StartPoint(point(first));
      PolyLineSegment segment;
      if (last == first) segment.Points().Append(point(first));
      for (size_t i = first + 1; i <= last; ++i) segment.Points().Append(point(i));
      figure.Segments().Append(segment);
      figure.IsClosed(false);
      figure.IsFilled(false);
      geometry.Figures().Append(figure);
    }
  }
  line.Data(geometry);
}

// The excused stretches among `bucketCount` buckets, each a band that fills the
// gap in the lines: from the last drawn bucket before it to the first after it,
// and at least kExcusedBandMinWidth wide.
void PlotExcusedBands(ShapePath const& bands, size_t bucketCount,
                      std::vector<ChartRun> const& excusedRuns, double width, double height) {
  GeometryGroup group;
  // two bands that meet stay filled where they overlap
  group.FillRule(FillRule::Nonzero);
  if (bucketCount >= 2 && width > 0 && height > 0) {
    const double step = width / static_cast<double>(bucketCount - 1);
    for (auto const& [first, end] : excusedRuns) {
      const double gapStart = static_cast<double>(0 < first ? first - 1 : 0) * step;
      const double gapEnd = static_cast<double>((std::min)(end, bucketCount - 1)) * step;
      const double bandWidth =
          (std::min)((std::max)(gapEnd - gapStart, kExcusedBandMinWidth), width);
      const double bandStart =
          std::clamp((gapStart + gapEnd - bandWidth) / 2, 0.0, (std::max)(width - bandWidth, 0.0));
      RectangleGeometry band;
      band.Rect(winrt::Windows::Foundation::Rect{static_cast<float>(bandStart), 0.0f,
                                                 static_cast<float>(bandWidth),
                                                 static_cast<float>(height)});
      group.Children().Append(band);
    }
  }
  bands.Data(group);
}

// One legend entry: a coloured dot and the series name.
StackPanel LegendItem(colors::ThemeColor color, hstring const& name) {
  StackPanel item;
  item.Orientation(Orientation::Horizontal);
  item.Spacing(8);
  ShapeEllipse dot;
  dot.Width(8);
  dot.Height(8);
  dot.Fill(colors::MakeBrush(color));
  dot.VerticalAlignment(VerticalAlignment::Center);
  item.Children().Append(dot);
  item.Children().Append(MakeText(name, 12, colors::MutedBrush()));
  return item;
}

// The reliability window's three series over one canvas: the per-bucket
// reliability weight, the total client count, and the flat mean. Weights and
// clients are on independent scales - they are different quantities and a
// single axis would flatten whichever is smaller into the floor - which is why
// each carries its own legend entry rather than a shared y-axis label.
//
// The weights and clients draw over the sdk's draw runs (urnet::ReliabilityChart):
// an excused bucket, a network-wide event that counts against no one, is a gap
// in both, under a band in the hairline colour that explains itself on hover.
// The mean does not break.
UIElement BuildReliabilityChart(std::vector<double> weights, std::vector<double> clients,
                                double mean, std::vector<ChartRun> drawRuns,
                                std::vector<ChartRun> excusedRuns) {
  Grid host;
  host.Height(110);

  Canvas canvas;
  host.Children().Append(canvas);

  ShapePath bands;
  bands.Fill(colors::MakeBrush(colors::kBorder));
  ToolTipService::SetToolTip(bands,
                             winrt::box_value(Loc("reliability_network_event_not_counted")));
  auto meanLine = MakeSeries(colors::kTextMuted, 1.5, /*dashed=*/true);
  auto weightLine = MakeRunSeries(colors::kUrPink, 2.0);
  auto clientLine = MakeRunSeries(colors::kUrGreen, 2.0);
  canvas.Children().Append(bands);
  canvas.Children().Append(meanLine);
  canvas.Children().Append(clientLine);
  canvas.Children().Append(weightLine);

  // A Canvas has no layout size of its own, so the series can only be plotted
  // once the host has been measured - and again on every resize. The three
  // lines and the bands are held WEAKLY: holding them by value made the handler
  // own strong references to descendants of the very Grid raising the event, a
  // cycle that leaked one chart per load for the life of the process.
  auto weakMean = winrt::make_weak(meanLine);
  auto weakWeight = winrt::make_weak(weightLine);
  auto weakClient = winrt::make_weak(clientLine);
  auto weakBands = winrt::make_weak(bands);
  host.SizeChanged([weights, clients, mean, drawRuns, excusedRuns, weakMean, weakWeight,
                    weakClient, weakBands](IInspectable const&, SizeChangedEventArgs const& args) {
    auto meanShape = weakMean.get();
    auto weightShape = weakWeight.get();
    auto clientShape = weakClient.get();
    auto bandsShape = weakBands.get();
    if (!meanShape || !weightShape || !clientShape || !bandsShape) return;  // the chart is gone
    const double width = args.NewSize().Width;
    const double height = args.NewSize().Height;
    double weightMax = mean;
    for (double v : weights) weightMax = (std::max)(weightMax, v);
    double clientMax = 0;
    for (double v : clients) clientMax = (std::max)(clientMax, v);
    std::vector<double> meanSeries(weights.size(), mean);
    PlotExcusedBands(bandsShape, (std::max)(weights.size(), clients.size()), excusedRuns, width,
                     height);
    PlotSeries(meanShape, meanSeries, weightMax, width, height);
    PlotRunSeries(weightShape, weights, drawRuns, weightMax, width, height);
    PlotRunSeries(clientShape, clients, drawRuns, clientMax, width, height);
  });

  return host;
}

// ---- --preview-ui sample data ----------------------------------------------
//
// --preview-ui deliberately makes no API call (Startup.h): with no token every
// request would be an unauthenticated hit on the production API, so every
// panel on this destination renders EMPTY. With --preview-ui ALREADY on,
// URNETWORK_PREVIEW_SAMPLE=1 pushes obviously synthetic rows through the SAME
// Apply* functions the API path uses. Two gates and a warning in the log every
// time, because data on screen that did not come from the server is the one
// thing a screenshot cannot show you. What holds the line for the ACTIONS is
// WalletPage::CanCallApi(), which every one of them passes through.
constexpr const char* kSampleOwnNetworkId = "sample-network-self";
constexpr const char* kSampleColdkey = "5SAMPLEcoldkeyADDRESSnotREALbittensorSMPL";
constexpr const char* kSampleGasAddress = "0xSAMPLEgasKEYaddressNOTreal000000000000";
constexpr const char* kSampleGasMirror = "5SAMPLEgasMIRRORss58notREALbittensorMIRR";

bool PreviewSample() {
  static const bool on = [] {
    size_t len = 0;
    char value[16]{};
    if (getenv_s(&len, value, sizeof(value), "URNETWORK_PREVIEW_SAMPLE") != 0 || len == 0) {
      return false;
    }
    const bool enabled = std::string_view(value) == "1";
    if (enabled) {
      urnw::LogWarn(
          "preview-sample: rendering SYNTHETIC earnings/leaderboard rows - none of "
          "this came from the api");
    }
    return enabled;
  }();
  return on;
}

// The sample's points as the sdk sums them (urnet::accountPointsSumsOf).
urnet::AccountPointsSnapshot SamplePoints() {
  auto make = [](const char* event, int64_t nanoPoints) {
    urnet::AccountPoint p;
    p.event = event;
    p.point_value = nanoPoints;
    return p;
  };
  // urnet::nanoPointsToPoints divides by 1e6
  const int64_t nano = 1'000'000;
  const urnet::AccountPointsList points{
      make(urnet::AccountPointEventPayout, 12'340 * nano),
      make(urnet::AccountPointEventPayoutLinkedAccount, 2'100 * nano),
      make(urnet::AccountPointEventPayoutReliability, 860 * nano),
      make(urnet::AccountPointEventPayoutMultiplier, 12'340 * nano),
      make(urnet::AccountPointEventPayout, 8'900 * nano),
      make(urnet::AccountPointEventPayoutReliability, 415 * nano),
  };
  const urnet::AccountPointsSums sums = urnet::accountPointsSumsOf(points).value_or(urnet::AccountPointsSums{});
  urnet::AccountPointsSnapshot snapshot;
  snapshot.load_state = urnet::AccountPointsLoadLoaded;
  snapshot.net = sums.net;
  snapshot.payout = sums.payout;
  snapshot.linked_account = sums.linked_account;
  snapshot.multiplier = sums.multiplier;
  snapshot.reliability = sums.reliability;
  return snapshot;
}

urnet::ReliabilityWindow SampleReliability() {
  urnet::ReliabilityWindow rw;
  rw.mean_reliability_weight = 0.62;
  rw.max_total_client_count = 18;
  rw.max_client_count = 11;
  rw.bucket_duration_seconds = 3600;
  std::vector<double> weights;
  std::vector<int64_t> totals;
  urnet::BoolList excused;
  for (int i = 0; i < 24; ++i) {
    // buckets 14 and 15: a network-wide event, filled from the bucket before
    // as the server fills it, so the preview shows the band
    const bool eventBucket = i == 14 || i == 15;
    excused.push_back(eventBucket);
    if (eventBucket) {
      weights.push_back(weights.back());
      totals.push_back(totals.back());
      continue;
    }
    weights.push_back(0.35 + 0.45 * std::sin(i * 0.5) * std::sin(i * 0.5) + 0.05 * (i % 3));
    totals.push_back(4 + (i * 7) % 15);
  }
  rw.reliability_weights = weights;
  rw.total_client_counts = totals;
  rw.client_counts = totals;
  rw.excused = excused;

  urnet::CountryMultiplierList countries;
  auto country = [](const char* name, const char* code, double multiplier) {
    urnet::CountryMultiplier cm;
    cm.country_location_id = std::string("sample-") + code;
    cm.country = name;
    cm.country_code = code;
    cm.reliability_multiplier = multiplier;
    return cm;
  };
  countries.push_back(country("Sample Republic", "SR", 3.25));
  countries.push_back(country("Sampleland", "SL", 2.00));
  countries.push_back(country("Samplia", "SA", 1.40));
  countries.push_back(country("Not Multiplied", "NM", 1.00));  // filtered out
  rw.country_multipliers = countries;
  return rw;
}

urnet::LeaderboardEarnersList SampleEarners() {
  auto make = [](const char* id, const char* name, float mib, bool isPublic,
                 bool profanity = false) {
    urnet::LeaderboardEarner e;
    e.network_id = id;
    e.network_name = name;
    e.net_mib_count = mib;
    e.is_public = isPublic;
    e.contains_profanity = profanity;
    return e;
  };
  return {
      make("sample-net-1", "sample-alpha", 4'194'304.0f, true),
      make("sample-net-2", "hidden-should-not-render", 2'097'152.0f, /*isPublic=*/false),
      make(kSampleOwnNetworkId, "sample-my-network", 786'432.0f, true),
      make("sample-net-4", "profane-should-not-render", 524'288.0f, true, /*profanity=*/true),
      make("sample-net-5", "sample-epsilon", 131'072.0f, true),
  };
}

// ---- the provider status (P008) ----------------------------------------------

// The Demand bars stand in the Blocked chart's 66 px, over a 1 px baseline.
constexpr double kDemandBarsHeight = 65;

// The percent pattern and sign of the language the app's strings are in
// (LOCALE_IPOSITIVEPERCENT, LOCALE_SPERCENT), read once; "#%" when Windows
// cannot say.
struct PercentStyle {
  int pattern = 1;
  std::string sign = "%";
};

PercentStyle const& LocalePercentStyle() {
  static const PercentStyle style = [] {
    PercentStyle read;
    const std::wstring language = urnw::Widen(urnw::PrimaryLanguage());
    DWORD pattern = 0;
    if (::GetLocaleInfoEx(language.c_str(), LOCALE_IPOSITIVEPERCENT | LOCALE_RETURN_NUMBER,
                          reinterpret_cast<LPWSTR>(&pattern),
                          sizeof(pattern) / sizeof(wchar_t)) != 0) {
      read.pattern = static_cast<int>(pattern);
    }
    wchar_t sign[8]{};
    if (::GetLocaleInfoEx(language.c_str(), LOCALE_SPERCENT, sign,
                          static_cast<int>(std::size(sign))) != 0 &&
        sign[0] != L'\0') {
      read.sign = urnw::Narrow(sign);
    }
    return read;
  }();
  return style;
}

// Why?'s values in the store's words and the reader's numbers: the locale's
// percent, and the byte rate the provider charts label theirs with.
providerstatus::ValueText<std::wstring> ProviderStatusText() {
  providerstatus::ValueText<std::wstring> text;
  text.localized = [](std::string_view key) { return urnw::Localized(key); };
  text.format = [](std::string_view key, std::wstring const& value, std::wstring const& bound) {
    return urnw::Format(key, value, bound);
  };
  text.formatCounts = [](std::string_view key, int64_t count, int64_t total) {
    return urnw::Format(key, count, total);
  };
  text.plural = [](std::string_view key, int64_t count) { return urnw::Plural(key, count); };
  text.percent = [](double ratio) {
    PercentStyle const& style = LocalePercentStyle();
    return urnw::Widen(providerstatus::FormatPercent(ratio, style.pattern, style.sign));
  };
  text.rate = [](double bytesPerSecond) {
    return urnw::Widen(urnw::FormatByteRate(static_cast<int64_t>(std::llround(bytesPerSecond))));
  };
  text.plain = [](std::string const& utf8) { return urnw::Widen(utf8); };
  return text;
}

}  // namespace

WalletPage::WalletPage(winrt::URnetwork::implementation::MainWindow& window)
    : w_(window),
      snackbar_(window.WalletInfo(), window.DispatcherQueue()),
      leaderboardSnackbar_(window.LeaderboardInfo(), window.DispatcherQueue()) {
  protocol_ = std::make_unique<ProtocolBoard>(window, alive_);
}

WalletPage::~WalletPage() {
  *alive_ = false;  // the controller's listener and the sheet's completions stop here
  if (walletValidateTimer_) walletValidateTimer_.Stop();
  if (chartTimer_) chartTimer_.Stop();
  if (connectFlow_.timer) connectFlow_.timer.Stop();
  if (rankingFlow_.timer) rankingFlow_.timer.Stop();
  if (consentFlow_.timer) consentFlow_.timer.Stop();
  if (top200Flow_.timer) top200Flow_.timer.Stop();
  if (keyReminderTimer_) keyReminderTimer_.Stop();
  if (ctfWinsTimer_) ctfWinsTimer_.Stop();
  // the claim outlives the window, with nothing of it on screen
  urnw::Top200Claim::Shared().SetShowing(urnw::Top200Claim::Viewer::Tile, false);
  urnw::Top200Claim::Shared().SetShowing(urnw::Top200Claim::Viewer::Screen, false);
  try {
    // the flow's changes reach no page after this one
    SetBittensorKeyFlowListener(nullptr);
    keySub_.reset();
    if (keyFlow_) keyFlow_->close();
  } catch (...) {
    // the sdk may already be gone at teardown
  }
  try {
    ClosePointsBoard();
  } catch (...) {
    // the host may already be gone at teardown; nothing left to close on
  }
  try {
    CloseProviderStatus(/*deviceAlive=*/true);
    Sdk().SetProviderOnlyStatusWanted(false);
  } catch (...) {
    // likewise
  }
}

// See the long note on the declaration (WalletPage.h): guarding the LOAD paths
// left every ACTION on this destination able to reach the api with no session.
bool WalletPage::CanCallApi() const {
  return !w_.previewUi() && Sdk().apiReady() && Sdk().IsLoggedIn();
}

bool WalletPage::CanClaim() const { return CanCallApi() && Sdk().hasDevice(); }

void WalletPage::RefuseNoSession() {
  urnw::LogWarn("earnings: refusing an api call - no session (preview={})", w_.previewUi());
  Notify(Loc("please_login_to_urnetwork"), InfoBarSeverity::Error);
}

// The bar the user can SEE: the leaderboard's lives in pane C beside its own
// ranking rows, the earnings pane's in pane A beside the form that raises it.
void WalletPage::Notify(hstring const& message, InfoBarSeverity severity) {
  if (w_.LeaderboardHost().Visibility() == Visibility::Visible) {
    leaderboardSnackbar_.Show(message, severity);
    return;
  }
  snackbar_.Show(message, severity);
}

uint32_t WalletPage::BeginFlow(Flow& flow, int timeoutMs, std::function<void()> onTimeout) {
  const uint32_t generation = ++flow.generation;
  if (!flow.timer) {
    flow.timer = w_.DispatcherQueue().CreateTimer();
    flow.timer.IsRepeating(false);
  }
  flow.timer.Stop();
  flow.timer.Interval(std::chrono::milliseconds(timeoutMs));
  // Bumping the generation is what makes the give-up final: the real answer,
  // whenever it turns up, no longer matches and is dropped.
  flow.timer.Tick([weak = w_.get_weak(), &flow, generation,
                   onTimeout = std::move(onTimeout)](auto const&, auto const&) {
    auto self = weak.get();
    if (!self || flow.generation != generation) return;
    ++flow.generation;
    urnw::LogError("earnings: a request never answered - giving up on it");
    onTimeout();
  });
  flow.timer.Start();
  return generation;
}

bool WalletPage::SettleFlow(Flow& flow, uint32_t generation) {
  if (flow.generation != generation) return false;  // timed out, or superseded
  if (flow.timer) flow.timer.Stop();
  return true;
}

void WalletPage::Initialize() {
  // debounce the manual-address validation while typing: each keystroke
  // restarts the window, and only the pause validates.
  walletValidateTimer_ = w_.DispatcherQueue().CreateTimer();
  walletValidateTimer_.Interval(std::chrono::milliseconds(300));
  walletValidateTimer_.IsRepeating(false);
  walletValidateTimer_.Tick([weak = w_.get_weak()](auto const&, auto const&) {
    if (auto self = weak.get()) self->wallet().ValidateWalletAddress();
  });
  InitializePointsBoard();
  // the Protocol board (LEADERTOP), and the tile's door to it
  protocol_->Initialize();
  {
    auto weak = w_.get_weak();
    auto alive = alive_;
    w_.Top200SeeBoardButton().Click([weak, alive](IInspectable const&, RoutedEventArgs const&) {
      if (!*alive) return;
      if (auto self = weak.get()) self->wallet().ShowProtocolBoard();
    });
    w_.Top200OpenClaimLink().Click([weak, alive](IInspectable const&, RoutedEventArgs const&) {
      if (!*alive) return;
      if (auto self = weak.get()) self->wallet().ShowTop200Claim();
    });
    // the claim's texts before the sdk's first answer, in the lines they fill
    auto loading = w_.Top200ClaimLoading().Children();
    loading.Append(kit::MakeSkeletonText(L"One tap claims a spot for your whole network", 13));
    loading.Append(kit::MakeSkeletonText(L"Registering costs a little TAO", 13));
  }

  // The statistics groups (connect/EXTENDER.md O5, O8): the charts and the bar,
  // their feed, and the clock that redraws them. The feed hops through the
  // dispatcher like every SdkHost push, and resolves the window only there.
  BuildCharts();
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().SetProviderThroughputHandler([queue, weak](urnw::ProviderThroughputSnapshot snapshot) {
    queue.TryEnqueue([weak, snapshot = std::move(snapshot)] {
      if (auto self = weak.get()) self->wallet().ApplyProviderThroughput(snapshot);
    });
  });
  // the provider-only device's provider status (P008, no session), read on the
  // api by SdkHost; applied on the UI thread like the controller's
  Sdk().SetProviderOnlyStatusHandler([queue, weak](urnw::ProviderOnlyStatus status) {
    queue.TryEnqueue([weak, status = std::move(status)] {
      if (auto self = weak.get()) self->wallet().ApplyProviderOnlyStatus(status);
    });
  });
  // ConnectPage's ~10 fps chart clock, started and stopped with the window's
  // presentation (SetPresentationActive)
  chartTimer_ = w_.DispatcherQueue().CreateTimer();
  chartTimer_.Interval(std::chrono::milliseconds(100));
  chartTimer_.Tick([weak](auto const&, auto const&) {
    if (auto self = weak.get()) self->wallet().OnChartTick();
  });
  // the provider status's Why? (P008), a disclosure row that starts collapsed
  w_.WalletProviderWhyButton().Click([weak](auto const&, auto const&) {
    if (auto self = weak.get()) self->wallet().ToggleProviderWhy();
  });
  // SN25 did not pay for this device's data: amber, as Why? tints what holds
  // the device back (the markup has no amber brush)
  w_.WalletProviderNotPaidText().Foreground(colors::MakeBrush(colors::kUrAmber));
  // Seed the read-only row, the running role and the provider gate from
  // SdkHost's caches, so a window built long after the session bootstrapped
  // paints what is known on its first frame. Cache reads only: no rpc, no mutex_.
  ResyncProviderStats();
  ApplyStatsSections(/*force=*/true);
}

void WalletPage::SetPresentationActive(bool active) {
  // the provider status polls only while the window presents (P008)
  presentationActive_ = active;
  ReconcileProviderStatus();
  ReconcileTop200Showing();
  // its changes are pushed only to a window that shows
  if (active) ReadTop200Claim();
  if (!chartTimer_) return;
  if (active) {
    if (!chartTimer_.IsRunning()) chartTimer_.Start();
  } else {
    chartTimer_.Stop();
  }
}

void WalletPage::SetSelected(bool selected) {
  if (selected_ == selected) return;
  selected_ = selected;
  ReconcileProviderStatus();
  ReconcileTop200Showing();
  // the Protocol board shows with the destination: back after a while, it
  // reloads from a fresh snapshot
  protocol_->SetShowing(selected && board_ == Board::Protocol &&
                        w_.LeaderboardHost().Visibility() == Visibility::Visible);
}

void WalletPage::OpenUrl(std::string const& url) {
  try {
    winrt::Windows::System::Launcher::LaunchUriAsync(winrt::Windows::Foundation::Uri(H(url)));
  } catch (...) {
    urnw::LogWarn("earnings: could not open {}", url);
  }
}

void WalletPage::ApplyStrings() {
  // the three pane headers, and a landmark name each
  w_.WalletPaneATitle().Text(Loc("earnings"));
  w_.WalletPaneCTitle().Text(Loc("earnings_network_pane_title"));
  namespace automation = winrt::Microsoft::UI::Xaml::Automation;
  automation::AutomationProperties::SetName(w_.WalletPaneA(), Loc("earnings"));
  automation::AutomationProperties::SetName(w_.WalletPaneB(), Loc("epoch_history"));
  automation::AutomationProperties::SetName(w_.WalletPaneC(), Loc("earnings_network_pane_title"));

  // the ledger pane's switch
  w_.HistoryTabItem().Text(Loc("epoch_history"));
  w_.LeaderboardTabItem().Text(Loc("leaderboard"));
  if (!w_.EarningsTableBar().SelectedItem()) {
    w_.EarningsTableBar().SelectedItem(w_.HistoryTabItem());
  }
  ApplyPointsBoardStrings();

  // pane A
  w_.PointsHeadlineLabel().Text(Loc("points_earned"));
  w_.BittensorWalletHeading().Text(Loc("bittensor_wallet"));
  w_.WalletConnectedNote().Text(Loc("wallet_connected_to_protocol"));
  w_.ChangeWalletButton().Content(LocBox("earnings_change_wallet"));
  w_.DisconnectWalletButton().Content(LocBox("wallet_disconnect"));
  w_.WalletNotRetroactiveRun().Text(Loc("wallet_not_retroactive"));
  w_.WalletLearnMoreRun().Text(Loc("learn_more"));
  w_.ConnectWalletButton().Content(LocBox("connect_bittensor_wallet"));
  w_.EnterAddressManuallyButton().Content(LocBox("enter_address_manually"));
  w_.WalletAddressBox().PlaceholderText(Loc("earnings_address_placeholder"));
  automation::AutomationProperties::SetName(w_.WalletAddressBox(),
                                            Loc("earnings_address_placeholder"));
  w_.ConnectAddressButton().Content(LocBox("connect"));
  // The ledger header's fold overflow is icon-only: a glyph is not a name, so
  // it gets the name, and the same words as its tooltip. "Earnings actions" has
  // no store key - the Adv() fallback (PageContext.h) until it ships.
  const hstring earningsActions = Adv("adv_earnings_actions", L"Earnings actions");
  automation::AutomationProperties::SetName(w_.EarningsActionsButton(), earningsActions);
  ToolTipService::SetToolTip(w_.EarningsActionsButton(), winrt::box_value(earningsActions));
  // the fold host's header repeats pane C's title key: same content, one name
  w_.WalletPaneCFoldTitle().Text(Loc("earnings_network_pane_title"));
  w_.UnclaimedHeading().Text(Loc("unclaimed"));
  w_.ClaimButton().Content(LocBox("claim"));
  w_.SetColdkeyButton().Content(LocBox("set_coldkey"));
  w_.SnPayoutClaimButton().Content(LocBox("claim"));
  w_.SettlementV2Heading().Text(Loc("sn_ledger_title"));
  w_.SettlementV2ClaimButton().Content(LocBox("claim"));
  w_.PayoutConsentHeading().Text(Loc("sn_consent_title"));
  w_.Top200Heading().Text(Loc("top200"));
  w_.Top200Button().Content(LocBox("claim_your_spot"));
  w_.Top200OpenClaimLink().Content(LocBox("top200_claim_open"));
  w_.Top200SignButton().Content(LocBox("top200_sign_binding"));
  w_.Top200SeeBoardButton().Content(LocBox("earnings_top200_see_board"));
  w_.UpgradeButton().Content(LocBox("upgrade_with_stripe"));

  // pane C
  w_.NetworkReliabilityHeading().Text(Loc("site_app_network_reliability"));
  w_.WalletProvideModeLabel().Text(Loc("provide_mode"));
  w_.WalletProvideModeValue().Text(
      Loc(urnw::provide::LabelKeyFor(Sdk().StoredProvideControlMode())));
  // the idle reason's action (P008) and its line, in the language
  w_.WalletProvideReasonChange().Content(LocBox("change"));
  ApplyProvideReason();
  // the two statistics groups (connect/EXTENDER.md O8) and the read-only
  // extender row (N7), whose state line follows the language too
  w_.WalletExtenderStatsHeading().Text(Loc("extender_statistics"));
  w_.WalletProviderStatsHeading().Text(Loc("provider_statistics"));
  w_.WalletExtenderLabel().Text(Loc("extender"));
  ApplyExtenderProvideRow();
  // the Demand chart beside the provider plots and its Why? (P008); the
  // caption is also what a screen reader reads for the bars, which have no
  // automation peer
  w_.WalletProviderDemandTitle().Text(Loc("provider_status_demand"));
  w_.WalletProviderDemandCaption().Text(Loc("provider_status_histogram_title"));
  w_.WalletProviderDemandStart().Text(Loc("provider_status_histogram_start"));
  w_.WalletProviderDemandEnd().Text(Loc("provider_status_histogram_end"));
  w_.WalletProviderWhyLabel().Text(Loc("provider_status_why"));
  automation::AutomationProperties::SetName(w_.WalletProviderWhyButton(),
                                            Loc("provider_status_why"));
  // the SN25 data's label; its lines and figure follow the language through
  // ApplyProviderStatus, which the sections' repaint below runs
  w_.WalletUnpaidProvidedLabel().Text(Loc("unpaid_data_provided"));
  ApplyStatsSections(/*force=*/true);
  w_.LeaderboardRankLabel().Text(Loc("current_ranking"));
  w_.LeaderboardNetProvidedLabel().Text(Loc("net_provided"));
  w_.LeaderboardPublicLabel().Text(Loc("display_network_on_leaderboard"));
  w_.LeaderboardDescription().Text(Loc("leaderboard_description"));

  // Every panel starts in the state its fetch has not left yet. Without this
  // an unloaded destination is blank, which reads as "there is nothing" rather
  // than "nothing has been asked for".
  const hstring loading = Loc("loading");
  w_.AccountPointsStatusText().Text(loading);
  w_.WalletStatusText().Text(loading);
  w_.ClaimsStatusText().Text(loading);
  w_.ReliabilityStatusText().Text(loading);
  w_.HistoryStatusText().Text(loading);
  w_.HistoryStatusText().Visibility(Visibility::Visible);
  w_.LeaderboardStatusText().Text(loading);
  w_.LeaderboardStatusText().Visibility(Visibility::Visible);
  const hstring dash{L"-"};
  SetStatValue(w_.PointsHeadlineValue(), dash, false);
  SetStatValue(w_.UnclaimedValue(), dash, false);
  SetStatValue(w_.LeaderboardRankValue(), dash, false);
  SetStatValue(w_.LeaderboardNetProvidedValue(), dash, false);
  ShowManualPanel(manualPanelOpen_);
  // Not part of the Loading seeding above: the payout line, collapsed until the
  // coldkey is known, settlement v2's section and the payout consent beside
  // it. Their formatted text is in the language, though, so a strings change
  // redraws them.
  RebuildPayoutLine();
  RebuildV2Section();
  RebuildConsentPanel();
  // the one-tap key's banner, and its wallet card's note, in the language
  ApplyKeyBanner();
  ApplyKeyWalletCard();
}

// The ledger pane shows ONE table at a time; this is the switch in its header.
void WalletPage::OnEarningsTableChanged(SelectorBar const& bar,
                                        SelectorBarSelectionChangedEventArgs const&) {
  const bool leaderboard = bar.SelectedItem() == w_.LeaderboardTabItem();
  w_.HistoryHost().Visibility(leaderboard ? Visibility::Collapsed : Visibility::Visible);
  w_.LeaderboardHost().Visibility(leaderboard ? Visibility::Visible : Visibility::Collapsed);
  ApplyLedgerMeta();
  if (leaderboard && pointsBoardShowing_) EnsurePointsBoard();
  protocol_->SetShowing(leaderboard && board_ == Board::Protocol);
  // Selecting the tab shows the board: the first show in a session fetches it.
  LoadLeaderboardIfShowing();
  UpdatePointsIndicator();
}

// The board's one load gate: once per session (leaderboardLoaded_), only while
// signed in, and only while it is showing - its tab is the selected one, which
// is exactly when its host is visible. That becomes true two ways, and both ask
// here: the tab is selected (OnEarningsTableChanged), or a session starts with
// the tab still selected, since a sign-out does not change the selection. The
// second is this destination's own load, LoadWallet, which MainWindow runs on
// sign-in and on navigation. Asking only on the first left a re-sign-in with
// the tab selected on "Loading..." until the user switched tabs.
void WalletPage::LoadLeaderboardIfShowing() {
  if (leaderboardLoaded_ || !Sdk().IsLoggedIn()) return;
  if (w_.LeaderboardHost().Visibility() != Visibility::Visible) return;
  leaderboardLoaded_ = true;
  LoadLeaderboard();
}

// ---- loading ---------------------------------------------------------------

void WalletPage::LoadWallet() {
  if (!Sdk().IsLoggedIn()) return;  // the caller's guard is not the only one
  if (auto jwt = Sdk().ParsedJwt(); jwt && jwt->NetworkId) ownNetworkId_ = *jwt->NetworkId;
  // the one-tap key's flow first, so the consent read below feeds it; a key
  // comes back here after a sign-out, a crash or a reinstall
  OpenKeyFlow();
  LoadPoints();
  LoadReliability();
  LoadEpochs();
  LoadSnWallet();  // continues into LoadClaims/LoadGas/LoadV2Accounts once the coldkey is known
  // the Top 200 tile and the Protocol card: one answer (GET /sn/top/me)
  protocol_->LoadMe();
  LoadLeaderboardIfShowing();
  LoadConsentStatus();
  // what URnetwork's claim relay says of the network's settlement v2 balance
  LoadClaimStatus();
  // whether this client won a capture the flag slot (GET /sn/ctf/client)
  LoadCtfClient();
}

void WalletPage::RefreshAfterWalletChange() { LoadWallet(); }

void WalletPage::ResetForSignOut() {
  // Identity first: every one of these describes the account that just left.
  // ownNetworkId_ is the dangerous one - it is what marks the own row on both
  // boards, and the next LoadWallet re-derives it from the new jwt.
  ownNetworkId_.clear();
  // ...and leaderboardLoaded_ is why this method exists at all: nothing else
  // loads the board on this destination, so a guard left set would keep the
  // previous account's table and own rank on screen past the next sign-in.
  leaderboardLoaded_ = false;

  // The points board's own-account facts are read straight into the header
  // (RenderPointsHeader), so they clear ahead of the board's own reset.
  pointsPublic_ = false;
  emojiTag_.clear();
  // The controller was opened for this sign-in on its Api; ClosePointsBoard
  // closes it, drops every row, page and `me` it holds, and re-renders the
  // board empty.
  ClosePointsBoard();
  // The Protocol board's rows, card and tile were this account's: every answer
  // still out for it is dropped, and the tile hides.
  protocol_->ResetForSignOut();

  // Then the visible state, back to the seed ApplyStrings starts from
  // ("Loading..." with a dash figure): the state the fetch has not left yet,
  // which the next sign-in's loads replace panel by panel.
  const hstring loading = Loc("loading");
  const hstring dash{L"-"};

  leaderboardRank_ = 0;
  leaderboardCount_ = 0;
  rankingPublic_ = false;
  SetRankingToggle(false);  // the echo-guarded write, not the handler
  w_.LeaderboardRows().Children().Clear();
  w_.LeaderboardStatusText().Text(loading);
  w_.LeaderboardStatusText().Visibility(Visibility::Visible);
  SetStatValue(w_.LeaderboardRankValue(), dash, false);
  SetStatValue(w_.LeaderboardNetProvidedValue(), dash, false);

  // the points were that account's: its controller closes, and the next
  // sign-in's opens on its own Api
  CloseAccountPoints();
  accountPoints_ = {};
  w_.AccountPointsPanel().Children().Clear();
  w_.AccountPointsStatusText().Text(loading);
  w_.AccountPointsStatusText().Visibility(Visibility::Visible);
  SetStatValue(w_.PointsHeadlineValue(), dash, false);

  epochs_.clear();
  epochsState_ = Fetch::Loading;
  w_.HistoryStatusText().Text(loading);
  w_.HistoryStatusText().Visibility(Visibility::Visible);
  RebuildHistory();  // clears the rows; Loading draws nothing over the status line
  w_.PointsStatusText().Text(loading);
  w_.PointsStatusText().Visibility(Visibility::Visible);

  // The one-tap key's flow was this network's: it closes, with a Key screen
  // still up, and a phrase only in memory is let go. The key itself stays on
  // this device and comes back when this network signs in again. The relay's
  // answer was this network's too, and so were capture the flag's wins.
  CloseKeyFlow();
  ++claimStatusGeneration_;
  claimStatus_.reset();
  // no line, and no answer of a read from before shows
  ctfWins_.Reset();
  // and the wins are not read again after that account's claim
  ctfWinsAfterClaim_.Stop();
  if (ctfWinsTimer_) ctfWinsTimer_.Stop();
  // The claims in flight, v1's and v2's, were that account's: the page holds
  // them no more, so the next account's Claim is its own. Their events move
  // only their own progress, which a dialog still up from before shows to
  // its end.
  v1Claim_.Drop();
  v2Claim_.Drop();
  // No read of that account's claims, accounts or gas still out applies, and
  // the next account's Claim waits for its own reads (snpayout::ClaimReads);
  // its total is unknown until one answers.
  v1Reads_.Reset();
  claimsTotal_ = {};
  v2Reads_.Reset();
  gasReads_.Reset();
  RebuildClaimButton();
  RebuildPayoutLine();
  RebuildV2Section();

  // The payout consent is the network's that left: hidden until the next
  // account's read, and a read, a challenge or a submission still out for this
  // one is dropped when it answers (the bridge's own flow is answered by the
  // sign-out).
  consent_.reset();
  consentFetch_ = snconsent::Fetch::Idle;
  ++consentReadGeneration_;
  ++consentFlow_.generation;
  if (consentFlow_.timer) consentFlow_.timer.Stop();
  consentSigning_ = false;
  RebuildConsentPanel();

  // The Top 200 claim and a conversion were that network's: their sheets close,
  // and an approval still out in a wallet is dropped when it answers.
  if (top200ClaimSheet_) top200ClaimSheet_->CloseNow();
  if (convertSheet_) convertSheet_->CloseNow();
  ++top200Flow_.generation;
  if (top200Flow_.timer) top200Flow_.timer.Stop();
  top200WalletWaiting_ = hstring{};
  top200WalletFailure_ = hstring{};

  // What the wallet read said of that network's payout wallet: no Disconnect
  // wallet and no no-payout line until the next account's read.
  walletDisconnectable_ = false;
  walletNone_ = false;
  w_.DisconnectWalletButton().Visibility(Visibility::Collapsed);
  kit::SetTextOrCollapse(w_.WalletNoPayoutText(), hstring{});
}

void WalletPage::LoadPoints() {
  // the sdk's controller reads the points (the load, a reload and the retry)
  // and keeps the figures shown when a reload fails; ApplyPoints draws each
  // snapshot it reports
  OpenAccountPoints();
  if (accountPointsVc_) accountPointsVc_->refresh();
}

void WalletPage::OpenAccountPoints() {
  if (accountPointsVc_) return;  // open for this sign-in
  if (!Sdk().IsLoggedIn() || !Sdk().apiReady()) return;
  try {
    accountPointsVc_.emplace(Sdk().api().openAccountPointsViewController());
  } catch (std::exception const& e) {
    urnw::LogError("earnings: could not open the account points controller: {}", e.what());
    accountPointsVc_.reset();
    return;
  }
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  auto alive = alive_;
  // the SDK calls from its own thread; the snapshot is drawn on the UI thread
  accountPointsSub_.emplace(accountPointsVc_->addSnapshotListener(
      [queue, weak, alive](std::optional<urnet::AccountPointsSnapshot> snapshot) {
        if (!snapshot) return;
        queue.TryEnqueue([weak, alive, snapshot = std::move(*snapshot)] {
          if (!*alive) return;
          if (auto self = weak.get()) self->wallet().ApplyPoints(snapshot);
        });
      }));
  // the state now: the listener hears only the changes after it was added
  if (auto snapshot = accountPointsVc_->getSnapshot()) ApplyPoints(*snapshot);
}

void WalletPage::CloseAccountPoints() {
  accountPointsSub_.reset();  // unsubscribes
  if (accountPointsVc_) {
    try {
      accountPointsVc_->close();
    } catch (std::exception const& e) {
      urnw::LogWarn("earnings: closing the account points controller failed: {}", e.what());
    }
  }
  accountPointsVc_.reset();
}

void WalletPage::LoadReliability() {
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  w_.ReliabilityStatusText().Text(Loc("loading"));
  w_.ReliabilityStatusText().Visibility(Visibility::Visible);
  Sdk().api().getNetworkReliability(
      [queue, weak](std::optional<urnet::GetNetworkReliabilityResult> result,
                    std::optional<std::string> err) {
        std::string error = err ? *err : std::string();
        if (error.empty() && result && result->error) error = result->error->message;
        const bool ok = result && error.empty();
        std::optional<urnet::ReliabilityWindow> window;
        if (ok && result->reliability_window) window = *result->reliability_window;
        if (!ok) urnw::LogError("earnings: getNetworkReliability failed: {}", urnw::LogText(error));
        queue.TryEnqueue([weak, window, ok] {
          if (auto self = weak.get())
            self->wallet().ApplyReliability(window, ok ? Fetch::Ready : Fetch::Failed);
        });
      });
}

// GET /account/epochs: one row per finalized epoch, points and the network's
// share of the block.
void WalletPage::LoadEpochs() {
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  w_.HistoryStatusText().Text(Loc("loading"));
  w_.HistoryStatusText().Visibility(Visibility::Visible);
  Sdk().api().accountEpochs([queue, weak](std::optional<urnet::AccountEpochsResult> result,
                                          std::optional<std::string> err) {
    std::string error = err ? *err : std::string();
    if (error.empty() && result && result->error) error = result->error->message;
    const bool ok = result && error.empty();
    std::vector<EpochRow> rows;
    if (ok && result->epochs) {
      for (auto const& e : *result->epochs) {
        EpochRow row;
        row.epoch = e.epoch;
        row.startMillis = e.start_millis;
        row.endMillis = e.end_millis;
        row.points = e.points;
        row.shareBps = e.share_bps;
        row.amountRao = e.amount_rao;
        rows.push_back(row);
      }
    }
    if (!ok) urnw::LogError("earnings: accountEpochs failed: {}", urnw::LogText(error));
    queue.TryEnqueue([weak, rows = std::move(rows), ok] {
      if (auto self = weak.get())
        self->wallet().ApplyEpochs(rows, ok ? Fetch::Ready : Fetch::Failed);
    });
  });
}

// The coldkey attached to this provider. The device caches it (local state
// ".sn_wallet") and knows its own client id, so it is the first source; with
// no device session (before the first connect, or after Disconnect tore the
// DeviceRemote down) the account setting answers instead.
//
// Whether the wallet can be disconnected, and whether the network has a payout
// wallet at all, are the account's wallets with their payout consents (the
// sdk's SnGetWalletResult.Disconnectable and HasWallet), which only GET
// /sn/wallet answers: the account setting's read carries them, and with a
// device the cached copy is synced from that read once per load
// (Device.syncSnWallet), which also brings in a wallet that was changed or
// disconnected elsewhere.
void WalletPage::LoadSnWallet() {
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  w_.WalletStatusText().Text(Loc("loading"));
  // what a GET /sn/wallet answer says of the payout wallet (ApplyWalletPayout);
  // a throw must not leave the sdk's callback
  struct Payout {
    bool ok = false;
    bool disconnectable = false;
    bool hasWallet = false;
  };
  auto judge = [](std::optional<urnet::SnGetWalletResult> const& result, bool ok) {
    Payout payout{.ok = ok};
    if (!ok) return payout;
    try {
      payout.disconnectable = urnet::snWalletDisconnectable(result);
      payout.hasWallet = urnet::snWalletHasWallet(result);
    } catch (const std::exception& e) {
      urnw::LogError("earnings: the wallet read could not be judged: {}", e.what());
      payout.ok = false;
    }
    return payout;
  };
  if (Sdk().hasDevice()) {
    // the device's copy of the coldkey
    auto deviceWallet = []() -> std::optional<SnWalletInfo> {
      try {
        if (auto wallet = Sdk().device().getSnWallet()) {
          return SnWalletInfo{wallet->coldkey_ss58, wallet->client_id.value_or(std::string()),
                              wallet->set_at_millis};
        }
      } catch (const std::exception& e) {
        urnw::LogError("earnings: getSnWallet failed: {}", e.what());
      }
      return std::nullopt;
    };
    ApplySnWallet(deviceWallet(), Fetch::Ready);
    Sdk().device().syncSnWallet([queue, weak, judge, deviceWallet](
                                    std::optional<urnet::SnGetWalletResult> result,
                                    std::optional<std::string> err) {
      const bool ok = result && !err && !result->error;
      if (!ok) {
        urnw::LogError("earnings: syncSnWallet failed: {}",
                       urnw::LogText(err ? *err
                                         : (result && result->error ? result->error->message
                                                                    : std::string("no result"))));
      }
      const Payout payout = judge(result, ok);
      queue.TryEnqueue([weak, ok, payout, deviceWallet] {
        auto self = weak.get();
        if (!self) return;
        auto& page = self->wallet();
        // the synced copy, when it is not the coldkey the card shows
        if (ok && Sdk().hasDevice()) {
          const std::optional<SnWalletInfo> synced = deviceWallet();
          const bool same = synced.has_value() == page.snWallet_.has_value() &&
                            (!synced || synced->coldkeySs58 == page.snWallet_->coldkeySs58);
          if (!same) page.ApplySnWallet(synced, Fetch::Ready);
        }
        page.ApplyWalletPayout(payout.ok, payout.disconnectable, payout.hasWallet);
      });
    });
    return;
  }
  Sdk().api().snGetWallet([queue, weak, judge](std::optional<urnet::SnGetWalletResult> result,
                                               std::optional<std::string> err) {
    std::string error = err ? *err : std::string();
    if (error.empty() && result && result->error) error = result->error->message;
    const bool ok = result && error.empty();
    std::optional<SnWalletInfo> info;
    if (ok && result->wallet && !result->wallet->coldkey_ss58.empty()) {
      info = SnWalletInfo{result->wallet->coldkey_ss58,
                          result->wallet->client_id.value_or(std::string()),
                          result->wallet->set_at_millis};
    }
    if (!ok) urnw::LogError("earnings: snGetWallet failed: {}", urnw::LogText(error));
    const Payout payout = judge(result, ok);
    queue.TryEnqueue([weak, info, ok, payout] {
      if (auto self = weak.get()) {
        self->wallet().ApplySnWallet(info, ok ? Fetch::Ready : Fetch::Failed);
        self->wallet().ApplyWalletPayout(payout.ok, payout.disconnectable, payout.hasWallet);
      }
    });
  });
}

void WalletPage::ApplyWalletPayout(bool ok, bool disconnectable, bool hasWallet) {
  walletDisconnectable_ = ok && disconnectable;
  walletNone_ = ok && !hasWallet;
  ApplyKeyWalletCard();
}

// The vault, read by the SDK on this device: entitlements, leafClaimed and the
// published payout artifact, verified against the vault's root. Nothing from a
// URnetwork API. Each read is numbered as it starts (v1Reads_), so an older
// read's answer, which may be from before a claim's Done, never replaces a
// newer one's.
void WalletPage::LoadClaims() {
  if (!snWallet_) return;
  if (!Sdk().hasDevice()) {
    ApplyClaims(v1Reads_.Start(), {}, 0, Fetch::Failed, std::nullopt);
    return;
  }
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  w_.ClaimsStatusText().Text(Loc("loading"));
  w_.ClaimsStatusText().Visibility(Visibility::Visible);
  const uint32_t read = v1Reads_.Start();
  // the read out keeps the last known total, the sdk's rule (owner,
  // 2026-12-08, through the coordinator: no app blanks it during a re-read)
  claimsTotal_ = urnet::snClaimsTotalReadStarted(claimsTotal_).value_or(urnet::SnClaimsTotal{});
  Sdk().device().snClaims([queue, weak, read](std::optional<urnet::SnClaimsResult> result,
                                              std::optional<std::string> err) {
    std::optional<urnet::SnError> error;
    if (err) error = TransportError(*err);
    else if (result && result->error) error = result->error;
    else if (!result) error = TransportError("snClaims returned no result");
    const bool ok = !error.has_value();
    std::vector<EpochClaim> claims;
    int64_t total = 0;
    std::optional<snpayout::EpochSchedule> schedule;
    if (ok) {
      total = result->total_claimable_rao;
      if (result->schedule) {
        snpayout::EpochSchedule s;
        s.epoch = result->schedule->epoch;
        s.endMillis = result->schedule->end_millis;
        s.claimOpenMillis = result->schedule->claim_open_millis;
        s.expiryMillis = result->schedule->expiry_millis;
        s.epochBlocks = result->schedule->epoch_blocks;
        schedule = s;
      }
      if (result->claims) {
        for (auto const& c : *result->claims) {
          EpochClaim claim;
          claim.epoch = c.epoch;
          claim.shareBps = c.share_bps;
          claim.amountRao = c.amount_rao;
          claim.status = c.status;
          claim.claimOpenBlock = c.claim_open_block;
          claim.expiryBlock = c.expiry_block;
          claim.txHash = c.tx_hash.value_or(std::string());
          claim.message = c.message.value_or(std::string());
          claims.push_back(std::move(claim));
        }
      }
    }
    if (!ok) {
      urnw::LogError("earnings: snClaims failed: {} {}", error->code.value_or(std::string()),
                     urnw::LogText(error->message));
    }
    queue.TryEnqueue([weak, read, claims = std::move(claims), total, ok, error, schedule] {
      if (auto self = weak.get())
        self->wallet().ApplyClaims(read, claims, total, ok ? Fetch::Ready : Fetch::Failed, error,
                                   schedule);
    });
  });
}

void WalletPage::EnsureChainSettings(std::function<void()> then) {
  if (!Sdk().hasDevice()) {
    then();
    return;
  }
  bool configured = chainSynced_;
  if (!configured) {
    try {
      if (auto settings = Sdk().device().getSnChainSettings()) {
        configured = !settings->vault_address.empty() &&
                     !settings->coordinator_address.empty() && !settings->no_id.empty();
      }
    } catch (const std::exception& e) {
      urnw::LogWarn("earnings: getSnChainSettings failed: {}", e.what());
    }
  }
  if (configured) {
    chainSynced_ = true;
    then();
    return;
  }
  // GET /sn/epoch through the device: it stores the vault, coordinator,
  // operator id, netuid and rpc url it answers with. A failure still runs
  // `then`, so the tile shows the SDK's chain_not_configured reason rather
  // than "Loading" forever.
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().device().syncSnChainSettings(
      [queue, weak, then](std::optional<urnet::SnEpochResult> result,
                          std::optional<std::string> err) {
        const bool ok = result && !err;
        if (!ok) {
          urnw::LogError("earnings: syncSnChainSettings failed{}",
                         err ? (": " + urnw::LogText(*err)) : std::string());
        }
        queue.TryEnqueue([weak, then, ok] {
          if (auto self = weak.get()) {
            if (ok) self->wallet().chainSynced_ = true;
            then();
          }
        });
      });
}

// The SDK-held gas key (created on first use, never exported) and its TAO
// balance on the subtensor EVM. The key and each balance read are numbered as
// they start (gasReads_), so an older read's balance never replaces a newer
// one's.
void WalletPage::LoadGas() {
  if (!snWallet_ || !Sdk().hasDevice()) {
    ApplyGas(gasReads_.Start(), std::nullopt);
    return;
  }
  GasKeyInfo info;
  try {
    if (auto key = Sdk().device().getSnGasKey()) {
      info.address = key->address;
      info.mirrorSs58 = key->mirror_ss58;
    }
  } catch (const std::exception& e) {
    urnw::LogError("earnings: getSnGasKey failed: {}", e.what());
  }
  if (info.address.empty()) {
    ApplyGas(gasReads_.Start(), std::nullopt);
    return;
  }
  ApplyGas(gasReads_.Start(), info);  // the address first; the balance follows
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  const uint32_t read = gasReads_.Start();
  Sdk().device().snGasBalance([queue, weak, read, info](std::optional<urnet::SnGasBalanceResult> result,
                                                        std::optional<std::string> err) mutable {
    std::string error = err ? *err : std::string();
    if (error.empty() && result && result->error) error = result->error->message;
    if (result && error.empty()) {
      info.tao = result->tao;
    } else {
      urnw::LogError("earnings: snGasBalance failed: {}", urnw::LogText(error));
    }
    queue.TryEnqueue([weak, read, info] {
      if (auto self = weak.get()) self->wallet().ApplyGas(read, info);
    });
  });
}

// The coldkey's settlement v2 accounts, one per pool, read by the SDK on this
// device from the operator's ledger (GET /sn/ledger/account, partial=true). A
// failed read, and an answer without its list (the SDK answers [] for none),
// leave the balances unavailable, never zero. A pool the ledger could not read
// just now (capture the flag's or the provider pool's) comes back in the
// answer's unavailable pools, and only that pool is unavailable. Each read is
// numbered as it starts (v2Reads_), so an older read's answer, which may be
// from before a claim's Done, never replaces a newer one's.
void WalletPage::LoadV2Accounts() {
  if (!snWallet_) return;
  if (!Sdk().hasDevice()) {
    ApplyV2Accounts(v2Reads_.Start(), snpayout::LedgerFetch::NoDevice, {}, {});
    return;
  }
  v2Fetch_ = snpayout::LedgerFetch::Loading;
  RebuildV2Section();
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  const uint32_t read = v2Reads_.Start();
  Sdk().device().snLedgerAccounts([queue, weak, read](std::optional<urnet::SnLedgerAccountsResult> result,
                                                      std::optional<std::string> err) {
    std::optional<urnet::SnError> error;
    if (err) error = TransportError(*err);
    else if (result && result->error) error = result->error;
    else if (!result || !result->accounts)
      error = TransportError("snLedgerAccounts returned no accounts");
    const bool ok = !error.has_value();
    std::vector<snpayout::LedgerAccount> accounts;
    std::vector<snpayout::UnavailablePool> unavailable;
    if (ok) {
      for (auto const& account : *result->accounts) {
        accounts.push_back(snpayout::LedgerAccountFrom(account));
      }
      unavailable = snpayout::UnavailablePoolsFrom(result->unavailable_pools);
    }
    if (!ok) {
      urnw::LogError("earnings: snLedgerAccounts failed: {} {}",
                     error->code.value_or(std::string()), urnw::LogText(error->message));
    } else if (!unavailable.empty()) {
      urnw::LogWarn("earnings: snLedgerAccounts left out {} unavailable pool(s)", unavailable.size());
    }
    queue.TryEnqueue([weak, read, accounts = std::move(accounts), unavailable = std::move(unavailable), ok] {
      if (auto self = weak.get())
        self->wallet().ApplyV2Accounts(
            read, ok ? snpayout::LedgerFetch::Ready : snpayout::LedgerFetch::Failed, accounts, unavailable);
    });
  });
}

// The capture the flag slots won and not claimed yet: the SDK reads GET
// /sn/ctf/client with the session's network credential (the network's wins,
// as ur.io reads them), else the device's client token, and no answer of it
// signs anyone out. Each of its UnclaimedWins is a line
// (snpayout::CtfWinsReadFrom), newest first. An answer with an error, or no
// answer, is a read that failed: it keeps the lines of the last good read and
// never blanks them, nor says there was no win (every app, 2026-11-12). Each
// read starts when asked, and the lines show the newest read's good answer
// (snpayout::CtfWinsLines), whatever order the answers land in. An answer for
// this client alone (the SDK's read with the client token after the network
// credential's failed, or a server before the network answer) never replaces
// a network answer's lines (owner, 2026-11-12).
void WalletPage::LoadCtfClient() {
  if (!CanCallApi() || !Sdk().hasDevice()) return;
  const uint32_t read = ctfWins_.Start();
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().device().snCtfClient([queue, weak, read](std::optional<urnet::SnCtfClientResult> result,
                                                 std::optional<std::string> err) {
    // none for a read that failed
    std::optional<std::vector<snpayout::CtfWin>> wins;
    snpayout::CtfAnswer answer = snpayout::CtfAnswer::Network;
    if (err) {
      urnw::LogWarn("earnings: snCtfClient failed: {}", urnw::LogText(*err));
    } else if (result && result->error) {
      urnw::LogWarn("earnings: snCtfClient failed: {}", urnw::LogText(result->error->message));
    } else if (result) {
      wins = snpayout::CtfWinsReadFrom(*result);
      answer = snpayout::CtfAnswerOf(*result);
    }
    queue.TryEnqueue([weak, read, wins = std::move(wins), answer] {
      if (auto self = weak.get()) self->wallet().ApplyCtfClient(read, wins, answer);
    });
  });
}

void WalletPage::ApplyCtfClient(uint32_t read, std::optional<std::vector<snpayout::CtfWin>> wins,
                                snpayout::CtfAnswer answer) {
  // a read that failed keeps the last good read's lines, a client answer
  // keeps a network answer's, and the answer of a read older than the one the
  // lines show, or from before a sign-out, is dropped (snpayout::CtfWinsLines)
  if (!ctfWins_.Apply(read, std::move(wins), answer)) return;
  RebuildV2Section();
}

// The SDK's Done comes once the claim is in a block, but the server says a win
// is claimed only once vault2's claimed at the finalized head covers the claim,
// so the read at Done can still list a win the claim paid. After a claim that
// paid an account the wins are read again 30 s, 60 s and 120 s after Done
// (snpayout::CtfWinsReadsAfterClaim, every app's schedule), each read
// replacing the lines. The next paying claim's Done starts them over, and one
// that paid nothing leaves them be. They run while the page lives, with
// Earnings off screen too; a sign-out stops them (ResetForSignOut), and so
// does the page's end. `session` is the one the claim started in: a Done that
// lands after a sign-out starts no reads for the next account.
void WalletPage::ReadCtfWinsAfterClaim(bool paid, uint32_t session) {
  if (const auto wait = ctfWinsAfterClaim_.Done(paid, session)) ArmCtfWinsTimer(*wait);
}

// A timer for each wait, whose tick hands the wait's token back: the tick of
// one replaced since (a later paying claim's Done, a sign-out), if it was on
// its way already, reads nothing (CtfWinsReadsAfterClaim::Tick).
void WalletPage::ArmCtfWinsTimer(snpayout::CtfWinsReadsAfterClaim::Wait wait) {
  if (ctfWinsTimer_) ctfWinsTimer_.Stop();
  ctfWinsTimer_ = w_.DispatcherQueue().CreateTimer();
  ctfWinsTimer_.IsRepeating(false);
  ctfWinsTimer_.Interval(wait.wait);
  ctfWinsTimer_.Tick([weak = w_.get_weak(), alive = alive_, token = wait.token](auto const&, auto const&) {
    if (!*alive) return;
    if (auto self = weak.get()) self->wallet().OnCtfWinsTimer(token);
  });
  ctfWinsTimer_.Start();
}

void WalletPage::OnCtfWinsTimer(uint32_t token) {
  // none once the reads are over, a sign-out stopped them, or a later wait
  // replaced this one
  const snpayout::CtfWinsReadsAfterClaim::Step step = ctfWinsAfterClaim_.Tick(token);
  if (!step.read) return;
  LoadCtfClient();
  if (step.next) ArmCtfWinsTimer(*step.next);
}

// ---- points --------------------------------------------------------------

void WalletPage::ApplyPoints(urnet::AccountPointsSnapshot const& snapshot) {
  accountPoints_ = snapshot;
  // the sdk's load state: loaded keeps the figures through a reload and a
  // failed one; only a failure with nothing shown says so, and only the first
  // load shows "Loading..."
  if (snapshot.load_state != urnet::AccountPointsLoadLoaded) {
    const bool failed = snapshot.load_state == urnet::AccountPointsLoadFailed;
    w_.AccountPointsStatusText().Text(Loc(failed ? "something_went_wrong" : "loading"));
    w_.AccountPointsStatusText().Visibility(Visibility::Visible);
    SetStatValue(w_.PointsHeadlineValue(), L"-", false);
    w_.AccountPointsPanel().Children().Clear();
    return;
  }
  w_.AccountPointsStatusText().Visibility(Visibility::Collapsed);
  SetStatValue(w_.PointsHeadlineValue(), hstring{FormatPointsValue(accountPoints_.net)}, true);
  // Lime is the earnings accent, and this is the page's headline figure. It
  // must be set here, not in markup: SetStatValue rewrites Foreground on every
  // call, and the leaderboard tiles share that helper and stay off-white.
  w_.PointsHeadlineValue().Foreground(colors::AccentBrush());
  RebuildPointsRows();
}

// The breakdown as rows on the pane's grid: providing, referral, reliability,
// and the Seeker 2x whenever the points carry a multiplier (payout_multiplier).
// That is read from the points alone, never a wallet lookup: Seeker
// verification lives only in the Android Solana dApp Store build.
void WalletPage::RebuildPointsRows() {
  auto panel = w_.AccountPointsPanel();
  panel.Children().Clear();
  auto add = [&panel](hstring const& key, double value) {
    auto row = kit::MakePaneKeyValueRow(key, hstring{FormatPointsValue(value)});
    panel.Children().Append(row.root);
  };
  add(Loc("providing"), accountPoints_.payout);
  add(Loc("referral"), accountPoints_.linked_account);
  add(Loc("reliability"), accountPoints_.reliability);
  if (accountPoints_.multiplier > 0) {
    auto row = kit::MakePaneKeyValueRow(
        Loc("seeker_token_verified"),
        hstring{urnw::Format("plus_amount", FormatPointsValue(accountPoints_.multiplier))});
    row.value.Foreground(colors::MakeBrush(colors::kUrGreen));
    panel.Children().Append(row.root);
  }
}

// ---- the coldkey -----------------------------------------------------------

void WalletPage::ApplySnWallet(std::optional<SnWalletInfo> wallet, Fetch state) {
  snWallet_ = std::move(wallet);
  walletState_ = state;
  const bool connected = snWallet_.has_value();

  if (state == Fetch::Failed && !connected) {
    w_.WalletStatusText().Text(Loc("something_went_wrong"));
    w_.WalletStatusText().Visibility(Visibility::Visible);
  } else {
    kit::SetTextOrCollapse(w_.WalletStatusText(),
                           connected ? hstring{ShortAddress(snWallet_->coldkeySs58)} : hstring{});
  }
  w_.WalletConnectedPanel().Visibility(connected ? Visibility::Visible : Visibility::Collapsed);
  w_.WalletDisconnectedPanel().Visibility(connected ? Visibility::Collapsed : Visibility::Visible);
  if (connected) {
    w_.WalletAddressText().Text(hstring{urnw::Widen(snWallet_->coldkeySs58)});
    w_.ManualAddressPanel().Visibility(Visibility::Collapsed);
  }

  // THE SUBNET LAYER: the unclaimed tile exists only once a coldkey is
  // attached, and the history's alpha column with it. Not retroactive: earlier
  // epochs stay points only.
  w_.UnclaimedPanel().Visibility(connected ? Visibility::Visible : Visibility::Collapsed);
  if (!connected) {
    claims_.clear();
    claimsTotal_ = {};
    schedule_.reset();
    gas_.reset();
    v2Fetch_ = snpayout::LedgerFetch::Loading;
    v2Accounts_.clear();
    v2Unavailable_.clear();
    // no read out for a coldkey puts its claims, accounts or gas back
    v1Reads_.Reset();
    v2Reads_.Reset();
    gasReads_.Reset();
  }
  RebuildHistory();
  RebuildPayoutLine();
  RebuildV2Section();
  // with no wallet read, the key on this device in place of Connect
  ApplyKeyWalletCard();
  ApplyClaimDisclaimers();
  if (connected && !w_.previewUi()) {
    EnsureChainSettings([weak = w_.get_weak()] {
      if (auto self = weak.get()) {
        self->wallet().LoadClaims();
        self->wallet().LoadGas();
        self->wallet().LoadV2Accounts();
      }
    });
  }
}

void WalletPage::SetConnectingWallet(bool connecting) {
  connectingWallet_ = connecting;
  w_.ConnectWalletButton().IsEnabled(!connecting);
  w_.ChangeWalletButton().IsEnabled(!connecting);
  w_.DisconnectWalletButton().IsEnabled(!connecting);
  w_.ConnectAddressButton().IsEnabled(!connecting && manualAddressOk_);
  // "Waiting" is a state the user must be able to SEE: the browser is open
  // and the app is waiting for it to come back.
  kit::SetTextOrCollapse(w_.WalletConnectStatusText(),
                         connecting ? Loc("opening_wallet_in_browser") : hstring{});
  RebuildConsentPanel();  // its button waits for the connect too
}

// Both doors lead here. `pinnedAddress` is the pasted address (the challenge
// is fetched for it and the wallet has to sign with it), or empty for the
// wallet's own pick. The user picks the wallet first, and every wallet continues
// in the browser.
void WalletPage::StartWalletConnect(std::string const& pinnedAddress) {
  if (connectingWallet_ || w_.sheetOpen()) return;
  // Before the browser opens, not after: with no session this ends in a
  // server write, and it opens a BROWSER on the way there.
  if (!CanCallApi()) {
    RefuseNoSession();
    return;
  }
  auto weak = w_.get_weak();
  ChooseBittensorWallet(w_.get_strong(), [weak, pinnedAddress](std::string walletId) {
    auto self = weak.get();
    if (!self || walletId.empty()) return;
    self->wallet().ConnectWithWallet(walletId, pinnedAddress);
  });
}

void WalletPage::ConnectWithWallet(std::string const& walletId, std::string const& pinnedAddress) {
  if (connectingWallet_) return;
  SetConnectingWallet(true);
  // Talisman and TAO.com ask for the extension's approval, WalletConnect for a scan
  const std::string browserHint = bittensor::BrowserHintKey(walletId);
  if (browserHint == "bittensor_continue_in_browser") {
    kit::SetTextOrCollapse(
        w_.WalletConnectStatusText(),
        winrt::hstring{urnw::Format("bittensor_continue_in_browser",
                                    Widen(urnet::bittensorWalletDisplayName(walletId)))});
  } else if (!browserHint.empty()) {
    kit::SetTextOrCollapse(w_.WalletConnectStatusText(), Loc(browserHint));
  }

  // WalletConnect has no timeout, and its on_error only fires when the deep
  // link comes BACK carrying an error. A closed browser tab produces nothing
  // at all - so the watchdog is what re-enables the buttons.
  const uint32_t generation =
      BeginFlow(connectFlow_, kBridgeTimeoutMs, [weak = w_.get_weak()] {
        if (auto self = weak.get()) {
          self->wallet().SetConnectingWallet(false);
          self->wallet().Notify(Loc("wallet_connect_failed"), InfoBarSeverity::Error);
        }
      });

  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().SignWithBittensorWallet(
      walletId, pinnedAddress, std::string(kConnectPurpose),
      [queue, weak, generation, pinnedAddress](bool ok, std::string address,
                                               std::string signature, std::string message,
                                               std::string error) {
        // on whichever thread delivered the deep link
        queue.TryEnqueue([weak, generation, ok, address, signature, message, error,
                          pinnedAddress] {
          if (auto self = weak.get()) {
            self->wallet().ApplyWalletSigned(generation, ok, address, signature, message, error,
                                             pinnedAddress);
          }
        });
      });
}

void WalletPage::OnConnectWallet(IInspectable const&, RoutedEventArgs const&) {
  StartWalletConnect(std::string());
}

void WalletPage::OnChangeWallet(IInspectable const&, RoutedEventArgs const&) {
  StartWalletConnect(std::string());
}

// Disconnect wallet: the sheet sends both requests and says why it could not
// (WalletDisconnectSheet). Once the wallet is gone, or the server had none to
// disconnect, the card reads the wallet again (ApplyDisconnectOutcome); a
// disconnect that answered after the dialog closed does the same then (owner
// decision 8).
winrt::fire_and_forget WalletPage::OnDisconnectWallet(IInspectable const&,
                                                      RoutedEventArgs const&) {
  if (connectingWallet_ || w_.sheetOpen()) co_return;
  if (!CanCallApi()) {
    RefuseNoSession();
    co_return;
  }
  auto self = w_.get_strong();
  auto alive = alive_;
  self->SetSheetOpen(true);
  try {
    disconnectSheet_ = urnw::WalletDisconnectSheet::Create(
        self->Content().XamlRoot(), Sdk(),
        [weak = w_.get_weak(), alive](urnw::WalletDisconnectSheet::Outcome outcome) {
          if (!*alive) return;
          if (auto window = weak.get()) window->wallet().ApplyDisconnectOutcome(outcome);
        });
    co_await self->wallet().disconnectSheet_->Dialog().ShowAsync();
  } catch (winrt::hresult_error const& e) {
    urnw::LogError("earnings: the wallet disconnect sheet failed to open: {}",
                   urnw::Narrow(std::wstring{e.message()}));
  } catch (...) {
    urnw::LogError("earnings: the wallet disconnect sheet failed to open");
  }
  self->SetSheetOpen(false);
  if (!*alive) co_return;
  auto& page = self->wallet();
  const auto outcome = page.disconnectSheet_ ? page.disconnectSheet_->Result()
                                             : urnw::WalletDisconnectSheet::Outcome::None;
  page.disconnectSheet_.reset();
  page.ApplyDisconnectOutcome(outcome);
}

// The wallet is gone, or the server had none to disconnect: the card reads
// the wallet again, with the device's copy of the coldkey let go first so the
// card does not draw a wallet that is gone while the read is out; the sync of
// that read brings back any wallet that stays.
void WalletPage::ApplyDisconnectOutcome(urnw::WalletDisconnectSheet::Outcome outcome) {
  if (outcome == urnw::WalletDisconnectSheet::Outcome::None) return;
  if (outcome == urnw::WalletDisconnectSheet::Outcome::Disconnected) {
    Notify(Loc("wallet_disconnected"), InfoBarSeverity::Success);
  }
  if (Sdk().hasDevice()) {
    try {
      Sdk().device().clearSnWalletCache();
    } catch (const std::exception& e) {
      urnw::LogError("earnings: clearSnWalletCache failed: {}", e.what());
    }
  }
  LoadSnWallet();
}

// The signature is back. The address is validated BEFORE anything is sent to
// the account: a syntax failure is rejected outright, a banned address is
// blocked and goes nowhere, an address with no chain activity is allowed with
// a warning (the pasted path already showed it while typing).
void WalletPage::ApplyWalletSigned(uint32_t generation, bool ok, std::string const& address,
                                   std::string const& signature, std::string const& message,
                                   std::string const& error, std::string const& expectedAddress) {
  if (connectFlow_.generation != generation) {
    urnw::LogWarn("earnings: dropping a wallet signature for an abandoned request (ok={})", ok);
    return;
  }
  if (!ok) {
    SettleFlow(connectFlow_, generation);
    SetConnectingWallet(false);
    if (bridge::IsSuperseded(error)) {
      // the user started another wallet flow (adding a sign-in method in
      // Settings, for one): this attempt ended by their choice, and the block
      // is simply ready again
      urnw::LogInfo("earnings: the Bittensor wallet connect was superseded ({})",
                    urnw::LogText(error));
      return;
    }
    urnw::LogError("earnings: wallet signature failed: {}", urnw::LogText(error));
    Notify(error.empty() ? Loc("wallet_connect_failed") : H(error), InfoBarSeverity::Error);
    return;
  }
  if (!expectedAddress.empty() && address != expectedAddress) {
    SettleFlow(connectFlow_, generation);
    SetConnectingWallet(false);
    Notify(Loc("earnings_wallet_mismatch"), InfoBarSeverity::Error);
    return;
  }
  if (!urnet::validateSs58(address)) {
    SettleFlow(connectFlow_, generation);
    SetConnectingWallet(false);
    Notify(Loc("invalid_ss58_address"), InfoBarSeverity::Error);
    return;
  }
  // The device validates the address itself before anything is sent (a
  // banned address goes nowhere; a never-seen one comes back as a warning),
  // and the pasted address was already checked while typing. Only the api
  // fallback needs the check here.
  const bool manualChecked =
      !expectedAddress.empty() && manualAddressOk_ && expectedAddress == manualAddress_;
  if (Sdk().hasDevice() || manualChecked) {
    SubmitWalletConnect(generation, address, signature, message);
    return;
  }
  kit::SetTextOrCollapse(w_.WalletConnectStatusText(), Loc("checking_wallet_address"));
  auto weak = w_.get_weak();
  ValidateAddressRemote(
      address, [weak, generation, address, signature, message](std::optional<AddressVerdict> v) {
        auto self = weak.get();
        if (!self) return;
        auto& page = self->wallet();
        if (page.connectFlow_.generation != generation) return;
        if (!v) {
          page.SettleFlow(page.connectFlow_, generation);
          page.SetConnectingWallet(false);
          page.Notify(Loc("something_went_wrong"), InfoBarSeverity::Error);
          return;
        }
        if (v->banned) {
          page.SettleFlow(page.connectFlow_, generation);
          page.SetConnectingWallet(false);
          page.Notify(Loc("wallet_blocked"), InfoBarSeverity::Error);
          return;
        }
        if (!v->validSyntax) {
          page.SettleFlow(page.connectFlow_, generation);
          page.SetConnectingWallet(false);
          page.Notify(Loc("invalid_ss58_address"), InfoBarSeverity::Error);
          return;
        }
        if (!v->existsOnChain) {
          page.Notify(Loc("wallet_looks_new_warning"), InfoBarSeverity::Warning);
        }
        page.SubmitWalletConnect(generation, address, signature, message);
      });
}

// Attach the signed coldkey to THIS device's provider (Device.connectSnWallet,
// which knows its client id and caches the answer), or to the account when
// there is no device session to route through.
void WalletPage::SubmitWalletConnect(uint32_t generation, std::string const& address,
                                     std::string const& signature, std::string const& message) {
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  // the bridge round trip is over; from here it is one api call
  BeginFlow(connectFlow_, kApiTimeoutMs, [weak] {
    if (auto self = weak.get()) {
      self->wallet().SetConnectingWallet(false);
      self->wallet().Notify(Loc("wallet_connect_failed"), InfoBarSeverity::Error);
    }
  });
  const uint32_t submitGeneration = connectFlow_.generation;
  (void)generation;

  auto deliver = [queue, weak, submitGeneration](std::optional<urnet::SnError> error,
                                                 std::string warning) {
    queue.TryEnqueue([weak, submitGeneration, error, warning] {
      if (auto self = weak.get()) {
        self->wallet().ApplyWalletConnectResult(submitGeneration, !error.has_value(), error,
                                                warning);
      }
    });
  };

  if (Sdk().hasDevice()) {
    Sdk().device().connectSnWallet(
        address, signature, message,
        [deliver](std::optional<urnet::SnConnectWalletResult> result,
                  std::optional<std::string> err) {
          std::optional<urnet::SnError> error;
          if (err) error = TransportError(*err);
          else if (result && result->error) error = result->error;
          else if (!result) error = TransportError("connectSnWallet returned no result");
          if (error) {
            urnw::LogError("earnings: connectSnWallet failed: {} {}",
                           error->code.value_or(std::string()), urnw::LogText(error->message));
          }
          deliver(error, (result && !error) ? result->warning.value_or(std::string())
                                            : std::string());
        });
    return;
  }
  urnet::SnSetWalletArgs args;
  args.coldkey_ss58 = address;
  args.signature = signature;
  args.message = message;
  Sdk().api().snSetWallet(args, [deliver](std::optional<urnet::SnSetWalletResult> result,
                                          std::optional<std::string> err) {
    std::optional<urnet::SnError> error;
    if (err) error = TransportError(*err);
    else if (result && result->error) error = SetWalletError(*result->error);
    else if (!result) error = TransportError("snSetWallet returned no result");
    if (error) {
      urnw::LogError("earnings: snSetWallet failed: {} {}", error->code.value_or(std::string()),
                     urnw::LogText(error->message));
    }
    deliver(error, std::string());
  });
}

void WalletPage::ApplyWalletConnectResult(uint32_t generation, bool ok,
                                          std::optional<urnet::SnError> const& error,
                                          std::string const& warning) {
  if (!SettleFlow(connectFlow_, generation)) {
    urnw::LogWarn("earnings: dropping a connect result for an abandoned request (ok={})", ok);
    return;
  }
  SetConnectingWallet(false);
  if (!ok) {
    Notify(error ? SnErrorText(error) : Loc("wallet_connect_failed"), InfoBarSeverity::Error);
    return;
  }
  // The SDK's warning is a store key (wallet_looks_new_warning): the wallet is
  // connected, and the one thing worth saying is the warning.
  if (!warning.empty()) {
    const std::wstring text = urnw::Localized(warning);
    Notify(text == urnw::Widen(warning) ? Loc("wallet_connected") : hstring{text},
           InfoBarSeverity::Warning);
  } else {
    Notify(Loc("wallet_connected"), InfoBarSeverity::Success);
  }
  w_.WalletAddressBox().Text(L"");  // clears the verdict through OnWalletAddressChanged
  ShowManualPanel(false);
  LoadSnWallet();  // the coldkey, then the claims, the gas key and the v2 accounts behind it
}

// ---- the manual address (still signed) --------------------------------------

void WalletPage::ShowManualPanel(bool show) {
  manualPanelOpen_ = show;
  w_.ManualAddressPanel().Visibility(show ? Visibility::Visible : Visibility::Collapsed);
}

void WalletPage::OnEnterAddressManually(IInspectable const&, RoutedEventArgs const&) {
  ShowManualPanel(!manualPanelOpen_);
  if (manualPanelOpen_) w_.WalletAddressBox().Focus(FocusState::Programmatic);
}

void WalletPage::OnWalletAddressChanged(IInspectable const&, TextChangedEventArgs const&) {
  manualAddressOk_ = false;
  manualAddress_.clear();
  ++walletValidateGeneration_;  // drop any validation still in flight
  w_.ConnectAddressButton().IsEnabled(false);
  w_.WalletAddressVerdictText().Text(L"");
  w_.WalletAddressVerdictText().Foreground(colors::MutedBrush());
  if (walletValidateTimer_) {
    walletValidateTimer_.Stop();  // restart the debounce window on every keystroke
    walletValidateTimer_.Start();
  }
}

// Syntax first, locally, through the SDK's own ss58 check: a typo never
// reaches the network. Then the unauthenticated validate call.
void WalletPage::ValidateWalletAddress() {
  const std::string address =
      TrimWhitespace(urnw::Narrow(w_.WalletAddressBox().Text().c_str()));
  if (address.empty()) return;
  const uint32_t generation = ++walletValidateGeneration_;
  if (!urnet::validateSs58(address)) {
    w_.WalletAddressVerdictText().Text(Loc("invalid_ss58_address"));
    w_.WalletAddressVerdictText().Foreground(colors::DangerBrush());
    return;
  }
  // The validate call needs no token, but --preview-ui asks the network for
  // nothing and a build with no api has nothing to ask.
  if (w_.previewUi() || !Sdk().apiReady()) return;
  w_.WalletAddressVerdictText().Text(Loc("checking_wallet_address"));
  w_.WalletAddressVerdictText().Foreground(colors::MutedBrush());
  auto weak = w_.get_weak();
  ValidateAddressRemote(address, [weak, generation, address](std::optional<AddressVerdict> v) {
    if (auto self = weak.get()) {
      self->wallet().manualAddress_ = address;
      self->wallet().ApplyManualVerdict(generation, v);
    }
  });
}

void WalletPage::ValidateAddressRemote(std::string const& address,
                                       std::function<void(std::optional<AddressVerdict>)> done) {
  auto queue = w_.DispatcherQueue();
  Sdk().api().snValidateWallet(
      address, [queue, done = std::move(done)](std::optional<urnet::SnValidateWalletResult> result,
                                               std::optional<std::string> err) {
        std::string error = err ? *err : std::string();
        if (error.empty() && result && result->error) error = result->error->message;
        std::optional<AddressVerdict> verdict;
        if (result && error.empty()) {
          AddressVerdict v;
          v.validSyntax = result->valid_syntax;
          v.existsOnChain = result->exists_on_chain;
          v.banned = result->banned;
          v.message = result->message.value_or(std::string());
          verdict = v;
        } else {
          urnw::LogError("earnings: snValidateWallet failed: {}", urnw::LogText(error));
        }
        queue.TryEnqueue([done, verdict] { done(verdict); });
      });
}

void WalletPage::ApplyManualVerdict(uint32_t generation, std::optional<AddressVerdict> verdict) {
  if (generation != walletValidateGeneration_) return;  // a later edit superseded this
  manualAddressOk_ = false;
  auto text = w_.WalletAddressVerdictText();
  if (!verdict) {
    text.Text(Loc("something_went_wrong"));
    text.Foreground(colors::DangerBrush());
  } else if (verdict->banned) {
    // blocked: the address goes nowhere
    text.Text(Loc("wallet_blocked"));
    text.Foreground(colors::DangerBrush());
  } else if (!verdict->validSyntax) {
    text.Text(Loc("invalid_ss58_address"));
    text.Foreground(colors::DangerBrush());
  } else if (!verdict->existsOnChain) {
    // a warning, and the user may continue
    text.Text(Loc("wallet_looks_new_warning"));
    text.Foreground(colors::MakeBrush(colors::kUrAmber));
    manualAddressOk_ = true;
  } else {
    text.Text(L"");
    manualAddressOk_ = true;
  }
  w_.ConnectAddressButton().IsEnabled(manualAddressOk_ && !connectingWallet_);
}

// The pasted address is only ever attached SIGNED: the bridge signs the
// challenge issued for it, and the answer has to come from that address.
void WalletPage::OnConnectWalletAddress(IInspectable const&, RoutedEventArgs const&) {
  if (!manualAddressOk_ || manualAddress_.empty()) return;
  StartWalletConnect(manualAddress_);
}

// The "Earnings actions" overflow (the ledger pane's header, below the 900dip
// earningsTwo gate): pane A's command door while the rail is folded. Every item
// calls the SAME member handler its pane-A button calls - the fold-doors note's
// COMMAND-DOOR DUPLICATION: the door is duplicated, the single-instance surface
// never is. Item states read the pane's own elements (single source): the claim
// buttons' enabled, whether settlement v2's section shows its Claim, whether the
// payout consent shows its button, the connected panel's visibility.
void WalletPage::ShowEarningsActionsMenu(FrameworkElement const& anchor) {
  MenuFlyout flyout;
  auto weak = w_.get_weak();

  MenuFlyoutItem claim;
  claim.Text(Loc("claim"));
  claim.IsEnabled(w_.ClaimButton().IsEnabled());
  claim.Click([weak](IInspectable const& s, RoutedEventArgs const& e) {
    if (auto self = weak.get()) self->wallet().OnClaimAlpha(s, e);
  });
  flyout.Items().Append(claim);

  // settlement v2's Claim, after the v1 tile's as in pane A, under a label of
  // its own that names settlement v2 (the button needs none: it sits under the
  // section's title): shown while the section shows the button (hiding the
  // section leaves the button as it was) and enabled while the button is
  MenuFlyoutItem claimV2;
  claimV2.Text(Loc("sn_ledger_claim"));
  const bool v2ClaimShown = w_.SettlementV2Panel().Visibility() == Visibility::Visible &&
                            w_.SettlementV2ClaimButton().Visibility() == Visibility::Visible;
  claimV2.Visibility(v2ClaimShown ? Visibility::Visible : Visibility::Collapsed);
  claimV2.IsEnabled(w_.SettlementV2ClaimButton().IsEnabled());
  claimV2.Click([weak](IInspectable const& s, RoutedEventArgs const& e) {
    if (auto self = weak.get()) self->wallet().OnClaimV2(s, e);
  });
  flyout.Items().Append(claimV2);

  // the payout consent's button, after settlement v2's Claim as in pane A,
  // under the panel's title (its own words, Sign with wallet or Change wallet,
  // would read as the Bittensor wallet's item below): shown while the panel
  // shows the button and enabled while the button is
  MenuFlyoutItem consent;
  consent.Text(Loc("sn_consent_title"));
  const bool consentShown = w_.PayoutConsentPanel().Visibility() == Visibility::Visible &&
                            w_.PayoutConsentButton().Visibility() == Visibility::Visible;
  consent.Visibility(consentShown ? Visibility::Visible : Visibility::Collapsed);
  consent.IsEnabled(w_.PayoutConsentButton().IsEnabled());
  consent.Click([weak](IInspectable const& s, RoutedEventArgs const& e) {
    if (auto self = weak.get()) self->wallet().OnSignConsent(s, e);
  });
  flyout.Items().Append(consent);

  MenuFlyoutItem wallet;
  const bool connected =
      w_.WalletConnectedPanel().Visibility() == Visibility::Visible;
  // the card shows the key on this device: no wallet to connect or change
  // there (the payout card's Change wallet is where a network moves)
  wallet.Visibility(connected && w_.ChangeWalletButton().Visibility() != Visibility::Visible
                        ? Visibility::Collapsed
                        : Visibility::Visible);
  wallet.Text(connected ? Loc("earnings_change_wallet") : Loc("connect_bittensor_wallet"));
  wallet.IsEnabled(!connectingWallet_);
  wallet.Click([weak, connected](IInspectable const& s, RoutedEventArgs const& e) {
    if (auto self = weak.get()) {
      if (connected) {
        self->wallet().OnChangeWallet(s, e);
      } else {
        self->wallet().OnConnectWallet(s, e);
      }
    }
  });
  flyout.Items().Append(wallet);

  // the connected wallet's Disconnect wallet, after Change wallet as on the
  // card: shown while the card shows it
  MenuFlyoutItem disconnect;
  disconnect.Text(Loc("wallet_disconnect"));
  const bool disconnectShown =
      connected && w_.DisconnectWalletButton().Visibility() == Visibility::Visible;
  disconnect.Visibility(disconnectShown ? Visibility::Visible : Visibility::Collapsed);
  disconnect.IsEnabled(!connectingWallet_);
  disconnect.Click([weak](IInspectable const& s, RoutedEventArgs const& e) {
    if (auto self = weak.get()) self->wallet().OnDisconnectWallet(s, e);
  });
  flyout.Items().Append(disconnect);

  MenuFlyoutItem upgrade;
  upgrade.Text(Loc("upgrade_with_stripe"));
  upgrade.Click([weak](IInspectable const&, RoutedEventArgs const&) {
    // the window's member handler, like the rail's UpgradeButton: guest ->
    // create-account flow, signed-in free -> the checkout sheet
    if (auto self = weak.get()) self->OnOpenUpgrade(nullptr, nullptr);
  });
  flyout.Items().Append(upgrade);

  flyout.ShowAt(anchor);
}

// ---- history ---------------------------------------------------------------

void WalletPage::ApplyEpochs(std::vector<EpochRow> const& epochs, Fetch state) {
  epochs_ = epochs;
  epochsState_ = state;
  // newest first; the server does not promise an order
  std::sort(epochs_.begin(), epochs_.end(),
            [](EpochRow const& a, EpochRow const& b) { return a.epoch > b.epoch; });
  RebuildHistory();
}

const EpochClaim* WalletPage::ClaimForEpoch(int64_t epoch) const {
  for (auto const& claim : claims_) {
    if (claim.epoch == epoch) return &claim;
  }
  return nullptr;
}

// The desktop advantage over the phone: the history is a table with column
// headers. Points, always; the SN25a and status columns only with a wallet,
// filled from the vault for the epochs since it was attached and "-" before.
void WalletPage::RebuildHistory() {
  auto panel = w_.HistoryPanel();
  panel.Children().Clear();
  if (epochsState_ == Fetch::Failed) {
    w_.HistoryStatusText().Text(Loc("something_went_wrong"));
    w_.HistoryStatusText().Visibility(Visibility::Visible);
    ApplyLedgerMeta();
    return;
  }
  if (epochsState_ == Fetch::Loading) {
    ApplyLedgerMeta();
    return;
  }
  if (epochs_.empty()) {
    w_.HistoryStatusText().Text(Loc("no_points_yet"));
    w_.HistoryStatusText().Visibility(Visibility::Visible);
    ApplyLedgerMeta();
    return;
  }
  w_.HistoryStatusText().Visibility(Visibility::Collapsed);

  const bool withAlpha = snWallet_.has_value();
  std::vector<double> weights{2, 2, 2, 2};
  std::vector<hstring> titles{Loc("earnings_epoch_column"), Loc("earnings_date_column"),
                              Loc("earnings_points_column"), Loc("earnings_share_column")};
  if (withAlpha) {
    weights.push_back(2);
    weights.push_back(2);
    titles.push_back(Loc("sn_alpha_symbol"));
    titles.push_back(Loc("earnings_status_column"));
  }
  // two leading text columns (epoch, date); every column after them is a figure
  panel.Children().Append(kit::MakePaneTableHeader(weights, titles, /*textColumns=*/2));

  namespace automation = winrt::Microsoft::UI::Xaml::Automation;
  for (auto const& epoch : epochs_) {
    auto row = kit::MakePaneTableRow(weights, 36, /*textColumns=*/2);
    row.cells[0].Text(hstring{urnw::Format("epoch_row_title", epoch.epoch)});
    row.cells[1].Text(hstring{DateFromMillis(epoch.endMillis)});
    row.cells[2].Text(hstring{FormatPointsValue(epoch.points)});
    // a paid share under 0.01% reads "<0.01%", never 0
    row.cells[3].Text(hstring{FormatEpochShareValue(epoch.shareBps, epoch.amountRao)});
    if (withAlpha) {
      const EpochClaim* claim = ClaimForEpoch(epoch.epoch);
      if (claim) {
        row.cells[4].Text(hstring{FormatAlphaRao(claim->amountRao)});
        row.cells[5].Text(ClaimStatusText(claim->status));
        // Lime is the earnings accent: alpha that can be claimed now, or was.
        if (claim->status == "claimable" || claim->status == "claimed") {
          row.cells[4].Foreground(colors::AccentBrush());
        }
        // ...and the STATUS word for the one actionable state joins it:
        // "claimable" is the cell that asks for the click. Claimed, expired
        // and the muted states keep their readings.
        if (claim->status == "claimable") row.cells[5].Foreground(colors::AccentBrush());
        if (claim->status == "expired") row.cells[5].Foreground(colors::DangerBrush());
      } else if (0 < epoch.amountRao) {
        // a settlement v2 epoch's amount: no v1 claim, claimed through the ledger
        row.cells[4].Text(hstring{FormatAlphaRao(epoch.amountRao)});
        row.cells[5].Text(L"");
      } else {
        // no claim row from the SDK (before the wallet, or out of its window): points only
        row.cells[4].Text(L"-");
        row.cells[4].Foreground(colors::FaintBrush());
        row.cells[5].Text(L"");
      }
    }
    automation::AutomationProperties::SetName(
        row.root, hstring{urnw::Format("epoch_row_title", epoch.epoch) + L", " +
                          urnw::Format("points_short", FormatPointsValue(epoch.points))});
    panel.Children().Append(row.root);
  }
  ApplyLedgerMeta();
}

// The ledger pane's header figure belongs to whichever table is showing.
void WalletPage::ApplyLedgerMeta() {
  const bool history = w_.LeaderboardHost().Visibility() != Visibility::Visible;
  const int64_t boardCount = board_ == Board::Protocol ? static_cast<int64_t>(protocol_->state().rows.size())
                             : pointsBoardShowing_    ? static_cast<int64_t>(pointsRows_.size())
                                                      : leaderboardCount_;
  const int64_t count = history ? static_cast<int64_t>(epochs_.size()) : boardCount;
  kit::SetTextOrCollapse(w_.WalletPaneBMeta(),
                         count <= 0 ? hstring{} : hstring{std::to_wstring(count)});
}

// ---- claims, gas, head -----------------------------------------------------

void WalletPage::ApplyClaims(uint32_t read, std::vector<EpochClaim> const& claims,
                             int64_t totalClaimableRao, Fetch state,
                             std::optional<urnet::SnError> const& error,
                             std::optional<snpayout::EpochSchedule> const& schedule) {
  // A failed read keeps the claims the last read listed and says why, while
  // no read that started after it has applied (owner, 2026-12-08: "Fix now,
  // through the SDK"; Android's behaviour on every app). It takes no read's
  // place, so Claim still waits for a read that started after the last v1
  // claim's Done (ClaimReads::Fresh). Without a device there is nothing to
  // keep: the claims need a session.
  const bool keep = state == Fetch::Failed && Sdk().hasDevice();
  if (keep) {
    if (!v1Reads_.Applies(read)) return;
    // the total the last answer gave, unknown if none has: the sdk's rule
    claimsTotal_ = urnet::snClaimsTotalAfterRead(claimsTotal_, false, 0).value_or(urnet::SnClaimsTotal{});
  } else {
    // the answer of a read that started before one that has applied already:
    // it may be from before a claim's Done, and put back the epochs it paid
    if (!v1Reads_.Apply(read)) return;
    claims_ = claims;
    // an answer's total, by the sdk's rule; with none to keep (no device) the
    // total is unknown
    claimsTotal_ = state == Fetch::Ready
                       ? urnet::snClaimsTotalAfterRead(claimsTotal_, true, totalClaimableRao)
                             .value_or(urnet::SnClaimsTotal{})
                       : urnet::SnClaimsTotal{};
    schedule_ = schedule;
  }
  claimsState_ = state;
  RebuildPayoutLine();
  // "Payouts start next epoch" reads the current epoch, and the one reminder
  // the schedule and whether anything is claimable
  FeedKeyConsent();
  ApplyKeyReminder();
  size_t claimable = 0;
  for (auto const& claim : claims_) {
    if (claim.status == "claimable") ++claimable;
  }

  w_.ClaimsStatusText().Visibility(Visibility::Collapsed);
  if (!claimsTotal_.known) {
    // no total to show, the sdk's unknown: without a device the claims need a
    // session; else no read has answered yet, and the line says why
    SetStatValue(w_.UnclaimedValue(), L"-", false);
    w_.UnclaimedNote().Text(keep ? ClaimsReadFailureText(error) : Loc("earnings_claims_need_session"));
    // nothing to claim; a claim in flight keeps Claim, which opens its dialog
    RebuildClaimButton();
    RebuildHistory();
    return;
  }
  SetStatValue(w_.UnclaimedValue(), hstring{FormatAlphaRao(claimsTotal_.claimable_rao)}, true);
  // Lime is the earnings accent: the claimable figure is this page's reason
  // to exist. Behaviour identical (coloured only when claimable > 0).
  if (claimsTotal_.claimable_rao > 0) w_.UnclaimedValue().Foreground(colors::AccentBrush());
  // a failed read says why under the last read's figure, in its note's place
  w_.UnclaimedNote().Text(
      state == Fetch::Failed ? ClaimsReadFailureText(error)
      : claimable > 0        ? hstring{urnw::Format("claim_across_epochs", static_cast<int64_t>(claimable))}
                             : Loc("wallet_connected_to_protocol"));
  RebuildClaimButton();
  RebuildHistory();
}

void WalletPage::RebuildClaimButton() {
  // Live: only with something to claim, from a read that started after the
  // last v1 claim's Done (a read from before may list the epochs it paid), and
  // a device to send from. A claim in flight keeps Claim, which opens its
  // dialog, whatever the read says since it started. Under the preview's
  // sample the dialog still OPENS (read-only, its action disabled) so it can
  // be looked at.
  const bool previewSample = w_.previewUi() && PreviewSample() && !claims_.empty();
  w_.ClaimButton().IsEnabled(
      snpayout::V1ClaimEnabled(v1Reads_.Fresh(), claimsTotal_.claimable_rao, CanClaim(), v1Claim_.InFlight()) ||
      previewSample);
}

// How and when SN payouts happen, under the points figure. The decision is
// snpayout::PayoutLineFor's; the times are the reader's local time, with the
// zone's offset taken at each instant. Claim opens the claim dialog and Set
// coldkey the coldkey flow, the same handlers as the unclaimed tile's button and
// the Bittensor block's; the app never claims by itself.
void WalletPage::RebuildPayoutLine() {
  const bool walletKnown = walletState_ == Fetch::Ready || snWallet_.has_value();
  // a key on this device the consent pays is the network's coldkey: the line
  // doesn't ask for one
  const bool hasColdkey = snWallet_.has_value() || KeyPaysThisDevice();
  const auto view = snpayout::PayoutLineFor(
      walletKnown || hasColdkey, hasColdkey, claimsTotal_.claimable_rao, schedule_, NowMillis(),
      [](int64_t millis) {
        return snpayout::FormatScheduleTime(millis, LocalUtcOffsetMinutes(millis));
      });
  const bool shown = view.kind != snpayout::LineKind::Hidden;
  w_.SnPayoutPanel().Visibility(shown ? Visibility::Visible : Visibility::Collapsed);
  if (!shown) return;
  const bool setColdkey = view.kind == snpayout::LineKind::SetColdkey;
  w_.SnPayoutText().Text(setColdkey ? Loc("set_coldkey_to_get_paid") : Loc("sn_payout_schedule"));
  kit::SetTextOrCollapse(
      w_.SnPayoutTimesText(),
      view.showTimes ? hstring{urnw::Format("sn_payout_schedule_times", urnw::Widen(view.epochEnd),
                                            urnw::Widen(view.claimOpen), urnw::Widen(view.expiry))}
                     : hstring{});
  w_.SetColdkeyButton().Visibility(setColdkey ? Visibility::Visible : Visibility::Collapsed);
  w_.SnPayoutClaimButton().Visibility(view.showClaim ? Visibility::Visible : Visibility::Collapsed);
  // as the tile's Claim: from a read that started after the last v1 claim's
  // Done, or to open the claim in flight
  w_.SnPayoutClaimButton().IsEnabled(
      view.showClaim &&
      snpayout::V1ClaimEnabled(v1Reads_.Fresh(), claimsTotal_.claimable_rao, CanClaim(), v1Claim_.InFlight()));
}

void WalletPage::ApplyGas(uint32_t read, std::optional<GasKeyInfo> gas) {
  // the balance of a read that started before one that has applied already
  if (!gasReads_.Apply(read)) return;
  gas_ = std::move(gas);
}

// The tile (owner decision 2026-10-29, LEADERTOP; apple/LEADERTOP.md §8), from
// the Protocol board's card answer: the same projected position, margin and
// label. While binding is closed the claim button is the "Claiming opens
// soon" note and Sign fleet binding is hidden; when it opens the button is the
// one tap (ApplyTop200Claim). A claimed network shows its fleets' UIDs,
// validator ranks and selection, as the board's detail sheet, and a link to
// the Top 200 screen. A claimed spot that hasn't started shows when it does,
// with the same link: its claim can have more devices to bind until then.
void WalletPage::ApplyTop200(protocolboard::Tile const& tile) {
  // a network with a claimed fleet: deleting the key no longer gives up a
  // one-tap Top 200 claim
  keyTop200Registered_ = tile.body == protocolboard::TileBody::Claimed;
  FeedKeyConsent();
  const bool show = tile.body != protocolboard::TileBody::Hidden;
  top200Offered_ = show && tile.claimButton;
  top200Claimed_ = tile.body == protocolboard::TileBody::Claimed || tile.body == protocolboard::TileBody::Starting;
  top200TileWarning_ = tile.warning;
  ReconcileTop200Showing();
  ApplyTop200Claim();
  w_.Top200Panel().Visibility(show ? Visibility::Visible : Visibility::Collapsed);
  if (!show) return;
  auto chips = w_.Top200ChipHost();
  chips.Children().Clear();
  if (!tile.labelText.empty()) chips.Children().Append(MakeProtocolChip(tile.labelText, tile.tone));
  kit::SetTextOrCollapse(w_.Top200Status(), H(tile.position));
  kit::SetTextOrCollapse(w_.Top200Projected(), H(tile.projected));
  kit::SetTextOrCollapse(w_.Top200Starts(), H(tile.starts));
  w_.Top200Detail().Text(H(tile.about));
  auto fleets = w_.Top200Fleets();
  fleets.Children().Clear();
  for (auto const& fleet : tile.fleets) {
    StackPanel line;
    line.Orientation(Orientation::Horizontal);
    line.Spacing(8);
    TextBlock uid = MakeText(H(fleet.uid), 14, colors::TextBrush());
    uid.VerticalAlignment(VerticalAlignment::Center);
    line.Children().Append(uid);
    if (!fleet.validatorRank.empty()) {
      TextBlock rank = MakeText(H(fleet.validatorRank), 13, colors::MutedBrush());
      rank.VerticalAlignment(VerticalAlignment::Center);
      line.Children().Append(rank);
    }
    if (!fleet.selected.empty()) {
      line.Children().Append(MakeProtocolChip(fleet.selected, fleet.isSelected ? protocolboard::Tone::Positive
                                                                                : protocolboard::Tone::Muted));
    }
    fleets.Children().Append(line);
  }
  fleets.Visibility(tile.fleets.empty() ? Visibility::Collapsed : Visibility::Visible);
  kit::SetTextOrCollapse(w_.Top200BoundDetail(), H(tile.boundDetail));
  // close to the line, the sdk's word: the claim flow's line or the claimed
  // fleet's warning (protocolboard::TileFor)
  kit::SetTextOrCollapse(w_.Top200Warning(), H(tile.nearLine));
  const bool soon = !tile.soonTitle.empty();
  w_.Top200SoonPanel().Visibility(soon ? Visibility::Visible : Visibility::Collapsed);
  w_.Top200SoonTitle().Text(H(tile.soonTitle));
  w_.Top200SoonBody().Text(H(tile.soonBody));
  w_.Top200Button().Visibility(tile.claimButton ? Visibility::Visible : Visibility::Collapsed);
  w_.Top200SignButton().Visibility(tile.signButton ? Visibility::Visible : Visibility::Collapsed);
}

// The claim's own texts over the tile's button while a click on it is the one
// tap: what it does, what it costs and the warning, as the Top 200 screen says
// them, so they are read before it. Otherwise the button only opens the screen,
// and the tile keeps its warning. A claimed tile's link opens the same screen.
void WalletPage::ApplyTop200Claim() {
  top200Drawn_.reset();
  if (top200Offered_ || top200Claimed_) top200Drawn_ = urnw::Top200Claim::Shared().Snapshot();
  const bool open = top200Drawn_.has_value();
  const bool taps = top200Offered_ && open && top200claim::TileTaps(*top200Drawn_);
  w_.Top200ClaimLoading().Visibility(top200Offered_ && open && !top200Drawn_->loaded
                                         ? Visibility::Visible
                                         : Visibility::Collapsed);
  auto words = [&](std::string const& id) {
    return taps ? urnw::Top200ClaimWords(id, *top200Drawn_) : hstring{};
  };
  kit::SetTextOrCollapse(w_.Top200ClaimBody(), words(taps ? top200Drawn_->bodyId : std::string()));
  kit::SetTextOrCollapse(w_.Top200ClaimDetail(), words(taps ? top200Drawn_->detailId : std::string()));
  const hstring warning = words(taps ? top200Drawn_->warningId : std::string());
  kit::SetTextOrCollapse(w_.Top200ClaimWarning(), warning.empty() ? H(top200TileWarning_) : warning);
  w_.Top200OpenClaimLink().Visibility(top200Claimed_ && open ? Visibility::Visible : Visibility::Collapsed);
}

void WalletPage::ReconcileTop200Showing() {
  using Viewer = urnw::Top200Claim::Viewer;
  auto& claim = urnw::Top200Claim::Shared();
  claim.SetShowing(Viewer::Tile, presentationActive_ && selected_ && (top200Offered_ || top200Claimed_));
  claim.SetShowing(Viewer::Screen, presentationActive_ && top200ClaimSheet_ != nullptr);
}

void WalletPage::ReadTop200Claim() {
  ApplyTop200Claim();
  if (top200ClaimSheet_) top200ClaimSheet_->Refresh();
}

void WalletPage::ShowProtocolBoard() {
  w_.LeaderboardBoardBar().SelectedItem(w_.ProtocolBoardItem());
  w_.EarningsTableBar().SelectedItem(w_.LeaderboardTabItem());
  ShowBoard(Board::Protocol);
}

void WalletPage::ShowLeaderboardTab() { w_.EarningsTableBar().SelectedItem(w_.LeaderboardTabItem()); }

std::string WalletPage::ExplorerTxUrl() const {
  try {
    // the device's merged view first (synced from /sn/epoch), the defaults
    // otherwise
    if (Sdk().hasDevice()) {
      if (auto settings = Sdk().device().getSnChainSettings();
          settings && !settings->explorer_tx_url.empty()) {
        return settings->explorer_tx_url;
      }
    }
    if (auto settings = urnet::defaultSnChainSettings()) return settings->explorer_tx_url;
  } catch (const std::exception& e) {
    urnw::LogWarn("earnings: chain settings unavailable: {}", e.what());
  }
  return {};
}

// The v1 dialog's Claim: the claim of the dialog's progress, as the session's
// claim in flight (StartV1Claim), while the page lives.
Claimer WalletPage::MakeClaimer() {
  auto weak = w_.get_weak();
  return [weak](std::shared_ptr<ClaimAlphaProgress> progress) {
    auto self = weak.get();
    return self && self->wallet().StartV1Claim(std::move(progress));
  };
}

// Device.snClaim: the SDK builds the claim calldata from the published
// artifact, signs with the gas key and sends it to the vault, reporting per
// epoch. Nothing here touches a URnetwork API. The claim is the session's,
// not the dialog's (owner, 2026-11-12): v1Claim_ holds it, and its events move
// its progress on the UI thread whether or not a dialog is up, so a dialog
// dismissed during the claim drops none of them, one opened again draws them
// with Claim held until Done, and no second claim starts while it is in
// flight. After its Done the page reads the claims and the gas balance again,
// which moves the tile and the history. A sign-out drops it (ResetForSignOut).
bool WalletPage::StartV1Claim(std::shared_ptr<ClaimAlphaProgress> progress) {
  // the gas key sends one claim at a time (StartV2Claim)
  if (v2Claim_.InFlight()) return false;
  // and nothing starts from epochs a read from before the last v1 claim's
  // Done listed, whatever pressed it (snpayout::ClaimReads)
  if (!v1Reads_.Fresh()) return false;
  const std::optional<uint64_t> started = v1Claim_.Start(progress);
  if (!started) return false;
  const uint64_t ticket = *started;
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  // the claim's progress, which its events move while the page or a dialog
  // holds it
  const std::weak_ptr<ClaimAlphaProgress> claim = progress;
  ClaimEvents events;
  events.sent = [queue, weak, claim](int64_t epoch, std::string txHash) {
    queue.TryEnqueue([weak, claim, epoch, txHash] {
      if (auto self = weak.get()) {
        self->wallet().OnV1ClaimEvent(claim, [&](ClaimAlphaProgress& rows) { rows.Sent(epoch, txHash); });
      }
    });
  };
  events.confirmed = [queue, weak, claim](int64_t epoch, std::string txHash, int64_t amountRao) {
    queue.TryEnqueue([weak, claim, epoch, txHash, amountRao] {
      if (auto self = weak.get()) {
        self->wallet().OnV1ClaimEvent(
            claim, [&](ClaimAlphaProgress& rows) { rows.Confirmed(epoch, txHash, amountRao); });
      }
    });
  };
  events.failed = [queue, weak, claim](int64_t epoch, std::string message) {
    urnw::LogError("earnings: claim of epoch {} failed: {}", epoch, urnw::LogText(message));
    queue.TryEnqueue([weak, claim, epoch, message] {
      if (auto self = weak.get()) {
        self->wallet().OnV1ClaimEvent(claim, [&](ClaimAlphaProgress& rows) { rows.Failed(epoch, message); });
      }
    });
  };
  events.done = [queue, weak, claim, ticket] {
    queue.TryEnqueue([weak, claim, ticket] {
      if (auto self = weak.get()) self->wallet().OnV1ClaimDone(claim, ticket);
    });
  };
  const std::vector<int64_t> epochs = progress->epochs();
  if (!Sdk().hasDevice()) {
    for (int64_t epoch : epochs) events.failed(epoch, "no device");
    events.done();
    return true;
  }
  urnet::SnClaimCallback callback;
  callback.sent = [events](int64_t epoch, const std::string& txHash) {
    if (events.sent) events.sent(epoch, txHash);
  };
  callback.confirmed = [events](int64_t epoch, const std::string& txHash, int64_t amountRao) {
    if (events.confirmed) events.confirmed(epoch, txHash, amountRao);
  };
  callback.failed = [events](int64_t epoch, const std::string& message) {
    if (events.failed) events.failed(epoch, message);
  };
  callback.done = [events]() {
    if (events.done) events.done();
  };
  Sdk().device().snClaim(epochs, callback);
  return true;
}

void WalletPage::OnV1ClaimEvent(std::weak_ptr<ClaimAlphaProgress> const& claim,
                                std::function<void(ClaimAlphaProgress&)> const& step) {
  // held while the claim is in flight, and by a dialog that shows it
  const auto progress = claim.lock();
  if (!progress) return;
  step(*progress);
  // a dialog open during the claim draws its progress (OnClaimAlpha)
  if (claimSheet_) claimSheet_->Redraw();
}

void WalletPage::OnV1ClaimDone(std::weak_ptr<ClaimAlphaProgress> const& claim, uint64_t ticket) {
  if (const auto progress = claim.lock()) progress->Done();
  // no claim in flight from now, unless a sign-out dropped this one: the tile,
  // its Claim and the history follow the claims as the vault now has them.
  // Every claims read started so far is from before this Done and may list the
  // epochs the claim paid, so the tile's and the payout line's Claim wait for
  // the read started here (snpayout::ClaimReads).
  if (v1Claim_.End(ticket)) {
    v1Reads_.Done();
    RebuildClaimButton();
    RebuildPayoutLine();
    LoadClaims();
    LoadGas();
  }
  // the dialogs draw again once no claim is in flight: this claim's, and a v2
  // dialog up that waited for it
  if (claimSheet_) claimSheet_->Redraw();
  if (v2ClaimSheet_) v2ClaimSheet_->Redraw();
}

winrt::fire_and_forget WalletPage::OnClaimAlpha(IInspectable const&, RoutedEventArgs const&) {
  if (w_.sheetOpen()) co_return;
  if (!snWallet_) {
    Notify(Loc("connect_wallet_first"), InfoBarSeverity::Error);
    co_return;
  }
  auto self = w_.get_strong();
  // Readable with no session (that is the point of the preview) but not
  // ACTABLE: its one button sends a transaction.
  const bool allowActions = CanClaim();
  GasKeyInfo gas = gas_.value_or(GasKeyInfo{});
  // A dialog opened during a claim draws the claim in flight, the session's,
  // whatever the page read since, and its Claim waits for it; otherwise the
  // epochs as last read, by a read that started after the last v1 claim's
  // Done: one from before may list the epochs the claim paid, and the dialog
  // keeps the rows it opens with. Until that read answers there is none to
  // open (the Earnings actions menu's item may have been enabled before).
  std::shared_ptr<ClaimAlphaProgress> progress = v1Claim_.Progress();
  if (!progress) {
    if (!v1Reads_.Fresh()) {
      Notify(Loc("loading"), InfoBarSeverity::Informational);
      co_return;
    }
    // the sdk's word on the gas key's balance as read (owner, 2026-12-08:
    // "Hold only if one claim can't be paid"): one that could not be read holds nothing
    progress = std::make_shared<ClaimAlphaProgress>(
        claims_, urnet::snClaimNeedsGas(false, gas.tao.has_value(), gas.tao.value_or(0.0)));
  }
  // and its Claim waits for a v2 claim in flight: the gas key sends one claim
  // at a time (StartV2Claim)
  auto page = w_.get_weak();
  auto v2InFlight = [page] {
    auto window = page.get();
    return window && window->wallet().v2Claim_.InFlight();
  };
  self->SetSheetOpen(true);
  try {
    claimSheet_ = urnw::ClaimAlphaSheet::Create(self->Content().XamlRoot(), std::move(progress), gas,
                                                ExplorerTxUrl(), allowActions, MakeClaimer(), v2InFlight);
    co_await self->wallet().claimSheet_->Dialog().ShowAsync();
  } catch (winrt::hresult_error const& e) {
    urnw::LogError("earnings: the claim sheet failed to open: {}",
                   urnw::Narrow(std::wstring{e.message()}));
  } catch (...) {
    urnw::LogError("earnings: the claim sheet failed to open");
  }
  self->wallet().claimSheet_.reset();
  self->SetSheetOpen(false);
}

// ---- settlement v2 ---------------------------------------------------------

void WalletPage::ApplyV2Accounts(uint32_t read, snpayout::LedgerFetch fetch,
                                 std::vector<snpayout::LedgerAccount> const& accounts,
                                 std::vector<snpayout::UnavailablePool> const& unavailable) {
  // the answer of a read that started before one that has applied already: it
  // may be from before a claim's Done, and put back what the claim paid
  if (!v2Reads_.Apply(read)) return;
  v2Fetch_ = fetch;
  v2Accounts_ = accounts;
  v2Unavailable_ = unavailable;
  RebuildV2Section();
  ApplyKeyReminder();
}

// Settlement v2, beside the v1 tile: per account Claimable over its figure,
// Below the claim minimum under it while the claim cannot move it, Paid and
// Earned beside each other, and the pending line, or the line that says why
// there is no figure. Beside capture the flag each block names its pool, a
// pool the ledger could not read is a block that says so, and a line for each
// won slot not claimed yet follows capture the flag's block. The decision is
// snpayout::LedgerSectionFor's and the words are the store's sn_ledger_* and
// sn_ctf_* keys, the other apps' own. Claim opens the v2 claim dialog, and
// says Claim both while it claims both pools; the app never claims by itself.
void WalletPage::RebuildV2Section() {
  // a claim in flight keeps Claim, which opens its dialog; between claims it
  // waits for a read that started after the last v2 claim's Done
  const auto view =
      snpayout::LedgerSectionFor(snWallet_.has_value(), Vault2Configured(), v2Fetch_, v2Accounts_,
                                 CanClaim(), v2Unavailable_, TransferFloorRao(), v2Claim_.InFlight(),
                                 v2Reads_.Fresh());
  // A network with no wallet on this device has no ledger read here: the tile
  // shows what URnetwork's claim relay claims for its consent, once the relay
  // reports a claimable or pending balance.
  const bool relayTile = !view.shown && RelayTileShows();
  w_.SettlementV2Panel().Visibility(view.shown || relayTile ? Visibility::Visible
                                                            : Visibility::Collapsed);
  // a line for each capture the flag slot won and not claimed yet, newest first
  auto appendWins = [this](StackPanel const& host) {
    for (auto const& win : ctfWins_.lines()) {
      host.Children().Append(MakeText(CtfWinText(win), 13, colors::TextBrush(), true));
    }
  };
  if (relayTile) {
    kit::SetTextOrCollapse(w_.SettlementV2StatusText(), hstring{});
    auto relayPanel = w_.SettlementV2AccountsPanel();
    relayPanel.Children().Clear();
    // the relay's sum of the primary coldkey's accounts, and those accounts
    // under it (snpayout::RelayTileFor, Android's snClaimRelayTileRows)
    const snpayout::RelayTileView tile = snpayout::RelayTileFor(
        snpayout::RelayAccountsFrom(*claimStatus_), claimStatus_->coldkey_ss58.value_or(std::string()),
        snpayout::UnavailablePoolsFrom(claimStatus_->unavailable_pools), claimStatus_->transfer_floor_rao);
    StackPanel block;
    block.Spacing(4);
    // with none of the coldkey's pools read there is no sum, never a zero
    if (tile.showTotal) {
      block.Children().Append(MakeText(Loc("sn_ledger_claimable"), 12, colors::MutedBrush()));
      auto relayFigure = MakeValue(hstring{FormatAlphaRao(claimStatus_->claimable_rao)}, 32);
      if (claimStatus_->claimable_rao > 0) relayFigure.Foreground(colors::AccentBrush());
      block.Children().Append(relayFigure);
    }
    // the figure is one account's, under the transfer floor: no claim moves it yet
    if (tile.underFloor) {
      block.Children().Append(MakeText(Loc("sn_ledger_pool_under_floor"), 13, colors::MutedBrush(), true));
    }
    if (0 < block.Children().Size()) relayPanel.Children().Append(block);
    // the pools it adds up and the ones it could not read, never as a zero;
    // Pending is left to the relay's reason under the tile
    if (auto rows = btkeyviews::MakeRelayRows(tile.rows, std::string(), /*pendingPill=*/false)) {
      relayPanel.Children().Append(rows);
    }
    // capture the flag's won slots, under the figure the relay claims
    appendWins(relayPanel);
    kit::SetTextOrCollapse(w_.SettlementV2Note(), hstring{});
    w_.SettlementV2ClaimButton().Visibility(Visibility::Collapsed);
    ApplyRelayToV2Section(view);
    return;
  }
  if (!view.shown) {
    ApplyRelayToV2Section(view);
    return;
  }
  kit::SetTextOrCollapse(w_.SettlementV2StatusText(), view.loading ? Loc("loading") : hstring{});
  auto panel = w_.SettlementV2AccountsPanel();
  panel.Children().Clear();
  // a figure under its label, as the reliability card's two
  auto figureCell = [](hstring const& label, int64_t rao) {
    StackPanel cell;
    cell.Children().Append(MakeText(label, 12, colors::MutedBrush()));
    cell.Children().Append(MakeValue(hstring{FormatAlphaRao(rao)}));
    return cell;
  };
  bool winShown = false;
  for (auto const& account : view.accounts) {
    StackPanel block;
    block.Spacing(4);
    // Pool {}, or capture the flag's and the provider pool's beside it
    if (!account.titleKey.empty()) {
      block.Children().Append(
          MakeText(PoolTitleText(account.titleKey, account.noId), 13, colors::TextBrush()));
    }
    if (account.unavailable) {
      // the pool could not be read just now: no figure, never a zero
      block.Children().Append(
          MakeText(Loc("sn_ledger_pool_unavailable"), 13, colors::MutedBrush(), true));
    } else {
      // Claimable is the figure, in the v1 tile's face and its lime while there is some
      block.Children().Append(MakeText(Loc("sn_ledger_claimable"), 12, colors::MutedBrush()));
      auto figure = MakeValue(hstring{FormatAlphaRao(account.claimableRao)}, 32);
      if (account.claimableRao > 0) figure.Foreground(colors::AccentBrush());
      block.Children().Append(figure);
      // under the relay's transfer floor no claim moves it yet, alone or beside others
      if (account.underFloor) {
        block.Children().Append(
            MakeText(Loc("sn_ledger_pool_under_floor"), 13, colors::MutedBrush(), true));
      }
      Grid figures;
      figures.ColumnSpacing(24);
      figures.ColumnDefinitions().Append(StarColumn());
      figures.ColumnDefinitions().Append(StarColumn());
      auto paid = figureCell(Loc("sn_ledger_paid"), account.paidRao);
      Grid::SetColumn(paid, 0);
      figures.Children().Append(paid);
      auto earned = figureCell(Loc("sn_ledger_earned"), account.earnedRao);
      Grid::SetColumn(earned, 1);
      figures.Children().Append(earned);
      block.Children().Append(figures);
      if (account.showPending) {
        block.Children().Append(MakeText(
            hstring{urnw::Format("sn_ledger_pending", FormatAlphaRao(account.pendingRao))}, 13,
            colors::MutedBrush(), true));
      }
    }
    // capture the flag's won slots, with its account
    if (!winShown && account.kind == snpayout::PoolKind::Ctf) {
      appendWins(block);
      winShown = true;
    }
    panel.Children().Append(block);
  }
  // wins before their account is on screen follow the accounts
  if (!winShown) appendWins(panel);
  const std::string note = snpayout::LedgerNoteKey(view.note);
  kit::SetTextOrCollapse(w_.SettlementV2Note(), note.empty() ? hstring{} : Loc(note));
  w_.SettlementV2ClaimButton().Visibility(view.showClaim ? Visibility::Visible
                                                         : Visibility::Collapsed);
  w_.SettlementV2ClaimButton().IsEnabled(view.claimEnabled);
  // one Claim claims every pool: Claim both while it claims both
  w_.SettlementV2ClaimButton().Content(LocBox(view.claimBoth ? "sn_ledger_claim_both" : "claim"));
  // URnetwork's claim relay under the balances: who claims, why it waits, Claim now
  ApplyRelayToV2Section(view);
}

// The device's merged chain settings (the defaults and what /sn/epoch synced),
// which its SnLedgerClaim sends with; the defaults without a device. A v2
// claim goes only to the pinned vault2, so with none (before v2's activation)
// there is no v2 Claim.
bool WalletPage::Vault2Configured() const {
  try {
    const auto settings =
        Sdk().hasDevice() ? Sdk().device().getSnChainSettings() : urnet::defaultSnChainSettings();
    return settings && !settings->vault2_address.empty();
  } catch (const std::exception& e) {
    urnw::LogWarn("earnings: chain settings unavailable: {}", e.what());
  }
  return false;
}

// The relay's floor, which the sdk's claim status gives in rao of α at the
// relay's last price: an account with less to claim reads below the claim
// minimum, and is not in Claim both. With no answer, or one without a price,
// nothing is said to be under it, and the claim's own preflight decides.
int64_t WalletPage::TransferFloorRao() const {
  return claimStatus_ && !claimStatus_->error ? claimStatus_->transfer_floor_rao : 0;
}

// The v2 dialog's Claim: the claim of the dialog's progress, as the session's
// claim in flight (StartV2Claim), while the page lives.
LedgerClaimer WalletPage::MakeV2Claimer() {
  auto weak = w_.get_weak();
  return [weak](std::shared_ptr<snpayout::LedgerClaimProgress> progress) {
    auto self = weak.get();
    return self && self->wallet().StartV2Claim(std::move(progress));
  };
}

// Device.snLedgerClaim: the SDK reads the accounts of every pool (capture the
// flag's beside the provider pool's) and their proofs, verifies each against
// vault2's root, preflights, and sends them, signed with the gas key and
// reported per account: two or more in one STClaimBatcher transaction that
// calls the pinned vault2 for each, where the chain settings name a batcher
// and the gas key can pay for it, else one claim each to vault2, the largest
// first. The claim is the session's, not the dialog's (owner, 2026-11-12):
// v2Claim_ holds it, and its events move its progress on the UI thread
// whether or not a dialog is up, so a dialog dismissed during the claim drops
// none of them, one opened again draws them with Claim held until Done, and no
// second claim starts while it is in flight. After its Done the page reads the
// accounts and the gas balance again, and the relay's status and capture the
// flag's wins, and after a claim that paid an account the wins again on the
// apps' schedule (ReadCtfWinsAfterClaim), so a win the claim paid loses its
// line once the server reads it claimed. A sign-out drops it (ResetForSignOut).
// The claim itself touches no URnetwork API.
bool WalletPage::StartV2Claim(std::shared_ptr<snpayout::LedgerClaimProgress> progress) {
  // The gas key sends one claim at a time: the SDK reads its pending nonce as
  // it signs, with no lock across a v1 and a v2 claim, so two claims at once
  // could take the same nonce (Linux's page holds one the same way).
  if (v1Claim_.InFlight()) return false;
  // And nothing starts from accounts a read from before the last v2 claim's
  // Done listed, whatever pressed it (snpayout::ClaimReads).
  if (!v2Reads_.Fresh()) return false;
  const std::optional<uint64_t> started = v2Claim_.Start(progress);
  if (!started) return false;
  const uint64_t ticket = *started;
  // the section's Claim opens the claim in flight from now
  RebuildV2Section();
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  // the claim's progress, which its events move while the page or a dialog
  // holds it
  const std::weak_ptr<snpayout::LedgerClaimProgress> claim = progress;
  // the session the claim starts in (on the UI thread, at Claim)
  const uint32_t session = ctfWinsAfterClaim_.Session();
  snpayout::LedgerClaimEvents events;
  events.sent = [queue, weak, claim](int64_t noId, int64_t index, std::string txHash) {
    queue.TryEnqueue([weak, claim, noId, index, txHash] {
      if (auto self = weak.get()) {
        self->wallet().OnV2ClaimEvent(
            claim, [&](snpayout::LedgerClaimProgress& rows) { rows.Sent(noId, index, txHash); });
      }
    });
  };
  events.confirmed = [queue, weak, claim](int64_t noId, int64_t index, std::string txHash,
                                          int64_t amountRao) {
    queue.TryEnqueue([weak, claim, noId, index, txHash, amountRao] {
      if (auto self = weak.get()) {
        self->wallet().OnV2ClaimEvent(claim, [&](snpayout::LedgerClaimProgress& rows) {
          rows.Confirmed(noId, index, txHash, amountRao);
        });
      }
    });
  };
  events.failed = [queue, weak, claim](int64_t noId, int64_t index, std::string message) {
    urnw::LogError("earnings: v2 claim for pool {} account {} failed: {}", noId, index,
                   urnw::LogText(message));
    queue.TryEnqueue([weak, claim, noId, index, message] {
      if (auto self = weak.get()) {
        self->wallet().OnV2ClaimEvent(
            claim, [&](snpayout::LedgerClaimProgress& rows) { rows.Failed(noId, index, message); });
      }
    });
  };
  events.done = [queue, weak, claim, ticket] {
    queue.TryEnqueue([weak, claim, ticket] {
      if (auto self = weak.get()) self->wallet().OnV2ClaimDone(claim, ticket);
    });
  };
  // after the claim's Done, told whether the claim paid an account
  events = snpayout::WithClaimPaid(std::move(events), [queue, weak, session](bool paid) {
    queue.TryEnqueue([weak, paid, session] {
      if (auto self = weak.get()) {
        self->wallet().LoadV2Accounts();
        self->wallet().LoadGas();
        self->wallet().LoadClaimStatus();
        self->wallet().LoadCtfClient();
        self->wallet().ReadCtfWinsAfterClaim(paid, session);
      }
    });
  });
  if (!Sdk().hasDevice()) {
    if (events.failed) events.failed(0, 0, "no device");
    events.done();
    return true;
  }
  Sdk().device().snLedgerClaim(
      snpayout::LedgerClaimCallbackFor<urnet::SnLedgerClaimCallback>(events));
  return true;
}

void WalletPage::OnV2ClaimEvent(std::weak_ptr<snpayout::LedgerClaimProgress> const& claim,
                                std::function<void(snpayout::LedgerClaimProgress&)> const& step) {
  // held while the claim is in flight, and by a dialog that shows it
  const auto progress = claim.lock();
  if (!progress) return;
  step(*progress);
  // a dialog open during the claim draws its progress (OnClaimV2)
  if (v2ClaimSheet_) v2ClaimSheet_->Redraw();
}

void WalletPage::OnV2ClaimDone(std::weak_ptr<snpayout::LedgerClaimProgress> const& claim,
                               uint64_t ticket) {
  if (const auto progress = claim.lock()) progress->Done();
  // no claim in flight from now, unless a sign-out dropped this one. Every
  // accounts read started so far is from before this Done and may hold what
  // the claim paid, so the section's Claim waits for the read after it
  // (WithClaimPaid's, queued after this), then follows the read again
  // (snpayout::ClaimReads).
  if (v2Claim_.End(ticket)) {
    v2Reads_.Done();
    RebuildV2Section();
  }
  if (v2ClaimSheet_) v2ClaimSheet_->Redraw();
  // a v1 dialog up waited for this claim
  if (claimSheet_) claimSheet_->Redraw();
}

winrt::fire_and_forget WalletPage::OnClaimV2(IInspectable const&, RoutedEventArgs const&) {
  if (w_.sheetOpen()) co_return;
  if (!snWallet_) {
    Notify(Loc("connect_wallet_first"), InfoBarSeverity::Error);
    co_return;
  }
  auto self = w_.get_strong();
  // Readable with no session but not ACTABLE: its one button sends
  // transactions, and only to a configured vault2.
  const bool allowActions = CanClaim() && Vault2Configured();
  GasKeyInfo gas = gas_.value_or(GasKeyInfo{});
  // A dialog opened during a claim draws the claim in flight, the session's,
  // whatever the page read since, and its Claim waits for it; otherwise the
  // accounts as last read, and the pools that read could not read, by a read
  // that started after the last v2 claim's Done: one from before may hold
  // what the claim paid, and the dialog keeps the rows it opens with. Until
  // that read answers there is none to open (the relay's "Claim it yourself"
  // and the Earnings actions menu reach here whatever the section says).
  std::shared_ptr<snpayout::LedgerClaimProgress> progress = v2Claim_.Progress();
  if (!progress) {
    if (!v2Reads_.Fresh()) {
      Notify(Loc("loading"), InfoBarSeverity::Informational);
      co_return;
    }
    // the sdk's word on the gas key's balance as read, as for v1
    progress = std::make_shared<snpayout::LedgerClaimProgress>(
        v2Accounts_, urnet::snClaimNeedsGas(false, gas.tao.has_value(), gas.tao.value_or(0.0)),
        v2Unavailable_, TransferFloorRao());
  }
  // and its Claim waits for a v1 claim in flight: the gas key sends one claim
  // at a time (StartV2Claim)
  auto page = w_.get_weak();
  auto v1InFlight = [page] {
    auto window = page.get();
    return window && window->wallet().v1Claim_.InFlight();
  };
  self->SetSheetOpen(true);
  try {
    v2ClaimSheet_ = urnw::ClaimLedgerSheet::Create(self->Content().XamlRoot(), std::move(progress), gas,
                                                   ExplorerTxUrl(), allowActions, MakeV2Claimer(), v1InFlight);
    co_await self->wallet().v2ClaimSheet_->Dialog().ShowAsync();
  } catch (winrt::hresult_error const& e) {
    urnw::LogError("earnings: the v2 claim sheet failed to open: {}",
                   urnw::Narrow(std::wstring{e.message()}));
  } catch (...) {
    urnw::LogError("earnings: the v2 claim sheet failed to open");
  }
  self->wallet().v2ClaimSheet_.reset();
  self->SetSheetOpen(false);
}

// ---- the payout consent ------------------------------------------------------
//
// Settlement v2 pays this network's app-only providers only to a coldkey the
// network's owner consented to: one signature by the coldkey over the server's
// exact message covers every provider client of the network, from the next
// epoch until it is changed (v2/CONSENT.md). The panel after the v2 section
// says whether a consent pays this network's earnings and to whom, and its
// button signs one, as every app does: the wallet (the chooser), the coldkey
// the consent names (typed, and checked before any request), the server's
// message for it, the wallet's signature through the coldkey connect's own
// connector (SdkHost's session helper: the bridge page), and the submission.
// What it shows, which coldkey it takes and what it
// submits are snconsent's decisions (SnConsentPresentation.h); this section
// runs the reads and the writes.

void WalletPage::LoadConsentStatus() {
  if (!Sdk().IsLoggedIn()) return;  // the caller's guard is not the only one
  // this read's number: a newer read and a sign-out make its answer stale
  const uint32_t read = ++consentReadGeneration_;
  consentFetch_ = snconsent::Fetch::Loading;
  RebuildConsentPanel();
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().api().snNetworkConsentStatus(
      [queue, weak, read](std::optional<urnet::SnNetworkConsentStatus> result,
                          std::optional<std::string> err) {
        const bool ok = result && !err;
        std::optional<snconsent::Status> status;
        if (ok) status = snconsent::StatusFrom(*result);
        if (!ok) {
          urnw::LogError("earnings: snNetworkConsentStatus failed{}",
                         err ? (": " + urnw::LogText(*err)) : std::string());
        }
        queue.TryEnqueue([weak, read, status, ok] {
          if (auto self = weak.get())
            self->wallet().ApplyConsentStatus(
                read, ok ? snconsent::Fetch::Ready : snconsent::Fetch::Failed, status);
        });
      });
}

void WalletPage::ApplyConsentStatus(uint32_t read, snconsent::Fetch fetch,
                                    std::optional<snconsent::Status> const& status) {
  // the answer to a read that a newer read or a sign-out superseded: another
  // account's consent, or the one from before a submission
  if (read != consentReadGeneration_) return;
  consentFetch_ = fetch;
  consent_ = status;
  // the flow reads the same consent: the card's state is decided from it
  FeedKeyConsent();
  RebuildConsentPanel();
}

// No consent: sn_consent_none, what signing does and Sign with wallet. A
// consent: whose coldkey it pays, shortened as every coldkey on this page, and
// Change wallet with the next-epoch note, which is also what a signing a moment
// ago reads as, since a consent starts next epoch. Waiting for the wallet while
// a signing is out.
void WalletPage::RebuildConsentPanel() {
  const auto view = snconsent::PanelFor(CanCallApi() && !connectingWallet_, consentFetch_,
                                        consent_, consentSigning_);
  consentView_ = view;
  w_.PayoutConsentPanel().Visibility(view.shown ? Visibility::Visible : Visibility::Collapsed);
  // the card leads Earnings while the key path needs action
  PlaceConsentPanel();
  if (!view.shown) return;
  kit::SetTextOrCollapse(w_.PayoutConsentStatusText(), view.loading  ? Loc("loading")
                                                       : view.failed ? Loc("something_went_wrong")
                                                                     : hstring{});
  hstring line;
  if (view.line == snconsent::Line::None) line = Loc("sn_consent_none");
  if (view.line == snconsent::Line::Active) {
    line = hstring{urnw::Format("sn_consent_active", ShortAddress(view.coldkeySs58))};
  }
  kit::SetTextOrCollapse(w_.PayoutConsentText(), line);
  kit::SetTextOrCollapse(w_.PayoutConsentNote(),
                         view.noteKey.empty() ? hstring{} : Loc(view.noteKey));
  w_.PayoutConsentButton().Visibility(view.buttonKey.empty() ? Visibility::Collapsed
                                                             : Visibility::Visible);
  if (!view.buttonKey.empty()) w_.PayoutConsentButton().Content(LocBox(view.buttonKey));
  w_.PayoutConsentButton().IsEnabled(view.buttonEnabled);
  // the one-tap key's part of the card, and the disclaimer that closes it
  RebuildKeyCard(view);
}

// The panel's button and the Earnings actions menu's item, Sign with wallet
// and Change wallet alike: the wallet first (the chooser every Bittensor flow
// opens with), then the coldkey the consent names, typed and checked before
// any request (EnterConsentColdkey), then the challenge for it.
void WalletPage::OnSignConsent(IInspectable const&, RoutedEventArgs const&) {
  // Use a wallet I already have opens the sheet without the key offer
  // (StartWalletConsent); Change wallet and Sign with wallet offer it while the
  // sdk's card offers a key here
  const bool offerKey = !walletOnlyConsent_;
  walletOnlyConsent_ = false;
  if (consentSigning_ || connectingWallet_ || w_.sheetOpen()) return;
  // before the chooser and the browser: every step of this ends in a server call
  if (!CanCallApi()) {
    RefuseNoSession();
    return;
  }
  auto weak = w_.get_weak();
  ChooseBittensorWallet(w_.get_strong(), [weak](std::string walletId) {
    auto self = weak.get();
    if (!self || walletId.empty()) return;
    EnterConsentColdkey(self, [weak, walletId](std::string coldkeySs58) {
      auto page = weak.get();
      if (!page || coldkeySs58.empty()) return;
      page->wallet().StartConsent(coldkeySs58, walletId);
    });
  }, KeyOfferForConsent(offerKey));
}

// The server's challenge for the typed coldkey (the SDK picks its epochs: from
// the next one until changed). From here until the submission answers, the
// panel says the wallet is awaited.
void WalletPage::StartConsent(std::string const& coldkeySs58, std::string const& walletId) {
  if (consentSigning_) return;
  if (!CanCallApi()) {
    RefuseNoSession();
    return;
  }
  consentSigning_ = true;
  RebuildConsentPanel();
  const uint32_t generation = BeginFlow(consentFlow_, kApiTimeoutMs, [weak = w_.get_weak()] {
    if (auto self = weak.get()) {
      self->wallet().EndConsent();
      self->wallet().Notify(Loc("something_went_wrong"), InfoBarSeverity::Error);
    }
  });
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().api().snNetworkConsentChallenge(
      coldkeySs58, [queue, weak, generation, walletId](
                       std::optional<urnet::SnNetworkConsentChallengeResult> result,
                       std::optional<std::string> err) {
        queue.TryEnqueue([weak, generation, walletId, result, err] {
          if (auto self = weak.get())
            self->wallet().ApplyConsentChallenge(generation, walletId, result, err);
        });
      });
}

// The challenge goes to the wallet as the server issued it: the SDK's result,
// whole, which the session takes verbatim. The wallet has until the challenge
// expires; one that never answers (a closed tab) is an expired request.
void WalletPage::ApplyConsentChallenge(
    uint32_t generation, std::string const& walletId,
    std::optional<urnet::SnNetworkConsentChallengeResult> const& result,
    std::optional<std::string> const& err) {
  if (!SettleFlow(consentFlow_, generation)) {
    urnw::LogWarn("earnings: dropping a payout consent challenge for an abandoned request");
    return;
  }
  if (err || !result) {
    const std::string error =
        err ? *err : std::string("snNetworkConsentChallenge returned no result");
    urnw::LogError("earnings: snNetworkConsentChallenge failed: {}", urnw::LogText(error));
    FailConsent(error, SnErrorText(TransportError(error)));
    return;
  }
  const uint32_t signGeneration = BeginFlow(consentFlow_, kBridgeTimeoutMs, [weak = w_.get_weak()] {
    if (auto self = weak.get()) {
      self->wallet().EndConsent();
      self->wallet().Notify(Loc("sn_consent_expired"), InfoBarSeverity::Error);
    }
  });
  const snconsent::Challenge challenge = snconsent::ChallengeFrom(*result);
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().SignNetworkConsent(
      walletId, *result,
      [queue, weak, signGeneration, challenge](bool ok, std::string address, std::string signature,
                                               std::string message, std::string code,
                                               std::string error) {
        // on whichever thread delivered the hand-back
        queue.TryEnqueue([weak, signGeneration, challenge, ok, address, signature, message, code,
                          error] {
          if (auto self = weak.get()) {
            self->wallet().ApplyConsentSigned(signGeneration, challenge, ok, address, signature,
                                              message, code, error);
          }
        });
      });
}

// The wallet answered. What is submitted is the challenge's own message for the
// coldkey it names (snconsent::SubmissionFor), never another.
void WalletPage::ApplyConsentSigned(uint32_t generation, snconsent::Challenge const& challenge,
                                    bool ok, std::string const& address,
                                    std::string const& signature, std::string const& message,
                                    std::string const& code, std::string const& error) {
  if (!SettleFlow(consentFlow_, generation)) {
    urnw::LogWarn("earnings: dropping a payout consent signature for an abandoned request (ok={})",
                  ok);
    return;
  }
  if (!ok) {
    if (bridge::IsSuperseded(error)) {
      // another wallet flow started: the panel is simply ready again
      urnw::LogInfo("earnings: the payout consent signature was superseded ({})",
                    urnw::LogText(error));
      EndConsent();
      return;
    }
    urnw::LogError("earnings: the payout consent signature failed: {} {}", code,
                   urnw::LogText(error));
    FailConsent(code, error.empty() ? Loc("wallet_connect_failed") : H(error));
    return;
  }
  const auto submission = snconsent::SubmissionFor(challenge, address, message, signature);
  if (!submission) {
    urnw::LogError("earnings: the wallet answered for another message or account; not submitting");
    EndConsent();
    Notify(Loc("sn_consent_failed"), InfoBarSeverity::Error);
    return;
  }
  const uint32_t submitGeneration = BeginFlow(consentFlow_, kApiTimeoutMs, [weak = w_.get_weak()] {
    if (auto self = weak.get()) {
      self->wallet().EndConsent();
      self->wallet().Notify(Loc("something_went_wrong"), InfoBarSeverity::Error);
    }
  });
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().api().snNetworkConsentSubmit(
      submission->coldkeySs58, submission->message, submission->signatureHex,
      [queue, weak, submitGeneration](std::optional<urnet::SnSetWalletResult> result,
                                      std::optional<std::string> err) {
        queue.TryEnqueue([weak, submitGeneration, result, err] {
          if (auto self = weak.get())
            self->wallet().ApplyConsentSubmitted(submitGeneration, result, err);
        });
      });
}

// The server stored the consent, or said why not. A stored consent starts next
// epoch, so the read after it shows the consent active with the next-epoch note.
void WalletPage::ApplyConsentSubmitted(uint32_t generation,
                                       std::optional<urnet::SnSetWalletResult> const& result,
                                       std::optional<std::string> const& err) {
  if (!SettleFlow(consentFlow_, generation)) {
    urnw::LogWarn("earnings: dropping a payout consent submission for an abandoned request");
    return;
  }
  if (err || !result) {
    const std::string error = err ? *err : std::string("snNetworkConsentSubmit returned no result");
    urnw::LogError("earnings: snNetworkConsentSubmit failed: {}", urnw::LogText(error));
    FailConsent(error, SnErrorText(TransportError(error)));
    return;
  }
  if (result->error) {
    urnw::LogError("earnings: the payout consent was refused: {} {}",
                   result->error->code.value_or(std::string()),
                   urnw::LogText(result->error->message));
    FailConsent(result->error->code.value_or(std::string()),
                SnErrorText(SetWalletError(*result->error)));
    return;
  }
  EndConsent();
  LoadConsentStatus();
}

void WalletPage::FailConsent(std::string const& codeOrError, hstring const& fallback) {
  EndConsent();
  const std::string key = snconsent::RefusalKey(codeOrError);
  Notify(key.empty() ? fallback : Loc(key), InfoBarSeverity::Error);
}

void WalletPage::EndConsent() {
  consentSigning_ = false;
  RebuildConsentPanel();
}

void WalletPage::OnClaimTop200(IInspectable const&, RoutedEventArgs const&) {
  if (w_.sheetOpen()) return;
  if (!CanCallApi()) {
    RefuseNoSession();
    return;
  }
  auto& claim = urnw::Top200Claim::Shared();
  if (top200claim::TileClickTaps(top200Drawn_, claim.Snapshot())) claim.Tap();
  ShowTop200Claim();
}

winrt::fire_and_forget WalletPage::ShowTop200Claim() {
  if (top200ClaimSheet_) co_return;
  if (w_.sheetOpen()) {
    urnw::LogInfo("top200 claim: another sheet is open; not opened");
    co_return;
  }
  if (!CanCallApi() || !urnw::Top200Claim::Shared().IsOpen()) {
    RefuseNoSession();
    co_return;
  }
  auto self = w_.get_strong();
  auto alive = alive_;
  std::shared_ptr<urnw::Top200ClaimSheet> sheet;
  self->SetSheetOpen(true);
  try {
    sheet = urnw::Top200ClaimSheet::Create(self->Content().XamlRoot(), self->DispatcherQueue());
    top200ClaimSheet_ = sheet;
    sheet->SetWalletLine(top200WalletWaiting_, top200WalletFailure_);
    ReconcileTop200Showing();
    co_await sheet->Dialog().ShowAsync();
  } catch (winrt::hresult_error const& e) {
    urnw::LogError("top200 claim: the sheet failed to open: {}", urnw::Narrow(std::wstring{e.message()}));
  } catch (...) {
    urnw::LogError("top200 claim: the sheet failed to open");
  }
  self->SetSheetOpen(false);
  if (!*alive) co_return;
  auto& page = self->wallet();
  page.top200ClaimSheet_.reset();
  page.top200WalletFailure_ = hstring{};
  page.ReconcileTop200Showing();
  page.ApplyTop200Claim();
  if (sheet) page.GoToTop200Step(sheet->NextStep());
}

void WalletPage::GoToTop200Step(urnw::Top200ClaimSheet::Next next) {
  using Next = urnw::Top200ClaimSheet::Next;
  switch (next) {
    case Next::None:
      return;
    case Next::SetUpPayouts:
      if (w_.WalletPaneA().Visibility() == Visibility::Visible) {
        w_.PayoutConsentPanel().StartBringIntoView();
        return;
      }
      // the pane with the payout card is folded: the sheet that offers the same
      // key, and the wallets
      StartWalletConsent(/*offerKey=*/true);
      return;
    case Next::SeeBoard:
      ShowProtocolBoard();
      return;
    case Next::SignInWallet:
      StartTop200WalletSign();
      return;
  }
}

// The approval of the spot's key, in the wallet that holds the payout key: the
// chooser every Bittensor flow opens with, then the message the sdk asks for,
// verbatim. Backing out goes back to the screen, and costs nothing.
void WalletPage::StartTop200WalletSign() {
  const auto now = urnw::Top200Claim::Shared().Snapshot();
  if (!now || top200claim::ActionFor(now->action) != top200claim::Action::SignInWallet ||
      now->walletMessage.empty() || now->walletAddress.empty()) {
    ShowTop200Claim();
    return;
  }
  auto weak = w_.get_weak();
  ChooseBittensorWallet(w_.get_strong(), [weak, message = now->walletMessage,
                                          coldkey = now->walletAddress](std::string walletId) {
    auto self = weak.get();
    if (!self) return;
    if (walletId.empty()) {
      self->wallet().ShowTop200Claim();
      return;
    }
    self->wallet().AskTop200Wallet(walletId, message, coldkey);
  });
}

void WalletPage::AskTop200Wallet(std::string const& walletId, std::string const& message,
                                 std::string const& coldkeySs58) {
  if (!CanCallApi()) {
    RefuseNoSession();
    return;
  }
  const std::string hint = bittensor::BrowserHintKey(walletId);
  if (hint == "bittensor_continue_in_browser") {
    top200WalletWaiting_ = hstring{urnw::Format("bittensor_continue_in_browser",
                                                Widen(urnet::bittensorWalletDisplayName(walletId)))};
  } else {
    top200WalletWaiting_ = hint.empty() ? Loc("sn_consent_signing") : Loc(hint);
  }
  top200WalletFailure_ = hstring{};
  const uint32_t generation = BeginFlow(top200Flow_, kTop200SignTimeoutMs, [weak = w_.get_weak()] {
    if (auto self = weak.get()) {
      self->wallet().EndTop200WalletSign(Loc("bittensor_error_challenge_expired"));
    }
  });
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().SignFleetAuthorization(
      walletId, message, coldkeySs58,
      [queue, weak, generation](bool ok, std::string signature, std::string code, std::string error) {
        // on whichever thread delivered the hand-back
        urnw::LogInfo("top200 claim: the wallet answered (ok={}) {}", ok, code);
        queue.TryEnqueue([weak, generation, ok, signature, error] {
          if (auto self = weak.get()) self->wallet().ApplyTop200Signed(generation, ok, signature, error);
        });
      });
  // the screen again, which waits for the wallet and shows what follows
  ShowTop200Claim();
}

void WalletPage::ApplyTop200Signed(uint32_t generation, bool ok, std::string const& signature,
                                   std::string const& error) {
  if (!SettleFlow(top200Flow_, generation)) {
    urnw::LogWarn("earnings: dropping a Top 200 key approval for an abandoned request (ok={})", ok);
    return;
  }
  if (ok) {
    // the sdk checks it against its own message, and says so when it doesn't fit
    urnw::Top200Claim::Shared().SubmitWalletSignature(signature);
    EndTop200WalletSign(hstring{});
    return;
  }
  // another wallet flow started: the screen is simply ready again
  if (bridge::IsSuperseded(error)) {
    EndTop200WalletSign(hstring{});
    return;
  }
  EndTop200WalletSign(error.empty() ? Loc("wallet_connect_failed") : H(error));
}

void WalletPage::EndTop200WalletSign(hstring const& failure) {
  top200WalletWaiting_ = hstring{};
  top200WalletFailure_ = failure;
  if (top200ClaimSheet_) {
    top200ClaimSheet_->SetWalletLine(top200WalletWaiting_, top200WalletFailure_);
    top200ClaimSheet_->Refresh();
    return;
  }
  // the screen was left meanwhile: said on Earnings, once
  top200WalletFailure_ = hstring{};
  if (!failure.empty()) Notify(failure, InfoBarSeverity::Error);
}

void WalletPage::OnSignTop200(IInspectable const&, RoutedEventArgs const&) {
  ShowTop200Sign(std::string(), /*linkInvalid=*/false);
}

winrt::fire_and_forget WalletPage::ShowTop200Sign(std::string prefill, bool linkInvalid) {
  if (top200SignSheet_) {
    top200SignSheet_->Prefill(prefill, linkInvalid);
    co_return;
  }
  if (w_.sheetOpen()) {
    urnw::LogInfo("top200 sign: another sheet is open; not opened");
    co_return;
  }
  auto self = w_.get_strong();
  self->SetSheetOpen(true);
  try {
    self->wallet().top200SignSheet_ = urnw::Top200SignSheet::Create(
        self->Content().XamlRoot(), self->DispatcherQueue(), std::move(prefill), linkInvalid);
    co_await self->wallet().top200SignSheet_->Dialog().ShowAsync();
  } catch (winrt::hresult_error const& e) {
    urnw::LogError("top200 sign: the sheet failed to open: {}",
                   urnw::Narrow(std::wstring{e.message()}));
  } catch (...) {
    urnw::LogError("top200 sign: the sheet failed to open");
  }
  self->wallet().top200SignSheet_.reset();
  self->SetSheetOpen(false);
}

void WalletPage::OpenProtocolSite() { OpenUrl(kUrXyzUrl); }

// ---- the one-tap Bittensor key (apple/BTEASY.md, flows 1 to 3) ----------------
//
// The sdk's BittensorLocalKeyFlow decides every state, offer, disclaimer and
// signature; the page feeds it the consent read, the epoch, the guest flag and
// the Top 200 registration, runs its calls from the card and the Key screen,
// and draws what GetCard says (BittensorKeyViews.h) where the payout consent
// panel is. The key's store is BittensorKeyStore.h's.

void WalletPage::OpenKeyFlow() {
  if (!CanCallApi()) return;
  std::string networkId;
  if (auto jwt = Sdk().ParsedJwt(); jwt && jwt->NetworkId) networkId = *jwt->NetworkId;
  if (networkId.empty()) {
    CloseKeyFlow();
    return;
  }
  if (keyFlow_ && keyNetworkId_ == networkId) {
    // a visit reads the store again: the key returns after a sign-out, a crash
    // or a reinstall
    FeedKeyConsent();
    try {
      keyFlow_->reload();
    } catch (std::exception const& e) {
      urnw::LogWarn("earnings: the key flow's reload failed: {}", e.what());
    }
    return;
  }
  CloseKeyFlow();
  // A change from any flow makes the page read its current one, on the UI
  // thread: the listener fires on whichever thread the sdk publishes on.
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  auto alive = alive_;
  SetBittensorKeyFlowListener([queue, weak, alive] {
    queue.TryEnqueue([weak, alive] {
      if (!*alive) return;
      if (auto self = weak.get()) self->wallet().ReadKeyFlow();
    });
  });
  try {
    auto flow = std::make_shared<urnet::BittensorLocalKeyFlow>(NewBittensorKeyFlow(&Sdk().api(), networkId));
    if (!*flow) {
      urnw::LogError("earnings: the key flow could not be made");
      return;
    }
    keyFlow_ = std::move(flow);
    keyNetworkId_ = networkId;
    keyLinkGeneration_ = 0;
    keySub_ = ListenToBittensorKeyFlow(*keyFlow_);
  } catch (std::exception const& e) {
    urnw::LogError("earnings: the key flow could not be made: {}", e.what());
    return;
  }
  FeedKeyConsent();
  ReadKeyFlow();
}

void WalletPage::CloseKeyFlow() {
  // a Key screen still up closes, and a phrase only in memory is let go
  if (keySheet_) keySheet_->CloseNow();
  keySub_.reset();
  if (keyFlow_) {
    try {
      keyFlow_->close();
    } catch (std::exception const& e) {
      urnw::LogWarn("earnings: closing the key flow failed: {}", e.what());
    }
  }
  keyFlow_.reset();
  keyNetworkId_.clear();
  keyCard_.reset();
  keyLinkGeneration_ = 0;
  keyScreenPending_ = false;
  keyBackupReminder_ = false;
  if (keyReminderTimer_) keyReminderTimer_.Stop();
  ApplyKeyBanner();
  ApplyKeyWalletCard();
}

void WalletPage::FeedKeyConsent() {
  if (!keyFlow_) return;
  try {
    // a guest network has no login to come back to: no key, only the wallet flow
    const auto jwt = Sdk().ParsedJwt();
    keyFlow_->setGuest((jwt && jwt->GuestMode) || Balance().Current().guest);
    switch (consentFetch_) {
      case snconsent::Fetch::Ready:
        if (consent_ && consent_->active) {
          keyFlow_->setConsent(true, consent_->coldkeySs58, consent_->fromEpoch);
        } else {
          keyFlow_->setConsent(false, std::string(), 0);
        }
        break;
      case snconsent::Fetch::Failed:
        // unknown, which is not "no consent"
        keyFlow_->setConsentUnavailable();
        break;
      case snconsent::Fetch::Idle:
      case snconsent::Fetch::Loading:
        // not read yet: the flow keeps what the last read said
        break;
    }
    keyFlow_->setCurrentEpoch(schedule_ ? schedule_->epoch : 0);
    keyFlow_->setTop200Registered(keyTop200Registered_);
  } catch (std::exception const& e) {
    urnw::LogWarn("earnings: feeding the key flow failed: {}", e.what());
  }
}

void WalletPage::ReadKeyFlow() {
  std::optional<urnet::BittensorLocalKeyCard> card;
  if (keyFlow_) {
    try {
      card = keyFlow_->getCard();
    } catch (std::exception const& e) {
      urnw::LogWarn("earnings: reading the key card failed: {}", e.what());
    }
  }
  keyCard_ = card;
  // a consent this flow got accepted: the consent and the earnings are read again
  if (keyCard_ && keyCard_->link_generation != keyLinkGeneration_) {
    keyLinkGeneration_ = keyCard_->link_generation;
    LoadWallet();
  }
  // saved or deleted since the last look: a reminder still waited for is not
  const bool backupReminder = keyCard_ && keyCard_->backup_reminder;
  const bool reminderEnded = keyBackupReminder_ && !backupReminder;
  keyBackupReminder_ = backupReminder;
  RebuildConsentPanel();
  ApplyKeyBanner();
  ApplyKeyWalletCard();
  RebuildPayoutLine();
  ApplyClaimDisclaimers();
  if (reminderEnded) ApplyKeyReminder();
  if (keySheet_) keySheet_->Refresh();
  // Back up first, or the reminder, asked for the Key screen before the flow was here
  if (keyScreenPending_ && keyCard_) {
    keyScreenPending_ = false;
    OpenKeyScreen();
  }
}

bool WalletPage::KeyPaysThisDevice() const {
  // the sdk says the consent pays the key in this app's store
  return keyCard_ && keyCard_->pays_key_on_this_device;
}

void WalletPage::RebuildKeyCard(snconsent::PanelView const& view) {
  auto host = w_.PayoutKeyHost();
  if (!keyCard_) {
    host.Children().Clear();
    host.Visibility(Visibility::Collapsed);
    btkeyviews::ShowFundsDisclaimer(w_.PayoutKeyDisclaimerHost(), btkey::kDisclaimerNone, false);
    return;
  }
  urnet::BittensorLocalKeyCard const& card = *keyCard_;
  const btkey::ConsentLine line = view.line == snconsent::Line::None     ? btkey::ConsentLine::None
                                  : view.line == snconsent::Line::Active ? btkey::ConsentLine::Active
                                                                         : btkey::ConsentLine::Unknown;
  const btkey::CardLayout layout = btkey::CardLayoutFor(line, card.state, card.shows_key_path);
  if (layout.body != btkey::CardBody::WalletCard) {
    // the key's body takes the place of the panel's own lines and button
    w_.PayoutConsentText().Visibility(Visibility::Collapsed);
    w_.PayoutConsentNote().Visibility(Visibility::Collapsed);
    w_.PayoutConsentButton().Visibility(Visibility::Collapsed);
  } else if (card.owner_only && view.line != snconsent::Line::Hidden) {
    // a session without the network credential can't choose the payout wallet
    kit::SetTextOrCollapse(w_.PayoutConsentNote(), Loc("sn_consent_owner_only"));
    w_.PayoutConsentButton().Visibility(Visibility::Collapsed);
  }
  auto weak = w_.get_weak();
  auto alive = alive_;
  auto page = [weak, alive](auto&& run) {
    return [weak, alive, run]() {
      if (!*alive) return;
      if (auto self = weak.get()) run(self->wallet());
    };
  };
  btkeyviews::CardActions actions;
  actions.setUp = page([](WalletPage& wallet) { wallet.OnKeyAction(KeyAction::SetUp); });
  actions.saveFirst = page([](WalletPage& wallet) { wallet.OnKeyAction(KeyAction::SaveFirst); });
  actions.finishSetup = page([](WalletPage& wallet) { wallet.OnKeyAction(KeyAction::FinishSetup); });
  actions.openKeyScreen = page([](WalletPage& wallet) { wallet.OpenKeyScreen(); });
  actions.useWallet = page([](WalletPage& wallet) { wallet.StartWalletConsent(/*offerKey=*/false); });
  actions.changeWallet = page([](WalletPage& wallet) { wallet.StartWalletConsent(/*offerKey=*/true); });
  actions.reload = page([](WalletPage& wallet) {
    if (!wallet.keyFlow_) return;
    try {
      wallet.keyFlow_->reload();
    } catch (std::exception const& e) {
      urnw::LogWarn("earnings: the key flow's reload failed: {}", e.what());
    }
  });
  actions.convert = page([](WalletPage& wallet) { wallet.ShowConvertSheet(); });
  btkeyviews::DrawCard(host, layout, card, actions);
  host.Visibility(host.Children().Size() > 0 ? Visibility::Visible : Visibility::Collapsed);
  // the sdk's disclaimer closes the card, whatever its body
  btkeyviews::ShowFundsDisclaimer(w_.PayoutKeyDisclaimerHost(), card.funds_disclaimer, false);
}

void WalletPage::ApplyKeyBanner() {
  auto host = w_.BittensorKeyBannerHost();
  host.Children().Clear();
  if (!keyCard_ || !keyCard_->backup_reminder) {
    host.Visibility(Visibility::Collapsed);
    return;
  }
  host.Children().Append(btkeyviews::MakeBackupBanner([weak = w_.get_weak(), alive = alive_] {
    if (!*alive) return;
    if (auto self = weak.get()) self->wallet().OpenKeyScreen();
  }));
  host.Visibility(Visibility::Visible);
}

void WalletPage::PlaceConsentPanel() {
  auto stack = w_.WalletPaneAStack().Children();
  auto panel = w_.PayoutConsentPanel();
  // right under the backup banner while the sdk shows the key path (no
  // consent, or setup cut short); after settlement v2, its old place, otherwise
  const bool lead = keyCard_ && keyCard_->shows_key_path;
  UIElement anchor = lead ? UIElement(w_.BittensorKeyBannerHost()) : UIElement(w_.SettlementV2Panel());
  uint32_t index = 0;
  uint32_t anchorIndex = 0;
  if (!stack.IndexOf(panel, index) || !stack.IndexOf(anchor, anchorIndex)) return;
  if (index == anchorIndex + 1) return;
  stack.RemoveAt(index);
  if (!stack.IndexOf(anchor, anchorIndex)) {
    stack.InsertAt(index, panel);
    return;
  }
  stack.InsertAt(anchorIndex + 1, panel);
}

void WalletPage::ApplyKeyWalletCard() {
  // the not-connected hint's line while the wallet read says no wallet at all
  // is attached, so nothing can be paid out (ApplyWalletPayout)
  kit::SetTextOrCollapse(w_.WalletNoPayoutText(),
                         !snWallet_ && walletNone_ ? Loc("wallet_none_no_payout") : hstring{});
  if (snWallet_) {
    // a wallet read: the card is the wallet's, as before, with Disconnect
    // wallet under Change wallet while the read says it can be disconnected
    keyWalletCardShown_ = false;
    w_.ChangeWalletButton().Visibility(Visibility::Visible);
    w_.DisconnectWalletButton().Visibility(walletDisconnectable_ ? Visibility::Visible
                                                                 : Visibility::Collapsed);
    w_.WalletConnectedNote().Text(Loc("wallet_connected_to_protocol"));
    return;
  }
  const bool key = keyCard_ && !keyCard_->stored_address.empty();
  if (!key) {
    if (!keyWalletCardShown_) return;
    // the key went: the card is the disconnected one ApplySnWallet draws
    keyWalletCardShown_ = false;
    w_.ChangeWalletButton().Visibility(Visibility::Visible);
    w_.DisconnectWalletButton().Visibility(Visibility::Collapsed);
    w_.WalletConnectedNote().Text(Loc("wallet_connected_to_protocol"));
    w_.WalletConnectedPanel().Visibility(Visibility::Collapsed);
    w_.WalletDisconnectedPanel().Visibility(Visibility::Visible);
    kit::SetTextOrCollapse(w_.WalletStatusText(),
                           walletState_ == Fetch::Failed ? Loc("something_went_wrong") : hstring{});
    return;
  }
  // the key on this device in place of Connect Bittensor wallet
  keyWalletCardShown_ = true;
  const bool linked = keyCard_->state == btkey::kStateSaveLaterLinked;
  w_.WalletConnectedPanel().Visibility(Visibility::Visible);
  w_.WalletDisconnectedPanel().Visibility(Visibility::Collapsed);
  w_.ManualAddressPanel().Visibility(Visibility::Collapsed);
  w_.WalletAddressText().Text(H(keyCard_->stored_address));
  w_.WalletConnectedNote().Text(Loc(linked ? "wallet_connected_to_protocol" : "bittensor_key_card_not_linked"));
  w_.ChangeWalletButton().Visibility(Visibility::Collapsed);
  w_.DisconnectWalletButton().Visibility(Visibility::Collapsed);
  kit::SetTextOrCollapse(w_.WalletStatusText(), hstring{ShortAddress(keyCard_->stored_address)});
}

void WalletPage::OnKeyAction(KeyAction action) {
  if (!keyFlow_ || !keyCard_) return;
  if (!CanCallApi()) {
    RefuseNoSession();
    return;
  }
  // a new key replaces the payout wallet in force from the next epoch: the
  // warning first, then the same action with the replacement confirmed
  if (keyCard_->replaces_payout_wallet) {
    ConfirmKeyReplacement(action);
    return;
  }
  RunKeyAction(action, /*replaceConfirmed=*/false);
}

winrt::fire_and_forget WalletPage::ConfirmKeyReplacement(KeyAction action) {
  if (!keyCard_ || w_.sheetOpen()) co_return;
  auto self = w_.get_strong();
  auto alive = alive_;
  const bool confirmed = co_await btkeysheets::ConfirmReplacePayoutWallet(self, keyCard_->address);
  if (!confirmed || !*alive) co_return;
  self->wallet().RunKeyAction(action, /*replaceConfirmed=*/true);
}

void WalletPage::RunKeyAction(KeyAction action, bool replaceConfirmed) {
  if (!keyFlow_) return;
  try {
    switch (action) {
      case KeyAction::SetUp:
        // the one tap: a new key, stored and read back, then signed with
        keyFlow_->setUpPayouts(replaceConfirmed);
        break;
      case KeyAction::FinishSetup:
        // the stored key signs: where a setup cut short resumes
        keyFlow_->finishSetup(replaceConfirmed);
        break;
      case KeyAction::SaveFirst:
        // a new key in memory only, and the Key screen; nothing written or signed
        keyFlow_->saveFirst(replaceConfirmed);
        ShowKeySheet();
        break;
    }
  } catch (std::exception const& e) {
    urnw::LogWarn("earnings: the key action failed: {}", e.what());
  }
  ReadKeyFlow();
}

void WalletPage::OpenKeyScreen() {
  if (!keyFlow_) return;
  try {
    // the stored key's screen, hidden
    keyFlow_->openScreen();
  } catch (std::exception const& e) {
    urnw::LogWarn("earnings: opening the Key screen failed: {}", e.what());
    return;
  }
  ShowKeySheet();
}

void WalletPage::OpenKeyScreenWhenReady() {
  if (keyFlow_ && keyCard_) {
    OpenKeyScreen();
    return;
  }
  // the Earnings load the navigation started makes the flow, then opens it
  keyScreenPending_ = true;
}

void WalletPage::StartWalletConsent(bool offerKey) {
  walletOnlyConsent_ = !offerKey;
  OnSignConsent(nullptr, nullptr);
}

pages::WalletKeyOffer WalletPage::KeyOfferForConsent(bool offerKey) {
  pages::WalletKeyOffer offer;
  // Change wallet offers a key on this device while the sdk's card offers one
  if (!offerKey || !keyFlow_ || !keyCard_ || !keyCard_->offers_set_up) return offer;
  offer.disclaimer = KeyDisclaimerAt(btkey::kPlaceChangeWallet);
  // after the sheet has closed: the one tap, with the replace warning first
  offer.createKey = [weak = w_.get_weak(), alive = alive_] {
    if (!*alive) return;
    if (auto self = weak.get()) self->wallet().OnKeyAction(KeyAction::SetUp);
  };
  return offer;
}

winrt::fire_and_forget WalletPage::ShowKeySheet() {
  if (keySheet_ || w_.sheetOpen() || !keyFlow_) co_return;
  std::optional<urnet::BittensorLocalKeyScreen> screen;
  try {
    screen = keyFlow_->getScreen();
  } catch (std::exception const& e) {
    urnw::LogWarn("earnings: reading the Key screen failed: {}", e.what());
  }
  if (!screen || !screen->open) co_return;
  auto self = w_.get_strong();
  auto alive = alive_;
  auto flow = keyFlow_;
  HWND hwnd{};
  if (auto native = self.try_as<::IWindowNative>()) native->get_WindowHandle(&hwnd);
  self->SetSheetOpen(true);
  try {
    keySheet_ = urnw::BittensorKeySheet::Create(self->Content().XamlRoot(), self->DispatcherQueue(), hwnd, flow);
    if (!keySheet_->Finished()) co_await keySheet_->Dialog().ShowAsync();
  } catch (winrt::hresult_error const& e) {
    urnw::LogError("earnings: the Key screen failed to open: {}", urnw::Narrow(std::wstring{e.message()}));
  } catch (...) {
    urnw::LogError("earnings: the Key screen failed to open");
  }
  // Leaving: a phrase only in memory is discarded, and nothing was paid to it.
  try {
    flow->closeScreen();
  } catch (...) {
  }
  self->SetSheetOpen(false);
  if (!*alive) co_return;
  self->wallet().keySheet_.reset();
  self->wallet().ReadKeyFlow();
}

winrt::fire_and_forget WalletPage::ShowConvertSheet() {
  if (convertSheet_ || w_.sheetOpen()) co_return;
  if (!CanCallApi() || !Sdk().spaceReady()) {
    RefuseNoSession();
    co_return;
  }
  auto self = w_.get_strong();
  auto alive = alive_;
  self->SetSheetOpen(true);
  try {
    convertSheet_ = urnw::BittensorConvertSheet::Create(self->Content().XamlRoot(), self->DispatcherQueue(),
                                                        Sdk().space());
    if (convertSheet_) {
      co_await self->wallet().convertSheet_->Dialog().ShowAsync();
    } else {
      Notify(Loc("something_went_wrong"), InfoBarSeverity::Error);
    }
  } catch (winrt::hresult_error const& e) {
    urnw::LogError("earnings: the convert sheet failed to open: {}", urnw::Narrow(std::wstring{e.message()}));
  } catch (...) {
    urnw::LogError("earnings: the convert sheet failed to open");
  }
  self->SetSheetOpen(false);
  if (!*alive) co_return;
  // closes the controller with it; a conversion already sent goes on
  self->wallet().convertSheet_.reset();
}

void WalletPage::OnWindowActivated() {
  if (convertSheet_) convertSheet_->CheckNow();
}

void WalletPage::OnWindowDeactivated() {
  // the words hide when the window loses focus or stops presenting
  if (keySheet_) {
    keySheet_->HideWords();
    return;
  }
  if (!keyFlow_) return;
  try {
    keyFlow_->hide();
  } catch (...) {
  }
}

void WalletPage::CloseKeyScreenForHide() {
  if (keySheet_) keySheet_->CloseNow();
  // its Leave question goes back a step when it is closed, so not with the rest
  if (top200ClaimSheet_) top200ClaimSheet_->CloseNow();
}

std::string WalletPage::KeyDisclaimerAt(std::string_view place) const {
  try {
    if (keyFlow_) return keyFlow_->fundsDisclaimerAt(std::string(place));
    // no flow for a network: ask one made only to ask, which signs nothing
    urnet::BittensorLocalKeyFlow asking = NewBittensorKeyFlow(nullptr, ownNetworkId_);
    if (!asking) return std::string();
    std::string disclaimer = asking.fundsDisclaimerAt(std::string(place));
    asking.close();
    return disclaimer;
  } catch (std::exception const& e) {
    urnw::LogWarn("earnings: reading the funds disclaimer failed: {}", e.what());
  }
  return std::string();
}

// The one local notification of an unsaved key, when its first epoch becomes
// claimable (the sdk's Reminder). Windows has no notification the system
// delivers later for this app, so the page posts it (btkey::ReminderStepFor):
// at the sdk's moment while the app runs, or on the first read after it.
void WalletPage::ApplyKeyReminder() {
  if (!keyFlow_) return;
  int64_t ledgerClaimable = 0;
  for (auto const& account : v2Accounts_) {
    if (account.claimableRao > 0) ledgerClaimable += account.claimableRao;
  }
  const bool claimable = claimsTotal_.claimable_rao > 0 || ledgerClaimable > 0 ||
                         (claimStatus_ && !claimStatus_->error && claimStatus_->claimable_rao > 0);
  std::optional<urnet::BittensorLocalKeyReminder> reminder;
  try {
    reminder = keyFlow_->reminder(schedule_ ? schedule_->epoch : 0, schedule_ ? schedule_->claimOpenMillis : 0,
                                  schedule_ ? schedule_->epochBlocks : 0, claimable);
  } catch (std::exception const& e) {
    urnw::LogWarn("earnings: the key reminder failed: {}", e.what());
    return;
  }
  if (!reminder) return;
  switch (btkey::ReminderStepFor(reminder->action)) {
    case btkey::ReminderStep::Arm: {
      const int64_t delay = reminder->at_millis - NowMillis();
      if (delay <= 0) {
        PostKeyReminder();
        return;
      }
      if (!keyReminderTimer_) {
        keyReminderTimer_ = w_.DispatcherQueue().CreateTimer();
        keyReminderTimer_.IsRepeating(false);
        keyReminderTimer_.Tick([weak = w_.get_weak(), alive = alive_](auto const&, auto const&) {
          if (!*alive) return;
          // the moment came: the sdk is asked again, and says deliver now if it still holds
          if (auto self = weak.get()) self->wallet().ApplyKeyReminder();
        });
      }
      keyReminderTimer_.Stop();
      keyReminderTimer_.Interval(std::chrono::milliseconds(delay));
      keyReminderTimer_.Start();
      return;
    }
    case btkey::ReminderStep::PostNow:
      PostKeyReminder();
      return;
    case btkey::ReminderStep::Disarm:
      if (keyReminderTimer_) keyReminderTimer_.Stop();
      return;
    case btkey::ReminderStep::Nothing:
      return;
  }
}

void WalletPage::PostKeyReminder() {
  if (keyReminderTimer_) keyReminderTimer_.Stop();
  if (!keyFlow_) return;
  // the tray's notification; its click opens Earnings with the Key screen. Only
  // one that went out is reported, and nothing repeats after it.
  if (!PostBittensorKeyReminder()) return;
  try {
    keyFlow_->reminderDelivered();
  } catch (...) {
  }
}

// ---- claims through the relay (sn_claim_relay.go; the mocks' flow 4) -----------
//
// URnetwork claims every consented network's settlement v2 balance and pays the
// gas: by itself once it is worth the automatic threshold, and on Claim now, at
// most once a period for each coldkey. The sdk's SnClaimStatus decides who
// claims and why a balance waits; the tile and the claim sheet word it, and the
// device's own claim with its gas key stays as the fallback.

void WalletPage::LoadClaimStatus() {
  if (!CanCallApi() || !Sdk().hasDevice()) return;
  const uint32_t read = ++claimStatusGeneration_;
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().device().snClaimStatus([queue, weak, read](std::optional<urnet::SnClaimStatusResult> result,
                                                   std::optional<std::string> err) {
    if (err) urnw::LogWarn("earnings: snClaimStatus failed: {}", urnw::LogText(*err));
    std::optional<urnet::SnClaimStatusResult> status;
    if (!err) status = result;
    queue.TryEnqueue([weak, read, status] {
      if (auto self = weak.get()) self->wallet().ApplyClaimStatus(read, status);
    });
  });
}

void WalletPage::ApplyClaimStatus(uint32_t read, std::optional<urnet::SnClaimStatusResult> status) {
  // the answer to a read that a newer read or a sign-out superseded
  if (read != claimStatusGeneration_) return;
  claimStatus_ = std::move(status);
  RebuildV2Section();
  ApplyKeyReminder();
}

bool WalletPage::RelayTileShows() const {
  // With no wallet on this device the sdk says whether the tile shows what the
  // relay claims for the network's consent; with an error the balances are
  // unavailable, never zero.
  return claimStatus_ && !claimStatus_->error && claimStatus_->shows_tile;
}

void WalletPage::ApplyRelayToV2Section(snpayout::LedgerSectionView const&) {
  auto host = w_.SettlementV2RelayHost();
  const bool tile = w_.SettlementV2Panel().Visibility() == Visibility::Visible;
  const bool relay = tile && claimStatus_ && !claimStatus_->error &&
                     (claimStatus_->action != btkey::kActionNone || 0 < claimStatus_->claimable_rao ||
                      claimStatus_->shows_claimed);
  if (!relay) {
    host.Children().Clear();
    host.Visibility(Visibility::Collapsed);
    ApplyClaimDisclaimers();
    return;
  }
  auto weak = w_.get_weak();
  auto alive = alive_;
  btkeyviews::DrawRelaySection(
      host, *claimStatus_, /*inSheet=*/false,
      [weak, alive] {
        if (!*alive) return;
        if (auto self = weak.get()) self->wallet().OpenClaimRelaySheet();
      },
      [weak, alive] {
        if (!*alive) return;
        // the device's own claim, with its gas key: the v2 claim dialog
        if (auto self = weak.get()) self->wallet().OnClaimV2(nullptr, nullptr);
      });
  host.Visibility(Visibility::Visible);
  // the relay's Claim now takes the place of the device's own Claim, which
  // stays as the self-claim link while URnetwork isn't claiming
  w_.SettlementV2ClaimButton().Visibility(Visibility::Collapsed);
  ApplyClaimDisclaimers();
}

void WalletPage::ApplyClaimDisclaimers() {
  // The claim tiles share Earnings with the payout card, and the disclaimer
  // shows once a screen: the sdk names the claim card's (ClaimFundsDisclaimer),
  // none while the payout card has one. The first claim tile shown carries it:
  // the unclaimed tile while a wallet is read, else settlement v2's.
  const std::string disclaimer = keyCard_ ? keyCard_->claim_funds_disclaimer : std::string();
  const bool v1Shown = w_.UnclaimedPanel().Visibility() == Visibility::Visible;
  const bool v2Shown = w_.SettlementV2Panel().Visibility() == Visibility::Visible;
  btkeyviews::ShowFundsDisclaimer(w_.UnclaimedDisclaimerHost(), v1Shown ? disclaimer : std::string(), false);
  btkeyviews::ShowFundsDisclaimer(w_.SettlementV2DisclaimerHost(),
                                  !v1Shown && v2Shown ? disclaimer : std::string(), false);
}

winrt::fire_and_forget WalletPage::OpenClaimRelaySheet() {
  if (w_.sheetOpen() || relaySheet_) co_return;
  auto self = w_.get_strong();
  auto alive = alive_;
  auto queue = self->DispatcherQueue();
  // the claim sheet's own disclaimer, from the sdk: claims land on the
  // consent's coldkey, wherever its key is
  const std::string disclaimer = KeyDisclaimerAt(btkey::kPlaceClaimSheet);
  urnw::ClaimRelaySheet::ClaimNow claimNow = [queue](std::string coldkey,
                                                    urnw::ClaimRelaySheet::ClaimNowDone done) {
    if (!Sdk().hasDevice()) {
      done(std::nullopt, std::string());
      return;
    }
    Sdk().device().snClaimNow(coldkey, [queue, done](std::optional<urnet::SnClaimNowResult> result,
                                                      std::optional<std::string> err) {
      if (err) urnw::LogWarn("earnings: snClaimNow failed: {}", urnw::LogText(*err));
      // the sdk's message is Go's text or its English: the log's, never the
      // sheet's (owner decision 5)
      if (result && result->error) {
        urnw::LogWarn("earnings: Claim now failed ({}): {}", result->error->code.value_or(std::string()),
                      urnw::LogText(result->error->message));
      }
      // a call to the device that failed reads by its kind, read here as the
      // callback runs; its text is the log's
      const std::string errorKind = urnw::apierror::FailureOf(err).kind;
      std::optional<urnet::SnClaimNowResult> answer;
      if (!err) answer = result;
      queue.TryEnqueue([done, answer, errorKind] { done(answer, errorKind); });
    });
  };
  // the claim status read again after a Claim now that may have been asked for
  urnw::ClaimRelaySheet::ReadStatus readStatus = [queue](urnw::ClaimRelaySheet::ReadStatusDone done) {
    if (!Sdk().hasDevice()) {
      done(std::nullopt);
      return;
    }
    Sdk().device().snClaimStatus([queue, done](std::optional<urnet::SnClaimStatusResult> result,
                                               std::optional<std::string> err) {
      if (err) urnw::LogWarn("earnings: snClaimStatus failed: {}", urnw::LogText(*err));
      std::optional<urnet::SnClaimStatusResult> status;
      if (!err) status = result;
      queue.TryEnqueue([done, status] { done(status); });
    });
  };
  self->SetSheetOpen(true);
  try {
    relaySheet_ = urnw::ClaimRelaySheet::Create(self->Content().XamlRoot(), claimStatus_, disclaimer, claimNow,
                                                readStatus);
    co_await relaySheet_->Dialog().ShowAsync();
  } catch (winrt::hresult_error const& e) {
    urnw::LogError("earnings: the claim sheet failed to open: {}", urnw::Narrow(std::wstring{e.message()}));
  } catch (...) {
    urnw::LogError("earnings: the claim sheet failed to open");
  }
  self->SetSheetOpen(false);
  if (!*alive) co_return;
  auto& page = self->wallet();
  const bool selfClaim = page.relaySheet_ && page.relaySheet_->SelfClaimChosen();
  const bool answered = page.relaySheet_ && page.relaySheet_->ClaimNowAnswered();
  page.relaySheet_.reset();
  if (answered) page.LoadClaimStatus();
  // the self-claim link: the gas-key claim, now this sheet has closed
  if (selfClaim) page.OnClaimV2(nullptr, nullptr);
}

// ---- network reliability -------------------------------------------------

void WalletPage::ApplyReliability(std::optional<urnet::ReliabilityWindow> window, Fetch state) {
  if (!providingEnabled_) {
    // providing is off: the chart hides and the group says so, the same gate
    // and message as the stats widget
    w_.ReliabilityStatusText().Text(Loc("providing_disabled"));
    w_.ReliabilityStatusText().Visibility(Visibility::Visible);
    w_.ReliabilityCard().Visibility(Visibility::Collapsed);
    return;
  }
  reliability_ = window;
  auto panel = w_.ReliabilityPanel();
  panel.Children().Clear();
  // an empty card is a bar of nothing sitting under its own status line
  w_.ReliabilityCard().Visibility(Visibility::Collapsed);

  if (state == Fetch::Failed) {
    w_.ReliabilityStatusText().Text(Loc("something_went_wrong"));
    w_.ReliabilityStatusText().Visibility(Visibility::Visible);
    return;
  }
  if (!reliability_) {
    w_.ReliabilityStatusText().Text(Loc("site_app_no_reliability"));
    w_.ReliabilityStatusText().Visibility(Visibility::Visible);
    return;
  }
  w_.ReliabilityStatusText().Visibility(Visibility::Collapsed);
  w_.ReliabilityCard().Visibility(Visibility::Visible);
  auto const& rw = *reliability_;

  // the two figures the window is summarised by
  Grid stats;
  stats.ColumnSpacing(24);
  stats.ColumnDefinitions().Append(StarColumn());
  stats.ColumnDefinitions().Append(StarColumn());
  wchar_t meanBuf[32];
  std::swprintf(meanBuf, std::size(meanBuf), L"%.2f", rw.mean_reliability_weight);
  StackPanel meanCell;
  meanCell.Children().Append(MakeText(Loc("average_reliability"), 12, colors::MutedBrush()));
  meanCell.Children().Append(MakeValue(hstring{meanBuf}));
  Grid::SetColumn(meanCell, 0);
  stats.Children().Append(meanCell);
  StackPanel clientCell;
  clientCell.Children().Append(MakeText(Loc("total_clients"), 12, colors::MutedBrush()));
  clientCell.Children().Append(
      MakeValue(hstring{std::to_wstring(rw.max_total_client_count)}));
  Grid::SetColumn(clientCell, 1);
  stats.Children().Append(clientCell);
  panel.Children().Append(stats);

  std::vector<double> weights;
  if (rw.reliability_weights) weights = *rw.reliability_weights;
  std::vector<double> clients;
  if (rw.total_client_counts) {
    for (int64_t v : *rw.total_client_counts) clients.push_back(static_cast<double>(v));
  }
  if (weights.size() >= 2 || clients.size() >= 2) {
    // how the window draws (urnet::ReliabilityChart): an excused bucket, a
    // network-wide event that counts against no one, is a gap under a band.
    // Without an answer every bucket draws, as before the flag.
    std::vector<ChartRun> drawRuns{{0, (std::max)(weights.size(), clients.size())}};
    std::vector<ChartRun> excusedRuns;
    bool showExcusedLegend = false;
    if (auto const chart = urnet::reliabilityChartOf(rw)) {
      drawRuns = ChartRuns(chart->draw_runs);
      excusedRuns = ChartRuns(chart->excused_runs);
      showExcusedLegend = chart->show_excused_legend;
    }
    panel.Children().Append(BuildReliabilityChart(weights, clients, rw.mean_reliability_weight,
                                                  drawRuns, excusedRuns));
    StackPanel legend;
    legend.Orientation(Orientation::Horizontal);
    legend.Spacing(16);
    legend.Children().Append(LegendItem(colors::kUrPink, Loc("reliability_weight")));
    legend.Children().Append(LegendItem(colors::kUrGreen, Loc("total_clients")));
    legend.Children().Append(LegendItem(colors::kTextMuted, Loc("average_reliability_2")));
    panel.Children().Append(legend);
    // the band's meaning, on its own line, only while the chart has one
    if (showExcusedLegend) {
      panel.Children().Append(
          LegendItem(colors::kBorder, Loc("reliability_network_event_not_counted")));
    }
  }

  // Country multipliers, above 1.0 only (iOS NetworkReliabilityView): a
  // multiplier of exactly 1 is "no multiplier" and would pad the table with
  // rows that say nothing.
  std::vector<urnet::CountryMultiplier> multipliers;
  if (rw.country_multipliers) {
    for (auto const& cm : *rw.country_multipliers) {
      if (cm.reliability_multiplier > 1.0) multipliers.push_back(cm);
    }
  }
  if (multipliers.empty()) return;
  std::sort(multipliers.begin(), multipliers.end(),
            [](urnet::CountryMultiplier const& a, urnet::CountryMultiplier const& b) {
              return a.reliability_multiplier > b.reliability_multiplier;
            });

  Border rule;
  rule.Height(1);
  rule.Background(colors::BorderBrush());
  rule.Margin(Thickness{0, 4, 0, 4});
  panel.Children().Append(rule);
  panel.Children().Append(MakeText(Loc("country_multipliers"), 15, colors::TextBrush()));

  Grid head;
  head.ColumnDefinitions().Append(StarColumn());
  head.ColumnDefinitions().Append(AutoColumn());
  auto countryHead = MakeText(Loc("country"), 12, colors::MutedBrush());
  Grid::SetColumn(countryHead, 0);
  head.Children().Append(countryHead);
  auto multiplierHead = MakeText(Loc("multiplier"), 12, colors::MutedBrush());
  Grid::SetColumn(multiplierHead, 1);
  head.Children().Append(multiplierHead);
  panel.Children().Append(head);

  for (auto const& cm : multipliers) {
    const bool highlight = cm.reliability_multiplier >= kMultiplierHighlight;
    auto brush = highlight ? colors::MakeBrush(colors::kUrGreen) : colors::TextBrush();
    Grid row;
    row.ColumnDefinitions().Append(StarColumn());
    row.ColumnDefinitions().Append(AutoColumn());
    auto country = MakeText(hstring{urnw::Widen(cm.country)}, 13, brush);
    Grid::SetColumn(country, 0);
    row.Children().Append(country);
    wchar_t buf[32];
    std::swprintf(buf, std::size(buf), L"x%.2f", cm.reliability_multiplier);
    auto value = MakeText(hstring{buf}, 13, brush);
    Grid::SetColumn(value, 1);
    row.Children().Append(value);
    panel.Children().Append(row);
  }
}

void WalletPage::ShowPreviewSnackbar() {
  snackbar_.Show(Loc("wallet_connect_failed"), InfoBarSeverity::Error);
}

// --preview-ui: with no session the API loads are skipped, so every panel would
// otherwise sit on "Loading..." forever - which is exactly what a hang looks
// like. Settle them all on their empty state instead.
void WalletPage::ShowPreviewWalletState() {
  if (PreviewSample()) {
    ApplyPoints(SamplePoints());
    ApplyReliability(SampleReliability(), Fetch::Ready);
    std::vector<EpochRow> epochs;
    for (int i = 0; i < 4; ++i) {
      EpochRow row;
      row.epoch = 120 - i;
      row.endMillis = 1'785'000'000'000LL - i * 7LL * 86'400'000LL;
      row.startMillis = row.endMillis - 7LL * 86'400'000LL;
      row.points = 3'120.0 - 410.0 * i;
      row.shareBps = 71 - 9 * i;
      epochs.push_back(row);
    }
    ApplyEpochs(epochs, Fetch::Ready);
    ApplySnWallet(SnWalletInfo{kSampleColdkey, "sample-client", 1'783'000'000'000LL},
                  Fetch::Ready);
    std::vector<EpochClaim> claims;
    auto claim = [](int64_t epoch, int64_t rao, const char* status, const char* tx) {
      EpochClaim c;
      c.epoch = epoch;
      c.shareBps = 71;
      c.amountRao = rao;
      c.status = status;
      if (tx) c.txHash = tx;
      return c;
    };
    claims.push_back(claim(120, 3'241'000'000, "claimable", nullptr));
    claims.push_back(claim(119, 2'980'500'000, "claimed", "0xSAMPLEtxHASHnotREAL111111"));
    claims.push_back(claim(118, 2'700'000'000, "expired", nullptr));
    // epoch 121 closes three days out on the sample's 12 s blocks: the
    // 14,400-block finalize offset, then 8 claim epochs plus 1 grace epoch
    snpayout::EpochSchedule schedule;
    schedule.epoch = 121;
    schedule.endMillis = NowMillis() + 21'600LL * 12'000;
    schedule.claimOpenMillis = schedule.endMillis + 14'400LL * 12'000;
    schedule.expiryMillis = schedule.endMillis + (9LL * 50'400 - 1) * 12'000;
    ApplyClaims(v1Reads_.Start(), claims, 3'241'000'000, Fetch::Ready, std::nullopt, schedule);
    GasKeyInfo gas;
    gas.address = kSampleGasAddress;
    gas.mirrorSs58 = kSampleGasMirror;
    gas.tao = 0.0;  // the funding hint renders
    ApplyGas(gasReads_.Start(), gas);
    // settlement v2: one account, with a pending root over the finalized one
    snpayout::LedgerAccount account;
    account.noId = 1;
    account.index = 42;
    account.finalizedRao = 3'741'000'000;
    account.claimableRao = 3'241'000'000;
    account.paidRao = 500'000'000;
    account.pending = true;
    account.pendingRao = 3'861'000'000;
    ApplyV2Accounts(v2Reads_.Start(), snpayout::LedgerFetch::Ready, {account}, {});
    // the payout consent beside it: none yet, so the panel asks for one (its
    // button waits: --preview-ui has no session to sign with)
    ApplyConsentStatus(++consentReadGeneration_, snconsent::Fetch::Ready, snconsent::Status{});
    // the Top 200 tile: a synthetic network projected inside, binding closed
    protocolboard::Me me;
    me.row = protocolboard::Row{};
    me.row->position = 172;
    me.row->margin = 0.12;
    me.row->label = protocolboard::Label::Estimate;
    me.row->measurable = true;
    me.row->claimPrompt = true;
    protocolboard::Snapshot snapshot;
    snapshot.totalRanked = 41230;
    snapshot.projectedCutoff = 41.2;
    ApplyTop200(protocolboard::TileFor(me, snapshot, protocol_->BoardText()));
    return;
  }
  // no points yet: an answer, loaded, as the sdk would report it
  urnet::AccountPointsSnapshot noPoints;
  noPoints.load_state = urnet::AccountPointsLoadLoaded;
  ApplyPoints(noPoints);
  ApplyReliability(std::nullopt, Fetch::Ready);
  ApplyEpochs({}, Fetch::Ready);
  ApplySnWallet(std::nullopt, Fetch::Ready);
  ApplyGas(gasReads_.Start(), std::nullopt);
  ApplyTop200(protocolboard::Tile{});
}

// ---- leaderboard ---------------------------------------------------------

void WalletPage::ShowPreviewLeaderboardState() {
  protocol_->ShowPreview(PreviewSample());
  if (PreviewSample()) {
    ownNetworkId_ = kSampleOwnNetworkId;
    urnet::NetworkRanking ranking;
    ranking.leaderboard_rank = 42;
    ranking.net_mib_count = 786432.0f;  // 768 GiB
    ranking.leaderboard_public = true;
    ApplyRanking(ranking, /*ok=*/true);
    ApplyLeaderboard(SampleEarners(), Fetch::Ready);
    SettlePointsBoardPreview();
    return;
  }
  ApplyRanking({}, /*ok=*/false);
  ApplyLeaderboard({}, Fetch::Ready);
  SettlePointsBoardPreview();
}

void WalletPage::ApplyLeaderboard(urnet::LeaderboardEarnersList const& earners, Fetch state) {
  auto rows = w_.LeaderboardRows();
  rows.Children().Clear();
  if (state == Fetch::Failed) {
    w_.LeaderboardStatusText().Text(Loc("something_went_wrong"));
    w_.LeaderboardStatusText().Visibility(Visibility::Visible);
    return;
  }
  if (earners.empty()) {
    w_.LeaderboardStatusText().Text(Loc("site_app_leaderboard_empty"));
    w_.LeaderboardStatusText().Visibility(Visibility::Visible);
    return;
  }
  w_.LeaderboardStatusText().Visibility(Visibility::Collapsed);

  // The same table builder the history table uses.
  const std::vector<double> weights{1, 5, 2};
  rows.Children().Append(
      kit::MakePaneTableHeader(weights,
                               {Loc("current_ranking"), Loc("network"), Loc("net_provided")},
                               /*textColumns=*/2));

  // room for each row's menu, so the columns stay under their names
  AddNameMenu(rows.Children().GetAt(0), {});

  int rank = 0;
  for (auto const& earner : earners) {
    ++rank;
    const bool isOwn = !ownNetworkId_.empty() && earner.network_id == ownNetworkId_;
    // A network that has not opted in is on the board by its numbers only; the
    // name is never rendered. Profanity is masked the same way.
    const bool masked = !isOwn && (!earner.is_public || earner.contains_profanity);

    auto row = kit::MakePaneTableRow(weights, 36, /*textColumns=*/2);
    row.cells[0].Text(hstring{L"#" + std::to_wstring(rank)});
    row.cells[1].Text(masked ? Loc("private_network")
                             : hstring{urnw::Widen(earner.network_name)});
    row.cells[2].Text(hstring{FormatMiB(earner.net_mib_count)});

    // The account's own row is the point of the table, so it is marked - in
    // colour AND with the pane's fill step, because colour alone is never the
    // only signal.
    if (isOwn) {
      auto own = colors::MakeBrush(colors::kUrGreen);
      for (auto const& cell : row.cells) cell.Foreground(own);
      row.root.Background(colors::MakeBrush(colors::kRowFill));
    } else if (masked) {
      for (auto const& cell : row.cells) cell.Foreground(colors::MutedBrush());
    }
    AddNameMenu(row.root, isOwn || masked ? std::string{} : earner.network_name);
    rows.Children().Append(row.root);
  }
  leaderboardCount_ = static_cast<int64_t>(earners.size());
  ApplyLedgerMeta();
}

void WalletPage::ApplyRanking(urnet::NetworkRanking const& ranking, bool ok) {
  if (!ok) {
    // The card keeps its "-" placeholders; the list's own status line carries
    // the failure, and two failure messages for one screen is noise.
    SetStatValue(w_.LeaderboardRankValue(), L"-", false);
    SetStatValue(w_.LeaderboardNetProvidedValue(), L"-", false);
    return;
  }
  leaderboardRank_ = ranking.leaderboard_rank;
  const bool ranked = ranking.leaderboard_rank > 0;
  SetStatValue(w_.LeaderboardRankValue(),
               ranked ? hstring{L"#" + std::to_wstring(ranking.leaderboard_rank)}
                      : hstring{L"-"},
               ranked);
  SetStatValue(w_.LeaderboardNetProvidedValue(), hstring{FormatMiB(ranking.net_mib_count)},
               true);
  rankingPublic_ = ranking.leaderboard_public;
  SetRankingToggle(rankingPublic_);
}

void WalletPage::SetRankingToggle(bool isPublic) {
  applyingRankingToggle_ = true;
  w_.LeaderboardPublicToggle().IsOn(isPublic);
  applyingRankingToggle_ = false;
}

void WalletPage::LoadLeaderboard() {
  if (!Sdk().IsLoggedIn()) return;  // the caller's guard is not the only one
  // the points controller on every board: its `me` is the one source of the
  // "Show my network name" switch, the Protocol card's included
  EnsurePointsBoard();
  w_.LeaderboardStatusText().Text(Loc("loading"));
  w_.LeaderboardStatusText().Visibility(Visibility::Visible);

  if (auto jwt = Sdk().ParsedJwt(); jwt && jwt->NetworkId) ownNetworkId_ = *jwt->NetworkId;

  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();

  Sdk().api().getNetworkLeaderboardRanking(
      [queue, weak](std::optional<urnet::GetNetworkRankingResult> result,
                    std::optional<std::string> err) {
        std::string error = err ? *err : std::string();
        if (error.empty() && result && result->error) error = result->error->message;
        const bool ok = result && result->network_ranking && error.empty();
        urnet::NetworkRanking ranking;
        if (ok) ranking = *result->network_ranking;
        if (!ok) urnw::LogError("leaderboard: ranking fetch failed: {}", urnw::LogText(error));
        queue.TryEnqueue([weak, ranking, ok] {
          if (auto self = weak.get()) self->wallet().ApplyRanking(ranking, ok);
        });
      });

  urnet::GetLeaderboardArgs args;
  Sdk().api().getLeaderboard(
      args, [queue, weak](std::optional<urnet::LeaderboardResult> result,
                          std::optional<std::string> err) {
        const bool ok = result && result->earners && !err;
        urnet::LeaderboardEarnersList earners;
        if (ok) earners = *result->earners;
        if (!ok) {
          urnw::LogError("leaderboard: fetch failed{}",
                         err ? (": " + urnw::LogText(*err)) : std::string());
        }
        queue.TryEnqueue([weak, earners = std::move(earners), ok] {
          if (auto self = weak.get())
            self->wallet().ApplyLeaderboard(earners, ok ? Fetch::Ready : Fetch::Failed);
        });
      });
}

void WalletPage::OnLeaderboardPublicToggled(IInspectable const&, RoutedEventArgs const&) {
  // The handler cannot tell a user flip from the programmatic write that
  // renders the server's answer, so the write sets a flag and this returns.
  if (applyingRankingToggle_) return;
  const bool requested = w_.LeaderboardPublicToggle().IsOn();
  if (requested == rankingPublic_) return;
  if (settingRankingPublic_) {
    SetRankingToggle(!rankingPublic_);  // one in flight: it stays where it was put
    return;
  }
  if (!CanCallApi()) {
    SetRankingToggle(rankingPublic_);
    RefuseNoSession();
    return;
  }
  settingRankingPublic_ = true;
  rankingWait_.Set(w_.LeaderboardPublicToggle(), true);

  const uint32_t generation =
      BeginFlow(rankingFlow_, kApiTimeoutMs, [weak = w_.get_weak()] {
        if (auto self = weak.get()) {
          self->wallet().settingRankingPublic_ = false;
          self->wallet().rankingWait_.Set(self->LeaderboardPublicToggle(), false);
          self->wallet().SetRankingToggle(self->wallet().rankingPublic_);
          self->wallet().Notify(Loc("something_went_wrong"), InfoBarSeverity::Error);
        }
      });

  urnet::SetNetworkRankingPublicArgs args;
  args.is_public = requested;
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  Sdk().api().setNetworkLeaderboardPublic(
      args, [queue, weak, requested,
             generation](std::optional<urnet::SetNetworkRankingPublicResult> result,
                         std::optional<std::string> err) {
        std::string error = err ? *err : std::string();
        if (error.empty() && result && result->error) error = result->error->message;
        const bool ok = result && error.empty();
        if (!ok) {
          urnw::LogError("leaderboard: setNetworkLeaderboardPublic failed: {}", urnw::LogText(error));
        }
        queue.TryEnqueue([weak, ok, requested, error, generation] {
          if (auto self = weak.get())
            self->wallet().ApplyRankingPublicResult(generation, ok, requested, error);
        });
      });
}

void WalletPage::ApplyRankingPublicResult(uint32_t generation, bool ok, bool requested,
                                          std::string const& serverError) {
  if (!SettleFlow(rankingFlow_, generation)) {
    urnw::LogWarn("leaderboard: dropping a ranking result for an abandoned request (ok={})",
                  ok);
    return;
  }
  settingRankingPublic_ = false;
  rankingWait_.Set(w_.LeaderboardPublicToggle(), false);
  if (!ok) {
    // The switch must not keep showing a state the server refused - and the
    // message has to land on the LEADERBOARD's bar, which is the one on screen.
    SetRankingToggle(rankingPublic_);
    Notify(serverError.empty() ? Loc("something_went_wrong") : H(serverError),
           InfoBarSeverity::Error);
    return;
  }
  rankingPublic_ = requested;
  LoadLeaderboard();  // the board itself changes: our row masks or unmasks
}

// ---- the points board -----------------------------------------------------
//
// The all-time points leaderboard (android/POINTSLEADERBOARD.md), the Android
// screen's structure on the ledger pane: a Data | Points switch above the
// board, sort chips above the rows, rows paged in by the SDK controller as the
// list nears its end, and this network's own block beside it on pane C. The
// controller (PointsLeaderboardViewController) is the ONLY source of rows,
// ranks, sort and pages; this file only mirrors its state and forwards the
// sort, load-more and refresh intents.

namespace {

// two lines: the emoji tag over the network name
constexpr double kPointsRowHeight = 52;
constexpr double kPointsTableHeaderHeight = 28;  // the column-name strip above the rows

hstring Utf8(std::string const& s) { return hstring{urnw::Widen(s)}; }

// a Segoe Fluent glyph as a button's content
FontIcon PointsGlyph(wchar_t const* glyph) {
  FontIcon icon;
  icon.Glyph(glyph);
  icon.FontSize(14);
  return icon;
}

ColumnDefinition PointsAutoColumn() {
  ColumnDefinition col;
  col.Width(GridLengthHelper::Auto());
  return col;
}

// a pane row with the pane's hairline, whose height is its content
Border PointsPaneRow(double padY) {
  Border row;
  row.BorderBrush(colors::BorderBrush());
  row.BorderThickness(ThicknessHelper::FromLengths(0, 0, 0, 1));
  row.Padding(ThicknessHelper::FromLengths(urnw::kit::kPaneInset, padY, urnw::kit::kPaneInset, padY));
  return row;
}

}  // namespace

namespace {
WalletPage::PointsRow ToPointsRow(urnet::PointsLeaderboardRow const& row) {
  WalletPage::PointsRow out;
  out.position = row.position;
  out.networkId = row.network_id.value_or(std::string());
  out.displayName = row.display_name.value_or(std::string());
  out.emojiTag = row.emoji_tag.value_or(std::string());
  out.anonymous = row.anonymous;
  out.totalPointsText = row.total_points_text.value_or(std::string());
  out.blocksText = row.blocks_with_points_text.value_or(std::string());
  out.streakText = row.streak_text.value_or(std::string());
  out.longestStreakText = row.longest_streak_text.value_or(std::string());
  out.rankPointsText = row.rank_points_text.value_or(std::string());
  out.rankBlocksText = row.rank_blocks_text.value_or(std::string());
  out.rankStreakText = row.rank_streak_text.value_or(std::string());
  return out;
}
}  // namespace

void WalletPage::InitializePointsBoard() {
  auto weak = w_.get_weak();
  auto alive = alive_;
  w_.LeaderboardBoardBar().SelectionChanged(
      [weak, alive](SelectorBar const& bar, SelectorBarSelectionChangedEventArgs const&) {
        if (!*alive) return;
        if (auto self = weak.get()) {
          auto const item = bar.SelectedItem();
          self->wallet().ShowBoard(item == self->PointsBoardItem() ? Board::Points
                                   : item == self->DataBoardItem() ? Board::Data
                                                                   : Board::Protocol);
        }
      });
  urnw::kit::MakeSegmented(w_.PointsSortBar());
  w_.PointsSortBar().SelectionChanged(
      [weak, alive](SelectorBar const& bar, SelectorBarSelectionChangedEventArgs const&) {
        if (!*alive) return;
        auto self = weak.get();
        if (!self) return;
        auto const item = bar.SelectedItem();
        std::string sort = urnet::PointsLeaderboardSortPoints;
        if (item == self->PointsSortBlocksItem()) {
          sort = urnet::PointsLeaderboardSortBlocks;
        } else if (item == self->PointsSortStreakItem()) {
          sort = urnet::PointsLeaderboardSortStreak;
        }
        self->wallet().OnPointsSortChanged(sort);
      });
  w_.PointsScroll().ViewChanged(
      [weak, alive](IInspectable const&, ScrollViewerViewChangedEventArgs const&) {
        if (!*alive) return;
        if (auto self = weak.get()) self->wallet().OnPointsScroll();
      });
  w_.PointsRetryButton().Click([weak, alive](IInspectable const&, RoutedEventArgs const&) {
    if (!*alive) return;
    if (auto self = weak.get()) self->wallet().OnPointsRetry();
  });
  // activating a board tab -- the already-active one included -- scrolls its
  // list to the top (mmm/DESIGNSTYLE.md "Long ranked lists"); a re-tap
  // changes no selection, so this hangs on the tap and on Enter/Space
  for (SelectorBarItem const item : {w_.ProtocolBoardItem(), w_.PointsBoardItem(), w_.DataBoardItem()}) {
    const Board board = item == w_.PointsBoardItem() ? Board::Points
                        : item == w_.DataBoardItem() ? Board::Data
                                                     : Board::Protocol;
    item.Tapped([weak, alive, board](IInspectable const&,
                                     winrt::Microsoft::UI::Xaml::Input::TappedRoutedEventArgs const&) {
      if (!*alive) return;
      if (auto self = weak.get()) self->wallet().ResetBoardList(board);
    });
    item.KeyDown([weak, alive, board](IInspectable const&,
                                      winrt::Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const& e) {
      if (!*alive) return;
      using winrt::Windows::System::VirtualKey;
      if (e.Key() != VirtualKey::Enter && e.Key() != VirtualKey::Space) return;
      if (auto self = weak.get()) self->wallet().ResetBoardList(board);
    });
  }
  BuildPointsIndicator();
}

void WalletPage::ApplyPointsBoardStrings() {
  w_.ProtocolBoardItem().Text(Loc("leaderboard_tab_protocol"));
  w_.PointsBoardItem().Text(Loc("points"));
  w_.DataBoardItem().Text(Loc("data"));
  // Q14: Protocol is the first board and the default
  if (!w_.LeaderboardBoardBar().SelectedItem()) {
    w_.LeaderboardBoardBar().SelectedItem(w_.ProtocolBoardItem());
    ShowBoard(Board::Protocol);
  }
  w_.PointsSortPointsItem().Text(Loc("points"));
  w_.PointsSortBlocksItem().Text(Loc("blocks"));
  w_.PointsSortStreakItem().Text(Loc("streak"));
  if (!w_.PointsSortBar().SelectedItem()) {
    w_.PointsSortBar().SelectedItem(w_.PointsSortPointsItem());
  }
  w_.PointsRetryButton().Content(LocBox("try_again"));
  w_.PointsStatusText().Text(Loc("loading"));
  w_.PointsStatusText().Visibility(Visibility::Visible);
  BuildPointsNetworkHost();
  RenderPointsHeader();
  RenderPointsFooter();
  protocol_->ApplyStrings();
}

// Pane C's block for the Points board: the group strip with the ranked count,
// the identity block (own name with the pencil, the emoji tag beneath), the three dimensions
// each with its rank chip, the longest streak, the opt-in switch with its
// hint, and what the board measures. The Android header card, on the pane's
// row rhythm.
void WalletPage::BuildPointsNetworkHost() {
  auto host = w_.PointsNetworkHost();
  host.Children().Clear();
  auto weak = w_.get_weak();
  auto alive = alive_;
  namespace automation = winrt::Microsoft::UI::Xaml::Automation;

  auto group = kit::MakePaneGroupHeader(Loc("points"));
  pointsGroupMeta_ = group.meta;
  host.Children().Append(group.root);

  // identity
  {
    auto row = PointsPaneRow(10);
    Grid grid;
    grid.ColumnSpacing(8);
    grid.ColumnDefinitions().Append(StarColumn());
    grid.ColumnDefinitions().Append(PointsAutoColumn());

    pointsNameText_ = MakeText(hstring{}, 14, colors::TextBrush());
    pointsNameText_.TextTrimming(TextTrimming::CharacterEllipsis);
    pointsNameText_.VerticalAlignment(VerticalAlignment::Center);
    Grid::SetColumn(pointsNameText_, 0);
    grid.Children().Append(pointsNameText_);

    editEmojiButton_ = Button();
    editEmojiButton_.Content(PointsGlyph(L""));
    editEmojiButton_.Width(36);
    editEmojiButton_.Height(36);
    editEmojiButton_.Padding(ThicknessHelper::FromUniformLength(0));
    editEmojiButton_.Click([weak, alive](IInspectable const&, RoutedEventArgs const&) {
      if (!*alive) return;
      if (auto self = weak.get()) self->wallet().OnEditEmoji();
    });
    Grid::SetColumn(editEmojiButton_, 1);
    grid.Children().Append(editEmojiButton_);

    // the name line with the pencil, the emoji tag on its own line beneath it,
    // then the ranked count, all left-aligned
    StackPanel identity;
    identity.Spacing(4);
    identity.Children().Append(grid);
    pointsEmojiText_ = MakeText(hstring{}, 26, colors::TextBrush());
    pointsEmojiText_.HorizontalAlignment(HorizontalAlignment::Left);
    kit::SetTextOrCollapse(pointsEmojiText_, hstring{});
    identity.Children().Append(pointsEmojiText_);
    pointsRankedText_ = MakeText(hstring{}, 12, colors::MutedBrush());
    kit::SetTextOrCollapse(pointsRankedText_, hstring{});
    identity.Children().Append(pointsRankedText_);
    row.Child(identity);
    host.Children().Append(row);
  }

  // the three dimensions, each with its own rank
  {
    auto row = PointsPaneRow(10);
    Grid grid;
    grid.ColumnSpacing(8);
    const hstring labels[3] = {Loc("points"), Loc("blocks"), Loc("streak")};
    for (int i = 0; i < 3; ++i) {
      grid.ColumnDefinitions().Append(StarColumn());
      StackPanel tile;
      tile.Spacing(4);
      tile.Children().Append(MakeText(labels[i], 12, colors::MutedBrush()));
      pointsTiles_[i].value = MakeValue(hstring{L"-"}, 22, colors::FaintBrush());
      tile.Children().Append(pointsTiles_[i].value);
      Border chip;
      chip.CornerRadius(CornerRadiusHelper::FromUniformRadius(8));
      chip.Padding(ThicknessHelper::FromLengths(8, 1, 8, 1));
      chip.HorizontalAlignment(HorizontalAlignment::Left);
      // a fill step off the page in both themes (the light card is the page)
      chip.Background(colors::MakeBrush(colors::kRowFill));
      pointsTiles_[i].rank = MakeText(hstring{L"-"}, 11, colors::MutedBrush());
      chip.Child(pointsTiles_[i].rank);
      pointsTiles_[i].chip = chip;
      tile.Children().Append(chip);
      Grid::SetColumn(tile, i);
      grid.Children().Append(tile);
    }
    StackPanel column;
    column.Spacing(8);
    column.Children().Append(grid);
    pointsLongestText_ = MakeText(hstring{}, 12, colors::MutedBrush(), true);
    column.Children().Append(pointsLongestText_);
    row.Child(column);
    host.Children().Append(row);
  }

  // the opt-in switch
  {
    auto row = kit::MakePaneTwoLineRow(Loc("show_on_points_leaderboard"), {}, 44);
    pointsPublicToggle_ = ToggleSwitch();
    pointsPublicToggle_.Style(rows::Lookup(L"UrSwitchToggleStyle"));
    pointsPublicToggle_.Width(44);
    automation::AutomationProperties::SetLabeledBy(pointsPublicToggle_, row.title);
    pointsPublicToggle_.Toggled([weak, alive](IInspectable const&, RoutedEventArgs const&) {
      if (!*alive) return;
      if (auto self = weak.get()) self->wallet().OnPointsPublicToggled();
    });
    // a cell of its own, where the spinner of a slow change stands
    Grid cell;
    cell.Children().Append(pointsPublicToggle_);
    row.trailing.Children().Append(cell);
    host.Children().Append(row.root);
  }
  {
    auto row = PointsPaneRow(8);
    pointsPrivateHint_ =
        MakeText(Loc("points_leaderboard_private_hint"), 12, colors::MutedBrush(), true);
    row.Child(pointsPrivateHint_);
    host.Children().Append(row);
  }

  // what the board measures
  {
    auto row = PointsPaneRow(8);
    row.Child(MakeText(Loc("points_leaderboard_description"), 12, colors::MutedBrush(), true));
    host.Children().Append(row);
  }
}

void WalletPage::ShowBoard(Board board) {
  board_ = board;
  pointsBoardShowing_ = board == Board::Points;
  const bool protocol = board == Board::Protocol;
  const bool data = board == Board::Data;
  auto shown = [](bool on) { return on ? Visibility::Visible : Visibility::Collapsed; };
  // the ledger pane's list, and the network pane's block beside it
  w_.ProtocolHost().Visibility(shown(protocol));
  w_.PointsHost().Visibility(shown(pointsBoardShowing_));
  w_.LeaderboardDataHost().Visibility(shown(data));
  w_.ProtocolNetworkHost().Visibility(shown(protocol));
  w_.PointsNetworkHost().Visibility(shown(pointsBoardShowing_));
  w_.DataRankingHost().Visibility(shown(data));
  ApplyLedgerMeta();
  if (pointsBoardShowing_) EnsurePointsBoard();
  protocol_->SetShowing(protocol && w_.LeaderboardHost().Visibility() == Visibility::Visible);
  UpdatePointsIndicator();
}

void WalletPage::EnsurePointsBoard() {
  if (w_.previewUi()) {
    SettlePointsBoardPreview();
    return;
  }
  // the controller lives on the session's Api, one per sign-in: no sign-in,
  // no board. It needs no device (this app holds one only while a session is
  // attached), so the board and both name switches work from sign-in.
  if (!Sdk().IsLoggedIn() || !Sdk().apiReady()) {
    ClosePointsBoard();
    w_.PointsStatusText().Text(Loc("please_login_to_urnetwork"));
    w_.PointsStatusText().Visibility(Visibility::Visible);
    return;
  }
  if (pointsVc_) return;  // open for this sign-in
  try {
    pointsVc_.emplace(Sdk().api().openPointsLeaderboardViewController());
  } catch (std::exception const& e) {
    urnw::LogError("points board: could not open the controller: {}", e.what());
    pointsVc_.reset();
    w_.PointsStatusText().Text(Loc("something_went_wrong"));
    w_.PointsStatusText().Visibility(Visibility::Visible);
    return;
  }
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  auto alive = alive_;
  // the SDK calls from its own thread; the state is read on the UI thread
  pointsSub_.emplace(pointsVc_->addPointsLeaderboardListener([queue, weak, alive] {
    queue.TryEnqueue([weak, alive] {
      if (!*alive) return;
      if (auto self = weak.get()) self->wallet().ReadPointsBoard();
    });
  }));
  pointsVc_->start();
  // a sort picked before the controller existed is applied now
  if (pointsVc_->getSort() != pointsSort_) pointsVc_->setSort(pointsSort_);
  w_.PointsStatusText().Text(Loc("loading"));
  w_.PointsStatusText().Visibility(Visibility::Visible);
  ReadPointsBoard();
}

void WalletPage::ClosePointsBoard() {
  pointsSub_.reset();  // unsubscribes
  if (pointsVc_) {
    // opened on the Api, it closes on its own handle (an Api that is gone
    // already ended it)
    pointsVc_->close();
    pointsVc_.reset();
  }
  // the controller's busy states go with it
  settingPointsPublic_ = false;
  savingEmojiTag_ = false;
  pointsRows_.clear();
  pointsHasLoaded_ = false;
  pointsLoading_ = false;
  pointsEnd_ = false;
  pointsError_.clear();
  pointsMe_.reset();
  pointsTotalRanked_ = 0;
  pointsFirstPosition_ = 1;
  pointsHasMoreBefore_ = false;
  pointsFirstVisible_ = 1;
  pointsSeekPending_ = false;
  RenderPointsRows();
  RenderPointsHeader();
  RenderPointsFooter();
  UpdatePointsIndicator();
}

void WalletPage::ReadPointsBoard() {
  if (!pointsVc_) return;
  std::vector<PointsRow> next;
  try {
    if (auto list = pointsVc_->getRows()) {
      next.reserve(list->size());
      for (auto const& row : *list) next.push_back(ToPointsRow(row));
    }
    pointsSort_ = pointsVc_->getSort();
    if (pointsSort_.empty()) pointsSort_ = urnet::PointsLeaderboardSortPoints;
    pointsLoading_ = pointsVc_->isLoading();
    pointsEnd_ = pointsVc_->isEndReached();
    pointsError_ = pointsVc_->getErrorMessage();
    pointsTotalRanked_ = pointsVc_->getTotalRanked();
    pointsFirstPosition_ = std::max<int64_t>(1, pointsVc_->firstLoadedPosition());
    pointsHasMoreBefore_ = pointsVc_->hasMoreBefore();
    if (auto me = pointsVc_->getMe()) {
      pointsMe_ = me->Row ? std::optional<PointsRow>(ToPointsRow(*me->Row)) : std::nullopt;
      // the switch and the tag are the controller's: it holds a change from
      // the tap until a page asked after it lands, and puts the server's
      // value back on failure
      pointsPublic_ = me->PointsLeaderboardPublic;
      emojiTag_ = pointsMe_ ? pointsMe_->emojiTag : std::string();
    }
    settingPointsPublic_ = pointsVc_->isSettingPublic();
    savingEmojiTag_ = pointsVc_->isSavingEmojiTag();
  } catch (std::exception const& e) {
    // a malformed document must never take the page down
    urnw::LogError("points board: reading the controller failed: {}", e.what());
    return;
  } catch (...) {
    urnw::LogError("points board: reading the controller failed");
    return;
  }
  // the common case is the next page landing below the rows already drawn:
  // then only the new rows are appended; a sort change, a refresh, a restart
  // or a newly known own id redraws the list from the top
  const std::string ownIdNow = pointsMe_ ? pointsMe_->networkId : std::string();
  const bool sameContext = pointsRenderedSort_ == pointsSort_ && pointsRenderedOwnId_ == ownIdNow;
  const bool extends = sameContext && pointsRenderedCount_ == pointsRows_.size() &&
                       next.size() > pointsRows_.size() &&
                       std::equal(pointsRows_.begin(), pointsRows_.end(), next.begin());
  // the page before the window lands above the rows already drawn (the old
  // rows are the new list's tail): those are kept, the new ones inserted
  // above them, and the scroller moved by their height so the row in view
  // stays put
  const bool prepends = !extends && sameContext && pointsRenderedCount_ == pointsRows_.size() &&
                        !pointsRows_.empty() && next.size() > pointsRows_.size() &&
                        std::equal(pointsRows_.begin(), pointsRows_.end(),
                                   next.end() - static_cast<std::ptrdiff_t>(pointsRows_.size()));
  const size_t prepended = prepends ? next.size() - pointsRows_.size() : 0;
  const bool rowsChanged = next != pointsRows_ || !sameContext;
  const size_t renderFrom = extends ? pointsRows_.size() : 0;
  if (next != pointsRows_) pointsRows_ = std::move(next);
  if (!pointsLoading_ && (!pointsRows_.empty() || pointsEnd_ || !pointsError_.empty())) {
    pointsHasLoaded_ = true;
  }
  // a seek's window has landed once the controller is done loading: the
  // scroller goes to its first row (the rank released on)
  const bool seekLanded = pointsSeekPending_ && !pointsLoading_ && pointsError_.empty();

  // the sort bar follows the controller (a same-sort reselect is a no-op below)
  SelectorBarItem item = w_.PointsSortPointsItem();
  if (pointsSort_ == urnet::PointsLeaderboardSortBlocks) {
    item = w_.PointsSortBlocksItem();
  } else if (pointsSort_ == urnet::PointsLeaderboardSortStreak) {
    item = w_.PointsSortStreakItem();
  }
  if (w_.PointsSortBar().SelectedItem() != item) w_.PointsSortBar().SelectedItem(item);

  if (prepends) {
    PrependPointsRows(prepended);
  } else if (rowsChanged) {
    RenderPointsRows(renderFrom);
  }
  RenderPointsHeader();
  RenderPointsFooter();
  if (pointsBoardShowing_) ApplyLedgerMeta();
  if (prepends) {
    // the new rows are above the view: the offset moves by their height once
    // they are laid out, so the row in view stays where it is
    auto const scroll = w_.PointsScroll();
    w_.PointsRows().UpdateLayout();
    scroll.ChangeView(nullptr,
                      winrt::Windows::Foundation::IReference<double>{
                          scroll.VerticalOffset() + static_cast<double>(prepended) * kPointsRowHeight},
                      nullptr, true);
  }
  if (seekLanded) {
    pointsSeekPending_ = false;
    ScrollPointsToFirstRow();
  }
  RefreshPointsPosition();

  // a page that does not fill the pane can never be scrolled to its end, so
  // the next one is asked for once layout has run (the controller refuses a
  // second in-flight page and a page past the end)
  if (!pointsLoading_ && !pointsEnd_ && pointsError_.empty() && !pointsRows_.empty()) {
    auto weak = w_.get_weak();
    auto alive = alive_;
    w_.DispatcherQueue().TryEnqueue(
        winrt::Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [weak, alive] {
          if (!*alive) return;
          auto self = weak.get();
          if (!self) return;
          auto& page = self->wallet();
          if (page.pointsVc_ && !page.pointsLoading_ && !page.pointsEnd_ &&
              page.pointsError_.empty() && self->PointsScroll().ScrollableHeight() <= 0) {
            page.pointsVc_->loadMore();
          }
        });
  }
}

// One continuous list: `fromIndex` > 0 appends the rows from that index below
// the ones already drawn (the next page); 0 redraws everything.
void WalletPage::RenderPointsRows(size_t fromIndex) {
  auto rows = w_.PointsRows();
  const std::string ownId = pointsMe_ ? pointsMe_->networkId : std::string();
  const std::vector<double> weights{1, 5, 2, 1, 1};
  if (fromIndex == 0 || fromIndex > pointsRows_.size()) {
    fromIndex = 0;
    rows.Children().Clear();
    // The same table builder the data board uses; rank and network read as
    // text, the three figures read right.
    if (!pointsRows_.empty()) {
      rows.Children().Append(kit::MakePaneTableHeader(
          weights,
          {Loc("current_ranking"), Loc("network"), Loc("points"), Loc("blocks"), Loc("streak")},
          /*textColumns=*/2));
      AddNameMenu(rows.Children().GetAt(0), {});
    }
  }
  pointsRenderedSort_ = pointsSort_;
  pointsRenderedOwnId_ = ownId;
  pointsRenderedCount_ = pointsRows_.size();
  if (pointsRows_.empty()) return;

  for (size_t i = fromIndex; i < pointsRows_.size(); ++i) {
    rows.Children().Append(MakePointsRow(pointsRows_[i], ownId));
  }
}

// The page before the window: `count` rows now at the head of pointsRows_ go
// in above the rows already drawn, under the column-name strip (child 0).
void WalletPage::PrependPointsRows(size_t count) {
  auto rows = w_.PointsRows();
  if (rows.Children().Size() == 0 || count > pointsRows_.size()) {
    RenderPointsRows();
    return;
  }
  const std::string ownId = pointsMe_ ? pointsMe_->networkId : std::string();
  for (size_t i = 0; i < count; ++i) {
    rows.Children().InsertAt(static_cast<uint32_t>(1 + i), MakePointsRow(pointsRows_[i], ownId));
  }
  pointsRenderedCount_ = pointsRows_.size();
}

// A last column with the menu of a row that names another network: "Report this name". Room
// alone where `networkName` is "", so that every row's figures end at one place.
void WalletPage::AddNameMenu(UIElement const& row, std::string const& networkName) {
  constexpr double kMenuWidth = 32;
  const auto border = row.try_as<Border>();
  const auto grid = border ? border.Child().try_as<Grid>() : nullptr;
  if (!grid) return;
  ColumnDefinition column;
  column.Width(GridLengthHelper::FromPixels(kMenuWidth));
  grid.ColumnDefinitions().Append(column);
  if (networkName.empty()) return;

  MenuFlyoutItem report;
  report.Text(Loc("name_report"));
  report.Click([weak = w_.get_weak(), networkName](IInspectable const&, RoutedEventArgs const&) {
    if (auto self = weak.get()) self->OpenNameReport(networkName);
  });
  MenuFlyout flyout;
  flyout.Items().Append(report);

  Button menu;
  FontIcon glyph;
  glyph.Glyph(L"\xE712");
  glyph.FontSize(12);
  menu.Content(glyph);
  menu.Padding(ThicknessHelper::FromUniformLength(0));
  menu.Width(kMenuWidth);
  menu.Height(28);
  menu.Background(winrt::Microsoft::UI::Xaml::Media::SolidColorBrush(winrt::Windows::UI::Colors::Transparent()));
  menu.BorderThickness(ThicknessHelper::FromUniformLength(0));
  menu.Flyout(flyout);
  // which row's it is, for a screen reader
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(
      menu, Loc("name_report") + L", " + Utf8(networkName));
  Grid::SetColumn(menu, static_cast<int32_t>(grid.ColumnDefinitions().Size()) - 1);
  grid.Children().Append(menu);
}

// One ranked row of the table, keyed by its position.
UIElement WalletPage::MakePointsRow(PointsRow const& r, std::string const& ownId) {
  const std::vector<double> weights{1, 5, 2, 1, 1};
  const bool byBlocks = pointsSort_ == urnet::PointsLeaderboardSortBlocks;
  const bool byStreak = pointsSort_ == urnet::PointsLeaderboardSortStreak;
  const size_t activeColumn = byBlocks ? 3 : (byStreak ? 4 : 2);
  const hstring anonymous = Loc("anonymous");
  // an anonymous row reads "Anonymous" to everyone, its owner included: the
  // own row is what the network looks like to others, only highlighted (the
  // highlight keys on the network id, never the name; the own card carries
  // the name)
  const bool isOwn = !ownId.empty() && r.networkId == ownId;
  auto row = kit::MakePaneTableRow(weights, kPointsRowHeight, /*textColumns=*/2);
  // the name sits on its own line above the tag, so a long tag never
  // squeezes the name to a stub in a narrow window
  auto identity = kit::MakePaneTableStack(row, 1);
  row.cells[0].Text(Utf8(byBlocks ? r.rankBlocksText : (byStreak ? r.rankStreakText : r.rankPointsText)));
  // the emoji tag shows either way; the name only when the network is not anonymous
  const bool anon = r.anonymous || r.displayName.empty();
  std::wstring name = anon ? std::wstring{anonymous} : std::wstring{Utf8(r.displayName)};
  row.cells[1].Text(hstring{name});
  kit::SetTextOrCollapse(identity.bottom, Utf8(r.emojiTag));
  row.cells[2].Text(Utf8(r.totalPointsText));
  row.cells[3].Text(Utf8(r.blocksText));
  row.cells[4].Text(Utf8(r.streakText));
  // the sorted figure reads in the text voice; the other two step back
  for (size_t i = 2; i < row.cells.size(); ++i) {
    row.cells[i].Foreground(i == activeColumn ? colors::TextBrush() : colors::MutedBrush());
    if (i == activeColumn) {
    }
  }
  if (anon) row.cells[1].Foreground(colors::MutedBrush());
  // the account's own row is the point of the table: colour AND the pane's
  // fill step, because colour alone is never the only signal
  if (isOwn) {
    auto own = colors::MakeBrush(colors::kUrGreen);
    for (auto const& cell : row.cells) cell.Foreground(own);
    row.root.Background(colors::MakeBrush(colors::kRowFill));
  }
  AddNameMenu(row.root, isOwn || anon ? std::string{} : r.displayName);
  return row.root;
}

// The network's own name for the points board: the me row's, or the jwt's
// until me lands; empty only when signed out.
std::string WalletPage::OwnPointsName() {
  if (pointsMe_ && !pointsMe_->displayName.empty()) return pointsMe_->displayName;
  if (auto jwt = Sdk().ParsedJwt(); jwt && !jwt->NetworkName.empty()) return jwt->NetworkName;
  return std::string();
}

void WalletPage::RenderPointsHeader() {
  if (!pointsNameText_) return;  // not built yet
  namespace automation = winrt::Microsoft::UI::Xaml::Automation;
  const bool hasMe = pointsMe_.has_value();

  kit::SetTextOrCollapse(pointsEmojiText_, Utf8(emojiTag_));
  // the caller always sees their own name: the me row's, or the jwt's until
  // me lands
  pointsNameText_.Text(Utf8(OwnPointsName()));
  const hstring editName = Loc(emojiTag_.empty() ? "add_emoji" : "edit_emoji");
  automation::AutomationProperties::SetName(editEmojiButton_, editName);
  ToolTipService::SetToolTip(editEmojiButton_, winrt::box_value(editName));
  kit::SetTextOrCollapse(pointsGroupMeta_, hstring{});
  kit::SetTextOrCollapse(
      pointsRankedText_,
      pointsTotalRanked_ > 0
          ? hstring{urnw::Format("ranked_networks_count",
                                 urnw::Widen(urnet::formatPoints(static_cast<double>(pointsTotalRanked_))))}
          : hstring{});

  const std::string values[3] = {hasMe ? pointsMe_->totalPointsText : std::string(),
                                 hasMe ? pointsMe_->blocksText : std::string(),
                                 hasMe ? pointsMe_->streakText : std::string()};
  const std::string ranks[3] = {hasMe ? pointsMe_->rankPointsText : std::string(),
                                hasMe ? pointsMe_->rankBlocksText : std::string(),
                                hasMe ? pointsMe_->rankStreakText : std::string()};
  const bool emphasized[3] = {pointsSort_ == urnet::PointsLeaderboardSortPoints,
                              pointsSort_ == urnet::PointsLeaderboardSortBlocks,
                              pointsSort_ == urnet::PointsLeaderboardSortStreak};
  for (int i = 0; i < 3; ++i) {
    SetStatValue(pointsTiles_[i].value, values[i].empty() ? hstring{L"-"} : Utf8(values[i]),
                 !values[i].empty());
    pointsTiles_[i].rank.Text(ranks[i].empty() ? hstring{L"-"} : Utf8(ranks[i]));
    pointsTiles_[i].rank.Foreground(emphasized[i] ? colors::MakeBrush(colors::kUrGreen)
                                                  : colors::MutedBrush());
    pointsTiles_[i].chip.Background(emphasized[i] ? colors::MakeBrush(kSortedTileWash)
                                                  : colors::MakeBrush(colors::kRowFill));
  }
  kit::SetTextOrCollapse(pointsLongestText_,
                         hasMe ? hstring{std::wstring{Loc("longest_streak")} + L": " +
                                         std::wstring{Utf8(pointsMe_->longestStreakText)}}
                               : hstring{});

  SetPointsToggle(pointsPublic_);
  pointsPublicWait_.Set(pointsPublicToggle_, settingPointsPublic_);
  pointsPrivateHint_.Visibility(pointsPublic_ ? Visibility::Collapsed : Visibility::Visible);
  // the same switch on the Protocol card
  protocol_->ApplyNamePublic(pointsPublic_, settingPointsPublic_);
}

void WalletPage::RenderPointsFooter() {
  const bool showError = !pointsLoading_ && !pointsError_.empty();
  // the page spinner only once there are rows to page after; before the first
  // page the centred status line says "Loading..." on its own
  const bool paging = pointsLoading_ && !pointsRows_.empty();
  w_.PointsFooterRing().IsActive(paging);
  w_.PointsFooterRing().Visibility(paging ? Visibility::Visible : Visibility::Collapsed);
  kit::SetTextOrCollapse(w_.PointsFooterText(), showError ? Utf8(pointsError_) : hstring{});
  w_.PointsRetryButton().Visibility(showError ? Visibility::Visible : Visibility::Collapsed);
  if (!pointsVc_) return;  // the status line already says why there is no board
  if (pointsRows_.empty() && !showError) {
    w_.PointsStatusText().Text(pointsHasLoaded_ ? Loc("points_leaderboard_empty")
                                                : Loc("loading"));
    w_.PointsStatusText().Visibility(Visibility::Visible);
  } else {
    w_.PointsStatusText().Visibility(Visibility::Collapsed);
  }
}

// ---- the position indicator ---------------------------------------------------
// A slider over ranks 1..N at the points scroller's right edge while the board
// is longer than the pane (mmm/DESIGNSTYLE.md "Long ranked lists: tab reset
// and a draggable position indicator"). The thumb sits at the first row in
// view over the total and is as long as the loaded window over the total;
// dragging it shows the rank and tier beside it and, on release, asks the
// controller for the window at that rank. A hidden Slider under the thumb is
// its keyboard and UI Automation face (arrows move and seek; a range value
// to assistive tech). The math is LeaderboardIndicator.h.

namespace {
constexpr double kIndicatorWidth = 32.0;  // the 24px thumb with 4px of air each side
constexpr double kIndicatorPad = 8.0;     // the track stops short of the scroller's ends
constexpr double kIndicatorTrackWidth = 6.0;

Duration IndicatorMillis(int64_t ms) {
  return Duration{std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(
                      std::chrono::milliseconds(ms)),
                  DurationType::TimeSpan};
}
}  // namespace

void WalletPage::BuildPointsIndicator() {
  namespace shapes = winrt::Microsoft::UI::Xaml::Shapes;
  namespace automation = winrt::Microsoft::UI::Xaml::Automation;
  namespace input = winrt::Microsoft::UI::Xaml::Input;
  auto weak = w_.get_weak();
  auto alive = alive_;

  // the overlay: a canvas over the scroller's row of the points host, at its right edge
  pointsIndicator_ = Canvas{};
  pointsIndicator_.Width(kIndicatorWidth);
  pointsIndicator_.HorizontalAlignment(HorizontalAlignment::Right);
  pointsIndicator_.VerticalAlignment(VerticalAlignment::Stretch);
  pointsIndicator_.Visibility(Visibility::Collapsed);
  Grid::SetRow(pointsIndicator_, 1);
  w_.PointsHost().Children().Append(pointsIndicator_);
  pointsIndicator_.SizeChanged([weak, alive](IInspectable const&, SizeChangedEventArgs const&) {
    if (!*alive) return;
    if (auto self = weak.get()) self->wallet().UpdatePointsIndicator();
  });

  // the faint track
  pointsTrack_ = shapes::Rectangle{};
  pointsTrack_.Width(kIndicatorTrackWidth);
  pointsTrack_.RadiusX(kIndicatorTrackWidth / 2);
  pointsTrack_.RadiusY(kIndicatorTrackWidth / 2);
  pointsTrack_.Fill(colors::DecorationBrush());
  Canvas::SetLeft(pointsTrack_, (kIndicatorWidth - kIndicatorTrackWidth) / 2);
  Canvas::SetTop(pointsTrack_, kIndicatorPad);
  pointsIndicator_.Children().Append(pointsTrack_);

  // the keyboard and UIA face of the thumb: a real slider over the track, unseen
  pointsSlider_ = Slider{};
  pointsSlider_.Orientation(Orientation::Vertical);
  pointsSlider_.IsDirectionReversed(true);  // rank 1 at the top
  pointsSlider_.Minimum(1);
  pointsSlider_.Maximum(1);
  pointsSlider_.StepFrequency(1);
  pointsSlider_.Opacity(0);
  pointsSlider_.IsHitTestVisible(false);
  pointsSlider_.Width(kIndicatorWidth);
  automation::AutomationProperties::SetName(pointsSlider_, Loc("leaderboard_position_indicator"));
  Canvas::SetLeft(pointsSlider_, 0);
  Canvas::SetTop(pointsSlider_, kIndicatorPad);
  pointsSlider_.ValueChanged(
      [weak, alive](IInspectable const&,
                    winrt::Microsoft::UI::Xaml::Controls::Primitives::RangeBaseValueChangedEventArgs const& e) {
        if (!*alive) return;
        auto self = weak.get();
        if (!self) return;
        auto& page = self->wallet();
        if (page.applyingPointsSlider_) return;  // the page set it, not the keyboard
        const int64_t rank = static_cast<int64_t>(std::llround(e.NewValue()));
        page.ShowPointsDragLabel(rank);
        page.HidePointsDragLabel(/*fade=*/true);
        page.SeekPoints(rank);
      });
  pointsIndicator_.Children().Append(pointsSlider_);

  // the accent thumb
  pointsThumb_ = shapes::Rectangle{};
  pointsThumb_.Width(leaderboard::kThumbWidth);
  pointsThumb_.Height(leaderboard::kThumbMinHeight);
  pointsThumb_.RadiusX(6);
  pointsThumb_.RadiusY(6);
  pointsThumb_.Fill(colors::AccentBrush());
  pointsThumb_.Opacity(0.85);
  // the slider speaks for it
  automation::AutomationProperties::SetAccessibilityView(
      pointsThumb_, winrt::Microsoft::UI::Xaml::Automation::Peers::AccessibilityView::Raw);
  Canvas::SetLeft(pointsThumb_, (kIndicatorWidth - leaderboard::kThumbWidth) / 2);
  Canvas::SetTop(pointsThumb_, kIndicatorPad);
  pointsThumb_.PointerPressed([weak, alive](IInspectable const&, input::PointerRoutedEventArgs const& e) {
    if (!*alive) return;
    auto self = weak.get();
    if (!self) return;
    auto& page = self->wallet();
    page.OnPointsThumbPressed(e.GetCurrentPoint(page.pointsIndicator_).Position().Y, e);
  });
  pointsThumb_.PointerMoved([weak, alive](IInspectable const&, input::PointerRoutedEventArgs const& e) {
    if (!*alive) return;
    auto self = weak.get();
    if (!self) return;
    auto& page = self->wallet();
    if (!page.pointsDragging_) return;
    page.OnPointsThumbMoved(e.GetCurrentPoint(page.pointsIndicator_).Position().Y);
    e.Handled(true);
  });
  auto released = [weak, alive](IInspectable const&, input::PointerRoutedEventArgs const& e) {
    if (!*alive) return;
    auto self = weak.get();
    if (!self) return;
    auto& page = self->wallet();
    if (!page.pointsDragging_) return;
    page.pointsThumb_.ReleasePointerCapture(e.Pointer());
    page.OnPointsThumbReleased();
    e.Handled(true);
  };
  pointsThumb_.PointerReleased(released);
  pointsThumb_.PointerCanceled(released);
  pointsThumb_.PointerCaptureLost(released);
  // a press on the track brings the thumb under the pointer and picks it up
  pointsTrack_.PointerPressed([weak, alive](IInspectable const&, input::PointerRoutedEventArgs const& e) {
    if (!*alive) return;
    auto self = weak.get();
    if (!self) return;
    auto& page = self->wallet();
    page.OnPointsThumbPressed(e.GetCurrentPoint(page.pointsIndicator_).Position().Y, e);
  });
  pointsIndicator_.Children().Append(pointsThumb_);

  // the floating label beside the thumb: the rank, the tier beneath
  pointsIndicatorLabel_ = Border{};
  pointsIndicatorLabel_.Background(colors::CardBrush());
  pointsIndicatorLabel_.BorderBrush(colors::BorderBrush());
  pointsIndicatorLabel_.BorderThickness(ThicknessHelper::FromUniformLength(1));
  pointsIndicatorLabel_.CornerRadius(CornerRadiusHelper::FromUniformRadius(8));
  pointsIndicatorLabel_.Padding(ThicknessHelper::FromLengths(12, 8, 12, 8));
  pointsIndicatorLabel_.HorizontalAlignment(HorizontalAlignment::Right);
  pointsIndicatorLabel_.VerticalAlignment(VerticalAlignment::Top);
  pointsIndicatorLabel_.IsHitTestVisible(false);
  pointsIndicatorLabel_.Visibility(Visibility::Collapsed);
  automation::AutomationProperties::SetAccessibilityView(
      pointsIndicatorLabel_, winrt::Microsoft::UI::Xaml::Automation::Peers::AccessibilityView::Raw);
  StackPanel lines;
  pointsIndicatorRank_ = TextBlock{};
  pointsIndicatorRank_.FontSize(14);
  pointsIndicatorRank_.Foreground(colors::TextBrush());
  pointsIndicatorRank_.HorizontalAlignment(HorizontalAlignment::Right);
  pointsIndicatorTier_ = TextBlock{};
  pointsIndicatorTier_.FontSize(11);
  pointsIndicatorTier_.Foreground(colors::MutedBrush());
  pointsIndicatorTier_.HorizontalAlignment(HorizontalAlignment::Right);
  lines.Children().Append(pointsIndicatorRank_);
  lines.Children().Append(pointsIndicatorTier_);
  pointsIndicatorLabel_.Child(lines);
  Grid::SetRow(pointsIndicatorLabel_, 1);
  w_.PointsHost().Children().Append(pointsIndicatorLabel_);
}

// The first row in view, from the scroller; the thumb follows it.
void WalletPage::RefreshPointsPosition() {
  if (!pointsRows_.empty()) {
    pointsFirstVisible_ = leaderboard::FirstVisiblePosition(
        w_.PointsScroll().VerticalOffset(), kPointsTableHeaderHeight, kPointsRowHeight,
        pointsFirstPosition_, static_cast<int64_t>(pointsRows_.size()));
  } else {
    pointsFirstVisible_ = pointsFirstPosition_;
  }
  UpdatePointsIndicator();
}

void WalletPage::UpdatePointsIndicator() {
  if (!pointsIndicator_) return;
  auto const scroll = w_.PointsScroll();
  const bool boardShowing = pointsBoardShowing_ &&
                            w_.LeaderboardHost().Visibility() == Visibility::Visible &&
                            !pointsRows_.empty();
  const double trackHeight = pointsIndicator_.ActualHeight() - 2 * kIndicatorPad;
  const auto thumb = boardShowing
                         ? leaderboard::ThumbFor(pointsFirstVisible_,
                                                 static_cast<int64_t>(pointsRows_.size()),
                                                 pointsTotalRanked_, trackHeight,
                                                 scroll.ExtentHeight(), scroll.ViewportHeight())
                         : leaderboard::Thumb{};
  // hidden while the list is shorter than the pane; the canvas itself stays
  // in the tree (collapsed) so its height is known when the list grows
  const bool show = boardShowing && (thumb.visible || pointsIndicator_.ActualHeight() <= 0);
  pointsIndicator_.Visibility(show ? Visibility::Visible : Visibility::Collapsed);
  // the indicator is the list's scrollbar while it shows, and the table
  // steps in from under its strip
  scroll.VerticalScrollBarVisibility(thumb.visible ? ScrollBarVisibility::Hidden
                                                   : ScrollBarVisibility::Auto);
  w_.PointsRows().Margin(ThicknessHelper::FromLengths(0, 0, thumb.visible ? kIndicatorWidth : 0, 0));
  if (!thumb.visible) {
    pointsTrack_.Visibility(Visibility::Collapsed);
    pointsThumb_.Visibility(Visibility::Collapsed);
    pointsSlider_.Visibility(Visibility::Collapsed);
    if (pointsDragging_) {
      pointsDragging_ = false;
      HidePointsDragLabel(/*fade=*/false);
    }
    return;
  }
  pointsTrack_.Visibility(Visibility::Visible);
  pointsThumb_.Visibility(Visibility::Visible);
  pointsSlider_.Visibility(Visibility::Visible);
  pointsTrack_.Height(trackHeight);
  pointsSlider_.Height(trackHeight);
  pointsThumb_.Height(thumb.height);
  pointsThumb_.Opacity(pointsDragging_ ? 1.0 : 0.85);
  Canvas::SetTop(pointsThumb_, kIndicatorPad + (pointsDragging_ ? pointsDragTop_ : thumb.top));
  // the slider mirrors the rank in view: arrows step by a window, page keys
  // by a tenth of the list
  const int64_t rank = pointsDragging_ ? pointsDragRank_ : pointsFirstVisible_;
  applyingPointsSlider_ = true;
  pointsSlider_.Maximum(static_cast<double>(std::max<int64_t>(1, pointsTotalRanked_)));
  pointsSlider_.SmallChange(static_cast<double>(std::max<size_t>(1, pointsRows_.size())));
  pointsSlider_.LargeChange(static_cast<double>(std::max<int64_t>(
      static_cast<int64_t>(std::max<size_t>(1, pointsRows_.size())), pointsTotalRanked_ / 10)));
  pointsSlider_.Value(static_cast<double>(rank));
  applyingPointsSlider_ = false;
}

void WalletPage::OnPointsThumbPressed(double y, winrt::Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& e) {
  const double trackHeight = pointsIndicator_.ActualHeight() - 2 * kIndicatorPad;
  const double thumbHeight = pointsThumb_.Height();
  if (trackHeight <= 0 || pointsTotalRanked_ <= 0) return;
  const double thumbTop = Canvas::GetTop(pointsThumb_) - kIndicatorPad;
  const double pressed = y - kIndicatorPad;
  // a press on the thumb picks it up where it is; a press on the track
  // brings the thumb under the pointer
  const bool onThumb = pressed >= thumbTop && pressed <= thumbTop + thumbHeight;
  pointsDragTop_ = onThumb ? thumbTop
                           : std::clamp(pressed - thumbHeight / 2, 0.0, std::max(0.0, trackHeight - thumbHeight));
  pointsDragGrab_ = pressed - pointsDragTop_;
  pointsDragging_ = true;
  pointsThumb_.CapturePointer(e.Pointer());
  pointsSlider_.Focus(FocusState::Programmatic);
  e.Handled(true);
  OnPointsThumbMoved(y);
}

void WalletPage::OnPointsThumbMoved(double y) {
  if (!pointsDragging_) return;
  const double trackHeight = pointsIndicator_.ActualHeight() - 2 * kIndicatorPad;
  const double thumbHeight = pointsThumb_.Height();
  pointsDragTop_ = std::clamp(y - kIndicatorPad - pointsDragGrab_, 0.0,
                              std::max(0.0, trackHeight - thumbHeight));
  pointsDragRank_ = leaderboard::RankForThumbTop(pointsDragTop_, thumbHeight, trackHeight,
                                                 pointsTotalRanked_);
  ShowPointsDragLabel(pointsDragRank_);
  UpdatePointsIndicator();
}

void WalletPage::OnPointsThumbReleased() {
  if (!pointsDragging_) return;
  pointsDragging_ = false;
  HidePointsDragLabel(/*fade=*/true);
  SeekPoints(pointsDragRank_);
  UpdatePointsIndicator();
}

// A rank inside the loaded window is a scroll; any other asks the controller
// for the window at that rank, and the scroller goes to its first row when it
// lands (ReadPointsBoard).
void WalletPage::SeekPoints(int64_t rank) {
  if (pointsRows_.empty() || pointsTotalRanked_ <= 0) return;
  rank = std::clamp<int64_t>(rank, 1, pointsTotalRanked_);
  const int64_t last = pointsFirstPosition_ + static_cast<int64_t>(pointsRows_.size()) - 1;
  if (rank >= pointsFirstPosition_ && rank <= last) {
    w_.PointsScroll().ChangeView(
        nullptr,
        winrt::Windows::Foundation::IReference<double>{
            kPointsTableHeaderHeight + static_cast<double>(rank - pointsFirstPosition_) * kPointsRowHeight},
        nullptr, true);
    return;
  }
  if (!pointsVc_) return;
  pointsSeekPending_ = true;
  pointsVc_->seekToRank(rank);
}

void WalletPage::ShowPointsDragLabel(int64_t rank) {
  if (!pointsIndicatorLabel_) return;
  if (pointsLabelFade_) {
    pointsLabelFade_.Stop();
    pointsLabelFade_ = nullptr;
  }
  std::wstring rankText = L"#" + urnw::Widen(leaderboard::GroupedRank(rank));
  hstring tier;
  if (auto parts = urnet::pointsLeaderboardScrollLabel(rank, pointsTotalRanked_)) {
    if (!parts->rank_text.empty()) rankText = urnw::Widen(parts->rank_text);
    const std::string tierKey = leaderboard::TierLabelKey(parts->tier);
    if (tierKey == "leaderboard_tier_top") {
      tier = hstring{urnw::Format("leaderboard_tier_top", parts->tier_percent)};
    } else if (tierKey == "leaderboard_tier_rest") {
      tier = Loc("leaderboard_tier_rest");
    }
  }
  pointsIndicatorRank_.Text(hstring{rankText});
  kit::SetTextOrCollapse(pointsIndicatorTier_, tier);
  pointsIndicatorLabel_.Opacity(1.0);
  pointsIndicatorLabel_.Visibility(Visibility::Visible);
  // beside the thumb's middle
  pointsIndicatorLabel_.Measure(winrt::Windows::Foundation::Size{
      std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity()});
  const double labelHeight = pointsIndicatorLabel_.DesiredSize().Height;
  const double middle = Canvas::GetTop(pointsThumb_) + pointsThumb_.Height() / 2;
  pointsIndicatorLabel_.Margin(
      ThicknessHelper::FromLengths(0, std::max(0.0, middle - labelHeight / 2), kIndicatorWidth + 8, 0));
}

// The label leaves after a beat: a short hold, then a fade.
void WalletPage::HidePointsDragLabel(bool fade) {
  if (!pointsIndicatorLabel_) return;
  if (pointsLabelFade_) {
    pointsLabelFade_.Stop();
    pointsLabelFade_ = nullptr;
  }
  if (!fade) {
    pointsIndicatorLabel_.Visibility(Visibility::Collapsed);
    return;
  }
  namespace anim = winrt::Microsoft::UI::Xaml::Media::Animation;
  anim::DoubleAnimation a;
  a.From(1.0);
  a.To(0.0);
  a.BeginTime(std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(
      std::chrono::milliseconds(600)));
  a.Duration(IndicatorMillis(250));
  anim::Storyboard::SetTarget(a, pointsIndicatorLabel_);
  anim::Storyboard::SetTargetProperty(a, L"Opacity");
  anim::Storyboard sb;
  sb.Children().Append(a);
  auto weak = w_.get_weak();
  auto alive = alive_;
  sb.Completed([weak, alive](IInspectable const&, IInspectable const&) {
    if (!*alive) return;
    auto self = weak.get();
    if (!self) return;
    auto& page = self->wallet();
    if (!page.pointsLabelFade_) return;  // a later show overtook this fade
    page.pointsIndicatorLabel_.Visibility(Visibility::Collapsed);
    page.pointsIndicatorLabel_.Opacity(1.0);
    page.pointsLabelFade_ = nullptr;
  });
  pointsLabelFade_ = sb;
  sb.Begin();
}

// After a seek: the window's first row to the top of the pane, once the new
// rows are laid out.
void WalletPage::ScrollPointsToFirstRow() {
  if (pointsRows_.empty()) return;
  w_.PointsRows().UpdateLayout();
  w_.PointsScroll().ChangeView(nullptr,
                               winrt::Windows::Foundation::IReference<double>{kPointsTableHeaderHeight},
                               nullptr, true);
}

// A board tab activated (the active one included): its list to the top; the
// points board also reloads from the top when its window moved away from it.
void WalletPage::ResetBoardList(Board board) {
  if (board == Board::Protocol) {
    // the Protocol list always starts at position 1: only the scroll moves
    protocol_->ScrollToTop();
    return;
  }
  const bool pointsBoard = board == Board::Points;
  const auto reset =
      leaderboard::TabResetFor(pointsBoard, pointsVc_.has_value(), pointsFirstPosition_);
  if (reset.scrollToTop) {
    if (pointsBoard) {
      w_.PointsScroll().ChangeView(nullptr, winrt::Windows::Foundation::IReference<double>{0.0},
                                   nullptr, true);
    } else if (auto children = w_.LeaderboardDataHost().Children(); children.Size() > 0) {
      if (auto scroll = children.GetAt(0).try_as<ScrollViewer>()) {
        scroll.ChangeView(nullptr, winrt::Windows::Foundation::IReference<double>{0.0}, nullptr,
                          true);
      }
    }
  }
  if (reset.reloadFromTop && pointsVc_) {
    pointsSeekPending_ = false;
    pointsVc_->reloadFromTop();
  }
  RefreshPointsPosition();
}

// Switches the sort; the controller clears its rows and reloads.
void WalletPage::OnPointsSortChanged(std::string const& sort) {
  if (sort == pointsSort_ || !urnet::isPointsLeaderboardSort(sort)) return;
  // reflect the chip immediately; the controller confirms on its event
  pointsSort_ = sort;
  if (pointsVc_) pointsVc_->setSort(sort);
  RenderPointsRows();
  RenderPointsHeader();
}

// Asks for the next page when the last visible row is within reach of the end.
void WalletPage::OnPointsScroll() {
  RefreshPointsPosition();
  if (!pointsVc_) return;
  auto const scroll = w_.PointsScroll();
  const int64_t rowCount = static_cast<int64_t>(pointsRows_.size());
  const int64_t last = emoji::LastVisibleRow(scroll.VerticalOffset(), scroll.ViewportHeight(),
                                             kPointsTableHeaderHeight, kPointsRowHeight, rowCount);
  // near the window's first row with rows above it (after a seek): the page
  // before; otherwise near its last row: the page after
  const int64_t firstVisibleRow = pointsFirstVisible_ - pointsFirstPosition_;
  if (leaderboard::ShouldLoadMoreBefore(firstVisibleRow, pointsLoading_, pointsHasMoreBefore_,
                                        !pointsError_.empty())) {
    pointsVc_->loadMoreBefore();
  } else if (emoji::ShouldLoadMore(last, rowCount, pointsLoading_, pointsEnd_,
                                   !pointsError_.empty())) {
    pointsVc_->loadMore();
  }
}

// Retries after an error: the controller re-requests the same page.
void WalletPage::OnPointsRetry() {
  if (!pointsVc_) {
    EnsurePointsBoard();
    return;
  }
  if (pointsRows_.empty()) {
    pointsVc_->refresh();
  } else {
    pointsVc_->loadMore();
  }
}

void WalletPage::SetPointsToggle(bool isPublic) {
  if (!pointsPublicToggle_) return;
  applyingPointsToggle_ = true;
  pointsPublicToggle_.IsOn(isPublic);
  applyingPointsToggle_ = false;
}

void WalletPage::OnPointsPublicToggled() {
  // the handler cannot tell a user flip from the programmatic write that
  // renders the answer, so the write sets a flag and this returns
  if (applyingPointsToggle_) return;
  // while a change is on its way the switch stands where the person put it
  if (settingPointsPublic_) {
    SetPointsToggle(pointsPublic_);
    return;
  }
  RequestNamePublic(pointsPublicToggle_.IsOn());
}

// Both switches show pointsPublic_, and neither takes a flip while a write of
// it is out.
void WalletPage::SyncNameSwitches() {
  SetPointsToggle(pointsPublic_);
  pointsPublicWait_.Set(pointsPublicToggle_, settingPointsPublic_);
  protocol_->ApplyNamePublic(pointsPublic_, settingPointsPublic_);
}

void WalletPage::RequestNamePublic(bool requested) {
  if (requested == pointsPublic_) {
    SyncNameSwitches();
    return;
  }
  if (!CanCallApi()) {
    SyncNameSwitches();
    RefuseNoSession();
    return;
  }
  EnsurePointsBoard();
  if (!pointsVc_) {
    SyncNameSwitches();
    return;
  }
  // The sdk holds the new value in `me` from now on, reads the rows again on
  // success and puts the server's value back on failure; it takes one change
  // at a time (false, and no answer, while one is out). The answer only
  // words a failure.
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  auto alive = alive_;
  pointsVc_->setPublic(
      requested, [queue, weak, alive](std::optional<urnet::SetPointsLeaderboardPublicResult> result,
                                      std::optional<std::string> err) {
        std::string error = err ? *err : std::string();
        if (error.empty() && result && result->error) error = result->error->message;
        const bool ok = result && error.empty();
        if (!ok) urnw::LogError("points board: setPublic failed: {}", urnw::LogText(error));
        queue.TryEnqueue([weak, alive, ok, error] {
          if (!*alive) return;
          if (auto self = weak.get()) self->wallet().ApplyPointsPublicResult(ok, error);
        });
      });
  // both switches show the held value and the busy state now, or snap back
  // when a change was already out
  ReadPointsBoard();
}

void WalletPage::ApplyPointsPublicResult(bool ok, std::string const& serverError) {
  if (ok) {
    // the Protocol board's rows show or hide the own name too (the sdk reads
    // the points rows and `me` again itself)
    protocol_->ReloadAfterNameChange();
    return;
  }
  Notify(serverError.empty() ? Loc("something_went_wrong") : H(serverError),
         InfoBarSeverity::Error);
}

// Stores the tag (already normalized by the SDK), or an empty string to clear
// it, through the points controller (SetEmojiTag): it holds the new tag in
// `me` from now on, reads the rows again on success and puts the server's tag
// back on failure, one save at a time. `done` gets the server's message on
// failure, on the UI thread.
void WalletPage::SaveEmojiTag(std::string tag, std::function<void(std::string)> done) {
  if (savingEmojiTag_) return;
  if (!CanCallApi()) {
    RefuseNoSession();
    done(urnw::Narrow(std::wstring{Loc("please_login_to_urnetwork")}));
    return;
  }
  EnsurePointsBoard();
  if (!pointsVc_) {
    done(urnw::Narrow(std::wstring{Loc("something_went_wrong")}));
    return;
  }
  auto queue = w_.DispatcherQueue();
  auto alive = alive_;
  pointsVc_->setEmojiTag(
      tag, [queue, alive, done](std::optional<urnet::SetEmojiTagResult> result,
                                std::optional<std::string> err) {
        std::string error = err ? *err : std::string();
        if (error.empty() && result && result->error) error = result->error->message;
        if (error.empty() && !result) error = "set emoji tag: no result";
        if (!error.empty()) {
          urnw::LogError("points board: setEmojiTag failed: {}", urnw::LogText(error));
        }
        queue.TryEnqueue([alive, done, error] {
          if (!*alive) return;
          if (done) done(error);
        });
      });
  // the header shows the held tag and the busy state now
  ReadPointsBoard();
}

winrt::fire_and_forget WalletPage::OnEditEmoji() {
  if (w_.sheetOpen()) co_return;
  if (!CanCallApi()) {
    RefuseNoSession();
    co_return;
  }
  auto self = w_.get_strong();
  auto weak = w_.get_weak();
  auto alive = alive_;
  self->SetSheetOpen(true);
  try {
    emojiSheet_ = urnw::EmojiTagSheet::Create(
        self->Content().XamlRoot(), emojiTag_,
        [weak, alive](std::string tag, std::function<void(std::string)> done) {
          if (!*alive) return;
          if (auto w = weak.get()) w->wallet().SaveEmojiTag(std::move(tag), std::move(done));
        });
    co_await self->wallet().emojiSheet_->Dialog().ShowAsync();
  } catch (winrt::hresult_error const& e) {
    urnw::LogError("points board: the emoji sheet failed to open: {}",
                   urnw::Narrow(std::wstring{e.message()}));
  } catch (...) {
    urnw::LogError("points board: the emoji sheet failed to open");
  }
  self->wallet().emojiSheet_.reset();
  self->SetSheetOpen(false);
}

// --preview-ui: the board on its real empty state, with no controller
void WalletPage::SettlePointsBoardPreview() {
  ClosePointsBoard();
  pointsHasLoaded_ = true;
  w_.PointsStatusText().Text(Loc("points_leaderboard_empty"));
  w_.PointsStatusText().Visibility(Visibility::Visible);
}

void WalletPage::ApplyProvideState(urnw::LiveStats const& stats) {
  const auto visual = urnw::ProvideModeVisualFor(stats.provideMode, stats.providePaused);
  w_.WalletProvideModeDot().Fill(urnw::colors::MakeBrush(visual.color));
  w_.WalletProvideModeRing().Stroke(urnw::colors::MakeBrush(visual.color));
  w_.WalletProvideModeRing().Visibility(visual.ring ? Visibility::Visible : Visibility::Collapsed);
  // read once: on the DeviceRemote the control mode is an rpc into the service
  // as stored: this runs on every stats push, on the UI thread
  const std::string controlMode = Sdk().StoredProvideControlMode();
  // the known control mode strings are the store keys of their labels; no
  // mode or an unknown one shows Never (provide::LabelKey)
  w_.WalletProvideModeValue().Text(Loc(urnw::provide::LabelKeyFor(controlMode)));
  // The idle reason under the row (P008) follows every live update, so it is
  // painted ahead of the gate's early return.
  provideControlMode_ = provideridle::ProvideControlModeFrom(controlMode);
  liveProvideMode_ = stats.provideMode;
  providePaused_ = stats.providePaused;
  ApplyProvideReason();
  // the gate reads the same value the row shows: the provide mode the user
  // picked. Never hides every provider plot behind the disabled message,
  // whatever the device's live provide state says.
  const bool enabled = controlMode != "never";
  provideStateKnown_ = true;
  if (enabled != providingEnabled_) {
    providingEnabled_ = enabled;
    // the provider statistics share this gate (O8)
    ApplyStatsSections(/*force=*/false);
    if (enabled) {
      LoadReliability();  // repaint the chart the gate was hiding
    } else {
      ApplyReliability(std::nullopt, Fetch::Ready);  // the gate paints the message
    }
  }
  // The provider status controller (P008) follows the gate and the session's
  // device on every update: a session that comes up, or a new one, brings
  // another device.
  ReconcileProviderStatus();
}

// ---- the statistics groups (connect/EXTENDER.md O5, O8) ------------------------

void WalletPage::BuildCharts() {
  // The extender statistics: the extender series in its Remote route, egress
  // toward the clients above and ingress toward the operator below, bytes in the
  // pale H1 blue and reads in the count series' pink, counted in reads per second
  // since a relay read is not a packet.
  extenderChart_ = std::make_unique<urnw::TransferChart>(
      w_.WalletExtenderChartHost(), urnw::Localized("extender"), urnw::ThroughputRoute::Remote,
      urnw::colors::kUrLightBlue, urnw::colors::kUrPink, urnw::TransferChart::CountUnit::Reads);
  // The provider statistics: the provider series' Local chart, its transport
  // distribution (whose click opens the provider transport settings) and its
  // Blocked chart at half height, the Connect page's colours.
  providerLocalChart_ = std::make_unique<urnw::TransferChart>(
      w_.WalletProviderLocalChartHost(), urnw::Localized("local"), urnw::ThroughputRoute::Local,
      urnw::colors::kUrGreen, urnw::colors::kUrPink);
  providerTransportBar_ = std::make_unique<urnw::TransportBar>(
      w_.WalletProviderTransportBarHost(), [weak = w_.get_weak()] {
        if (auto self = weak.get()) self->wallet().ShowProviderTransportSettingsSheet();
      });
  // The coral is the words of its average too, so it is the coral as text
  // (kErrorText: the same coral here, a red that reads in the light theme).
  providerBlockedChart_ = std::make_unique<urnw::TransferChart>(
      w_.WalletProviderBlockedChartHost(), urnw::Localized("blocked"),
      urnw::ThroughputRoute::Block, urnw::colors::kErrorText, urnw::colors::kUrMutedCoral);
  urnw::kit::ClipToBounds(w_.WalletExtenderChartHost());
  urnw::kit::ClipToBounds(w_.WalletProviderLocalChartHost());
  urnw::kit::ClipToBounds(w_.WalletProviderBlockedChartHost());
  // The Demand chart (P008): 60 bars, the oldest minute at the left, standing
  // on the baseline the markup draws, in the Local chart's provider green; the
  // last, the current and partial minute, is drawn lighter.
  // ApplyProviderStatus sets their heights.
  auto bars = w_.WalletProviderDemandBars();
  for (size_t i = 0; i < providerstatus::kBarCount; ++i) {
    bars.ColumnDefinitions().Append(StarColumn());
    winrt::Microsoft::UI::Xaml::Shapes::Rectangle bar{};
    bar.Fill(colors::MakeBrush(colors::kUrGreen));
    bar.VerticalAlignment(VerticalAlignment::Bottom);
    bar.Margin(ThicknessHelper::FromLengths(0.5, 0, 0.5, 0));
    bar.Height(0);
    if (i + 1 == providerstatus::kBarCount) bar.Opacity(0.5);
    Grid::SetColumn(bar, static_cast<int32_t>(i));
    bars.Children().Append(bar);
    demandBars_.push_back(bar);
  }
}

void WalletPage::OnChartTick() {
  // the Connect page's gate on its own view: nothing redraws while the window is
  // hidden or another destination shows
  if (!w_.Visible()) return;
  if (w_.WalletView().Visibility() != Visibility::Visible) return;
  if (extenderChart_) extenderChart_->Tick();
  if (providerLocalChart_) providerLocalChart_->Tick();
  // the bar's boundary tween and empty fade; returns at once unless one runs
  if (providerTransportBar_) providerTransportBar_->Tick();
  if (providerBlockedChart_) providerBlockedChart_->Tick();
}

void WalletPage::ApplyExtenderProvideState(urnw::ExtenderProvideStatusView const& view) {
  extenderProvideView_ = view;
  ApplyExtenderProvideRow();
  // The extender section follows the pushed status, never the throughput tick
  // or the point count: the throughput listener is silent when the role stops
  // inside an idle window (O4).
  if (view.enabled != extenderRunning_) {
    extenderRunning_ = view.enabled;
    ApplyStatsSections(/*force=*/false);
  }
}

void WalletPage::ApplyProvideReason() {
  const provideridle::ProviderIdleReason idle = provideridle::ProviderIdleReasonFor(
      provideControlMode_, liveProvideMode_, providePaused_,
      // the desktop provides on any network, so it is never paused for Wi-Fi
      provideridle::ProvideNetworkMode::All, providerWindowBytes_);
  // the server's reason joins once a status for this device has loaded
  const bool server = ProviderStatusView().sections.serverReason && providerStatus_;
  const providerstatus::Line line = providerstatus::LineFor(
      idle, server ? std::string_view{providerStatus_->reason} : std::string_view{},
      server ? std::string_view{providerStatus_->reason_text} : std::string_view{});
  // never while providing is off, where "Providing is disabled" says it
  const bool shown =
      line.shown() && provideControlMode_ != provideridle::ProvideControlMode::Never;
  // Change opens the Connect page's provide group, as the row above does
  // (OnWalletProvideMode in the markup); it never changes the mode itself.
  // A reason this build does not know reads as the server's English.
  hstring text;
  if (shown) text = line.key.empty() ? hstring{urnw::Widen(line.text)} : Loc(line.key);
  w_.WalletProvideReasonText().Text(text);
  w_.WalletProvideReasonRow().Visibility(shown ? Visibility::Visible : Visibility::Collapsed);
}

void WalletPage::ApplyExtenderProvideRow() {
  const urnw::ExtenderProvideRowModel model =
      urnw::ExtenderProvideRowModelFor(extenderProvideView_);
  // hidden, never disabled, like the settings row it repeats (N1)
  w_.WalletExtenderRow().Visibility(model.visible ? Visibility::Visible
                                                  : Visibility::Collapsed);
  const hstring text{urnw::ExtenderProvideText(model)};
  w_.WalletExtenderDot().Fill(
      urnw::colors::MakeBrush(urnw::ExtenderProvideToneColor(model.tone)));
  w_.WalletExtenderNote().Text(text);
  w_.WalletExtenderNote().Foreground(urnw::ExtenderProvideNoteBrush(model.tone));
  ToolTipService::SetToolTip(w_.WalletExtenderNote(),
                             text.empty() ? IInspectable{nullptr} : winrt::box_value(text));
  // one element named "Extender: <state text>" with the button's trait; the
  // texts inside it are raw in the markup, so the name is not read twice
  winrt::Microsoft::UI::Xaml::Automation::AutomationProperties::SetName(
      w_.WalletExtenderButton(), Loc("extender") + L": " + text);
}

void WalletPage::ApplyProviderThroughput(urnw::ProviderThroughputSnapshot const& snapshot) {
  if (!extenderChart_) return;  // Initialize has not built the charts yet
  // The points are set whether or not their rows show, so a group that appears
  // draws the window it would have shown rather than starting empty.
  extenderChart_->SetPoints(snapshot.extenderPoints, snapshot.windowSeconds);
  providerLocalChart_->SetPoints(snapshot.providerPoints, snapshot.windowSeconds);
  providerBlockedChart_->SetPoints(snapshot.providerPoints, snapshot.windowSeconds);
  // engaged only when the distribution changed, so an idle tick does not
  // rebuild the bar's legend
  if (snapshot.providerDistribution) {
    providerTransportBar_->SetDistribution(*snapshot.providerDistribution);
    providerDistributionSeen_ = !snapshot.providerDistribution->shares.empty();
    // the idle reason's "no traffic yet" reads the provider bytes in the window
    providerWindowBytes_ = snapshot.providerDistribution->byteCount;
    ApplyProvideReason();
  }
  // a hide's clear carries no reading, and the page keeps the one it has
  if (snapshot.hasProviderStats) hasProviderStats_ = *snapshot.hasProviderStats;
  ApplyStatsSections(/*force=*/false);
}

void WalletPage::ResyncProviderStats() {
  ApplyExtenderProvideState(Sdk().CurrentExtenderProvideStatus());
  ApplyProviderThroughput(Sdk().CurrentProviderThroughput());
}

void WalletPage::ApplyStatsSections(bool force) {
  const urnw::ExtenderStatsSections sections =
      urnw::ExtenderStatsSectionsFor(providingEnabled_, hasProviderStats_, extenderRunning_);
  if (!force && statsSections_ && *statsSections_ == sections) return;
  const bool providerWasVisible = statsSections_ && statsSections_->providerVisible;
  statsSections_ = sections;
  const auto shown = [](bool visible) {
    return visible ? Visibility::Visible : Visibility::Collapsed;
  };
  // the extender group, its title and chart together, with no placeholder when
  // hidden: the extender row in the provider group already says why (O4)
  w_.WalletExtenderStatsHeader().Visibility(shown(sections.extenderVisible));
  w_.WalletExtenderChartRow().Visibility(shown(sections.extenderVisible));
  // The provider group keeps its title, the provide mode row and the extender
  // row in every state. Its chart rows collapse and its header says why, the
  // reliability group's mechanism.
  urnw::kit::SetTextOrCollapse(w_.WalletProviderStatsStatus(),
                               sections.disabledMeta ? Loc("providing_disabled") : hstring{});
  w_.WalletProviderLocalChartRow().Visibility(shown(sections.providerVisible));
  w_.WalletProviderTransportBarRow().Visibility(shown(sections.providerVisible));
  w_.WalletProviderBlockedChartRow().Visibility(shown(sections.providerVisible));
  // the Demand chart and its Why? sit with the plots, under the same gate (P008)
  ApplyProviderStatus();
  if (!providerTransportBar_) return;
  if (!sections.providerVisible) {
    providerTransportBar_->SettleEmpty();
  } else if (!providerWasVisible && !providerDistributionSeen_) {
    // DESIGNSTYLE "Placeholders, not pop-in": the legend holds a skeleton until
    // the first distribution lands, which settles it
    providerTransportBar_->BeginLoading();
  }
}

// ---- the provider status (P008) ----------------------------------------------

void WalletPage::ReconcileProviderStatus() {
  // the controller lives on the device: no session, no device, no controller
  const bool device = CanCallApi() && Sdk().hasDevice();
  const uint64_t handle = device ? Sdk().device().handle() : 0;
  bool changed = false;
  // closed while providing is off, and once the device it was opened on goes
  if (providerStatusVcDevice_ != 0 && (!providingEnabled_ || handle != providerStatusVcDevice_)) {
    CloseProviderStatus(/*deviceAlive=*/true);
    changed = true;
  }
  // No session, so no device: the provider is the service's provider-only
  // device, and SdkHost reads its status on the api. Entering or leaving that
  // source starts the readings over, from SdkHost's snapshot on the way in.
  const bool providerOnly = !device && CanCallApi() && provideStateKnown_ && providingEnabled_;
  if (providerOnly != providerOnlySource_) {
    providerOnlySource_ = providerOnly;
    providerStatusLoaded_ = false;
    providerStatusError_.clear();
    providerStatus_.reset();
    providedEpoch_ = 0;
    unpaidByteCount_ = 0;
    if (providerOnly) TakeProviderOnlyReadings(Sdk().CurrentProviderOnlyStatus());
    changed = true;
  }
  // opened once the destination shows with providing enabled, as a live
  // reading says; one that failed to open is not retried on the same device
  if (providerStatusVcDevice_ == 0 && provideStateKnown_ && providingEnabled_ && selected_ &&
      device) {
    OpenProviderStatus(handle);
    changed = true;
  }
  // polling while the destination shows and the window presents; a stop keeps
  // the last snapshot, so coming back shows it while the next poll runs
  const bool run = providerStatusVc_.has_value() && selected_ && presentationActive_;
  if (run != providerStatusStarted_) {
    providerStatusStarted_ = run;
    if (run) {
      providerStatusVc_->start();
    } else if (providerStatusVc_) {
      providerStatusVc_->stop();
    }
  }
  // the provider-only source polls on the same terms
  Sdk().SetProviderOnlyStatusWanted(providerOnly && selected_ && presentationActive_);
  if (changed) ApplyProviderStatus();
}

void WalletPage::OpenProviderStatus(uint64_t device) {
  providerStatusVcDevice_ = device;
  try {
    providerStatusVc_.emplace(Sdk().device().openProviderStatusViewController());
  } catch (std::exception const& e) {
    urnw::LogError("provider status: could not open the controller: {}", e.what());
    providerStatusVc_.reset();
    return;
  }
  auto queue = w_.DispatcherQueue();
  auto weak = w_.get_weak();
  auto alive = alive_;
  // the SDK calls from its own thread, after every poll and after a stop that
  // dropped one; the state is read on the UI thread
  providerStatusSub_.emplace(providerStatusVc_->addProviderStatusListener([queue, weak, alive] {
    queue.TryEnqueue([weak, alive] {
      if (!*alive) return;
      if (auto self = weak.get()) self->wallet().ReadProviderStatus();
    });
  }));
}

void WalletPage::CloseProviderStatus(bool deviceAlive) {
  providerStatusSub_.reset();  // unsubscribes, before the controller closes
  if (providerStatusVc_) {
    // The typed close, on the device that opened it: the generic close stops
    // the controller but cannot release it from the device. A device that is
    // gone took its controllers with it.
    if (deviceAlive && Sdk().hasDevice() && Sdk().device().handle() == providerStatusVcDevice_) {
      Sdk().device().closeProviderStatusViewController(*providerStatusVc_);
    }
    providerStatusVc_.reset();
  }
  providerStatusVcDevice_ = 0;
  providerStatusStarted_ = false;
  providerStatusLoaded_ = false;
  providerStatusError_.clear();
  providerStatus_.reset();
  providedEpoch_ = 0;
  unpaidByteCount_ = 0;
}

void WalletPage::ReadProviderStatus() {
  if (!providerStatusVc_) return;  // closed while this read was queued
  try {
    providerStatusLoaded_ = providerStatusVc_->getIsLoaded();
    std::string error = providerStatusVc_->getLastFetchError();
    // once per new error: until the route is deployed every poll answers 404
    if (!error.empty() && error != providerStatusError_) {
      urnw::LogWarn("provider status: a poll failed: {}", urnw::LogText(error));
    }
    providerStatusError_ = std::move(error);
    providerStatus_ = providerStatusVc_->getProviderStatus();
    // the network's data in the newest settled SN25 epoch, 0 without one
    providedEpoch_ = providerStatusVc_->getProvidedEpoch();
    unpaidByteCount_ = providerStatusVc_->getUnpaidByteCount();
  } catch (std::exception const& e) {
    // a malformed document must never take the page down
    urnw::LogError("provider status: reading the controller failed: {}", e.what());
    return;
  } catch (...) {
    urnw::LogError("provider status: reading the controller failed");
    return;
  }
  ApplyProviderStatus();
}

void WalletPage::ApplyProviderOnlyStatus(urnw::ProviderOnlyStatus const& status) {
  // a session's controller, or no source at all, owns the readings now
  if (!providerOnlySource_) return;
  TakeProviderOnlyReadings(status);
  ApplyProviderStatus();
}

void WalletPage::TakeProviderOnlyReadings(urnw::ProviderOnlyStatus const& status) {
  // once per new error, as ReadProviderStatus logs the controller's
  if (!status.error.empty() && status.error != providerStatusError_) {
    urnw::LogWarn("provider status: no status for the provider-only device: {}",
                  urnw::LogText(status.error));
  }
  providerStatusLoaded_ = status.loaded;
  providerStatusError_ = status.error;
  providerStatus_ = status.status;
  providedEpoch_ = status.providedEpoch;
  unpaidByteCount_ = status.unpaidByteCount;
}

providerstatus::View WalletPage::ProviderStatusView() const {
  // neither a controller nor the provider-only source (signed out, providing
  // off, --preview-ui) reads as a failed poll: the status is unavailable,
  // never loading for good
  const bool fetchFailed =
      (!providerStatusVc_ && !providerOnlySource_) || !providerStatusError_.empty();
  // What the area shows is the sdk's rule over the readings, whichever source
  // the page took them from (urnet::providerDemandViewFor, the rule of the
  // controller's getDemandView): no status for this device is unavailable.
  return providerstatus::ViewFor(
      urnet::providerDemandViewFor(providerStatusLoaded_, fetchFailed, providerStatus_),
      providerStatus_);
}

void WalletPage::ApplyProviderStatus() {
  using providerstatus::DemandArea;
  const providerstatus::View view = ProviderStatusView();
  const providerstatus::Sections& sections = view.sections;
  const auto shown = [](bool visible) {
    return visible ? Visibility::Visible : Visibility::Collapsed;
  };
  // Demand and Why? sit with the provider plots, under their gate (the owner's
  // placement); while providing is disabled the plots' message covers them.
  // Demand shows whenever the plots do, its area the sdk's.
  const bool plots = statsSections_ && statsSections_->providerVisible;
  w_.WalletProviderDemandRow().Visibility(shown(plots));
  w_.WalletProviderWhyRow().Visibility(shown(plots && sections.why));
  // loading or unavailable in place of the chart; the chart, its baseline and
  // its axis for the empty hour and the counted one
  hstring status;
  if (sections.area == DemandArea::Loading) status = Loc("loading");
  if (sections.area == DemandArea::Unavailable) status = Loc("provider_status_unavailable");
  kit::SetTextOrCollapse(w_.WalletProviderDemandStatus(), status);
  const bool chart = sections.area == DemandArea::Empty || sections.area == DemandArea::Bars;
  w_.WalletProviderDemandChart().Visibility(shown(chart));
  w_.WalletProviderDemandAxis().Visibility(shown(chart));
  kit::SetTextOrCollapse(w_.WalletProviderDemandEmpty(),
                         sections.area == DemandArea::Empty ? Loc("provider_status_histogram_empty")
                                                            : hstring{});
  kit::SetTextOrCollapse(
      w_.WalletProviderDemandTotal(),
      sections.area == DemandArea::Bars
          ? hstring{urnw::Plural("provider_status_histogram_total", view.histogram.total)}
          : hstring{});
  for (size_t i = 0; i < demandBars_.size() && i < view.histogram.fractions.size(); ++i) {
    demandBars_[i].Height(view.histogram.fractions[i] * kDemandBarsHeight);
  }
  if (providerWhyOpen_) RebuildProviderWhy();
  ApplyProvideReason();
  ApplyProviderProvided();
}

void WalletPage::ApplyProviderProvided() {
  namespace automation = winrt::Microsoft::UI::Xaml::Automation;
  const auto shown = [](bool visible) {
    return visible ? Visibility::Visible : Visibility::Collapsed;
  };
  // This device's data in the newest settled SN25 epoch, from its status, and
  // under it whether SN25 paid for it. Data, never an amount.
  const providerstatus::ProvidedLines lines = providerstatus::ProvidedLinesFor(providerStatus_);
  if (lines.shown) {
    w_.WalletProviderProvidedText().Text(hstring{urnw::Format(
        "provided_in_epoch", lines.epoch, urnw::Widen(urnw::FormatByteCountCompact(lines.byteCount)))});
  }
  kit::SetTextOrCollapse(w_.WalletProviderNotPaidText(),
                         lines.notPaid ? Loc("provided_not_paid_no_wallet") : hstring{});
  w_.WalletProviderProvidedRow().Visibility(shown(lines.shown));
  // The network's unpaid data provided, over all its devices, once there is a
  // settled epoch: the label, the figure and what it is. One fact, read once:
  // "Unpaid data provided, 1.20 GiB".
  const bool unpaid = providerstatus::UnpaidShown(providedEpoch_);
  if (unpaid) {
    const hstring value{urnw::Widen(urnw::FormatByteCountCompact(unpaidByteCount_))};
    w_.WalletUnpaidProvidedValue().Text(value);
    automation::AutomationProperties::SetName(w_.WalletUnpaidProvidedValue(),
                                              Loc("unpaid_data_provided") + L", " + value);
    w_.WalletUnpaidProvidedHelp().Text(
        hstring{urnw::Format("unpaid_data_provided_help", providedEpoch_)});
  }
  w_.WalletUnpaidProvidedRow().Visibility(shown(unpaid));
}

void WalletPage::RebuildProviderWhy() {
  namespace automation = winrt::Microsoft::UI::Xaml::Automation;
  auto panel = w_.WalletProviderWhyPanel();
  panel.Children().Clear();
  if (!providerStatus_) return;
  // one row per ranking number in the server's order, then the country: the
  // label, the value (amber while it holds the device back) and the help line
  for (auto const& row : providerstatus::WhyRowsFor(*providerStatus_, ProviderStatusText())) {
    const hstring label = Loc(row.labelKey);
    StackPanel entry;
    entry.Spacing(4);
    Grid line;
    line.ColumnSpacing(12);
    line.ColumnDefinitions().Append(StarColumn());
    line.ColumnDefinitions().Append(AutoColumn());
    TextBlock labelText = MakeText(label, 13, colors::MutedBrush(), /*wrap=*/true);
    TextBlock valueText = MakeText(hstring{row.value}, 13,
                                   row.passes ? colors::TextBrush()
                                              : colors::MakeBrush(colors::kUrAmber));
    valueText.HorizontalAlignment(HorizontalAlignment::Right);
    valueText.TextAlignment(TextAlignment::Right);
    Grid::SetColumn(valueText, 1);
    line.Children().Append(labelText);
    line.Children().Append(valueText);
    // one fact, read once: "Reliability, last hour, 98% (needs 95%)"
    automation::AutomationProperties::SetAccessibilityView(
        labelText, automation::Peers::AccessibilityView::Raw);
    automation::AutomationProperties::SetName(valueText,
                                              hstring{std::wstring{label} + L", " + row.value});
    entry.Children().Append(line);
    entry.Children().Append(MakeText(Loc(row.helpKey), 11, colors::MutedBrush(), /*wrap=*/true));
    // why the network checks downgraded the device, in the reader's language
    for (auto const& reason : row.reasons) {
      entry.Children().Append(MakeText(hstring{reason}, 11, colors::TextBrush(), /*wrap=*/true));
    }
    panel.Children().Append(entry);
  }
}

void WalletPage::ToggleProviderWhy() {
  providerWhyOpen_ = !providerWhyOpen_;
  w_.WalletProviderWhyPanel().Visibility(providerWhyOpen_ ? Visibility::Visible
                                                          : Visibility::Collapsed);
  // ChevronDown while collapsed, ChevronUp while open
  w_.WalletProviderWhyChevron().Glyph(providerWhyOpen_ ? L"\uE70E" : L"\uE70D");
  if (providerWhyOpen_) RebuildProviderWhy();
}

winrt::fire_and_forget WalletPage::ShowProviderTransportSettingsSheet() {
  if (w_.sheetOpen()) co_return;  // only one ContentDialog can show at a time
  auto self = w_.get_strong();
  w_.SetSheetOpen(true);
  try {
    // ConnectPage::ShowTransportSettingsSheet for the provider policy: the draft
    // opens on the policy the settings listener last pushed, which the Connect
    // page keeps, so opening reads nothing from the device on the UI thread, and
    // applies together on Update
    providerTransportSheet_ = urnw::TransportSettingsSheet::Create(
        self->Content().XamlRoot(), Sdk(), urnw::TransportSettingsKind::Provider,
        self->connect().ProviderTransportSettings());
    co_await providerTransportSheet_->Dialog().ShowAsync();
  } catch (...) {
  }
  providerTransportSheet_.reset();
  w_.SetSheetOpen(false);
}

}  // namespace urnw
