// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/FileDocumentSamples.h"

#include <utility>

namespace urnw::sidecar::bot {

namespace {

const std::vector<std::string> kColors{"#D64545", "#E0B000", "#2E8B57", "#2F6FDE", "#000000", "#FFFFFF"};

// The rows of a page, each with an id of its own.
class Rows {
 public:
  urnet::FilePageRow& Add(const char* kind, std::string text = {}, int64_t level = 0) {
    urnet::FilePageRow row;
    row.id = static_cast<int64_t>(rows_.size()) + 1;
    row.revision = 1;
    row.kind_id = kind;
    row.text = std::move(text);
    row.level = level;
    row.can_edit = true;
    rows_.push_back(std::move(row));
    return rows_.back();
  }
  // `words` of the last row look like `kind`.
  void Mark(const std::string& words, const char* kind, const std::string& target = {}) {
    urnet::FilePageRow& row = rows_.back();
    urnet::FileMark mark;
    mark.kind_id = kind;
    mark.start = static_cast<int64_t>(row.text.find(words));
    mark.end = mark.start + static_cast<int64_t>(words.size());
    mark.target = target;
    if (!row.marks) row.marks.emplace();
    row.marks->push_back(std::move(mark));
  }
  std::vector<urnet::FilePageRow> Take() { return std::move(rows_); }

 private:
  std::vector<urnet::FilePageRow> rows_;
};

FileDocumentSample PageOf(const char* name, const char* path, const char* kind, Rows rows) {
  FileDocumentSample sample{.name = name, .path = path};
  FileSample shown{.rows = rows.Take()};
  urnet::FileDocument& document = sample.document;
  document.kind_id = kind;
  document.shows_id = urnet::FileDocumentShowsPage;
  document.revision = 1;
  document.byte_count = 5'212;
  document.can_open_elsewhere = true;
  document.page.emplace();
  document.page->row_count = static_cast<int64_t>(shown.rows.size());
  document.page->selected_row_id = 3;
  document.page->selected_row = 2;
  document.page->selected_kind_id = shown.rows.size() < 3 ? std::string() : shown.rows[2].kind_id;
  document.page->can_indent = true;
  sample.rows = std::make_shared<const FileSample>(std::move(shown));
  return sample;
}

FileDocumentSample Markdown() {
  Rows rows;
  rows.Add(urnet::FileRowHeading, "Release checklist", 1);
  rows.Add(urnet::FileRowText, "What must be true before version 2 goes out. Dana signs off, see the plan.");
  rows.Mark("must", urnet::FileMarkBold);
  rows.Mark("the plan", urnet::FileMarkLink, "https://example.com/plan");
  rows.Add(urnet::FileRowHeading, "Before the day", 2);
  rows.Add(urnet::FileRowCheck, "Read the change log once more").is_checked = true;
  rows.Add(urnet::FileRowCheck, "Try the installer on a clean computer, with a name for the folder that has spaces and "
                                "letters of another language in it");
  rows.Add(urnet::FileRowBullet, "Mail the testers");
  rows.Add(urnet::FileRowBullet, "with the date").indent = 1;
  urnet::FilePageRow& table = rows.Add(urnet::FileRowTable);
  table.row_count = 3;
  table.column_count = 2;
  table.cells.emplace();
  const char* words[]{"Who", "What", "Dana", "Installer", "Sam", "Texts in other languages"};
  for (int64_t at = 0; at < 6; ++at) {
    urnet::FilePageCell cell;
    cell.row = at / 2;
    cell.column = at % 2;
    cell.column_count = 1;
    cell.text = words[at];
    cell.can_edit = true;
    table.cells->push_back(cell);
  }
  rows.Add(urnet::FileRowCode, "ur build --all\nur test --all").language = "sh";
  rows.Add(urnet::FileRowLine);
  rows.Add(urnet::FileRowText, "Anything else goes into the next version.").quote = 1;
  FileDocumentSample sample = PageOf("bot.file-page", "/home/dana/projects/website/checklist.md",
                                     urnet::FileDocumentMarkdown, std::move(rows));
  sample.document.can_show_source = true;
  return sample;
}

FileDocumentSample Word() {
  Rows rows;
  rows.Add(urnet::FileRowHeading, "Offer", 1);
  rows.Add(urnet::FileRowText, "We offer the work described below for a fixed price.");
  rows.Mark("fixed price", urnet::FileMarkUnderline);
  rows.Add(urnet::FileRowNumber, "Design").label = "1.";
  rows.Add(urnet::FileRowNumber, "Build").label = "2.";
  urnet::FilePageRow& kept = rows.Add(urnet::FileRowKept);
  kept.kept_id = "charts";
  kept.can_edit = false;
  FileDocumentSample sample =
      PageOf("bot.file-document", "/home/dana/Documents/Offer.docx", urnet::FileDocumentWord, std::move(rows));
  sample.document.page->can_underline = true;
  sample.document.kept_ids = {"changes", "comments", "charts"};
  return sample;
}

FileDocumentSample Workbook() {
  FileDocumentSample sample{.name = "bot.file-workbook", .path = "/home/dana/Documents/Costs.xlsx"};
  urnet::FileDocument& document = sample.document;
  document.kind_id = urnet::FileDocumentWorkbook;
  document.shows_id = urnet::FileDocumentShowsGrid;
  document.revision = 1;
  document.can_open_elsewhere = true;
  document.kept_ids = {"charts", "macros"};
  urnet::FileGrid& grid = document.grid.emplace();
  grid.sheets.emplace();
  for (const char* name : {"2026", "2025", "Rates"}) {
    urnet::FileSheet sheet;
    sheet.id = static_cast<int64_t>(grid.sheets->size()) + 1;
    sheet.name = name;
    grid.sheets->push_back(sheet);
  }
  grid.sheet_id = 1;
  grid.row_count = grid.filled_row_count = 40;
  grid.column_count = 8;
  grid.filled_column_count = 4;
  grid.frozen_row_count = grid.frozen_column_count = 1;
  grid.columns.emplace();
  for (int64_t at = 0; at < grid.column_count; ++at) {
    urnet::FileColumn column;
    column.name = std::string(1, static_cast<char>('A' + at));
    column.width = at == 0 ? 24 : 12;
    grid.columns->push_back(column);
  }
  grid.row = 4;
  grid.column = 3;
  grid.cell = "D5";
  grid.input = "=B5*C5";
  grid.result = "1,250.00";
  grid.old_count = 2;
  grid.can_change_rows = grid.can_change_columns = grid.can_change_sheets = true;
  FileSample shown;
  for (int64_t row = 0; row < grid.row_count; ++row) {
    urnet::FileGridRow line;
    line.row = row;
    line.cells.emplace();
    const std::string number = std::to_string(row);
    const char* heads[]{"What", "Hours", "Rate", "Cost"};
    for (int64_t column = 0; column < 4; ++column) {
      urnet::FileGridCell cell;
      cell.column = column;
      cell.row_count = cell.column_count = 1;
      cell.is_bold = row == 0;
      cell.align_id = column == 0 ? "left" : "right";
      cell.text = row == 0      ? heads[column]
                  : column == 0 ? "Work package " + number
                  : column == 1 ? number + "0"
                  : column == 2 ? "31.25"
                                : "1,250.00";
      cell.is_error = row == 7 && column == 3;
      if (cell.is_error) cell.text = "#REF!";
      cell.is_old = (row == 9 || row == 10) && column == 3;
      line.cells->push_back(cell);
    }
    shown.cells.push_back(std::move(line));
  }
  sample.rows = std::make_shared<const FileSample>(std::move(shown));
  return sample;
}

FileDocumentSample Picture() {
  FileDocumentSample sample{.name = "bot.file-picture", .path = "/home/dana/Pictures/desk.heic"};
  urnet::FileDocument& document = sample.document;
  document.kind_id = urnet::FileDocumentPicture;
  document.shows_id = urnet::FileDocumentShowsPicture;
  document.revision = 1;
  document.can_open_elsewhere = true;
  urnet::FilePicture& picture = document.picture.emplace();
  picture.format_id = "heic";
  picture.width = picture.full_width = 512;
  picture.height = picture.full_height = 512;
  picture.has_location = true;
  picture.saves_as = "desk.jpg";
  picture.file_revision = 1;
  picture.colors = kColors;
  picture.widths = {2, 5, 10};
  picture.marks.emplace();
  const auto mark = [&](const char* kind, const char* color, std::vector<int64_t> points) {
    urnet::FilePictureMark made;
    made.kind_id = kind;
    made.color = color;
    made.width = 5;
    made.points = std::move(points);
    picture.marks->push_back(std::move(made));
  };
  mark(urnet::FilePictureArrow, "#D64545", {60, 440, 210, 300});
  mark(urnet::FilePictureBox, "#2F6FDE", {220, 180, 400, 320});
  mark(urnet::FilePictureBlur, "", {30, 40, 200, 120});
  sample.rows = std::make_shared<const FileSample>(FileSample{.picture = urnet::renderIdenticonPng({'d', 'e', 's', 'k'}, 512)});
  return sample;
}

FileDocumentSample Pdf() {
  FileDocumentSample sample{.name = "bot.file-pdf", .path = "/home/dana/Documents/Application form.pdf"};
  urnet::FileDocument& document = sample.document;
  document.kind_id = urnet::FileDocumentPdf;
  document.shows_id = urnet::FileDocumentShowsPdf;
  document.revision = 1;
  document.can_open_elsewhere = true;
  urnet::FilePdf& pdf = document.pdf.emplace();
  pdf.file_revision = 1;
  pdf.colors = kColors;
  pdf.widths = {1, 2, 4};
  pdf.pages.emplace();
  for (int page = 0; page < 3; ++page) {
    urnet::FilePdfPage made;
    made.width = 595;
    made.height = 842;
    pdf.pages->push_back(made);
  }
  pdf.fields.emplace();
  const auto addField = [&](const char* name, const char* label, const char* kind, double top) -> urnet::FilePdfField& {
    urnet::FilePdfField made;
    made.name = name;
    made.label = label;
    made.kind_id = kind;
    made.left = 160;
    made.top = top;
    made.right = 420;
    made.bottom = top + 20;
    made.can_edit = true;
    pdf.fields->push_back(std::move(made));
    return pdf.fields->back();
  };
  urnet::FilePdfField& name = addField("name", "Full name", urnet::FilePdfFieldText, 120);
  name.value = "Dana Ahmadi";
  name.is_required = true;
  urnet::FilePdfField& why = addField("why", "Why do you apply?", urnet::FilePdfFieldText, 160);
  why.is_long = true;
  why.bottom = 260;
  why.value = "I would like to work on software that people can trust.";
  for (const char* day : {"Weekdays", "Weekends"}) {
    urnet::FilePdfField& when = addField("when", "When", urnet::FilePdfFieldRadio, day[4] == 'd' ? 280 : 304);
    when.on_value = day;
    when.right = when.left + 16;
    when.bottom = when.top + 16;
    when.value = "Weekdays";
  }
  urnet::FilePdfField& country = addField("country", "Country", urnet::FilePdfFieldChoice, 330);
  country.options = {"Austria", "Germany", "Switzerland"};
  country.value = "Austria";
  urnet::FilePdfField& agrees = addField("agrees", "I have read the terms", urnet::FilePdfFieldCheck, 360);
  agrees.on_value = agrees.value = "Yes";
  agrees.right = agrees.left + 16;
  agrees.bottom = agrees.top + 16;
  pdf.added.emplace();
  urnet::FilePdfAdded note;
  note.id = 1;
  note.is_note = true;
  note.text = "Ask Sam about the date";
  note.left = 440;
  note.top = 120;
  note.right = 460;
  note.bottom = 140;
  pdf.added->push_back(note);
  sample.rows = std::make_shared<const FileSample>();
  return sample;
}

FileDocumentSample Facts() {
  FileDocumentSample sample{.name = "bot.file-facts", .path = "/home/dana/Videos/demo.mp4"};
  sample.document.kind_id = urnet::FileDocumentOther;
  sample.document.shows_id = urnet::FileDocumentShowsFacts;
  sample.document.revision = 1;
  sample.document.byte_count = 48'310'224;
  sample.document.can_open_elsewhere = true;
  sample.document.media_type = "video/mp4";
  sample.editable = false;
  sample.rows = std::make_shared<const FileSample>();
  return sample;
}

}  // namespace

void FileDocumentSample::Fill(urnet::FileEditorView& view) const {
  view.path = path;
  view.file->path = path;
  view.document = document;
  view.editable = view.dirty = view.can_save = view.can_undo = view.can_discard = editable;
}

std::vector<FileDocumentSample> FileDocumentSamples() {
  std::vector<FileDocumentSample> samples{Markdown(), Word(), Workbook(), Picture(), Pdf(), Facts()};
  FileDocumentSample signedFile = Pdf();
  signedFile.name = "bot.file-pdf-signed";
  signedFile.document.read_only_id = "signed";
  signedFile.editable = false;
  for (urnet::FilePdfField& field : *signedFile.document.pdf->fields) field.can_edit = false;
  samples.push_back(std::move(signedFile));
  FileDocumentSample refused = Word();
  refused.name = "bot.file-refused";
  refused.document.refused_id = "kept";
  samples.push_back(std::move(refused));
  FileDocumentSample out = Workbook();
  out.name = "bot.file-elsewhere";
  out.document.elsewhere_id = urnet::FileElsewhereOut;
  samples.push_back(std::move(out));
  return samples;
}

}  // namespace urnw::sidecar::bot
