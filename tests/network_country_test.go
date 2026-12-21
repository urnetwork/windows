// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// The network country (open bug P052): the country of the mobile broadband
// network carrying the default route, which the sdk's extender dials fall back
// to while the extender hint cannot be fetched. The pure parts run in
// app/tools/network-country-tests.cpp (the decision and the watch) and
// network-country-protocol-tests.cpp (the wire) against the production
// headers; the reader, SdkHost, ServiceClient and the service need Windows
// (and the app WinRT), so what they must keep doing is read off their sources,
// with comments stripped so prose cannot satisfy a contract.

// The app reads the country, applies it to its own sdk before the space
// manager is built, and hands it to the service: in start_tunnel and
// start_provider, and in set_network_country on every change and every hello.
func TestNetworkCountryAppWiring(t *testing.T) {
	host := SdkHostSource(t)
	initialize := DefinitionBody(t, "SdkHost.cpp", host, "bool SdkHost::Initialize()")
	ProvideRequireOrder(t, "SdkHost::Initialize", initialize,
		"StartNetworkCountryWatch();", "urnet::newNetworkSpaceManager(")

	start := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::StartNetworkCountryWatch()")
	ProvideRequire(t, "StartNetworkCountryWatch", start,
		"std::make_unique<NetworkCountryWatch>(",
		// the read may be left running past destruction: it captures nothing
		"[] { return ReadNetworkCountry(); }",
		"ApplyNetworkCountry(reading);",
		"std::make_unique<DefaultRouteChanges>(networkCountryWatch_->NetworkEventSink())",
		"networkCountryWatch_->WaitFirstReport(kNetworkCountryFirstReadWait)")

	apply := DefinitionBody(t, "SdkHost.cpp", host,
		"void SdkHost::ApplyNetworkCountry(const netcountry::Reading& reading)")
	ProvideRequireOrder(t, "ApplyNetworkCountry", apply,
		"urnet::setNetworkCountryCode(reading.code);", "PushNetworkCountry(")
	// Initialize holds mutex_ while it waits for the first report
	requireNone(t, "ApplyNetworkCountry", apply, "lock(mutex_", "mutex_, std::defer_lock")

	push := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::PushNetworkCountry(const char* why)")
	ProvideRequire(t, "PushNetworkCountry", push, "if (!service_.IsConnected()) return;")
	ProvideRequireOrder(t, "PushNetworkCountry", push,
		"std::scoped_lock pushLock(networkCountryPushMutex_);", "CurrentNetworkCountry()")
	ProvideRequireOrder(t, "PushNetworkCountry", push,
		"CurrentNetworkCountry()", "service_.SetNetworkCountry(country)")
	requireNone(t, "PushNetworkCountry", push, "lock(mutex_", "mutex_, std::defer_lock")

	bootstrap := DefinitionBody(t, "SdkHost.cpp", host, "bool SdkHost::BootstrapSession(")
	ProvideRequireOrder(t, "BootstrapSession", bootstrap, "AdoptServiceFacts(hello);", "PushNetworkCountry(")
	ProvideRequireOrder(t, "BootstrapSession", bootstrap,
		"cfg.network_country_code = networkCountry.code;", "service_.StartTunnel(cfg)")
	ProvideRequireOrder(t, "BootstrapSession", bootstrap,
		"cfg.network_country_source = networkCountry.source;", "service_.StartTunnel(cfg)")

	reconcile := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::ReconcileProviderLocked(")
	ProvideRequireOrder(t, "ReconcileProviderLocked", reconcile,
		"request.network_country_code = networkCountry.code;", "service_.StartProvider(request")
	ProvideRequireOrder(t, "ReconcileProviderLocked", reconcile,
		"request.network_country_source = networkCountry.source;", "service_.StartProvider(request")

	destructor := DefinitionBody(t, "SdkHost.cpp", host, "SdkHost::~SdkHost()")
	ProvideRequireOrder(t, "~SdkHost", destructor,
		"networkCountryChanges_.reset();", "networkCountryWatch_.reset();")
	ProvideRequireOrder(t, "~SdkHost", destructor,
		"networkCountryWatch_.reset();", "std::scoped_lock lock(mutex_);")

	// the notifications die before the watch even without the explicit resets:
	// members are destroyed in reverse declaration order
	header := StripComments(ReadAppSource(t, "SdkHost.h"))
	ProvideRequireOrder(t, "SdkHost.h", header,
		"std::unique_ptr<NetworkCountryWatch> networkCountryWatch_;",
		"std::unique_ptr<DefaultRouteChanges> networkCountryChanges_;")

	client := StripComments(ReadAppSource(t, "ServiceClient.cpp"))
	set := DefinitionBody(t, "ServiceClient.cpp", client,
		"bool ServiceClient::SetNetworkCountry(const proto::SetNetworkCountry& country)")
	ProvideRequire(t, "ServiceClient::SetNetworkCountry", set, "proto::msg::kSetNetworkCountry")
}

// A start request carries the reading it was built with, and the watch's
// thread can push a newer one while it is built. The pipe serves one call at a
// time, so that push can reach the service first, and the start then puts the
// older country back for as long as the network stays put. So after
// start_tunnel and start_provider return, whether they succeeded or not (the
// service applies the country before it can refuse), the app pushes again when
// its reading is no longer the one the request carried.
func TestNetworkCountryStartRequestsConverge(t *testing.T) {
	host := SdkHostSource(t)
	moved := DefinitionBody(t, "SdkHost.cpp", host,
		"void SdkHost::PushNetworkCountryIfMoved(const netcountry::Reading& sent, const char* why)")
	ProvideRequireOrder(t, "PushNetworkCountryIfMoved", moved,
		"if (CurrentNetworkCountry() == sent) return;", "PushNetworkCountry(why);")
	// BootstrapSession and ReconcileProviderLocked hold mutex_
	requireNone(t, "PushNetworkCountryIfMoved", moved, "lock(mutex_", "mutex_, std::defer_lock")

	for _, site := range []struct {
		name      string
		signature string
		start     string
		outcome   string
	}{
		{
			name:      "BootstrapSession",
			signature: "bool SdkHost::BootstrapSession(",
			start:     "service_.StartTunnel(cfg)",
			outcome:   "if (!proto::IsSessionLive(st.state)) {",
		},
		{
			name:      "ReconcileProviderLocked",
			signature: "void SdkHost::ReconcileProviderLocked(",
			start:     "service_.StartProvider(request, &after, &error)",
			outcome:   "if (started) {",
		},
	} {
		body := DefinitionBody(t, "SdkHost.cpp", host, site.signature)
		at := strings.Index(body, site.start)
		if at < 0 {
			t.Errorf("%s no longer calls %s; update this contract", site.name, site.start)
			continue
		}
		// from the start request on: the push follows it, ahead of the branch
		// that reads its outcome
		ProvideRequireOrder(t, site.name, body[at:], "PushNetworkCountryIfMoved(networkCountry, ", site.outcome)
	}
}

// The service applies what the app sends to its own sdk, process-wide: before
// a tunnel session's space is imported, before the provider-only device is
// kept or built (after its refusals), and on set_network_country, which takes
// no session lock and pushes no state.
func TestNetworkCountryServiceWiring(t *testing.T) {
	source := tunnelControllerSource(t)
	set := DefinitionBody(t, "TunnelController.cpp", source,
		"void TunnelController::SetNetworkCountry(const std::string& code, const std::string& source)")
	ProvideRequire(t, "TunnelController::SetNetworkCountry", set,
		"netcountry::Normalized(code, source)",
		"std::scoped_lock lock(networkCountryMutex_);",
		"urnet::setNetworkCountryCode(reading.code);")
	requireNone(t, "TunnelController::SetNetworkCountry", set,
		"lock(mutex_", "mutex_, std::defer_lock", "StatusLocked(", "PublishStatusLocked(")

	startLocked := DefinitionBody(t, "TunnelController.cpp", source,
		"proto::TunnelStatus TunnelController::StartLocked(")
	ProvideRequireOrder(t, "StartLocked", startLocked,
		"SetNetworkCountry(config.network_country_code, config.network_country_source);",
		"ImportNetworkSpaceLocked(config.network_space_json)")

	startProvider := DefinitionBody(t, "TunnelController.cpp", source,
		"bool TunnelController::StartProvider(")
	const applied = "SetNetworkCountry(request.network_country_code, request.network_country_source);"
	ProvideRequireOrder(t, "StartProvider", startProvider, "provide::ProviderStartRefusal(", applied)
	ProvideRequireOrder(t, "StartProvider", startProvider, applied,
		"proto::SameProviderDevice(providerRequest_, request)")
	ProvideRequireOrder(t, "StartProvider", startProvider, applied,
		"ImportNetworkSpaceLocked(request.network_space_json)")

	server := StripComments(ReadServiceSource(t, "ControlServer.cpp"))
	handle := DefinitionBody(t, "ControlServer.cpp", server, "nlohmann::json ControlServer::Handle(")
	at := strings.Index(handle, "proto::msg::kSetNetworkCountry")
	if at < 0 {
		t.Fatal("ControlServer::Handle does not answer set_network_country")
	}
	// the branch, through the brace that opens the next one
	branch := handle[at:]
	if end := strings.Index(branch, "} else"); end >= 0 {
		branch = branch[:end]
	}
	ProvideRequire(t, "the set_network_country branch", branch,
		"tunnel_.SetNetworkCountry(s.network_country_code, s.network_country_source);",
		"reply.ok = true;")
	requireNone(t, "the set_network_country branch", branch, "PushState()")
}

// The honesty rule, on the source: the country comes from the registered
// mobile broadband network or not at all — never from the locale or the
// region setting — and the reader touches nothing that carries the device's or
// the SIM's identifiers. Only SdkHost's apply and the service's setter hand a
// country to the sdk, and the service never reads one itself.
func TestNetworkCountryReaderIsHonest(t *testing.T) {
	reader := StripComments(ReadAppSource(t, "MobileBroadband.cpp"))
	ProvideRequire(t, "MobileBroadband.cpp", reader,
		"IMbnRegistration",
		"GetRegisterState(&state)",
		"GetCurrentDataClass(&dataClass)",
		"GetProviderID(&providerId)",
		"netcountry::ElectDefaultRoute(routes)",
		"netcountry::IsMobileBroadbandInterface(",
		"netcountry::ReadingFor(facts)",
		"row->DestinationPrefix.PrefixLength != 0",
		"CancelMibChangeNotify2(")
	requireNone(t, "MobileBroadband.cpp", reader,
		"GeoID", "GeoName", "GetUserDefaultLocaleName", "GetSystemDefaultLocaleName",
		"GetUserDefaultLCID", "GetLocaleInfo", "GeographicRegion", "GlobalizationPreferences",
		"GetInterfaceCapability", "IMbnSubscriberInformation", "GetSubscriberInformation",
		"GetHomeProvider", "#include \"pch.h\"")

	setter := regexp.MustCompile(`setNetworkCountryCode\(`)
	for name, source := range map[string]string{
		"App/SdkHost.cpp":              SdkHostSource(t),
		"Service/TunnelController.cpp": tunnelControllerSource(t),
	} {
		if count := len(setter.FindAllStringIndex(source, -1)); count != 1 {
			t.Errorf("%s calls setNetworkCountryCode %d times; one place hands the country to the sdk", name, count)
		}
	}
	for _, dir := range []string{"App", "Service", "Common"} {
		entries, err := os.ReadDir(filepath.Join(RepositoryRoot(t), "app", "src", dir))
		if err != nil {
			t.Fatal(err)
		}
		for _, entry := range entries {
			name := entry.Name()
			if entry.IsDir() || !(strings.HasSuffix(name, ".cpp") || strings.HasSuffix(name, ".h")) {
				continue
			}
			if (dir == "App" && name == "SdkHost.cpp") || (dir == "Service" && name == "TunnelController.cpp") {
				continue
			}
			data, err := os.ReadFile(filepath.Join(RepositoryRoot(t), "app", "src", dir, name))
			if err != nil {
				t.Fatal(err)
			}
			text := StripComments(string(data))
			if setter.MatchString(text) {
				t.Errorf("%s/%s hands a country to the sdk; only SdkHost::ApplyNetworkCountry and "+
					"TunnelController::SetNetworkCountry may", dir, name)
			}
			if dir == "Service" && (strings.Contains(text, "ReadNetworkCountry(") ||
				strings.Contains(text, "MobileBroadband.h")) {
				t.Errorf("Service/%s reads the network country; the app reads it and the service applies what it sends", name)
			}
		}
	}
}

// The new files are in their projects, the reader builds without the WinRT
// precompiled header, and the pure headers stay portable.
func TestNetworkCountryProjectEntries(t *testing.T) {
	common := readCommonSource(t, "Common.vcxproj")
	ProvideRequire(t, "Common.vcxproj", common, `<ClInclude Include="NetworkCountry.h" />`)
	app := ReadAppSource(t, "App.vcxproj")
	ProvideRequire(t, "App.vcxproj", app,
		`<ClCompile Include="MobileBroadband.cpp"><PrecompiledHeader>NotUsing</PrecompiledHeader></ClCompile>`,
		`<ClInclude Include="MobileBroadband.h" />`,
		`<ClInclude Include="NetworkCountryWatch.h" />`)
	portable := regexp.MustCompile(`#include\s*<(windows|winsock2|mbnapi|objbase)\.h>|#include\s*"(Sdk|Log|pch)\.h"`)
	for _, header := range []struct{ dir, name string }{
		{dir: "Common", name: "NetworkCountry.h"},
		{dir: "App", name: "NetworkCountryWatch.h"},
		{dir: "App", name: "MobileBroadband.h"},
	} {
		data, err := os.ReadFile(filepath.Join(RepositoryRoot(t), "app", "src", header.dir, header.name))
		if err != nil {
			t.Fatal(err)
		}
		if portable.MatchString(string(data)) {
			t.Errorf("%s/%s must stay portable: its harness runs off Windows", header.dir, header.name)
		}
	}
}
