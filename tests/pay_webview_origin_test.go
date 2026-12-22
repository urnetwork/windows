// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// The pay page's and the checkout bridge's WebView2 take the payment's word
// only from the pay pages' own document, and load only what the sdk's pay web
// view rules allow (sdk pay_web_view.go).
//
// The sheet injected a script into every document and frame that forwarded
// any window message of type ur-pay to WebMessageReceived, which then took
// the message whatever its Source; and NavigationStarting took every
// urnetwork:// navigation as the hand-back and let everything else load. So a
// frame on the page (a bank's 3D Secure frame) or a page a link led to could
// say the payment succeeded, and the web view went wherever a link pointed.
// Read from the source: the sheet needs WinRT and WebView2, which no host
// test runs.

func TestPayWebViewMessagesCountOnlyFromThePayPagesDocument(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "BalanceSheets.cpp"))
	code := cryptoPayCode(sheets)

	// nothing relays a frame's window message into the host
	for _, unwanted := range []string{"AddScriptToExecuteOnDocumentCreated", "addEventListener('message'", `addEventListener(\"message\"`} {
		if strings.Contains(sheets, unwanted) {
			t.Errorf("BalanceSheets.cpp still has %s: a page script relays window messages into the host", unwanted)
		}
	}
	if got := strings.Count(code, "WebMessageReceived("); got != 1 {
		t.Fatalf("BalanceSheets.cpp handles WebMessageReceived %d times, want 1 (the pay page)", got)
	}
	at := strings.Index(code, "webview_.WebMessageReceived(")
	if at < 0 {
		t.Fatal("BalanceSheets.cpp: no webview_.WebMessageReceived handler")
	}
	handler := code[at:]
	if end := strings.Index(handler, "webviewSlot_.Children()"); 0 <= end {
		handler = handler[:end]
	}
	// the sender is checked before the message is read, for every message
	requireCryptoPayOrder(t, "WebMessageReceived", handler,
		"source=urnw::Narrow(std::wstring_view{args.Source()});",
		"if(!urnet::isPayWebViewMessageSource(source))return;",
		"args.TryGetWebMessageAsString()",
		"self->HandlePayMessage(json);")
}

func TestPayWebViewNavigationsFollowTheSdkRules(t *testing.T) {
	sheets := StripComments(ReadAppSource(t, "BalanceSheets.cpp"))
	code := cryptoPayCode(sheets)

	route := cryptoPayCode(DefinitionBody(t, "BalanceSheets.cpp", sheets, "std::string RoutePayNavigation("))
	requireCryptoPayOrder(t, "RoutePayNavigation", route,
		"conststd::stringuri=urnw::Narrow(std::wstring_view{args.Uri()});",
		"constbooluserLink=args.IsUserInitiated()&&!args.IsRedirected();",
		"conststd::stringroute=urnet::payWebViewNavigationFor(uri,PayWebViewDocument(view),userLink);",
		"if(route==urnet::PayWebViewNavigationLoad)returnstd::string();",
		"args.Cancel(true);",
		"if(route==urnet::PayWebViewNavigationHandBack)returnuri;",
		"if(route==urnet::PayWebViewNavigationSystemBrowser&&urnet::isPayWebViewSystemBrowserUri(uri)){",
		"LaunchUriAsync(Uri(args.Uri()));",
		"returnstd::string();")
	document := cryptoPayCode(DefinitionBody(t, "BalanceSheets.cpp", sheets, "std::string PayWebViewDocument("))
	requireCryptoPay(t, "PayWebViewDocument", document,
		"if(autocore=view.CoreWebView2())returnurnw::Narrow(std::wstring_view{core.Source()});")

	// both web views route every top-level navigation through it, and take a
	// hand-back only from it
	if got := strings.Count(code, "NavigationStarting("); got != 2 {
		t.Errorf("BalanceSheets.cpp handles NavigationStarting %d times, want 2 (the pay page and the checkout bridge)", got)
	}
	if got := strings.Count(code, "NavigationStarting([weak,queue](autoconst&sender,autoconst&args){conststd::stringhandBack=RoutePayNavigation(sender,args);if(handBack.empty())return;"); got != 2 {
		t.Errorf("BalanceSheets.cpp routes %d web views' navigations through RoutePayNavigation, want 2", got)
	}
	if got := strings.Count(code, "HandleCheckoutCallback(handBack)"); got != 2 {
		t.Errorf("BalanceSheets.cpp takes %d hand-backs from RoutePayNavigation, want 2", got)
	}
	// no hand-back by the scheme alone
	if strings.Contains(sheets, "kAppScheme") || strings.Contains(code, `starts_with("urnetwork://")`) {
		t.Error("BalanceSheets.cpp still takes a urnetwork:// navigation by its scheme alone")
	}
}
