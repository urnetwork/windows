// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"testing"
)

// The service hears that the machine woke or that its clock was set, and each device
// then checks what expired meanwhile: a timer slept with the machine. The SCM's
// thread only signals, and a stop is never behind a check.
func TestServiceChecksTheClock(t *testing.T) {
	source := StripComments(ReadServiceSource(t, "main.cpp"))
	ProvideRequire(t, "SetState", DefinitionBody(t, "main.cpp", source, "void SetState("),
		"SERVICE_ACCEPT_POWEREVENT | SERVICE_ACCEPT_TIMECHANGE")
	handler := DefinitionBody(t, "main.cpp", source, "DWORD WINAPI HandlerEx(")
	ProvideRequire(t, "HandlerEx", handler,
		"if (eventType == PBT_APMRESUMEAUTOMATIC && g_clockEvent) ::SetEvent(g_clockEvent);",
		"case SERVICE_CONTROL_TIMECHANGE:")
	requireNone(t, "HandlerEx", handler, "CheckClock")
	wait := DefinitionBody(t, "main.cpp", source, "void WaitForStop(ControlServer& server) {")
	ProvideRequire(t, "WaitForStop", wait, "{g_stopEvent, g_clockEvent}", "due = !server.CheckClock();")

	check := DefinitionBody(t, "TunnelController.cpp", tunnelControllerSource(t), "bool TunnelController::CheckClock() {")
	ProvideRequire(t, "CheckClock", check, "std::try_to_lock", "{&device_, &providerDevice_}", "->checkClock();")
}
