// New message (B12): one being written, an answer, one sent on, one that a link of a
// message filled in, or one the Outbox holds, with the files that go along, and what became
// of it once it went. Nothing is sent but at the person's press.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/AllowedDomains.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"
#include "Sidecar/Areas/Burner/ComposeWords.h"
#include "Sidecar/Areas/Burner/OutgoingRules.h"
#include "Sidecar/Core/KeyedViews.h"
#include "Sidecar/Kit/FlowPanel.h"
#include "Sidecar/Shell/Pickers.h"
#include "Strings.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using winrt::Windows::Foundation::IInspectable;

using Compose = urnet::SidecarMailComposeViewController;
using ComposeSnapshot = urnet::SidecarMailComposeSnapshot;

constexpr double kTight = kit::kSpaceS;
// the least of it: it takes what the page has left
constexpr int kTextLineCount = 3;
// a message to many domains keeps room to write
constexpr double kLinesHeight = 120;
constexpr const wchar_t* kGlyphDiscard = L"\xE74D";
constexpr const wchar_t* kGlyphRemove = L"\xE711";
constexpr const wchar_t* kGlyphFile = L"\xE723";

// The addresses entered in To, Cc or Bcc, each a chip that a press takes away.
class RecipientChips {
 public:
  explicit RecipientChips(std::function<void(std::string address)> remove) : remove_(std::move(remove)) {}
  kit::FrameworkElement root() const { return root_; }

  void Show(const std::vector<urnet::SidecarMailRecipient>& recipients, bool locked) {
    chips_.Show(
        recipients, [](const auto& recipient) -> const std::string& { return recipient.address; },
        [this](const urnet::SidecarMailRecipient& recipient) { return MakeChip(recipient.address); },
        [this](size_t at, const auto& chip) { root_.Children().InsertAt(static_cast<uint32_t>(at), chip); },
        [this](size_t at) { root_.Children().RemoveAt(static_cast<uint32_t>(at)); });
    for (size_t i = 0; i < recipients.size(); ++i) {
      const auto& chip = chips_.entries()[i].view;
      chip.Style(kit::StyleOf(recipients[i].bad ? L"BurnerRecipientBadStyle" : L"BurnerRecipientStyle"));
      // still to be read, and nothing to press
      chip.IsHitTestVisible(!locked);
      chip.IsTabStop(!locked);
      chip.Content().as<controls::StackPanel>().Children().GetAt(1).Visibility(locked ? xaml::Visibility::Collapsed
                                                                                      : xaml::Visibility::Visible);
    }
  }

 private:
  controls::Button MakeChip(const std::string& address) {
    const hstring shown = AddressText(address);
    controls::FontIcon cross;
    cross.Style(kit::StyleOf(L"BurnerRecipientIconStyle"));
    cross.Glyph(kGlyphRemove);
    controls::StackPanel line;
    line.Orientation(controls::Orientation::Horizontal);
    line.Spacing(kTight);
    line.Children().Append(kit::MakeText(L"BurnerRecipientTextStyle", shown));
    line.Children().Append(cross);
    controls::Button chip;
    chip.Content(line);
    xaml::Automation::AutomationProperties::SetName(chip, Loc("remove") + L", " + shown);
    controls::ToolTipService::SetToolTip(chip, winrt::box_value(shown));
    // not within the chip's own press, which takes it away
    chip.Click([remove = remove_, address](const IInspectable& sender, const xaml::RoutedEventArgs&) {
      sender.as<controls::Button>().DispatcherQueue().TryEnqueue([remove, address] { remove(address); });
    });
    return chip;
  }

  const std::function<void(std::string address)> remove_;
  controls::Panel root_ = winrt::make<kit::FlowPanel>(kTight, kTight);
  KeyedViews<controls::Button> chips_;
};

class ComposeScreen final : public ControllerScreen<Compose, ComposeSnapshot> {
 public:
  explicit ComposeScreen(const ScreenContext& context) : ControllerScreen(context, TitleOf(context.route.screen)) {
    LoadLook();
    const std::weak_ptr<bool> alive = alive_;
    for (Recipients& field : fields_) {
      field.chips = std::make_unique<RecipientChips>([this, alive, id = field.id](std::string address) {
        if (alive.expired()) return;
        page_->Focus(id);
        Act([id, address](const Compose& compose) { compose.removeRecipient(id, address); });
      });
    }
    linesScroller_.MaxHeight(kLinesHeight);
    linesScroller_.Content(lines_->root());
    SetBody(body_.root());
  }

  void Connect() {
    connected_ = true;
    const auto main = host().MakeLoops().main;
    Open([main, weak = weak_from_this(), this, route = route(), kept = kept_](const urnet::Sidecar& sidecar,
                                                                             const urnet::Api& api) {
      Compose compose = sidecar.openMailComposeViewController(api);
      if (!compose) return compose;
      // its edits count from one again, before its first snapshot is drawn
      main([weak, this] {
        if (weak.lock()) StartAnew();
      });
      const std::string key = route.screen == place::kKept ? route.argument : kept->Get();
      if (!key.empty()) {
        // the Outbox has what was written, also under another Sidecar
        compose.continue_(key);
      } else if (route.screen == place::kReply) {
        compose.reply(route.argument);
      } else if (route.screen == place::kForward) {
        compose.forward(route.argument);
      } else if (route.screen == place::kFromLink) {
        compose.writeFromLink(PartOf(route.argument, 0), std::atoll(PartOf(route.argument, 1).c_str()));
      } else {
        compose.write(route.argument);
      }
      return compose;
    });
  }

  // What is allowed and the question for `domain`, as a preview wrote them.
  void ShowAllowing(const AllowedSnapshot& sample, const std::string& domain) {
    allowed_ = sample;
    if (held_.sent) DrawSent(*held_.sent);
    if (domain.empty()) return;
    allowing_.Open(domain);
    allowing_.SetEnds({1'767'225'600'000, 1'767'744'000'000, 1'769'731'200'000});
    DrawAllowing();
  }

  void Draw(const ComposeSnapshot* snapshot) override {
    if (!snapshot) {
      held_ = {};
      page_->Show({{.key = "read", .part = kit::Read{.view = ViewOf(std::optional<urnet::SidecarReadState>{}, {})}}});
      page().SetFoot({});
      body_.SetFoot(nullptr);
      return;
    }
    held_ = *snapshot;
    if (held_.quote) Quote(*held_.quote);
    // the Outbox holds what the person wrote, and nothing of a form they left as it came
    kept_->Set(held_.can_discard || held_.locked || held_.sent ? held_.key : "");
    SetTitle(held_.sent                                       ? WordsOf(OutboxState(held_.sent->state).key)
             : held_.kind == urnet::SidecarMailComposeReply   ? Loc("burner_reply")
             : held_.kind == urnet::SidecarMailComposeForward ? Loc("burner_forward")
                                                              : Loc("burner_new_message"));
    TakeTexts();
    if (held_.sent) HoldAllowed(*held_.sent);
    const bool writes = held_.state == urnet::SidecarMailComposeStateForm;
    if (writes) {
      DrawForm();
      DrawFoot();
      TakeFormFocus();
    } else {
      DrawOther();
    }
    DrawBar(writes && held_.can_discard);
  }

 private:
  // One of To, Cc and Bcc.
  struct Recipients {
    const char* id;
    const char* label;
    NumberedText typed;
    std::unique_ptr<RecipientChips> chips;
    std::vector<urnet::SidecarMailRecipient> entered;
  };

  static hstring TitleOf(const std::string& screen) {
    if (screen == place::kReply) return Loc("burner_reply");
    if (screen == place::kForward) return Loc("burner_forward");
    return Loc("burner_new_message");
  }

  // ---- what was typed ----

  void StartAnew() {
    for (Recipients& field : fields_) field.typed.Reset();
    subject_.Reset();
    text_.Reset();
    focused_ = 0;
    quoted_.clear();
  }

  static void Take(NumberedText& typed, const std::optional<urnet::SidecarMailField>& field) {
    if (field && field->given) typed.Take(field->text, field->number);
  }

  void TakeTexts() {
    const std::array<const std::optional<urnet::SidecarMailRecipientField>*, 3> given{&held_.to, &held_.cc,
                                                                                     &held_.bcc};
    for (size_t i = 0; i < fields_.size(); ++i) {
      if (!*given[i]) continue;
      Take(fields_[i].typed, (*given[i])->typed);
      fields_[i].entered = ValuesOf((*given[i])->entered);
    }
    Take(subject_, held_.subject);
    Take(text_, held_.text);
  }

  // The words above what is answered, in the person's language and for good.
  void Quote(const urnet::SidecarMailQuote& quote) {
    // plain text that goes out: without the marks a sentence on the screen has
    const std::wstring sender{NameText(quote.sender_name.empty() ? quote.sender_address : quote.sender_name)};
    const std::string line =
        winrt::to_string(quote.kind == urnet::SidecarMailComposeForward
                             ? std::wstring{Loc("burner_forwarded_line")}
                             : Format("burner_quote_line", std::wstring{DateTimeText(quote.time_millis)}, sender));
    if (quoted_ == line) return;
    quoted_ = line;
    Act([line](const Compose& compose) { compose.setQuoteLine(line); });
  }

  // ---- the form ----

  void DrawForm() {
    const bool locked = held_.locked;
    std::vector<kit::Item> items;
    // someone else's words, which the person sends as their own
    if (held_.from_link) AddSaid(items, "from-link", Loc("burner_from_link"), kit::Tone::Caution);
    // before it is written, not after
    if (held_.needs_computer) {
      items.push_back({.key = "needs-computer", .part = kit::Note{Loc("burner_compose_needs_computer")}});
    }
    items.push_back({.key = "from", .part = kit::Group{{FromRow()}}});
    if (held_.from_category) {
      items.push_back({.key = "from-category", .part = kit::Note{Say("burner_reply_as_category", InSentence(held_.from))}});
    }
    AddRecipients(items, fields_[0]);
    const bool copies = copiesAsked_ || Holds(fields_[1]) || Holds(fields_[2]);
    if (copies) {
      AddRecipients(items, fields_[1]);
      AddRecipients(items, fields_[2]);
    } else if (!locked) {
      items.push_back({.key = "copies",
                       .part = kit::Actions{{{.label = Loc("burner_add_copies"), .run = [this] {
                                                copiesAsked_ = true;
                                                DrawForm();
                                                page_->Focus(fields_[1].id);
                                              }}}}});
    }
    items.push_back({.key = "subject",
                     .part = kit::Field{.label = Loc("burner_subject"),
                                        .text = winrt::to_hstring(subject_.text()),
                                        .fill = subject_.fill(),
                                        .enabled = !locked,
                                        .edited =
                                            [this](std::string text) {
                                              const int64_t number = subject_.Typed(text);
                                              Act([text, number](const Compose& compose) {
                                                compose.setSubject(text, number);
                                              });
                                            },
                                        .entered = [this] { page_->Focus("text"); }}});
    items.push_back({.key = "text",
                     .part = kit::Field{.label = Loc("burner_write"),
                                        .text = winrt::to_hstring(text_.text()),
                                        .fill = text_.fill(),
                                        // an answer is written above what it answers
                                        .startsAbove = true,
                                        .lines = kTextLineCount,
                                        .fills = true,
                                        .enabled = !locked,
                                        .edited = [this](std::string text) {
                                          const int64_t number = text_.Typed(text);
                                          Act([text, number](const Compose& compose) { compose.setText(text, number); });
                                        }}});
    AddFiles(items);
    items.push_back({.key = "keeps", .part = kit::Note{Loc(KeepsKey(held_.kept))}});
    page_->Show(std::move(items));
  }

  // The files that go with it, and the way to more, with how much one message takes before
  // one is chosen.
  void AddFiles(std::vector<kit::Item>& items) {
    std::vector<kit::Row> rows;
    for (const auto& file : ValuesOf(held_.files)) {
      kit::Row row{.key = "attached:" + file.id, .title = NameText(file.name), .glyph = kGlyphFile};
      // it has neither a size nor a format until it is copied, or where it isn't here
      row.supporting = file.reading   ? Loc("burner_attach_adding")
                       : file.missing ? Loc("burner_attach_missing")
                                      : FactsLine({NameText(file.format), SizeText(file.byte_count)});
      row.says = file.reading || file.missing ? row.supporting : hstring{};
      if (!held_.locked) {
        row.end = kit::End::Act({.label = Loc("remove"), .run = [this, id = file.id] {
                                   Act([id](const Compose& compose) { compose.removeFile(id); });
                                 }});
      }
      rows.push_back(std::move(row));
    }
    if (!rows.empty()) items.push_back({.key = "attached", .part = kit::Group{std::move(rows)}});
    if (held_.can_copy_files_again) {
      items.push_back(MessageItem("not-copied", Loc("burner_files_not_copied"),
                                  kit::Action{.label = Loc("try_again"), .run = [this] {
                                                Act([](const Compose& compose) { compose.copyFilesAgain(); });
                                              }}));
    }
    if (held_.can_attach) {
      items.push_back({.key = "attach",
                       .part = kit::Actions{{{.label = Say("burner_attach_files", SizeInSentence(held_.files_max_byte_count)),
                                              .run = [this] { Attach(); }}}}});
    }
  }

  // The person's own files, which stay where they are: the sdk copies them beside the draft.
  void Attach() {
    notPicked_ = false;
    PickFiles([this, alive = std::weak_ptr<bool>(alive_)](std::vector<PickedFile> files) {
      if (alive.expired()) return;
      for (const PickedFile& file : files) {
        // no folder of this computer has it
        if (file.path.empty()) {
          notPicked_ = true;
          continue;
        }
        Act([name = file.name, path = Narrow(file.path)](const Compose& compose) { compose.attachFile(name, path); });
      }
      if (held_.state == urnet::SidecarMailComposeStateForm) DrawFoot();
    });
  }

  static bool Holds(const Recipients& field) { return !field.entered.empty() || !field.typed.text().empty(); }

  void AddRecipients(std::vector<kit::Item>& items, Recipients& field) {
    // what was typed is an address once the person moves on
    const auto enter = [this, &field] {
      if (field.typed.text().empty()) return;
      Act([id = field.id](const Compose& compose) { compose.enterRecipients(id); });
    };
    items.push_back({.key = field.id,
                     .part = kit::Field{.label = Loc(field.label),
                                        .text = winrt::to_hstring(field.typed.text()),
                                        .fill = field.typed.fill(),
                                        .enabled = !held_.locked,
                                        .edited =
                                            [this, &field](std::string text) {
                                              const int64_t number = field.typed.Typed(text);
                                              Act([id = field.id, text, number](const Compose& compose) {
                                                compose.setRecipientText(id, text, number);
                                              });
                                            },
                                        .entered = enter,
                                        .left = enter}});
    if (field.entered.empty()) return;
    items.push_back({.key = std::string(field.id) + "-entered",
                     .part = kit::Custom{.make = [&field] { return field.chips->root(); },
                                         .update = [this, &field](const kit::FrameworkElement&) {
                                           field.chips->Show(field.entered, held_.locked);
                                         }}});
  }

  // The address it goes out from. With more than one, a press chooses. An answer to a
  // category's mail goes out from that category alone.
  kit::Row FromRow() {
    const std::vector<std::string>& froms = ValuesOf(held_.froms);
    kit::Row row{.key = "from", .title = Loc("burner_from")};
    const hstring address = held_.from.empty() ? Loc("burner_choose_from") : AddressText(held_.from);
    const bool chooses = !held_.from_category && (1 < froms.size() || (held_.from.empty() && !froms.empty()));
    if (held_.locked || !chooses) {
      row.end = kit::End::Value(address);
      return row;
    }
    row.end = kit::End::Go(address);
    row.press = [this] { ChooseFrom(); };
    return row;
  }

  void ChooseFrom() {
    const auto column = kit::Column::Make(kit::Surface::Sheet);
    const controls::ContentDialog sheet = kit::MakeSheet(root().XamlRoot(), Loc("burner_from"), column);
    std::vector<kit::Row> rows;
    for (const std::string& from : ValuesOf(held_.froms)) {
      rows.push_back({.key = from,
                      .title = AddressText(from),
                      .end = kit::End::Choice(from == held_.from),
                      .press = [this, alive = std::weak_ptr<bool>(alive_), from, weak = winrt::make_weak(sheet)] {
                        if (!alive.expired()) Act([from](const Compose& compose) { compose.setFrom(from); });
                        if (const auto open = weak.get()) open.Hide();
                      }});
    }
    column->Show({{.key = "froms", .part = kit::Group{std::move(rows)}}});
    context().show(sheet);
  }

  // Where the person writes first, once for each time the form is filled in.
  void TakeFormFocus() {
    if (focused_ == held_.start_number) return;
    focused_ = held_.start_number;
    if (held_.locked) return;
    page_->Focus(held_.kind == urnet::SidecarMailComposeReply ? "text" : fields_[0].id);
  }

  // ---- the bar and the foot ----

  void DrawBar(bool discards) {
    page().SetAction(discards ? std::optional<kit::Action>({.label = Loc("burner_discard"),
                                                            .run = [this] { AskDiscard(); },
                                                            .glyph = kGlyphDiscard})
                              : std::nullopt);
    std::vector<kit::Action> menu;
    // the person's choice for this device: what waits for their approval goes out as they
    // give it
    if (held_.state == urnet::SidecarMailComposeStateForm && held_.offers_send_when_approved) {
      menu.push_back({.label = Loc("burner_send_when_approved"),
                      .run =
                          [this, on = held_.send_when_approved] {
                            Act([on](const Compose& compose) { compose.setSendWhenApproved(!on); });
                          },
                      .checked = held_.send_when_approved});
    }
    // only its line in the Outbox goes, and what became of the message stays
    if (held_.sent && held_.sent->can_remove) menu.push_back({.label = Loc("burner_remove_outbox"), .run = [this] { Leave(); }});
    page().SetMenu(std::move(menu));
  }

  void AskDiscard() {
    Ask({.title = Loc("burner_discard_title"),
         .text = Loc(KeepsKey(held_.kept)),
         .action = {.label = Loc("burner_discard"), .run = [this] { Leave(); }, .danger = true}});
  }

  void Leave() {
    Act([](const Compose& compose) { compose.discard(); });
    // its own copy: going back takes this screen away
    const auto back = context().back;
    back();
  }

  // What stands in the message's way, what the last try came to, and Send.
  void DrawFoot() {
    std::vector<kit::Action> foot{
        {.label = Loc(held_.waiting || held_.maybe_sent ? "burner_send_again" : "burner_send"),
         .run = [this] { Act([](const Compose& compose) { compose.send(); }); },
         .enabled = held_.can_send || held_.sending,
         .busy = held_.sending}};
    if (held_.can_edit) {
      foot.push_back({.label = Loc("burner_edit_message"),
                      .run = [this] { Act([](const Compose& compose) { compose.edit(); }); }});
    }
    page().SetFoot(std::move(foot));

    std::vector<kit::Item> told;
    if (held_.on_approval) {
      AddSaid(told, "state", Loc("waiting_for_approval"), kit::Tone::Caution);
      told.push_back({.key = "state-more", .part = kit::Note{Loc("burner_approval_sends")}});
    } else if (held_.waiting) {
      AddSaid(told, "state", Loc("waiting_for_approval"), kit::Tone::Caution);
      told.push_back({.key = "state-more", .part = kit::Note{Loc("burner_waiting_line")}});
      told.push_back(ToApprovals("state-approvals", [this] {
        context().follow(Section::Account, {{"settings"}, {"pending_approvals"}});
      }));
    } else if (held_.again) {
      // that this try sent nothing is sure here
      if (held_.refused) AddRefused(told);
      AddSaid(told, "again", Loc("burner_send_again_twice"), kit::Tone::Caution);
    } else if (held_.maybe_sent) {
      AddSaid(told, "state", Loc("burner_maybe_sent"), kit::Tone::Caution);
    } else if (held_.refused) {
      AddRefused(told);
    }
    for (const Recipients& field : fields_) {
      for (const auto& recipient : field.entered) {
        if (!recipient.bad) continue;
        AddSaid(told, std::string("bad:") + field.id + ":" + recipient.address,
                Say("burner_bad_address", InSentence(recipient.address)), kit::Tone::Danger);
      }
    }
    if (held_.too_many) {
      AddSaid(told, "too-many", Say("burner_too_many", std::wstring{CountText(held_.recipient_max_count)}),
              kit::Tone::Danger);
    }
    if (held_.text_full) AddSaid(told, "full", Loc("burner_text_full"), kit::Tone::Danger);
    AddAttached(told);
    for (const auto& line : ValuesOf(held_.lines)) {
      const Said said = SendLineText(line);
      AddSaid(told, "line:" + line.kind + ":" + line.domain, said.text, said.tone);
    }
    if (held_.check_failed) {
      AddSaid(told, "check", Loc(held_.check_refused ? "burner_check_message_refused" : "burner_check_message_failed"),
              held_.check_refused ? kit::Tone::Danger : kit::Tone::Caution);
      told.push_back({.key = "check-again",
                      .part = kit::Actions{{{.label = Loc("try_again"), .run = [this] {
                                               Act([](const Compose& compose) { compose.checkAgain(); });
                                             }}}}});
    }
    body_.SetFoot(told.empty() ? nullptr : kit::FrameworkElement(linesScroller_));
    lines_->Show(std::move(told));
  }

  // Why a file isn't with the message, and what Send waits for.
  void AddAttached(std::vector<kit::Item>& told) {
    if (const char* key = AttachErrorKey(held_.attach_error_id)) {
      const std::wstring name = InSentence(held_.attach_error_name);
      AddSaid(told, "attach",
              held_.attach_error_id == urnet::SidecarMailAttachTooLarge
                  ? Say(key, name, SizeInSentence(held_.files_max_byte_count))
              : held_.attach_error_id == urnet::SidecarMailAttachTooMany ? Say(key, name, held_.file_max_count)
                                                                        : Loc(key),
              kit::Tone::Danger);
    } else if (notPicked_) {
      AddSaid(told, "attach", Loc("burner_attach_failed"), kit::Tone::Danger);
    }
    const std::vector<urnet::SidecarMailAttachedFile>& files = ValuesOf(held_.files);
    if (std::any_of(files.begin(), files.end(), [](const auto& file) { return file.missing; })) {
      AddSaid(told, "attach-missing", Loc("burner_attach_missing_help"), kit::Tone::Caution);
    }
  }

  void AddRefused(std::vector<kit::Item>& told) {
    if (held_.error_id == "MAIL_BUSY") {
      // nothing went, and nothing is wrong with the message
      AddSaid(told, "state", Loc("burner_send_busy"), kit::Tone::Caution);
      return;
    }
    if (held_.error_id == "MAIL_SENT_BEFORE") {
      // sending it once more is a press of its own, and Send says the same again
      AddSaid(told, "state", Say("mail_sent_before", InSentence(DateTimeText(held_.sent_before_ms))),
              kit::Tone::Danger);
      told.push_back({.key = "state-anyway",
                      .part = kit::Actions{.actions = {{.label = Loc("mail_send_again_anyway"),
                                                        .run = [this] {
                                                          Act([](const Compose& compose) { compose.sendAnyway(); });
                                                        },
                                                        .enabled = !held_.sending}},
                                           .text = true}});
      return;
    }
    AddSaid(told, "state", Loc("burner_not_sent"), kit::Tone::Danger);
    told.push_back({.key = "state-more", .part = kit::Note{SendRefusalText(held_.error_id)}});
  }

  // ---- what stands in place of the form ----

  void DrawOther() {
    if (held_.sent) {
      DrawSentFoot(*held_.sent);
      DrawSent(*held_.sent);
      return;
    }
    body_.SetFoot(nullptr);
    page().SetFoot({});
    if (held_.state == urnet::SidecarMailComposeStateGone) {
      page_->Show({MessageItem("gone", Loc("burner_gone"))});
      return;
    }
    if (held_.state == urnet::SidecarMailComposeStateNoAddress) {
      page_->Show({MessageItem("gone", Loc("burner_no_from"))});
      return;
    }
    if (const char* blocked = ReplyCategoryKey(held_.state)) {
      page_->Show({MessageItem("gone", WordsOf(blocked))});
      return;
    }
    ReadWords words;
    words.empty = Localized("burner_gone");
    words.failed = Localized("load_failed");
    if (held_.read && held_.read->error_id == urnet::SidecarMailErrorNoMail) {
      words.unavailable = Localized("burner_not_ready");
    }
    ReadView view = ViewOf(held_.read, words);
    // what was read is about to be a form
    if (view.body == ReadBody::Content) view = ReadView{};
    page_->Show({{.key = "read",
                  .part = kit::Read{.view = view, .skeletonRowCount = 4, .retry = [this] { Refresh(); }}}});
  }

  static bool Waits(const urnet::SidecarMailSent& sent) { return sent.can_cancel || sent.cancelling; }

  kit::Action SendAgain() {
    // the form comes back filled in, and nothing goes until the person presses Send
    return {.label = Loc("burner_send_again"),
            .run = [this] { Act([](const Compose& compose) { compose.sendAgain(); }); }};
  }

  // Done, and beside it what the person can still do: take back what waits for a computer,
  // or send again what was never confirmed.
  void DrawSentFoot(const urnet::SidecarMailSent& sent) {
    std::vector<kit::Action> foot{{.label = Loc("done"), .run = context().back}};
    if (Waits(sent)) {
      foot.push_back({.label = Loc("burner_cancel_send"),
                      .run = [this] { Act([](const Compose& compose) { compose.cancelSend(); }); },
                      .busy = sent.cancelling});
    } else if (sent.can_send_again) {
      foot.push_back(SendAgain());
    }
    page().SetFoot(std::move(foot));
    std::vector<kit::Item> told;
    if (!sent.cancel_error_id.empty()) {
      AddSaid(told, "cancel", Loc(CancelRefusalKey(sent.cancel_error_id)), kit::Tone::Danger);
    }
    body_.SetFoot(told.empty() ? nullptr : kit::FrameworkElement(linesScroller_));
    lines_->Show(std::move(told));
  }

  // What became of a message that went out, a row for each domain and one for the
  // people of the network.
  void DrawSent(const urnet::SidecarMailSent& sent) {
    const hstring subject = NameText(sent.subject);
    std::vector<kit::Item> items;
    items.push_back({.key = "about",
                     .part = kit::Group{{{.key = "about",
                                          .title = subject.empty() ? Loc("burner_no_subject") : subject,
                                          .supporting = Say("burner_sent_from", InSentence(sent.from))}}}});
    ReadWords words;
    words.empty = words.failed = words.unavailable = Localized("burner_outcomes_failed");
    items.push_back({.key = "outcomes",
                     .part = kit::Read{.view = ViewOf(sent.read, words),
                                       .skeletonRowCount = 2,
                                       .retry = [this] { Act([](const Compose& compose) { compose.retryOutcomes(); }); },
                                       .inCard = true}});
    std::vector<kit::Row> rows;
    for (const auto& domain : ValuesOf(sent.domains)) {
      const std::vector<std::string>& named = ValuesOf(domain.recipients);
      // the label stays with the message (DESIGN.md I-11)
      rows.push_back(OutcomeRow("domain:" + domain.domain, named.empty() ? std::vector{domain.domain} : named, {},
                                OutcomeText(domain), domain.readable));
    }
    if (!ValuesOf(sent.inside).empty()) {
      rows.push_back(OutcomeRow("inside", *sent.inside, Loc("burner_inside"),
                                sent.inside_delivered ? Said{Loc("burner_inside_delivered"), kit::Tone::Good}
                                                      : Said{Loc("burner_inside_unsure")},
                                false));
    }
    if (!rows.empty()) items.push_back({.key = "rows", .part = kit::Group{std::move(rows)}});
    AddAllowing(items, sent);
    // the foot has room for one act beside Done
    if (Waits(sent) && sent.can_send_again) {
      kit::Action again = SendAgain();
      again.plain = true;
      items.push_back({.key = "again", .part = kit::Actions{{std::move(again)}}});
    }
    page_->Show(std::move(items));
  }

  // Under the rows, for a domain whose mail server can't be authenticated: the question for
  // it, and once it is allowed the same message as a new form to that domain's people.
  // sendToAllowed only writes it: the person looks at it and sends it.
  void AddAllowing(std::vector<kit::Item>& items, const urnet::SidecarMailSent& sent) {
    kit::Actions actions;
    for (const auto& domain : ValuesOf(sent.domains)) {
      if (!domain.can_allow) continue;
      const std::string& name = domain.domain;
      if (IsAllowed(allowed_, name)) {
        actions.actions.push_back({.label = Say("burner_allow_domain_write", InSentence(name)),
                                   .run = [this, name] { Act([name](const Compose& c) { c.sendToAllowed(name); }); },
                                   .plain = true});
      } else {
        actions.actions.push_back({.label = Say("burner_allow_domain", InSentence(name)),
                                   .run = [this, name] { AskToAllow(name); },
                                   .plain = true});
      }
    }
    if (!actions.actions.empty()) items.push_back({.key = "allow", .part = std::move(actions)});
  }

  // What this device may send to is read once a message has such a domain.
  void HoldAllowed(const urnet::SidecarMailSent& sent) {
    if (allowedMail_ || !connected_) return;
    const std::vector<urnet::SidecarMailSentDomain>& domains = ValuesOf(sent.domains);
    if (std::none_of(domains.begin(), domains.end(), [](const auto& domain) { return domain.can_allow; })) return;
    allowedMail_ = &Hold<AllowedMail, AllowedSnapshot>(
        [](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openMailAllowedViewController(api); },
        [this](const AllowedSnapshot* snapshot) {
          allowed_ = snapshot ? std::optional<AllowedSnapshot>(*snapshot) : std::nullopt;
          if (held_.sent) DrawSent(*held_.sent);
          DrawAllowing();
        },
        ReadEnds());
  }

  // When each choice would end, by the day that it is now.
  std::function<void(const AllowedMail&)> ReadEnds() {
    return [main = host().MakeLoops().main, weak = weak_from_this(), this](const AllowedMail& mail) {
      main([ends = EndsOf(mail), weak, this] {
        if (!weak.lock()) return;
        allowing_.SetEnds(ends);
        if (allowing_.isOpen()) DrawAllowing();
      });
    };
  }

  void AskToAllow(const std::string& domain) {
    if (!allowedMail_) return;
    allowing_.Open(domain);
    allowedMail_->Act([domain](const AllowedMail& mail) { mail.showDomain(domain); });
    // the page may be open since yesterday
    allowedMail_->Act(ReadEnds());
    DrawAllowing();
  }

  void DrawAllowing() {
    allowing_.Draw(root(), context(), allowed_, [this](const std::string& domain, int64_t days) {
      if (allowedMail_) allowedMail_->Act([domain, days](const AllowedMail& mail) { mail.allow(domain, days); });
    });
  }

  static kit::Row OutcomeRow(const std::string& key, const std::vector<std::string>& recipients, const hstring& lead,
                             const Said& said, bool readable) {
    std::wstring names;
    for (const std::string& address : recipients) names += (names.empty() ? L"" : L"\n") + InSentence(address);
    return {.key = key,
            .title = hstring{names},
            .supporting = FactsLine({lead, said.text, readable ? Loc("burner_outcome_readable") : hstring{}}),
            // told by its shape too: it went, it waits, it did not
            .glyph = said.tone == kit::Tone::Good      ? L"\xE73E"
                     : said.tone == kit::Tone::Caution ? L"\xE823"
                     : said.tone == kit::Tone::Danger  ? L"\xE783"
                                                       : L"\xE946"};
  }

  // where the message is, for the next controller to go on with it
  const std::shared_ptr<SharedText> kept_ = std::make_shared<SharedText>();
  const std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
  ComposeSnapshot held_;

  std::array<Recipients, 3> fields_{Recipients{.id = urnet::SidecarMailRecipientsTo, .label = "burner_to_label"},
                                    Recipients{.id = urnet::SidecarMailRecipientsCc, .label = "burner_cc"},
                                    Recipients{.id = urnet::SidecarMailRecipientsBcc, .label = "burner_bcc"}};
  NumberedText subject_;
  NumberedText text_;
  std::string quoted_;
  bool copiesAsked_ = false;
  // what this device sends to although it can't tell the server, and the question for one
  ControllerHolder<AllowedMail, AllowedSnapshot>* allowedMail_ = nullptr;
  std::optional<AllowedSnapshot> allowed_;
  AllowDomainSheet allowing_;
  // whether a controller is behind the page, which a preview has none of
  bool connected_ = false;
  // the last file chosen has no path here
  bool notPicked_ = false;
  int64_t focused_ = 0;

  const std::shared_ptr<kit::Column> page_ = kit::Column::Make();
  FootedBody body_{page_->root()};
  // over the foot: what stands in the message's way
  const std::shared_ptr<kit::Column> lines_ = kit::Column::MakeHead();
  controls::ScrollViewer linesScroller_;
};

}  // namespace

ScreenPtr MakeCompose(const ScreenContext& context) {
  auto screen = std::make_shared<ComposeScreen>(context);
  screen->Connect();
  return screen;
}

ScreenPtr PreviewCompose(const ScreenContext& context, const std::string& compose) {
  auto screen = std::make_shared<ComposeScreen>(context);
  screen->ShowSample(SnapshotOf<ComposeSnapshot>(compose).value_or(ComposeSnapshot{}));
  return screen;
}

ScreenPtr PreviewAllowing(const ScreenContext& context, const std::string& compose, const std::string& allowed,
                          const std::string& domain) {
  auto screen = std::make_shared<ComposeScreen>(context);
  screen->ShowSample(SnapshotOf<ComposeSnapshot>(compose).value_or(ComposeSnapshot{}));
  screen->ShowAllowing(SnapshotOf<AllowedSnapshot>(allowed).value_or(AllowedSnapshot{}), domain);
  return screen;
}

}  // namespace urnw::sidecar::burner
