// Executable spec for what a run's thread draws again (App/Sidecar/Areas/Bot/
// ThreadRows.h): a word that streams in touches one row, whatever the thread holds.
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sidecar-bot-tests.cpp -o /tmp/t && /tmp/t
//
// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// windows.h's own names, so that one used for a variable fails here too
#define near
#define far
#define small char
#define interface struct

#include "Sidecar/Areas/Bot/ThreadRows.h"
#include "Sidecar/Core/Evidence.h"

namespace {

using namespace urnw::sidecar;
using namespace urnw::sidecar::bot;

int gFailures = 0;
int gChecks = 0;

void Check(bool condition, const std::string& what) {
  ++gChecks;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << "\n";
  }
}

// the sdk's own shapes (urnetwork_sdk.hpp), as far as the thread reads them
struct Row {
  std::string key{};
  int64_t version = 0;
  bool continues = false;
  std::optional<int> status{};
  std::optional<int> line{};
};
struct ListEdit {
  int64_t start = 0;
  int64_t removed = 0;
  int64_t added = 0;
};
struct List {
  bool reset = false;
  bool has_older = false;
  bool has_newer = false;
  std::string older{};
  std::string newer{};
  std::optional<std::vector<ListEdit>> edits{};
};
struct TextEdit {
  std::string key{};
  bool append = false;
  bool drop = false;
  std::string text{};
};
using Rows = std::optional<std::vector<Row>>;
using Texts = std::optional<std::vector<TextEdit>>;
using Thread = ThreadRows<Row>;

std::string KeyOf(size_t index) { return "row-" + std::to_string(index); }
Row RowOf(const std::string& key, int64_t version = 1) { return {.key = key, .version = version}; }
TextEdit Whole(const std::string& key, const std::string& text) { return {.key = key, .text = text}; }
TextEdit More(const std::string& key, const std::string& text) { return {.key = key, .append = true, .text = text}; }
List Edited(std::vector<ListEdit> edits) { return {.edits = std::move(edits)}; }

Thread::Change Apply(Thread& thread, const List& list, const Rows& rows = {}, const Texts& texts = {}) {
  return thread.Apply(std::optional<List>(list), rows, texts);
}

// A thread of `count` rows, each with its text.
void Fill(Thread& thread, size_t count) {
  std::vector<Row> rows;
  std::vector<TextEdit> texts;
  for (size_t i = 0; i < count; ++i) {
    rows.push_back(RowOf(KeyOf(i)));
    texts.push_back(Whole(KeyOf(i), "text " + std::to_string(i)));
  }
  List list = Edited({{0, 0, static_cast<int64_t>(count)}});
  list.reset = true;
  const Thread::Change change = Apply(thread, list, rows, texts);
  Check(change.rows, "the first rows are given to the list");
  Check(change.grown.empty(), "a row that has just come is not drawn a second time for its text");
}

// Counts what a snapshot draws, as the list and its rows do.
struct Drawing {
  size_t rowCount = 0;
  size_t byteCount = 0;
  size_t blockCount = 0;

  void Draw(const Thread& thread, const Thread::Change& change, GrowingBlocks& blocks) {
    if (change.rows) rowCount += thread.rows().size();
    for (const size_t index : change.grown) {
      ++rowCount;
      const std::string& key = thread.rows()[index]->key;
      for (const std::string_view block : blocks.Next(key, thread.TextOf(key)).blocks) {
        byteCount += block.size();
        ++blockCount;
      }
    }
  }
};

void StreamCases() {
  // the window the sdk gives, and one far past it
  for (const size_t count : {size_t{1}, size_t{200}, size_t{20'000}}) {
    const std::string at = " in a thread of " + std::to_string(count);
    Thread thread;
    Fill(thread, count);
    const std::string last = KeyOf(count - 1);
    const size_t startByteCount = thread.TextOf(last).text.size();
    GrowingBlocks blocks;
    blocks.Next(last, thread.TextOf(last));
    std::vector<const Row*> before;
    for (const auto& row : thread.rows()) before.push_back(row.get());

    Drawing drawn;
    size_t sentByteCount = 0;
    const size_t wordCount = 2'000;
    for (size_t i = 0; i < wordCount; ++i) {
      const std::string word = i % 12 == 11 ? "word\n" : "word ";
      sentByteCount += word.size();
      drawn.Draw(thread, Apply(thread, Edited({}), {}, Texts({More(last, word)})), blocks);
    }
    Check(drawn.rowCount == wordCount, "a word draws one row" + at);
    // a break between two blocks is the line's end they part at
    Check(drawn.byteCount + (drawn.blockCount - wordCount) == sentByteCount, "a word is drawn once, and alone" + at);
    Check(thread.TextOf(last).text.size() == startByteCount + sentByteCount, "the text holds every word" + at);
    bool same = before.size() == thread.rows().size();
    for (size_t i = 0; same && i < before.size(); ++i) same = before[i] == thread.rows()[i].get();
    Check(same, "every row stays the object it was" + at);
  }
}

void ChangeCases() {
  Thread thread;
  Fill(thread, 5);
  Thread::Change change = Apply(thread, Edited({}));
  Check(!change.rows && change.grown.empty(), "a snapshot that says nothing of the rows draws none");

  // the state of a tool's row changed while its output grew
  change = Apply(thread, Edited({{4, 1, 1}}), Rows({RowOf(KeyOf(4), 2)}), Texts({More(KeyOf(4), "!")}));
  Check(change.rows && change.grown.empty(), "a row that changed with its text is drawn once");

  // a new row starts, and the one before still brings its last words
  change = Apply(thread, Edited({{5, 0, 1}}), Rows({RowOf("next")}), Texts({More(KeyOf(4), "."), Whole("next", "a")}));
  Check(change.rows && change.grown == std::vector<size_t>{4}, "the row before a new one still grows");

  // older rows come in above: every place moves
  change = Apply(thread, Edited({{0, 0, 2}}), Rows({RowOf("a"), RowOf("b")}), Texts({Whole("a", "x"), More("next", "b")}));
  Check(change.rows && change.grown == std::vector<size_t>{7}, "a row that grows is found where it stands now");
  Check(thread.TextOf("next").text == "ab", "its text goes on");

  List edge = Edited({});
  edge.has_older = true;
  Check(Apply(thread, edge).rows, "an edge that opens is given to the list");
  edge.older = "loading";
  Check(Apply(thread, edge).rows, "an edge that loads is given to the list");
  Check(!Apply(thread, edge).rows, "an edge as it was is not");

  change = Apply(thread, edge, {}, Texts({More("gone", "x")}));
  Check(!change.rows && change.grown.empty(), "a text of no row draws none");
  edge.edits = {{0, 1, 0}};
  change = Apply(thread, edge, {}, Texts({{.key = "a", .drop = true}}));
  Check(change.rows && change.grown.empty() && thread.TextOf("a").text.empty(), "a row that goes takes its text along");

  change = thread.Apply(std::optional<List>{}, Rows{}, Texts{});
  Check(!change.rows && change.grown.empty(), "no list says nothing");
  change = Apply(thread, {.reset = true});
  Check(change.rows && thread.rows().empty() && thread.TextOf("next").text.empty(), "a reset leaves nothing behind");
}

// The blocks as they stand on the screen.
class Screen {
 public:
  void Draw(const std::string& key, const ListText& text) {
    const GrowingBlocks::Step step = growing_.Next(key, text);
    if (step.anew) blocks_.clear();
    if (blocks_.empty()) blocks_.emplace_back();
    blocks_.back() += step.blocks.front();
    for (size_t i = 1; i < step.blocks.size(); ++i) blocks_.emplace_back(step.blocks[i]);
  }
  size_t count() const { return blocks_.size(); }
  size_t LargestByteCount() const {
    size_t largest = 0;
    for (const std::string& block : blocks_) largest = std::max(largest, block.size());
    return largest;
  }
  std::string Joined() const {
    std::string all;
    for (size_t i = 0; i < blocks_.size(); ++i) all += (i == 0 ? "" : "\n") + blocks_[i];
    return all;
  }

 private:
  GrowingBlocks growing_;
  std::vector<std::string> blocks_;
};

void BlockCases() {
  const std::string line = std::string(70, 'x') + "\n";
  Screen screen;
  ListText text;
  text.beginning = 1;
  // the pieces come as they will: many lines, half a line, and half a character
  for (int i = 0; i < 400; ++i) {
    text.text += i % 40 == 39 ? "\n\n" : i % 4 == 0 ? line + line : i % 4 == 1 ? "half " : i % 4 == 2 ? "\xC3" : "\xA9";
    screen.Draw("answer", text);
  }
  Check(screen.Joined() == text.text, "the blocks read as the one text");
  Check(5 < screen.count() && screen.LargestByteCount() < GrowingBlocks::kBlockByteCount + 200, "no block grows long");

  // many lines at once, as when a thread is opened on a long answer
  text = {};
  for (int i = 0; i < 300; ++i) text.text += line;
  text.beginning = 2;
  screen.Draw("answer", text);
  Check(screen.Joined() == text.text, "a text written anew takes the place of the old");
  Check(10 < screen.count(), "a long text that comes at once is in blocks too");
  screen.Draw("another", {.text = "other", .beginning = 3});
  Check(screen.Joined() == "other" && screen.count() == 1, "another row starts with nothing of the last");
  screen.Draw("line", {.text = std::string(20'000, 'y'), .beginning = 4});
  Check(screen.count() == 1, "a line without an end stays one block");
}

void FoldCases() {
  const auto lastOf = [](std::string_view text) { return FoldedLines(text, 3, true); };
  const auto firstOf = [](std::string_view text) { return FoldedLines(text, 3, false); };
  Check(!lastOf("") && !firstOf(""), "nothing is not folded");
  Check(!lastOf("a\nb\nc") && !firstOf("a\nb\nc\n\n"), "three lines are all of it");
  Check(lastOf("a\nb\nc\nd") == "b\nc\nd", "the last lines of an output");
  Check(lastOf("a\nb\nc\nd\n \n") == "b\nc\nd", "the empty lines at its end do not count");
  Check(firstOf("a\nb\nc\nd") == "a\nb\nc", "the first lines of what was thought");
  Check(lastOf("\n\n\nd") == "\n\nd" && firstOf("\n\n\nd") == "\n\n", "an empty line between counts");
  Check(TrimmedEnd("a \n\n") == "a" && TrimmedEnd("\n ").empty(), "the end is trimmed");
}

void GapCases() {
  Row goesOn = RowOf("b");
  goesOn.continues = true;
  Row status = RowOf("b");
  status.status = 1;
  Row line = RowOf("b");
  line.line = 1;
  Check(GapOver(RowOf("a"), true) == 0, "nothing stands over the first");
  Check(GapOver(RowOf("b"), false) == 12, "two things stand apart");
  Check(GapOver(goesOn, false) == 0, "a text that goes on stands at the one before");
  Check(GapOver(status, false) == 8, "an answer's status stands near it");
  Check(GapOver(line, false) == 8, "a line of the run's stands near what it is about");
}

// What a model's attestation is called, beside others in a line and alone (T38, T42).
void EvidenceCases() {
  struct Case {
    std::string label;
    std::string beside;
    std::string alone;
  };
  const std::vector<Case> cases{{"A2", "bot_run_badge_tee", "bot_run_badge_tee_holder"},
                                {"A1", "bot_run_badge_tee", "bot_run_badge_tee"},
                                {"AP", "bot_run_badge_provider", "bot_run_badge_provider"},
                                {"none", "bot_run_badge_none", "bot_run_badge_none"},
                                {"local", "bot_run_badge_local", "bot_run_badge_local"},
                                {"A3", "", ""},
                                {"a1", "", ""},
                                {"", "", ""}};
  for (const Case& level : cases) {
    Check(EvidenceKey(level.label, false) == level.beside, "evidence beside others: " + level.label);
    Check(EvidenceKey(level.label, true) == level.alone, "evidence alone: " + level.label);
  }
}

}  // namespace

int main() {
  StreamCases();
  ChangeCases();
  BlockCases();
  FoldCases();
  GapCases();
  EvidenceCases();
  std::cout << "sidecar bot: " << gChecks << " checks, " << gFailures << " failed\n";
  return gFailures == 0 ? 0 : 1;
}
