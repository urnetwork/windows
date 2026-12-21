// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"strings"
	"testing"
)

// "Reset extenders" on Windows (connect EXTENDER.md E7): the Account page's
// extenders pane resets the app's own network space and hands the reset's id
// to the service (reset_extenders), which resets the space its session's
// device and its provider-only device run in; a service busy with a tunnel
// operation is sent the same reset once more when that operation ends. The
// pure parts run in app/tools/reset-extenders-tests.cpp against the production
// sources; the pane, SdkHost, ServiceClient and the service need Windows (and
// the app WinRT), so what they must keep doing is read off their sources, with
// comments stripped so prose cannot satisfy a contract.

// The innermost brace block of code around `at`, from its `{` through its
// matching `}`. String literals are blanked first, so a brace in a log format
// is not read as code; the sources read here put no brace in a character
// literal.
func enclosingBlock(t *testing.T, where, code string, at int) string {
	t.Helper()
	blanked := []byte(code)
	for i := 0; i < len(blanked); i++ {
		if blanked[i] != '"' {
			continue
		}
		for i++; i < len(blanked) && blanked[i] != '"' && blanked[i] != '\n'; i++ {
			if blanked[i] == '\\' && i+1 < len(blanked) {
				blanked[i] = ' '
				i++
			}
			blanked[i] = ' '
		}
	}
	start := -1
	for i, depth := at, 0; i >= 0 && start < 0; i-- {
		switch blanked[i] {
		case '}':
			depth++
		case '{':
			if depth == 0 {
				start = i
			} else {
				depth--
			}
		}
	}
	if start < 0 {
		t.Fatalf("%s: no block encloses offset %d; update this contract", where, at)
	}
	for i, depth := start, 0; i < len(blanked); i++ {
		switch blanked[i] {
		case '{':
			depth++
		case '}':
			depth--
			if depth == 0 {
				return code[start : i+1]
			}
		}
	}
	t.Fatalf("%s: the block at offset %d does not close; update this contract", where, start)
	return ""
}

// The block of `text` that holds the lock `lock` declares; fatal when the
// lock is missing.
func lockBlock(t *testing.T, where, text, lock string) string {
	t.Helper()
	at := strings.Index(text, lock)
	if at < 0 {
		t.Fatalf("%s no longer takes %q; update this contract", where, lock)
	}
	return enclosingBlock(t, where, text, at)
}

// The service answers the verb on the one control pipe and resets the space
// the manager holds for the request's key -- the one object the session's
// device and the provider-only device run in -- looking it up under the
// session lock in budget and resetting it with the lock released.
func TestResetExtendersServiceWiring(t *testing.T) {
	controller := StripComments(ReadServiceSource(t, "TunnelController.h"))
	ProvideRequire(t, "TunnelController.h", controller,
		"ExtenderResetResult ResetExtenders(const proto::ResetExtenders& request);")

	server := StripComments(ReadServiceSource(t, "ControlServer.cpp"))
	// the one pipe's handler, so the pipe's access rule (kPipeSddl) is the verb's
	start := DefinitionBody(t, "ControlServer.cpp", server, "bool ControlServer::Start()")
	ProvideRequire(t, "ControlServer::Start", start, "return Handle(req);")
	handle := DefinitionBody(t, "ControlServer.cpp", server, "nlohmann::json ControlServer::Handle(")
	branch := sourceBetween(t, "ControlServer::Handle", handle,
		"type == proto::msg::kResetExtenders", "} else {")
	ProvideRequireOrder(t, "the reset_extenders branch", branch,
		"request.get<proto::ResetExtenders>()",
		"const TunnelController::ExtenderResetResult result = tunnel_.ResetExtenders(req);")
	ProvideRequire(t, "the reset_extenders branch", branch, "reply.ok = result.ok;",
		"reply.reset = result.reset;", "reply.error = result.error;")
	// a busy refusal says so, and the app sends the reset again (ExtenderReset.h)
	ProvideRequire(t, "the reset_extenders branch", branch, "reply.reset_busy = result.busy;")
	// the tunnel's status does not move
	requireNone(t, "the reset_extenders branch", branch, "PushState()")

	source := tunnelControllerSource(t)
	reset := DefinitionBody(t, "TunnelController.cpp", source,
		"TunnelController::ExtenderResetResult TunnelController::ResetExtenders(")
	ProvideRequire(t, "TunnelController::ResetExtenders", reset,
		"proto::SpaceKeyOf<urnet::NetworkSpaceKey>(request)",
		"request.host_name", "request.env_name")
	locked := lockBlock(t, "TunnelController::ResetExtenders", reset,
		"std::unique_lock<std::timed_mutex> lock(mutex_, std::defer_lock);")
	// a wedged bring-up refuses it in budget rather than holding the pipe
	ProvideRequireOrder(t, "the session lock's block", locked,
		"lock.try_lock_for(kStopLockBudget)", "spaceManager_->getNetworkSpace(key)")
	refused := sourceBetween(t, "the session lock's block", locked,
		"lock.try_lock_for(kStopLockBudget)", "LogWarn(")
	ProvideRequire(t, "the refusal", refused, "result.busy = true;",
		"result.error = \"a tunnel operation is in progress\";")
	ProvideRequire(t, "the session lock's block", locked,
		"if (spaceManager_) space = spaceManager_->getNetworkSpace(key);")
	// the reset joins the space's extender network client: never under the lock
	requireNone(t, "the session lock's block", locked, "applyExtenderReset")
	ProvideRequireOrder(t, "TunnelController::ResetExtenders", reset, locked,
		"result.reset = space.applyExtenderReset(request.extender_reset_id);")
	ProvideRequireOrder(t, "TunnelController::ResetExtenders", reset, "if (space) {",
		"result.reset = space.applyExtenderReset(request.extender_reset_id);")
	// only a lock that was not free is busy (the refusal above): a failed
	// lookup or reset is not, and is not sent again
	if count := strings.Count(reset, "result.busy = true;"); count != 1 {
		t.Errorf("TunnelController::ResetExtenders sets busy %d times; only the lock's refusal may", count)
	}
	// one call through the manager's space covers both devices; a reset of one
	// device's slot would miss the other
	requireNone(t, "TunnelController::ResetExtenders", reset, "networkSpace_", "providerSpace_")
}

// The app resets its own space under the host's lock, then hands the id to
// the service outside it, and the pane confirms, resets off the UI thread and
// reloads the form before it says so.
func TestResetExtendersAppWiring(t *testing.T) {
	clientHeader := StripComments(ReadAppSource(t, "ServiceClient.h"))
	ProvideRequire(t, "ServiceClient.h", clientHeader,
		"extenderreset::ServiceAnswer ResetExtenders(const proto::ResetExtenders& request,")
	client := StripComments(ReadAppSource(t, "ServiceClient.cpp"))
	send := DefinitionBody(t, "ServiceClient.cpp", client,
		"extenderreset::ServiceAnswer ServiceClient::ResetExtenders(")
	ProvideRequire(t, "ServiceClient::ResetExtenders", send,
		"nlohmann::json body = request;", "proto::msg::kResetExtenders")
	answered := sourceBetween(t, "ServiceClient::ResetExtenders", send, "if (r.ok) {", "}")
	ProvideRequire(t, "an answered reset", answered, "*reset = r.reset;",
		"return extenderreset::ServiceAnswer::Taken;")
	ProvideRequire(t, "ServiceClient::ResetExtenders", send,
		"return r.reset_busy ? extenderreset::ServiceAnswer::Busy")

	hostHeader := StripComments(ReadAppSource(t, "SdkHost.h"))
	ProvideRequire(t, "SdkHost.h", hostHeader, "bool ResetExtenders();")
	host := DefinitionBody(t, "SdkHost.cpp", SdkHostSource(t), "bool SdkHost::ResetExtenders()")
	locked := lockBlock(t, "SdkHost::ResetExtenders", host, "std::scoped_lock lock(mutex_);")
	ProvideRequireOrder(t, "SdkHost::ResetExtenders under mutex_", locked,
		"const std::string resetId = networkSpace_->resetExtenders();",
		"request = proto::ResetExtendersRequestFor(networkSpace_->getKey(), resetId);")
	// the pipe serializes calls, and this one can wait behind a start_tunnel
	requireNone(t, "SdkHost::ResetExtenders under mutex_", locked, "service_.")
	ProvideRequireOrder(t, "SdkHost::ResetExtenders", host, locked, "service_.IsConnected()")
	ProvideRequireOrder(t, "SdkHost::ResetExtenders", host, "service_.IsConnected()",
		"service_.ResetExtenders(*request, &reset, &error)")
	// the verb covers the provider-only device in place, and the device rpc is
	// not the path: no rebuild, no detour through the session's device
	requireNone(t, "SdkHost::ResetExtenders", host, "RequestProviderReconcile", "extenderVc_",
		"device_")

	pageHeader := StripComments(ReadAppSource(t, "AccountPage.h"))
	ProvideRequire(t, "AccountPage.h", pageHeader, "winrt::fire_and_forget ConfirmResetExtenders();",
		"winrt::fire_and_forget ResetExtenders();", "resetExtendersButton_{nullptr};")
	page := StripComments(ReadAppSource(t, "AccountPage.cpp"))
	build := DefinitionBody(t, "AccountPage.cpp", page, "void AccountPage::BuildExtenderPane()")
	ProvideRequireOrder(t, "BuildExtenderPane", build, "action(host, \"import_extenders\",",
		"resetExtendersButton_ = action(host, \"reset_extenders\",")
	ProvideRequire(t, "BuildExtenderPane", build,
		"resetExtendersButton_.Click([this](auto const&, auto const&) { ConfirmResetExtenders(); });")

	form := DefinitionBody(t, "AccountPage.cpp", page, "void AccountPage::ApplyExtenderForm(")
	ProvideRequire(t, "ApplyExtenderForm", form, "resetExtendersButton_.IsEnabled(",
		"ExtenderResetEnabled(state != FieldState::NoSession, savingExtender_)")

	confirm := DefinitionBody(t, "AccountPage.cpp", page,
		"winrt::fire_and_forget AccountPage::ConfirmResetExtenders()")
	ProvideRequire(t, "ConfirmResetExtenders", confirm,
		"if (savingExtender_ || w_.sheetOpen()) co_return;",
		"rows::MakeSheet(self->Content().XamlRoot(), Loc(\"reset_extenders\"))",
		"dialog.PrimaryButtonText(Loc(\"reset_extenders\"));",
		"dialog.CloseButtonText(Loc(\"cancel\"));",
		"body.Text(Loc(\"reset_extenders_confirm\"));")
	// Enter must not reset
	ProvideRequire(t, "ConfirmResetExtenders", confirm,
		"dialog.DefaultButton(ContentDialogButton::Close);")
	ProvideRequireOrder(t, "ConfirmResetExtenders", confirm,
		"confirmed = co_await dialog.ShowAsync() == ContentDialogResult::Primary;",
		"if (confirmed) ResetExtenders();")
	ProvideRequireOrder(t, "ConfirmResetExtenders", confirm, "w_.SetSheetOpen(false);",
		"if (confirmed) ResetExtenders();")

	reset := DefinitionBody(t, "AccountPage.cpp", page,
		"winrt::fire_and_forget AccountPage::ResetExtenders()")
	ProvideRequireOrder(t, "AccountPage::ResetExtenders", reset, "if (savingExtender_) co_return;",
		"savingExtender_ = true;")
	ProvideRequireOrder(t, "AccountPage::ResetExtenders", reset, "savingExtender_ = true;",
		"co_await winrt::resume_background();")
	ProvideRequireOrder(t, "AccountPage::ResetExtenders", reset,
		"co_await winrt::resume_background();", "const bool reset = sdk->ResetExtenders();")
	ProvideRequireOrder(t, "AccountPage::ResetExtenders", reset,
		"const bool reset = sdk->ResetExtenders();", "reading = ReadExtenderForm(*controller);")
	done := sourceBetween(t, "AccountPage::ResetExtenders", reset, "queue.TryEnqueue(", "")
	ProvideRequireOrder(t, "the reset's completion", done, "page.savingExtender_ = false;",
		"page.ApplyExtenderForm(")
	// the form writes the status line itself, so the verdict goes after it
	ProvideRequireOrder(t, "the reset's completion", done, "page.ApplyExtenderForm(",
		"Loc(\"extenders_reset_done\")")

	// a load and the reload after a reset read the form one way
	load := DefinitionBody(t, "AccountPage.cpp", page,
		"winrt::fire_and_forget AccountPage::LoadExtenderSettings()")
	ProvideRequire(t, "LoadExtenderSettings", load, "ReadExtenderForm(*controller)")
	read := DefinitionBody(t, "AccountPage.cpp", page, "ExtenderFormReading ReadExtenderForm(")
	ProvideRequire(t, "ReadExtenderForm", read, "ExtenderSettingsViewOf(*settings)",
		"ExtenderSettingsFormFor(view)", "controller.getPrivateExtender()")
}

// A reset the service refused as busy goes again once (Common/ExtenderReset.h):
// the press records the service's answer outside the host's lock, the first
// pushed status that ends the operation makes it due on the pipe's reader
// thread without a pipe call there, and the provider-only worker sends it once
// more outside mutex_, logging the answer and owing nothing again. It lives
// in memory only, so an app that exits first drops it.
func TestResetExtendersResendWiring(t *testing.T) {
	common := readCommonSource(t, "Common.vcxproj")
	ProvideRequire(t, "Common.vcxproj", common, `<ClInclude Include="ExtenderReset.h" />`)
	owed := StripComments(readCommonSource(t, "ExtenderReset.h"))
	requireNone(t, "ExtenderReset.h", owed, "fstream", "filesystem", "Marker")

	hostHeader := StripComments(ReadAppSource(t, "SdkHost.h"))
	ProvideRequire(t, "SdkHost.h", hostHeader,
		"void QueueExtenderResetResend(proto::ResetExtenders request);",
		"void ResendExtenderReset(const proto::ResetExtenders& request);",
		"std::optional<proto::ResetExtenders> extenderResetResend_;",
		"extenderreset::Owed owedExtenderReset_;")

	source := SdkHostSource(t)
	host := DefinitionBody(t, "SdkHost.cpp", source, "bool SdkHost::ResetExtenders()")
	locked := lockBlock(t, "SdkHost::ResetExtenders", host, "std::scoped_lock lock(mutex_);")
	requireNone(t, "SdkHost::ResetExtenders under mutex_", locked, "owedExtenderReset_")
	ProvideRequireOrder(t, "SdkHost::ResetExtenders", host,
		"const extenderreset::ServiceAnswer answer = service_.ResetExtenders(*request, &reset, &error);",
		"owedExtenderReset_.Answered(*request, answer);")
	// a press the service cannot hear owes nothing, an older owed reset included
	unreachable := sourceBetween(t, "SdkHost::ResetExtenders", host, "if (!service_.IsConnected()) {",
		"return true;")
	ProvideRequire(t, "the unreachable service", unreachable,
		"owedExtenderReset_.Answered(*request, extenderreset::ServiceAnswer::NotTaken);")

	pushed := handlerSource(t, "SdkHost.cpp", source,
		"service_.SetStateHandler([this](const proto::TunnelStatus& st) {")
	ProvideRequireOrder(t, "the state handler", pushed, "owedExtenderReset_.TakeDue(st.state)",
		"QueueExtenderResetResend(std::move(*due));")
	// the reader thread must stay free to read the answer
	requireNone(t, "the state handler", pushed, "service_.ResetExtenders", "ResendExtenderReset(")

	queue := DefinitionBody(t, "SdkHost.cpp", source,
		"void SdkHost::QueueExtenderResetResend(proto::ResetExtenders request)")
	ProvideRequire(t, "QueueExtenderResetResend", queue, "std::scoped_lock lock(providerOnlyMutex_);",
		"extenderResetResend_ = std::move(request);", "providerOnlyKick_ = true;",
		"providerOnlyCv_.notify_all();")

	loop := DefinitionBody(t, "SdkHost.cpp", source, "void SdkHost::ProviderOnlyStatsLoop()")
	ProvideRequireOrder(t, "ProviderOnlyStatsLoop", loop, "std::unique_lock lock(providerOnlyMutex_);",
		"extenderReset = std::exchange(extenderResetResend_, std::nullopt);")
	ProvideRequireOrder(t, "ProviderOnlyStatsLoop", loop,
		"if (extenderReset) ResendExtenderReset(*extenderReset);", "service_.GetProviderStats(stats)")
	ProvideRequireOrder(t, "ProviderOnlyStatsLoop", loop,
		"if (extenderReset) ResendExtenderReset(*extenderReset);", "std::scoped_lock lock(mutex_);")

	resend := DefinitionBody(t, "SdkHost.cpp", source,
		"void SdkHost::ResendExtenderReset(const proto::ResetExtenders& request)")
	ProvideRequireOrder(t, "ResendExtenderReset", resend, "if (!service_.IsConnected()) {",
		"service_.ResetExtenders(request, &reset, &error)")
	// once: its answer is never owed again, and it takes no host lock
	requireNone(t, "ResendExtenderReset", resend, "owedExtenderReset_", "lock(mutex_)")
}
