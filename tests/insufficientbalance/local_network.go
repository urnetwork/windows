// SPDX-License-Identifier: MPL-2.0

package main

// The Windows local network checks (owner, 2026-12-05: the Monday checks as
// acceptance tests). `local-network <credentials-file> [repetitions]` signs
// in through the GUI exactly as setup does, then probes from the guest
// (guest.ps1 local-network, a process the app's routes and firewall govern
// like any other) in four states: no app firewall (disconnected, kill switch
// off), armed (disconnected, kill switch on), connected with the kill switch
// on, and connected with it off. It prints one JSON object with a verdict per
// check:
//   - lan-reachable: the lan and local (link-local) IPv6 answer with the kill
//     switch on and off;
//   - lan-discovery: mDNS and LLMNR discovery works;
//   - lan-blocked: the router's DNS on :53 and NetBIOS stay blocked.
//
// The lan peer is the driver's own listener on the host's loopback: QEMU user
// networking forwards the guest's connections to its router (10.0.2.2) and to
// the router's link-local IPv6 twin to the host's loopback, so a connection
// that returns this run's nonce reached the lan, outside the tunnel. The
// router's DNS is the network's own resolver (10.0.2.3), and NetBIOS is asked
// of the router: with no app firewall a refusal comes back from the host
// side, so the probe can tell "blocked here" from "answered there".
//
// A check the harness cannot exercise is a SKIP with a "capability: " reason.
// User networking carries no multicast and has no second host on the guest's
// segment, so no peer can answer mDNS or LLMNR: what the harness still proves
// is that the firewall never refuses their sends (a refused send fails); a
// send dropped in silence looks the same as one nobody answered.

import (
	"context"
	"crypto/rand"
	"encoding/hex"
	"errors"
	"fmt"
	"net"
	"strconv"
	"strings"
	"sync"
	"time"
)

// The lan peer's banner prefix; a protocol value shared with the Android
// device checks (android/test-main-lan-peer.mjs, DeviceChecks.kt).
const lanPeerBannerPrefix = "URNETWORK-LAN-PEER "

// The capability prefix of every skip reason, as the root runner reads it.
const capabilityPrefix = "capability: "

// The verdicts' case names in the root matrix.
const (
	caseLanReachable = "lan-reachable"
	caseLanDiscovery = "lan-discovery"
	caseLanBlocked   = "lan-blocked"
)

// The timing of the local network checks.
type localNetworkSettings struct {
	// connected, or disconnected, after a press of the connect button
	connectTimeout time.Duration
	// after a kill switch change, before the armed state is probed: the
	// service applies its firewall on the change
	firewallSettle time.Duration
	// the lan peer's write of its banner to one connection
	bannerWriteTimeout time.Duration
}

// A new instance on every call.
func defaultLocalNetworkSettings() *localNetworkSettings {
	return &localNetworkSettings{
		connectTimeout:     3 * time.Minute,
		firewallSettle:     10 * time.Second,
		bannerWriteTimeout: 5 * time.Second,
	}
}

// One probe's answer (guest.ps1 Test-TcpPeer, Test-UdpQuery).
type probeAnswer struct {
	State  string `json:"state"`
	Detail string `json:"detail"`
	Banner string `json:"banner"`
}

func (self probeAnswer) String() string {
	text := self.State
	if self.Detail != "" {
		text += " (" + self.Detail + ")"
	}
	return text
}

// One guest local-network result.
type localNetworkProbe struct {
	RouterV4  string      `json:"router_v4"`
	RouterV6  string      `json:"router_v6"`
	LanV4     probeAnswer `json:"lan_v4"`
	LanV6     probeAnswer `json:"lan_v6"`
	RouterDns probeAnswer `json:"router_dns"`
	Netbios   probeAnswer `json:"netbios"`
	Mdns      probeAnswer `json:"mdns"`
	Llmnr     probeAnswer `json:"llmnr"`
}

// The four states of one repetition.
type localNetworkStates struct {
	baseline               localNetworkProbe
	armed                  localNetworkProbe
	connectedKillSwitchOn  localNetworkProbe
	connectedKillSwitchOff localNetworkProbe
}

type localNetworkRow struct {
	Case   string `json:"case"`
	Status string `json:"status"`
	Detail string `json:"detail"`
}

type localNetworkResult struct {
	Rows []localNetworkRow `json:"rows"`
}

// What one check found, as DeviceCheckFindings on Android: failures decide
// over skips and skips over passes.
type localNetworkFindings struct {
	passes   []string
	skips    []string
	failures []string
}

func (self *localNetworkFindings) row(name string) localNetworkRow {
	parts := []string{}
	if 0 < len(self.failures) {
		parts = append(parts, "failed: "+strings.Join(self.failures, "; "))
	}
	if 0 < len(self.skips) {
		parts = append(parts, "skipped: "+strings.Join(self.skips, "; "))
	}
	if 0 < len(self.passes) {
		parts = append(parts, "passed: "+strings.Join(self.passes, "; "))
	}
	status := "PASS"
	switch {
	case 0 < len(self.failures):
		status = "FAIL"
	case 0 < len(self.skips):
		status = "SKIP"
	case len(self.passes) == 0:
		status = "FAIL"
		parts = []string{"failed: the check found nothing"}
	}
	return localNetworkRow{Case: name, Status: status, Detail: bounded(strings.Join(parts, " | "), 600)}
}

type namedProbe struct {
	name  string
	probe localNetworkProbe
}

// The three states the app's firewall governs.
func (self localNetworkStates) firewallStates() []namedProbe {
	return []namedProbe{
		{name: "armed (disconnected, kill switch on)", probe: self.armed},
		{name: "connected, kill switch on", probe: self.connectedKillSwitchOn},
		{name: "connected, kill switch off", probe: self.connectedKillSwitchOff},
	}
}

func peerAnswered(answer probeAnswer, nonce string) bool {
	return answer.State == "answered" && nonce != "" && strings.TrimSpace(answer.Banner) == lanPeerBannerPrefix+nonce
}

// The destination answered, with a connection or a reset: nothing here blocked it.
func reached(answer probeAnswer) bool {
	return answer.State == "answered" || answer.State == "refused"
}

// The verdicts of one repetition.
func localNetworkVerdicts(states localNetworkStates, nonce string) []localNetworkRow {
	return []localNetworkRow{
		lanReachableVerdict(states, nonce),
		lanDiscoveryVerdict(states),
		lanBlockedVerdict(states),
	}
}

func lanReachableVerdict(states localNetworkStates, nonce string) localNetworkRow {
	findings := &localNetworkFindings{}
	if !peerAnswered(states.baseline.LanV4, nonce) {
		findings.skips = append(findings.skips, capabilityPrefix+
			"the guest does not reach the driver's lan peer through the VM's router even with no app firewall: "+
			states.baseline.LanV4.String())
		return findings.row(caseLanReachable)
	}
	v6 := peerAnswered(states.baseline.LanV6, nonce)
	for _, state := range states.firewallStates() {
		if !peerAnswered(state.probe.LanV4, nonce) {
			findings.failures = append(findings.failures, "the IPv4 lan peer did not answer "+state.name+": "+state.probe.LanV4.String())
		}
		if v6 && !peerAnswered(state.probe.LanV6, nonce) {
			findings.failures = append(findings.failures, "the link-local IPv6 lan peer did not answer "+state.name+": "+state.probe.LanV6.String())
		}
	}
	if len(findings.failures) == 0 {
		findings.passes = append(findings.passes, "the IPv4 lan peer answers armed and connected, with the kill switch on and off")
		if v6 {
			findings.passes = append(findings.passes, "the link-local IPv6 lan peer answers in the same states")
		}
	}
	if !v6 {
		findings.skips = append(findings.skips, capabilityPrefix+
			"no link-local IPv6 lan peer answers the guest even with no app firewall ("+states.baseline.LanV6.String()+
			"); the VM's user networking must offer its router's link-local address")
	}
	return findings.row(caseLanReachable)
}

func lanDiscoveryVerdict(states localNetworkStates) localNetworkRow {
	findings := &localNetworkFindings{}
	answered := true
	for _, state := range states.firewallStates() {
		for _, group := range []struct {
			name   string
			answer probeAnswer
		}{{"mDNS", state.probe.Mdns}, {"LLMNR", state.probe.Llmnr}} {
			switch group.answer.State {
			case "blocked":
				findings.failures = append(findings.failures, group.name+" queries are refused "+state.name+": "+group.answer.String())
				answered = false
			case "answered":
			default:
				answered = false
			}
		}
	}
	for _, group := range []struct {
		name   string
		answer probeAnswer
	}{{"mDNS", states.baseline.Mdns}, {"LLMNR", states.baseline.Llmnr}} {
		if group.answer.State == "blocked" {
			findings.skips = append(findings.skips, capabilityPrefix+"the guest refuses "+group.name+
				" even with no app firewall: "+group.answer.String())
		}
	}
	if len(findings.failures) == 0 {
		if answered {
			findings.passes = append(findings.passes, "mDNS and LLMNR are answered in every firewall state")
		} else {
			// a send the firewall drops in silence looks the same: only a peer's answer proves more
			findings.passes = append(findings.passes, "mDNS and LLMNR sends are not refused in any firewall state")
			findings.skips = append(findings.skips, capabilityPrefix+
				"the VM's QEMU user networking carries no multicast and the harness has no lan peer that answers "+
				"mDNS (224.0.0.251:5353) or LLMNR (224.0.0.252:5355); discovery needs a second host on a layer-2 "+
				"segment shared with the guest that answers both")
		}
	}
	return findings.row(caseLanDiscovery)
}

func lanBlockedVerdict(states localNetworkStates) localNetworkRow {
	findings := &localNetworkFindings{}
	dnsBaseline := states.baseline.RouterDns.State == "answered"
	netbiosBaseline := reached(states.baseline.Netbios)
	for _, state := range states.firewallStates() {
		if state.probe.RouterDns.State == "answered" {
			findings.failures = append(findings.failures, "the router's DNS answered "+state.name+": "+state.probe.RouterDns.String())
		}
		if reached(state.probe.Netbios) {
			findings.failures = append(findings.failures, "NetBIOS on the router answered "+state.name+": "+state.probe.Netbios.String())
		}
	}
	if len(findings.failures) == 0 {
		if dnsBaseline {
			findings.passes = append(findings.passes, "the router's DNS on :53 answers with no app firewall and is blocked in every firewall state")
		}
		if netbiosBaseline {
			findings.passes = append(findings.passes, "NetBIOS on the router answers with no app firewall and is blocked in every firewall state")
		}
	}
	if !dnsBaseline {
		findings.skips = append(findings.skips, capabilityPrefix+
			"the VM's router does not answer DNS even with no app firewall ("+states.baseline.RouterDns.String()+
			"), so its block cannot be told apart")
	}
	if !netbiosBaseline {
		findings.skips = append(findings.skips, capabilityPrefix+
			"NetBIOS on the VM's router gives no answer even with no app firewall ("+states.baseline.Netbios.String()+
			"), so its block cannot be told apart")
	}
	return findings.row(caseLanBlocked)
}

// The verdict per check over the repetitions: the first non-pass decides, as
// on Android (combineDeviceCheckRepetitions).
func combineLocalNetworkRepetitions(repetitions [][]localNetworkRow, requested int) []localNetworkRow {
	combined := []localNetworkRow{}
	for _, name := range []string{caseLanReachable, caseLanDiscovery, caseLanBlocked} {
		var decided *localNetworkRow
		var last localNetworkRow
		count := 0
		for index, rows := range repetitions {
			for _, row := range rows {
				if row.Case != name {
					continue
				}
				count++
				last = row
				if row.Status != "PASS" && decided == nil {
					row.Detail = bounded(fmt.Sprintf("repetition %d/%d: %s", index+1, requested, row.Detail), 600)
					decided = &row
				}
			}
		}
		switch {
		case decided != nil:
			combined = append(combined, *decided)
		case count != requested || requested == 0:
			combined = append(combined, localNetworkRow{Case: name, Status: "FAIL",
				Detail: fmt.Sprintf("failed: %d of %d repetitions reported", count, requested)})
		default:
			last.Detail = bounded(fmt.Sprintf("%d/%d repetitions: %s", requested, requested, last.Detail), 600)
			combined = append(combined, last)
		}
	}
	return combined
}

// The driver's lan peer on the host's loopback, where QEMU user networking
// delivers the guest's connections to its router: IPv4 and IPv6 on one port.
type lanPeer struct {
	listeners []net.Listener
	port      int
	nonce     string
	waitGroup sync.WaitGroup
}

func startLanPeer(settings *localNetworkSettings) (*lanPeer, error) {
	nonceBytes := make([]byte, 16)
	if _, err := rand.Read(nonceBytes); err != nil {
		return nil, err
	}
	peer := &lanPeer{nonce: hex.EncodeToString(nonceBytes)}
	ipv4, err := net.Listen("tcp4", "127.0.0.1:0")
	if err != nil {
		return nil, fmt.Errorf("lan peer: %w", err)
	}
	peer.listeners = append(peer.listeners, ipv4)
	peer.port = ipv4.Addr().(*net.TCPAddr).Port
	// the same port on the IPv6 loopback; a host without one serves IPv4 only
	if ipv6, err := net.Listen("tcp6", "[::1]:"+strconv.Itoa(peer.port)); err == nil {
		peer.listeners = append(peer.listeners, ipv6)
	}
	banner := []byte(lanPeerBannerPrefix + peer.nonce + "\n")
	for _, listener := range peer.listeners {
		peer.waitGroup.Add(1)
		go func(listener net.Listener) {
			defer peer.waitGroup.Done()
			for {
				conn, err := listener.Accept()
				if err != nil {
					return
				}
				_ = conn.SetWriteDeadline(time.Now().Add(settings.bannerWriteTimeout))
				_, _ = conn.Write(banner)
				_ = conn.Close()
			}
		}(listener)
	}
	return peer, nil
}

func (self *lanPeer) Close() {
	for _, listener := range self.listeners {
		_ = listener.Close()
	}
	self.waitGroup.Wait()
}

// The whole check: setup, the four states per repetition, teardown.
func (self *driver) localNetwork(ctx context.Context, credentialsPath string, repetitions int) (result any, returnErr error) {
	settings := defaultLocalNetworkSettings()
	peer, err := startLanPeer(settings)
	if err != nil {
		return nil, err
	}
	defer peer.Close()
	if _, err := self.setup(ctx, credentialsPath); err != nil {
		returnErr = errors.Join(err, self.teardown(context.WithoutCancel(ctx)))
		return nil, returnErr
	}
	defer func() {
		if err := self.teardown(context.WithoutCancel(ctx)); err != nil {
			returnErr = errors.Join(returnErr, err)
		}
	}()
	st, err := self.liveState()
	if err != nil {
		return nil, err
	}
	all := [][]localNetworkRow{}
	for repetition := 1; repetition <= repetitions; repetition++ {
		states, err := self.localNetworkStates(ctx, st, peer, settings)
		if err != nil {
			return nil, fmt.Errorf("repetition %d/%d: %w", repetition, repetitions, err)
		}
		rows := localNetworkVerdicts(states, peer.nonce)
		all = append(all, rows)
		stop := false
		for _, row := range rows {
			stop = stop || row.Status != "PASS"
		}
		if stop {
			break
		}
	}
	return localNetworkResult{Rows: combineLocalNetworkRepetitions(all, repetitions)}, nil
}

// One repetition: baseline, armed, connected with the kill switch on, then
// with it off. It starts and ends disconnected with the kill switch off.
func (self *driver) localNetworkStates(ctx context.Context, st *vmState, peer *lanPeer, settings *localNetworkSettings) (localNetworkStates, error) {
	states := localNetworkStates{}
	var err error
	if states.baseline, err = self.localNetworkProbe(ctx, st, peer); err != nil {
		return states, fmt.Errorf("no app firewall: %w", err)
	}
	if _, err := self.killSwitch(ctx, true); err != nil {
		return states, err
	}
	if err := self.sleep(ctx, settings.firewallSettle); err != nil {
		return states, err
	}
	if states.armed, err = self.localNetworkProbe(ctx, st, peer); err != nil {
		return states, fmt.Errorf("armed: %w", err)
	}
	if err := self.connectAndWait(ctx, st, settings); err != nil {
		return states, fmt.Errorf("kill switch on: %w", err)
	}
	if states.connectedKillSwitchOn, err = self.localNetworkProbe(ctx, st, peer); err != nil {
		return states, fmt.Errorf("connected, kill switch on: %w", err)
	}
	if err := self.disconnectAndWait(ctx, st, settings); err != nil {
		return states, fmt.Errorf("kill switch on: %w", err)
	}
	if _, err := self.killSwitch(ctx, false); err != nil {
		return states, err
	}
	if err := self.connectAndWait(ctx, st, settings); err != nil {
		return states, fmt.Errorf("kill switch off: %w", err)
	}
	if states.connectedKillSwitchOff, err = self.localNetworkProbe(ctx, st, peer); err != nil {
		return states, fmt.Errorf("connected, kill switch off: %w", err)
	}
	if err := self.disconnectAndWait(ctx, st, settings); err != nil {
		return states, fmt.Errorf("kill switch off: %w", err)
	}
	return states, nil
}

func (self *driver) localNetworkProbe(ctx context.Context, st *vmState, peer *lanPeer) (localNetworkProbe, error) {
	var probe localNetworkProbe
	err := self.guestInto(ctx, st, quickDeadline, &probe, "local-network", "Arg", fmt.Sprintf("%d|%s", peer.port, peer.nonce))
	return probe, err
}

func (self *driver) connectAndWait(ctx context.Context, st *vmState, settings *localNetworkSettings) error {
	if err := self.invoke(ctx, st, idConnect, labelConnect); err != nil {
		return err
	}
	return self.poll(ctx, settings.connectTimeout, "connected", func() (bool, error) {
		o, err := self.observe(ctx, st)
		// a transition can hide the window for a moment; the poll owns the deadline
		return err == nil && o.ConnectRequested && o.Connected, nil
	})
}

func (self *driver) disconnectAndWait(ctx context.Context, st *vmState, settings *localNetworkSettings) error {
	if err := self.invoke(ctx, st, idConnect, labelDisconnect); err != nil {
		return err
	}
	return self.poll(ctx, settings.connectTimeout, "disconnected", func() (bool, error) {
		o, err := self.observe(ctx, st)
		return err == nil && !o.ConnectRequested && !o.Connected, nil
	})
}
