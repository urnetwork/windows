// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// Crypto payments (crypto-pay CONTRACT §4-§6, mmm/BTCPAY.md §17.6): the
// payment-method row Card · USDC on Solana · Zcash · Monero · More coins (TAO,
// Bitcoin, ETH, SOL) on the upgrade sheet and the onboarding plan and offer
// pages, the native invoice on the upgrade sheet, and the Account rows. The
// rules are App/CryptoPayPresentation.h, run here by
// app/tools/crypto-pay-tests.cpp; the sdk adapter App/CryptoPaySdk.h is built
// against a generated header that has the crypto-pay surface wherever one is;
// and the WinRT surfaces, which only a Windows build compiles, are read from
// their sources.

// The same spec with App/CryptoPaySdk.h built against a generated
// urnetwork_sdk.hpp that has the crypto-pay surface, which pins every field
// and function the adapter names to the wrapper: URNETWORK_SDK_INCLUDE, the
// vendored sdk (app/third_party/urnetwork-sdk/<arch>, git-ignored), or the sdk
// checkout beside this repository. A host with none of them, or only headers
// from before crypto pay, skips.
func TestCryptoPayAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := cryptoPaySdkHeaderDir(t, root)
	if sdkDir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with the crypto-pay surface (set URNETWORK_SDK_INCLUDE)")
	}
	jsonDir := jsonIncludeDir(t, root)
	extra := []string{"-DURNW_CRYPTO_PAY_TESTS_SDK", "-isystem", sdkDir}
	extra = append(extra, "-isystem", jsonDir)
	t.Logf("against %s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	tests.RunCryptoPayTests(t, tests.BuildCryptoPayTests(t, extra...))
}

// The directory of a urnetwork_sdk.hpp that declares the crypto invoice's
// state, or "".
func cryptoPaySdkHeaderDir(t *testing.T, root string) string {
	t.Helper()
	explicit := os.Getenv("URNETWORK_SDK_INCLUDE")
	candidates := []string{}
	if explicit != "" {
		candidates = append(candidates, explicit)
	}
	for _, arch := range []string{"amd64", "arm64"} {
		candidates = append(candidates, filepath.Join(root, "app", "third_party", "urnetwork-sdk", arch))
	}
	// the monoroot: the sdk's own checkout beside this repository, when there is one
	candidates = append(candidates, filepath.Join(filepath.Dir(root), "sdk", "cgo", "include"))
	for _, dir := range candidates {
		header, err := os.ReadFile(filepath.Join(dir, "urnetwork_sdk.hpp"))
		if err != nil {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: %v", explicit, err)
			}
			continue
		}
		if !strings.Contains(string(header), "struct CryptoInvoiceState {") {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: urnet::CryptoInvoiceState is not declared", explicit)
			}
			t.Logf("%s: predates the crypto invoice", dir)
			continue
		}
		return dir
	}
	return ""
}

// The coins this app takes (kCoins) are the sdk's coins, by the same asset
// ids; More coins' marks are the files that ship; and the labels and lines the
// sdk hands out are the ones this app names, each line's English the
// catalog's. Nothing else about a coin is this app's: its payment uri's scheme
// and the check in front of it are the sdk's alone. Read from the sdk's
// crypto_pay.go beside this repository (URNETWORK_SDK_SOURCE); skipped
// without one.
func TestCryptoPayAgreesWithTheSdk(t *testing.T) {
	root := tests.RepositoryRoot(t)
	sdkFile := filepath.Join(filepath.Dir(root), "sdk", "crypto_pay.go")
	if dir := os.Getenv("URNETWORK_SDK_SOURCE"); dir != "" {
		sdkFile = filepath.Join(dir, "crypto_pay.go")
	}
	data, err := os.ReadFile(sdkFile)
	if err != nil {
		skipWithoutSdk(t, "no sdk crypto_pay.go beside this repository (set URNETWORK_SDK_SOURCE): %v", err)
	}
	sdk := string(data)

	sdkAssets := map[string]string{} // CryptoAssetTao -> "tao"
	for _, match := range regexp.MustCompile(`\n\t(CryptoAsset\w+)\s*=\s*"([a-z_]+)"`).FindAllStringSubmatch(sdk, -1) {
		sdkAssets[match[1]] = match[2]
	}
	iconKeys := map[string]string{} // CryptoIconKeyTao -> "coin_tao"
	for _, match := range regexp.MustCompile(`\n\t(CryptoIconKey\w+)\s*=\s*"([a-z_]+)"`).FindAllStringSubmatch(sdk, -1) {
		iconKeys[match[1]] = match[2]
	}
	coins := regexp.MustCompile(`(?s)\n\t+(CryptoAsset\w+): \{(.*?)\n\t+\},`).FindAllStringSubmatch(sdk, -1)
	if len(sdkAssets) < 7 || len(coins) < 7 {
		t.Fatalf("%s: read %d assets and %d coins; update this contract", sdkFile, len(sdkAssets), len(coins))
	}

	presentation := tests.StripComments(tests.ReadAppSource(t, "CryptoPayPresentation.h"))
	appAssets := map[string]string{} // kAssetTao -> "tao"
	for _, match := range regexp.MustCompile(`inline constexpr const char\* (kAsset\w+) = "([a-z_]+)";`).FindAllStringSubmatch(presentation, -1) {
		appAssets[match[1]] = match[2]
	}
	appCoinList := regexp.MustCompile(`(?s)kCoins = \{(.*?)\};`).FindStringSubmatch(presentation)
	if appCoinList == nil {
		t.Fatal("CryptoPayPresentation.h declares no kCoins; update this contract")
	}
	appCoins := []string{} // "tao", ... in kCoins' order
	for _, name := range regexp.MustCompile(`kAsset\w+`).FindAllString(appCoinList[1], -1) {
		appCoins = append(appCoins, appAssets[name])
	}
	sdkCoins := []string{}
	for _, coin := range coins {
		name := strings.TrimPrefix(coin[1], "CryptoAsset")
		appName := "kAsset" + name
		if appAssets[appName] != sdkAssets[coin[1]] {
			t.Errorf("%s is %q, the sdk's %s %q", appName, appAssets[appName], coin[1], sdkAssets[coin[1]])
		}
		sdkCoins = append(sdkCoins, sdkAssets[coin[1]])
	}
	if !slices.Equal(slices.Sorted(slices.Values(appCoins)), slices.Sorted(slices.Values(sdkCoins))) {
		t.Errorf("kCoins is %v, the sdk's coins %v", appCoins, sdkCoins)
	}
	// how a status step is drawn: the sdk's words (CryptoPaymentStep*), which the
	// invoice's rows read
	for _, progress := range []string{"Done", "Current", "Upcoming"} {
		sdkValue := regexp.MustCompile(`\n\tCryptoPaymentStep` + progress + `\s*=\s*"([a-z]+)"`).FindStringSubmatch(sdk)
		appValue := regexp.MustCompile(`inline constexpr const char\* kStep` + progress + ` = "([a-z]+)";`).FindStringSubmatch(presentation)
		if sdkValue == nil || appValue == nil || sdkValue[1] != appValue[1] {
			t.Errorf("kStep%s is %v, the sdk's CryptoPaymentStep%s %v", progress, appValue, progress, sdkValue)
		}
	}
	// no scheme of the app's: the sdk's check is the whole uri gate
	for _, scheme := range []string{`"solana:"`, `"zcash:"`, `"monero:"`, `"bitcoin:"`, `"ethereum:"`} {
		if strings.Contains(presentation, scheme) || strings.Contains(tests.StripComments(tests.ReadAppSource(t, "CryptoPaySdk.h")), scheme) {
			t.Errorf("the crypto pay headers name the scheme %s; the sdk's urnet::checkCryptoPaymentUri is the whole gate", scheme)
		}
	}

	// the labels the sdk hands out are the ones TestCryptoPayStrings holds
	sdkLabels := []string{}
	for _, match := range regexp.MustCompile(`labelKey:\s*"([a-z_]+)"`).FindAllStringSubmatch(sdk, -1) {
		sdkLabels = append(sdkLabels, match[1])
	}
	if !slices.Equal(slices.Sorted(slices.Values(sdkLabels)), slices.Sorted(slices.Values(tests.CryptoPaySdkLabelKeys))) {
		t.Errorf("the sdk's labels are %v, CryptoPaySdkLabelKeys %v", sdkLabels, tests.CryptoPaySdkLabelKeys)
	}

	// and so are its coins' lines, each English the catalog's (PaymentLabel
	// shows it while the catalog lacks the key), Bitcoin's two of its
	// confirmation grace among them
	sdkLines := []string{}
	linePattern := regexp.MustCompile(`(?s)(networkLine|networkWarning|noPaymentLinkNote|confirmationNote|awaitingConfirmationNote):\s*"((?:[^"\\]|\\.)*)",\s*(?:networkLine|networkWarning|noPaymentLinkNote|confirmationNote|awaitingConfirmationNote)Key:\s*"([a-z_]+)"`)
	for _, coin := range coins {
		for _, match := range linePattern.FindAllStringSubmatch(coin[2], -1) {
			english, key := match[2], match[3]
			sdkLines = append(sdkLines, key)
			if catalog := tests.ReswValue(t, root, "en", key); strings.ReplaceAll(catalog, "&amp;", "&") != english {
				t.Errorf("the sdk's %s reads %q, en/Resources.resw %q", key, english, catalog)
			}
		}
	}
	if !slices.Equal(slices.Sorted(slices.Values(sdkLines)), slices.Sorted(slices.Values(tests.CryptoPaySdkLineKeys))) {
		t.Errorf("the sdk's coin lines are %v, CryptoPaySdkLineKeys %v", sdkLines, tests.CryptoPaySdkLineKeys)
	}

	// More coins' marks, in its order, are the files that ship
	moreCoins := regexp.MustCompile(`(?s)id:\s*CryptoPaymentTabMoreCoins,.*?assets:\s*\[\]string\{([^}]*)\}`).FindStringSubmatch(sdk)
	if moreCoins == nil {
		t.Fatalf("%s: no More coins layout; update this contract", sdkFile)
	}
	marks := []string{}
	for _, asset := range strings.Split(moreCoins[1], ",") {
		asset = strings.TrimSpace(asset)
		for _, coin := range coins {
			if coin[1] != asset {
				continue
			}
			if icon := regexp.MustCompile(`iconKey:\s*(CryptoIconKey\w+)`).FindStringSubmatch(coin[2]); icon != nil {
				marks = append(marks, iconKeys[icon[1]])
			}
		}
	}
	if strings.Join(marks, ",") != strings.Join(tests.CryptoPayMoreCoinsMarks, ",") {
		t.Errorf("More coins' marks are %v in the sdk, %v here", marks, tests.CryptoPayMoreCoinsMarks)
	}
}
