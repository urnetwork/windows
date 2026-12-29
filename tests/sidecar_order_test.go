// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strings"
	"testing"
)

// A code, a date or a number that people compare keeps its order on a page that reads
// from the right: Windows would show "418 302" as "302 418" there. The rule is in
// Core/LeftToRight.h (sidecar-core-tests.cpp). This finds every place of the sidecar's
// screens that shows one and checks that its text goes through the rule.

var (
	// The functions that make a day or a time to show, and those that hand one on.
	orderDates = []string{"DayText", "DateTimeText", "ClockText", "HourText", "MailTime", "MomentText", "MailDayText",
		"DayWords", "MonthWords", "ApprovalFieldText", "DateWords", "TimeOfDayWords", "ModelDayText", "TuningDay",
		// a day to come: a date where Windows has no words for it (Shell/RelativeDay.cpp)
		"RelativeDayText",
		// an approval's value, which may be a time (ApprovalParts.cpp)
		"ValueText"}
	// The fields of the sdk that hold a code or a number to compare.
	orderCodes = []string{"code_text", "number_text", "safety_number", "fingerprint", "Tail"}
	// What makes a date of a time, which only the functions above do.
	orderFormatters = []string{"FormatLocalDate", "FormatLocalDateTime", "FormatLocalTime", "GetDateFormatEx",
		"GetTimeFormatEx", "DateTimeFormatter"}

	// Where a text goes through the rule: into a sentence or a line of facts, or whole
	// into a part of the kit, which draws it with kit::SetText or kit::CodeText.
	orderHolders = map[string]bool{"InSentence": true, "FactsLine": true, "SetText": true, "kit::SetText": true,
		"add": true, "facts.push_back": true, "facts.facts.push_back": true,
		"about.facts.push_back": true, "kit::Facts": true, "kit::End::Value": true,
		"kit::End::Go": true,
		"kit::Words":   true, "kit::Note": true, "kit::SectionTitle": true, ".title =": true, ".text =": true,
		".supporting =": true,
		"code_.Show":    true,
		// the day a browser was last used, for the sentence of SignsOutWords, to which orderOf
		// holds it (ApprovalWords.cpp)
		".day =": true,
		// a waiting device's number in lines, a kit::Words in Code (TeamWaitingScreen.cpp),
		// to which orderOf holds it
		"NumberLines": true,
		// a key's fingerprint as a path, which reads from the left (BotWords.cpp, GitWords.cpp)
		"PathText": true, "GitFingerprintText": true,
		// what a button agrees to, by its words (Shell/ReadThrough.h): only compared, never
		// drawn, so no order is lost there
		".asked =": true, "AskedBy": true}
	// Functions that give a windowed list the title over a day, which it draws with
	// kit::SetText.
	orderTitles = map[string]bool{"DayTitle": true}
	// Plain text that leaves the screen, in a message that is sent and in a login's own
	// notes: marks would stay in it.
	orderPlain = map[string]string{
		"Areas/Burner/ComposeScreen.cpp":  `Format("burner_quote_line"`,
		"Areas/Burner/CategoryScreen.cpp": `Format("burner_rotate_password_note"`,
	}

	// A part of the sdk under a name of its own: orderOf holds what shows it.
	orderNamed = map[string]string{
		"Areas/Bot/GitScreen.cpp": "const auto& shown = *ask.fingerprint;",
	}

	orderShown = regexp.MustCompile(`(?:[^\w:.>](` + strings.Join(orderDates, "|") + `)\(|[\w)\]](?:\.|->)(` +
		strings.Join(orderCodes, "|") + `)\b)`)
	orderFormats   = regexp.MustCompile(`\b(` + strings.Join(orderFormatters, "|") + `)\b\s*\w*\(`)
	orderFunction  = regexp.MustCompile(`(?m)^ *` + orderText + ` (\w+)\(`)
	orderDefined   = regexp.MustCompile(`(?m)^ *` + orderText + ` $`)
	orderCallee    = regexp.MustCompile(`([\w:.>-]*\w)\s*(?:<[\w:, ]*>)?\s*$`)
	orderAssigned  = regexp.MustCompile(`(\.?\w+)\s*$`)
	orderReturned  = regexp.MustCompile(`\breturn\s*$`)
	orderOwnSetter = regexp.MustCompile(`(\w+)\.Text\(\) != (\w+)\) \w+\.Text\((\w+)\)`)
	orderField     = regexp.MustCompile(`\bTextBox (\w+)\b`)
)

// What a function that makes a text gives back.
const orderText = `(?:std::optional<)?(?:kit::)?(?:hstring|std::wstring)>?`

// What only turns one string type into another, or a name into text to show.
var orderWrappers = map[string]bool{"": true, "hstring": true, "kit::hstring": true, "std::wstring": true,
	"winrt::to_hstring": true, "winrt::to_string": true, "NameText": true, "AddressText": true}

// The call, field or variable that takes the text at `at`.
func orderHolder(source string, at int) string {
	depth := 0
	for i := at - 1; i >= 0; i-- {
		before := source[max(0, i-160):i]
		switch c := source[i]; {
		case strings.IndexByte(")]}", c) >= 0:
			depth++
		case strings.IndexByte("([{", c) >= 0 && depth > 0:
			depth--
		case strings.IndexByte("([{", c) >= 0:
			if orderReturned.MatchString(before) {
				return "return"
			}
			name := ""
			if match := orderCallee.FindStringSubmatch(before); match != nil {
				name = match[1]
			}
			if c == '{' && (strings.HasSuffix(strings.TrimSpace(before), ")") || name == "const" || name == "else") {
				return "statement"
			}
			if !orderWrappers[name] {
				return name
			}
		case depth > 0:
		case c == ';':
			return "statement"
		case c == '=' && strings.IndexByte("=!<>", source[i-1]) < 0 && source[i+1] != '=':
			if match := orderAssigned.FindStringSubmatch(before); match != nil {
				return match[1] + " ="
			}
		case c == ' ' && orderReturned.MatchString(source[max(0, i-8):i+1]):
			return "return"
		}
	}
	return "nothing"
}

// Whether a text that a variable holds first, `text = ValueText(...)`, goes through the
// rule wherever its function uses it after `at`: into a sentence, or whole where it is
// `alone`. What makes it alone is held by orderOf.
func orderKept(source string, at int, variable string) bool {
	body, _, _ := strings.Cut(source[at:], "\n}\n")
	uses := strings.Count(body, "*"+variable)
	return 0 < uses && strings.Count(body, variable+"->") == strings.Count(body, variable+"->empty()") &&
		uses == strings.Count(body, "InSentence(*"+variable+")")+strings.Count(body, "alone ? std::wstring{*"+variable+"}")
}

// Every place that shows one, and what is wrong with them.
func orderOf(sources map[string]string) (places, faults []string) {
	names := make([]string, 0, len(sources))
	for name := range sources {
		names = append(names, name)
	}
	sort.Strings(names)
	isDate := map[string]bool{}
	for _, name := range orderDates {
		isDate[name] = true
	}
	for _, name := range names {
		if strings.HasSuffix(name, ".h") {
			continue // read only for its fields
		}
		source := sources[name]
		line := func(at int) int { return strings.Count(source[:at], "\n") + 1 }
		inside := func(at int) string {
			all := orderFunction.FindAllStringSubmatch(source[:at], -1)
			if len(all) == 0 {
				return ""
			}
			return all[len(all)-1][1]
		}
		fault := func(at int, format string, args ...any) {
			faults = append(faults, fmt.Sprintf("%s:%d: ", name, line(at))+fmt.Sprintf(format, args...))
		}
		for _, found := range orderShown.FindAllStringSubmatchIndex(source, -1) {
			at, end := found[2], found[3]
			if at < 0 {
				at, end = found[4], found[5]
				// whether there is one, or the kind of a key, which is a word
				if strings.HasPrefix(source[end:], ".empty()") || strings.HasPrefix(source[end:], "->type_name") ||
					strings.HasPrefix(strings.TrimSpace(source[end:]), "= ") {
					continue
				}
			} else if orderDefined.MatchString(source[strings.LastIndexByte(source[:at], '\n')+1 : at]) {
				continue
			}
			what, holder := source[at:end], orderHolder(source, at)
			places = append(places, fmt.Sprintf("%s:%d %s in %s", name, line(at), what, holder))
			switch {
			case orderHolders[holder]:
				if holder == "kit::Words" && !isDate[what] && !strings.HasPrefix(source[end:], "), kit::WordsUse::Code}") {
					fault(at, "%s is not shown as a code", what)
				}
			case holder == "if" && !isDate[what]:
				// a condition shows nothing
			case orderNamed[name] != "" && strings.HasSuffix(source[:end]+";", orderNamed[name]):
			case holder == "Format" && orderPlain[name] != "" && strings.Contains(source[max(0, at-120):at], orderPlain[name]):
			case (holder == "return" || strings.HasSuffix(holder, " =")) && (isDate[inside(at)] || orderTitles[inside(at)]):
			case strings.HasSuffix(holder, " =") && orderKept(source, end, strings.TrimSuffix(holder, " =")):
			case strings.HasSuffix(holder, " =") &&
				strings.Contains(source[end:], "SetText("+strings.TrimSuffix(holder, " =")+"_, "+strings.TrimSuffix(holder, " =")+")"):
			default:
				fault(at, "%s goes to %s without the rule", what, holder)
			}
		}
		for _, found := range orderFormats.FindAllStringSubmatchIndex(source, -1) {
			if function := inside(found[0]); !isDate[function] && function != "TimeOfDay" {
				fault(found[0], "%s makes a date in %q, which this test doesn't follow", source[found[2]:found[3]], function)
			}
		}
		if name != "Kit/Kit.cpp" {
			// a field holds what the person writes: a mark in it would be theirs
			fields := map[string]bool{}
			for _, declared := range []string{source, sources[strings.TrimSuffix(name, ".cpp")+".h"]} {
				for _, field := range orderField.FindAllStringSubmatch(declared, -1) {
					fields[field[1]] = true
				}
			}
			for _, found := range orderOwnSetter.FindAllStringSubmatchIndex(source, -1) {
				if !fields[source[found[2]:found[3]]] {
					fault(found[0], "a text is set without kit::SetText")
				}
			}
		}
	}
	for _, part := range []struct{ file, holds, means string }{
		{"Kit/Kit.cpp", "shown = hstring{LeftToRightText(text)};", "kit::SetText gives a text without letters its order"},
		{"Kit/Kit.cpp", "if (fromLeft) {\n          block.FlowDirection(xaml::FlowDirection::LeftToRight);",
			"and one that can be copied"},
		{"Kit/WindowedList.cpp", "SetText(title_, at.title);", "the title over a day in a list gets its order"},
		{"Kit/CodeText.cpp", "root_.FlowDirection(xaml::FlowDirection::LeftToRight);", "a code of the kit reads from the left"},
		{"Areas/Burner/BurnerParts.cpp", "button_.FlowDirection(xaml::FlowDirection::LeftToRight);",
			"so does the chip with a sign-in code"},
		{"Areas/Account/TeamWaitingScreen.cpp", "kit::Words{number, kit::WordsUse::Code}",
			"a waiting device's number is shown as a code"},
		{"Areas/Bot/GitScreen.cpp", "kit::Words{PathText(shown.text), kit::WordsUse::Code}",
			"a Git host's fingerprint is shown as a code"},
		{"Areas/Bot/BotWords.cpp", "return LeftToRight(std::wstring{NameText(path)});", "a path reads from the left"},
		{"Areas/Settings/ApprovalParts.cpp", "const bool alone = values.size() == 1 && !field.changes;",
			"an approval's value goes without the rule only where it is the whole text"},
		{"Areas/Settings/ApprovalWords.cpp", "Say(key, InSentence(out.device), InSentence(out.day))",
			"the day a browser was last used goes through the rule into its sentence"},
		{"Areas/Burner/MessageScreen.cpp", `block = kit::MakeText(L"BurnerMessageTextStyle");`,
			"and a line of digits in a message"},
		{"Areas/Burner/MessageScreen.cpp", "for (const TextRun& run : RunsOfBlock(texts)) {",
			"in a message that begins from the right too"},
	} {
		if !strings.Contains(sources[part.file], part.holds) {
			faults = append(faults, part.file+": not so any more: "+part.means)
		}
	}
	return places, faults
}

func orderSources(t *testing.T) map[string]string {
	t.Helper()
	root := RepositoryRoot(t)
	sources := map[string]string{}
	for _, dir := range sidecarSourceDirs(t) {
		files, err := filepath.Glob(filepath.Join(root, dir, "*.cpp"))
		if err != nil {
			t.Fatal(err)
		}
		headers, err := filepath.Glob(filepath.Join(root, dir, "*.h"))
		if err != nil {
			t.Fatal(err)
		}
		for _, file := range append(files, headers...) {
			name, err := filepath.Rel(filepath.Join(root, "app", "src", "App", "Sidecar"), file)
			if err != nil {
				t.Fatal(err)
			}
			data, err := os.ReadFile(file)
			if err != nil {
				t.Fatal(err)
			}
			sources[filepath.ToSlash(name)] = StripComments(strings.ReplaceAll(string(data), "\r\n", "\n"))
		}
	}
	return sources
}

func TestSidecarCodesDatesAndNumbersKeepTheirOrder(t *testing.T) {
	places, faults := orderOf(orderSources(t))
	for _, fault := range faults {
		t.Error(fault)
	}
	// a search that finds nothing would pass
	if len(places) < 40 {
		t.Errorf("found only %d places", len(places))
	}
	t.Logf("%d places:\n%s", len(places), strings.Join(places, "\n"))

	// what a code of someone else's message and an exact text of the kit are drawn with
	for file, key := range map[string]string{"Sidecar/Kit/Kit.xaml": "KitCodeTextStyle",
		"Sidecar/Areas/Burner/Burner.xaml": "BurnerMessageTextStyle"} {
		look := stripXamlComments(ReadAppSource(t, file))
		_, style, found := strings.Cut(look, `<Style x:Key="`+key+`"`)
		style, _, _ = strings.Cut(style, "</Style>")
		if !found || !strings.Contains(style, `Property="FlowDirection" Value="LeftToRight"`) ||
			!strings.Contains(style, `Property="TextAlignment" Value="DetectFromContent"`) {
			t.Errorf("%s: %s doesn't read from the left", file, key)
		}
	}
}

func TestSidecarOrderRejects(t *testing.T) {
	for _, control := range []struct{ name, file, old, replacement, want string }{
		{"a date in a sentence without the rule", "Areas/Storage/StorageScreen.cpp", "InSentence(DayText(ends))",
			"std::wstring{DayText(ends)}", "DayText goes to Say without the rule"},
		{"a day to come in a sentence without the rule", "Shell/MigrationBar.cpp",
			"holder, InSentence(RelativeDayText(bar.days_left))", "holder, std::wstring(RelativeDayText(bar.days_left))",
			"RelativeDayText goes to Say without the rule"},
		{"a browser's last day in a sentence without the rule", "Areas/Settings/ApprovalWords.cpp",
			"InSentence(out.day)", "std::wstring{out.day}", "the day a browser was last used goes through the rule"},
		{"a date that a tooltip takes as it is", "Areas/Support/SupportParts.cpp",
			"InSentence(DateTimeText(message.at_millis))", "DateTimeText(message.at_millis)",
			"DateTimeText goes to winrt::box_value without the rule"},
		{"a safety number as plain words", "Areas/Settings/ApprovalsScreen.cpp",
			"winrt::to_hstring(detail.safety_number), kit::WordsUse::Code}", "winrt::to_hstring(detail.safety_number)}",
			"safety_number is not shown as a code"},
		{"a date made somewhere else", "Areas/Storage/StoragePairScreen.cpp", "winrt::to_hstring(number.number_text)",
			"winrt::to_hstring(FormatLocalDateTime(number.version))", "FormatLocalDateTime makes a date"},
		{"an approval's time beside another line", "Areas/Settings/ApprovalParts.cpp",
			"(alone ? std::wstring{*text} : InSentence(*text))", "std::wstring{*text}",
			"ValueText goes to text = without the rule"},
		{"an approval's new time over the one before", "Areas/Settings/ApprovalParts.cpp",
			"values.size() == 1 && !field.changes", "values.size() == 1",
			"an approval's value goes without the rule only where it is the whole text"},
		{"a Git host's fingerprint as a name", "Areas/Bot/GitScreen.cpp", "PathText(shown.text)", "NameText(shown.text)",
			"a Git host's fingerprint is shown as a code"},
		{"a chip that follows the page", "Areas/Burner/BurnerParts.cpp",
			"button_.FlowDirection(xaml::FlowDirection::LeftToRight);", "", "so does the chip with a sign-in code"},
		{"an area's own way to set a text", "Areas/Burner/MailRow.cpp", "kit::SetText(block, text);",
			"if (block.Text() != text) block.Text(text);", "a text is set without kit::SetText"},
		{"a grid's own way to set a text beside its fields'", "Areas/Bot/FileGrid.cpp", "kit::SetText(text, name);",
			"if (text.Text() != name) text.Text(name);", "a text is set without kit::SetText"},
		{"a message whose blocks are one text each", "Areas/Burner/MessageScreen.cpp",
			"for (const TextRun& run : RunsOfBlock(texts)) {", "for (const TextRun& run : OneRun(texts)) {",
			"in a message that begins from the right too"},
	} {
		t.Run(control.name, func(t *testing.T) {
			sources := orderSources(t)
			if strings.Count(sources[control.file], control.old) != 1 {
				t.Fatalf("%s holds %q %d times", control.file, control.old, strings.Count(sources[control.file], control.old))
			}
			sources[control.file] = strings.Replace(sources[control.file], control.old, control.replacement, 1)
			_, faults := orderOf(sources)
			if all := strings.Join(faults, "\n"); !strings.Contains(all, control.want) {
				t.Errorf("wanted %q, got:\n%s", control.want, all)
			}
		})
	}
}
