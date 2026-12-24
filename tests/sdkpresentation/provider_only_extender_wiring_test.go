// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The provider-only device's extender role (support inbox 1521). While
// disconnected the provider is the service's provider-only device, and the
// Earnings extender row and extender plot read what a session's DeviceRemote
// reports for its device: the extender status with the setting beside it, and
// the controller's extender series. get_provider_stats now carries both. The
// pure parts run in provide-protocol-tests.cpp and extender-tests.cpp; these
// read the service and app sources, which need Windows and WinRT, with
// comments stripped so prose cannot satisfy a contract.

// A reader that drops the status, or reads the provider series as the
// extender's, shows the role wrong while disconnected; the spec must say so.
func TestProvideProtocolRejectsDroppedExtenderFields(t *testing.T) {
	t.Parallel()
	extra := provideJsonFlags(t)
	tests.RequireProvideFailure(t, "provide-protocol-tests.cpp", map[string]func(string) string{
		"Protocol.h": func(source string) string {
			return strings.Replace(source, `  if (auto it = j.find("extender_provide_status"); it != j.end() && it->is_object())
    v.extender_provide_status = *it;
`, "", 1)
		},
	}, "provider stats: extender_provide_status round-trips", extra...)
	tests.RequireProvideFailure(t, "provide-protocol-tests.cpp", map[string]func(string) string{
		"Protocol.h": func(source string) string {
			return strings.Replace(source,
				"return detail::PointsOf<Point>(stats.extender_points);",
				"return detail::PointsOf<Point>(stats.provider_points);", 1)
		},
	}, "readers: the extender points come back, oldest first", extra...)
	tests.RequireProvideFailure(t, "provide-protocol-tests.cpp", map[string]func(string) string{
		"Protocol.h": func(source string) string {
			return strings.Replace(source, "  get(\"provide_extender\", v.provide_extender);\n", "", 1)
		},
	}, "provider stats: provide_extender round-trips", extra...)
}
