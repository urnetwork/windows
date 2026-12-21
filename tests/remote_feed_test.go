// SPDX-License-Identifier: MPL-2.0

package tests

import (
	"os/exec"
	"regexp"
	"strings"
	"testing"
)

// What SdkHost's session feeds may show (App/RemoteFeed.h) as a C++ spec, with
// negative controls that rewrite a copy of the header, and SdkHost's use of it
// for the transport delay and the client limit, read with comments blanked. A
// service that restarted showed the level from before: the feeds kept their
// reading while the remote was down and showed it again as it came back, until
// the sync's replay or the read landed.

func TestRemoteFeed(t *testing.T) {
	t.Parallel()
	project := ReadAppSource(t, "App.vcxproj")
	if !strings.Contains(project, `<ClInclude Include="RemoteFeed.h" />`) {
		t.Error("App.vcxproj does not list RemoteFeed.h")
	}
	program := slowSpecProgram(t, "remote-feed-tests.cpp", "RemoteFeed.h", nil)
	if output, err := exec.Command(program).CombinedOutput(); err != nil {
		t.Fatalf("remote feed: %v\n%s", err, output)
	} else {
		t.Logf("%s", output)
	}
}

func requireRemoteFeedFailure(t *testing.T, old, replacement string, wants ...string) {
	t.Helper()
	requireSlowSpecFailure(t, "remote-feed-tests.cpp", "RemoteFeed.h", func(source string) string {
		return replaceSlowOnce(t, "RemoteFeed.h", source, old, replacement)
	}, wants...)
}

// The reading kept while the remote is down: what the feeds did.
func TestRemoteFeedRejectsAReadingKeptAcrossADrop(t *testing.T) {
	t.Parallel()
	requireRemoteFeedFailure(t, "    if (!connected) reading_.reset();\n", "",
		"FAIL a reading from before a drop is forgotten", "FAIL a read taken while down is dropped")
}

// A read applied whatever was pushed since it was taken: what the feeds did.
func TestRemoteFeedRejectsAReadOverANewerPush(t *testing.T) {
	t.Parallel()
	requireRemoteFeedFailure(t, "    if (!Of(generation) || !remote_ || revision != revision_) return false;\n",
		"    if (!Of(generation) || !remote_) return false;\n    (void)revision;\n",
		"FAIL a read loses to a push since it", "FAIL a read taken while down is dropped")
}

// A read answered from the remote's cache while it is down.
func TestRemoteFeedRejectsAReadWhileDown(t *testing.T) {
	t.Parallel()
	requireRemoteFeedFailure(t, "    if (!Of(generation) || !remote_ || revision != revision_) return false;\n",
		"    if (!Of(generation) || revision != revision_) return false;\n",
		"FAIL a read taken while down is dropped")
}

// A reading shown with the remote down.
func TestRemoteFeedRejectsAReadingShownWhileDown(t *testing.T) {
	t.Parallel()
	requireRemoteFeedFailure(t, "return remote_ ? reading_ : std::nullopt;", "return reading_;",
		"FAIL a replay before the remote shows with it")
}

// A session that ended still reported.
func TestRemoteFeedRejectsAnotherSession(t *testing.T) {
	t.Parallel()
	requireRemoteFeedFailure(t, "return generation != 0 && generation == generation_;",
		"return generation != 0 && 0 < generation_;",
		"FAIL another session changes nothing")
}

// Both feeds: a session begins and ends it, the listener's reading and the
// remote's edge go through it, what is published is what it may show, and the
// worker's read says the revision it was taken at.
func TestRemoteFeedSdkHostWiring(t *testing.T) {
	host := SdkHostSource(t)
	for _, feed := range []struct{ name, field string }{
		{"TransportDelay", "transportDelay"},
		{"ClientLimit", "clientLimit"},
	} {
		body := func(signature string) string { return functionBody(host, "void SdkHost::"+signature) }
		begin := "Begin" + feed.name
		quitRequireSequence(t, begin, body(begin+"("),
			regexp.QuoteMeta(feed.field+"Device_ = device;"),
			regexp.QuoteMeta(feed.field+"Feed_.Begin(generation);"),
			regexp.QuoteMeta("Publish"+feed.name+"Locked();"))
		end := "End" + feed.name
		quitRequireSequence(t, end, body(end+"("),
			regexp.QuoteMeta(feed.field+"Device_ = 0;"),
			regexp.QuoteMeta(feed.field+"Feed_.Begin(0);"),
			regexp.QuoteMeta("Publish"+feed.name+"Locked();"))
		note := "Note" + feed.name
		quitRequireSequence(t, note, body(note+"("),
			regexp.QuoteMeta("if (!"+feed.field+"Feed_.Note(generation, std::move(reading))) return;"),
			regexp.QuoteMeta("Publish"+feed.name+"Locked();"))
		remote := "Note" + feed.name + "Remote"
		quitRequireSequence(t, remote, body(remote+"("),
			regexp.QuoteMeta("const bool reconnected = "+feed.field+"Feed_.NoteRemote(generation, remoteConnected);"),
			regexp.QuoteMeta("Publish"+feed.name+"Locked();"),
			regexp.QuoteMeta("if (!reconnected) return;"),
			regexp.QuoteMeta(feed.field+"Reader_.Request();"))
		publish := "Publish" + feed.name + "Locked"
		quitRequireSequence(t, publish, body(publish+"("),
			regexp.QuoteMeta("value = "+feed.field+"Feed_.Current();"),
			regexp.QuoteMeta("if (value == "+feed.field+"Published_) return;"),
			regexp.QuoteMeta("if (on"+feed.name+"_) on"+feed.name+"_(std::move(value));"))
		read := "Read" + feed.name + "OnWorker"
		quitRequireSequence(t, read, body(read+"("),
			regexp.QuoteMeta("device = "+feed.field+"Device_;"),
			regexp.QuoteMeta("generation = "+feed.field+"Feed_.Generation();"),
			regexp.QuoteMeta("revision = "+feed.field+"Feed_.Revision();"),
			regexp.QuoteMeta("char* json = urnet_device_get_"),
			regexp.QuoteMeta("if (!"+feed.field+"Feed_.NoteRead(generation, revision, std::move(*reading))) return;"),
			regexp.QuoteMeta("Publish"+feed.name+"Locked();"))
	}
}
