// The parts of every sidecar screen, the same ones in every app (UI-KIT.md names
// them and their measures). A screen says what it shows in plain values taken from
// its controller's snapshot, and writes no size, colour or duration of its own:
//
//   column.Show({
//       {.key = "read", .part = kit::Read{view, .retry = ...}},
//       {.key = "devices", .part = kit::SectionTitle{Loc("devices")}},
//       {.key = "device-rows", .part = kit::Group{rows}},
//   });
//
// Showing again updates what is there: a part and a row keep their view while
// their key stays, so a refresh moves no focus, no scroll and no reader.
//
// What a part decides depends only on a count, a width or the text's scale, and is
// KitRules.h's. Its look is Kit.xaml's, high contrast included. Words are the
// caller's, in the person's language; the kit has only Retry, Back and More
// options.
//
// Every view here lives on the UI thread, and its handlers hold it weakly: it goes
// with its owner.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.h>

#include "Sidecar/Core/KeyedViews.h"
#include "Sidecar/Core/ListWindow.h"
#include "Sidecar/Core/ReadState.h"
#include "Sidecar/Kit/KitRules.h"

namespace urnw::sidecar::kit {

using winrt::hstring;
using winrt::Microsoft::UI::Xaml::FrameworkElement;

// Merges Kit.xaml into the app's resources, once. Before any part is made.
void Load();

// A style of Kit.xaml or App.xaml by its key.
winrt::Microsoft::UI::Xaml::Style StyleOf(const wchar_t* key);
winrt::Microsoft::UI::Xaml::Controls::TextBlock MakeText(const wchar_t* styleKey,
                                                         const hstring& text = {});
// The one way to give a text block its words. The same again are no change, to the layout,
// a selection or a screen reader. A code, a date or a number to compare keeps its order
// also where the page reads from the right (Core/LeftToRight.h).
void SetText(const winrt::Microsoft::UI::Xaml::Controls::TextBlock& block, const hstring& text);

// Whether the system lets things move. Read each time: the person may change it.
bool MotionAllowed();

// ---- what a part takes ---------------------------------------------------------

// One thing a person can do: what it says, and what it does.
struct Action {
  hstring label;
  std::function<void()> run;
  // it deletes, stops or signs out: in the danger colour
  bool danger = false;
  bool enabled = true;
  // on its way: it keeps its size and takes no second press
  bool busy = false;
  // of a sheet or a page's foot, though it stands alone or first: not the filled button.
  // Back in a sheet, or an answer that only says no
  bool plain = false;
  // a Segoe Fluent Icons glyph: the action of a page's bar is this picture, and its
  // label the name and the tooltip
  hstring glyph;
  // in a menu, a setting of the page, on or off. `run` asks for the change, and it
  // shows this until the menu is set again
  std::optional<bool> checked;
  // It lets an agent do what it asks: off until the end of the request was on the screen
  // (Shell/ReadThrough.h).
  bool agrees = false;
};

// What a chip or a strip says by its colour, beside the words that say it too.
enum class Tone { Neutral, Info, Good, Caution, Danger };

// A state as a mark, always beside its words. The first four are the busy
// indicator, told apart by shape too, and only Working moves.
enum class Dot { Working, Waiting, Idle, Offline, Good, Caution, Failed };

// How a pill's outline and words are drawn. The words say the same, so nothing is told by
// the colour alone.
enum class PillTone { Good, Plain, Quiet };

// The class that a thing belongs to, in an outline: who can read what a model is given
// (Areas/Bot/TierParts.h). It is no button: what it stands on is one. Without words there is
// none.
struct Pill {
  hstring text;
  PillTone tone = PillTone::Plain;

  bool operator==(const Pill&) const = default;
};

// What a row ends with: one thing.
struct End {
  enum class Kind { None, Go, Value, Status, Chip, Switch, Choice, Act, Menu, Busy };
  Kind kind = Kind::None;
  // the value, the state's words, the chip, the busy change's name
  hstring text;
  Dot dot = Dot::Idle;
  Tone tone = Tone::Neutral;
  // Switch: on. Choice: the one in use
  bool on = false;
  std::function<void(bool on)> toggled;
  // Act: the first. Menu: all of them
  std::vector<Action> actions;
  // what a screen reader says in the place of `text`: "14 unread messages" for "14"
  hstring spoken;
  // Status: the row opens a page
  bool goes = false;
  // Switch: its change is on its way. The kit sets it (a row whose switch turns Busy)
  bool working = false;

  // The row opens a page, with what it holds in short where that helps to decide.
  static End Go(hstring value = {}) { return {.kind = Kind::Go, .text = std::move(value)}; }
  static End Value(hstring text) { return {.kind = Kind::Value, .text = std::move(text)}; }
  static End Status(Dot dot, hstring words) {
    return {.kind = Kind::Status, .text = std::move(words), .dot = dot};
  }
  // The same on a row that opens a page.
  static End Go(Dot dot, hstring words) {
    return {.kind = Kind::Status, .text = std::move(words), .dot = dot, .goes = true};
  }
  static End Chip(hstring text, Tone tone = Tone::Neutral) {
    return {.kind = Kind::Chip, .text = std::move(text), .tone = tone};
  }
  // The row is the switch: a press anywhere asks for the change. It shows `on`
  // until a snapshot says otherwise.
  static End Switch(bool on, std::function<void(bool on)> toggled) {
    return {.kind = Kind::Switch, .on = on, .toggled = std::move(toggled)};
  }
  static End Choice(bool chosen) { return {.kind = Kind::Choice, .on = chosen}; }
  // One text action. On a row with no press of its own the whole row does it.
  static End Act(Action action) { return {.kind = Kind::Act, .actions = {std::move(action)}}; }
  static End Menu(std::vector<Action> actions) {
    return {.kind = Kind::Menu, .actions = std::move(actions)};
  }
  static End Busy(hstring name) { return {.kind = Kind::Busy, .text = std::move(name)}; }
};

// A second thing on a row's card, under the row, with a press of its own: how far a
// program's run is, which opens its plan, and what waits there for the person.
struct Under {
  std::optional<Progress> progress;
  hstring words;
  // what it does now, with the busy dot; "" for none
  hstring activity;
  std::vector<hstring> notes;
  // what a screen reader says for all of those. It names the row's thing too: it is a
  // stop of its own
  hstring spoken;
  std::function<void()> press;
  // a chip at its end that is a button too; "" for none
  hstring chip;
  Tone chipTone = Tone::Caution;
  hstring chipSpoken;
  std::function<void()> chipPress;
};

// The one list element.
struct Row {
  // stable while the thing is the same; also the automation id, after "sidecar."
  std::string key;
  hstring title;
  // the title is a password, a code or a record: each of its letters is told from the
  // others
  bool code = false;
  // the title is what the person decides by: a price, an answer to choose, a line that
  // is accepted. It takes as many lines as it needs, as a switch's does
  bool whole = false;
  // the lines it may take before it is cut; 0 for the kit's own number
  int titleLines = 0;
  // after the title, or under it where the two don't fit on one line. Never cut
  Pill pill;
  // what a screen reader says in the place of the title and its pill, for a row whose
  // title is the pill alone
  hstring spoken;
  // at most one line's facts (JoinFacts); it wraps and is never cut
  hstring supporting;
  // a screen reader says that line as the row's description, not as part of its name
  bool describes = false;
  // only for text someone else wrote, such as a message's first line
  int supportingLines = 0;
  // Danger where that line says what is wrong
  Tone supportingTone = Tone::Neutral;
  // a last fact of that line, drawn only where the whole line fits: when it was. A
  // screen reader always says it
  hstring ifRoom;
  // a Segoe Fluent Icons glyph before the title, "" for none
  hstring glyph;
  End end;
  // the row whose detail is open beside the list
  bool selected = false;
  // off: `supporting` says why
  bool enabled = true;
  // What a thing does now, among the row's words: a screen reader says the row when this
  // changes. "" for a row that is only read where the person is
  hstring says;
  std::function<void()> press;
  // as an action's: a card holds it until all it agrees to was in view
  bool agrees = false;
  std::optional<Under> under;
};

struct SectionTitle {
  hstring text;
  // on all it names
  std::optional<Action> action;
};

// Rows on one card.
struct Group {
  std::vector<Row> rows;
};

// Quiet words under a card.
struct Note {
  hstring text;
};

enum class WordsUse { Body, Heading, Figure, Code };
struct Words {
  hstring text;
  WordsUse use = WordsUse::Body;
};

struct Fact {
  hstring label;
  hstring value;
  // an id or a hash, in letters of equal width
  bool code = false;
  // after the value
  Pill pill;
};
struct Facts {
  std::vector<Fact> facts;
};

// What waits on the person: the only outlined surface.
struct Attention {
  hstring title;
  hstring text;
  // shown exactly and whole, "" for none
  hstring command;
  std::vector<Action> actions;
  // as in Actions
  bool equal = false;
};

struct ProgressLines {
  Progress progress;
  hstring words;
  // what it does now, with the busy dot; "" for none
  hstring activity;
};

struct StripState {
  Tone tone = Tone::Neutral;
  int64_t count = 0;
  hstring label;
};
// The whole of a long list, by state.
struct Strip {
  std::vector<StripState> states;
};

// Actions on a card or a page: two in view at its start, the rest in a menu at its end.
// The first is the button, and with `primary` the page's one filled button. They stand one
// under the other where their words don't fit.
struct Actions {
  std::vector<Action> actions;
  bool primary = false;
  // a decision that is the person's alone, such as Deny and Approve: each is an outlined
  // button, so none is pushed on them, and where they don't fit each is as wide as the card
  bool equal = false;
  // where there is little height: only the first stands and the others are in the menu.
  // Never for answers; those that are `equal` don't fold
  bool folded = false;
  // the first is a text button too, under words that are about it
  bool text = false;
};

struct Search {
  // "Search sessions"
  hstring name;
  // the controller's, for a screen that comes back; it is not written over while
  // the person types
  hstring query;
  std::function<void(std::string query)> changed;
};

// The keys that a touch keyboard starts with, for a field that takes one kind of text.
enum class Keys { Any, Address, Digits };

// A line, or lines, to type in.
struct Field {
  hstring label;
  // the controller's; it takes the place of the person's when `fill` moves, and at no
  // other time
  hstring text;
  int64_t fill = 0;
  // after a fill the cursor stands before the text: a reply over what it answers
  bool startsAbove = false;
  hstring placeholder;
  // stands after what is typed, as an address's domain does; not with `secret`
  hstring suffix;
  // hidden, with a button that shows it
  bool secret = false;
  // more than one: it starts that high and grows, and Enter is a new line
  int lines = 1;
  // with `lines`, its least height: it takes what the page has left over too
  bool fills = false;
  bool enabled = true;
  // under it: a hint, or in the danger tone what is wrong
  hstring line;
  Tone tone = Tone::Neutral;
  // marked as that tone marks it, where there are no words for why
  bool wrong = false;
  // what is typed counts letter by letter, as a name typed to confirm: Windows neither
  // changes nor suggests any of it
  bool exact = false;
  Keys keys = Keys::Any;
  // at the end of that line: what helps, as Retry
  std::optional<Action> help;
  std::function<void(std::string text)> edited;
  // Enter, in a field of one line
  std::function<void()> entered;
  // The person moved on, or the window did: also more than once for the same text.
  std::function<void()> left;
};

struct Filter {
  std::string key;
  hstring label;
  bool on = false;
};
struct Filters {
  std::vector<Filter> filters;
  std::function<void(const std::string& key, bool on)> toggled;
};

struct Option {
  std::string key;
  hstring label;
  // a line of explanation makes the choice a list of rows
  hstring supporting;
};
struct Choice {
  // what is chosen, for a screen reader
  hstring name;
  std::vector<Option> options;
  std::string chosenKey;
  std::function<void(const std::string& key)> chosen;
};

struct SectionRows {
  std::string key;
  hstring title;
  bool urgent = false;
  std::vector<Row> rows;
  // of the whole group, where not all its rows are here
  int64_t count = 0;
};
// Named groups of rows whose form follows their number and the pane's width
// (DESIGN-UI.md "Size-adaptive display").
struct Sections {
  std::vector<SectionRows> groups;
  // across the groups and pages, before a search or a filter
  int64_t totalCount = 0;
};

// What a read shows where its content is not there, or is old.
struct Read {
  ReadView view;
  // the outline of what is on its way
  int skeletonRowCount = 3;
  // of an empty list or a locked one
  std::optional<Action> action;
  std::function<void()> retry;
  // of one part of a page: the sentence stands on the part's card
  bool inCard = false;
};

// Something the kit has no part for. `make` runs once for the key and `update`
// each time.
struct Custom {
  std::function<FrameworkElement()> make;
  std::function<void(const FrameworkElement&)> update;
};

struct Item {
  std::string key;
  std::variant<SectionTitle, Group, Note, Words, Facts, Attention, ProgressLines, Strip, Actions,
               Search, Field, Filters, Choice, Sections, Read, Custom>
      part;
};

// ---- the views -----------------------------------------------------------------

// The surface a card lies on decides its fill.
enum class Surface { Page, Sheet };

class RowView;
class LiveActions;
class ItemView;

// Rows on one card, for a caller that has no Column.
class GroupView {
 public:
  explicit GroupView(Surface surface = Surface::Page);
  FrameworkElement root() const { return card_; }
  void Show(const std::vector<Row>& rows);
  // Gives the row the keyboard's focus; false where it is not here.
  bool Focus(const std::string& key);
  // The row's element, null where it is not here.
  FrameworkElement At(const std::string& key);

 private:
  winrt::Microsoft::UI::Xaml::Controls::Border card_;
  winrt::Microsoft::UI::Xaml::Controls::StackPanel rows_;
  KeyedViews<std::shared_ptr<RowView>> views_;
};

// One row, for a list that draws its own. `inList`: Tab passes the list as one stop, as it
// does a WindowedList, and the arrows go from the row to its other presses (KitRules.h
// NextStop).
std::shared_ptr<RowView> MakeRowView(bool inList = false);
FrameworkElement RootOf(const std::shared_ptr<RowView>& view);
void ShowRow(const std::shared_ptr<RowView>& view, const Row& row, Place place, int index, int count);
// All it says, as a screen reader reads it.
hstring NameOf(const std::shared_ptr<RowView>& view);

// A page's one scrolling column at the readable width. It puts the gaps between
// its items.
class Column : public std::enable_shared_from_this<Column> {
 public:
  static std::shared_ptr<Column> Make(Surface surface = Surface::Page);
  // What stands over the rows of a list and scrolls with them (WindowedList): it has
  // no scrolling and no margin of its own.
  static std::shared_ptr<Column> MakeHead();
  FrameworkElement root() const;
  void Show(std::vector<Item> items);
  // Whether nothing of what it was given is drawn, as a read that is done.
  bool empty() const { return items_.empty(); }
  // Marks the row whose page is open beside the list, and no other. "" for none.
  void Mark(const std::string& rowKey);
  // Gives the row the keyboard's focus, as Back does with the row a page was
  // opened from. A Search and a Field take it by their item's key.
  bool Focus(const std::string& rowKey);
  // What is drawn for the item or a group's row `key`, null for none.
  FrameworkElement At(const std::string& key) const;

 private:
  explicit Column(Surface surface) : surface_(surface) {}
  void Build(bool scrolls);
  void SetSelected(const std::string& rowKey, bool selected);
  void Layout();
  // Gives the Field that fills what the others leave of the page's height.
  void Fill();

  const Surface surface_;
  FrameworkElement root_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel panel_{nullptr};
  std::vector<Item> items_;
  std::string marked_;
  bool wide_ = false;
  KeyedViews<std::shared_ptr<ItemView>> views_;
  // only while a Field fills
  FrameworkElement::LayoutUpdated_revoker laidOut_;
};

// A page: its bar with Back, a title and at most one action and one menu; what
// scrolls; and the page's one primary button at its foot, always in view.
class Page {
 public:
  Page();
  FrameworkElement root() const { return root_; }
  void SetTitle(const hstring& title);
  // A sentence in the title's place stands there whole, on as many lines as it takes. A
  // name keeps to one.
  void SetTitleWhole(bool whole);
  // A head of the screen's own in the title's place, between Back and the actions, such
  // as a title that opens something. The title is still the page's name to a reader.
  void SetHead(const FrameworkElement& head);
  // Null hides Back.
  void SetBack(std::function<void()> back);
  void SetAction(std::optional<Action> action);
  void SetMenu(std::vector<Action> actions);
  // What scrolls: a Column's root, a WindowedList's, or a screen's own.
  void SetBody(const FrameworkElement& body);
  // One, or two: the first is the primary. The other stands before it, and under it where
  // their words don't fit side by side, as in every app.
  void SetFoot(std::vector<Action> actions);
  // The body says why there is nothing: the page's actions stand back.
  void SetCovered(bool covered);
  // Reads the page's name to a screen reader, as a new page does.
  void FocusTitle();

 private:
  winrt::Microsoft::UI::Xaml::Controls::Grid root_;
  winrt::Microsoft::UI::Xaml::Controls::Button back_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::TextBlock title_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Border head_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::StackPanel bar_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Border body_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Border foot_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::Grid footButtons_{nullptr};
  std::shared_ptr<std::function<void()>> onBack_;
  std::optional<Action> action_;
  std::vector<Action> menu_;
  std::shared_ptr<LiveActions> barActions_;
  std::shared_ptr<LiveActions> footActions_;
  bool barHasAction_ = false;
  bool covered_ = false;
  // to lay the foot's two buttons out again as its width changes
  void LayFoot();
  winrt::Microsoft::UI::Xaml::FrameworkElement::SizeChanged_revoker footSized_;
  void BuildBar();
};

// ---- small parts ---------------------------------------------------------------

enum class Weight { Primary, Secondary, Text };
winrt::Microsoft::UI::Xaml::Controls::Button MakeButton(const Action& action, Weight weight);
// A picture that is an icon button's face: it keeps its size when the text grows, as every
// other icon does.
winrt::Microsoft::UI::Xaml::Controls::FontIcon MakeGlyph(const hstring& glyph);
// The arrow that leads back, as a Page's bar has it.
winrt::Microsoft::UI::Xaml::Controls::Button MakeBackButton(std::function<void()> back);
// Three dots that open `actions`.
winrt::Microsoft::UI::Xaml::Controls::Button MakeMenuButton(std::vector<Action> actions);
FrameworkElement MakeDot(Dot dot);
FrameworkElement MakeChip(const hstring& text, Tone tone);
FrameworkElement MakePill(const Pill& pill);
// A Read outside a Column: the outline, or a sentence with what helps.
FrameworkElement MakeReadPart(const Read& read, Surface surface = Surface::Page);
// Puts `text` on the clipboard. A secret stays out of its history and off the
// person's other devices. False: the system refused it, and nothing was copied.
bool Copy(const hstring& text, bool secret = false);
// How much larger than usual the person has the system write.
double TextScale();
// "Offline · Updated 3 hr. ago"
hstring StaleLine(const ReadView& view);
// The nought of the digits the app writes its numbers in: '0', U+0660 in most Arabic,
// U+06F0 in Persian. A page has one kind, so every number goes through these functions,
// MoneyText or Shell/Words.h, never through to_wstring alone.
char32_t LanguageZero();
// The numbers of `text` in those digits.
hstring OwnDigits(std::string_view text);
// "1,204"
hstring CountText(int64_t count);
// Whether the app's language is written from right to left.
bool ReadsFromRight();
// Whether the sidecar's pages and sheets are laid out from right to left: where it is,
// and in a preview that asks for it before the shell opens.
bool LaidOutFromRight();
void PreviewFromRight();
// The amount in the person's language, rounded for its use (KitRules.h MoneyFor).
hstring MoneyText(int64_t nanoUsd, MoneyForm form);

// A text that grows as it is read, an answer or a log: what comes is added to what
// stands there.
class StreamedText {
 public:
  StreamedText();
  FrameworkElement root() const { return block_; }
  // `key` is the row's, whose view draws one row after another.
  void Show(const std::string& key, const ListText& text);

 private:
  winrt::Microsoft::UI::Xaml::Controls::TextBlock block_{nullptr};
  TextGrowth growth_;
};

// ---- a sheet and a question ----------------------------------------------------

// Before what can't be undone or costs money. Cancel has the focus.
struct Question {
  // it asks: "Delete limiter-fix?"
  hstring title;
  // what goes and what stays, in full
  hstring text;
  // it names the act, never "OK"
  Action action;
};
// `body` shows its text. The act is off until the caller turns it on, once the question is
// up: so the keyboard starts at Cancel, and an Enter meant for what was there before answers
// nothing.
winrt::Microsoft::UI::Xaml::Controls::ContentDialog MakeQuestion(
    const winrt::Microsoft::UI::Xaml::XamlRoot& root, const Question& question, const FrameworkElement& body);
// One choice over a page, or something to read. Its column takes Surface::Sheet.
winrt::Microsoft::UI::Xaml::Controls::ContentDialog MakeSheet(
    const winrt::Microsoft::UI::Xaml::XamlRoot& root, const hstring& title,
    const std::shared_ptr<Column>& column);

// A review or a short form over a page, with the button that does it. It stays open
// until Close, or until the person leaves it; `closed` runs after either.
class Sheet {
 public:
  static std::shared_ptr<Sheet> Make(const winrt::Microsoft::UI::Xaml::XamlRoot& root, const hstring& title,
                                     const std::shared_ptr<Column>& column, Action action,
                                     std::function<void()> closed = {}, const FrameworkElement& body = nullptr);
  const winrt::Microsoft::UI::Xaml::Controls::ContentDialog& dialog() const { return dialog_; }
  // The button as it stands. Busy shows that it works, and takes no press.
  void SetAction(Action action);
  void SetTitle(const hstring& title);
  // The words of what leaves it, "" for the kit's own; the button's where that leaves it,
  // which then stands alone. `can` false: the person can't leave it now, and nothing that
  // would is shown.
  void SetLeave(const hstring& label, bool can);
  // What it gives is here this once, and wasn't taken yet: neither Escape nor a click outside
  // leaves it, its button does.
  void SetGivesOnce(bool gives);
  void Close();

 private:
  Sheet() = default;

  winrt::Microsoft::UI::Xaml::Controls::ContentDialog dialog_{nullptr};
  winrt::Microsoft::UI::Xaml::Controls::ProgressBar working_{nullptr};
  Action action_;
  hstring leave_;
  bool canLeave_ = true;
  bool givesOnce_ = false;
  // itself, while the dialog is open
  std::shared_ptr<Sheet> open_;
};

}  // namespace urnw::sidecar::kit
