// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"regexp"
	"testing"
)

// The DNS editor's live lookups (owner, 2026-12-01: "a real time window of dns
// lookups and results similar to how local traffic is shown") live as the
// local traffic list's block actions do: SubscribeDrawer opens their view
// controller beside the block action view controller while the editor shows,
// ClosePresentationLocked closes it with them, and the editor's show and close
// reach it off the UI thread, on a worker that stops before the destructor and
// the quit take mutex_. The rows are the sdk's summary of each lookup, and a
// lookup's name, addresses and server never reach the log. Read with every
// comment blanked.
func TestDnsLookupsFollowTheBlockActions(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))

	subscribe := definitionBody(t, "SdkHost.cpp", host, "void SdkHost::SubscribeDrawer() {")
	quitRequireSequence(t, "SdkHost::SubscribeDrawer", subscribe,
		regexp.QuoteMeta("blockVc_ = device_->openBlockActionViewController();"),
		regexp.QuoteMeta("if (dnsLookupsShown_.load()) OpenDnsLookupsLocked();"))
	quitRequireSequence(t, "SdkHost::ClosePresentationLocked",
		functionBody(host, "void SdkHost::ClosePresentationLocked("),
		regexp.QuoteMeta("presentationSubs_.clear();"),
		regexp.QuoteMeta("CloseDnsLookupsLocked();"),
		regexp.QuoteMeta("if (!device_) {"))

	shown := functionBody(host, "void SdkHost::SetDnsLookupsShown(")
	quitRequireSequence(t, "SdkHost::SetDnsLookupsShown", shown,
		regexp.QuoteMeta("dnsLookupsShown_.store(shown);"),
		regexp.QuoteMeta("dnsLookupsOpener_.Request();"))
	quitForbid(t, "SdkHost::SetDnsLookupsShown", shown,
		"its caller is the UI thread, which never waits on mutex_ or an rpc",
		"scoped_lock", "OpenDnsLookupsLocked", "CloseDnsLookupsLocked")
	quitRequireSequence(t, "SdkHost::ApplyDnsLookupsShownOnWorker",
		functionBody(host, "void SdkHost::ApplyDnsLookupsShownOnWorker("),
		`try \{`, regexp.QuoteMeta("std::scoped_lock lock(mutex_);"),
		regexp.QuoteMeta("if (dnsLookupsShown_.load() && presentationActive_ && device_) {"),
		regexp.QuoteMeta("OpenDnsLookupsLocked();"),
		regexp.QuoteMeta("CloseDnsLookupsLocked();"), `catch`)
	for _, signature := range []string{"SdkHost::~SdkHost(", "void SdkHost::QuitInOrder("} {
		quitRequireSequence(t, signature, functionBody(host, signature),
			regexp.QuoteMeta("dnsLookupsOpener_.Stop();"), regexp.QuoteMeta("std::scoped_lock lock(mutex_);"))
	}
	header := stripComments(readAppSource(t, "SdkHost.h"))
	provideRequire(t, "SdkHost.h", header,
		"CoalescedWorker dnsLookupsOpener_{[this] { ApplyDnsLookupsShownOnWorker(); }};")

	// the listener holds the controller weakly, and a read of a closed one is
	// dropped; the close is a courtesy to the service only while its channel
	// is up (D4)
	quitRequireSequence(t, "SdkHost::OpenDnsLookupsLocked",
		functionBody(host, "void SdkHost::OpenDnsLookupsLocked("),
		regexp.QuoteMeta("device_->openDnsLookupViewController()"),
		regexp.QuoteMeta("dnsLookupVc_ = controller;"),
		regexp.QuoteMeta("std::weak_ptr<urnet::DnsLookupViewController> weak = controller;"),
		regexp.QuoteMeta("controller->addDnsLookupsListener("),
		regexp.QuoteMeta("PublishDnsLookups(*controller, generation);"))
	quitRequireSequence(t, "SdkHost::CloseDnsLookupsLocked",
		functionBody(host, "void SdkHost::CloseDnsLookupsLocked("),
		regexp.QuoteMeta("dnsLookupsSub_.reset();"),
		regexp.QuoteMeta("if (device_ && service_.IsConnected()) {"),
		regexp.QuoteMeta("device_->closeDnsLookupViewController(*dnsLookupVc_);"),
		regexp.QuoteMeta("dnsLookupVc_.reset();"),
		regexp.QuoteMeta("++dnsLookupsGeneration_;"),
		regexp.QuoteMeta("onDnsLookups_({});"))
	publish := functionBody(host, "void SdkHost::PublishDnsLookups(")
	quitRequireSequence(t, "SdkHost::PublishDnsLookups", publish,
		regexp.QuoteMeta("list = controller.getDnsLookups();"),
		regexp.QuoteMeta("for (auto it = list->rbegin(); it != list->rend(); ++it)"),
		regexp.QuoteMeta("if (generation != dnsLookupsGeneration_) return;"),
		regexp.QuoteMeta("changed = items != lastDnsLookups_;"),
		regexp.QuoteMeta("if (changed && onDnsLookups_) onDnsLookups_(std::move(items));"))
	mapping := functionBody(host, "DnsLookupItem MapDnsLookup(")
	provideRequire(t, "MapDnsLookup", mapping, "urnet::describeDnsLookup(lookup)")
	// a parse error's message can quote the document it failed on
	quitForbid(t, "SdkHost::PublishDnsLookups", publish,
		"a lookup's name, addresses and server never reach the log", "e.what()", "ReadSdkList(")
	quitForbid(t, "MapDnsLookup", mapping,
		"a lookup's name, addresses and server never reach the log", "e.what()", "ReadSdkList(")

	page := stripComments(readAppSource(t, "ConnectPage.cpp"))
	quitRequireSequence(t, "ConnectPage::ShowDnsSheet",
		functionBody(page, "winrt::fire_and_forget ConnectPage::ShowDnsSheet("),
		regexp.QuoteMeta("dnsSheet_ = urnw::DnsEditorSheet::Create("),
		regexp.QuoteMeta("Sdk().SetDnsLookupsShown(true);"),
		regexp.QuoteMeta("co_await dnsSheet_->Dialog().ShowAsync();"),
		regexp.QuoteMeta("dnsSheet_.reset();"),
		regexp.QuoteMeta("Sdk().SetDnsLookupsShown(false);"))
	feeds := functionBody(page, "void ConnectPage::WireDrawerFeeds(")
	quitRequireSequence(t, "the live lookups push",
		handlerSource(t, "ConnectPage.cpp", feeds, "sdk.SetDnsLookupsHandler("),
		regexp.QuoteMeta("queue.TryEnqueue("),
		regexp.QuoteMeta("if (page.dnsSheet_) page.dnsSheet_->SetLookups(lookups);"))

	editor := dnsEditorSource(t)
	quitRequireSequence(t, "DnsEditorSheet::Build", functionBody(editor, "void DnsEditorSheet::Build("),
		regexp.QuoteMeta("BuildFastDnsSection(body);"),
		regexp.QuoteMeta("BuildLookupsSection(body);"),
		regexp.QuoteMeta("dialog_.Content(MakeSheetScroll(root, body));"))
	provideRequire(t, "DnsEditorSheet::SetLookups", functionBody(editor, "void DnsEditorSheet::SetLookups("),
		"apprules::Reconcile(lookupsList_.Children(), want,")
	provideRequire(t, "DnsEditorSheet::BuildLookupRow",
		functionBody(editor, "StackPanel DnsEditorSheet::BuildLookupRow("),
		"dnspresets::Known(lookup.resultKey, dnspresets::kLookupResultKeys)",
		"lookup.result == urnet::DnsLookupResultBlocked",
		"lookup.result == urnet::DnsLookupResultFailed")
}
