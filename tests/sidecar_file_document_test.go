// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
)

// The file page for what is more than its text: Markdown, tables, workbooks, documents,
// pictures and PDF files. What the ids are called and where things stand on the screen
// (App/Sidecar/Core/FileDocumentWords.h, FileDocumentPlaces.h) runs as a C++ spec, with
// negative controls that rewrite a copy of a header; the rest is how the views ask the sdk.

func sidecarFileProgram(t *testing.T, header string, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("the sidecar file spec requires a C++20 compiler: ", err)
	}
	root := RepositoryRoot(t)
	dir := t.TempDir()
	copied := filepath.Join(dir, "Sidecar", "Core")
	if err := os.MkdirAll(copied, 0700); err != nil {
		t.Fatal(err)
	}
	for _, name := range []string{"FileDocumentWords.h", "FileDocumentPlaces.h"} {
		source, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "Sidecar", "Core", name))
		if err != nil {
			t.Fatal(err)
		}
		content := string(source)
		if name == header {
			content = mutate(content)
		}
		if err := os.WriteFile(filepath.Join(copied, name), []byte(content), 0600); err != nil {
			t.Fatal(err)
		}
	}
	program := filepath.Join(dir, "sidecar-file-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I"+dir,
		filepath.Join(root, "app", "tools", "sidecar-file-tests.cpp"), "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build sidecar-file-tests.cpp: %v\n%s", err, output)
	}
	return program
}

func TestSidecarFileDocument(t *testing.T) {
	output, err := exec.Command(sidecarFileProgram(t, "", nil)).CombinedOutput()
	if err != nil {
		t.Fatalf("sidecar file: %v\n%s", err, output)
	}
	t.Logf("%s", output)
}

// Each control breaks one thing, and the spec must say which.
func TestSidecarFileDocumentRejects(t *testing.T) {
	for _, control := range []struct{ name, header, old, replacement, want string }{
		{"a hidden row that is drawn", "FileDocumentPlaces.h", "return std::ranges::binary_search(hidden_, row);", "return row < 0;",
			"FAIL rows that were read again are as they are now"},
		{"a letter cut in two", "FileDocumentPlaces.h", "(static_cast<unsigned char>(text[at]) & 0xC0) == 0x80", "false", "FAIL a letter is never cut in two"},
		{"a step into a letter", "FileDocumentPlaces.h", "(text[at + 1] & 0xFC00) == 0xDC00 ? at + 2 : at + 1", "false ? at + 2 : at + 1",
			"FAIL a step goes over a whole letter"},
		{"a picture's place that is copied", "FileDocumentPlaces.h", "} else if (c != kFileObject) {", "} else {",
			"FAIL a picture's place isn't copied as a sign"},
	} {
		t.Run(control.name, func(t *testing.T) {
			program := sidecarFileProgram(t, control.header, func(source string) string {
				return replaceSlowOnce(t, control.header, source, control.old, control.replacement)
			})
			output, err := exec.Command(program).CombinedOutput()
			if err == nil {
				t.Fatalf("negative control was not detected:\n%s", output)
			}
			if !strings.Contains(string(output), control.want) {
				t.Errorf("negative control did not fail %q:\n%s", control.want, output)
			}
		})
	}
}

// The files of the views, without their comments.
func fileDocumentSources(t *testing.T) map[string]string {
	t.Helper()
	sources := map[string]string{}
	for _, name := range []string{"FileDocumentParts", "FileDocumentView", "FileElsewhere", "FileGrid", "FilePage", "FilePageField",
		"FilePageRow", "FilePageSelection", "FilePdf", "FilePdfDraw", "FilePicture"} {
		sources[name] = StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/"+name+".cpp"))
	}
	return sources
}

// The calls of a file go one after the other off the UI thread, in the order of the
// person's acts. So a view has the controller only within what it hands to the queue.
func TestSidecarFileDocumentCallsStandInOneLine(t *testing.T) {
	calls := regexp.MustCompile(`\b(file|caller)\.([a-z]\w+)\(`)
	hands := regexp.MustCompile(`\[[^\[\]]*\]\s*\(\s*const FileCaller& (?:file|caller)\)`)
	count := 0
	for name, source := range fileDocumentSources(t) {
		// it has a PDF file of the system's, and no controller
		if name == "FilePdfDraw" {
			continue
		}
		// each lambda that has the controller, from its head to its last brace
		var within [][2]int
		for _, head := range hands.FindAllStringIndex(source, -1) {
			open := strings.Index(source[head[1]:], "{") + head[1]
			depth, end := 0, open
			for ; end < len(source); end++ {
				switch source[end] {
				case '{':
					depth++
				case '}':
					depth--
				}
				if depth == 0 {
					break
				}
			}
			within = append(within, [2]int{head[0], end})
		}
		// the ends of a selection are asked for by the same act that needs them
		if name == "FilePageSelection" {
			start := strings.Index(source, "FilePage::Ends FilePage::EndsOf(const FileCaller& file")
			if start < 0 {
				t.Fatal("FilePageSelection.cpp has no EndsOf")
			}
			within = append(within, [2]int{start, start + strings.Index(source[start:], "\n}\n")})
		}
		for _, call := range calls.FindAllStringSubmatchIndex(source, -1) {
			count++
			held := false
			for _, span := range within {
				held = held || span[0] <= call[0] && call[0] < span[1]
			}
			if !held {
				t.Errorf("%s.cpp calls %s outside of the queue", name, source[call[4]:call[5]])
			}
		}
	}
	if count < 40 {
		t.Errorf("only %d calls of the file were found", count)
	}
	screen := StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/FileScreen.cpp"))
	ProvideRequire(t, "FileScreen.cpp", screen,
		"Query<FileQueue::Then>([ask](const FileEditor& c) { return ask(*c); }",
		"const auto post = Living(")
}

// An older answer never stands over what was typed since.
func TestSidecarFileDocumentTakesOnlyTheLatestAnswer(t *testing.T) {
	sources := fileDocumentSources(t)
	ProvideRequire(t, "FilePage.cpp", sources["FilePage"], "if (read && latest) self->Take(*read);",
		"if (std::exchange(self->again_, false) || !latest) self->ReadSoon();")
	ProvideRequire(t, "FileGrid.cpp", sources["FileGrid"], "if (read && latest) self->Take(*read);",
		"if (std::exchange(self->again_, false) || !latest) self->ReadSoon();")
	parts := StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/FileDocumentParts.h"))
	ProvideRequire(t, "FileDocumentParts.h", parts, "then(value.get(), number == *acts);")
	act := DefinitionBody(t, "FileDocumentParts.cpp", sources["FileDocumentParts"], "void FileQueue::Act(")
	requireInOrder(t, "FileQueue::Act", act, "++*acts_;", "post_(")
}

// An address in a file opens only through the sheet that shows all of it, and a picture that
// the file only names by an address is never fetched.
func TestSidecarFileDocumentOpensNoAddress(t *testing.T) {
	for name, source := range fileDocumentSources(t) {
		for _, word := range []string{"LaunchUriAsync", "NavigateUri", "UriSource", "HttpClient", "Foundation::Uri", "WebView"} {
			if strings.Contains(source, word) {
				t.Errorf("%s.cpp has %s: an address in a file is followed by the person's sheet alone", name, word)
			}
		}
		if name != "FileElsewhere" && strings.Contains(source, "ShellExecute") {
			t.Errorf("%s.cpp starts another app", name)
		}
	}
	screen := StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/FileScreen.cpp"))
	body := memberBody(t, screen, "void MakeDocument(std::shared_ptr<const FileSample> sample) {")
	requireInOrder(t, "MakeDocument", body, ".follow = Living(", "burner::AskLink(context(), root().XamlRoot(), address,")
	row := fileDocumentSources(t)["FilePageRow"]
	picture := DefinitionBody(t, "FilePageRow.cpp", row, "kit::FrameworkElement FilePageRow::MakePicture(")
	ProvideRequire(t, "MakePicture", picture, "row.picture_key.empty()")
}

// What the file refused is said for six seconds, and what it can't do says why.
func TestSidecarFileDocumentSaysWhy(t *testing.T) {
	view := fileDocumentSources(t)["FileDocumentView"]
	ProvideRequire(t, "FileDocumentView.cpp", view, "constexpr std::chrono::seconds kRefusedFor{6};",
		"FileReadOnlyKey(document.read_only_id)", "FileRefusedKey(refused_)", "Loc(\"file_doc_elsewhere_out\")",
		"Loc(\"file_doc_elsewhere_back\")", "Loc(\"file_doc_bring_back\")")
	show := DefinitionBody(t, "FileDocumentView.cpp", view, "bool FileDocumentView::Show(")
	requireInOrder(t, "Show", show, "refusedEnds_.Stop();", "refusedEnds_.Start();", "DrawHead();")
}

// Everything that was typed is in the file before Save, Undo, a copy, Back and another view.
func TestSidecarFileDocumentSendsWhatWasTyped(t *testing.T) {
	screen := StripComments(ReadAppSource(t, "Sidecar/Areas/Bot/FileScreen.cpp"))
	flush := memberBody(t, screen, "void Flush() {")
	ProvideRequire(t, "Flush", flush, "field_->Flush();", "document_->Flush();")
	for _, act := range []struct{ head, call string }{
		{"void Undo(bool forward) {", "c->history("},
		{"void Save(const std::string& choice) {", "c->save("},
		{"void Leave(bool discards) {", "c->back("},
	} {
		requireInOrder(t, act.head, memberBody(t, screen, act.head), "Flush();", act.call)
	}
	views := fileDocumentSources(t)
	head := DefinitionBody(t, "FileDocumentView.cpp", views["FileDocumentView"], "void FileDocumentView::DrawHead(")
	requireInOrder(t, "Page and Text", head, "self->Flush();", "file.showSource(source);")
	all := DefinitionBody(t, "FileDocumentView.cpp", views["FileDocumentView"], "void FileDocumentView::Flush(")
	ProvideRequire(t, "Flush", all, "page_->Flush();", "grid_->Flush();", "pdf_->Flush();")
}

// The other app gets a private copy out of a folder that holds nothing else, once for each,
// and Windows never runs what stands there.
func TestSidecarFileDocumentElsewhere(t *testing.T) {
	source := fileDocumentSources(t)["FileElsewhere"]
	ProvideRequire(t, "FileElsewhere.cpp", source, `/ L"file_copies"`)
	if n := strings.Count(ReadAppSource(t, "Sidecar/Areas/Burner/MailFileSheet.cpp"), "file_copies"); n != 0 {
		t.Error("another page uses the folder of the copies")
	}
	opens := DefinitionBody(t, "FileElsewhere.cpp", source, "bool OpenCopy(")
	requireInOrder(t, "OpenCopy", opens, "if (!IsCopy(path)) return false;", `L"open" : L"openas"`)
	shows := DefinitionBody(t, "FileElsewhere.cpp", source, "bool OnlyShows(")
	requireInOrder(t, "OnlyShows", shows, "AssocIsDangerous(kind.c_str())) return false;", "if (isKnown) return true;")
	hands := DefinitionBody(t, "FileElsewhere.cpp", source, "void FileElsewhere::Show(")
	requireInOrder(t, "Show", hands, "std::exchange(handed_, document.elsewhere_path) == document.elsewhere_path", "std::thread(")
	listens := DefinitionBody(t, "FileElsewhere.cpp", source, "void FileElsewhere::Listen(")
	requireInOrder(t, "Listen", listens, "InputActivationState::Activated", "self->BringBack();")
}

// A picture that the shared code can't read goes to it as a PNG file or as nothing, and a
// blurred part is never the clear pixels for want of the others.
func TestSidecarFileDocumentPicture(t *testing.T) {
	picture := fileDocumentSources(t)["FilePicture"]
	opens := DefinitionBody(t, "FilePicture.cpp", picture, "void FilePicture::OpenPicture(")
	requireInOrder(t, "OpenPicture", opens, "OpenFileImage(", "caller.putPicture(png.data(),")
	mark := DefinitionBody(t, "FilePicture.cpp", picture, "void FilePicture::DrawMark(")
	requireInOrder(t, "DrawMark", mark, "if (image_.blurred) {", "MakeImage(image_.blurred)", "cover.Fill(")
	if strings.Contains(mark, "MakeImage(image_.whole)") {
		t.Error("a blurred part shows the clear picture")
	}
	pdf := fileDocumentSources(t)["FilePdf"]
	words := DefinitionBody(t, "FilePdf.cpp", pdf, "void FilePdf::PaintWords(")
	requireInOrder(t, "PaintWords", words, "std::exchange(painted_, asked) == asked", "PaintFileWords(",
		"words.text != painted.text", "caller.putWords(png.data(),")
	marks := DefinitionBody(t, "FilePdf.cpp", pdf, "void FilePdf::DrawMarks(")
	ProvideRequire(t, "DrawMarks", marks, "field.is_secret ?")
}

// Several rows change in one act, and Cut takes out only what the clipboard has.
func TestSidecarFileDocumentSelection(t *testing.T) {
	source := fileDocumentSources(t)["FilePageSelection"]
	replace := DefinitionBody(t, "FilePageSelection.cpp", source, "void FilePage::Replace(")
	requireInOrder(t, "Replace", replace, "waiting_ = true;", "EndsOf(file, span)", "file.editRows(")
	if strings.Contains(replace, "span_.reset") {
		t.Error("what the file may refuse is no longer selected")
	}
	copies := DefinitionBody(t, "FilePageSelection.cpp", source, "void FilePage::CopySelected(")
	requireInOrder(t, "CopySelected", copies, "file.copyRows(", "copy(", `if (cuts && latest && self) self->Replace("");`)
}
