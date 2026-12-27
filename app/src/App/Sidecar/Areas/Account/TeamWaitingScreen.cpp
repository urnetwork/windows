// Waiting for approval (TM3): the devices that wait to be let in, and one of them with the
// number both devices show, which the person compares before they approve it. The same page
// lets in the person's own new device, from Other devices.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "PageContext.h"
#include "Sidecar/Areas/Account/Account.h"
#include "Sidecar/Areas/Account/TeamParts.h"
#include "Sidecar/Areas/Account/TeamWords.h"
#include "Sidecar/Areas/Settings/ApprovalKeys.h"
#include "Sidecar/Areas/Settings/ApprovalWords.h"
#include "Sidecar/Areas/Settings/AskedPage.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"

namespace urnw::sidecar::account {
namespace {

using Controller = urnet::SidecarTeamWaitingViewController;
using Snapshot = urnet::SidecarTeamWaitingSnapshot;
using Device = urnet::SidecarTeamWaitingRow;
using Request = urnet::SidecarTeamWaitingRequest;
using kit::hstring;
using pages::Loc;

// Whose device it is: a person's own is called that where no address is known, never that
// the address is missing.
hstring DeviceName(const Device& device) {
  return device.mine && device.member_email.empty() ? Loc("team_wait_own_device") : PersonName(device.member_email);
}

// Who can approve a device this person can't, or what it waits for; "" where it is theirs
// to approve.
hstring WaitsFor(const std::string& reason) {
  if (reason == urnet::SidecarTeamWaitingOther) return Loc("team_wait_other");
  if (reason == urnet::SidecarTeamWaitingSigned) return Loc("other_device_pending");
  if (reason == urnet::SidecarTeamWaitingNoNumber) return Loc("team_wait_no_number");
  if (reason == urnet::SidecarTeamWaitingGone) return Loc("team_wait_gone");
  if (reason == urnet::SidecarTeamWaitingAdmitted) return Loc("team_wait_admitted");
  return TeamReason(reason);
}

hstring FactsOf(const Device& device, const hstring& waits = {}) {
  const bool several = 1 < device.signatures_needed;
  return FactsLine(
      {device.mine && !device.member_email.empty() ? Loc("team_people_you") : hstring{},
       device.mine ? hstring{} : PersonId(device.member_email, device.member_id),
       several ? Loc("other_device_signatures") + L" " +
                     hstring{InSentence(CountText(device.signature_count) + L"/" + CountText(device.signatures_needed))}
               : hstring{},
       waits});
}

// What the person's own device can read once it is approved, "" for a colleague's.
hstring ReadsWords(const std::string& id) {
  if (id == urnet::SidecarTeamDeviceReadsAll) return Loc("team_wait_reads_all");
  if (id == urnet::SidecarTeamDeviceReadsMailAndPasswords) return Loc("team_wait_reads_mail");
  return {};
}

// What a browser can do once it is let in, "" for every other device. In the core's English
// where this build has no words for it.
hstring BrowserNote(const Request& request) {
  if (request.browser_note_id.empty()) return {};
  const std::string_view key = settings::ApprovalKey("approval_note_", request.browser_note_id);
  return key.empty() ? NameText(request.browser_note_text) : Loc(key);
}

// Which of the person's browsers that nobody used for long the yes also signs out, "" for none.
// In the core's English where this build has no words for it.
hstring SignsOutNote(const Request& request) {
  if (request.signs_out_note_id.empty()) return {};
  const auto& browsers = ValuesOf(request.signs_out_browsers);
  settings::SignedOut out{.count = std::ssize(browsers), .days = request.signs_out_days};
  if (browsers.size() == 1) {
    out.device = NameText(browsers.front().name);
    out.day = DayText(browsers.front().last_use_millis);
  }
  const hstring words = settings::SignsOutWords(request.signs_out_note_id, out);
  return words.empty() ? NameText(request.signs_out_note_text) : words;
}

// Under that sentence, where it says how many they are: a line for each.
void AddSignedOut(std::vector<kit::Item>& items, const Request& request) {
  const auto& browsers = ValuesOf(request.signs_out_browsers);
  if (browsers.size() < 2) return;
  kit::Facts lines;
  for (const auto& browser : browsers) {
    lines.facts.push_back({settings::ApprovalFieldLabel(urnet::SidecarApprovalFieldSignsOut),
                           hstring{InSentence(browser.name) + L"\n" + InSentence(DayText(browser.last_use_millis))}});
  }
  items.push_back({.key = "signs-out-browsers", .part = std::move(lines)});
}

// Whether the question of the refusal is over the page: asked, or being sent.
bool Refuses(const Request& request) {
  return request.state_id == urnet::SidecarTeamStepRefuse ||
         (request.refusing && request.state_id == urnet::SidecarTeamStepSending);
}
bool RefusalFailed(const Request& request) {
  return request.refusing && request.state_id == urnet::SidecarTeamStepFailed;
}
// The device shows another number. A refusal of it that failed says so by what is left:
// nothing stands in its way, and it still can't be approved.
bool Mismatched(const Request& request) {
  return request.state_id == urnet::SidecarTeamStepMismatch ||
         (RefusalFailed(request) && !request.can_approve && request.row->reason_id.empty());
}

hstring WentWrong(const Request& request) {
  if (RefusalFailed(request)) {
    if (request.error_id == urnet::SidecarTeamErrorWaitingSettled) return Loc("team_wait_admitted");
    if (request.error_id == urnet::SidecarTeamErrorWaitingGone) return Loc("team_wait_gone");
    if (request.error_id == urnet::SidecarTeamErrorWaitingForbidden) return Loc("team_wait_refuse_other");
  }
  return RefusalText(request.error_id, request.error_message);
}

struct RequestActs {
  // the page shows BrowserNote and SignsOutNote, whole and over its two buttons
  std::function<void()> noteShown;
  std::function<void()> approve;
  std::function<void()> mismatch;
  std::function<void()> leave;
  // asks first
  std::function<void()> refuse;
};

// One request on a page: whose device it is, the number, what follows from it, and its
// buttons. "It matches" is the person's word that they compared, and approves, once the
// page was in view to its end; "It doesn't match" can be said at once. After that nothing
// was refused, and the page only warns. Refusing it is asked about and never the filled
// button: a row under what is asked where both answers have the foot. `notRefused` is why this
// person can't refuse it, "" where they can.
//
// What a browser can do and which others the yes signs out stay in view over the buttons
// (settings::Asked). The core lets nobody say yes before it was told that these sentences are
// there, so that is told once each that the request has is drawn, and never of a page that has
// none or no such buttons.
void ShowRequest(settings::AskedPage& page, const Request& request, const std::string& notRefused,
                 const RequestActs& acts) {
  const Device& device = *request.row;
  const bool mismatch = Mismatched(request);
  const bool offered = device.reason_id.empty() && !mismatch && !Refuses(request);
  std::vector<kit::Item> items;
  AddSaid(items, "refused", WentWrong(request), kit::Tone::Danger);
  items.push_back({.key = "device",
                   .part = kit::Group{{{.key = "device",
                                        .title = DeviceName(device),
                                        .whole = true,
                                        .supporting = FactsOf(device),
                                        .end = kit::End::Value(AgoText(device.raised_millis))}}}});
  if (mismatch) AddSaid(items, "warning", Loc("team_wait_no_match_warning"), kit::Tone::Caution);
  if (const hstring waits = WaitsFor(device.reason_id); !mismatch && !waits.empty()) {
    items.push_back(NoteItem("waits", waits));
  }
  if (const hstring number = NumberLines(request.safety_number);
      !mismatch && !Refuses(request) && !number.empty()) {
    items.push_back({.key = "number", .part = kit::Words{number, kit::WordsUse::Code}});
  }
  if (offered) {
    items.push_back(WordsItem("question", Loc("team_wait_question")));
    // the number of a colleague's device is on a screen this person can't see
    if (!device.mine) items.push_back(NoteItem("person", Loc("team_wait_compare_person")));
    if (const hstring reads = ReadsWords(request.reads_id); !reads.empty()) items.push_back(NoteItem("reads", reads));
  }
  if (notRefused == urnet::SidecarTeamWaitingOther) items.push_back(NoteItem("other", Loc("team_wait_refuse_other")));
  if (offered && request.can_refuse) {
    items.push_back({.key = "refuse",
                     .part = kit::Group{
                         {{.key = "refuse", .title = Loc("team_wait_refuse"), .end = kit::End::Go(), .press = acts.refuse}}}});
  }

  const hstring note = offered ? BrowserNote(request) : hstring{};
  const hstring signsOut = offered ? SignsOutNote(request) : hstring{};
  settings::Asked asked;
  std::vector<kit::Action> foot;
  // over the buttons, and part of what the yes is for: AskedBy has the device's own values,
  // and the core gives the request another id where any of them changes
  if (const hstring letsIn = offered ? LetsPersonIn(device) : hstring{}; !letsIn.empty()) {
    asked.said.push_back(WordsItem("lets-in", letsIn));
  }
  if (!note.empty()) asked.said.push_back(WordsItem("browser", note));
  if (!signsOut.empty()) {
    asked.said.push_back(WordsItem("signs-out", signsOut));
    AddSignedOut(asked.said, request);
  }
  if (mismatch) foot.push_back({.label = Loc("done"), .run = acts.leave});
  if (offered) {
    asked.endsBefore = "refuse";
    asked.request = AskedBy(request, {"id", "state_id", "can_approve", "can_refuse", "refusing", "error_id",
                                      "error_message", "row"}) + "\n" +
                    AskedBy(device, {"version", "signature_count"});
    foot = {{.label = Loc("team_wait_matches"),
             .run = acts.approve,
             .enabled = request.can_approve,
             .busy = request.state_id == urnet::SidecarTeamStepSending,
             .agrees = true},
            {.label = Loc("team_wait_no_match"), .run = acts.mismatch, .enabled = request.can_approve}};
  } else if (request.can_refuse) {
    foot.push_back({.label = Loc("team_wait_refuse"), .run = acts.refuse, .danger = true, .plain = true});
  }
  page.Show(std::move(items), std::move(asked), std::move(foot));
  // each time: a request with another id, or of a controller that started anew, asks again
  const bool whole = note.empty() == request.browser_note_id.empty() &&
                     signsOut.empty() == request.signs_out_note_id.empty();
  if (offered && whole && !(note.empty() && signsOut.empty())) acts.noteShown();
}

// The question whether to refuse the device, over the page of its request, where what went
// wrong with it stands. A no asks for no unlock (decision 1489).
void ShowRefusal(SheetSlot& sheet, const Request& request, const kit::FrameworkElement& over,
                 const ScreenContext& context, std::function<void()> refuse, std::function<void()> cancel) {
  if (!Refuses(request)) {
    sheet.Close();
    return;
  }
  SheetParts parts = ActParts(Loc("team_wait_refuse_title"), {.label = Loc("team_wait_refuse"),
                                                              .run = std::move(refuse),
                                                              .danger = true,
                                                              .busy = request.state_id == urnet::SidecarTeamStepSending});
  parts.items.push_back(WordsItem("effect", Loc("team_wait_refuse_effect")));
  sheet.Show(over, context, std::move(parts), std::move(cancel));
}

// What came of a request, a card of its own: words alone would head the list of those who
// still wait. Nothing before there is something to say.
void AddOutcome(std::vector<kit::Item>& items, const std::string& approved, bool refused) {
  if (approved.empty() && !refused) return;
  const bool waits = approved == urnet::SidecarTeamApprovedSigned;
  items.push_back(
      {.key = "outcome",
       .part = kit::Group{{{.key = refused ? "refused" : approved,
                            .title = refused ? Loc("team_wait_refused")
                                     : waits ? Loc("other_device_pending")
                                             : Loc("bot_run_approved"),
                            .whole = true,
                            .supporting = !refused && approved == urnet::SidecarTeamApprovedColleague
                                              ? Loc("team_wait_confirm_own")
                                              : hstring{},
                            .end = kit::End::Status(refused ? kit::Dot::Idle
                                                    : waits ? kit::Dot::Waiting
                                                            : kit::Dot::Good,
                                                    {})}}}});
}

class TeamWaitingScreen final : public ListScreen<Controller, Snapshot, Device> {
 public:
  explicit TeamWaitingScreen(const ScreenContext& context)
      : ListScreen(context, Loc("waiting_for_approval"), Loc("team_failed"),
                   {.row = [this](const Device& device) { return RowOf(device); }},
                   {.atNewest = [this](bool at) { Act([at](const Controller& c) { c.setAtNewest(at); }); }}) {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTeamWaitingViewController(api); });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    std::vector<kit::Item> head;
    if (snapshot) AddOutcome(head, snapshot->approved_id, snapshot->refused);
    head.push_back(ReadItem(snapshot, TeamReadWords(snapshot ? snapshot->read : std::nullopt, Loc("team_wait_empty"))));
    ShowList(snapshot, std::move(head));
    if (!snapshot || !snapshot->request || !snapshot->request->row) {
      CloseInner();
      refusal_.Close();
      // a request that is opened again is read again
      asked_ = nullptr;
      return;
    }
    const Request& request = *snapshot->request;
    // the request that is drawn: another one of the device has another id
    const int64_t id = request.id;
    if (!asked_ || askedId_ != id) {
      askedId_ = id;
      asked_ = settings::AskedPage::Make([this](std::vector<kit::Action> foot) { inner().SetFoot(std::move(foot)); });
    }
    const std::function<void()> leave = [this, id] { Act([id](const Controller& c) { c.closeRequest(id); }); };
    OpenInner(request.row->key, Loc("waiting_for_approval"), leave, asked_->root());
    ShowRequest(*asked_, request, snapshot->refuse_reason_id,
                {.noteShown = [this, id] { Act([id](const Controller& c) { c.sayBrowserNoteShown(id); }); },
                 .approve = [this, id] { Act([id](const Controller& c) { c.approve(id); }); },
                 .mismatch = [this, id] { Act([id](const Controller& c) { c.sayMismatch(id); }); },
                 .leave = leave,
                 .refuse = [this, id] { Act([id](const Controller& c) { c.openRefusal(id); }); }});
    ShowRefusal(
        refusal_, request, root(), context(), [this, id] { Act([id](const Controller& c) { c.refuse(id); }); },
        [this, id] { Act([id](const Controller& c) { c.cancelRefusal(id); }); });
  }

 private:
  kit::Row RowOf(const Device& device) {
    return {.key = device.key,
            .title = DeviceName(device),
            .supporting = FactsLine({device.browser ? Loc("waiting_device_browser") : hstring{},
                                     FactsOf(device, WaitsFor(device.reason_id))}),
            .end = kit::End::Go(AgoText(device.raised_millis)),
            .press = [this, key = device.key] { Act([key](const Controller& c) { c.openRequest(key); }); }};
  }

  // of the request that is open
  int64_t askedId_ = 0;
  std::shared_ptr<settings::AskedPage> asked_;
  // last, so it closes while what it draws still stands
  SheetSlot refusal_;
};

// The person's own new device, by its approval. The controller forgets the device with
// each stop, so a number is compared while it shows, and is asked for again after it.
class DeviceApprovalScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit DeviceApprovalScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("waiting_for_approval")),
        asked_(settings::AskedPage::Make([this](std::vector<kit::Action> foot) { page().SetFoot(std::move(foot)); })) {
    SetBody(asked_->root());
    const std::string& device = route().argument;
    const size_t slash = device.find('/');
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openTeamWaitingViewController(api); },
         [approval = device.substr(0, slash),
          sidecar = slash == std::string::npos ? std::string() : device.substr(slash + 1)](const Controller& c) {
           c.openDevice(approval, sidecar);
         });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    const bool asks = snapshot && snapshot->request && snapshot->request->row;
    if (!asks) refusal_.Close();
    // signed here and not in yet, or refused: the page says so, and goes only with the person
    if (snapshot && (snapshot->refused || snapshot->approved_id == urnet::SidecarTeamApprovedSigned)) {
      std::vector<kit::Item> said;
      AddOutcome(said, snapshot->approved_id, snapshot->refused);
      asked_->Show(std::move(said), {}, {{.label = Loc("done"), .run = [this] { Leave(); }}});
      return;
    }
    if (snapshot && !snapshot->approved_id.empty()) {
      Leave();
      return;
    }
    if (asks) {
      const int64_t id = snapshot->request->id;
      ShowRequest(*asked_, *snapshot->request, snapshot->refuse_reason_id,
                  {.noteShown = [this, id] { Act([id](const Controller& c) { c.sayBrowserNoteShown(id); }); },
                   .approve = [this, id] { Act([id](const Controller& c) { c.approve(id); }); },
                   .mismatch = [this, id] { Act([id](const Controller& c) { c.sayMismatch(id); }); },
                   .leave = [this] { Leave(); },
                   .refuse = [this, id] { Act([id](const Controller& c) { c.openRefusal(id); }); }});
      ShowRefusal(
          refusal_, *snapshot->request, root(), context(),
          [this, id] { Act([id](const Controller& c) { c.refuse(id); }); },
          [this, id] { Act([id](const Controller& c) { c.cancelRefusal(id); }); });
      return;
    }
    std::vector<kit::Item> items;
    if (!snapshot) {
      items.push_back(ReadItem(snapshot, TeamReadWords(std::string())));
    } else if (snapshot->opening) {
      items.push_back(PartReadItem("opening", snapshot->opening, TeamReadWords(snapshot->opening)));
    } else {
      // before the device is asked for there is nothing to say of it yet
      items.push_back({.key = "opening", .part = kit::Read{}});
    }
    asked_->Show(std::move(items), {}, {});
  }

 private:
  void Leave() {
    if (std::exchange(left_, true)) return;
    context().back();
  }

  const std::shared_ptr<settings::AskedPage> asked_;
  bool left_ = false;
  // last, so it closes while what it draws still stands
  SheetSlot refusal_;
};

// ---- to look at with no account ------------------------------------------------

Device SampleDevice(const char* id, const char* email, bool mine, const char* reason = "") {
  Device device;
  device.key = id;
  device.member_id = "4be81c70-88f1-7a4f-9d10-2f6c1b7e0004";
  device.member_email = email;
  device.mine = mine;
  device.raised_millis = 1'766'000'000'000;
  device.reason_id = reason;
  return device;
}

Snapshot Sample() {
  Snapshot snapshot;
  snapshot.read = SampleRead("content");
  urnet::SidecarTeamWaitingRowList devices = {
      SampleDevice("1", "sam@northwind.example", true), SampleDevice("2", "dana@northwind.example", false),
      SampleDevice("3", "", false, urnet::SidecarTeamWaitingOther),
      SampleDevice("4", "lee@northwind.example", false, urnet::SidecarTeamWaitingSigned)};
  devices[3].signature_count = 1;
  devices[3].signatures_needed = 2;
  SampleRows(snapshot.list, snapshot.rows, std::move(devices));
  return snapshot;
}

Snapshot SampleRequest(size_t index, const char* step = urnet::SidecarTeamStepConfirm) {
  Snapshot snapshot = Sample();
  Request request;
  request.id = 1;
  request.row = snapshot.rows->at(index);
  request.state_id = step;
  request.can_approve = request.row->reason_id.empty() && std::string(step) == urnet::SidecarTeamStepConfirm;
  request.can_refuse = index != 2;
  if (!request.can_refuse) snapshot.refuse_reason_id = urnet::SidecarTeamWaitingOther;
  request.safety_number = urnet::StringList{"48213", "90675", "11820", "64902", "37518", "20946",
                                            "85163", "72094", "56381", "03927", "61450", "98276"};
  if (request.row->mine) request.reads_id = urnet::SidecarTeamDeviceReadsMailAndPasswords;
  snapshot.request = std::move(request);
  return snapshot;
}

// A browser, before the page said what one can do: neither button is on yet.
Snapshot SampleBrowser(size_t index) {
  Snapshot snapshot = SampleRequest(index);
  Request& request = *snapshot.request;
  snapshot.rows->at(index).browser = request.row->browser = true;
  request.browser_note_id = urnet::SidecarApprovalNoteDoesAdmitBrowser;
  request.browser_note_text = "This is a browser.";
  request.can_approve = false;
  return snapshot;
}

// One that signs out `count` others, of the person's own or of a colleague.
Snapshot SampleSignsOut(size_t index, size_t count) {
  Snapshot snapshot = SampleBrowser(index);
  Request& request = *snapshot.request;
  const bool mine = request.row->mine;
  request.signs_out_note_id = count == 1 ? (mine ? urnet::SidecarApprovalNoteSignsOutBrowser
                                                 : urnet::SidecarApprovalNoteSignsOutTheirBrowser)
                                         : (mine ? urnet::SidecarApprovalNoteSignsOutBrowsers
                                                 : urnet::SidecarApprovalNoteSignsOutTheirBrowsers);
  request.signs_out_note_text = "This also signs out other browsers.";
  request.signs_out_days = 90;
  urnet::SidecarTeamSignedOutBrowserList browsers;
  for (size_t i = 0; i < count; ++i) {
    urnet::SidecarTeamSignedOutBrowser browser;
    browser.sidecar_id = "01931f2c-88f1-7a4f-9d10-2f6c1b7e000" + std::to_string(i);
    browser.name = !mine ? "01931f2" + std::to_string(i) : i % 2 == 0 ? "Firefox on Linux" : "Safari on a Mac in the office";
    browser.last_use_millis = 1'757'000'000'000 - static_cast<int64_t>(i) * 86'400'000 * 9;
    browsers.push_back(std::move(browser));
  }
  request.signs_out_browsers = std::move(browsers);
  return snapshot;
}

}  // namespace

void AddTeamWaiting(Areas& areas) {
  areas.AddScreen(kTeamWaiting, MakesScreen<TeamWaitingScreen>());
  areas.AddScreen(kDeviceApproval, MakesScreen<DeviceApprovalScreen>());
  const auto add = [&areas](const char* name, Snapshot sample) {
    areas.AddPreview(name, {.section = Section::Account,
                            .detail = MakesSample<TeamWaitingScreen>(std::move(sample)),
                            .at = {{kTeam, ""}, {kTeamWaiting, ""}}});
  };
  add("team-waiting", Sample());
  Snapshot approved = Sample();
  approved.approved_id = urnet::SidecarTeamApprovedColleague;
  add("team-waiting-approved", std::move(approved));
  add("team-request", SampleRequest(1));
  add("team-request-own", SampleRequest(0));
  add("team-request-other", SampleRequest(2));
  add("team-request-mismatch", SampleRequest(1, urnet::SidecarTeamStepMismatch));
  add("team-request-refuse", SampleRequest(1, urnet::SidecarTeamStepRefuse));
  Snapshot failed = SampleRequest(1, urnet::SidecarTeamStepFailed);
  failed.request->refusing = true;
  failed.request->error_id = urnet::SidecarTeamErrorWaitingSettled;
  add("team-request-refuse-failed", std::move(failed));
  Snapshot refused = Sample();
  refused.refused = true;
  add("team-waiting-refused", std::move(refused));
  Snapshot invited = SampleRequest(1);
  invited.request->row->invited = true;
  invited.request->row->invited_email = "dana@northwind.example";
  invited.request->row->gives_role_id = urnet::SidecarTeamRoleMember;
  add("team-request-invited", std::move(invited));
  add("team-request-browser", SampleBrowser(1));
  add("team-request-signs-out", SampleSignsOut(0, 1));
  add("team-request-signs-out-theirs", SampleSignsOut(1, 1));
  add("team-request-signs-out-several", SampleSignsOut(0, 9));
  // one that only reads has no other sentence
  Snapshot reads = SampleSignsOut(1, 3);
  reads.request->browser_note_id.clear();
  reads.request->browser_note_text.clear();
  add("team-request-signs-out-alone", std::move(reads));
  // once it said so, and a sentence that this build has no words for
  Snapshot shown = SampleBrowser(0);
  shown.request->can_approve = true;
  add("team-request-browser-own", shown);
  shown.request->browser_note_id = "does_a_newer_thing";
  shown.request->browser_note_text = "This is a kind of device that this version of the app doesn't know.";
  add("team-request-browser-newer", std::move(shown));
  areas.AddPreview("device-approval",
                   {.section = Section::Account, .detail = MakesSample<DeviceApprovalScreen>(SampleRequest(0))});
}

}  // namespace urnw::sidecar::account
