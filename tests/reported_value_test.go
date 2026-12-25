// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"regexp"
	"strings"
	"testing"
)

// The tray says connected or disconnected, and the location list marks the
// selected location, as the device last said it, also when it changes while the
// app is still asking. The session's bootstrap read the destination after its
// listener was added and told the answer last, over a report that had come
// meanwhile, and the presentation read the selected location before it
// listened: each showed the old state until the next change.
//
// App/ReportedValue.h as a C++ spec whose device reports a change from inside
// the question and then gives the old answer, with negative controls that
// rewrite a copy of the header, and SdkHost's use of it, read with comments
// blanked: SdkHost itself cannot be built off Windows.

func TestReportedValue(t *testing.T) {
	t.Parallel()
	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="ReportedValue.h" />`) {
		t.Error("App.vcxproj does not list ReportedValue.h")
	}
	program := slowSpecProgram(t, "reported-value-tests.cpp", "ReportedValue.h", nil)
	output, err := exec.Command(program).CombinedOutput()
	if err != nil {
		t.Fatalf("reported value: %v\n%s", err, output)
	}
	t.Logf("%s", output)
}

// The answer told whatever was reported while it was given: what SdkHost did.
func TestReportedValueRejectsAnAnswerOverANewerReport(t *testing.T) {
	t.Parallel()
	requireSlowSpecFailure(t, "reported-value-tests.cpp", "ReportedValue.h", func(source string) string {
		return replaceSlowOnce(t, "ReportedValue.h", source,
			"tell_(reported_ ? *reported_ : answer);", "tell_(answer);")
	},
		"FAIL a location chosen while the question was answered stays marked",
		"FAIL a connect while the question was answered stays connected",
		"FAIL a disconnect while the question was answered stays disconnected")
}

// A report that is told but not kept leaves the answer to be told after it.
func TestReportedValueRejectsAReportThatIsNotKept(t *testing.T) {
	t.Parallel()
	requireSlowSpecFailure(t, "reported-value-tests.cpp", "ReportedValue.h", func(source string) string {
		return replaceSlowOnce(t, "ReportedValue.h", source,
			"    reported_ = std::move(value);\n    tell_(*reported_);\n", "    tell_(value);\n")
	}, "FAIL a report of no location wins over the answer too")
}

func TestTrayAndLocationListKeepTheNewestReport(t *testing.T) {
	host := StripComments(ReadAppSource(t, "SdkHost.cpp"))

	bootstrap := functionBody(host, "bool SdkHost::BootstrapSession(")
	quitRequireSequence(t, "SdkHost::BootstrapSession", bootstrap,
		regexp.QuoteMeta("auto hasDestination = std::make_shared<ReportedValue<bool>>("),
		regexp.QuoteMeta("if (onTunnel_) onTunnel_(SessionStatus(has));"),
		regexp.QuoteMeta("device_->addConnectLocationChangeListener("),
		regexp.QuoteMeta("hasDestination->Reported(location.has_value());"),
		regexp.QuoteMeta("hasDestination->Answered(device_->getConnectLocation().has_value());"))
	if count := strings.Count(bootstrap, "onTunnel_("); count != 1 {
		t.Errorf("SdkHost::BootstrapSession tells the tunnel state in %d places: every one goes through hasDestination", count)
	}

	subscribe := functionBody(host, "void SdkHost::SubscribeStats(")
	quitRequireSequence(t, "SdkHost::SubscribeStats", subscribe,
		// the listener's stats read uses the contract controller too
		regexp.QuoteMeta("contractVc_ = device_->openContractViewController();"),
		regexp.QuoteMeta("auto selection = std::make_shared<ReportedValue<std::optional<urnet::ConnectLocation>>>("),
		regexp.QuoteMeta("KeepSelectedLocation(location);"),
		regexp.QuoteMeta("connectVc_->addSelectedLocationListener("),
		regexp.QuoteMeta("selection->Reported(std::move(location));"),
		regexp.QuoteMeta("selection->Answered(connectVc_->getSelectedLocation());"))
	if count := strings.Count(subscribe, "KeepSelectedLocation("); count != 1 {
		t.Errorf("SdkHost::SubscribeStats keeps the selected location in %d places: every one goes through selection", count)
	}
}
