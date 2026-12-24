// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The router port mapping switch (connect EXTENDER.md S8; owner, 2026-11-11):
// "Open a port on my router", under the Connect page's speed tests switch,
// whether the extender role asks the router, by UPnP, NAT-PMP or PCP, to
// forward its ports (tcp 443, udp 443 and udp 4053) to this device. The miner
// turns it on by default; the apps keep it off until the user turns it on. It
// is the speed tests switch's twin: read beside the role's status, written
// through a session's device, and with no session through the service
// (set_provide_extender_port_mapping) when its get_provider_stats said it
// takes it, which writes it where it writes the speed tests setting: through
// the device that runs, or with none into the space the last device ran in
// (the sdk's LocalState.SetProvideExtenderPortMapping), so a toggle that lands
// between two devices is the next one's setting. The pure parts run in
// extender-tests.cpp and provide-protocol-tests.cpp; these read the service
// and app sources, which need Windows and WinRT, with comments stripped so
// prose cannot satisfy a contract.

// A reader that drops the writer keeps the switch hidden over a service that
// takes it, and one that drops the setting shows it off over a router told to
// forward; a lenient request writes a value nobody chose; a reader that
// defaults the setting on shows a port open that nobody opened.
func TestProvideProtocolRejectsABrokenPortMappingSwitch(t *testing.T) {
	t.Parallel()
	extra := provideJsonFlags(t)
	tests.RequireProvideFailure(t, "provide-protocol-tests.cpp", map[string]func(string) string{
		"Protocol.h": func(source string) string {
			return strings.Replace(source,
				"  get(\"provide_extender_port_mapping_writable\", v.provide_extender_port_mapping_writable);\n",
				"", 1)
		},
	}, "provider stats: provide_extender_port_mapping_writable round-trips", extra...)
	tests.RequireProvideFailure(t, "provide-protocol-tests.cpp", map[string]func(string) string{
		"Protocol.h": func(source string) string {
			return strings.Replace(source,
				"  get(\"provide_extender_port_mapping\", v.provide_extender_port_mapping);\n", "", 1)
		},
	}, "provider stats: provide_extender_port_mapping round-trips on", extra...)
	// the tolerant reader every report uses, which leaves the default in place
	strict := `  auto it = j.find("provide_extender_port_mapping");
  if (it == j.end() || !it->is_boolean()) {
    throw std::runtime_error(
        "set_provide_extender_port_mapping requires provide_extender_port_mapping (a boolean)");
  }
  v.provide_extender_port_mapping = it->get<bool>();
`
	tolerant := `  if (auto it = j.find("provide_extender_port_mapping"); it != j.end() && !it->is_null())
    it->get_to(v.provide_extender_port_mapping);
`
	tests.RequireProvideFailure(t, "provide-protocol-tests.cpp", map[string]func(string) string{
		"Protocol.h": func(source string) string {
			return strings.Replace(source, strict, tolerant, 1)
		},
	}, "port mapping: a request without a boolean value is refused", extra...)
	tests.RequireProvideFailure(t, "provide-protocol-tests.cpp", map[string]func(string) string{
		"Protocol.h": func(source string) string {
			// the last is ProviderStats', after the request's own
			field := "  bool provide_extender_port_mapping = false;\n"
			at := strings.LastIndex(source, field)
			if at < 0 {
				return source
			}
			return source[:at] + "  bool provide_extender_port_mapping = true;\n" + source[at+len(field):]
		},
	}, "port mapping: and its setting as the default, off", extra...)
}
