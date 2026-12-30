// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/FileScreen.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Automation.Peers.h>
#include <winrt/Microsoft.UI.Xaml.Automation.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Windows.System.h>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/Conversation.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/Bot/FileCards.h"
#include "Sidecar/Areas/Bot/FileDocumentSamples.h"
#include "Sidecar/Areas/Bot/FileDocumentView.h"
#include "Sidecar/Areas/Bot/FileField.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerRules.h"
#include "Sidecar/Areas/GoApps/GoAppRules.h"
#include "Sidecar/Areas/Programs/DiffParts.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Pickers.h"

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace controls = xaml::Controls;
using winrt::Windows::System::VirtualKey;
using winrt::Windows::System::VirtualKeyModifiers;

namespace {

using View = urnet::FileEditorView;
using Card = urnet::FileEditorCard;

constexpr wchar_t kUndoGlyph[] = L"\xE7A7";
constexpr wchar_t kRedoGlyph[] = L"\xE7A6";
constexpr wchar_t kFindGlyph[] = L"\xE721";
constexpr double kGap = kit::kSpaceS;

// The state of the editor, and the text of its revision while a file is open.
struct FileShown {
  int64_t version = 0;
  View view;
  std::shared_ptr<const urnet::FileEditorText> text;
  // a preview's rows and cells
  std::shared_ptr<const FileSample> sample;
};

// The sdk's editor as a screen holds one (ControllerHolder.h). The text crosses to the
// app only when it is another than the person typed.
class FileEditor {
 public:
  FileEditor() = default;
  // `ask` says which file, once the editor runs.
  FileEditor(urnet::FileEditorViewController editor, std::function<void(const urnet::FileEditorViewController&)> ask)
      : editor_(std::move(editor)), held_(std::make_shared<Held>(Held{.ask = std::move(ask)})) {}

  explicit operator bool() const { return static_cast<bool>(editor_); }
  const urnet::FileEditorViewController* operator->() const { return &editor_; }
  const urnet::FileEditorViewController& operator*() const { return editor_; }

  urnet::Sub addListener(urnet::FileEditorListener changed) const { return editor_.addListener(std::move(changed)); }
  void start() const {
    editor_.start();
    if (const auto ask = std::exchange(held_->ask, nullptr)) ask(editor_);
  }
  // out of sight: what was typed is kept as a draft
  void stop() const {
    editor_.checkpoint();
    editor_.stop();
  }
  void close() const { editor_.close(); }
  std::optional<FileShown> getSnapshot() const {
    std::optional<View> view = editor_.getView();
    if (!view) return std::nullopt;
    // the text of what shows as a page, a table or a picture stays where it is
    if (!view->file || (view->document && view->document->shows_id != urnet::FileDocumentShowsText)) {
      held_->text.reset();
    } else if (!held_->text || held_->text->revision != view->text_revision) {
      const auto text = editor_.getText();
      held_->text = text ? std::make_shared<const urnet::FileEditorText>(*text) : nullptr;
    }
    const int64_t version = view->version;
    return FileShown{.version = version, .view = std::move(*view), .text = held_->text};
  }

 private:
  // the holder's worker alone has it
  struct Held {
    std::function<void(const urnet::FileEditorViewController&)> ask;
    std::shared_ptr<const urnet::FileEditorText> text;
  };
  urnet::FileEditorViewController editor_;
  std::shared_ptr<Held> held_;
};

std::string NameOf(const std::string& path) {
  const size_t slash = path.find_last_of("/\\");
  return slash == std::string::npos ? path : path.substr(slash + 1);
}
std::string FolderOf(const std::string& path) {
  const size_t slash = path.find_last_of("/\\");
  return slash == std::string::npos ? std::string() : path.substr(0, slash);
}

// What was not done. Leaving and saving keep the draft, and say so.
hstring FileProblem(const View& view) {
  if (view.failed.empty()) return {};
  if (view.failed == urnet::FileEditorActSave || view.failed == urnet::FileEditorActDraft) {
    return Loc(view.offline ? "bot_file_save_offline" : "bot_file_save_failed");
  }
  if (view.failed == urnet::FileEditorActExport) return Loc("bot_file_export_failed");
  return Loc("load_failed");
}

// What stands between the person and this file, or where it is: the first of them that is
// true.
hstring FileStands(const View& view) {
  const urnet::FileEditorFile& file = *view.file;
  if (!view.waiter.empty()) return FactsLine({Loc("bot_file_wants"), NameText(view.waiter)});
  if (!file.read_only.empty()) return FactsLine({Loc("calendar_links_read_only"), NameText(file.read_only)});
  if (file.state == "waiting") return Loc("bot_file_waiting");
  if (view.dirty) return Loc("bot_file_draft");
  const hstring changed = ChangedWords(
      {file.changed_by_id, file.writer, file.writer_device, file.changed_at_millis, file.changed_now});
  if (file.state == "merged") return FactsLine({Loc("bot_file_merged"), changed});
  return FactsLine({PathText(FolderOf(file.path)), changed});
}

controls::Button ToolButton(const wchar_t* glyph, const hstring& name, std::function<void()> press) {
  controls::Button button;
  button.Style(kit::StyleOf(L"KitIconButtonStyle"));
  button.Content(kit::MakeGlyph(glyph));
  xaml::Automation::AutomationProperties::SetName(button, name);
  controls::ToolTipService::SetToolTip(button, winrt::box_value(name));
  button.Click([press = std::move(press)](const auto&, const auto&) { press(); });
  return button;
}

class FileScreen final : public ControllerScreen<FileEditor, FileShown>, private Lives {
 public:
  explicit FileScreen(const ScreenContext& context) : ControllerScreen(context, Loc("bot_file_which")) {
    LoadLook();
    BuildEditor();
  }

  void OpenController() {
    const std::vector<std::string> ids = IdsOf(route().argument);
    const auto id = [&ids](size_t at) { return at < ids.size() ? ids[at] : std::string(); };
    Open([agent = id(0), path = id(1), draft = id(2), line = LineOf(id(3)), exact = id(4) != "find"](
             const urnet::Sidecar& sidecar, const urnet::Api& api) {
      auto editor = sidecar.openFileEditorViewController(api);
      if (!editor) return FileEditor();
      return FileEditor(std::move(editor), [agent, path, draft, line, exact](const urnet::FileEditorViewController& c) {
        if (0 < line) {
          c.showLine(path, agent, line);
        } else if (draft.empty()) {
          c.show(path, agent, exact);
        } else {
          c.showDraft(path, agent, draft);
        }
      });
    });
  }

 protected:
  // the editor takes the whole width, and nothing else is opened here
  bool InnerBeside() const override { return false; }

  void Draw(const FileShown* shown) override {
    shown_ = shown ? std::optional(shown->view) : std::nullopt;
    if (!shown_ || shown_->closed) {
      field_->Clear();
      if (document_) document_->Clear();
      CloseInner();
      if (shown_) {
        Show({{.key = "looking", .part = kit::Read{.skeletonRowCount = 3}}});
      } else {
        // no editor to be had, which is not one that is still looking
        Show({PartReadItem("looking", std::optional<urnet::SidecarReadState>{}, {})});
      }
      // it was left: with the draft kept, saved, or discarded
      if (std::exchange(wasOpen_, false) && shown_) context().back();
      return;
    }
    wasOpen_ = true;
    if (!shown_->file) {
      field_->Clear();
      if (document_) document_->Clear();
      CloseInner();
      Show(ListItems());
    } else if (shown_->conflict) {
      OpenInner("conflict", Loc("bot_file_conflict"), [this] { Leave(false); });
      ShowInner(ConflictItems());
      // both texts side by side are only a text's
      inner().SetFoot(shown_->conflict->can_resolve ? std::vector{SaveAction(Loc("bot_file_resolve"), "resolve")}
                                                    : std::vector<kit::Action>{});
    } else if (shown->text || shown_->document) {
      ShowEditor(*shown);
    }
  }

 private:
  // ---- which file (T46) ----

  std::vector<kit::Item> ListItems() {
    const View& now = *shown_;
    std::vector<kit::Item> items;
    const std::string& looking = now.path.empty() ? now.words : now.path;
    if (!typedWords_) typedWords_ = looking;
    // what a deleted mail found is folded away again for other words
    if (std::exchange(foundFor_, looking) != looking) deletedShown_ = false;
    items.push_back({.key = "search-field",
                     .part = kit::Field{.label = Loc("bot_sessions_search_action"),
                                        .text = winrt::to_hstring(looking),
                                        .edited = [this](std::string words) { Type(std::move(words)); },
                                        .entered = [this] { Look(); }}});
    if (!now.failed.empty()) {
      items.push_back(MessageItem("failed", Loc(now.offline ? "bot_file_find_offline" : "load_failed"),
                                  kit::Action{.label = Loc("retry"),
                                              .run =
                                                  [this, names = now.names_only] {
                                                    Act([names](const FileEditor& c) { c->search("", names); });
                                                  },
                                              .enabled = !now.busy}));
    }
    // where was not looked, before what was found elsewhere
    int number = 0;
    for (const auto& gap : ValuesOf(now.coverage)) {
      items.push_back({.key = "coverage-" + std::to_string(++number), .part = kit::Note{NameText(gap)}});
    }
    const std::vector<Card>& cards = ValuesOf(now.cards);
    if (cards.empty() && (now.busy || now.reading)) {
      items.push_back({.key = "looking", .part = kit::Read{.skeletonRowCount = 3}});
    } else if (cards.empty()) {
      // one that only a deleted mail names is said under this
      if (now.cards && now.deleted_count == 0) {
        items.push_back({.key = "no-match", .part = kit::Note{Say("search_none_found", InSentence(looking))}});
      }
    } else if (now.names_only) {
      items.push_back({.key = "names", .part = NamesByPlace(cards)});
    } else {
      for (const Card& card : cards) AddCard(items, card);
    }
    if (0 < now.more_count) {
      items.push_back(
          {.key = "more-files",
           .part = kit::Actions{
               .actions = {{.label = Say("bot_sessions_group_count", std::wstring(Loc("bot_run_show_more")),
                                         CountIn(now.more_count)),
                            .run = [this] { Act([](const FileEditor& c) { c->search("", true); }); },
                            .enabled = now.can_search}}}});
    }
    if (0 < now.deleted_count) {
      items.push_back({.key = "deleted",
                       .part = kit::Group{{FoldRow("deleted-mail", CountOf("bot_file_deleted_mail", now.deleted_count),
                                                   deletedShown_, [this] {
                                                     deletedShown_ = !deletedShown_;
                                                     if (shown_ && !shown_->file) Show(ListItems());
                                                   })}}});
      if (deletedShown_) {
        for (const Card& card : ValuesOf(now.deleted_cards)) AddCard(items, card);
      }
    }
    return items;
  }

  // The first press shows a file's first lines, and one on those opens it.
  void AddCard(std::vector<kit::Item>& items, const Card& card) {
    const std::string& key = card.key;
    FileCardActs acts{.open = [this, key](const std::string& draft) { Opens(key, draft)(); },
                      .openMail =
                          [this](const std::string& messageId) {
                            namespace place = burner::place;
                            context().follow(Section::Burner, {{place::kAllInboxes}, {place::kMessage, messageId}});
                          },
                      .enabled = !shown_->busy,
                      .shown = linesShown_.contains(key)};
    // while the contents are looked in, its lines are still to come
    if (shown_->reading || !card.preview.empty()) {
      acts.toggle = [this, key] {
        if (!linesShown_.insert(key).second) linesShown_.erase(key);
        if (shown_ && !shown_->file) Show(ListItems());
      };
    }
    AddFileCard(items, card, acts);
  }

  // Names answer at each letter; the sdk looks in the rest once the typing rests, and
  // takes the answer away where nothing is left to look for.
  void Type(std::string words) {
    typedWords_ = std::move(words);
    Act([words = *typedWords_](const FileEditor& c) { c->type(words); });
  }

  void Look() {
    if (!shown_ || !shown_->can_search || !typedWords_) return;
    if (typedWords_->find_first_not_of(" \t") == std::string::npos) return;
    Act([words = *typedWords_, names = shown_->names_only](const FileEditor& c) { c->search(words, names); });
  }

  // All their names, by the place they are in.
  kit::Sections NamesByPlace(const std::vector<Card>& cards) {
    kit::Sections places{.totalCount = static_cast<int64_t>(cards.size())};
    for (const Card& card : cards) {
      auto place = std::ranges::find(places.groups, card.location, &kit::SectionRows::key);
      if (place == places.groups.end()) {
        places.groups.push_back({.key = card.location, .title = NameText(card.location)});
        place = places.groups.end() - 1;
      }
      place->rows.push_back({.key = card.key,
                             .title = NameText(card.name),
                             .supporting = PathText(card.path),
                             .end = kit::End::Go(),
                             .enabled = !shown_->busy,
                             .press = Opens(card.key, "")});
    }
    return places;
  }

  std::function<void()> Opens(std::string card, std::string draft) {
    return [this, card = std::move(card), draft = std::move(draft)] {
      Act([card, draft = draft.empty() ? OnlyDraft(card) : draft](const FileEditor& c) { c->choose(card, draft); });
    };
  }

  // The one draft that a file has, "" for none and for several.
  std::string OnlyDraft(const std::string& key) const {
    if (!shown_) return {};
    for (const auto* cards : {&shown_->cards, &shown_->deleted_cards}) {
      for (const Card& card : ValuesOf(*cards)) {
        const std::vector<std::string>& drafts = ValuesOf(card.draft_ids);
        if (card.key == key) return drafts.size() == 1 ? drafts.front() : std::string();
      }
    }
    return {};
  }

  // ---- the editor (T44) ----

  void BuildEditor() {
    field_ = FileField::Make({.typed =
                                  [this](int64_t revision, const FileText::Edit& edit, size_t cursor) {
                                    Act([=, text = winrt::to_string(edit.text), start = edit.start,
                                         end = edit.end](const FileEditor& c) {
                                      c->editRange(revision, static_cast<int64_t>(start), static_cast<int64_t>(end),
                                                   text, static_cast<int64_t>(cursor));
                                    });
                                  },
                              .history = [this](bool forward) { Undo(forward); }});
    editor_.Margin(xaml::ThicknessHelper::FromLengths(kit::kSpaceL, 0, kit::kSpaceL, kit::kSpaceM));
    editor_.RowSpacing(kGap);
    for (int row = 0; row < 4; ++row) {
      controls::RowDefinition height;
      if (row < 3) height.Height(xaml::GridLengthHelper::Auto());
      editor_.RowDefinitions().Append(height);
    }
    controls::Grid bar;
    bar.ColumnSpacing(kGap);
    bar.ColumnDefinitions().Append(controls::ColumnDefinition());
    controls::ColumnDefinition tools;
    tools.Width(xaml::GridLengthHelper::Auto());
    bar.ColumnDefinitions().Append(tools);
    stands_ = kit::MakeText(L"KitDetailTextStyle");
    stands_.TextWrapping(xaml::TextWrapping::Wrap);
    stands_.VerticalAlignment(xaml::VerticalAlignment::Center);
    // it says when it changes: saved, waiting, not saved
    xaml::Automation::AutomationProperties::SetLiveSetting(stands_,
                                                           xaml::Automation::Peers::AutomationLiveSetting::Polite);
    bar.Children().Append(stands_);
    controls::StackPanel buttons;
    buttons.Orientation(controls::Orientation::Horizontal);
    undo_ = ToolButton(kUndoGlyph, Loc("burner_undo"), Living([this] { Undo(false); }));
    redo_ = ToolButton(kRedoGlyph, Loc("bot_file_redo"), Living([this] { Undo(true); }));
    const controls::Button find =
        ToolButton(kFindGlyph, Loc("bot_sessions_search_action"), Living([this] { SetFinding(!finding_); }));
    for (const auto& button : {undo_, redo_, find}) buttons.Children().Append(button);
    controls::Grid::SetColumn(buttons, 1);
    bar.Children().Append(buttons);
    editor_.Children().Append(bar);

    controls::Grid::SetRow(find_->root(), 2);
    editor_.Children().Append(find_->root());
    find_->root().KeyDown(Living([this](const auto&, const xaml::Input::KeyRoutedEventArgs& args) {
      if (args.Key() != VirtualKey::Enter) return;
      args.Handled(true);
      Next();
    }));
    controls::Grid::SetRow(field_->root(), 3);
    editor_.Children().Append(field_->root());

    AddKey(VirtualKey::S, VirtualKeyModifiers::Control, Living([this] {
             if (shown_ && shown_->can_save) Save("");
           }));
    AddKey(VirtualKey::F, VirtualKeyModifiers::Control, Living([this] { SetFinding(true); }));
    AddKey(VirtualKey::F3, VirtualKeyModifiers::None, Living([this] {
             if (finding_) Next();
           }));
    editor_.KeyboardAcceleratorPlacementMode(xaml::Input::KeyboardAcceleratorPlacementMode::Hidden);
  }

  void AddKey(VirtualKey key, VirtualKeyModifiers modifiers, std::function<void()> run) {
    xaml::Input::KeyboardAccelerator accelerator;
    accelerator.Key(key);
    accelerator.Modifiers(modifiers);
    accelerator.ScopeOwner(editor_);
    accelerator.Invoked([run = std::move(run)](const auto&,
                                               const xaml::Input::KeyboardAcceleratorInvokedEventArgs& args) {
      args.Handled(true);
      run();
    });
    editor_.KeyboardAccelerators().Append(accelerator);
  }

  // What shows a file that is more than its text, under the bar and in the field's place.
  void MakeDocument(std::shared_ptr<const FileSample> sample) {
    const auto history = Living([this](bool forward) { Undo(forward); });
    const auto post = Living([this](const std::function<FileQueue::Then(const FileCaller&)>& ask) {
      Query<FileQueue::Then>([ask](const FileEditor& c) { return ask(*c); }, [](const FileQueue::Then& then) { then(); });
    });
    document_ = FileDocumentView::Make({.context = context(),
                                        .file = std::make_shared<FileQueue>(post),
                                        .root = [this] { return root(); },
                                        .history = history,
                                        .ask = Living([this](const kit::Question& question) { Ask(question); }),
                                        .copy = Living([this](const hstring& text) { Copy(text); }),
                                        .follow = Living([this](const std::string& address) {
                                          burner::AskLink(context(), root().XamlRoot(), address, {},
                                                          [this](const hstring& text) { Copy(text); });
                                        }),
                                        .sample = std::move(sample)});
    controls::Grid::SetRow(document_->head(), 1);
    editor_.Children().Append(document_->head());
    controls::Grid::SetRow(document_->body(), 3);
    editor_.Children().Append(document_->body());
  }

  // What was typed in the field or the document goes to the file, before any act on all of it.
  void Flush() {
    field_->Flush();
    if (document_) document_->Flush();
  }

  void ShowEditor(const FileShown& shown) {
    const View& now = *shown_;
    const hstring name = NameText(NameOf(now.file->path));
    OpenInner("file", name, [this] { Back(); }, editor_);
    if (now.document && !document_) MakeDocument(shown.sample);
    asDocument_ = document_ && document_->Show(now);
    if (document_) SetShown(document_->body(), asDocument_);
    SetShown(field_->root(), !asDocument_);
    if (!asDocument_ && shown.text) {
      field_->SetName(name);
      field_->Take(shown.text->revision, shown.text->text, shown.text->cursor);
      field_->SetEditable(now.editable);
    }
    const hstring problem = FileProblem(now);
    SetWords(stands_, problem.empty() ? FileStands(now) : problem);
    stands_.Style(kit::StyleOf(problem.empty() ? L"KitDetailTextStyle" : L"KitFieldWrongTextStyle"));
    undo_.IsEnabled(now.can_undo);
    redo_.IsEnabled(now.can_redo);
    if (now.file->read_only.empty()) {
      const hstring saveAs = document_ ? document_->saveAs() : hstring{};
      kit::Action save =
          SaveAction(!saveAs.empty() ? saveAs : Loc(now.waiter.empty() ? "save" : "bot_file_save_now"), "");
      save.enabled = now.can_save;
      inner().SetAction(std::move(save));
    } else {
      inner().SetAction({});
    }
    std::vector<kit::Action> menu;
    // the source of a Go app: its build is of what is saved
    if (IsGoSource(now.file->path)) {
      menu.push_back({.label = Loc("go_app_build"),
                      .run = [this, path = now.file->path] { context().open({"T73", path}); },
                      .enabled = !now.dirty});
    }
    // a file of which only its facts show has the button there
    if (document_ && now.document && now.document->shows_id != urnet::FileDocumentShowsFacts) {
      if (kit::Action open = document_->elsewhere(); !open.label.empty()) menu.push_back(std::move(open));
    }
    if (now.can_export) {
      menu.push_back({.label = Loc("bot_file_export"), .run = [this] {
                        Ask({.title = Loc("bot_file_export"),
                             .text = Loc("bot_file_warning"),
                             .action = {.label = Loc("bot_file_export"), .run = [this] { Export(); }}});
                      }});
    }
    if (now.can_discard) {
      menu.push_back({.label = Loc("burner_discard"),
                      .run =
                          [this] {
                            Ask({.title = Loc("burner_discard"),
                                 .text = Loc("bot_file_discard_body"),
                                 .action = {.label = Loc("burner_discard"),
                                            .run = [this] { Leave(true); },
                                            .danger = true}});
                          },
                      .danger = true});
    }
    inner().SetMenu(std::move(menu));
    ShowFind();
    // a match the sdk went to; a document goes to its own
    if (asDocument_) return;
    const auto found = std::tuple(now.find, now.cursor, now.match_count);
    if (std::exchange(found_, found) != found && !now.find.empty() && 0 < now.match_count) {
      field_->Select(static_cast<size_t>(now.cursor), winrt::to_hstring(now.find).size());
    }
  }

  void ShowFind() {
    SetShown(find_->root(), finding_);
    if (!finding_ || !shown_) return;
    const bool isAsked = shown_->find == findWords_;
    const kit::Action next{.label = Loc("next"),
                           .run = [this] { Next(); },
                           .enabled = isAsked ? shown_->can_advance : !findWords_.empty()};
    const auto typed = [this](std::string words) {
      findWords_ = std::move(words);
      Find(false);
    };
    find_->Show({{.key = "find-words",
                  .part = kit::Search{.name = Say("bot_file_find", CountIn(isAsked ? shown_->match_count : 0)),
                                      .query = winrt::to_hstring(findWords_),
                                      .changed = typed}},
                 {.key = "find-next", .part = kit::Actions{.actions = {next}}}});
  }
  void SetFinding(bool finding) {
    if (finding_ != finding) {
      finding_ = finding;
      findWords_.clear();
      if (!finding) Find(false);
      ShowFind();
    }
    if (finding) {
      find_->Focus("find-words");
    } else if (asDocument_) {
      document_->Focus();
    } else {
      field_->Focus();
    }
  }
  void Find(bool next) {
    Act([words = findWords_, next](const FileEditor& c) { c->find(words, next); });
  }
  // After an edit the sdk has no matches any more: it looks for them again first.
  void Next() {
    if (shown_ && !findWords_.empty()) Find(shown_->find == findWords_ && shown_->can_advance);
  }

  void Undo(bool forward) {
    Flush();
    Act([forward](const FileEditor& c) { c->history(forward); });
  }
  void Save(const std::string& choice) {
    Flush();
    Act([choice](const FileEditor& c) { c->save(choice); });
  }
  // A copy where the person says; the system asks before it takes another file's place.
  void Export() {
    if (!shown_ || !shown_->file) return;
    Flush();
    const std::wstring name(NameText(NameOf(shown_->file->path)));
    const size_t dot = name.rfind(L'.');
    const bool hasKind = dot != std::wstring::npos && dot != 0 && dot + 1 < name.size();
    // the system's window asks for one ending at least: "." is a file without
    PickNewFile(hasKind ? name.substr(0, dot) : name, hasKind ? name.substr(dot) : L".",
                hasKind ? L"*" + name.substr(dot) : name, Living([this](const std::wstring& path) {
                  Act([path = winrt::to_string(path)](const FileEditor& c) { c->exportTo(path); });
                }));
  }
  // Back ends what is begun on the file first, as a drawing that isn't on its page.
  void Back() {
    if (!document_ || !document_->Drop()) Leave(false);
  }
  void Leave(bool discards) {
    if (!discards) Flush();
    Act([discards](const FileEditor& c) { c->back(discards); });
  }
  kit::Action SaveAction(const hstring& label, const std::string& choice) {
    return {.label = label,
            .run = [this, choice] { Save(choice); },
            .enabled = !shown_->busy,
            .busy = shown_->busy};
  }

  // ---- changed while the person edited (T45) ----

  // Who changed it and when, both texts line by line, then what to do with the two.
  std::vector<kit::Item> ConflictItems() {
    const View& now = *shown_;
    const hstring yours = Loc("bot_file_yours");
    const hstring theirs = Loc("bot_file_theirs");
    std::vector<kit::Item> items;
    if (const hstring problem = FileProblem(now); !problem.empty()) items.push_back(MessageItem("problem", problem));
    items.push_back({.key = "file",
                     .part = kit::Group{{{.key = "file-name",
                                          .title = NameText(NameOf(now.file->path)),
                                          .whole = true,
                                          .supporting = ChangedWords(
                                              {now.conflict->changed_by_id, now.conflict->writer,
                                               now.conflict->writer_device, now.conflict->changed_at_millis})}}}});
    const auto& changes = ValuesOf(now.conflict->changes);
    if (changes.empty()) {
      items.push_back({.key = "unseen", .part = kit::Note{Loc("bot_file_unseen")}});
    } else {
      items.push_back({.key = "sides",
                       .part = kit::Note{FactsLine({LeftToRight(L"\u2212 " + std::wstring(yours)),
                                                    LeftToRight(L"+ " + std::wstring(theirs))})}});
      items.push_back(DiffItem("changes", changes, theirs, yours));
    }
    kit::Group choices;
    const auto add = [&](const char* choice, const hstring& title, const hstring& line) {
      choices.rows.push_back({.key = std::string("choice-") + choice,
                              .title = title,
                              .whole = true,
                              .supporting = line,
                              .end = kit::End::Go(),
                              .enabled = !now.busy,
                              .press = [this, choice = std::string(choice)] { Save(choice); }});
    };
    add("copy", Loc("bot_file_copy"), Loc("bot_file_copy_line"));
    add("mine", Loc("bot_file_keep"), Loc("bot_file_keep_line"));
    add("theirs", Loc("bot_file_take"), Loc("bot_file_take_line"));
    items.push_back({.key = "choices", .part = std::move(choices)});
    return items;
  }

  std::optional<View> shown_;
  // the controller's first state is closed too, before it was asked for a file
  bool wasOpen_ = false;
  std::optional<std::string> typedWords_;
  // the files whose first lines show
  std::set<std::string> linesShown_;
  // whether the files of deleted mail show, and the words they were found by
  bool deletedShown_ = false;
  std::string foundFor_;
  std::shared_ptr<FileField> field_;
  // null until a file that is more than its text was open, and whether it shows for the text
  std::shared_ptr<FileDocumentView> document_;
  bool asDocument_ = false;
  controls::Grid editor_;
  controls::TextBlock stands_{nullptr};
  controls::Button undo_{nullptr};
  controls::Button redo_{nullptr};
  const std::shared_ptr<kit::Column> find_ = kit::Column::MakeHead();
  bool finding_ = false;
  std::string findWords_;
  std::tuple<std::string, int64_t, int64_t> found_;
};

// ---- previews ------------------------------------------------------------------

Card SampleCard(const char* id, const char* name, const char* location, const char* why) {
  Card card;
  card.key = id;
  card.name = name;
  card.path = std::string("~/projects/website/content/") + name;
  card.location = location;
  card.why = why;
  card.writer = "build-helper";
  card.changed_at_millis = 1'766'000'000'000;
  card.byte_count = 4'310;
  card.preview = "# Pricing\n\nThree plans. Each has the same features.\n\n- Free\n- Plus\n- Team\n";
  return card;
}

FileShown SampleList() {
  FileShown now;
  now.version = 1;
  now.view.version = 1;
  now.view.words = "pricing page";
  Card draft = SampleCard("c1", "pricing.md", "This device", "the name matches");
  draft.draft_ids = {"d1", "d2"};
  draft.open_in = "Visual Studio Code";
  draft.open_on = "dana-laptop";
  Card binary = SampleCard("c2", "pricing-table.png", "dana-laptop", "the name matches");
  binary.read_only = "PNG image";
  binary.preview.clear();
  binary.byte_count = 183'204;
  now.view.cards = {draft, binary};
  now.view.more_count = 31;
  Card mailed = SampleCard("c3", "itinerary.md", "This device", "");
  mailed.why_kind_id = urnet::FileEditorWhyMail;
  mailed.why_from = "Dana";
  mailed.why_words = "the hotel by the river";
  mailed.why_marks = {4, 9, 17, 22};
  mailed.why_millis = 1'766'000'000'000;
  mailed.why_message_id = "m2";
  mailed.changed_by_id = urnet::FileEditorByAgent;
  mailed.writer = "Codex";
  mailed.writer_device = "laptop";
  now.view.cards->push_back(mailed);
  mailed.key = "c4";
  mailed.name = "packing.md";
  mailed.why_kind_id = urnet::FileEditorWhyMailYou;
  mailed.changed_by_id = urnet::FileEditorByYou;
  mailed.changed_now = true;
  now.view.deleted_cards = {mailed};
  now.view.deleted_count = 1;
  now.view.coverage = {"build1 is offline"};
  now.view.can_search = true;
  return now;
}

FileShown SampleFile() {
  FileShown now;
  now.version = 1;
  now.view.version = 1;
  now.view.path = "/home/dana/projects/rate-limiter/limiter.go";
  now.view.file.emplace();
  now.view.file->path = now.view.path;
  now.view.file->state = "opened";
  now.view.file->writer = "build-helper";
  now.view.file->changed_at_millis = 1'766'000'000'000;
  now.view.text_revision = 1;
  now.view.editable = now.view.dirty = now.view.can_save = now.view.can_undo = now.view.can_discard = true;
  urnet::FileEditorText text;
  text.revision = 1;
  text.text = "package limiter\n\nimport \"time\"\n\n";
  for (int number = 1; number <= 60; ++number) {
    text.text += "// Rule " + std::to_string(number) + " lets a burst through, and then no more than its rate until " +
                 "the window it was counted in has passed.\nfunc rule" + std::to_string(number) +
                 "(now time.Time) bool {\n\treturn allows(now, " + std::to_string(number * 10) + ")\n}\n\n";
  }
  now.text = std::make_shared<const urnet::FileEditorText>(std::move(text));
  return now;
}

FileShown SampleConflict() {
  FileShown now = SampleFile();
  now.view.conflict.emplace();
  now.view.conflict->writer = "build-helper";
  now.view.conflict->can_resolve = true;
  now.view.conflict->changed_at_millis = 1'766'000'000'000;
  std::vector<urnet::SidecarDiffLine> lines;
  const auto add = [&lines](const char* kind, const char* text, int64_t count = 0) {
    urnet::SidecarDiffLine line;
    line.kind = kind;
    line.text = text;
    line.count = count;
    lines.push_back(line);
  };
  add(urnet::SidecarDiffFold, "", 12);
  add(urnet::SidecarDiffSame, "func rule4(now time.Time) bool {");
  add(urnet::SidecarDiffRemoved, "\treturn allows(now, 45)");
  add(urnet::SidecarDiffAdded, "\treturn allows(now, 60)");
  add(urnet::SidecarDiffSame, "}");
  now.view.conflict->changes = lines;
  return now;
}

}  // namespace

void AddFiles(Areas& areas) {
  areas.AddScreen("T44", [](const ScreenContext& context) {
    auto screen = std::make_shared<FileScreen>(context);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, FileShown sample) {
    AddBotPreview(areas, name, {}, MakesSample<FileScreen>(std::move(sample)));
  };
  add("bot.file-which", SampleList());
  FileShown names = SampleList();
  names.view.names_only = true;
  names.view.more_count = 0;
  add("bot.file-names", std::move(names));
  add("bot.file-editor", SampleFile());
  FileShown refused = SampleFile();
  refused.view.failed = urnet::FileEditorActSave;
  refused.view.offline = true;
  add("bot.file-not-saved", std::move(refused));
  FileShown read = SampleFile();
  read.view.file->read_only = "larger than 4 MiB";
  read.view.editable = read.view.dirty = read.view.can_save = read.view.can_undo = read.view.can_discard = false;
  add("bot.file-read-only", std::move(read));
  add("bot.file-conflict", SampleConflict());
  for (FileDocumentSample& sample : FileDocumentSamples()) {
    FileShown shown = SampleFile();
    sample.Fill(shown.view);
    shown.sample = std::move(sample.rows);
    add(sample.name, std::move(shown));
  }
}

}  // namespace urnw::sidecar::bot
