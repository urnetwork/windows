// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The Connect page's Extender switch while disconnected (support inbox 1521).
// The provider-only device runs the extender role, and the service now takes
// the switch's write (set_provide_extender): through the device that runs,
// else into the space the last device ran in, so a session and the
// provider-only device read the one setting. The pure parts run in
// provide-protocol-tests.cpp, provide-lifecycle-tests.cpp and
// extender-tests.cpp; these read the service and app sources, which need
// Windows and WinRT, with comments stripped so prose cannot satisfy a contract.

// A reader that drops the writer keeps the switch hidden over a service that
// takes it; a lenient request writes a default nobody chose; a target rule
// that skips the space drops a write the next start should read.
func TestProvideSpecsRejectABrokenExtenderSwitch(t *testing.T) {
	t.Parallel()
	extra := provideJsonFlags(t)
	tests.RequireProvideFailure(t, "provide-protocol-tests.cpp", map[string]func(string) string{
		"Protocol.h": func(source string) string {
			return strings.Replace(source,
				"  get(\"provide_extender_writable\", v.provide_extender_writable);\n", "", 1)
		},
	}, "provider stats: provide_extender_writable round-trips", extra...)
	// the tolerant reader every report uses, which leaves the default in place
	strict := `  auto it = j.find("provide_extender");
  if (it == j.end() || !it->is_boolean()) {
    throw std::runtime_error("set_provide_extender requires provide_extender (a boolean)");
  }
  v.provide_extender = it->get<bool>();
`
	tolerant := `  if (auto it = j.find("provide_extender"); it != j.end() && !it->is_null())
    it->get_to(v.provide_extender);
`
	tests.RequireProvideFailure(t, "provide-protocol-tests.cpp", map[string]func(string) string{
		"Protocol.h": func(source string) string {
			return strings.Replace(source, strict, tolerant, 1)
		},
	}, "switch: a request without a boolean value is refused", extra...)
	tests.RequireProvideFailure(t, "provide-lifecycle-tests.cpp", map[string]func(string) string{
		"ProvideLifecycle.h": func(source string) string {
			return strings.Replace(source, "if (lastSpace) return ExtenderSettingTarget::NetworkSpace;",
				"if (lastSpace) return ExtenderSettingTarget::None;", 1)
		},
	}, "with no device it goes into the space the next start reads")
}
