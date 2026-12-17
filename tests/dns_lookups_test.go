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
		regexp.QuoteMeta("onDnsLookups_({}, 0);"))
	publish := functionBody(host, "void SdkHost::PublishDnsLookups(")
	quitRequireSequence(t, "SdkHost::PublishDnsLookups", publish,
		regexp.QuoteMeta("list = controller.getDnsLookups();"),
		regexp.QuoteMeta("for (auto it = list->rbegin(); it != list->rend(); ++it)"),
		regexp.QuoteMeta("if (generation != dnsLookupsGeneration_) return;"),
		regexp.QuoteMeta("changed = items != lastDnsLookups_ || pendingCount != lastDnsLookupsPendingCount_;"),
		regexp.QuoteMeta("if (changed && onDnsLookups_) onDnsLookups_(std::move(items), pendingCount);"))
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
		regexp.QuoteMeta("if (page.dnsSheet_) page.dnsSheet_->SetLookups(lookups, pendingCount);"))

	editor := dnsEditorSource(t)
	quitRequireSequence(t, "DnsEditorSheet::Build", functionBody(editor, "void DnsEditorSheet::Build("),
		regexp.QuoteMeta("BuildFastDnsSection(body);"),
		regexp.QuoteMeta("BuildLookupsSection(body);"),
		regexp.QuoteMeta("scroll_ = MakeSheetScroll(root, body);"))
	provideRequire(t, "DnsEditorSheet::SetLookups", functionBody(editor, "void DnsEditorSheet::SetLookups("),
		"apprules::Reconcile(lookupsList_.Children(), want,")
	provideRequire(t, "DnsEditorSheet::BuildLookupRow",
		functionBody(editor, "StackPanel DnsEditorSheet::BuildLookupRow("),
		"dnspresets::Known(lookup.resultKey, dnspresets::kLookupResultKeys)",
		"lookup.result == urnet::DnsLookupResultBlocked",
		"lookup.result == urnet::DnsLookupResultFailed")
}

// The lookups hold still while their title is scrolled out above the visible
// area, and the newer ones are counted in the contracts sheet's "N new" chip,
// whose tap scrolls back to the title (owner, 2026-12-03). The hold and the
// count are the sdk's (DnsLookupViewController SetAtTop and PendingCount): the
// sheet reports its top, which reaches the open controller and one opened
// later off the UI thread, and the count comes with the rows. The decision
// itself runs in section_at_top_test.go. Read with every comment blanked.
func TestDnsLookupsHoldStillAwayFromTheirTop(t *testing.T) {
	host := stripComments(readAppSource(t, "SdkHost.cpp"))
	report := functionBody(host, "void SdkHost::SetDnsLookupsAtTop(")
	quitRequireSequence(t, "SdkHost::SetDnsLookupsAtTop", report,
		regexp.QuoteMeta("if (dnsLookupsAtTop_.exchange(atTop) == atTop) return;"),
		regexp.QuoteMeta("dnsLookupsOpener_.Request();"))
	quitForbid(t, "SdkHost::SetDnsLookupsAtTop", report,
		"its caller is the UI thread, which never waits on mutex_", "scoped_lock", "setAtTop(")
	quitRequireSequence(t, "SdkHost::ApplyDnsLookupsShownOnWorker",
		functionBody(host, "void SdkHost::ApplyDnsLookupsShownOnWorker("),
		regexp.QuoteMeta("std::scoped_lock lock(mutex_);"),
		regexp.QuoteMeta("OpenDnsLookupsLocked();"),
		regexp.QuoteMeta("if (dnsLookupVc_) dnsLookupVc_->setAtTop(dnsLookupsAtTop_.load());"))
	// a controller opened under a sheet already away (the window hid and shows
	// again) is told before it seeds the list
	quitRequireSequence(t, "SdkHost::OpenDnsLookupsLocked",
		functionBody(host, "void SdkHost::OpenDnsLookupsLocked("),
		regexp.QuoteMeta("dnsLookupVc_ = controller;"),
		regexp.QuoteMeta("controller->setAtTop(dnsLookupsAtTop_.load());"),
		regexp.QuoteMeta("PublishDnsLookups(*controller, generation);"))
	quitRequireSequence(t, "SdkHost::CloseDnsLookupsLocked",
		functionBody(host, "void SdkHost::CloseDnsLookupsLocked("),
		regexp.QuoteMeta("cleared = !lastDnsLookups_.empty() || lastDnsLookupsPendingCount_ != 0;"),
		regexp.QuoteMeta("lastDnsLookupsPendingCount_ = 0;"))
	// the lookups and the top are told on different threads: the lock is taken
	// before the read and held past the push, so no older read is pushed last
	quitRequireSequence(t, "SdkHost::PublishDnsLookups",
		functionBody(host, "void SdkHost::PublishDnsLookups("),
		regexp.QuoteMeta("std::scoped_lock publishLock(dnsLookupsPublishMutex_);"),
		regexp.QuoteMeta("list = controller.getDnsLookups();"),
		regexp.QuoteMeta("pendingCount = controller.pendingCount();"),
		regexp.QuoteMeta("lastDnsLookupsPendingCount_ = pendingCount;"))
	provideRequire(t, "SdkHost.h", stripComments(readAppSource(t, "SdkHost.h")),
		"std::atomic<bool> dnsLookupsAtTop_{true};", "std::mutex dnsLookupsPublishMutex_;")

	editor := dnsEditorSource(t)
	quitRequireSequence(t, "DnsEditorSheet::Build", functionBody(editor, "void DnsEditorSheet::Build("),
		regexp.QuoteMeta("scroll_ = MakeSheetScroll(root, body);"),
		regexp.QuoteMeta("lookupsChip_ = MakeNewItemsChip(lookupsChipText_);"),
		regexp.QuoteMeta("scroll_.ViewChanged("),
		regexp.QuoteMeta("self->OnScrollViewChanged(!args.IsIntermediate());"),
		regexp.QuoteMeta("body.SizeChanged("),
		regexp.QuoteMeta("self->UpdateLookupsAtTop();"),
		regexp.QuoteMeta("lookupsChip_.Click("),
		regexp.QuoteMeta("self->ScrollToLookups();"),
		regexp.QuoteMeta("overlay.Children().Append(scroll_);"),
		regexp.QuoteMeta("overlay.Children().Append(lookupsChip_);"),
		regexp.QuoteMeta("dialog_.Content(overlay);"),
		regexp.QuoteMeta("sdk_.SetDnsLookupsAtTop(lookupsAtTop_);"))
	quitRequireSequence(t, "DnsEditorSheet::BuildLookupsSection",
		functionBody(editor, "void DnsEditorSheet::BuildLookupsSection("),
		regexp.QuoteMeta(`lookupsTitle_ = SectionHeader(Loc("dns_lookups_title"));`),
		regexp.QuoteMeta("parent.Children().Append(lookupsTitle_);"))
	quitRequireSequence(t, "DnsEditorSheet::SetLookups",
		functionBody(editor, "void DnsEditorSheet::SetLookups("),
		regexp.QuoteMeta("lookupsPendingCount_ = pendingCount;"),
		regexp.QuoteMeta("UpdateLookupsChip();"))
	// the title's place in the scrolled content, so it needs no scroll to be read
	provideRequire(t, "DnsEditorSheet::LookupsTop", functionBody(editor, "DnsEditorSheet::LookupsTop("),
		"lookupsTitle_.TransformToVisual(scroll_.Content().as<UIElement>())", "return std::nullopt;")
	quitRequireSequence(t, "DnsEditorSheet::UpdateLookupsAtTop",
		functionBody(editor, "void DnsEditorSheet::UpdateLookupsAtTop("),
		regexp.QuoteMeta("if (scrollingToLookups_) return;"),
		regexp.QuoteMeta("if (!top) return;"),
		regexp.QuoteMeta("SectionAtTop(*top, lookupsTitle_.ActualHeight(), scroll_.VerticalOffset());"),
		regexp.QuoteMeta("if (atTop == lookupsAtTop_) return;"),
		regexp.QuoteMeta("sdk_.SetDnsLookupsAtTop(atTop);"),
		regexp.QuoteMeta("UpdateLookupsChip();"))
	provideRequire(t, "DnsEditorSheet::UpdateLookupsChip",
		functionBody(editor, "void DnsEditorSheet::UpdateLookupsChip("),
		"SetNewItemsChip(lookupsChip_, lookupsChipText_, lookupsAtTop_ ? 0 : lookupsPendingCount_);")
	// the tap: every lookup first, then the title to the top of the visible area;
	// the reports stay quiet until that scroll comes to rest
	quitRequireSequence(t, "DnsEditorSheet::ScrollToLookups",
		functionBody(editor, "void DnsEditorSheet::ScrollToLookups("),
		regexp.QuoteMeta("sdk_.SetDnsLookupsAtTop(true);"),
		regexp.QuoteMeta("UpdateLookupsChip();"),
		regexp.QuoteMeta("scrollingToLookups_ = true;"),
		`scroll_\.ChangeView\(nullptr, winrt::Windows::Foundation::IReference<double>\{\*top\}, nullptr\)`,
		regexp.QuoteMeta("scrollingToLookups_ = false;"))
	provideRequire(t, "DnsEditorSheet::OnScrollViewChanged",
		functionBody(editor, "void DnsEditorSheet::OnScrollViewChanged("),
		"if (settled) scrollingToLookups_ = false;", "UpdateLookupsAtTop();")

	// one chip for both sheets, named for a screen reader
	sheets := stripComments(readAppSource(t, "StatsSheets.cpp"))
	provideRequire(t, "StatsSheets.cpp", sheets, "chip_ = MakeNewItemsChip(chipText_);",
		"SetNewItemsChip(chip_, chipText_, atTop_ ? 0 : pending);")
	quitRequireSequence(t, "SetNewItemsChip", functionBody(sheets, "void SetNewItemsChip("),
		regexp.QuoteMeta(`const hstring label{Plural("new_items_count", count)};`),
		regexp.QuoteMeta("Automation::AutomationProperties::SetName(chip, label);"))
}
