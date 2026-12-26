// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "TeamSignIn.h"

#include <wincrypt.h>

#include <filesystem>
#include <fstream>
#include <string_view>
#include <system_error>
#include <utility>

#include "Log.h"
#include "Paths.h"

namespace urnw {
namespace {

static_assert(teamsignin::kErrorCodeRequired == std::string_view(urnet::TeamSsoRequiredErrorCode));
static_assert(teamsignin::kOffered == urnet::TeamLoginOffered);
static_assert(teamsignin::kOpening == urnet::TeamLoginOpening);
static_assert(teamsignin::kBrowser == urnet::TeamLoginBrowser);
static_assert(teamsignin::kFinishing == urnet::TeamLoginFinishing);
static_assert(teamsignin::kLink == urnet::TeamLoginLink);
static_assert(teamsignin::kLinking == urnet::TeamLoginLinking);
static_assert(teamsignin::kPending == urnet::TeamLoginPending);
static_assert(teamsignin::kDone == urnet::TeamLoginDone);
static_assert(teamsignin::kFailed == urnet::TeamLoginFailed);
static_assert(teamsignin::kOwnSignIn == urnet::TeamLoginErrorOwnSignIn);

// ---- what is kept while the browser has the person ------------------------------
// It redeems the sign-in, so it is protected for this Windows user and never logged.

constexpr char kEntropy[] = "URnetwork Windows team sign-in v1";
constexpr std::uintmax_t kMaxKeptBytes = 64 * 1024;

DATA_BLOB BlobOf(const std::string& bytes) {
  DATA_BLOB blob{};
  blob.cbData = static_cast<DWORD>(bytes.size());
  blob.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(bytes.data()));
  return blob;
}

void DropKept() {
  std::error_code error;
  std::filesystem::remove(TeamSignInFile(), error);
}

std::string ReadKept() {
  std::error_code error;
  const std::filesystem::path path = TeamSignInFile();
  const std::uintmax_t size = std::filesystem::file_size(path, error);
  if (error || size == 0 || kMaxKeptBytes < size) return {};
  std::string bytes(static_cast<size_t>(size), '\0');
  std::ifstream file(path, std::ios::binary);
  if (!file.read(bytes.data(), static_cast<std::streamsize>(bytes.size()))) return {};
  DATA_BLOB input = BlobOf(bytes);
  DATA_BLOB entropy = BlobOf(kEntropy);
  DATA_BLOB output{};
  if (!::CryptUnprotectData(&input, nullptr, &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)) return {};
  std::string kept(reinterpret_cast<const char*>(output.pbData), output.cbData);
  ::SecureZeroMemory(output.pbData, output.cbData);
  ::LocalFree(output.pbData);
  return kept;
}

bool WriteKept(const std::string& kept) {
  DATA_BLOB input = BlobOf(kept);
  DATA_BLOB entropy = BlobOf(kEntropy);
  DATA_BLOB output{};
  if (!::CryptProtectData(&input, L"URnetwork team sign-in", &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN,
                          &output)) {
    return false;
  }
  const std::string bytes(reinterpret_cast<const char*>(output.pbData), output.cbData);
  ::LocalFree(output.pbData);
  const std::filesystem::path path = TeamSignInFile();
  std::filesystem::path next = path;
  next += L".tmp";
  {
    std::ofstream file(next, std::ios::binary | std::ios::trunc);
    file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (!file.flush()) return false;
  }
  if (::MoveFileExW(next.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
  std::error_code error;
  std::filesystem::remove(next, error);
  return false;
}

// Keeps the attempt while the browser or the link has the person, and nothing otherwise.
void Keep(const urnet::TeamLoginViewController& controller) {
  const std::string kept = controller.encode();
  if (kept.empty()) {
    DropKept();
  } else if (!WriteKept(kept)) {
    // it still works while the app runs
    LogWarn("team sign-in: could not be kept for the app's next start");
  }
}

}  // namespace

TeamSignIn::TeamSignIn(sidecar::Loops loops, Seams seams)
    : loops_(loops), seams_(std::move(seams)), holder_(std::move(loops), [this](const auto& snapshot) {
        Hear(snapshot.get());
      }) {}

sidecar::Post TeamSignIn::Main() const {
  return [main = loops_.main, weak = std::weak_ptr<bool>(alive_)](auto then) {
    return main([weak, then = std::move(then)] {
      if (weak.lock()) then();
    });
  };
}

void TeamSignIn::SetScreen(bool there) {
  if (there == open_) return;
  if (there) {
    OpenController();
  } else {
    Close(true);
  }
  seams_.changed();
}

void TeamSignIn::Restart() {
  if (!open_) return;
  Close(true);
  OpenController();
  seams_.changed();
}

void TeamSignIn::End() {
  if (open_) Close(false);
}

void TeamSignIn::OpenController() {
  open_ = true;
  flow_.Reset();
  holder_.Open([open = seams_.open] {
    Controller controller = open();
    // an attempt that an earlier run of the app left in the browser, or at the link
    if (controller) {
      if (const std::string kept = ReadKept(); !kept.empty()) controller.restore(kept);
    }
    return controller;
  });
  holder_.SetShown(true);
}

void TeamSignIn::Close(bool drops) {
  open_ = false;
  epoch_ = 0;
  linking_ = false;
  // whoever waited is signed in by now, or the app goes
  own_.reset();
  if (drops) {
    // after what is under way there
    holder_.Act([](const Controller&) { DropKept(); }, [] { DropKept(); });
  }
  holder_.Close();
  flow_.Reset();
}

void TeamSignIn::Look(const std::string& email) {
  holder_.Act([email](const Controller& c) { c.look(email); });
}

void TeamSignIn::Open() {
  epoch_ = seams_.begin();
  holder_.Act([](const Controller& c) { c.open(); });
}

void TeamSignIn::Leave() {
  holder_.Act([](const Controller& c) { c.cancel(); });
  if (std::optional<Own> own = TakeOwn()) {
    seams_.signIn(own->byJwt, own->epoch, std::move(own->done));
    seams_.changed();
  }
}

void TeamSignIn::Return(const std::string& url, bool signInScreen) {
  LogInfo("team sign-in: the browser came back");
  if (!open_) {
    // somebody is signed in: it is nobody's any more
    if (!signInScreen) return;
    OpenController();
  }
  if (epoch_ == 0) epoch_ = seams_.begin();
  holder_.Act([url](const Controller& c) { c.return_(url); });
}

bool TeamSignIn::TakesOwn(const std::string& byJwt, uint64_t epoch, const Done& done) {
  if (!linking_.load()) return false;
  return Main()([this, own = Own{byJwt, epoch, done}] { OnOwn(own); });
}

void TeamSignIn::OnOwn(Own own) {
  if (!flow_.TakesOwn()) {
    // the person left the link meanwhile
    seams_.signIn(own.byJwt, own.epoch, std::move(own.done));
    return;
  }
  const bool opens = flow_.OpensForOwn();
  own_ = std::move(own);
  flow_.SetOwnWaits(true);
  linking_ = false;
  holder_.Act([byJwt = own_->byJwt, opens](const Controller& c) {
    c.link(byJwt);
    if (opens) c.open();
  });
  seams_.changed();
}

std::optional<TeamSignIn::Own> TeamSignIn::TakeOwn() {
  flow_.SetOwnWaits(false);
  linking_ = flow_.TakesOwn();
  return std::exchange(own_, std::nullopt);
}

void TeamSignIn::Hear(const Snapshot* snapshot) {
  if (!snapshot) {
    // no controller to be had: the person's own ways are there without it
    if (std::optional<Own> own = TakeOwn()) seams_.signIn(own->byJwt, own->epoch, std::move(own->done));
    return;
  }
  const teamsignin::Flow::Does does = flow_.Hear({.state = snapshot->state_id,
                                                  .error = snapshot->error_id,
                                                  .email = snapshot->email,
                                                  .team = snapshot->network_name,
                                                  .openId = snapshot->open_id});
  linking_ = flow_.TakesOwn();
  // kept before the browser has the person
  holder_.Act([](const Controller& c) { Keep(c); });
  if (does.browse) {
    holder_.Act([this, main = Main(), browse = seams_.browse, url = snapshot->url](const Controller&) {
      if (browse(url)) return;
      main([this] {
        LogWarn("team sign-in: the browser didn't open");
        flow_.SetNotOpened();
        seams_.changed();
      });
    });
  }
  if (does.take) {
    holder_.Act([this, main = Main()](const Controller& c) {
      main([this, byJwt = c.takeByJwt()] { OnTaken(byJwt); });
    });
  }
  if (does.dropOwn) {
    if (std::optional<Own> own = TakeOwn()) seams_.refuse(own->epoch, std::move(own->done));
  }
  seams_.changed();
}

void TeamSignIn::OnTaken(const std::string& byJwt) {
  std::optional<Own> own = TakeOwn();
  // the sign-in it was linked to is the same person's: this one is the Team's
  const std::string& signsIn = byJwt.empty() && own ? own->byJwt : byJwt;
  if (signsIn.empty()) {
    Restart();
    return;
  }
  const uint64_t epoch = own ? own->epoch : epoch_ == 0 ? seams_.begin() : epoch_;
  seams_.signIn(signsIn, epoch, [this, main = Main(), hears = own ? own->done : seams_.ended](AuthResult result) {
    // the credential is given once, so another try starts over
    if (!result.ok) main([this] { Restart(); });
    if (hears) hears(result);
  });
}

}  // namespace urnw
