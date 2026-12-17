// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"crypto/sha256"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"testing"
	"time"
)

// The update's second signature check (Common/UpdateSignature.h), compiled
// and run by app/tools/update-signature-tests.cpp: SHA-512 and Ed25519 known
// answers, the SHA256SUMS format, and every verdict, with a test key in place
// of the release key. The negative controls rewrite the header and require the
// program to fail.

func updateSignatureRun(t *testing.T, mutate func(string) string) ([]byte, error) {
	t.Helper()
	return updateSignatureRunFile(t, "UpdateSignature.h", mutate)
}

// updateSignatureRunFile builds and runs the tests with one header of
// Common/ (UpdateSignature.h or ReleaseSignatures.h) rewritten by mutate, and
// the shared signature cases of connect/releasesig.
func updateSignatureRunFile(t *testing.T, header string, mutate func(string) string) ([]byte, error) {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("update signature tests require a C++20 compiler: ", err)
	}
	ccompiler, err := exec.LookPath("cc")
	if err != nil {
		t.Fatal("update signature tests require a C compiler for mldsa-native: ", err)
	}
	root := repositoryRoot(t)
	common := filepath.Join(root, "app", "src", "Common")
	mldsa := filepath.Join(root, "app", "third_party", "mldsa-native")
	dir := t.TempDir()
	if mutate != nil {
		copied := filepath.Join(dir, "Common")
		if err := os.Mkdir(copied, 0700); err != nil {
			t.Fatal(err)
		}
		for _, name := range []string{"UpdateSignature.h", "ReleaseSignatures.h"} {
			data, err := os.ReadFile(filepath.Join(common, name))
			if err != nil {
				t.Fatal(err)
			}
			if name == header {
				changed := mutate(string(data))
				if changed == string(data) {
					t.Fatalf("negative control did not change %s", name)
				}
				data = []byte(changed)
			}
			if err := os.WriteFile(filepath.Join(copied, name), data, 0600); err != nil {
				t.Fatal(err)
			}
		}
		common = copied
	}
	object := filepath.Join(dir, "urnw_mldsa87.o")
	buildC := exec.Command(ccompiler, "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror", "-I", filepath.Join(mldsa, "mldsa"),
		"-c", filepath.Join(mldsa, "urnw_mldsa87.c"), "-o", object)
	if output, err := buildC.CombinedOutput(); err != nil {
		t.Fatalf("build mldsa-native: %v\n%s", err, output)
	}
	program := filepath.Join(dir, "update-signature-tests")
	build := exec.Command(compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I"+common, "-I"+mldsa,
		filepath.Join(root, "app", "tools", "update-signature-tests.cpp"), object, "-o", program)
	if output, err := build.CombinedOutput(); err != nil {
		t.Fatalf("build update signature tests: %v\n%s", err, output)
	}
	return exec.Command(program, writeSharedCases(t, dir)).CombinedOutput()
}

// writeSharedCases turns connect/releasesig's shared cases
// (testdata/releasesig-vectors.json) into the plain lines
// update-signature-tests.cpp reads, and returns the file's path.
func writeSharedCases(t *testing.T, dir string) string {
	t.Helper()
	raw, err := os.ReadFile(filepath.Join(repositoryRoot(t), "tests", "testdata", "releasesig-vectors.json"))
	if err != nil {
		t.Fatal(err)
	}
	var vectors struct {
		Keys  map[string][]string `json:"keys"`
		Cases []struct {
			Name            string            `json:"name"`
			Version         string            `json:"version"`
			File            string            `json:"file"`
			RequireBothFrom string            `json:"require_both_from"`
			Sha256Sums      *string           `json:"sha256sums"`
			Sig             *string           `json:"sig"`
			Sigs            *string           `json:"sigs"`
			Want            map[string]string `json:"want"`
		} `json:"cases"`
	}
	if err := json.Unmarshal(raw, &vectors); err != nil {
		t.Fatal(err)
	}
	var out strings.Builder
	for _, kind := range []string{"ed25519", "ml-dsa-87"} {
		for _, key := range vectors.Keys[kind] {
			public, err := base64.StdEncoding.DecodeString(key)
			if err != nil {
				t.Fatal(err)
			}
			fmt.Fprintf(&out, "key %s %s %s\n", kind, releaseKeyId(kind, public), key)
		}
	}
	// the file the cases are about holds "linux build"
	actual := sha256.Sum256([]byte("linux build"))
	field := func(s *string) string {
		if s == nil {
			return "-"
		}
		if *s == "" {
			return "="
		}
		return *s
	}
	for _, c := range vectors.Cases {
		require := c.RequireBothFrom
		if require == "" {
			require = "-"
		}
		fmt.Fprintf(&out, "case %s\nversion %s\nfile %s\nrequire %s\nactual %x\nsums %s\nsig %s\nsigs %s\nwant %s %s %s %s\n",
			c.Name, c.Version, c.File, require, actual, field(c.Sha256Sums), field(c.Sig), field(c.Sigs),
			c.Want["0"], c.Want["1"], c.Want["2"], c.Want["3"])
	}
	path := filepath.Join(dir, "shared-cases.txt")
	if err := os.WriteFile(path, []byte(out.String()), 0600); err != nil {
		t.Fatal(err)
	}
	return path
}

// releaseKeyId is connect/releasesig's: the first 8 bytes of SHA-256(kind, a
// zero byte, public key), hex.
func releaseKeyId(kind string, public []byte) string {
	sum := sha256.Sum256(append(append([]byte(kind), 0), public...))
	return hex.EncodeToString(sum[:8])
}

func TestUpdateSignature(t *testing.T) {
	output, err := updateSignatureRun(t, nil)
	if err != nil || !strings.Contains(string(output), "PASS update-signature-tests") {
		t.Fatalf("update signature tests: %v\n%s", err, output)
	}
}

func TestUpdateSignatureNegativeControls(t *testing.T) {
	controls := map[string]func(string) string{
		"verification always passes": func(s string) string {
			return strings.Replace(s, "return std::memcmp(r, signature.data(), 32) == 0;", "return true;", 1)
		},
		"S < L unchecked": func(s string) string {
			return strings.Replace(s, "if (!BelowL(signature.data() + 32)) return false;", "", 1)
		},
		"installer hash unchecked": func(s string) string {
			return strings.Replace(s, "if (actual != *want) {", "if (false) {", 1)
		},
		"unsigned never refused": func(s string) string {
			return strings.Replace(s, "if (required) return", "if (required && false) return", 1)
		},
		"signature required already": func(s string) string {
			return strings.Replace(s, "kRequireUpdateSignature = false", "kRequireUpdateSignature = true", 1)
		},
	}
	for name, mutate := range controls {
		t.Run(name, func(t *testing.T) {
			output, err := updateSignatureRun(t, mutate)
			if err == nil {
				t.Fatalf("passed with the check broken:\n%s", output)
			}
		})
	}
}

// Breaking ReleaseSignatures.h must fail the shared cases.
func TestReleaseSignaturesNegativeControls(t *testing.T) {
	controls := map[string]func(string) string{
		"any ML-DSA-87 signature passes": func(s string) string {
			return strings.Replace(s, "key.publicKey.data(), key.publicKey.size()) == 1;", "key.publicKey.data(), key.publicKey.size()) >= 0;", 1)
		},
		"both are never demanded": func(s string) string {
			return strings.Replace(s, "if (out.ed25519 != SigOutcome::Good || out.mlDsa87 != SigOutcome::Good) {", "if (false) {", 1)
		},
		"the release version is not pinned": func(s string) string {
			return strings.Replace(s, "if (!(*releaseVersion < *from)) {", "if (false) {", 1)
		},
		"the helper back in State0": func(s string) string {
			return strings.Replace(s, "kSigState = SigState::State1;", "kSigState = SigState::State0;", 1)
		},
		"no date from which both are demanded": func(s string) string {
			return strings.Replace(s, "inline std::string RequireBothFrom() { return BothFrom(kReleaseA); }", `inline std::string RequireBothFrom() { return ""; }`, 1)
		},
		"both demanded sooner than 28 days after release A": func(s string) string {
			return strings.Replace(s, "kBothAfterReleaseADays = 28;", "kBothAfterReleaseADays = 27;", 1)
		},
	}
	for name, mutate := range controls {
		t.Run(name, func(t *testing.T) {
			output, err := updateSignatureRunFile(t, "ReleaseSignatures.h", mutate)
			if err == nil {
				t.Fatalf("passed with the check broken:\n%s", output)
			}
		})
	}
}

// The helper's built-in keys are the key ceremony's (testdata/public-keys.txt,
// a copy of connect/releasesig's), each under its own key id, today's Ed25519
// key first.
func TestReleaseSignaturesBuiltInKeys(t *testing.T) {
	header, err := os.ReadFile(filepath.Join(repositoryRoot(t), "app", "src", "Common", "ReleaseSignatures.h"))
	if err != nil {
		t.Fatal(err)
	}
	ceremony, err := os.ReadFile(filepath.Join(repositoryRoot(t), "tests", "testdata", "public-keys.txt"))
	if err != nil {
		t.Fatal(err)
	}
	want := map[string]string{}
	for _, line := range strings.Split(strings.TrimSpace(string(ceremony)), "\n") {
		fields := strings.Fields(line)
		if len(fields) == 4 && (fields[0] == "daily" || fields[0] == "spare") {
			want[fields[1]+" "+fields[2]] = fields[3]
		}
	}
	keyPattern := regexp.MustCompile(`key\("(ed25519|ml-dsa-87)", "([0-9a-f]{16})",\s*"([A-Za-z0-9+/=]+)"\)`)
	found := keyPattern.FindAllStringSubmatch(string(header), -1)
	if len(found) != 3 || !strings.Contains(string(header), `key("ed25519", "77c9bf1d670fbaf9", kReleasePublicKeyBase64)`) {
		t.Fatalf("want today's Ed25519 key and three ceremony keys built in, found %d", len(found))
	}
	for _, m := range found {
		public, err := base64.StdEncoding.DecodeString(m[3])
		if err != nil {
			t.Fatal(err)
		}
		if releaseKeyId(m[1], public) != m[2] {
			t.Fatalf("%s key %s: the key id is not its key's", m[1], m[2])
		}
		if want[m[1]+" "+m[2]] != m[3] {
			t.Fatalf("%s key %s is not the ceremony's", m[1], m[2])
		}
	}
	// the build machine's key signs only the builder's own list: never trusted here
	build := ""
	for _, line := range strings.Split(string(ceremony), "\n") {
		if fields := strings.Fields(line); len(fields) == 4 && fields[0] == "build" {
			build = fields[3]
		}
	}
	if build == "" || strings.Contains(string(header), build) || !strings.Contains(string(ceremony), "\nbuild ml-dsa-87 f16e7e1d7bd53451 ") {
		t.Fatal("testdata/public-keys.txt must have the build key f16e7e1d7bd53451, and the helper must not trust it")
	}
	today, _ := base64.StdEncoding.DecodeString("Qm4V/UTZcuIRMFJuAzDhxf2CK6ycwxF0HFOcFhXBIYQ=")
	if releaseKeyId("ed25519", today) != "77c9bf1d670fbaf9" {
		t.Fatal("today's Ed25519 key id")
	}
}

// headerReleaseA is the helper's kReleaseA, or the test stops: release A+1
// merges only once release A has landed and its day is filled in (owner
// 2026-12-17: "A + 28 days, from A's real date").
func headerReleaseA(t *testing.T, header string) string {
	t.Helper()
	found := regexp.MustCompile(`(?m)^inline constexpr std::string_view kReleaseA = "([^"]*)";$`).FindAllStringSubmatch(header, -1)
	if len(found) != 1 {
		t.Fatalf("want one kReleaseA in ReleaseSignatures.h, found %d", len(found))
	}
	if found[0][1] == "" {
		t.Fatal("kReleaseA is empty: fill in the day release A landed (connect/releasesig ReleaseA) before release A+1 merges")
	}
	return found[0][1]
}

// The helper demands both signatures from exactly release A's day plus 28
// days, as the program it builds says, and kReleaseA is connect/releasesig's
// ReleaseA when that checkout sits beside this one (the build machine's layout
// and the developers'). kReleaseA is the only date: nothing else in the
// helper's code or its tests names the both-signatures day the 12-10 plan
// assumed, kReleaseA's day or the day it gives.
func TestReleaseSignaturesReleaseADay(t *testing.T) {
	root := repositoryRoot(t)
	headerPath := filepath.Join(root, "app", "src", "Common", "ReleaseSignatures.h")
	data, err := os.ReadFile(headerPath)
	if err != nil {
		t.Fatal(err)
	}
	header := string(data)
	releaseA := headerReleaseA(t, header)
	day, err := time.Parse("2006.1.2", releaseA)
	if err != nil || day.Format("2006.1.2") != releaseA {
		t.Fatalf("kReleaseA %q is not a day written yyyy.m.d: %v", releaseA, err)
	}
	both := day.AddDate(0, 0, 28).Format("2006.1.2")

	output, err := updateSignatureRun(t, nil)
	if err != nil {
		t.Fatalf("update signature tests: %v\n%s", err, output)
	}
	if !strings.Contains("\n"+string(output), "\nrequire-both-from "+both+"\n") {
		t.Fatalf("the helper does not demand both from %s, release A %s plus 28 days:\n%s", both, releaseA, output)
	}

	connectKeys := filepath.Join(root, "..", "connect", "releasesig", "keys.go")
	if connect, err := os.ReadFile(connectKeys); err == nil {
		found := regexp.MustCompile(`(?m)^const ReleaseA = "([^"]*)"$`).FindStringSubmatch(string(connect))
		if found == nil || found[1] != releaseA {
			t.Fatalf("kReleaseA %q differs from %s's ReleaseA %v", releaseA, connectKeys, found)
		}
	} else {
		t.Logf("no connect checkout beside this one (%v); kReleaseA not compared with connect/releasesig", err)
	}

	stale := []string{"2027.1.7", `"` + releaseA + `"`, `"` + both + `"`, "kRequireBothFrom"}
	dayLiteral := regexp.MustCompile(`"v?\d{4}\.\d{1,2}\.\d{1,2}`)
	var checked int
	for _, dir := range []string{filepath.Join(root, "app", "src"), filepath.Join(root, "app", "tools"), filepath.Join(root, "tests")} {
		err := filepath.WalkDir(dir, func(path string, entry os.DirEntry, err error) error {
			if err != nil {
				return err
			}
			if entry.IsDir() {
				if name := entry.Name(); strings.HasPrefix(name, ".") || name == "testdata" {
					return filepath.SkipDir
				}
				return nil
			}
			switch filepath.Ext(path) {
			case ".h", ".cpp", ".go":
			default:
				return nil
			}
			data, err := os.ReadFile(path)
			if err != nil {
				return err
			}
			checked++
			for i, line := range strings.Split(string(data), "\n") {
				if strings.Contains(line, "stale := ") || strings.HasPrefix(line, "inline constexpr std::string_view kReleaseA = ") {
					continue
				}
				if path == headerPath && dayLiteral.MatchString(line) {
					t.Errorf("%s:%d: a release day other than kReleaseA's: %s", path, i+1, strings.TrimSpace(line))
				}
				for _, date := range stale {
					if strings.Contains(line, date) {
						t.Errorf("%s:%d: names %s; derive it from kReleaseA", path, i+1, date)
					}
				}
			}
			return nil
		})
		if err != nil {
			t.Fatal(err)
		}
	}
	if checked < 20 {
		t.Fatalf("checked %d files; the walk did not reach the sources", checked)
	}
}
