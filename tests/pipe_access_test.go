// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"sort"
	"strings"
	"testing"
)

// pipeTestProgram builds one of the control pipe's C++ specs against copies
// of the production headers, each changed by its mutation when one is given.
func pipeTestProgram(t *testing.T, harness string, headerMutations map[string]func(string) string,
	extra ...string) string {
	t.Helper()
	compiler, err := exec.LookPath("c++")
	if err != nil {
		t.Fatal("pipe access tests require a C++20 compiler: ", err)
	}
	root := repositoryRoot(t)
	includeDir := t.TempDir()
	commonDir := filepath.Join(root, "app", "src", "Common")
	for _, name := range []string{"PipeAccess.h", "PipeLines.h", "Protocol.h", "ProvideLifecycle.h"} {
		source, err := os.ReadFile(filepath.Join(commonDir, name))
		if err != nil {
			t.Fatal(err)
		}
		content := string(source)
		if change := headerMutations[name]; change != nil {
			content = change(content)
			if content == string(source) {
				t.Fatalf("negative control did not change the production %s", name)
			}
		}
		if err := os.WriteFile(filepath.Join(includeDir, name), []byte(content), 0600); err != nil {
			t.Fatal(err)
		}
	}
	program := filepath.Join(includeDir, strings.TrimSuffix(harness, ".cpp"))
	args := append([]string{"-std=c++20", "-Wall", "-Wextra", "-Werror", "-I" + includeDir}, extra...)
	args = append(args, filepath.Join(root, "app", "tools", harness), "-o", program)
	if output, err := exec.Command(compiler, args...).CombinedOutput(); err != nil {
		t.Fatalf("build %s: %v\n%s", harness, err, output)
	}
	return program
}

func pipeJsonFlags(t *testing.T) []string {
	t.Helper()
	jsonDir, found := jsonIncludeDir(repositoryRoot(t))
	if !found {
		t.Skip("no nlohmann/json.hpp (set URNETWORK_JSON_INCLUDE)")
	}
	if jsonDir == "" {
		return nil
	}
	return []string{"-isystem", jsonDir}
}

func requirePipeSpecFailure(t *testing.T, harness string, headerMutations map[string]func(string) string,
	want string, extra ...string) {
	t.Helper()
	program := pipeTestProgram(t, harness, headerMutations, extra...)
	output, err := exec.Command(program).CombinedOutput()
	if err == nil || !strings.Contains(string(output), want) {
		t.Fatalf("negative control was not detected (want %q): %v\n%s", want, err, output)
	}
}

// Execute the admission spec (Common/PipeAccess.h): the service serves
// LocalSystem, an elevated administrator and the interactive user it serves;
// another Windows user, a service account, a batch or network logon and an
// unidentified client are refused (security inbox 122, finding 1).
func TestControlPipeAdmission(t *testing.T) {
	t.Parallel()
	program := pipeTestProgram(t, "pipe-access-tests.cpp", nil)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("pipe access: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// Execute the connection spec (Common/PipeLines.h behind the gate): every verb
// from a refused client, a read included, is answered with the refusal and
// never reaches the handler; the controller is served every verb.
func TestControlPipeRefusesEveryVerbFromAnotherUser(t *testing.T) {
	t.Parallel()
	program := pipeTestProgram(t, "pipe-lines-tests.cpp", nil, pipeJsonFlags(t)...)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("pipe lines: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

// The defect: the pipe served every connected client. Admit every identified
// client again and the spec must fail on another user's session.
func TestControlPipeAdmissionRejectsServingEveryUser(t *testing.T) {
	t.Parallel()
	requirePipeSpecFailure(t, "pipe-access-tests.cpp", map[string]func(string) string{
		"PipeAccess.h": func(source string) string {
			return strings.Replace(source,
				"    return Admission::OtherUserInControl;\n  }",
				"    return Admission::Controller;\n  }", 1)
		},
	}, "another user while the controller's session")
	requirePipeSpecFailure(t, "pipe-access-tests.cpp", map[string]func(string) string{
		"PipeAccess.h": func(source string) string {
			return strings.Replace(source,
				"if (!client.interactive || client.session_id == 0) return Admission::NotInteractive;",
				"", 1)
		},
	}, "a service account")
}

// The defect at the connection: a handler reached before (or without) the
// screen. Skip the screen and the proof of concept must reach the handler.
func TestControlPipeLinesRejectsServingBeforeTheScreen(t *testing.T) {
	t.Parallel()
	requirePipeSpecFailure(t, "pipe-lines-tests.cpp", map[string]func(string) string{
		"PipeLines.h": func(source string) string {
			return strings.Replace(source,
				"if (!pipeaccess::Admitted(admission)) {",
				"if (false) {", 1)
		},
	}, "no request of the other user reached the handler", pipeJsonFlags(t)...)
}

// The pipe's DACL (PipeAccess.h kPipeSddl) opens it only to SYSTEM,
// Administrators and interactive logons: no Authenticated Users, Everyone,
// Users, anonymous, network, service or batch principal, and interactive users
// read and write, nothing more.
func TestControlPipeSddlOpensOnlyToInteractiveUsers(t *testing.T) {
	source := readCommonSource(t, "PipeAccess.h")
	match := regexp.MustCompile(`kPipeSddl\[\] = L"([^"]*)";`).FindStringSubmatch(source)
	if match == nil {
		t.Fatal("PipeAccess.h no longer defines kPipeSddl; update this contract")
	}
	sddl := match[1]
	if !strings.HasPrefix(sddl, "D:") || strings.Contains(sddl, "S:") {
		t.Fatalf("kPipeSddl %q is not a DACL only", sddl)
	}
	aces := regexp.MustCompile(`\(([^)]*)\)`).FindAllStringSubmatch(sddl, -1)
	got := map[string]string{}
	for _, ace := range aces {
		fields := strings.Split(ace[1], ";")
		if len(fields) != 6 {
			t.Fatalf("kPipeSddl ACE %q is malformed", ace[1])
		}
		if fields[0] != "A" {
			t.Errorf("kPipeSddl ACE %q is not an allow ACE", ace[1])
		}
		got[fields[5]] = fields[2]
	}
	want := map[string]string{"SY": "GA", "BA": "GA", "IU": "GRGW"}
	if len(got) != len(want) {
		trustees := make([]string, 0, len(got))
		for trustee := range got {
			trustees = append(trustees, trustee)
		}
		sort.Strings(trustees)
		t.Errorf("kPipeSddl grants %v; want exactly SY, BA and IU", trustees)
	}
	for trustee, rights := range want {
		if got[trustee] != rights {
			t.Errorf("kPipeSddl grants %s %q; want %q", trustee, got[trustee], rights)
		}
	}
	for _, refused := range []string{"AU", "WD", "BU", "AN", "NU", "NS", "LS", "BG", "S-1-5-3", "AC"} {
		if _, ok := got[refused]; ok {
			t.Errorf("kPipeSddl grants %s access to the control pipe", refused)
		}
	}
	// the one SDDL: PipeServer creates the pipe with it and has none of its own
	pipe := stripComments(readCommonSource(t, "PipeServer.cpp"))
	provideRequire(t, "PipeServer.cpp", pipe, "pipeaccess::kPipeSddl, SDDL_REVISION_1")
	requireNone(t, "PipeServer.cpp", pipe, `L"D:`, "kPipeSddl[]")
}

// PipeServer composes the spec'd parts as the specs compose them: a client is
// identified from its own token at its first request (impersonation needs a
// read) and judged with binding; a client its process shows to be refused is
// let go at connect, judged without binding; every request goes through
// PipeLines' screen to the handler; events reach only an admitted client; and
// a refusal is logged. ControlServer sets the admission before the pipe starts.
func TestControlPipeServerScreensEveryClient(t *testing.T) {
	pipe := stripComments(readCommonSource(t, "PipeServer.cpp"))

	asClient := definitionBody(t, "PipeServer.cpp", pipe,
		"std::optional<pipeaccess::ClientIdentity> IdentityAsClient(HANDLE pipe)")
	provideRequireOrder(t, "IdentityAsClient", asClient, "::ImpersonateNamedPipeClient(pipe)",
		"::OpenThreadToken(")
	provideRequireOrder(t, "IdentityAsClient", asClient, "::OpenThreadToken(",
		"if (!::RevertToSelf()) std::terminate();")
	provideRequireOrder(t, "IdentityAsClient", asClient, "if (!::RevertToSelf()) std::terminate();",
		"return IdentityOfToken(token.h);")

	ofToken := definitionBody(t, "PipeServer.cpp", pipe,
		"std::optional<pipeaccess::ClientIdentity> IdentityOfToken(HANDLE token)")
	provideRequire(t, "IdentityOfToken", ofToken,
		"TokenInformation(token, TokenUser)",
		"::GetTokenInformation(token, TokenSessionId,",
		"TokenInformation(token, TokenGroups)",
		"(group.Attributes & SE_GROUP_ENABLED) == 0",
		"(group.Attributes & SE_GROUP_USE_FOR_DENY_ONLY) != 0",
		"WinBuiltinAdministratorsSid",
		"WinInteractiveSid",
		"WinLocalSystemSid")

	ofProcess := definitionBody(t, "PipeServer.cpp", pipe,
		"std::optional<pipeaccess::ClientIdentity> IdentityOfProcess(HANDLE pipe)")
	provideRequire(t, "IdentityOfProcess", ofProcess, "::GetNamedPipeClientProcessId(pipe, &pid)",
		"::OpenProcessToken(process, TOKEN_QUERY, &token.h)")

	accept := definitionBody(t, "PipeServer.cpp", pipe, "void PipeServer::AcceptLoop()")
	provideRequireOrder(t, "AcceptLoop", accept, "IdentityOfProcess(pipe)", "ServeConnection(pipe);")
	provideRequire(t, "AcceptLoop", accept, "admission_(*early,",
		"NoteRefusal(early->session_id, admission, \"at connect\");")
	// the check at connect never binds; the first request's judgment does
	if !regexp.MustCompile(`admission_\(\*early,\s*false\)`).MatchString(accept) {
		t.Errorf("AcceptLoop: the check at connect must judge without binding")
	}
	if !regexp.MustCompile(`admission_\(\*client,\s*true\)`).MatchString(pipe) {
		t.Errorf("ServeConnection: the first request must be judged with binding")
	}
	early := sourceBetween(t, "AcceptLoop", accept, "IdentityOfProcess(pipe)", "ServeConnection(pipe);")
	provideRequireOrder(t, "AcceptLoop's check at connect", early,
		"if (!pipeaccess::Admitted(admission)) {", "continue;")

	serve := definitionBody(t, "PipeServer.cpp", pipe, "void PipeServer::ServeConnection(void* pipeHandle)")
	provideRequire(t, "ServeConnection", serve,
		"PipeLines lines(",
		"IdentityAsClient(pipe)",
		"admission_(*client,",
		"admitted_ = true;",
		"lines.Take(",
		"!lines.Closed()")
	requireNone(t, "ServeConnection", serve, "handler_(")
	if n := strings.Count(pipe, "handler_("); n != 0 {
		t.Errorf("PipeServer.cpp calls the handler %d times outside PipeLines; every request goes "+
			"through its screen", n)
	}

	push := definitionBody(t, "PipeServer.cpp", pipe, "void PipeServer::PushEvent(const nlohmann::json& event)")
	provideRequire(t, "PushEvent", push, "if (!activePipe_ || !admitted_) return;")

	lines := stripComments(readCommonSource(t, "PipeLines.h"))
	answer := definitionBody(t, "PipeLines.h", lines, "std::string Answer(const std::string& line)")
	provideRequireOrder(t, "PipeLines::Answer", answer, "admission = screen_();",
		"handler_(request)")
	provideRequireOrder(t, "PipeLines::Answer", answer, "if (!pipeaccess::Admitted(admission)) {",
		"handler_(request)")
	if n := strings.Count(lines, "handler_(request)"); n != 1 {
		t.Errorf("PipeLines.h calls the handler %d times; want once, behind the screen", n)
	}

	server := stripComments(readServiceSource(t, "ControlServer.cpp"))
	start := definitionBody(t, "ControlServer.cpp", server, "bool ControlServer::Start()")
	provideRequireOrder(t, "ControlServer::Start", start, "pipe_.SetAdmission(", "pipe_.Start(")
	provideRequire(t, "ControlServer::Start", start,
		"if (!bind) return gate_.Check(client, activity);",
		"gate_.Admit(client, activity)",
		"return Handle(req);")
	activity := definitionBody(t, "ControlServer.cpp", server,
		"pipeaccess::ServiceActivity ControlServer::Activity()")
	provideRequire(t, "ControlServer::Activity", activity,
		"proto::ProviderFactsFrom(status,",
		"activity.tunnel_session = facts.tunnelSession || status.routes_installed;",
		"activity.provider_running = facts.providerRunning;",
		"activity.firewall_in_force = facts.killSwitchArmed || status.held_for_reconnect;")
	// Handle is reached only from the pipe's screened handler
	if n := strings.Count(server, "Handle("); n != 2 {
		t.Errorf("ControlServer.cpp names Handle( %d times; want its definition and the pipe's handler", n)
	}
}

// The connection spec sends every verb the app sends the service; a verb added
// to Protocol.h without joining it there would go unchecked.
func TestControlPipeSpecCoversEveryAppVerb(t *testing.T) {
	protocol := readCommonSource(t, "Protocol.h")
	start := strings.Index(protocol, "namespace msg {")
	end := strings.Index(protocol, "}  // namespace msg")
	if start < 0 || end < start {
		t.Fatal("Protocol.h no longer has its msg namespace; update this contract")
	}
	spec, err := os.ReadFile(filepath.Join(repositoryRoot(t), "app", "tools", "pipe-lines-tests.cpp"))
	if err != nil {
		t.Fatal(err)
	}
	verbs := regexp.MustCompile(`inline constexpr const char\* (k\w+) = "[a-z_]+";`).
		FindAllStringSubmatch(protocol[start:end], -1)
	if len(verbs) < 17 {
		t.Fatalf("found %d verbs in Protocol.h's msg namespace; update this contract", len(verbs))
	}
	for _, verb := range verbs {
		name := verb[1]
		if name == "kReply" || name == "kEvent" {
			continue
		}
		if !strings.Contains(string(spec), "proto::msg::"+name+",") {
			t.Errorf("pipe-lines-tests.cpp kAppVerbs does not send %s", name)
		}
	}
}
