// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The service's diagnostic lines in the log "send feedback with logs" uploads
// (Common/DiagnosticLines.h): the formatters and classifiers run in
// app/tools/diagnostic-lines-tests.cpp against the production headers; the
// writer (Service/ServiceDiagnostics.cpp), its call sites and the app's proxy
// reader need Windows, so what they must keep doing is read off their sources,
// with comments stripped so prose cannot satisfy a contract.

// A start_tunnel reader that drops the proxy kind: every connect would log
// "unknown".
func TestDiagnosticLinesRejectsDroppedProxyKind(t *testing.T) {
	t.Parallel()
	requireNetworkCountryFailures(t, networkCountryProtocolHarness, []networkCountryControl{
		{
			name: "start_tunnel drops the proxy kind",
			mutate: map[string]func(string) string{"Protocol.h": tests.ReplaceOnce(
				"  get(\"system_proxy\", v.system_proxy);\n", "")},
			want: "pipe: start_tunnel carries the system proxy kind",
		},
	})
}
