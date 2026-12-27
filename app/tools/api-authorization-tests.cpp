// The api's credential across a session teardown (App/SdkHost.cpp). A session's
// DeviceRemote owns the api's credential, and closing it leaves the api with
// none (sdk Api.closeDeviceOwner), while the balance, the referral code, the
// preferences and the wallet are read with no session too. So every teardown
// that leaves the person signed in puts the stored user jwt back. SdkHost
// needs the SDK and Windows, so this reads its source, on any host with a
// C++20 compiler:
//
//   c++ -std=c++20 api-authorization-tests.cpp -o /tmp/api-authorization-tests && /tmp/api-authorization-tests ..
//
// Linux's app/tests/ApiAuthorizationWiringTest.cpp holds its app to the same.
//
// SPDX-License-Identifier: MPL-2.0

#include <cctype>
#include <cstddef>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {

int gFailures = 0;

void Expect(bool ok, const std::string& message) {
  if (ok) return;
  ++gFailures;
  std::cout << "  FAIL " << message << "\n";
}

std::string ReadFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  Expect(static_cast<bool>(in), "cannot read " + path);
  std::ostringstream out;
  out << in.rdbuf();
  return out.str();
}

// `text` without its line comments, every run of whitespace one space.
std::string Squeezed(const std::string& text) {
  std::string out;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '/' && i + 1 < text.size() && text[i + 1] == '/') {
      while (i < text.size() && text[i] != '\n') ++i;
      if (!out.empty() && out.back() != ' ') out += ' ';
      continue;
    }
    if (!std::isspace(static_cast<unsigned char>(text[i]))) {
      out += text[i];
    } else if (!out.empty() && out.back() != ' ') {
      out += ' ';
    }
  }
  return out;
}

// The function whose definition starts with `signature`, to its closing brace
// in the first column; "" when the source has none.
std::string FunctionBody(const std::string& source, const std::string& signature) {
  const std::size_t begin = source.find("\n" + signature);
  if (begin == std::string::npos) return {};
  const std::size_t end = source.find("\n}", begin);
  return source.substr(begin, end == std::string::npos ? end : end - begin);
}

std::size_t CountOf(const std::string& text, const std::string& needle) {
  std::size_t count = 0;
  for (std::size_t at = text.find(needle); at != std::string::npos;
       at = text.find(needle, at + needle.size())) {
    ++count;
  }
  return count;
}

}  // namespace

int main(int argc, char** argv) {
  const std::string appDir = 1 < argc ? argv[1] : "..";
  const std::string host = ReadFile(appDir + "/src/App/SdkHost.cpp");
  const std::string restored = "RestoreApiAuthorizationLocked();";

  // the sdk reads what is stored, and installs nothing where there is none
  const std::string restore =
      Squeezed(FunctionBody(host, "void SdkHost::RestoreApiAuthorizationLocked()"));
  Expect(restore.find("stored = !storedSignIn_.byJwt.empty();") != std::string::npos,
         "whether the user jwt is stored is read from the published sign-in");
  Expect(restore.find("setByJwt(") == std::string::npos, "the sdk alone installs what is stored");
  const std::string named = " api_->setNetworkCredentialStore(*localState_);";
  Expect(restore.find("networkSpace_->restoreApiAuthorization(); if (stored)" + named) !=
             std::string::npos,
         "the stored sign-in goes back, and a user jwt with the store it is renewed in");

  // a launch and a network switch name the store too: with no session no device
  // does, and a jwt without its store is never renewed
  for (const char* signature : {"bool SdkHost::Initialize(", "bool SdkHost::ApplyNetworkServer("}) {
    Expect(Squeezed(FunctionBody(host, signature))
                   .find("networkSpace_->restoreApiAuthorization(); if (!stored.byJwt.empty())" +
                         named) != std::string::npos,
           std::string(signature) + "...) names the store of the stored sign-in it installs");
  }

  // each teardown that leaves the person signed in, by its arguments: a dead
  // service's session, a Disconnect or a stale session, a refused device rpc.
  // The credential goes back behind the catch, so after a failed one too
  const std::string code = Squeezed(host);
  for (const char* log : {"teardown of the dead session failed",
                          "teardown of the stale session failed",
                          "teardown of the refused rpc session failed"}) {
    const std::size_t failed = code.find(log);
    const std::size_t begin =
        failed == std::string::npos ? failed : code.rfind("TeardownSessionLocked(", failed);
    const bool found = begin != std::string::npos;
    Expect(found, std::string("no teardown logs \"") + log + "\"");
    if (!found) continue;
    const std::string caught = std::string(log) + ": {}\", e.what()); } " + restored;
    Expect(code.compare(failed, caught.size(), caught) == 0,
           std::string("the api's credential goes back right after the teardown that logs \"") +
               log + "\"");
  }

  // and no other: a sign-out and a quit leave the api without one, a network
  // switch and a registration install their own
  Expect(CountOf(code, restored) == 3, "three teardowns leave the person signed in");

  std::cout << (gFailures == 0 ? "api-authorization-tests: ok\n" : "api-authorization-tests: FAILED\n");
  return gFailures == 0 ? 0 : 1;
}
