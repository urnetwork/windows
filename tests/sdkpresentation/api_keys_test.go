// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os"
	"path/filepath"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The Account > API keys page (owner decision 2026-10-29): the C++ spec of its
// presentation (App/ApiKeysPresentation.h), alone and through the generated
// sdk header's own result types and Api calls; negative controls on it; and,
// for what needs Windows to build, the wiring read from the sources: the
// page's requests and the fence on their answers, the create sheet's one copy
// of the key (shown, copied out of Clipboard History and the cloud clipboard,
// wiped when the sheet closes, never logged or stored), the delete
// confirmation, the Account row and the window's open, close and sign-out.

// The same spec with the readers run on the generated header's result types,
// and the page's three calls made through the generated Api over a fake of the
// C ABI functions it calls: the JSON the wrapper sends (the trimmed name, the
// key's id) and the JSON the sdk answers with, as Go writes it, read the way
// the page reads it. The header is git-ignored (fetch-deps unpacks it into
// app/third_party/urnetwork-sdk/<arch>; URNETWORK_SDK_INCLUDE names another
// directory) and builds with the committed nlohmann/json, so a host without
// the header skips this (strict mode fails it), and so does a header from
// before the API key calls.
func TestApiKeysPresentationAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := apiKeysSdkHeaderDir(t, root)
	if sdkDir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with the API key calls (set URNETWORK_SDK_INCLUDE)")
	}
	jsonDir := jsonIncludeDir(t, root)
	// System includes: the generated wrapper does not build with -Wextra -Werror.
	extra := []string{"-DURNW_API_KEYS_TESTS_SDK", "-isystem", sdkDir}
	extra = append(extra, "-isystem", jsonDir)
	t.Logf("against %s", filepath.Join(sdkDir, "urnetwork_sdk.hpp"))
	tests.RunApiKeysTests(t, tests.BuildApiKeysTests(t, extra...))

	// a key the reader leaves in the sdk's result on a failed answer
	tests.RequireApiKeysFailureWith(t, extra, func(source string) string {
		return strings.Replace(source, "    if (result && result->api_key) Wipe(*result->api_key);\n", "", 1)
	}, "sdk header: a key on a failed answer is wiped, never shown")
}

// The directory of a urnetwork_sdk.hpp that has the API key calls, or "".
func apiKeysSdkHeaderDir(t *testing.T, root string) string {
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
		for _, want := range []string{"struct PublicAccountApiKey {", "void listApiKeys(ListApiKeysCallback callback) const;",
			"void createApiKey(const std::optional<CreateApiKeyArgs>& args, CreateApiKeyCallback callback) const;",
			"void deleteApiKey(const std::optional<DeleteApiKeyArgs>& args, DeleteApiKeyCallback callback) const;"} {
			if !strings.Contains(string(header), want) {
				if dir == explicit {
					t.Fatalf("URNETWORK_SDK_INCLUDE=%s: urnetwork_sdk.hpp has no %s", explicit, want)
				}
				t.Logf("%s: urnetwork_sdk.hpp predates the API key calls", dir)
				dir = ""
				break
			}
		}
		if dir != "" {
			return dir
		}
	}
	return ""
}
