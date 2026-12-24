// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// Earnings › Top 200 › Sign fleet binding (support inbox 7934; factury
// support/plans/top200-in-app-signing.md). A provider could not produce the
// device signature the ur.io Top 200 page asks for: the SDK's
// SignSnFleetBinding had no caller in the app. The decisions are
// App/Top200Binding.h, run as a C++ spec (app/tools/top200-sign-tests.cpp)
// against sn's fleet_sign_test.go vector; the sheet, the card's button and the
// urnetwork://top200/sign link cannot be built off Windows, so what they must
// keep doing is checked on their source. It builds with the committed
// nlohmann/json, as the other readers of JSON do.

// Compile the spec against App/Top200Binding.h. `mutate`, when set, rewrites a
// copy of the header for a negative control.
func top200SignTestProgram(t *testing.T, mutate func(string) string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("top 200 sign tests require a C++20 compiler: ", err)
	}
	jsonFlags := provideJsonFlags(t)
	root := tests.RepositoryRoot(t)
	includeDir := t.TempDir()
	source, err := os.ReadFile(filepath.Join(root, "app", "src", "App", "Top200Binding.h"))
	if err != nil {
		t.Fatal(err)
	}
	content := tests.Lf(string(source))
	if mutate != nil {
		changed := mutate(content)
		if changed == content {
			t.Fatal("negative control did not change the production Top200Binding.h")
		}
		content = changed
	}
	if err := os.WriteFile(filepath.Join(includeDir, "Top200Binding.h"), []byte(content), 0600); err != nil {
		t.Fatal(err)
	}
	program := filepath.Join(includeDir, "top200-sign-tests")
	args := []string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + includeDir}
	args = append(args, jsonFlags...)
	args = append(args, filepath.Join(root, "app", "tools", "top200-sign-tests.cpp"), "-o", program)
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build top 200 sign tests: %v\n%s", err, output)
	}
	return program
}

func TestTop200SignSpec(t *testing.T) {
	t.Parallel()
	project := tests.ReadAppSource(t, "App.vcxproj")
	for _, want := range []string{
		`<ClInclude Include="Top200Binding.h" />`,
		`<ClInclude Include="Top200SignSheet.h" />`,
		`<ClCompile Include="Top200SignSheet.cpp" />`,
	} {
		if !strings.Contains(project, want) {
			t.Errorf("App.vcxproj does not list %s", want)
		}
	}
	program := top200SignTestProgram(t, nil)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("top 200 sign: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// Each defect below is a looser check or a different payload. Put it back, and
// the spec must fail naming the case it breaks.
func TestTop200SignSpecDetectsEachDefectPutBack(t *testing.T) {
	t.Parallel()
	cases := []struct {
		name string
		old  string
		new  string
		want string
	}{
		{
			// the SDK compares only the client id: without this the app signs a
			// binding naming another key, into a signature that never verifies
			name: "the client key is not compared",
			old:  "      detail::Lower(binding.clientKey) != detail::Lower(deviceClientKeyHex)) {",
			new:  "      false) {",
			want: "another client key",
		},
		{
			name: "any object with the 11 fields is a binding",
			old:  "  if (document.size() != 11) return check;\n",
			new:  "",
			want: "a twelfth field",
		},
		{
			name: "a field named twice is read as its last value",
			old:  "|| duplicate) return check;",
			new:  ") return check;",
			want: "a field named twice",
		},
		{
			name: "fields are found whatever their case",
			old:  "    const auto it = document.find(name);\n    return it == document.end() ? nullptr : &*it;\n",
			new:  "    for (auto it = document.begin(); it != document.end(); ++it) {\n      if (detail::Lower(it.key()) == name) return &*it;\n    }\n    return nullptr;\n",
			want: "a field spelled in another case",
		},
		{
			name: "text before the object is skipped",
			old:  "  if (check.trimmed.front() != '{') return check;\n",
			new:  "",
			want: "a UTF-8 byte order mark before the object",
		},
		{
			name: "the epochs are not ordered",
			old:  " ||\n        *toValue < *fromValue) {",
			new:  ") {",
			want: "valid_to_epoch before valid_from_epoch",
		},
		{
			name: "the payload re-serializes the binding",
			old:  "  payload += trimmedBinding;\n",
			new:  "  payload += nlohmann::json::parse(trimmedBinding).dump();\n",
			want: "keeps the binding's own spacing",
		},
		{
			name: "the signer runs for any binding",
			old:  "  if (check.verdict != Verdict::Valid) return result;\n",
			new:  "",
			want: "never called",
		},
		{
			name: "a link's binding has no length limit",
			old:  "encoded->size() > kMaxLinkBindingLength",
			new:  "false",
			want: "over 4096 characters",
		},
		{
			name: "a link's binding need not be UTF-8",
			old:  "!decoded || !detail::IsUtf8(*decoded)",
			new:  "!decoded",
			want: "not UTF-8",
		},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			t.Parallel()
			program := top200SignTestProgram(t, func(source string) string {
				if strings.Count(source, c.old) != 1 {
					t.Fatalf("negative control expects exactly one %q in Top200Binding.h", c.old)
				}
				return strings.Replace(source, c.old, c.new, 1)
			})
			output, err := exec.Command(program).CombinedOutput()
			if err == nil || !strings.Contains(string(output), c.want) {
				t.Fatalf("negative control was not detected (want %q): %v\n%s", c.want, err, output)
			}
		})
	}
}
