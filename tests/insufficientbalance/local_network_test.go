// SPDX-License-Identifier: MPL-2.0

//go:build !windows

package main

import (
	"bufio"
	"context"
	"encoding/json"
	"fmt"
	"net"
	"strconv"
	"strings"
	"testing"
	"time"
)

const testNonce = "00112233445566778899aabbccddeeff"

func answered(nonce string) probeAnswer {
	return probeAnswer{State: "answered", Banner: lanPeerBannerPrefix + nonce}
}

// What QEMU user networking and the app's firewall give the guest: with no
// app firewall the router answers everything; armed or connected, the lan
// and local IPv6 still answer, the router's DNS and NetBIOS do not, and the
// multicast queries leave with nobody to answer them.
func openProbe() localNetworkProbe {
	return localNetworkProbe{
		RouterV4:  "10.0.2.2",
		RouterV6:  "fe80::2%5",
		LanV4:     answered(testNonce),
		LanV6:     answered(testNonce),
		RouterDns: probeAnswer{State: "answered", Detail: "45 bytes from 10.0.2.3"},
		Netbios:   probeAnswer{State: "refused", Detail: "socket error 10061"},
		Mdns:      probeAnswer{State: "sent", Detail: "no answer within 2000 ms"},
		Llmnr:     probeAnswer{State: "sent", Detail: "no answer within 2000 ms"},
	}
}

func firewalledProbe() localNetworkProbe {
	probe := openProbe()
	probe.RouterDns = probeAnswer{State: "sent", Detail: "no answer within 4000 ms"}
	probe.Netbios = probeAnswer{State: "blocked", Detail: "socket error 10013"}
	return probe
}

func healthyStates() localNetworkStates {
	return localNetworkStates{
		baseline:               openProbe(),
		armed:                  firewalledProbe(),
		connectedKillSwitchOn:  firewalledProbe(),
		connectedKillSwitchOff: firewalledProbe(),
	}
}

func rowFor(t *testing.T, rows []localNetworkRow, name string) localNetworkRow {
	t.Helper()
	for _, row := range rows {
		if row.Case == name {
			return row
		}
	}
	t.Fatalf("no %s row in %+v", name, rows)
	return localNetworkRow{}
}

func TestLocalNetworkHealthyGuestPassesExceptUnanswerableDiscovery(t *testing.T) {
	rows := localNetworkVerdicts(healthyStates(), testNonce)
	if len(rows) != 3 {
		t.Fatalf("rows %+v", rows)
	}
	if row := rowFor(t, rows, caseLanReachable); row.Status != "PASS" {
		t.Fatalf("lan-reachable %+v", row)
	}
	if row := rowFor(t, rows, caseLanBlocked); row.Status != "PASS" {
		t.Fatalf("lan-blocked %+v", row)
	}
	// user networking has no multicast peer: a skip with its reason, never a pass
	row := rowFor(t, rows, caseLanDiscovery)
	if row.Status != "SKIP" || !strings.Contains(row.Detail, capabilityPrefix) ||
		!strings.Contains(row.Detail, "queries leave the guest in every firewall state") {
		t.Fatalf("lan-discovery %+v", row)
	}
}

func TestLocalNetworkLanBlockedByTheKillSwitchFails(t *testing.T) {
	states := healthyStates()
	states.armed.LanV4 = probeAnswer{State: "blocked", Detail: "socket error 10013"}
	states.connectedKillSwitchOn.LanV6 = probeAnswer{State: "blocked", Detail: "no answer within 4000 ms"}
	row := rowFor(t, localNetworkVerdicts(states, testNonce), caseLanReachable)
	if row.Status != "FAIL" || !strings.Contains(row.Detail, "IPv4 lan peer did not answer armed") ||
		!strings.Contains(row.Detail, "link-local IPv6 lan peer did not answer connected, kill switch on") {
		t.Fatalf("lan-reachable %+v", row)
	}
}

func TestLocalNetworkAnotherHostsBannerIsNotTheLanPeer(t *testing.T) {
	states := healthyStates()
	states.connectedKillSwitchOff.LanV4 = probeAnswer{State: "answered", Banner: lanPeerBannerPrefix + "ffff"}
	if row := rowFor(t, localNetworkVerdicts(states, testNonce), caseLanReachable); row.Status != "FAIL" {
		t.Fatalf("lan-reachable %+v", row)
	}
}

func TestLocalNetworkNoLinkLocalPeerSkipsOnlyTheIpv6Half(t *testing.T) {
	states := healthyStates()
	for _, probe := range []*localNetworkProbe{&states.baseline, &states.armed, &states.connectedKillSwitchOn, &states.connectedKillSwitchOff} {
		probe.LanV6 = probeAnswer{State: "no-route", Detail: "no link-local IPv6 router"}
	}
	row := rowFor(t, localNetworkVerdicts(states, testNonce), caseLanReachable)
	if row.Status != "SKIP" || !strings.Contains(row.Detail, "no link-local IPv6 lan peer") ||
		!strings.Contains(row.Detail, "passed: the IPv4 lan peer answers") {
		t.Fatalf("lan-reachable %+v", row)
	}
}

func TestLocalNetworkUnreachablePeerIsACapabilityNotAPass(t *testing.T) {
	states := healthyStates()
	states.baseline.LanV4 = probeAnswer{State: "blocked", Detail: "no answer within 4000 ms"}
	row := rowFor(t, localNetworkVerdicts(states, testNonce), caseLanReachable)
	if row.Status != "SKIP" || !strings.HasPrefix(row.Detail, "skipped: "+capabilityPrefix) {
		t.Fatalf("lan-reachable %+v", row)
	}
}

func TestLocalNetworkRouterDnsOrNetbiosAnsweringFails(t *testing.T) {
	for name, mutate := range map[string]func(*localNetworkStates){
		"dns connected kill switch off": func(s *localNetworkStates) {
			s.connectedKillSwitchOff.RouterDns = probeAnswer{State: "answered", Detail: "45 bytes from 10.0.2.3"}
		},
		"netbios armed": func(s *localNetworkStates) {
			s.armed.Netbios = probeAnswer{State: "refused", Detail: "socket error 10061"}
		},
		"netbios connected": func(s *localNetworkStates) {
			s.connectedKillSwitchOn.Netbios = probeAnswer{State: "answered"}
		},
	} {
		states := healthyStates()
		mutate(&states)
		if row := rowFor(t, localNetworkVerdicts(states, testNonce), caseLanBlocked); row.Status != "FAIL" {
			t.Errorf("%s: lan-blocked %+v", name, row)
		}
	}
}

func TestLocalNetworkSilentRouterMakesTheBlockACapability(t *testing.T) {
	states := healthyStates()
	states.baseline.RouterDns = probeAnswer{State: "sent", Detail: "no answer within 4000 ms"}
	row := rowFor(t, localNetworkVerdicts(states, testNonce), caseLanBlocked)
	if row.Status != "SKIP" || !strings.Contains(row.Detail, "does not answer DNS") ||
		!strings.Contains(row.Detail, "passed: NetBIOS on the router answers with no app firewall") {
		t.Fatalf("lan-blocked %+v", row)
	}
}

func TestLocalNetworkRefusedMulticastFails(t *testing.T) {
	states := healthyStates()
	states.connectedKillSwitchOn.Llmnr = probeAnswer{State: "blocked", Detail: "the send was refused here: socket error 10013"}
	row := rowFor(t, localNetworkVerdicts(states, testNonce), caseLanDiscovery)
	if row.Status != "FAIL" || !strings.Contains(row.Detail, "LLMNR queries are refused connected, kill switch on") {
		t.Fatalf("lan-discovery %+v", row)
	}
	answeredStates := healthyStates()
	for _, probe := range []*localNetworkProbe{&answeredStates.armed, &answeredStates.connectedKillSwitchOn, &answeredStates.connectedKillSwitchOff} {
		probe.Mdns = probeAnswer{State: "answered"}
		probe.Llmnr = probeAnswer{State: "answered"}
	}
	if row := rowFor(t, localNetworkVerdicts(answeredStates, testNonce), caseLanDiscovery); row.Status != "PASS" {
		t.Fatalf("answered discovery %+v", row)
	}
}

func TestLocalNetworkRepetitionsStopAtTheFirstNonPass(t *testing.T) {
	pass := localNetworkVerdicts(healthyStates(), testNonce)
	failing := healthyStates()
	failing.armed.Netbios = probeAnswer{State: "refused"}
	failed := localNetworkVerdicts(failing, testNonce)
	rows := combineLocalNetworkRepetitions([][]localNetworkRow{pass, failed}, 3)
	if row := rowFor(t, rows, caseLanBlocked); row.Status != "FAIL" || !strings.HasPrefix(row.Detail, "repetition 2/3: ") {
		t.Fatalf("lan-blocked %+v", row)
	}
	if row := rowFor(t, rows, caseLanReachable); row.Status != "FAIL" || !strings.Contains(row.Detail, "2 of 3 repetitions") {
		t.Fatalf("a short run passed: %+v", row)
	}
	all := combineLocalNetworkRepetitions([][]localNetworkRow{pass, pass}, 2)
	if row := rowFor(t, all, caseLanReachable); row.Status != "PASS" || !strings.HasPrefix(row.Detail, "2/2 repetitions: ") {
		t.Fatalf("lan-reachable %+v", row)
	}
}

func TestLanPeerServesTheNonceOnTheLoopback(t *testing.T) {
	peer, err := startLanPeer(defaultLocalNetworkSettings())
	if err != nil {
		t.Fatal(err)
	}
	defer peer.Close()
	if len(peer.nonce) != 32 || peer.port <= 0 {
		t.Fatalf("peer %+v", peer)
	}
	conn, err := net.DialTimeout("tcp4", "127.0.0.1:"+strconv.Itoa(peer.port), 5*time.Second)
	if err != nil {
		t.Fatal(err)
	}
	defer conn.Close()
	_ = conn.SetReadDeadline(time.Now().Add(5 * time.Second))
	line, err := bufio.NewReader(conn).ReadString('\n')
	if err != nil || line != lanPeerBannerPrefix+peer.nonce+"\n" {
		t.Fatalf("banner %q, %v", line, err)
	}
}

// A guest whose kill switch and connection follow the driver's presses, and
// whose local-network probes answer as the app's firewall would.
func localNetworkReply(t *testing.T, peerArgs *[]string, connectedOff bool) func(verb, op, arg string) (string, error) {
	setup := setupReply(false)
	killSwitchOn := false
	connected := false
	return func(verb, op, arg string) (string, error) {
		switch {
		case verb == "interactive" && op == "kill-switch":
			killSwitchOn = arg == "on"
			return fmt.Sprintf(`{"found":true,"on":%v}`, killSwitchOn), nil
		case verb == "interactive" && op == "invoke":
			want := "acceptance.connect|" + labelConnect
			if connected {
				want = "acceptance.connect|" + labelDisconnect
			}
			if arg != want {
				return "", fmt.Errorf("pressed %s while connected=%v", arg, connected)
			}
			connected = !connected
			name := labelConnect
			if connected {
				name = labelDisconnect
			}
			return fmt.Sprintf(`{"invoked":true,"present":true,"name":%q}`, name), nil
		case verb == "observe":
			if connected {
				return `{"uia":{"window":true,"elements":{"acceptance.connect":{"present":true,"enabled":true,"name":"Disconnect"}}},"routes":["0.0.0.0/1","128.0.0.0/1"],"notices":4}`, nil
			}
			return `{"uia":` + disconnectedFacts + `,"routes":[],"notices":4}`, nil
		case verb == "local-network":
			*peerArgs = append(*peerArgs, arg)
			parts := strings.Split(arg, "|")
			if len(parts) != 2 {
				return "", fmt.Errorf("local-network arg %q", arg)
			}
			probe := firewalledProbe()
			if !killSwitchOn && !connected {
				probe = openProbe()
			}
			if connectedOff && connected && !killSwitchOn {
				// the regression the check exists for: no firewall while connected
				probe.RouterDns = probeAnswer{State: "answered"}
			}
			probe.LanV4.Banner = lanPeerBannerPrefix + parts[1]
			probe.LanV6.Banner = lanPeerBannerPrefix + parts[1]
			b, _ := json.Marshal(probe)
			return string(b), nil
		}
		return setup(verb, op, arg)
	}
}

func TestLocalNetworkRunsTheFourStatesAndTearsDown(t *testing.T) {
	var peerArgs []string
	v := &fakeVm{t: t}
	v.reply = localNetworkReply(t, &peerArgs, false)
	d, _ := newTestDriver(t, v)
	creds := writeCredentials(t, "data-plane@example.com", "pw", 0600)
	out, err := d.run(context.Background(), []string{"local-network", creds})
	if err != nil {
		t.Fatal(err)
	}
	result := out.(localNetworkResult)
	statuses := map[string]string{}
	for _, row := range result.Rows {
		statuses[row.Case] = row.Status
	}
	if statuses[caseLanReachable] != "PASS" || statuses[caseLanBlocked] != "PASS" || statuses[caseLanDiscovery] != "SKIP" {
		t.Fatalf("rows %+v", result.Rows)
	}
	verbs := strings.Join(v.verbs(), ",")
	for _, want := range []string{
		"local-network:",
		"interactive:kill-switch:on,local-network:",
		"interactive:invoke:acceptance.connect|Connect",
		"interactive:invoke:acceptance.connect|Disconnect,observe,interactive:kill-switch:off",
	} {
		if !strings.Contains(verbs, want) {
			t.Fatalf("guest verbs %s lack %s", verbs, want)
		}
	}
	if len(peerArgs) != 4 {
		t.Fatalf("probed %d states, want 4", len(peerArgs))
	}
	if v.shutdown != 1 || v.alive {
		t.Fatalf("the VM was not torn down: shutdown %d alive %v", v.shutdown, v.alive)
	}
}

func TestLocalNetworkReportsAConnectedFirewallGap(t *testing.T) {
	var peerArgs []string
	v := &fakeVm{t: t}
	v.reply = localNetworkReply(t, &peerArgs, true)
	d, _ := newTestDriver(t, v)
	creds := writeCredentials(t, "data-plane@example.com", "pw", 0600)
	out, err := d.run(context.Background(), []string{"local-network", creds, "2"})
	if err != nil {
		t.Fatal(err)
	}
	row := rowFor(t, out.(localNetworkResult).Rows, caseLanBlocked)
	if row.Status != "FAIL" || !strings.Contains(row.Detail, "the router's DNS answered connected, kill switch off") ||
		!strings.HasPrefix(row.Detail, "repetition 1/2: ") {
		t.Fatalf("lan-blocked %+v", row)
	}
	// a failed repetition ends the run: one repetition's four probes
	if len(peerArgs) != 4 {
		t.Fatalf("probed %d states after a failure, want 4", len(peerArgs))
	}
}

func TestLocalNetworkRefusesBadRepetitions(t *testing.T) {
	v := &fakeVm{t: t}
	v.reply = setupReply(false)
	d, _ := newTestDriver(t, v)
	creds := writeCredentials(t, "data-plane@example.com", "pw", 0600)
	for _, args := range [][]string{{"local-network"}, {"local-network", creds, "0"}, {"local-network", creds, "x"}, {"local-network", creds, "1", "2"}} {
		if _, err := d.run(context.Background(), args); err == nil {
			t.Errorf("%v: want an error", args)
		}
	}
	if v.booted != 0 {
		t.Fatal("a refused request booted the VM")
	}
}
