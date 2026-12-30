// The main things on their own screens (owner decision 1724): the person's press makes
// the row's call of the sdk, and what comes back, a refusal too, is shown. The screens
// are WinUI and can't run here, so each definition that presses or shows is read.
//
// SPDX-License-Identifier: MPL-2.0
package tests

import (
	"strings"
	"testing"
)

// One definition of a screen, by its first line, and what stands in it in this order.
type screenPart struct {
	file, signature string
	member          bool
	needles         []string
}

type screenRow struct {
	row   string
	parts []screenPart
}

func checkScreenRows(t *testing.T, rows []screenRow) {
	for _, row := range rows {
		t.Run(row.row, func(t *testing.T) {
			for _, part := range row.parts {
				source := StripComments(ReadAppSource(t, "Sidecar/"+part.file))
				var body string
				if part.member {
					body = MemberBody(t, part.file, source, part.signature)
				} else {
					body = DefinitionBody(t, part.file, source, part.signature)
				}
				body = strings.ReplaceAll(part.signature+"\n"+body, "\r", "")
				if len(part.needles) == 1 {
					ProvideRequire(t, part.signature, body, part.needles[0])
				} else {
					ProvideRequireOrder(t, part.signature, body, part.needles...)
				}
			}
		})
	}
}

func TestScreenOfSettingUp(t *testing.T) {
	checkScreenRows(t, []screenRow{
		{"start-community", []screenPart{
			{`Areas/Account/SetUpScreen.cpp`, `void AddIntro(std::vector<kit::Item>& items, settings::Asked& asked, std::vector<kit::Action>& foot) {`, true, []string{`Loc("set_up_action")`, `c.setUp();`}},
			{`Areas/Account/SetUpScreen.cpp`, `void AddError(std::vector<kit::Item>& items) const {`, true, []string{`AddSaid(items, "error"`, `SetUpErrorWords(now.error_id)`, `kit::Tone::Danger`}},
		}},
		{"start-pro", []screenPart{
			{`Areas/Account/SetUpScreen.cpp`, `void AddIntro(std::vector<kit::Item>& items, settings::Asked& asked, std::vector<kit::Action>& foot) {`, true, []string{`Loc("set_up_action")`, `c.setUp();`}},
			{`Areas/Account/SetUpScreen.cpp`, `void AddError(std::vector<kit::Item>& items) const {`, true, []string{`AddSaid(items, "error"`, `SetUpErrorWords(now.error_id)`, `kit::Tone::Danger`}},
		}},
		{"words", []screenPart{
			{`Areas/Account/SetUpScreen.cpp`, `void AskWords() {`, true, []string{`c.words();`}},
			{`Areas/Account/SetUpScreen.cpp`, `void AddWords(std::vector<kit::Item>& items, settings::Asked& asked, std::vector<kit::Action>& foot) {`, true, []string{`Loc("set_up_words")`, `Loc("set_up_wrote_down")`, `c.wroteDown();`}},
			{`Areas/Account/SetUpScreen.cpp`, `void AddError(std::vector<kit::Item>& items) const {`, true, []string{`AddSaid(items, "error"`, `SetUpErrorWords(now.error_id)`, `kit::Tone::Danger`}},
		}},
		{"restart", []screenPart{
			{`Areas/Account/SetUpScreen.cpp`, `explicit SetUpScreen(const ScreenContext& context)`, true, []string{`sidecar.openSetUpViewController(api)`}},
			{`Areas/Account/SetUpScreen.cpp`, `void AddWords(std::vector<kit::Item>& items, settings::Asked& asked, std::vector<kit::Action>& foot) {`, true, []string{`Loc("set_up_wrote_down")`, `c.wroteDown();`}},
		}},
		{"words-back", []screenPart{
			{`Areas/Account/SetUpScreen.cpp`, `void AddCode(std::vector<kit::Item>& items, std::vector<kit::Action>& foot) {`, true, []string{`Loc("recovery_code_use")`}},
			{`Areas/Account/SetUpScreen.cpp`, `void AddCode(std::vector<kit::Item>& items, std::vector<kit::Action>& foot) {`, true, []string{`Loc("continue_txt"), .run = [this] { Enter(); }`}},
			{`Areas/Account/SetUpScreen.cpp`, `void Enter() {`, true, []string{`c.enterCode(`}},
			{`Areas/Account/SetUpScreen.cpp`, `void AddCode(std::vector<kit::Item>& items, std::vector<kit::Action>& foot) {`, true, []string{`const hstring error = EntryErrorWords(now);`, `AddSaid(items, "error", error, kit::Tone::Danger);`}},
		}},
		{"unlock", []screenPart{
			{`Shell/Unlock.cpp`, `void UnlockAsk::Add(std::vector<kit::Item>& items, const DaemonView& daemon) {`, false, []string{`Loc("ur_unlock")`, `Unlock();`, `AddSaid(items, "unlock-error", error, kit::Tone::Danger);`}},
			{`Shell/Unlock.cpp`, `void UnlockAsk::Unlock() {`, false, []string{`unlock_(passNeeded_`}},
			{`Shell/Screen.cpp`, `void Screen::ShowHostState() {`, false, []string{`std::make_shared<UnlockAsk>`, `host->Unlock(std::move(pass));`}},
		}},
		{"keys-lost", []screenPart{
			{`Areas/Account/LostKeysScreen.cpp`, `void OpenWithCode() {`, true, []string{`c.unlock(words->data()`}},
			{`Areas/Account/LostKeysScreen.cpp`, `void OpenWithPass() {`, true, []string{`c.unlockWithPass(`}},
			{`Areas/Account/LostKeysScreen.cpp`, `void AskToStart() {`, true, []string{`Loc("lost_keys_start_title")`, `c.startNew();`}},
			{`Areas/Account/LostKeysScreen.cpp`, `void AddStart(std::vector<kit::Item>& items) {`, true, []string{`StartErrorWords(now.start_error_id)`, `kit::Tone::Danger`}},
			{`Areas/Account/LostKeysScreen.cpp`, `void AddField(std::vector<kit::Item>& items, const std::string& key, SecretField& field, const hstring& label,`, true, []string{`KeyOpenErrorWords(errorId, wordPosition)`}},
		}},
		{"sign-out", []screenPart{
			{`Shell/SignOutAsk.cpp`, `void SignOutAsk::Draw(const Snapshot& now) {`, false, []string{`account::SignOutSheet(now`, `act(&Controller::signOut)`}},
			{`Areas/Account/SignOutQuestion.cpp`, `void AddAsk(SheetParts& parts, const Snapshot& now, const SignOutActs& acts) {`, false, []string{`Loc("sign_out")`, `acts.signOut`}},
			{`Areas/Account/SignOutQuestion.cpp`, `void AddFailed(SheetParts& parts, const Snapshot& now, const SignOutActs& acts) {`, false, []string{`const std::string& error = now.error_id;`, `urnet::SidecarSignOutOffline`}},
		}},
		{"restore", []screenPart{
			{`Areas/Account/RestoreScreen.cpp`, `void ChooseFolder() {`, true, []string{`c.check(path);`}},
			{`Areas/Account/RestoreScreen.cpp`, `void Restore() {`, true, []string{`c.restore(words)`}},
			{`Areas/Account/RestoreScreen.cpp`, `void GoOn() {`, true, []string{`c.goOn(words)`}},
			{`Areas/Account/RestoreScreen.cpp`, `hstring ErrorSaid() const {`, true, []string{`return ErrorWords(shown_->error_id);`}},
		}},
	})
}

func TestScreenOfOnesDevices(t *testing.T) {
	checkScreenRows(t, []screenRow{
		{"who-reads", []screenPart{
			{`Areas/Settings/DisclosuresScreen.cpp`, `kit::Row RowOf(const Service& service) {`, true, []string{`c.open(key);`}},
			{`Areas/Settings/DisclosuresScreen.cpp`, `void Acknowledge(int64_t version) {`, true, []string{`c.acknowledge(version);`}},
			{`Areas/Settings/DisclosuresScreen.cpp`, `hstring Notice(const std::string& id) {`, false, []string{`urnet::SidecarDisclosuresNoticeRefused`, `Loc("disclosures_refused")`}},
			{`Areas/Settings/DisclosuresScreen.cpp`, `void AddNotice(std::vector<kit::Item>& items, const Snapshot* snapshot) {`, true, []string{`MessageItem("notice", notice`, `c.dismissNotice();`}},
		}},
		{"device-in", []screenPart{
			{`Areas/Settings/OtherDevicesScreen.cpp`, `kit::Row RowOf(const Device& device) {`, true, []string{`c.choose(key);`}},
			{`Areas/Settings/OtherDevicesScreen.cpp`, `void ShowReason() {`, true, []string{`c.answer(id);`}},
			{`Areas/Settings/OtherDevicesScreen.cpp`, `void AddWaiting(std::vector<kit::Item>& head) {`, true, []string{`MessageItem("waiting-error"`, `WaitingErrorWords(waiting_->error_id)`}},
		}},
		{"device-remove", []screenPart{
			{`Areas/Settings/OtherDevicesScreen.cpp`, `void AskRevoke(int64_t version) {`, true, []string{`.action = {.label = Loc("agent_prefs_revoke")`, `c.revoke(version);`}},
			{`Areas/Settings/OtherDevicesScreen.cpp`, `void ShowReason() {`, true, []string{`Loc("retry")`, `c.previewAgain();`}},
		}},
	})
}

func TestScreenOfMail(t *testing.T) {
	checkScreenRows(t, []screenRow{
		{"mail-on", []screenPart{
			{`Areas/Burner/RecordsScreen.cpp`, `void AskToTurnOn() {`, true, []string{`Loc("burner_records_enable")`, `mail.turnOnMail();`}},
			{`Areas/Burner/RecordsScreen.cpp`, `hstring ActText(const RecordsSnapshot& now) {`, false, []string{`RecordsRefusalKey(errorId`}},
		}},
		{"mail-address", []screenPart{
			{`Areas/Burner/HomeScreen.cpp`, `void Create() {`, true, []string{`home.createAddress();`}},
			{`Areas/Burner/HomeScreen.cpp`, `kit::Action NewInboxAction(const urnet::SidecarNewInbox& inbox) {`, true, []string{`home.createInbox();`}},
			{`Areas/Burner/InboxEdit.cpp`, `void InboxEditSheet::DrawFields() {`, false, []string{`Loc("save")`, `edit.save();`}},
			{`Areas/Burner/HomeScreen.cpp`, `void AddInboxes(std::vector<kit::Item>& items) {`, true, []string{`AddFailed(items, "inboxes-failed", held_.inboxes_error_id);`}},
			{`Areas/Burner/HomeScreen.cpp`, `void AddFailed(std::vector<kit::Item>& items, const std::string& key, const std::string& errorId) {`, true, []string{`Loc("load_failed")`, `Loc("retry")`}},
		}},
		{"mail-read", []screenPart{
			{`Areas/Burner/MailListScreen.cpp`, `MailListScreen(const ScreenContext& context, SharedPtr shared)`, true, []string{`place::kMessage`}},
			{`Areas/Burner/MailListScreen.cpp`, `static ReadWords WordsFor(const MailSnapshot& now) {`, true, []string{`words.failed = Localized("load_failed");`}},
			{`Areas/Burner/MessageScreen.cpp`, `void Draw(const MailSnapshot* snapshot) override {`, true, []string{`words.failed = Localized("load_failed");`}},
		}},
		{"mail-search", []screenPart{
			{`Areas/Burner/SearchScreen.cpp`, `void Connect() {`, true, []string{`search.setText(text);`}},
			{`Areas/Burner/SearchScreen.cpp`, `void AddAsks(std::vector<kit::Item>& items) {`, true, []string{`!held_.error_id.empty()`, `Loc("burner_search_unavailable")`}},
		}},
		{"mail-send", []screenPart{
			{`Areas/Burner/ComposeScreen.cpp`, `void DrawFoot() {`, true, []string{`Loc(held_.waiting || held_.maybe_sent ? "burner_send_again" : "burner_send")`, `compose.send();`}},
			{`Areas/Burner/ComposeScreen.cpp`, `void AddRefused(std::vector<kit::Item>& told) {`, true, []string{`Loc("burner_not_sent")`, `SendRefusalText(held_.error_id)`}},
		}},
		{"mail-block", []screenPart{
			{`Areas/Burner/CleanupScreen.cpp`, `std::vector<kit::Action> CardActions(const Card& card) {`, true, []string{`cleanup.blockSender(key);`}},
			{`Areas/Burner/CleanupScreen.cpp`, `void AddCard(std::vector<kit::Item>& items, const Card& card) {`, true, []string{`held_.failed_key == card.key`}},
			{`Areas/Burner/BlockedScreen.cpp`, `void DrawDecision() {`, true, []string{`.label = Loc("burner_cleanup_unblock")`, `mail.unblock(key);`}},
			{`Areas/Burner/BlockedScreen.cpp`, `void Draw(const BlockedSnapshot* snapshot) override {`, true, []string{`words.failed = Localized("load_failed");`}},
		}},
	})
}

func TestScreenOfTheBot(t *testing.T) {
	checkScreenRows(t, []screenRow{
		{"bot-run", []screenPart{
			{`Areas/Bot/RunScreen.cpp`, `RunScreen(const ScreenContext& context, std::shared_ptr<RunLink> link)`, true, []string{`c.send(); }); }`}},
			{`Areas/Bot/RunScreen.cpp`, `void StopTurn() {`, true, []string{`c.stopTurn();`}},
			{`Areas/Bot/RunScreen.cpp`, `void DrawFoot() {`, true, []string{`c.goOn(words);`}},
			{`Areas/Bot/RunActs.cpp`, `void AddRunActFailed(std::vector<kit::Item>& items, const RunActs& acts) {`, false, []string{`RunActFailedKey(acts->failed, acts->failed_id)`}},
			{`Areas/Bot/RunScreen.cpp`, `void DrawFoot() {`, true, []string{`AddRunActFailed(items, acts);`}},
		}},
		{"bot-question", []screenPart{
			{`Areas/Bot/RunCards.cpp`, `WaitingCard QuestionCard(const urnet::SidecarRunQuestion& question, const RunCardActs& acts, TypedFields& fields) {`, false, []string{`c.choose(key, part, option, chosen);`}},
			{`Areas/Bot/RunCards.cpp`, `WaitingCard QuestionCard(const urnet::SidecarRunQuestion& question, const RunCardActs& acts, TypedFields& fields) {`, false, []string{`c.send(key);`}},
			{`Areas/Bot/RunActs.cpp`, `void AddRunActFailed(std::vector<kit::Item>& items, const RunActs& acts) {`, false, []string{`RunActFailedKey(acts->failed, acts->failed_id)`}},
			{`Areas/Bot/RunScreen.cpp`, `void DrawFoot() {`, true, []string{`AddRunActFailed(items, acts);`}},
		}},
		{"bot-approve", []screenPart{
			{`Areas/Bot/RunCards.cpp`, `WaitingCard ApprovalCard(const urnet::SidecarAgentApproval& approval, const RunCardActs& acts) {`, false, []string{`c.decide(id, version, decision);`}},
			{`Areas/Bot/RunActs.cpp`, `void AddRunActFailed(std::vector<kit::Item>& items, const RunActs& acts) {`, false, []string{`RunActFailedKey(acts->failed, acts->failed_id)`}},
			{`Areas/Bot/RunScreen.cpp`, `void DrawFoot() {`, true, []string{`AddRunActFailed(items, acts);`}},
		}},
		{"bot-search", []screenPart{
			{`Areas/Bot/RunCards.cpp`, `WaitingCard RequestCard(const urnet::SidecarRunRequest& request, const RunCardActs& acts, TypedFields& fields) {`, false, []string{`urnet::SidecarRunRequestDisclosure`, `Loc("bot_run_read_notice")`, `acts.disclosure`}},
			{`Areas/Bot/RunScreen.cpp`, `hstring DisclosureWords(const std::string& id) {`, true, []string{`c.readDisclosure(id);`}},
			{`Areas/Bot/RunActs.cpp`, `void AddRunActFailed(std::vector<kit::Item>& items, const RunActs& acts) {`, false, []string{`RunActFailedKey(acts->failed, acts->failed_id)`}},
			{`Areas/Bot/RunScreen.cpp`, `void DrawFoot() {`, true, []string{`AddRunActFailed(items, acts);`}},
		}},
		{"bot-attached", []screenPart{
			{`Areas/Bot/AttachedScreen.cpp`, `void ShowFoot() {`, true, []string{`c.switchTo(key, to);`}},
			{`Areas/Bot/AttachedScreen.cpp`, `void ShowFoot() {`, true, []string{`Loc("bot_run_stop")`, `c.stopRun(key);`}},
			{`Areas/Bot/AttachedScreen.cpp`, `void Steer() {`, true, []string{`c.steer(key, text);`}},
			{`Areas/Bot/AttachedScreen.cpp`, `void AddNotes(std::vector<kit::Item>& items) const {`, true, []string{`AddSaid(items, "failed", AttachedFailureWords(run_.failed_reason), kit::Tone::Danger);`}},
		}},
		{"bot-left-open", []screenPart{
			{`Areas/Bot/LeftOpenScreen.cpp`, `void AddBatches(std::vector<kit::Item>& items) {`, true, []string{`Loc("bot_thr_drop")`, `c.dropAll(key);`, `Loc("bot_thr_all")`, `c.finishAll(key);`}},
			{`Areas/Bot/LeftOpenScreen.cpp`, `kit::Row RowOf(const Row& row) {`, true, []string{`c.openItem(key);`}},
			{`Areas/Bot/LeftOpenScreen.cpp`, `std::vector<kit::Item> Head() {`, true, []string{`AddSaid(items, "outcome", OutcomeWords(*now.outcome)`}},
		}},
	})
}

func TestScreenOfComputeAndPlans(t *testing.T) {
	checkScreenRows(t, []screenRow{
		{"buy-pro", []screenPart{
			{`Areas/Compute/PlanSheet.cpp`, `void PlanSheet::AddChoice(Items& items, const Snapshot& now) {`, false, []string{`c.choose(id);`}},
			{`Areas/Compute/PlanSheet.cpp`, `void PlanSheet::AddFoot(SheetParts& sheet, const Snapshot& now) {`, false, []string{`c.proceed(offer);`}},
			{`Areas/Compute/PlanSheet.cpp`, `Said StatusOf(const Snapshot& now) {`, false, []string{`return {.why = ErrorWords(now.request_error_id`}},
			{`Areas/Compute/PlanSheet.cpp`, `Said StatusOf(const Snapshot& now) {`, false, []string{`ErrorWords(launch->error_id`}},
		}},
		{"compute-balance", []screenPart{
			{`Areas/Compute/BalanceScreen.cpp`, `void AddSpending(Items& items) {`, true, []string{`c.setWindow(key);`, `Loc("compute_spend_unread")`, `PartReadItem("spend-read", now.spend_read`}},
		}},
		{"compute-buy", []screenPart{
			{`Areas/Compute/PlanSheet.cpp`, `void PlanSheet::AddChoice(Items& items, const Snapshot& now) {`, false, []string{`c.choose(id);`}},
			{`Areas/Compute/PlanSheet.cpp`, `void PlanSheet::AddFoot(SheetParts& sheet, const Snapshot& now) {`, false, []string{`c.proceed(offer);`}},
			{`Areas/Compute/BalanceScreen.cpp`, `SheetParts RedeemSheet() {`, true, []string{`c.redeem(code);`, `RedeemErrorWords(shown_->redeem_error_id)`, `Loc("redeem")`}},
		}},
		{"compute-change-plan", []screenPart{
			{`Areas/Compute/PlanChangePage.cpp`, `void PlanChangePage::AddPlans(std::vector<kit::Item>& items, const Change& change) const {`, false, []string{`c.askChange(id);`}},
			{`Areas/Compute/PlanChangePage.cpp`, `void PlanChangePage::DrawAsk() {`, false, []string{`c.sendChange(revision);`}},
			{`Areas/Compute/PlanChangePage.cpp`, `void PlanChangePage::DrawAsk() {`, false, []string{`ErrorWords(ask.error_id, Loc("compute_pay_failed"))`}},
		}},
		{"paygo", []screenPart{
			{`Areas/Compute/PaygoPage.cpp`, `void PaygoPage::Open(const char* kind) {`, false, []string{`c.askPaygo(kind);`}},
			{`Areas/Compute/PaygoPage.cpp`, `SheetParts PaygoPage::AskSheet() {`, false, []string{`c.sendPaygo(revision);`}},
			{`Areas/Compute/PaygoPage.cpp`, `SheetParts PaygoPage::AskSheet() {`, false, []string{`PaygoErrorWords(look.kind, look.errorId)`}},
			{`Areas/Compute/PaygoPage.cpp`, `std::vector<kit::Item> PaygoPage::Items() {`, false, []string{`RefusedWords(look.refused)`}},
		}},
		{"compute-limit", []screenPart{
			{`Areas/Compute/PaygoPage.cpp`, `void PaygoPage::AddForm(SheetParts& sheet, const PaygoAskLook& look, const Paygo& paygo) {`, false, []string{`c.setPaygoLimit(limitId, text);`}},
			{`Areas/Compute/PaygoPage.cpp`, `std::vector<kit::Item> PaygoPage::Items() {`, false, []string{`RefusedWords(look.refused)`}},
		}},
	})
}

func TestScreenOfStorage(t *testing.T) {
	checkScreenRows(t, []screenRow{
		{"export", []screenPart{
			{`Areas/Storage/StorageScreen.cpp`, `void ChooseFolder() {`, true, []string{`c.startExport(path);`}},
			{`Areas/Storage/StorageScreen.cpp`, `hstring ExportLine(const Snapshot& storage) {`, false, []string{`Loc("storage_export_stopped")`}},
			{`Areas/Storage/StorageScreen.cpp`, `void ShowExport() {`, true, []string{`Loc("templates_resume")`, `c.resumeExport();`}},
		}},
		{"storage-see", []screenPart{
			{`Areas/Storage/OldVersionsScreen.cpp`, `Items PlaceItems(bool inPlace) {`, true, []string{`c.openPlace(key);`}},
			{`Areas/Storage/OldVersionsScreen.cpp`, `void AskStop(const std::string& key) {`, true, []string{`Loc("old_versions_stop_yes")`, `c.stopDeletion(key);`}},
			{`Areas/Storage/OldVersionsScreen.cpp`, `void DrawCheck() {`, true, []string{`OldVersionsErrorKey(choice->error_id)`, `kit::Tone::Danger`}},
		}},
		{"storage-cap", []screenPart{
			{`Areas/Storage/StorageScreen.cpp`, `void DrawCap() {`, true, []string{`Loc("save")`, `c.saveCap(partId, size);`}},
			{`Areas/Storage/StorageScreen.cpp`, `void AddActNotice(std::vector<kit::Item>& items) {`, true, []string{`AddNotice(items, shown_->notice_id, shown_->notice_text`}},
		}},
		{"storage-move", []screenPart{
			{`Areas/Storage/StorageMoveScreen.cpp`, `void ShowMove() {`, true, []string{`c.answer(version, id);`}},
			{`Areas/Storage/StorageMoveScreen.cpp`, `void Send(int64_t version, const std::string& key, const std::string& actionId) {`, true, []string{`c.press(version, key, actionId);`}},
			{`Areas/Storage/StorageMoveScreen.cpp`, `void ShowMove() {`, true, []string{`AddNotice(head, shown_->notice_id, shown_->notice_text`}},
		}},
		{"storage-home", []screenPart{
			{`Areas/Storage/StorageMoveScreen.cpp`, `void ShowMove() {`, true, []string{`c.answer(version, id);`}},
			{`Areas/Storage/StorageMoveScreen.cpp`, `void Send(int64_t version, const std::string& key, const std::string& actionId) {`, true, []string{`c.press(version, key, actionId);`}},
			{`Areas/Storage/StorageMoveScreen.cpp`, `void ShowMove() {`, true, []string{`AddNotice(head, shown_->notice_id, shown_->notice_text`}},
		}},
		{"storage-bring-back", []screenPart{
			{`Areas/Storage/StorageBringBackScreen.cpp`, `void Check(std::string path) {`, true, []string{`c.check(path);`}},
			{`Areas/Storage/StorageBringBackScreen.cpp`, `void AddState(Items& items, Foot& foot, const Snapshot& now) {`, true, []string{`c.bring();`, `StorageBackErrorKey(now.error_id)`, `kit::Tone::Danger`}},
		}},
		{"storage-copies", []screenPart{
			{`Areas/Storage/StorageCopiesScreen.cpp`, `kit::Row RowOf(const Snapshot& now, const CopyRow& copy) {`, true, []string{`c.add(key);`}},
			{`Areas/Storage/StorageCopiesScreen.cpp`, `kit::Row RowOf(const Snapshot& now, const CopyRow& copy) {`, true, []string{`c.askTakeOver(key);`}},
			{`Areas/Storage/StorageCopiesScreen.cpp`, `void DrawQuestion(const Snapshot* now) {`, true, []string{`sheet.action = {.label = Loc("storage_copy_take_over")`, `c.confirmTakeOver(version);`}},
			{`Areas/Storage/StorageCopiesScreen.cpp`, `void Draw(const Snapshot* snapshot) override {`, true, []string{`c.dismissNotice();`, `Loc("storage_unread")`}},
		}},
	})
}
