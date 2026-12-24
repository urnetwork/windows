// A message (B12) with what came with it (B19): who it says it is from, what the
// receiver checked, the text, and what can be done with it. Its text is drawn as text:
// nothing in it is fetched, and a link opens only once the person says so.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <string>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"
#include "UrColors.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
namespace documents = xaml::Documents;
using winrt::Windows::Foundation::IInspectable;

using Mail = urnet::SidecarMailMessageViewController;
using MailSnapshot = urnet::SidecarMailMessageSnapshot;
using Acts = urnet::SidecarMailActList;

constexpr double kGap = 12;
constexpr double kReadableWidth = 640;
constexpr const wchar_t* kGlyphFile = L"\xE723";

const wchar_t* ActGlyph(std::string_view act) {
  if (act == urnet::SidecarMailActReply) return L"\xE97A";
  if (act == urnet::SidecarMailActForward) return L"\xE89C";
  if (act == urnet::SidecarMailChangeArchive) return L"\xE7B8";
  if (act == urnet::SidecarMailChangeTrash) return L"\xE74D";
  if (act == urnet::SidecarMailChangeSpam) return L"\xE730";
  if (act == urnet::SidecarMailChangeNotSpam) return L"\xE8FB";
  if (act == urnet::SidecarMailChangeUnread) return L"\xE715";
  if (act == urnet::SidecarMailChangeFlag || act == urnet::SidecarMailChangeUnflag) return L"\xE7C1";
  // to the inbox, or back to where it was
  return L"\xE8DE";
}

// A link in the app's own colour, in either theme (KitActionBrush): as made it has the
// system's, and it takes neither a style nor its text's theme.
documents::Hyperlink MakeLink() {
  documents::Hyperlink link;
  link.Foreground(colors::MakeBrush(colors::kActionText));
  return link;
}

// What can be done with a message, a picture over its name for each, across the foot.
class ActBar {
 public:
  explicit ActBar(std::function<void(const urnet::SidecarMailAct&)> run) : run_(std::move(run)) {
    root_.MaxWidth(kReadableWidth);
  }
  kit::FrameworkElement root() const { return root_; }
  bool empty() const { return drawn_.empty(); }

  void Show(const Acts& acts) {
    std::vector<std::string> now;
    for (const auto& act : acts) now.push_back(act.act);
    if (now == drawn_) return;
    drawn_ = std::move(now);
    root_.Children().Clear();
    root_.ColumnDefinitions().Clear();
    for (size_t i = 0; i < acts.size(); ++i) {
      const hstring label = WordsOf(ActKey(acts[i].act));
      controls::FontIcon icon;
      icon.Style(kit::StyleOf(L"BurnerActIconStyle"));
      icon.Glyph(ActGlyph(acts[i].act));
      const auto words = kit::MakeText(L"BurnerActTextStyle", label);
      controls::StackPanel face;
      face.Spacing(4);
      face.Children().Append(icon);
      face.Children().Append(words);
      controls::Button button;
      button.Style(kit::StyleOf(acts[i].act == urnet::SidecarMailChangeTrash ? L"BurnerActDangerStyle" : L"BurnerActStyle"));
      button.Content(face);
      xaml::Automation::AutomationProperties::SetName(button, label);
      button.Click([run = run_, act = acts[i]](const IInspectable&, const xaml::RoutedEventArgs&) { run(act); });
      root_.ColumnDefinitions().Append(controls::ColumnDefinition());
      controls::Grid::SetColumn(button, static_cast<int32_t>(i));
      root_.Children().Append(button);
    }
  }

 private:
  const std::function<void(const urnet::SidecarMailAct&)> run_;
  controls::Grid root_;
  std::vector<std::string> drawn_;
};

class MessageScreen final : public ControllerScreen<Mail, MailSnapshot> {
 public:
  MessageScreen(const ScreenContext& context, SharedPtr shared)
      : ControllerScreen(context, {}), shared_(std::move(shared)), id_(context.route.argument) {
    LoadLook();
    MakeFrom();
    text_.Spacing(kGap);
    notice_ = NoticeBar::Make(
        {.undo = [this](int64_t number) { Act([number](const Mail& mail) { mail.undo(number); }); },
         .dismiss = [this](int64_t number) { Act([number](const Mail& mail) { mail.dismissNotice(number); }); }});
    SetBody(body_.root());
  }
  ~MessageScreen() override {
    if (shared_) shared_->listed.erase(this);
  }

  void Connect() {
    // the message shown by now, which Newer or Older may have changed
    Open([id = shownId_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      Mail mail = sidecar.openMailMessageViewController(api);
      if (mail) mail.showMessage(id->Get());
      return mail;
    });
    shared_->listed[this] = [this] { AskNeighbors(); };
    AskNeighbors();
  }

  void Draw(const MailSnapshot* snapshot) override {
    if (!snapshot) {
      DrawNone(ViewOf(std::optional<urnet::SidecarReadState>{}, {}), {});
      return;
    }
    // every snapshot is taken, and what another message left is not this one's
    files_.Take(snapshot->file_list, snapshot->files);
    if (!snapshot->keep_content) {
      content_ = snapshot->content;
      contentChanged_ = true;
    }
    if (snapshot->id != id_) return;

    ReadWords words;
    words.empty = Localized("burner_gone");
    words.failed = Localized("load_failed");
    if (snapshot->read && snapshot->read->error_id == urnet::SidecarMailErrorNoMail) {
      words.unavailable = Localized("burner_not_ready");
    }
    const ReadView view = ViewOf(snapshot->read, words);
    if (view.body != ReadBody::Content || !snapshot->message) {
      DrawNone(view, snapshot->notice);
      return;
    }
    held_ = *snapshot;
    shown_ = true;
    // "sam@", or the category it landed in
    const urnet::SidecarMailMessage& message = *held_.message;
    SetTitle(AddressText(message.category_name.empty() ? LocalPart(message.address) : message.category_name));
    if (contentChanged_) DrawContent();
    DrawMenu();
    Redraw(view);
    bar_.Show(ValuesOf(held_.bar));
    DrawFoot(held_.notice);
  }

 private:
  void DrawNone(const ReadView& view, const std::optional<urnet::SidecarMailNotice>& notice) {
    shown_ = false;
    SetTitle({});
    page().SetMenu({});
    page_->Show({ReadPart(view)});
    bar_.Show({});
    DrawFoot(notice);
  }

  kit::Item ReadPart(const ReadView& view) {
    return {.key = "read", .part = kit::Read{.view = view, .skeletonRowCount = 4, .retry = [this] { Refresh(); }}};
  }

  // ---- what it shows ----

  void Redraw(const ReadView& view) {
    view_ = view;
    const urnet::SidecarMailMessage& message = *held_.message;
    std::vector<kit::Item> items;
    items.push_back(ReadPart(view));
    const hstring subject = NameText(message.subject);
    items.push_back({.key = "subject",
                     .part = kit::Words{subject.empty() ? Loc("burner_no_subject") : subject, kit::WordsUse::Heading}});
    items.push_back({.key = "from",
                     .part = kit::Custom{.make = [this] { return kit::FrameworkElement(from_); },
                                         .update = [this](const kit::FrameworkElement&) { DrawFrom(); }}});
    AddStanding(items, message);
    AddUnsubscribe(items, held_.unsubscribe.value_or(urnet::SidecarMailUnsubscribe{}));
    if (!message.code.empty()) {
      items.push_back({.key = "code",
                       .part = kit::Custom{.make = [this] { return code_.root(); },
                                           .update = [this](const kit::FrameworkElement&) {
                                             code_.Show(held_.message->code, held_.message->code_text);
                                           }}});
    }
    if (content_) {
      items.push_back({.key = "text",
                       .part = kit::Custom{.make = [this] { return kit::FrameworkElement(text_); }, .update = {}}});
      items.push_back({.key = "text-only", .part = kit::Note{Loc("burner_text_only")}});
    }
    AddFiles(items);
    if (!message.reply_from.empty()) {
      items.push_back({.key = "replies",
                       .part = kit::Note{Say("burner_replies_from", InSentence(message.reply_from))}});
    } else if (message.reply_blocked == urnet::SidecarMailReplyNoAddress) {
      items.push_back({.key = "replies", .part = kit::Note{Loc("burner_no_reply")}});
    }
    if (!headers_.empty()) {
      items.push_back({.key = "details",
                       .part = kit::Actions{{{.label = Loc(detailsOpen_ ? "bittensor_key_hide" : "burner_details"),
                                              .run =
                                                  [this] {
                                                    detailsOpen_ = !detailsOpen_;
                                                    if (shown_) Redraw(view_);
                                                  }}}}});
      if (detailsOpen_) items.push_back({.key = "headers", .part = kit::Words{headers_, kit::WordsUse::Code}});
    }
    page_->Show(std::move(items));
  }

  void MakeFrom() {
    controls::ColumnDefinition circle;
    circle.Width(xaml::GridLengthHelper::Auto());
    from_.ColumnSpacing(kGap);
    from_.ColumnDefinitions().Append(circle);
    from_.ColumnDefinitions().Append(controls::ColumnDefinition());
    from_.Children().Append(circle_.root());
    controls::StackPanel words;
    sender_ = kit::MakeText(L"UrBodyStrongTextStyle");
    sender_.TextWrapping(xaml::TextWrapping::Wrap);
    address_ = kit::MakeText(L"KitDetailTextStyle");
    landed_ = kit::MakeText(L"KitDetailTextStyle");
    for (const auto& line : {sender_, address_, landed_}) {
      line.IsTextSelectionEnabled(true);
      words.Children().Append(line);
    }
    category_ = kit::MakeButton({.label = Loc("burner_categories"),
                                 .run =
                                     [this] {
                                       if (held_.message) context().open({place::kCategory, held_.message->category});
                                     }},
                                kit::Weight::Text);
    category_.HorizontalAlignment(xaml::HorizontalAlignment::Left);
    // its words stand in line with those over it
    category_.Margin(xaml::ThicknessHelper::FromLengths(-12, 0, 0, 0));
    words.Children().Append(category_);
    controls::Grid::SetColumn(words, 1);
    from_.Children().Append(words);
  }

  void DrawFrom() {
    const urnet::SidecarMailMessage& message = *held_.message;
    circle_.Show(message.sender_initial, message.sender_color);
    const hstring name = NameText(message.sender_name);
    const hstring address = NameText(message.sender_address);
    // both can be copied, so they have no marks around them
    kit::SetText(sender_, !name.empty() ? name : !address.empty() ? address : Loc("burner_no_sender"));
    // the name is the sender's own claim
    kit::SetText(address_, name.empty() ? hstring{} : address);
    address_.Visibility(name.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
    kit::SetText(landed_, FactsLine({Say("burner_to", InSentence(message.address)),
                                      DateTimeText(message.time_millis)}));
    const hstring category = AddressText(message.category_name.empty() ? message.category : message.category_name);
    category_.Visibility(message.category.empty() ? xaml::Visibility::Collapsed : xaml::Visibility::Visible);
    category_.Content(winrt::box_value(category));
    xaml::Automation::AutomationProperties::SetName(category_, category);
  }

  // Where it is when that is not its inbox, and what the receiver checked, in the
  // receiver's own words.
  static void AddStanding(std::vector<kit::Item>& items, const urnet::SidecarMailMessage& message) {
    std::vector<kit::Row> rows;
    if (message.in_spam) {
      rows.push_back({.key = "spam",
                      .title = Loc("burner_in_spam"),
                      .supporting = SpamText(message.spam_reason, message.spam_percent)});
    }
    if (message.in_trash) rows.push_back({.key = "trash", .title = Loc("burner_in_trash")});
    if (!rows.empty()) items.push_back({.key = "standing", .part = kit::Group{std::move(rows)}});
    const Line label = LabelWords(message.label);
    AddSaid(items, "label", WordsOf(label.key), ToneOf(label.shade));
    const hstring statement = NameText(message.label_statement);
    if (!statement.empty()) items.push_back({.key = "statement", .part = kit::Note{statement}});
  }

  void AddUnsubscribe(std::vector<kit::Item>& items, const urnet::SidecarMailUnsubscribe& list) {
    AddSaid(items, "unsubscribed", WordsOf(UnsubscribeKey(list.state, list.error_id)), kit::Tone::Neutral);
    const bool sending = list.state == urnet::SidecarMailUnsubscribeSending;
    if (!list.can_send && !sending) return;
    items.push_back({.key = "unsubscribe",
                     .part = kit::Actions{{{.label = Loc("approval_act_mail_unsubscribe"),
                                            .run = [this] { Act([](const Mail& mail) { mail.unsubscribe(); }); },
                                            .busy = sending}}}});
  }

  // The text, a block of it at a time, and the message's own header fields.
  void DrawContent() {
    contentChanged_ = false;
    text_.Children().Clear();
    headers_ = {};
    if (!content_) return;
    const auto parts = ValuesOf(content_->parts);
    // the blocks come in their order
    for (size_t from = 0, to = 0; from < parts.size(); from = to) {
      std::vector<std::wstring> texts;
      for (; to < parts.size() && parts[to].block == parts[from].block; ++to) {
        texts.push_back(std::wstring{NameText(parts[to].text)});
      }
      // the lines of one block stand close
      controls::StackPanel lines;
      for (const TextRun& run : RunsOfBlock(texts)) {
        const controls::TextBlock block = kit::MakeText(L"BurnerMessageTextStyle");
        // beside the lines around it, whose side is the right
        if (run.fromLeft) block.TextAlignment(xaml::TextAlignment::Right);
        for (const TextPiece& piece : run.pieces) AddPiece(block, piece.text, parts[from + piece.part]);
        lines.Children().Append(block);
      }
      text_.Children().Append(lines);
    }
    if (parts.empty()) text_.Children().Append(kit::MakeText(L"KitDetailTextStyle", Loc("burner_no_text")));
    std::wstring lines;
    for (const auto& header : ValuesOf(content_->headers)) {
      // a field's own name, which no language changes
      if (!lines.empty()) lines += L"\n";
      lines += std::wstring(NameText(header.name)) + L": " + std::wstring(NameText(header.value));
    }
    headers_ = hstring{lines};
  }

  template <typename Part>
  void AddPiece(const controls::TextBlock& block, const std::wstring& text, const Part& part) {
    documents::Run run;
    run.Text(text);
    if (part.url.empty()) {
      block.Inlines().Append(run);
      return;
    }
    const documents::Hyperlink link = MakeLink();
    link.Inlines().Append(run);
    link.Click([this, url = part.url, host = part.host](const documents::Hyperlink&,
                                                       const documents::HyperlinkClickEventArgs&) {
      AskLink(context(), root().XamlRoot(), url, host, [this](const hstring& text) { Copy(text); });
    });
    block.Inlines().Append(link);
  }

  // What came with it (B19). Nothing in the sdk opens one yet, and the note says so.
  void AddFiles(std::vector<kit::Item>& items) {
    if (held_.file_count <= 0) return;
    const std::wstring count{CountText(held_.file_count)};
    items.push_back({.key = "files-title",
                     .part = kit::SectionTitle{.text = SayCount("burner_attachments", held_.file_count, count)}});
    if (held_.can_search_files) {
      items.push_back({.key = "files-search",
                       .part = kit::Search{.name = Loc("burner_search_title"),
                                           .query = winrt::to_hstring(held_.file_query),
                                           .changed = [this](std::string query) {
                                             Act([query](const Mail& mail) { mail.searchFiles(query); });
                                           }}});
    }
    std::vector<kit::Row> rows;
    for (const auto& file : files_.rows()) {
      const hstring name = NameText(file->name);
      rows.push_back({.key = "file:" + file->key,
                      .title = name.empty() ? Loc("burner_attachment") : name,
                      .glyph = kGlyphFile,
                      .end = kit::End::Value(SizeText(file->byte_count))});
    }
    if (!rows.empty()) items.push_back({.key = "files", .part = kit::Group{std::move(rows)}});
    AddMore(items, "files-more", files_.end(), [this] { Act([](const Mail& mail) { mail.loadMoreFiles(); }); });
    items.push_back({.key = "files-note",
                     .part = kit::Note{FactsLine({SizeText(held_.file_byte_count), Loc("burner_attachments_coming")})}});
  }

  // ---- what can be done ----

  void Do(const urnet::SidecarMailAct& act) {
    if (act.act == urnet::SidecarMailActReply) {
      context().open({place::kReply, id_});
      return;
    }
    if (act.act == urnet::SidecarMailActForward) {
      context().open({place::kForward, id_});
      return;
    }
    Act([change = act.act](const Mail& mail) { mail.change(change); });
    if (!act.leaves) return;
    // its own copy: going back takes this screen away
    const auto back = context().back;
    back();
  }

  void DrawMenu() {
    if (!shown_) return;
    std::vector<kit::Action> menu;
    if (!newer_.empty()) menu.push_back({.label = Loc("burner_newer"), .run = [this] { ShowOther(newer_); }});
    if (!older_.empty()) menu.push_back({.label = Loc("burner_older"), .run = [this] { ShowOther(older_); }});
    if (held_.message->can_block_sender) {
      menu.push_back({.label = Loc("burner_cleanup_sender"),
                      .run = [this] { context().open({place::kBlockSender, id_}); }});
    }
    for (const auto& act : ValuesOf(held_.menu)) {
      menu.push_back({.label = WordsOf(ActKey(act.act)),
                      .run = [this, act] { Do(act); },
                      .danger = act.act == urnet::SidecarMailChangeTrash});
    }
    page().SetMenu(std::move(menu));
  }

  void DrawFoot(const std::optional<urnet::SidecarMailNotice>& notice) {
    body_.SetFoot(notice_->Show(notice) ? notice_->root() : bar_.empty() ? nullptr : bar_.root());
  }

  // The message beside this one, in the list it was opened from.
  void AskNeighbors() {
    if (!shared_ || !shared_->neighbor) return;
    for (const bool older : {false, true}) {
      shared_->neighbor(id_, older, [weak = weak_from_this(), this, older, id = id_](const std::string& key) {
        if (!weak.lock() || id != id_) return;
        (older ? older_ : newer_) = key;
        DrawMenu();
      });
    }
  }

  void ShowOther(std::string key) {
    id_ = std::move(key);
    shownId_->Set(id_);
    newer_.clear();
    older_.clear();
    detailsOpen_ = false;
    content_.reset();
    contentChanged_ = true;
    DrawNone(ReadView{}, {});
    Act([id = id_](const Mail& mail) { mail.showMessage(id); });
    AskNeighbors();
  }

  const SharedPtr shared_;
  std::string id_;
  const std::shared_ptr<SharedText> shownId_ = std::make_shared<SharedText>(id_);
  // the last snapshot of the message shown
  MailSnapshot held_;
  bool shown_ = false;
  ReadView view_;
  std::optional<urnet::SidecarMailContent> content_;
  bool contentChanged_ = true;
  hstring headers_;
  bool detailsOpen_ = false;
  HeldList<urnet::SidecarMailFile> files_;
  std::string newer_;
  std::string older_;

  const std::shared_ptr<kit::Column> page_ = kit::Column::Make();
  FootedBody body_{page_->root()};
  controls::Grid from_;
  SenderCircle circle_;
  controls::TextBlock sender_{nullptr};
  controls::TextBlock address_{nullptr};
  controls::TextBlock landed_{nullptr};
  controls::Button category_{nullptr};
  CodeChip code_{[this](const hstring& code) { Copy(code, true); }};
  controls::StackPanel text_;
  std::shared_ptr<NoticeBar> notice_;
  ActBar bar_{[this](const urnet::SidecarMailAct& act) { Do(act); }};
};

}  // namespace

ScreenPtr MakeMessage(const ScreenContext& context, const SharedPtr& shared) {
  auto screen = std::make_shared<MessageScreen>(context, shared);
  screen->Connect();
  return screen;
}

ScreenPtr PreviewMessage(const ScreenContext& context, const std::string& message) {
  const auto snapshot = SnapshotOf<MailSnapshot>(message).value_or(MailSnapshot{});
  // the route's own message, whose id the snapshot has
  auto screen = std::make_shared<MessageScreen>(
      ScreenContext{context.host, {place::kMessage, snapshot.id}, context.open, context.follow, context.back,
                    context.show, context.tell, context.developer, context.plans},
      nullptr);
  screen->ShowSample(snapshot);
  return screen;
}

}  // namespace urnw::sidecar::burner
