// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The network space's ingress dns on Windows -- the connection region and the
// bootstrap DNS-over-HTTPS servers (sdk control_doh.go) -- reaches the
// service's running session, not only the app (support inbox 8051, 1135,
// 7861). The service runs the session's device and the provider-only device in
// a copy of the space imported at start_tunnel and start_provider, and kept the
// values it imported, so a region chosen from the "Can't reach URnetwork"
// prompt over a stalled session never reached that session until the user
// reconnected. Now every save, and every reattach to a running session, hands
// the service the values the app's space holds (set_ingress_dns), and the
// service writes them into its space, where they apply in place, as they do
// for an in-process tunnel. The pure parts run in
// app/tools/ingress-dns-tests.cpp against the production sources; SdkHost,
// ServiceClient and the service need Windows (and the app WinRT), so what they
// must keep doing is read off their sources, with comments stripped so prose
// cannot satisfy a contract.

// The service answers the verb on the one control pipe and writes the values
// through the space's own setters into the space the manager holds for the
// request's key -- the one object the session's device and the provider-only
// device run in -- looking it up under the session lock in budget and writing
// with the lock released.
func TestIngressDnsServiceWiring(t *testing.T) {
	controller := StripComments(ReadServiceSource(t, "TunnelController.h"))
	ProvideRequire(t, "TunnelController.h", controller,
		"IngressDnsResult SetIngressDns(const proto::SetIngressDns& request);")

	server := StripComments(ReadServiceSource(t, "ControlServer.cpp"))
	start := DefinitionBody(t, "ControlServer.cpp", server, "bool ControlServer::Start()")
	ProvideRequire(t, "ControlServer::Start", start, "return Handle(req);")
	handle := DefinitionBody(t, "ControlServer.cpp", server, "nlohmann::json ControlServer::Handle(")
	if !strings.Contains(handle, "type == proto::msg::kSetIngressDns") {
		t.Fatal("ControlServer::Handle does not answer set_ingress_dns: a region saved in the app " +
			"never reaches the space the service's running session resolves through")
	}
	branch := sourceBetween(t, "ControlServer::Handle", handle,
		"type == proto::msg::kSetIngressDns", "} else {")
	ProvideRequireOrder(t, "the set_ingress_dns branch", branch,
		"request.get<proto::SetIngressDns>()",
		"const TunnelController::IngressDnsResult result = tunnel_.SetIngressDns(req);")
	ProvideRequire(t, "the set_ingress_dns branch", branch, "reply.ok = result.ok;",
		"reply.ingress_dns_held = result.held;", "reply.ingress_dns_busy = result.busy;",
		"reply.error = result.error;")
	// the tunnel's status does not move
	requireNone(t, "the set_ingress_dns branch", branch, "PushState()")

	source := tunnelControllerSource(t)
	write := DefinitionBody(t, "TunnelController.cpp", source,
		"TunnelController::IngressDnsResult TunnelController::SetIngressDns(")
	ProvideRequire(t, "TunnelController::SetIngressDns", write,
		"proto::SpaceKeyOf<urnet::NetworkSpaceKey>(request)",
		"request.host_name", "request.env_name")
	locked := lockBlock(t, "TunnelController::SetIngressDns", write,
		"std::unique_lock<std::timed_mutex> lock(mutex_, std::defer_lock);")
	// a wedged bring-up refuses it in budget rather than holding the pipe
	ProvideRequireOrder(t, "the session lock's block", locked,
		"lock.try_lock_for(kStopLockBudget)", "spaceManager_->getNetworkSpace(key)")
	refused := sourceBetween(t, "the session lock's block", locked,
		"lock.try_lock_for(kStopLockBudget)", "LogWarn(")
	ProvideRequire(t, "the refusal", refused, "result.busy = true;",
		"result.error = \"a tunnel operation is in progress\";")
	ProvideRequire(t, "the session lock's block", locked,
		"if (spaceManager_) space = spaceManager_->getNetworkSpace(key);")
	// the setters swap the space's DoH cache, which joins its lookups: never
	// under the lock
	requireNone(t, "the session lock's block", locked, "setIngressCountryCode", "setControlDohUrls")
	ProvideRequireOrder(t, "TunnelController::SetIngressDns", write, locked,
		"space.setIngressCountryCode(request.ingress_country_code)")
	ProvideRequireOrder(t, "TunnelController::SetIngressDns", write, "if (space) {",
		"space.setIngressCountryCode(request.ingress_country_code)")
	ProvideRequireOrder(t, "TunnelController::SetIngressDns", write,
		"space.setIngressCountryCode(request.ingress_country_code)",
		"space.setControlDohUrls(urnet::StringList(request.control_doh_urls))")
	// only a lock that was not free is busy: a failed lookup or write is not
	if count := strings.Count(write, "result.busy = true;"); count != 1 {
		t.Errorf("TunnelController::SetIngressDns sets busy %d times; only the lock's refusal may", count)
	}
	// one write through the manager's space covers both devices; a write to one
	// device's slot would miss the other
	requireNone(t, "TunnelController::SetIngressDns", write, "networkSpace_", "providerSpace_")
	// where a user connects from and which resolvers they reach stay theirs
	for _, line := range logCalls(write) {
		requireNone(t, "a log line of TunnelController::SetIngressDns", line,
			"ingress_country_code", "control_doh_urls")
	}
}

// The app hands the service the values its space holds after every save of
// the region or the servers, whether or not a session runs, and after it
// reattaches to a running session; the send leaves mutex_ for the
// provider-only worker, and a busy refusal is owed until a pushed status ends
// the operation that held the service's lock.
func TestIngressDnsAppWiring(t *testing.T) {
	host := SdkHostSource(t)

	region := DefinitionBody(t, "SdkHost.cpp", host,
		"std::optional<std::string> SdkHost::SetIngressCountryCode(")
	if !strings.Contains(region, "QueueIngressDnsLocked(") {
		t.Fatal("SdkHost::SetIngressCountryCode saves the region in the app's space only: a " +
			"session the service is running (the one the can't-reach prompt is raised over) " +
			"keeps resolving through the region it imported at its start")
	}
	ProvideRequireOrder(t, "SdkHost::SetIngressCountryCode", region,
		"networkSpace_->setIngressCountryCode(code)", "QueueIngressDnsLocked(")
	requireNotGatedOnNoSession(t, "SdkHost::SetIngressCountryCode", region)

	servers := DefinitionBody(t, "SdkHost.cpp", host,
		"std::optional<std::string> SdkHost::SetControlDohUrls(")
	saved := sourceBetween(t, "SdkHost::SetControlDohUrls", servers, "if (errorId.empty()) {", "return errorId;")
	if !strings.Contains(saved, "QueueIngressDnsLocked(") {
		t.Fatal("SdkHost::SetControlDohUrls saves the servers in the app's space only: the " +
			"service's running session keeps the servers it imported at its start")
	}
	requireNotGatedOnNoSession(t, "SdkHost::SetControlDohUrls", saved)

	bootstrap := DefinitionBody(t, "SdkHost.cpp", host,
		"bool SdkHost::BootstrapSession(")
	if !strings.Contains(bootstrap, "if (reattaching) QueueIngressDnsLocked(") {
		t.Fatal("SdkHost::BootstrapSession reattaches to a running session without handing it " +
			"the values the app's space holds: it keeps the region it imported at its start")
	}
	ProvideRequireOrder(t, "SdkHost::BootstrapSession", bootstrap,
		"device_ = urnet::newDeviceRemoteWithDefaults(", "if (reattaching) QueueIngressDnsLocked(")

	queue := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::QueueIngressDnsLocked(")
	ProvideRequire(t, "SdkHost::QueueIngressDnsLocked", queue,
		"proto::SetIngressDnsRequestFor(", "networkSpace_->getKey()",
		"networkSpace_->getIngressCountryCode()", "networkSpace_->getControlDohUrls()")
	queued := lockBlock(t, "SdkHost::QueueIngressDnsLocked", queue,
		"std::scoped_lock lock(providerOnlyMutex_);")
	ProvideRequire(t, "the queue's block", queued, "ingressDnsSend_ = std::move(request);",
		"providerOnlyKick_ = true;")
	// queued under mutex_, sent off it: the pipe call can wait behind a start
	requireNone(t, "SdkHost::QueueIngressDnsLocked", queue, "service_.")

	loop := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::ProviderOnlyStatsLoop(")
	ProvideRequireOrder(t, "SdkHost::ProviderOnlyStatsLoop", loop,
		"ingressDns = std::exchange(ingressDnsSend_, std::nullopt);",
		"if (ingressDns) SendIngressDns(*ingressDns);")

	send := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::SendIngressDns(")
	ProvideRequireOrder(t, "SdkHost::SendIngressDns", send,
		"service_.SetIngressDns(request, &held, &error)", "owedIngressDns_.Answered(request, answer);")
	for _, line := range logCalls(send + queue) {
		requireNone(t, "a log line of the app's ingress dns send", line,
			"ingress_country_code", "control_doh_urls", "getIngressCountryCode", "getControlDohUrls")
	}

	resend := DefinitionBody(t, "SdkHost.cpp", host, "void SdkHost::QueueIngressDnsResend(")
	ProvideRequire(t, "SdkHost::QueueIngressDnsResend", resend,
		"if (!ingressDnsSend_) ingressDnsSend_ = std::move(request);")
	initialize := DefinitionBody(t, "SdkHost.cpp", host, "bool SdkHost::Initialize(")
	handler := handlerSource(t, "SdkHost.cpp", initialize, "service_.SetStateHandler(")
	ProvideRequire(t, "the service's state handler", handler,
		"if (auto due = owedIngressDns_.TakeDue(st.state)) {", "QueueIngressDnsResend(std::move(*due));")

	clientHeader := StripComments(ReadAppSource(t, "ServiceClient.h"))
	ProvideRequire(t, "ServiceClient.h", clientHeader,
		"ingressdns::ServiceAnswer SetIngressDns(const proto::SetIngressDns& request,")
	client := StripComments(ReadAppSource(t, "ServiceClient.cpp"))
	call := DefinitionBody(t, "ServiceClient.cpp", client,
		"ingressdns::ServiceAnswer ServiceClient::SetIngressDns(")
	ProvideRequire(t, "ServiceClient::SetIngressDns", call,
		"nlohmann::json body = request;", "proto::msg::kSetIngressDns",
		"*held = r.ingress_dns_held;", "r.ingress_dns_busy ? ingressdns::ServiceAnswer::Busy")
}

// A send that only goes when no session runs misses the very session the
// can't-reach prompt is raised over.
func requireNotGatedOnNoSession(t *testing.T, where, body string) {
	t.Helper()
	for _, line := range strings.Split(body, "\n") {
		if strings.Contains(line, "QueueIngressDnsLocked(") &&
			(strings.Contains(line, "device_") || strings.Contains(line, "HasSession()")) {
			t.Errorf("%s gates the ingress dns on the session: %s", where, strings.TrimSpace(line))
		}
	}
}

// The Log* calls of source, each from its name through the end of its
// statement.
func logCalls(source string) []string {
	calls := []string{}
	for _, opener := range []string{"LogInfo(", "LogWarn(", "LogError("} {
		rest := source
		for {
			at := strings.Index(rest, opener)
			if at < 0 {
				break
			}
			end := strings.Index(rest[at:], ");")
			if end < 0 {
				calls = append(calls, rest[at:])
				break
			}
			calls = append(calls, rest[at:at+end+2])
			rest = rest[at+end+2:]
		}
	}
	return calls
}
