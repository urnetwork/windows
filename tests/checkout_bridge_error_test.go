// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
)

// The upgrade sheet's checkout page hands a failure back with its own code
// (the sdk's CheckoutBridgeError*, passed on by urnet::parseCheckoutRedirect)
// next to its English text. A code the app knows reads in the app's words
// (App/CheckoutBridgeError.h, compiled and run here); any other failure reads
// in the page's text, and one without a text says something went wrong.
func TestCheckoutBridgeErrorCodes(t *testing.T) {
	t.Parallel()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("checkout bridge error tests require a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	appDir := filepath.Join(root, "app", "src", "App")
	program := filepath.Join(t.TempDir(), "checkout-bridge-error-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
		"-I"+appDir, filepath.Join(root, "app", "tools", "checkout-bridge-error-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build checkout bridge error tests: %v\n%s", err, output)
	}
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("checkout bridge error: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}

	sheets := stripLineComments(ReadAppSource(t, "BalanceSheets.cpp"))
	callback := functionBody(sheets, "void UpgradeSheet::HandleCheckoutCallback(")
	for _, want := range []string{
		"errorCode = redirect->ErrorCode;",
		"CheckoutFailureTextFor(errorCode, errorMessage)",
		"failure.key.empty() ? H(failure.pageText) : Loc(failure.key)",
	} {
		if !strings.Contains(callback, want) {
			t.Errorf("BalanceSheets.cpp HandleCheckoutCallback: missing %s", want)
		}
	}
	if !strings.Contains(ReadAppSource(t, "App.vcxproj"), `<ClInclude Include="CheckoutBridgeError.h" />`) {
		t.Error("App.vcxproj does not list CheckoutBridgeError.h")
	}

	// the two strings are translated in every language
	entries, err := os.ReadDir(filepath.Join(appDir, "Strings"))
	if err != nil {
		t.Fatal(err)
	}
	for _, name := range []string{"checkout_error_unavailable", "checkout_error_payment_form_unavailable"} {
		englishValue := ReswValue(t, root, "en", name)
		if englishValue == "" {
			t.Errorf("en/Resources.resw has no %s", name)
			continue
		}
		for _, entry := range entries {
			if !entry.IsDir() || entry.Name() == "en" {
				continue
			}
			if value := ReswValue(t, root, entry.Name(), name); value == "" {
				t.Errorf("%s/Resources.resw has no %s", entry.Name(), name)
			} else if value == englishValue {
				t.Errorf("%s/Resources.resw %s is English", entry.Name(), name)
			}
		}
	}
}
