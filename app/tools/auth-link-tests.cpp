// Executable spec for the urnetwork:// links on a command line and in the log
// (App/AuthLink.h): where a command line holds a link, whatever the case of its
// scheme, and what the log gets instead of one (a url, a command line and logged
// text, each reduced to the scheme, the host and a length). Run against the same
// header the app compiles, on any host with a C++20 compiler.
//
//   c++ -std=c++20 -I ../src/App auth-link-tests.cpp -o /tmp/auth-link-tests && /tmp/auth-link-tests
//
// Every value below is made up and obviously so (43 'S' for a state, 44 'E' for a
// public key, SECRET... in a link); none is a real code, key, token or state.
//
// SPDX-License-Identifier: MPL-2.0

#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "AuthLink.h"

using namespace urnw;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << std::endl;  // flushed: a spec that dies a moment later still says what failed
  }
}

// A link that carries long values, as a sign-in return does: a 43-character state, and base58 of a
// 32-byte public key (44 characters), of a 24-byte nonce (33) and of a sealed box (1,036).
const std::string kState(43, 'S');
const std::string kEpk(44, 'E');
const std::string kNonce(33, 'N');
const std::string kData(1036, 'D');

const std::string kAuth = "urnetwork://auth";

std::string Sealed(bool slash = false) {
  return kAuth + (slash ? "/" : "") + "?state=" + kState + "&epk=" + kEpk + "&n=" + kNonce + "&d=" + kData;
}

std::wstring Wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }

void TestALinkInACommandLineIsFoundWhateverItsCase() {
  const std::wstring exe = LR"("C:\Program Files\URnetwork\URnetwork.exe")";
  const std::wstring link = L"urnetwork://auth/?state=SECRETSTATE&error=access_denied";
  // quoted, as the shell passes %1, and bare, at the end of the line
  Check(authlink::LinkInCommandLine(exe + L" \"" + link + L"\"") == link, "command line: a quoted link, without its quotes");
  Check(authlink::LinkInCommandLine(exe + L" " + link) == link, "command line: a link at the end of the line");
  Check(authlink::LinkInCommandLine(exe + L" " + link + L" --autostart") == link,
        "command line: a link ends at the space before the next argument");
  Check(authlink::LinkInCommandLine(exe + L" " + link + L"\t--autostart") == link,
        "command line: a link ends at a tab");
  Check(authlink::LinkInCommandLine(exe + L" --uri=" + link) == link, "command line: a link glued to a flag");
  Check(authlink::LinkInCommandLine(link + L" " + L"urnetwork://oauth/x") == link, "command line: the first of two links");
  // the case of the scheme does not hide a link
  Check(authlink::LinkInCommandLine(L"x URNETWORK://auth?a=b") == L"URNETWORK://auth?a=b",
        "command line: an upper-case scheme is a link");
  Check(authlink::LinkInCommandLine(L"x UrNetwork://AUTH?a=b y") == L"UrNetwork://AUTH?a=b",
        "command line: a mixed-case scheme and host are a link");
  // and what is no link of this scheme is none
  Check(authlink::LinkInCommandLine(exe + L" --autostart").empty(), "command line: no link");
  Check(authlink::LinkInCommandLine(L"").empty(), "command line: an empty line");
  Check(authlink::LinkInCommandLine(L"urnetwork:auth?a=b").empty() && authlink::LinkInCommandLine(L"urnetwork:/auth?a=b").empty(),
        "command line: the forms without the slashes are not what the shell passes");
  Check(authlink::LinkInCommandLine(L"urnetwork//auth").empty() && authlink::LinkInCommandLine(L"urnetwork:/").empty(),
        "command line: a scheme that stops short is no link");
  Check(authlink::LinkInCommandLine(L"urnetwork://") == L"urnetwork://", "command line: a scheme alone is a link to nothing");
  // a link the router finds is one the redaction removes whole: never a byte of it is left
  for (const std::wstring& line :
       std::vector<std::wstring>{exe + L" \"" + link + L"\"", exe + L" " + link, exe + L" --uri=" + link,
                                 L"x URNETWORK://auth?a=SECRETB y", L"UrNetwork://AUTH?a=SECRETB"}) {
    const std::wstring_view found = authlink::LinkInCommandLine(line);
    const std::wstring redacted = authlink::RedactCommandLine(line);
    Check(!found.empty() && redacted.find(L"SECRET") == std::wstring::npos &&
              redacted.find(std::wstring(found)) == std::wstring::npos,
          "command line: the link the router finds is not in the redacted line");
  }
}

// The link that AWS's console opens the app with: found where it is an argument of its own,
// and a length alone in every log.
void TestTheConsolesLinkIsFoundAndNeverLogged() {
  const std::wstring exe = LR"("C:\Program Files\URnetwork\URnetwork.exe")";
  const std::wstring link = L"ur://cloud/aws#stack=ur-1&key=SECRETKEY";
  for (const std::wstring& found : {link, std::wstring(L"UR://Cloud/aws#key=SECRETKEY"), std::wstring(L"ur://cloud")}) {
    for (const std::wstring& line : {exe + L" \"" + found + L"\"", exe + L" " + found + L" --autostart", found}) {
      Check(authlink::LinkInCommandLine(line) == found, "console link: an argument of its own is found");
      Check(authlink::RedactCommandLine(line).find(L"SECRET") == std::wstring::npos, "console link: not in a command line's log");
    }
  }
  for (const wchar_t* other : {L"ur://cloudy/aws#a", L"ur://other/#a", L"ur:/cloud", L"your://cloud/aws#a",
                               L"https://example.com/?u=ur://cloud/aws#a"}) {
    Check(authlink::LinkInCommandLine(exe + L" " + other).empty(), "console link: nothing else is one");
  }
  Check(authlink::LinkInCommandLine(L"urnetwork://auth?a=ur://cloud ur://cloud/aws#b") == L"urnetwork://auth?a=ur://cloud",
        "console link: the first of two links");
  Check(authlink::IsCloudLink("ur://cloud/aws#key") && authlink::IsCloudLink("UR://cloud"), "console link: said to be one");
  Check(!authlink::IsCloudLink("ur://cloudy") && !authlink::IsCloudLink("urnetwork://cloud") && !authlink::IsCloudLink("") &&
            !authlink::IsCloudLink(" ur://cloud"),
        "console link: no other is");
  Check(authlink::RedactUrl("ur://cloud/aws#key=SECRETKEY") == "ur://cloud [redacted 28 chars]",
        "console link: the host and a length");
  const std::string log = "a ur://cloud/aws#key=SECRETKEY b\nUR://CLOUD/aws#key=SECRETKEY\r\nhour: 3\n";
  const std::string kept = authlink::RedactLogText(log);
  Check(kept == "a ur://cloud [redacted 28 chars] b\nUR://CLOUD [redacted 28 chars]\r\nhour: 3\n",
        "console link: not in a log that is handed out");
  Check(authlink::RedactLogText(kept) == kept, "console link: what was redacted stays as it is");
}

void TestRedaction() {
  // a url
  Check(authlink::RedactUrl("urnetwork://auth?a=b") == "urnetwork://auth [redacted 20 chars]",
        "redact url: the scheme, the host and a length");
  const std::string redactedSealed = authlink::RedactUrl(Sealed(true));
  Check(redactedSealed == "urnetwork://auth [redacted " + std::to_string(Sealed(true).size()) + " chars]",
        "redact url: a sealed return is reduced to the same shape");
  for (const std::string& value : {kState, kEpk, kNonce, kData}) {
    Check(redactedSealed.find(value) == std::string::npos, "redact url: no value survives");
  }
  Check(authlink::RedactUrl("urnetwork://user:SECRETPW@host/?x=1").find("SECRETPW") == std::string::npos,
        "redact url: a userinfo password never survives");
  Check(authlink::RedactUrl("urnetwork://SECRETTOKEN@host/?x=1").find("SECRETTOKEN") == std::string::npos,
        "redact url: a userinfo token never survives either");
  Check(authlink::RedactUrl("urnetwork://auth:SECRETPORT/?x=1").find("SECRETPORT") == std::string::npos,
        "redact url: nor does what follows a colon");
  Check(authlink::RedactUrl("urnetwork://SECRETHOST.example.com.SECRETHOST.example.com.x?x=1").find("SECRET") ==
            std::string::npos,
        "redact url: a long host is not echoed");
  Check(authlink::RedactUrl("urnetwork://au\nth?x=1").find('\n') == std::string::npos,
        "redact url: a host with a line break is not echoed");
  Check(authlink::RedactUrl("urnetwork://phantom-connect?x=1").rfind("urnetwork://phantom-connect ", 0) == 0,
        "redact url: the wallet bridges' hosts are kept");
  Check(authlink::RedactUrl("urnetwork://solflare-sign-message?x=1").rfind("urnetwork://solflare-sign-message ", 0) == 0,
        "redact url: the longest host the app routes is kept");
  Check(authlink::RedactUrl("urnetwork://") == "urnetwork:// [redacted 12 chars]", "redact url: a scheme alone");
  Check(authlink::RedactUrl("") == "[redacted 0 chars]", "redact url: nothing");
  Check(authlink::RedactUrl("SECRET text with spaces") == "[redacted 23 chars]", "redact url: not a url, not echoed");
  Check(authlink::RedactUrl("sec ret://x/?y=1").find("sec") == std::string::npos,
        "redact url: a scheme that is not a plain token is not echoed");
  Check(authlink::RedactUrl("urnetwork:auth?state=SECRETSTATE") == "[redacted 32 chars]",
        "redact url: a link without its slashes is a length and nothing else");

  // a command line
  const std::wstring exe = LR"("C:\Program Files\URnetwork\URnetwork.exe")";
  const std::wstring link = L"urnetwork://auth/?state=SECRETSTATE&error=access_denied";
  std::wstring redacted = authlink::RedactCommandLine(exe + L" \"" + link + L"\"");
  Check(redacted.find(L"SECRET") == std::wstring::npos, "redact line: no value survives");
  Check(redacted == exe + L" \"urnetwork://auth [redacted " + std::to_wstring(link.size()) + L" chars]\"",
        "redact line: the exe path and the quotes are kept, the link is the host and a length");
  const std::string sealedLink = Sealed(true);
  redacted = authlink::RedactCommandLine(exe + L" " + Wide(sealedLink));
  Check(redacted.find(Wide(kState)) == std::wstring::npos && redacted.find(Wide(kData)) == std::wstring::npos,
        "redact line: a sealed return in a command line leaves nothing of itself");
  redacted = authlink::RedactCommandLine(L"URNETWORK.EXE URNETWORK://oauth/google?state=x&id_token=SECRETTOKEN");
  Check(redacted.find(L"SECRET") == std::wstring::npos && redacted.find(L"URNETWORK://oauth [redacted ") != std::wstring::npos,
        "redact line: the scheme is matched whatever its case; an unquoted link runs to the end");
  Check(authlink::RedactCommandLine(L"\"C:\\x\\URnetwork.exe\" --autostart") == L"\"C:\\x\\URnetwork.exe\" --autostart",
        "redact line: a command line with no link is returned as it is");
  Check(authlink::RedactCommandLine(L"") == L"", "redact line: an empty line");
  redacted = authlink::RedactCommandLine(
      L"a urnetwork://onboarding/feedback?token=SECRETONE b \"urnetwork://auth?code=SECRETTWO\" --autostart");
  Check(redacted.find(L"SECRET") == std::wstring::npos && redacted.find(L" b ") != std::wstring::npos &&
            redacted.find(L" --autostart") != std::wstring::npos,
        "redact line: two links, the text between them and after them kept");
  redacted = authlink::RedactCommandLine(L"x urnetwork://auth?code=\u00e9SECRET");
  Check(redacted.find(L"SECRET") == std::wstring::npos && redacted.find(L'\u00e9') == std::wstring::npos,
        "redact line: a non-ASCII character in a link does not break the redaction");
  Check(authlink::RedactCommandLine(L"urnetwork://") == L"urnetwork:// [redacted 12 chars]",
        "redact line: a scheme alone at the end");

  // the forms without the slashes: the app does not act on them, and a log must not carry them
  redacted = authlink::RedactCommandLine(exe + L" urnetwork:auth?state=SECRETSTATE&code=SECRETCODE");
  Check(redacted.find(L"SECRET") == std::wstring::npos && redacted.find(exe) == 0,
        "redact line: urnetwork:auth?... leaves no value");
  redacted = authlink::RedactCommandLine(exe + L" urnetwork:/auth?state=SECRETSTATE&code=SECRETCODE");
  Check(redacted.find(L"SECRET") == std::wstring::npos, "redact line: urnetwork:/auth?... leaves no value");
  redacted = authlink::RedactCommandLine(L"URNETWORK:AUTH?state=SECRETSTATE y");
  Check(redacted.find(L"SECRET") == std::wstring::npos && redacted == L"[redacted 32 chars] y",
        "redact line: URNETWORK:AUTH?... in capitals leaves no value, and the text after it stays");
  redacted = authlink::RedactCommandLine(L"--uri=urnetwork:auth?state=SECRETSTATE");
  Check(redacted.find(L"SECRET") == std::wstring::npos && redacted.rfind(L"--uri=", 0) == 0,
        "redact line: a link glued to a flag, without its slashes");
  redacted = authlink::RedactCommandLine(L"\"urnetwork:/auth?state=SECRETSTATE\"");
  Check(redacted == L"\"[redacted 33 chars]\"", "redact line: a quoted link without its slashes");
}

// The log of a build before the redaction holds the whole command line of every protocol launch;
// exporting it copies that, so the export reduces each link in it the same way (RedactLogText).
void TestLoggedTextIsRedactedLineByLine() {
  const std::string exe = R"("C:\Program Files\URnetwork\URnetwork.exe")";
  const std::string link = "urnetwork://auth/?state=SECRETSTATE&epk=SECRETKEY&n=SECRETNONCE&d=SECRETBOX";
  const std::string tag = "urnetwork://auth [redacted " + std::to_string(link.size()) + " chars]";
  const std::string stamp = "2026-10-07 23:36:01 INFO  startup:   command line     : ";
  // a quoted link, with the CRLF a log line ends in
  std::string redacted = authlink::RedactLogText(stamp + exe + " \"" + link + "\"\r\n");
  Check(redacted == stamp + exe + " \"" + tag + "\"\r\n", "log text: a quoted link is its host and a length, the line break kept");
  // an unquoted link at the end of its line: the line break is not part of it
  redacted = authlink::RedactLogText(stamp + exe + " " + link + "\r\nnext line\r\n");
  Check(redacted == stamp + exe + " " + tag + "\r\nnext line\r\n", "log text: a link ends at the end of its line (CRLF)");
  redacted = authlink::RedactLogText("a " + link + "\nb " + link + "\n");
  Check(redacted == "a " + tag + "\nb " + tag + "\n", "log text: and at a bare line feed, on every line");
  redacted = authlink::RedactLogText("end " + link);
  Check(redacted == "end " + tag, "log text: a link at the very end of the text");
  Check(redacted.find("SECRET") == std::string::npos, "log text: no value survives");

  // the forms the app does not act on, and any case
  redacted = authlink::RedactLogText("x urnetwork:auth?state=SECRETSTATE\r\ny URNETWORK:/AUTH?code=SECRETCODE\r\n");
  Check(redacted.find("SECRET") == std::string::npos && redacted.find("\r\n") != std::string::npos &&
            redacted.rfind("y ", redacted.find("\r\n") + 2) != std::string::npos,
        "log text: the forms without the slashes, in any case, leave no value and keep the lines");
  const std::string mixed = "UrNetwork://Auth?state=SECRETSTATE";
  redacted = authlink::RedactLogText("x " + mixed + " y");
  Check(redacted == "x UrNetwork://Auth [redacted " + std::to_string(mixed.size()) + " chars] y",
        "log text: a mixed-case link, and what follows it");

  // several links on a line, text between them kept
  redacted = authlink::RedactLogText("a urnetwork://oauth/google?id_token=SECRETONE b \"urnetwork://auth?state=SECRETTWO\" c\r\n");
  Check(redacted.find("SECRET") == std::string::npos && redacted.find(" b ") != std::string::npos &&
            redacted.find(" c\r\n") != std::string::npos,
        "log text: two links on a line, the text between and after them kept");

  // bytes above 0x7F (UTF-8) inside a link are counted and not echoed
  redacted = authlink::RedactLogText("x urnetwork://auth?code=\xC3\xA9SECRET\xE2\x82\xAC y");
  Check(redacted.find("SECRET") == std::string::npos && redacted.find('\xC3') == std::string::npos &&
            redacted.find(" y") != std::string::npos,
        "log text: UTF-8 inside a link does not break the redaction");
  // and outside one they are kept as they are
  Check(authlink::RedactLogText("caf\xC3\xA9 \xE2\x82\xAC\r\n") == "caf\xC3\xA9 \xE2\x82\xAC\r\n", "log text: UTF-8 outside a link is kept");

  // a text with no link is returned as it is
  Check(authlink::RedactLogText("") == "", "log text: nothing");
  Check(authlink::RedactLogText("a log line with no link in it\r\n") == "a log line with no link in it\r\n",
        "log text: no link, no change");
  Check(authlink::RedactLogText("urnetwork is the name, urnetwork. is not a scheme") == "urnetwork is the name, urnetwork. is not a scheme",
        "log text: the name alone is not a link");
  Check(authlink::RedactLogText("urnetwork:") == "urnetwork: [redacted 10 chars]" || authlink::RedactLogText("urnetwork:") == "[redacted 10 chars]",
        "log text: a scheme alone is redacted whole");

  // the two spellings of the redaction agree on a line with no break in it
  for (const std::string& text :
       {std::string("x ") + link + " y", std::string("\"") + link + "\"", std::string("urnetwork:auth?z=SECRETZ"),
        std::string("--uri=URNETWORK://AUTH?q=1 --autostart"), std::string("no link at all")}) {
    const std::wstring wide(text.begin(), text.end());
    const std::wstring viaLine = authlink::RedactCommandLine(wide);
    const std::string viaLog = authlink::RedactLogText(text);
    Check(viaLine == std::wstring(viaLog.begin(), viaLog.end()),
          "log text: the redaction of a log and of a command line are the same for the same text");
  }

  // a long log: many lines, a link on some of them, and no secret anywhere in what comes out
  std::string log;
  std::string expected;
  for (int i = 0; i < 2000; ++i) {
    const std::string line = "line " + std::to_string(i) + (i % 7 == 0 ? " " + link : std::string(" nothing here")) + "\r\n";
    log += line;
    expected += "line " + std::to_string(i) + (i % 7 == 0 ? " " + tag : std::string(" nothing here")) + "\r\n";
  }
  Check(authlink::RedactLogText(log) == expected, "log text: a long log, every link on every line reduced and every other byte kept");
}

// A log line the app redacted at the source (Startup.cpp) reads "urnetwork://auth [redacted 412 chars]", and its
// first half looks like a link: exported, it must not gain a second, false length in front of the real one. Only
// exactly what RedactUrl writes is taken for its own work, so no link is let through by spelling like one.
void TestARedactionIsNotRedactedAgain() {
  const std::string already = "urnetwork://auth [redacted 412 chars]";
  const std::string link = "urnetwork://auth/?state=SECRETSTATE&epk=SECRETKEY&n=SECRETNONCE&d=SECRETBOX";
  const std::string tag = "urnetwork://auth [redacted " + std::to_string(link.size()) + " chars]";
  const std::string exe = R"("C:\Program Files\URnetwork\URnetwork.exe")";
  const std::string line = "2026-10-09 12:00:00 INFO  startup:   command line     : " + exe + " " + already + "\r\n";
  Check(authlink::RedactLogText(line) == line, "again: a line redacted at the source is exported as it is");
  Check(authlink::RedactLogText("a " + already + " b " + link + " c") == "a " + already + " b " + tag + " c",
        "again: the redacted one is kept and a real link beside it is still reduced");
  Check(authlink::RedactLogText("a " + link + " b " + already) == "a " + tag + " b " + already, "again: in either order");
  Check(authlink::RedactLogText("urnetwork://* [redacted 30 chars]") == "urnetwork://* [redacted 30 chars]",
        "again: the '*' RedactUrl writes for a host it will not echo is its own too");
  Check(authlink::RedactLogText("urnetwork:// [redacted 12 chars]") == "urnetwork:// [redacted 12 chars]",
        "again: and so is a link with no host at all");
  Check(authlink::RedactLogText("URNETWORK://AUTH [redacted 5 chars]") == "URNETWORK://AUTH [redacted 5 chars]",
        "again: whatever the case of the scheme it echoed");
  Check(authlink::RedactCommandLine(L"a urnetwork://auth [redacted 412 chars] b") == L"a urnetwork://auth [redacted 412 chars] b",
        "again: a command line is the same");
  // words that only look like it are no redaction
  const auto reduced = [](const std::string& text) { return authlink::RedactLogText(text); };
  Check(reduced("urnetwork://auth?code=SECRETCODE [redacted 5 chars]").find("SECRET") == std::string::npos,
        "again: a link with its query, followed by such words, is still reduced");
  Check(reduced("urnetwork://auth/x [redacted 9 chars]") == "urnetwork://auth [redacted 18 chars] [redacted 9 chars]",
        "again: a host with a path after it is not what RedactUrl writes");
  Check(reduced("urnetwork://auth [redacted five chars]") == "urnetwork://auth [redacted 16 chars] [redacted five chars]",
        "again: a length that is not digits");
  Check(reduced("urnetwork://auth [redacted 12") == "urnetwork://auth [redacted 16 chars] [redacted 12",
        "again: words cut short");
  Check(reduced("urnetwork://auth [redacted  12 chars]") == "urnetwork://auth [redacted 16 chars] [redacted  12 chars]",
        "again: a second space");
  Check(reduced("urnetwork://auth [redacted 12 chars").find("[redacted 16 chars]") != std::string::npos,
        "again: no closing, so it is no redaction of ours");
  Check(reduced("urnetwork://a.very.long.host.name.that.runs.past.thirty.two [redacted 5 chars]").find("past.thirty") == std::string::npos,
        "again: a host too long to be echoed is not one RedactUrl wrote");
  Check(reduced("urnetwork://auth: [redacted 5 chars]").find("urnetwork://auth: [redacted 5") == std::string::npos,
        "again: a host with a colon is not one RedactUrl wrote");
  // its scheme is a plain token too: "urnetwork:x" is not one (it holds a colon), so "urnetwork:x://y" is no link of ours
  Check(reduced("urnetwork:x://y [redacted 5 chars]") == "[redacted 15 chars] [redacted 5 chars]",
        "again: a scheme RedactUrl would not echo is not one it wrote");
  // and the words are exactly " [redacted ", a length and " chars]": one character off in any place of either is no
  // redaction of ours (the rest is right each time, so only that place can tell them apart; the first place is a tab, which
  // ends a link as a space does)
  const std::string opening = " [redacted ";
  for (std::size_t at = 0; at < opening.size(); ++at) {
    std::string off = opening;
    off[at] = at == 0 ? '\t' : '!';
    const std::string words = "urnetwork://auth" + off + "5 chars]";
    Check(reduced(words) == "urnetwork://auth [redacted 16 chars]" + words.substr(16),
          "again: words with place " + std::to_string(at) + " of ' [redacted ' off are no redaction of ours");
  }
  const std::string closing = " chars]";
  for (std::size_t at = 0; at < closing.size(); ++at) {
    std::string off = closing;
    off[at] = '!';
    const std::string words = "urnetwork://auth [redacted 5" + off;
    Check(reduced(words) == "urnetwork://auth [redacted 16 chars]" + words.substr(16),
          "again: words with place " + std::to_string(at) + " of ' chars]' off are no redaction of ours");
  }
  // and redacting what was redacted is a no-op for everything the other cases make
  for (const std::string& text : {link + " x", "a " + link + "\r\n", std::string("x UrNetwork://Auth?state=SECRETSTATE y"),
                                  std::string("urnetwork:auth?z=SECRETZ"), std::string("no link at all"),
                                  std::string("a urnetwork://oauth/google?id_token=SECRETONE b \"urnetwork://auth?state=SECRETTWO\" c")}) {
    const std::string once = authlink::RedactLogText(text);
    Check(authlink::RedactLogText(once) == once, "again: reducing what was reduced changes nothing");
  }
}

// The edges of what a redaction echoes (a short, plain scheme and host) and of what it takes for its own work, to the
// character and to the byte, and of the comparison the search of a command line makes. Each case below changes one thing
// between two links, so the check that tells them apart is the only one that can fail.
void TestTheEdgesOfWhatTheLogMayEchoAndKeep() {
  // the search of a command line and the redaction compare the whole scheme, the first letter included
  Check(authlink::LinkInCommandLine(L"app.exe xrnetwork://auth?x=1").empty() &&
            authlink::RedactCommandLine(L"xrnetwork:auth?s=SECRET") == L"xrnetwork:auth?s=SECRET",
        "edges: a scheme that differs in its first letter only is no link in a command line, and is left as it is");

  // a scheme is echoed from one to sixteen plain letters, a host up to thirty-two; past that, or with a '#' where the host
  // ends, or with a character no plain token has, it is not
  const auto letters = [](std::size_t length, char c) { return std::string(length, c); };
  Check(authlink::RedactUrl("a://h/x") == "a://h [redacted 7 chars]", "edges: a scheme of one letter is echoed");
  Check(authlink::RedactUrl(letters(16, 'a') + "://h/x") == letters(16, 'a') + "://h [redacted " + std::to_string(16 + 6) + " chars]",
        "edges: a scheme of sixteen letters is echoed");
  Check(authlink::RedactUrl(letters(17, 'a') + "://h/x") == "[redacted " + std::to_string(17 + 6) + " chars]",
        "edges: a scheme of seventeen letters is not");
  Check(authlink::RedactUrl("://h/x") == "[redacted 6 chars]", "edges: no scheme at all is not echoed either");
  Check(authlink::RedactUrl("urnetwork://" + letters(32, 'h') + "/x") ==
            "urnetwork://" + letters(32, 'h') + " [redacted " + std::to_string(12 + 32 + 2) + " chars]",
        "edges: a host of thirty-two letters is echoed");
  Check(authlink::RedactUrl("urnetwork://" + letters(33, 'h') + "/x") ==
            "urnetwork://* [redacted " + std::to_string(12 + 33 + 2) + " chars]",
        "edges: a host of thirty-three letters is not");
  Check(authlink::RedactUrl("urnetwork://auth#fragment") == "urnetwork://auth [redacted 25 chars]",
        "edges: a host that a '#' ends is echoed");
  Check(authlink::RedactUrl("urnetwork://user:SECRETPW@host/?x=1") == "urnetwork://* [redacted 35 chars]",
        "edges: a host with userinfo in front of it is a '*', exactly");
  const std::string plain = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._+-";
  for (int byte = 1; byte < 256; ++byte) {
    const char c = static_cast<char>(byte);
    const bool isPlain = plain.find(c) != std::string::npos;
    const std::string called = "#" + std::to_string(byte);
    if (std::string_view("/?#:@").find(c) == std::string_view::npos) {
      const std::string hostUrl = std::string("urnetwork://a") + c + "b";
      const std::string wantHost = (isPlain ? hostUrl : std::string("urnetwork://*")) + " [redacted " + std::to_string(hostUrl.size()) + " chars]";
      Check(authlink::RedactUrl(hostUrl) == wantHost, "edges: byte " + called + " in a host is " + (isPlain ? "plain" : "not plain"));
    }
    if (std::string_view(":/").find(c) == std::string_view::npos) {
      const std::string schemeUrl = std::string("a") + c + "b://h";
      const std::string wantScheme = (isPlain ? schemeUrl + " " : std::string()) + "[redacted " + std::to_string(schemeUrl.size()) + " chars]";
      Check(authlink::RedactUrl(schemeUrl) == wantScheme, "edges: byte " + called + " in a scheme is " + (isPlain ? "plain" : "not plain"));
    }
  }

  // what is taken for a redaction already made: a host of thirty-two, the digits 0 to 9 and nothing beside them, at least one,
  // and as many as the window after a link holds (twenty-two)
  const auto again = [](const std::string& text) { return authlink::RedactLogText(text); };
  const std::string own32 = "urnetwork://" + letters(32, 'h') + " [redacted 99 chars]";
  Check(again(own32) == own32, "edges: a redaction whose host has thirty-two letters is its own");
  Check(again("urnetwork://" + letters(33, 'h') + " [redacted 99 chars]").find(letters(33, 'h')) == std::string::npos,
        "edges: words after a host of thirty-three letters are no redaction of ours");
  for (const std::string digits : {"0", "9", "09", "1234567890"}) {
    const std::string own = "urnetwork://auth [redacted " + digits + " chars]";
    Check(again(own) == own, "edges: " + digits + " is a length");
  }
  for (const std::string notDigits : {":5", "/5", "5:", "5/", "a", ""}) {
    const std::string words = "urnetwork://auth [redacted " + notDigits + " chars]";
    Check(again(words) == "urnetwork://auth [redacted 16 chars]" + words.substr(16),
          "edges: '" + notDigits + "' is no length: the link before it is reduced, and the words are kept");
  }
  const std::string own22 = "urnetwork://auth [redacted " + letters(22, '7') + " chars]";
  const std::string past22 = "urnetwork://auth [redacted " + letters(23, '7') + " chars]";
  Check(again(own22) == own22, "edges: a length of twenty-two digits is read in full");
  Check(again(past22) != past22, "edges: the window after a link holds twenty-two digits, and no more");
}

}  // namespace

int main() {
  TestALinkInACommandLineIsFoundWhateverItsCase();
  TestTheConsolesLinkIsFoundAndNeverLogged();
  TestRedaction();
  TestLoggedTextIsRedactedLineByLine();
  TestARedactionIsNotRedactedAgain();
  TestTheEdgesOfWhatTheLogMayEchoAndKeep();
  std::cout << (gCases - gFailures) << "/" << gCases << " auth link checks passed\n";
  return gFailures == 0 ? 0 : 1;
}
