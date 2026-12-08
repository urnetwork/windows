// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

// The sign-up form's network name check is the sdk's: its
// NetworkNameValidationViewController debounces, checks, times out and re-runs
// a failed check, and decides whether the name allows create (sdk
// network_name_check.go; owner 2026-12-08: "Fix now, through the SDK").
// Windows ran its own copy (App/NetworkNameCheck.h) with a 300 ms debounce,
// re-runs 3 s apart and no timeout, and drew a failed check as "There was an
// error checking the network name" where Android and Apple say the store's
// network_name_check_failed ("Couldn't check availability. You can still
// continue.").
//
// These read the C++, which builds only in the nightly, with its comments
// blanked.

func TestNetworkNameCheckFormDrawsTheSdks(t *testing.T) {
	page := stripComments(readAppSource(t, "LoginPage.cpp"))

	changed := definitionBody(t, "LoginPage.cpp", page, "void LoginPage::OnCreateNameChanged(")
	if !strings.Contains(changed, "Sdk().SetCreateNetworkName(") {
		t.Error("an edit of the name field does not reach the sdk's name check (Sdk().SetCreateNetworkName)")
	}

	show := definitionBody(t, "LoginPage.cpp", page, "void LoginPage::ShowNameCheck(")
	for _, want := range []string{
		"Sdk().CreateNetworkNameCheck()",
		"urnet::NetworkNameCheckStateFailed",
		`Loc("network_name_check_failed")`,
	} {
		if !strings.Contains(show, want) {
			t.Errorf("ShowNameCheck does not draw the sdk's state with the store key: missing %s", want)
		}
	}
	if strings.Contains(page, "there_was_an_error_checking_the_network_name") {
		t.Error("a failed check still reads \"There was an error checking the network name\"")
	}

	validate := definitionBody(t, "LoginPage.cpp", page, "void LoginPage::ValidateCreateForm(")
	if !strings.Contains(validate, "Sdk().CreateNetworkNameCheck().allows_create") {
		t.Error("the Create button does not follow the sdk's allows_create")
	}

	initialize := definitionBody(t, "LoginPage.cpp", page, "void LoginPage::Initialize(")
	if !strings.Contains(initialize, "Sdk().SetCreateNetworkNameListener(") {
		t.Error("the form does not redraw on the sdk's name check changes")
	}
}

func TestNetworkNameCheckHasNoAppCopy(t *testing.T) {
	if _, err := os.Stat(filepath.Join(repositoryRoot(t), "app", "src", "App", "NetworkNameCheck.h")); err == nil {
		t.Error("App/NetworkNameCheck.h, the app's own copy of the name check, is back")
	}
	for _, name := range []string{"LoginPage.cpp", "LoginPage.h", "SdkHost.cpp", "SdkHost.h"} {
		source := stripComments(readAppSource(t, name))
		for _, gone := range []string{
			"NetworkNameCheckFlow",
			"NetworkNameCheck.h",
			"nameCheckTimer_",
			"nameRetryTimer_",
			"CheckNetworkName(",
			"kMinNetworkNameLength",
		} {
			if strings.Contains(source, gone) {
				t.Errorf("%s still has %s: the name check's state, debounce and re-runs are the sdk's", name, gone)
			}
		}
	}
}

func TestNetworkNameCheckSdkHostForwards(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))

	set := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::SetCreateNetworkName(")
	if !strings.Contains(set, "networkNameVc_->setNetworkName(") {
		t.Error("SetCreateNetworkName does not forward to the sdk's SetNetworkName")
	}
	get := definitionBody(t, "SdkHost.cpp", host, "urnet::NetworkNameCheckSnapshot SdkHost::CreateNetworkNameCheck(")
	if !strings.Contains(get, "networkNameVc_->getNetworkNameCheck()") {
		t.Error("CreateNetworkNameCheck does not read the sdk's GetNetworkNameCheck")
	}
	// the form calls both on the UI thread, which must not wait on mutex_
	for _, body := range []string{set, get} {
		if strings.Contains(body, "(mutex_)") {
			t.Error("the UI thread's name check calls take mutex_")
		}
	}

	open := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::OpenNetworkNameVcLocked(")
	for _, want := range []string{"addNetworkNameCheckListener(", "networkNameChanged_"} {
		if !strings.Contains(open, want) {
			t.Errorf("OpenNetworkNameVcLocked does not attach the form's listener: missing %s", want)
		}
	}
	// every controller the host opens carries the listener: at start and after
	// a network server change
	if count := strings.Count(host, "urnet::newNetworkNameValidationViewController("); count != 1 {
		t.Errorf("the host opens the name check in %d places, want only OpenNetworkNameVcLocked", count)
	}
	if count := strings.Count(host, "OpenNetworkNameVcLocked();"); count != 2 {
		t.Errorf("OpenNetworkNameVcLocked is called %d times, want at start and at a network server change", count)
	}
}
