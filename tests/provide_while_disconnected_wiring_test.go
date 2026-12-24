// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The call sites of the provider-only device (support inbox 1521). The
// lifecycle is pure and runs in provide_lifecycle_test.go; what keeps a
// Windows provider earning while disconnected, and keeps its device from ever
// touching this machine's routes, DNS or firewall, lives in the service and in
// SdkHost, which need Windows and WinRT. So these read their sources, comments
// stripped so prose cannot satisfy a contract: a decision with no caller is the
// defect this repo keeps relearning.

// The service's TunnelController.cpp, comments stripped.
func tunnelControllerSource(t *testing.T) string {
	return StripComments(ReadServiceSource(t, "TunnelController.cpp"))
}

// The provider-only device is steps 3 and 4 of a bring-up and nothing after
// them: no adapter, routes, DNS, firewall, marker, pump, split tunnel, egress
// binding or device RPC listener — and its own slot, so device_ keeps meaning
// the tunnel session's device everywhere else.
func TestProvideWiringProviderTouchesNoMachineState(t *testing.T) {
	source := tunnelControllerSource(t)
	start := DefinitionBody(t, "TunnelController.cpp", source,
		"bool TunnelController::StartProvider(")
	ProvideRequire(t, "StartProvider", start,
		"providerSpace_ = ImportNetworkSpaceLocked(request.network_space_json);",
		"providerDevice_ = std::make_unique<urnet::DeviceLocal>(",
		"NewDeviceLocked(*providerSpace_",
		"providerDevice_->setProviderTransportSettings(",
		"providerDevice_->setProvideControlMode(request.provide_mode);",
		"PublishStatusLocked();")
	for _, forbidden := range []string{
		"Wintun::Load(", "WintunAdapter::Create(", "std::make_unique<NetworkConfig>",
		"ApplyWfpLocked(", "wfp_.Apply(", "setRpcServer(", "std::make_unique<EgressMonitor>",
		"std::make_unique<PacketPump>", "SetActiveMarker(", "splitTunnel_.",
		"PushExcludedToDriver(", "setFlowOwnerLookup(", "setEgressInterfaceIndex(",
		"trace_.Start(", "deadTunnelWatchdog_.Start(", "SetStateLocked(", " device_ = ",
		"networkSpace_ = ",
	} {
		if strings.Contains(start, forbidden) {
			t.Errorf("StartProvider must not call %q: the provider-only device changes "+
				"nothing on this machine", forbidden)
		}
	}
}

// Every refusal is decided with the shared helper, before anything is retired
// or built: a tunnel session, the armed floor, a held device, a restart.
func TestProvideWiringServiceRefusesBeforeBuilding(t *testing.T) {
	start := DefinitionBody(t, "TunnelController.cpp", tunnelControllerSource(t),
		"bool TunnelController::StartProvider(")
	ProvideRequire(t, "StartProvider", start,
		"lock.try_lock_for(kStopLockBudget)",
		"proto::IsSessionLive(state_)",
		"device_ != nullptr",
		"state.firewallInForce = wfp_.State() != WfpState::Off;",
		"SweepAbandonedTeardowns()",
		"state.deviceStillHeld = abandoned.outstanding > 0;",
		"state.restartPending = SelfRestartPending();",
		"provide::RefusalReason(refusal)")
	ProvideRequireOrder(t, "StartProvider", start,
		"provide::ProviderStartRefusal(mode, state)", "RetireProviderDeviceLocked();")
	ProvideRequireOrder(t, "StartProvider", start,
		"provide::ProviderStartRefusal(mode, state)", "NewDeviceLocked(")
	// the same request keeps the device and only applies the mode
	ProvideRequireOrder(t, "StartProvider", start,
		"proto::SameProviderDevice(providerRequest_, request)", "RetireProviderDeviceLocked();")
}

// Every teardown — and so the head of every bring-up, which opens with one —
// retires the provider-only device, after the machine is given back and before
// the session's own device (the same identity) exists, unless the bring-up took
// it for its session first (one device across connect and disconnect). Both
// devices come from one copy of the identity rules.
func TestProvideWiringEveryTeardownRetiresTheProvider(t *testing.T) {
	source := tunnelControllerSource(t)
	stop := DefinitionBody(t, "TunnelController.cpp", source,
		"void TunnelController::StopLocked(bool finalDisarm, bool disconnect, bool selfInitiated)")
	ProvideRequireOrder(t, "StopLocked", stop,
		"RevertMachineStateLocked(finalDisarm, hadRoutes, selfInitiated);", "RetireProviderDeviceLocked();")
	ProvideRequireOrder(t, "StopLocked", stop,
		"RetireProviderDeviceLocked();", "TearDownSessionLocked(keepDevice, &kept);")
	startLocked := DefinitionBody(t, "TunnelController.cpp", source,
		"proto::TunnelStatus TunnelController::StartLocked(")
	// the provider-only device leaves its role before the opening teardown would
	// retire it
	ProvideRequireOrder(t, "StartLocked", startLocked,
		"HandedOffDevice handedOff = TakeProviderDeviceLocked(config);", "StopLocked(")
	ProvideRequireOrder(t, "StartLocked", startLocked, "StopLocked(", "NewDeviceLocked(")
	ProvideRequire(t, "StartLocked", startLocked,
		"networkSpace_ = ImportNetworkSpaceLocked(config.network_space_json);",
		"device_ = std::move(handedOff.device);",
		"networkSpace_ = std::move(handedOff.space);")
	if strings.Contains(startLocked, "newDeviceLocalWithMemoryTarget(") {
		t.Error("StartLocked builds its DeviceLocal directly instead of through NewDeviceLocked: " +
			"the tunnel and the provider-only device must share one copy of the identity rules")
	}
	retire := DefinitionBody(t, "TunnelController.cpp", source,
		"void TunnelController::RetireProviderDeviceLocked()")
	ProvideRequire(t, "RetireProviderDeviceLocked", retire,
		"providerDevice_.reset();", "device->close();", "AbandonHazard::HoldsSessionDevice")
	ProvideRequireOrder(t, "RetireProviderDeviceLocked", retire, "PublishStatusLocked();", "RunBounded(")
	logout := DefinitionBody(t, "TunnelController.cpp", source,
		"bool TunnelController::Logout(const std::string& networkSpaceJson)")
	ProvideRequire(t, "Logout", logout, "StopLocked(")
	stopProvider := DefinitionBody(t, "TunnelController.cpp", source,
		"bool TunnelController::StopProvider()")
	ProvideRequire(t, "StopProvider", stopProvider, "RetireProviderDeviceLocked();")
	for _, forbidden := range []string{"StopLocked(", "ApplyWfpLocked(", "wfp_."} {
		if strings.Contains(stopProvider, forbidden) {
			t.Errorf("StopProvider must retire the provider-only device and touch nothing "+
				"else, but calls %q", forbidden)
		}
	}
}

// The status reports the provider from the members that own it, never from an
// SDK call on the publish path; the facts are read only after a build or a
// mode change.
func TestProvideWiringStatusReportsTheProvider(t *testing.T) {
	source := tunnelControllerSource(t)
	compose := DefinitionBody(t, "TunnelController.cpp", source,
		"proto::TunnelStatus TunnelController::ComposeStatusLocked()")
	ProvideRequire(t, "ComposeStatusLocked", compose,
		"s.provider_running = providerDevice_ != nullptr;",
		"s.provider_control_mode = providerRequest_.provide_mode;",
		"s.provider_mode = providerTier_;",
		"s.provider_network_key = providerNetworkKey_;")
	if strings.Contains(compose, "providerDevice_->") {
		t.Error("ComposeStatusLocked calls into the provider device: it runs on the teardown " +
			"path and may not re-enter the SDK")
	}
	facts := DefinitionBody(t, "TunnelController.cpp", source,
		"void TunnelController::ReadProviderFactsLocked()")
	ProvideRequire(t, "ReadProviderFactsLocked", facts,
		"providerDevice_->getProvideMode()", "providerDevice_->getProvideSecretKeys()",
		"urnet::ProvideModeNetwork")
}

// start_provider and stop_provider reach the controller, the request names the
// device exactly before anything happens, and the new state is pushed.
func TestProvideWiringControlServerVerbs(t *testing.T) {
	server := StripComments(ReadServiceSource(t, "ControlServer.cpp"))
	handle := DefinitionBody(t, "ControlServer.cpp", server,
		"nlohmann::json ControlServer::Handle(")
	ProvideRequireOrder(t, "Handle", handle, "proto::msg::kStartProvider", "tunnel_.StartProvider(req, error)")
	ProvideRequireOrder(t, "Handle", handle,
		"rpcsession::IsPairableInstanceId(req.instance_id)", "tunnel_.StartProvider(req, error)")
	ProvideRequireOrder(t, "Handle", handle, "proto::msg::kStopProvider", "tunnel_.StopProvider()")
	at := strings.Index(handle, "proto::msg::kStartProvider")
	if at >= 0 {
		branch := handle[at:]
		if end := strings.Index(branch, "proto::msg::kStopProvider"); end >= 0 {
			branch = branch[:end]
		}
		ProvideRequire(t, "the start_provider branch", branch,
			"reply.ok = tunnel_.StartProvider(req, error);", "reply.status = tunnel_.Status();",
			"PushState();")
	}
}

// Disconnect keeps providing: every pass of the session worker that leaves no
// session ends with the reconcile — after the Disconnect's stop_tunnel, and
// after a launch, service recovery or network-server change that found nothing
// to reattach to — and a provider request runs it without a gesture.
func TestProvideWiringAppReconcilesAfterDisconnectAndLaunch(t *testing.T) {
	source := SdkHostSource(t)
	worker := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::SessionWorkerLoop()")
	reconcile := "if (!device_) ReconcileProviderLocked(req.reason);"
	ProvideRequireOrder(t, "SessionWorkerLoop", worker, "service_.StopTunnel();", reconcile)
	ProvideRequireOrder(t, "SessionWorkerLoop", worker,
		"ok = BootstrapSession(req.reason, attachOnly);", reconcile)
	ProvideRequireOrder(t, "SessionWorkerLoop", worker, "if (req.kind == ConnectKind::Provider)",
		"const gesture::Plan plan = gesture::Decide(g, facts, app);")
	provider := worker[strings.Index(worker, "if (req.kind == ConnectKind::Provider)")+1:]
	if end := strings.Index(provider, "continue;"); end >= 0 {
		provider = provider[:end]
		ProvideRequire(t, "the provider pass", provider, "ReconcileProviderLocked(req.reason);")
	} else {
		t.Error("the provider pass must end the iteration (continue) before the gesture table")
	}
	initialize := DefinitionBody(t, "SdkHost.cpp", source, "bool SdkHost::Initialize()")
	ProvideRequire(t, "Initialize", initialize, `EnsureSession("resume");`,
		`RequestProviderReconcile("launch, signed out");`)
	request := DefinitionBody(t, "SdkHost.cpp", source,
		"void SdkHost::RequestProviderReconcile(const char* reason)")
	ProvideRequire(t, "RequestProviderReconcile", request, "r.kind = ConnectKind::Provider;",
		"RequestSession(std::move(r));")
	session := DefinitionBody(t, "SdkHost.cpp", source,
		"void SdkHost::RequestSession(SessionRequest request)")
	ProvideRequire(t, "RequestSession", session,
		"request.kind == ConnectKind::Provider && pending_.kind != ConnectKind::Provider",
		"pending_.kind != ConnectKind::Provider")
}

// A provide mode or provider policy change, a kill switch lift, a sign-in, a
// space change and an unexpected drop each keep the service in step — queued
// on the worker, never on the calling (UI) thread.
func TestProvideWiringAppReconcilesOnModePolicyAndKillSwitch(t *testing.T) {
	source := SdkHostSource(t)
	mode := DefinitionBody(t, "SdkHost.cpp", source,
		"void SdkHost::SetProvideControlMode(const std::string& mode)")
	ProvideRequireOrder(t, "SetProvideControlMode", mode,
		"localState_->setProvideControlMode(mode);", `if (!device_) RequestProviderReconcile("provide mode changed");`)
	transport := DefinitionBody(t, "SdkHost.cpp", source,
		"void SdkHost::ApplyTransportSettings(")
	ProvideRequireOrder(t, "ApplyTransportSettings", transport,
		"localState_->setProviderTransportSettings(settings);",
		"if (provider && !device_) RequestProviderReconcile(")
	killSwitch := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::SetKillSwitch(bool on,")
	ProvideRequireOrder(t, "SetKillSwitch", killSwitch, "service_.SetKillSwitch(on)",
		"if (!on && !device_) RequestProviderReconcile(")
	register := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::RegisterNetworkClient(")
	ProvideRequireOrder(t, "RegisterNetworkClient", register,
		"SetRegistrationAuthState(signOutEpoch,", "} else if (r.ok) {")
	ProvideRequireOrder(t, "RegisterNetworkClient", register,
		"} else if (r.ok) {", `RequestProviderReconcile("signed in");`)
	ProvideRequireOrder(t, "RegisterNetworkClient", register,
		"localState_->setByClientJwt(*result->by_client_jwt);", "if (!persistenceError.empty())")
	ProvideRequireOrder(t, "RegisterNetworkClient", register,
		`complete(AuthResult{false, false, persistenceError});`, "LogInfo(\"sdkhost: signed in;")
	server := DefinitionBody(t, "SdkHost.cpp", source, "bool SdkHost::ApplyNetworkServer(")
	ProvideRequire(t, "ApplyNetworkServer", server, `EnsureSession("network server change");`,
		`RequestProviderReconcile("network server change, signed out");`)
	initialize := DefinitionBody(t, "SdkHost.cpp", source, "bool SdkHost::Initialize()")
	handler := handlerSource(t, "SdkHost.cpp", initialize, "service_.SetStateHandler(")
	ProvideRequireOrder(t, "the service state handler", handler,
		"proto::IsFailsafeStop(st.stop_reason)", `EnsureSession("unexpected drop"`)
	ProvideRequire(t, "the service state handler", handler, "proto::IsSessionLive(before)")
}

// The reconcile decides with the shared step from one get_state, sends the
// stored identity, space, mode and provider policy, and leaves a session alone.
func TestProvideWiringReconcileUsesTheSharedStep(t *testing.T) {
	source := SdkHostSource(t)
	reconcile := DefinitionBody(t, "SdkHost.cpp", source,
		"void SdkHost::ReconcileProviderLocked(const char* reason)")
	ProvideRequireOrder(t, "ReconcileProviderLocked", reconcile, "if (device_ || !localState_) return;",
		"CurrentServiceStatusLocked(answered)")
	ProvideRequireOrder(t, "ReconcileProviderLocked", reconcile, "CurrentServiceStatusLocked(answered)",
		"provide::DisconnectedProviderStep(mode, proto::ProviderFactsFrom(st, answered))")
	ProvideRequire(t, "ReconcileProviderLocked", reconcile,
		`std::string mode = "never";`,
		"mode = localState_->getProvideControlMode();",
		"request.by_jwt = clientJwt;",
		"request.instance_id = instanceId;",
		"request.provide_mode = mode;",
		"request.network_space_json = networkSpace_->toJson();",
		"localState_->getProviderTransportSettings()",
		"service_.StartProvider(request, &after, &error)",
		"service_.StopProvider(&after, &error)",
		"AdoptServiceFacts(*after);")
	client := StripComments(ReadAppSource(t, "ServiceClient.cpp"))
	ProvideRequire(t, "ServiceClient.cpp", client, "proto::msg::kStartProvider",
		"proto::msg::kStopProvider")
	call := DefinitionBody(t, "ServiceClient.cpp", client, "bool ServiceClient::CallProvider(")
	if strings.Contains(call, "TunnelState::Error") {
		t.Error("CallProvider folds a refusal into the status state: a refused provider says " +
			"nothing about the tunnel")
	}
}

// With no DeviceRemote the provide dot, its ring and the discoverable line read
// the service's provider-only device, not a hard "not providing"; the client
// count is its get_provider_stats answer, and one it does not know is not shown
// as zero.
func TestProvideWiringIndicatorShowsTheProvider(t *testing.T) {
	source := SdkHostSource(t)
	stats := DefinitionBody(t, "SdkHost.cpp", source, "LiveStats SdkHost::ReadStats()")
	ProvideRequireOrder(t, "ReadStats", stats, "} else if (!device_) {", "FillProviderOnlyStats(s);")
	fill := DefinitionBody(t, "SdkHost.cpp", source,
		"void SdkHost::FillProviderOnlyStats(LiveStats& stats) const")
	ProvideRequire(t, "FillProviderOnlyStats", fill,
		"if (!serviceProviderRunning_.load()) return;",
		"stats.provideMode = serviceProviderMode_.load();",
		"stats.provideEnabled = stats.provideMode != 0;",
		"stats.provideHasNetworkKey = serviceProviderNetworkKey_.load();",
		"const int64_t clients = serviceProviderClients_.load();",
		"stats.provideClients = clients < 0 ? 0 : clients;",
		"stats.provideClientsUnknown = stats.provideEnabled && clients < 0;")
	adopt := DefinitionBody(t, "SdkHost.cpp", source,
		"void SdkHost::AdoptServiceFacts(const proto::TunnelStatus& st)")
	ProvideRequire(t, "AdoptServiceFacts", adopt,
		"serviceProviderRunning_.exchange(st.provider_running);",
		"serviceProviderKnown_.store(true);")
	for _, name := range []string{"void SdkHost::OnServiceDisconnected()", "void SdkHost::SignOutTailLocked()"} {
		body := DefinitionBody(t, "SdkHost.cpp", source, name)
		ProvideRequire(t, name, body, "serviceProviderRunning_.store(false);")
	}
	initialize := DefinitionBody(t, "SdkHost.cpp", source, "bool SdkHost::Initialize()")
	handler := handlerSource(t, "SdkHost.cpp", initialize, "service_.SetStateHandler(")
	ProvideRequireOrder(t, "the service state handler", handler,
		"if (!HasSession()) FillProviderOnlyStats(stats);", "onStats_(stats);")
	page := StripComments(ReadAppSource(t, "ConnectPage.cpp"))
	ProvideRequire(t, "ConnectPage.cpp", page,
		"if (stats.provideEnabled && !stats.provideClientsUnknown) {",
		"urnw::ProvideModeVisualFor(stats.provideMode, stats.providePaused)",
		"stats.provideEnabled && stats.provideHasNetworkKey")
	project := readCommonSource(t, "Common.vcxproj")
	ProvideRequire(t, "Common.vcxproj", project, `<ClInclude Include="ProvideLifecycle.h" />`)
}

// A start_provider that replaces the running provider-only device says which
// identity fields made it another device, by name: the replacement closes every
// transport, peer and contract the running one holds. (The connect's token
// refresh was found by hand; the identity now counts the client a token names,
// proto::JwtSubject, and the protocol spec holds it to that.)
func TestProvideWiringReplacingTheDeviceNamesTheDifference(t *testing.T) {
	source := tunnelControllerSource(t)
	start := DefinitionBody(t, "TunnelController.cpp", source,
		"bool TunnelController::StartProvider(")
	ProvideRequireOrder(t, "StartProvider", start,
		"proto::SameProviderDevice(providerRequest_, request)", "provide::DifferingIdentityFields(")
	ProvideRequireOrder(t, "StartProvider", start,
		"provide::DifferingIdentityFields(", "RetireProviderDeviceLocked();")
	resume := DefinitionBody(t, "TunnelController.cpp", source,
		"void TunnelController::ResumeProvidingLocked(KeptSessionDevice kept)")
	ProvideRequireOrder(t, "ResumeProvidingLocked", resume,
		"providerRequest_ = sessionIdentity_;", "PublishStatusLocked();")
}
