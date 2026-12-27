// Executable spec for a file that is more than plain text: what its ids are called
// (App/Sidecar/Core/FileDocumentWords.h), and where a row's marks, a typed letter, a sheet's
// cells, a stroke and a turned picture stand (App/Sidecar/Core/FileDocumentPlaces.h).
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App sidecar-file-tests.cpp -o /tmp/t && /tmp/t
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

// windows.h's own names, so that one used for a variable fails here too
#define near
#define far
#define small char
#define interface struct

#include "Sidecar/Core/FileDocumentPlaces.h"
#include "Sidecar/Core/FileDocumentWords.h"

namespace {

using namespace urnw::sidecar;

int gFailures = 0;
int gChecks = 0;

void Check(bool condition, const std::string& what) {
  ++gChecks;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << "\n";
  }
}

bool Is(const char* key, std::string_view want) { return key && key == want; }

// the sdk's own shape (urnetwork_sdk.hpp)
struct Mark {
  std::string kind_id;
  int64_t start = 0;
  int64_t end = 0;
  std::string target;
};

void WordCases() {
  std::cout << "[what the ids are called]\n";
  for (const char* id : {"charts", "pivots", "macros", "comments", "changes", "conditional", "validation", "drawings",
                         "headers", "notes", "fields", "scripts"}) {
    Check(Is(FileKeptKey(id), std::string("file_doc_kept_") + id), "what is kept has a name of its own");
  }
  Check(Is(FileKeptKey("a_newer_one"), "file_doc_kept_other"), "what is kept and isn't known here is told too");
  Check(!FileRefusedKey(""), "an act that was done says nothing");
  for (const char* id : {"kept", "shape", "value", "too_large", "name", "letters", "gone"}) {
    Check(Is(FileRefusedKey(id), std::string("file_doc_refused_") + id), "why an act did nothing is told");
  }
  Check(Is(FileRefusedKey("a_newer_one"), "file_doc_refused_gone"), "a refusal that isn't known here is still told");
  Check(!FileReadOnlyKey(""), "a file that can be changed says nothing");
  for (const char* id : {"too_large", "password", "signed", "damaged", "form", "picture"}) {
    Check(Is(FileReadOnlyKey(id), std::string("file_doc_read_only_") + id), "why it can only be read is told");
  }
  for (const char* id : {"text", "heading", "bullet", "number", "check", "code", "table", "line", "picture"}) {
    Check(Is(FileRowKey(id), std::string("file_doc_row_") + id), "a row's kind has a name");
  }
  for (const char* id : {"bold", "italic", "strike", "underline", "code", "link"}) {
    Check(Is(FileStyleKey(id), std::string("file_doc_style_") + id), "a style has a name");
  }
  for (const char* id : {"pen", "highlight", "arrow", "box", "blur"}) {
    Check(Is(FilePictureToolKey(id), std::string("file_doc_") + id), "a tool has a name");
  }
  Check(Is(FileColorKey(0), "file_doc_color_red") && Is(FileColorKey(5), "file_doc_color_white") && !FileColorKey(6),
        "a color is named by its place");
  Check(Is(FileWidthKey(0), "file_doc_width_thin") && Is(FileWidthKey(2), "file_doc_width_wide") && !FileWidthKey(3),
        "a width is named by its place");
  Check(FileColorOf("#1b8308") == FileColor{0x1b, 0x83, 0x08} && FileColorOf("#FFFFFF") == FileColor{255, 255, 255},
        "a color is read");
  Check(!FileColorOf("") && !FileColorOf("red") && !FileColorOf("#12345") && !FileColorOf("#12345g"),
        "what is no color is none");
}

void RunCases() {
  std::cout << "[a row's text in pieces]\n";
  const std::vector<Mark> marks{{"bold", 0, 6, ""}, {"italic", 4, 9, ""}, {"link", 9, 12, "https://example.org"}};
  const auto runs = FileRunsOf(14, marks);
  Check(runs.size() == 5 && runs.front().start == 0 && runs.back().end == 14, "the pieces cover the whole text");
  Check(runs[0].bold && !runs[0].italic && runs[1].bold && runs[1].italic && !runs[2].bold && runs[2].italic,
        "marks that lie over each other are both drawn");
  Check(runs[3].target == 2 && runs[4].target == -1, "a link knows which mark it is");
  Check(FileRunsOf(3, std::vector<Mark>{{"bold", 2, 90, ""}, {"code", 5, 4, ""}}).back() ==
            FileRun{.start = 2, .end = 3, .bold = true},
        "a mark that is out of range is cut to the text");
  Check(FileRunsOf(0, marks).empty(), "an empty row has no pieces");
  Check(FileRunsOf(2, std::vector<Mark>{{"link", 0, 2, ""}}).front().target == -1, "a link that isn't followed leads nowhere");
}

void TypedCases() {
  Check(FileOffsetOf("abc", 2) == 2 && FileOffsetOf("abc", 9) == 3 && FileOffsetOf("", 4) == 0, "the first letters of a text");
  Check(FileOffsetOf("\xC3\xA4\xF0\x9F\x98\x80z", 1) == 2 && FileOffsetOf("\xC3\xA4\xF0\x9F\x98\x80z", 2) == 6,
        "a letter is never cut in two");
  const std::wstring said = L"one  \xD83D\xDE00two";
  Check(FileStepOn(said, 5) == 7 && FileStepBack(said, 7) == 5 && FileStepBack(said, 0) == 0 && FileStepOn(said, 10) == 10,
        "a step goes over a whole letter");
  Check(FileWordOn(said, 0) == 5 && FileWordOn(said, 5) == 10 && FileWordBack(said, 10) == 5 && FileWordBack(said, 5) == 0,
        "a step goes over a whole word");
  Check(FileWordAt(said, 2) == std::pair<size_t, size_t>{0, 3} && FileWordAt(said, 4) == std::pair<size_t, size_t>{4, 4} &&
            FileWordAt(said, 99) == std::pair<size_t, size_t>{5, 10},
        "the word at a place");
  Check(FileRowCopied(std::wstring(L"a") + kFileObject + L"b") == L"ab", "a picture's place isn't copied as a sign");
  std::cout << "[what was typed in a row]\n";
  Check(!FileRowEditOf(L"one", L"one"), "nothing typed is no edit");
  Check(FileRowEditOf(L"one two", L"one and two") == FileRowEdit{4, 4, L"and "}, "letters that came in");
  Check(FileRowEditOf(L"one two", L"one") == FileRowEdit{3, 7, L""}, "letters that went");
  Check(FileRowEditOf(L"aa", L"aaa") == FileRowEdit{2, 2, L"a"}, "the same letter once more");
  const std::wstring smile{static_cast<wchar_t>(0xD83D), static_cast<wchar_t>(0xDE00)};
  const std::wstring grin{static_cast<wchar_t>(0xD83D), static_cast<wchar_t>(0xDE01)};
  Check(FileRowEditOf(L"a" + smile, L"a" + grin) == FileRowEdit{1, 3, grin}, "the halves of a character stay together");
  const std::wstring row{L'a', static_cast<wchar_t>(0x2028), kFileObject, L'b'};
  Check(FileRowToBox(row).size() == row.size() && FileRowToBox(row)[1] == L'\v', "the box has a letter for each of the row's");
  Check(FileRowFromBox(L"a\vb\rc") == std::wstring{L'a', static_cast<wchar_t>(0x2028), L'b', L'\n', L'c'},
        "a line that goes on and a new row are told apart");
  Check(FileOneLineEnd(L"a\r\nb\rc\n") == L"a\nb\nc\n", "copied lines end with one letter");
}

void StrokeCases() {
  std::cout << "[a stroke as the sdk takes it]\n";
  Check(FilePointsText({{{12, 30}, {14.4, 31.6}}, {{8, 2}}}, false) == "12,30 14,32;8,2", "whole pixels");
  Check(FilePointsText({{{12.5, 30}, {-0.25, 3.057}}}, true) == "12.5,30 -0.25,3.06", "hundredths of a point");
  Check(FilePointsText({{{1.05, 2.9999}}}, true) == "1.05,3", "a nought that counts, and one that doesn't");
  Check(FilePointsText({{}, {{1, 2}}}, false) == "1,2" && FilePointsText({}, false).empty(), "an empty stroke is none");
  Check(FileAreaOf({9, 1}, {2, 40}, 20, 30) == FileArea{2, 1, 9, 30}, "two corners in any order, within the picture");
  Check(FileAreaMoved({2, 2, 6, 6}, 100, -100, 20, 30) == FileArea{16, 0, 20, 4}, "an area moves and keeps its size");
}

void TurnCases() {
  std::cout << "[a picture that was turned and cut]\n";
  // 40 wide and 30 high: where its left top corner and its right bottom one come to stand
  const auto stands = [](int64_t turns, FilePoint first, FilePoint last) {
    const FileTurn turn = FileTurnOf(turns, 40, 30, 0, 0);
    return turn.Of({0, 0}) == first && turn.Of({40, 30}) == last;
  };
  Check(stands(0, {0, 0}, {40, 30}), "as it is");
  Check(stands(1, {30, 0}, {0, 40}), "once to the right");
  Check(stands(2, {40, 30}, {0, 0}), "upside down");
  Check(stands(3, {0, 40}, {30, 0}) && stands(-1, {0, 40}, {30, 0}), "once to the left");
  Check(FileTurnOf(1, 40, 30, 5, 7).Of({0, 0}) == FilePoint{25, -7}, "what was cut is cut after the turn");
}

void GridCases() {
  std::cout << "[a sheet on the screen]\n";
  FileGridColumns columns;
  Check(columns.InSight(0, 100) == FileGridSpan{}, "a sheet without a column shows none");
  columns.Take({50, 0, 100, 70});
  Check(columns.At(0) == 0 && columns.At(50) == 2 && columns.At(149) == 2 && columns.At(900) == 3,
        "the column at a place, past a hidden one");
  Check(columns.Width(0, 3) == 150 && columns.total() == 220, "a cell over several columns");
  Check(columns.InSight(60, 90) == FileGridSpan{2, 4}, "the columns in sight");

  FileGridRows rows;
  rows.Take(100, 20);
  Check(rows.InSight(30, 40) == FileGridSpan{1, 4}, "the rows in sight");
  rows.Hide(0, 50, {2, 3});
  Check(rows.Start(4) == 40 && rows.At(40) == 4 && rows.Height(1, 3) == 20, "a hidden row has no height");
  rows.Hide(0, 3, {});
  Check(!rows.IsHidden(2) && rows.IsHidden(3), "rows that were read again are as they are now");
  rows.Take(4, 20);
  Check(rows.At(500) == 2, "the last row that is drawn");
  rows.Forget();
  Check(rows.total() == 80, "another sheet has its own");

  Check(FileColumnWidth(10, 8, 1'000) == 96 && FileColumnWidth(1, 8, 1'000) == 48 && FileColumnWidth(500, 8, 1'000) == 600,
        "a column's width has a least and a most");
  Check(FileCellsOf(5, 1, 3, 4) == FileCells{3, 1, 3, 4} && FileCellsOf(5, 1, 3, 4).Has(5, 4) &&
            !FileCellsOf(5, 1, 3, 4).Has(6, 4),
        "the cells between two");
}

}  // namespace

int main() {
  WordCases();
  RunCases();
  TypedCases();
  StrokeCases();
  TurnCases();
  GridCases();
  std::cout << "sidecar file: " << gChecks << " checks, " << gFailures << " failed\n";
  return gFailures == 0 ? 0 : 1;
}
