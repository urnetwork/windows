// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The Protocol leaderboard and the Earnings Top 200 tile (owner decision
// 2026-10-29, LEADERTOP; apple/LEADERTOP.md is the design): the C++ spec of
// their presentation (App/ProtocolBoardPresentation.h), alone and through the
// generated sdk header's own result types and Api calls; negative controls on
// it; and, for what needs Windows to build, the wiring read from the sources:
// the board's two requests and the fences on their answers, the three boards
// behind one switch with Protocol first and the default, the fold that moves
// the card ahead of the list, the tile's reading of the card's answer, the
// shared name switch, the detail sheet and what a screen reader hears.

// The same spec with the readers run on the generated header's result types,
// and the board's two calls made through the generated Api over a fake of the
// C ABI functions it calls: the JSON the wrapper sends (the page size and the
// cursor) and the JSON the sdk answers with, as Go writes it, read the way the
// board reads it. The header is git-ignored (fetch-deps unpacks it into
// app/third_party/urnetwork-sdk/<arch>; URNETWORK_SDK_INCLUDE names another
// directory) and builds with the committed nlohmann/json, so a host without
// the header skips this (strict mode fails it), and so does a header from
// before SnTop.
func TestProtocolBoardPresentationAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := protocolBoardSdkHeaderDir(t, root)
	if sdkDir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with SnTop and SnTopMe (set URNETWORK_SDK_INCLUDE)")
	}
	jsonDir := jsonIncludeDir(t, root)
	// System includes: the generated wrapper does not build with -Wextra -Werror.
	extra := []string{"-DURNW_PROTOCOL_BOARD_TESTS_SDK", "-isystem", sdkDir}
	extra = append(extra, "-isystem", jsonDir)
	t.Logf("against %s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	tests.RunProtocolBoardTests(t, tests.BuildProtocolBoardTests(t, extra...))

	// the sdk carries a null cutoff as 0 with has_claimed_cutoff false: a
	// reader that ignores the flag shows 0
	tests.RequireProtocolBoardFailureWith(t, extra, func(source string) string {
		return strings.Replace(source,
			"      return (s).has_##field ? Optional<V>((s).field) : std::nullopt;                   \\\n",
			"      return Optional<V>((s).field);                                                   \\\n", 1)
	}, "sdk header: a null cutoff and precision stay unknown, not 0")
}

// The directory of a urnetwork_sdk.hpp that has SnTop and SnTopMe, or "".
func protocolBoardSdkHeaderDir(t *testing.T, root string) string {
	t.Helper()
	explicit := os.Getenv("URNETWORK_SDK_INCLUDE")
	candidates := []string{}
	if explicit != "" {
		candidates = append(candidates, explicit)
	}
	for _, arch := range []string{"amd64", "arm64"} {
		candidates = append(candidates, filepath.Join(root, "app", "third_party", "urnetwork-sdk", arch))
	}
	for _, dir := range candidates {
		header, err := os.ReadFile(filepath.Join(dir, "urnetwork_sdk.hpp"))
		if err != nil {
			if dir == explicit {
				t.Fatalf("URNETWORK_SDK_INCLUDE=%s: %v", explicit, err)
			}
			continue
		}
		missing := ""
		for _, want := range []string{"struct SnTopResult {", "struct SnTopMeResult {",
			"void snTop(const std::optional<SnTopArgs>& args, SnTopCallback callback) const;",
			"void snTopMe(SnTopMeCallback callback) const;"} {
			if !strings.Contains(string(header), want) {
				missing = want
				break
			}
		}
		if missing == "" {
			return dir
		}
		if dir == explicit {
			t.Fatalf("URNETWORK_SDK_INCLUDE=%s: urnetwork_sdk.hpp has no %s", explicit, missing)
		}
		t.Logf("%s: urnetwork_sdk.hpp predates SnTop", dir)
	}
	return ""
}
