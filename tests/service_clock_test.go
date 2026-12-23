// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"testing"
)

// The service hears that the machine woke or that its clock was set, and each device
// then checks what expired meanwhile: a timer slept with the machine. The SCM's
// thread only signals, and a stop is never behind a check.
func TestServiceChecksTheClock(t *testing.T) {
	source := stripComments(readServiceSource(t, "main.cpp"))
	provideRequire(t, "SetState", definitionBody(t, "main.cpp", source, "void SetState("),
		"SERVICE_ACCEPT_POWEREVENT | SERVICE_ACCEPT_TIMECHANGE")
	handler := definitionBody(t, "main.cpp", source, "DWORD WINAPI HandlerEx(")
	provideRequire(t, "HandlerEx", handler,
		"if (eventType == PBT_APMRESUMEAUTOMATIC && g_clockEvent) ::SetEvent(g_clockEvent);",
		"case SERVICE_CONTROL_TIMECHANGE:")
	requireNone(t, "HandlerEx", handler, "CheckClock")
	wait := definitionBody(t, "main.cpp", source, "void WaitForStop(ControlServer& server) {")
	provideRequire(t, "WaitForStop", wait, "{g_stopEvent, g_clockEvent}", "due = !server.CheckClock();")

	check := definitionBody(t, "TunnelController.cpp", tunnelControllerSource(t), "bool TunnelController::CheckClock() {")
	provideRequire(t, "CheckClock", check, "std::try_to_lock", "{&device_, &providerDevice_}", "->checkClock();")
}
