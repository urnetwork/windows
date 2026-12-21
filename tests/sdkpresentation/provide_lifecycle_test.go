// SPDX-License-Identifier: MPL-2.0

package sdkpresentation

import (
	"os/exec"
	"strings"
	"testing"

	"github.com/urnetwork/windows/tests"
)

// The provide-while-disconnected specs: the lifecycle
// (Common/ProvideLifecycle.h) and the wire spec (Common/Protocol.h), each with
// negative controls that rewrite a copy of a header.

// The wire spec needs nlohmann/json, like the service and the app: the
// committed copy (app/third_party/vendor-include).
func provideJsonFlags(t *testing.T) []string {
	t.Helper()
	return []string{"-isystem", jsonIncludeDir(t, tests.RepositoryRoot(t))}
}

// Execute the wire spec: the verbs, the request, the status fields and an older
// service's silence, the device comparison and the facts the reconcile reads.
func TestProvideProtocol(t *testing.T) {
	t.Parallel()
	extra := provideJsonFlags(t)
	program := tests.ProvideTestProgram(t, "provide-protocol-tests.cpp", nil, extra...)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("provide protocol: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// A status reader that drops the provider bit shows "not providing" over a
// provider that is; a comparison that takes the provider transport policy for
// part of the device's identity rebuilds a device that only needs the policy
// applied in place, the one a disconnect just kept among them.
func TestProvideProtocolRejectsDroppedFields(t *testing.T) {
	t.Parallel()
	extra := provideJsonFlags(t)
	tests.RequireProvideFailure(t, "provide-protocol-tests.cpp", map[string]func(string) string{
		"Protocol.h": func(source string) string {
			return strings.Replace(source, "  get(\"provider_running\", v.provider_running);\n", "", 1)
		},
	}, "status: provider_running round-trips", extra...)
	tests.RequireProvideFailure(t, "provide-protocol-tests.cpp", map[string]func(string) string{
		"Protocol.h": func(source string) string {
			return strings.Replace(source,
				"  return provide::SameIdentity(IdentityOf(a), IdentityOf(b));\n}",
				"  return provide::SameIdentity(IdentityOf(a), IdentityOf(b)) &&\n"+
					"         a.provider_transport_settings_json == b.provider_transport_settings_json;\n}", 1)
		},
	}, "same device: only the provider transport policy differs", extra...)
}

// A comparison that takes the token itself for the identity rebuilds the device
// a disconnect just kept: the app refreshes its token on every connect, and
// each device refreshes its own as it starts.
func TestProvideProtocolRejectsComparingTheRawJwt(t *testing.T) {
	t.Parallel()
	extra := provideJsonFlags(t)
	tests.RequireProvideFailure(t, "provide-protocol-tests.cpp", map[string]func(string) string{
		"Protocol.h": func(source string) string {
			return strings.Replace(source, "return {JwtSubject(r.by_jwt), ",
				"return {std::string(r.by_jwt), ", 1)
		},
	}, "same device: a refreshed jwt for the same client", extra...)
}

// The provider-only device's statistics on the wire, read back on the generated
// header's own urnet::ThroughputPoint and urnet::TransportDistribution: what the
// service writes with their to_json comes back through the reply and their
// from_json unchanged. The header is git-ignored, so a host without one skips.
func TestProvideProtocolAgainstSdkHeader(t *testing.T) {
	t.Parallel()
	root := tests.RepositoryRoot(t)
	sdkDir := providerStatusSdkHeaderDir(t, root)
	if sdkDir == "" {
		skipWithoutSdk(t, "no urnetwork_sdk.hpp with the provider status API (set URNETWORK_SDK_INCLUDE)")
	}
	// System includes: the generated wrapper does not build with -Wextra -Werror.
	extra := append([]string{"-DURNW_PROVIDE_PROTOCOL_TESTS_SDK", "-isystem", sdkDir},
		provideJsonFlags(t)...)
	program := tests.ProvideTestProgram(t, "provide-protocol-tests.cpp", nil, extra...)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("provide protocol against the sdk header: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// A reader that drops the client count shows "Providing to 0 clients" over a
// provider that has some; a reply that does not carry the statistics reads, to
// the app, exactly like an older service that has none.
func TestProvideProtocolRejectsDroppedProviderStats(t *testing.T) {
	t.Parallel()
	extra := provideJsonFlags(t)
	tests.RequireProvideFailure(t, "provide-protocol-tests.cpp", map[string]func(string) string{
		"Protocol.h": func(source string) string {
			return strings.Replace(source, "  get(\"client_count\", v.client_count);\n", "", 1)
		},
	}, "provider stats: client_count round-trips", extra...)
	tests.RequireProvideFailure(t, "provide-protocol-tests.cpp", map[string]func(string) string{
		"Protocol.h": func(source string) string {
			return strings.Replace(source,
				"  if (v.provider_stats) j[\"provider_stats\"] = *v.provider_stats;\n", "", 1)
		},
	}, "reply: provider_stats round-trips", extra...)
}
