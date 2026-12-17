// ReleaseSignatures -- the update helper's check of a release's signed
// SHA256SUMS: both signatures. A release carries
//   SHA256SUMS       "<64 hex>  <asset name>" lines
//   SHA256SUMS.sig   the Ed25519 signature of SHA256SUMS (older apps read it)
//   SHA256SUMS.sigs  every signature of SHA256SUMS, one per line:
//                      urnetwork-signatures 1
//                      ed25519 <key id> <signature, base64>
//                      ml-dsa-87 <key id> <signature, base64>
// These are the rules of connect/releasesig, which every Go updater uses (the
// provider program, the macOS and Linux apps through the sdk). C++ here,
// because the helper runs elevated and loads no library of ours, and Windows
// 10 has no ML-DSA. tests/update_signature_test.go runs the same shared cases
// (tests/testdata/releasesig-vectors.json) on this code.
//
//   - Every signature covers the exact bytes of SHA256SUMS; an ML-DSA-87
//     signature also covers the label urnetwork-release-1 (FIPS 204 context).
//   - A key id is the first 8 bytes of SHA-256(kind, a zero byte, public key),
//     hex. A line with an unknown kind or key is skipped.
//   - A repeated line, a bad line, another first line, or a file over 64 KiB
//     makes SHA256SUMS.sigs unreadable.
//   - What the helper demands is built in (kSigState, kReleaseA), the same as
//     connect/releasesig's DefaultPolicy: since release A+1 a good Ed25519
//     signature (State1), with a missing or bad ML-DSA-87 one only logged,
//     and both for a release dated RequireBothFrom() or later: release A's
//     day plus 28 days.
//
// ML-DSA-87 is mldsa-native's (third_party/mldsa-native, verify only).
// Ed25519 is UpdateSignature.h's.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "UpdateSignature.h"
#include "urnw_mldsa87.h"

namespace urnw::update {

inline constexpr std::string_view kSumsSignaturesAssetName = "SHA256SUMS.sigs";
inline constexpr std::string_view kSigsHeader = "urnetwork-signatures 1";
inline constexpr std::size_t kMaxSigsBytes = 64 * 1024;
inline constexpr std::string_view kReleaseContext = "urnetwork-release-1";

// How much the helper demands (design H4, section 3.3).
enum class SigState {
  State0 = 0,  // Ed25519 checked when present; ML-DSA-87 only logged
  State1 = 1,  // Ed25519 demanded; ML-DSA-87 only logged
  State2 = 2,  // both demanded
  State3 = 3,  // ML-DSA-87 demanded; Ed25519 not looked at
};

// Built in, one constant per release, the same as connect/releasesig's
// DefaultPolicy. Release A is v2026.12.16-1126789500, the first store release
// that checks ML-DSA-87. kReleaseA is the day it landed (yyyy.m.d, UTC,
// unpadded): the later of the App Store's approval and Play production at
// 100%, connect/releasesig's ReleaseA. It is the only date the helper names
// (owner 2026-12-17: "A + 28 days, from A's real date"): fill it in when A
// lands, before A+1 merges; until then the tests fail. A release at or above
// RequireBothFrom() needs both signatures whatever kSigState says.
inline constexpr SigState kSigState = SigState::State1;
inline constexpr std::string_view kReleaseA = "";
inline constexpr int kBothAfterReleaseADays = 28;

// The day `releaseA` names plus kBothAfterReleaseADays, as a release version
// (yyyy.m.d, unpadded, as warpctl writes it); "" when `releaseA` is not a day
// written that way.
inline std::string BothFrom(std::string_view releaseA) {
  std::array<unsigned, 3> numbers{};
  std::size_t part = 0;
  std::size_t digits = 0;
  for (std::size_t i = 0; i <= releaseA.size(); ++i) {
    const char c = i < releaseA.size() ? releaseA[i] : '.';
    if (c >= '0' && c <= '9') {
      // no leading zero in the month or the day
      if (part > 0 && digits == 0 && c == '0') return "";
      if (++digits > (part == 0 ? 4u : 2u)) return "";
      numbers[part] = numbers[part] * 10 + static_cast<unsigned>(c - '0');
      continue;
    }
    if (c != '.' || (part == 0 ? digits != 4 : digits == 0) || part > 2) return "";
    if (i == releaseA.size()) {
      if (part != 2) return "";
      break;
    }
    ++part;
    digits = 0;
  }
  const std::chrono::year_month_day day{std::chrono::year{static_cast<int>(numbers[0])}, std::chrono::month{numbers[1]},
                                        std::chrono::day{numbers[2]}};
  if (!day.ok()) return "";
  const std::chrono::year_month_day both{std::chrono::sys_days{day} + std::chrono::days{kBothAfterReleaseADays}};
  return std::to_string(static_cast<int>(both.year())) + "." + std::to_string(static_cast<unsigned>(both.month())) +
         "." + std::to_string(static_cast<unsigned>(both.day()));
}

// From this release version (yyyy.m.d) on, both signatures are demanded:
// release A's day plus 28 days; "" while kReleaseA is.
inline std::string RequireBothFrom() { return BothFrom(kReleaseA); }

struct TrustedKey {
  std::string kind;   // "ed25519" or "ml-dsa-87"
  std::string keyId;  // 16 hex
  std::vector<std::uint8_t> publicKey;
};

// The keys the helper trusts: for each kind a daily key and a spare (key
// ceremony of 2026-12-04). Today's Ed25519 key comes first.
inline const std::vector<TrustedKey>& ReleaseKeys() {
  static const std::vector<TrustedKey> keys = [] {
    const auto key = [](std::string kind, std::string keyId, std::string_view base64) {
      return TrustedKey{std::move(kind), std::move(keyId), DecodeBase64(base64).value_or(std::vector<std::uint8_t>{})};
    };
    return std::vector<TrustedKey>{
        key("ed25519", "77c9bf1d670fbaf9", kReleasePublicKeyBase64),
        key("ed25519", "43c1edbd544356b7", "ivegkIUuhT+0ozGXw876jPYIIpchOgVhWgED+e4AmBE="),
        key("ml-dsa-87", "82f01731c84c8e10",
            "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"),
        key("ml-dsa-87", "b2c6d071a849bbf5",
            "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"),
    };
  }();
  return keys;
}

enum class SigOutcome { Missing, Good, Bad };

inline const char* OutcomeName(SigOutcome outcome) {
  switch (outcome) {
    case SigOutcome::Good: return "good";
    case SigOutcome::Bad: return "bad";
    case SigOutcome::Missing: break;
  }
  return "missing";
}

struct SigLine {
  std::string name;
  std::string keyId;
  std::vector<std::uint8_t> signature;
};

// SHA256SUMS.sigs read strictly; nullopt (with `error`) when unreadable.
inline std::optional<std::vector<SigLine>> ParseSigs(std::string_view sigs, std::string& error) {
  if (sigs.size() > kMaxSigsBytes) {
    error = "over 64 KiB";
    return std::nullopt;
  }
  if (sigs.empty() || sigs.back() != '\n') {
    error = "no newline at the end";
    return std::nullopt;
  }
  std::vector<SigLine> lines;
  std::set<std::string> seen;
  bool first = true;
  std::size_t start = 0;
  while (start < sigs.size()) {
    const std::size_t end = sigs.find('\n', start);
    const std::string_view line = sigs.substr(start, end - start);
    start = end + 1;
    if (first) {
      first = false;
      if (line != kSigsHeader) {
        error = "the first line is not \"urnetwork-signatures 1\"";
        return std::nullopt;
      }
      continue;
    }
    // "<kind> <16 hex> <base64>": kind [a-z0-9][a-z0-9-]{0,31}
    const std::size_t a = line.find(' ');
    const std::size_t b = a == std::string_view::npos ? a : line.find(' ', a + 1);
    if (b == std::string_view::npos || line.find(' ', b + 1) != std::string_view::npos) {
      error = "a bad line";
      return std::nullopt;
    }
    const std::string_view name = line.substr(0, a);
    const std::string_view keyId = line.substr(a + 1, b - a - 1);
    const std::string_view signature = line.substr(b + 1);
    bool ok = !name.empty() && name.size() <= 32 && name[0] != '-' && keyId.size() == 16 && !signature.empty();
    for (char c : name) ok = ok && ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-');
    for (char c : keyId) ok = ok && ((c >= 'a' && c <= 'f') || (c >= '0' && c <= '9'));
    const auto bytes = ok ? DecodeBase64(signature) : std::nullopt;
    if (!bytes) {
      error = "a bad line";
      return std::nullopt;
    }
    if (!seen.insert(std::string(name) + " " + std::string(keyId)).second) {
      error = "a repeated line";
      return std::nullopt;
    }
    lines.push_back({std::string(name), std::string(keyId), *bytes});
  }
  return lines;
}

// A release version, yyyy.m.d with an optional build number; nullopt when
// `text` is not one.
inline std::optional<std::array<std::uint64_t, 4>> ParseReleaseVersion(std::string_view text) {
  if (!text.empty() && text.front() == 'v') text.remove_prefix(1);
  std::array<std::uint64_t, 4> parts{};
  std::size_t part = 0;
  std::size_t digits = 0;
  for (std::size_t i = 0; i <= text.size(); ++i) {
    const char c = i < text.size() ? text[i] : '\0';
    if (c >= '0' && c <= '9') {
      if (++digits > 18) return std::nullopt;
      parts[part] = parts[part] * 10 + static_cast<std::uint64_t>(c - '0');
      continue;
    }
    const bool limits = (part == 0 && digits == 4) || ((part == 1 || part == 2) && digits >= 1 && digits <= 2) ||
                        (part == 3 && digits >= 1);
    if (!limits) return std::nullopt;
    if (c == '\0') return part >= 2 ? std::optional(parts) : std::nullopt;
    if (part < 2 ? c != '.' : part == 2 ? (c != '-' && c != '+') : true) return std::nullopt;
    ++part;
    digits = 0;
  }
  return std::nullopt;
}

struct ReleaseSignaturesCheck {
  SignatureVerdict verdict = SignatureVerdict::Refused;
  std::string reason;
  std::string log;  // what was checked, for the helper's log
  SigOutcome ed25519 = SigOutcome::Missing;
  SigOutcome mlDsa87 = SigOutcome::Missing;
};

// The decision. `sums`, `sig` and `sigs` are the release's files, nullopt
// when it has none; `version` is the release's version as its file names
// carry it; `actualSha256Hex` is the installer's SHA-256 as the helper hashed
// it.
inline ReleaseSignaturesCheck CheckReleaseSignatures(const std::vector<TrustedKey>& keys, SigState state,
                                                     std::string_view requireBothFrom, std::string_view version,
                                                     const std::optional<std::string>& sums,
                                                     const std::optional<std::string>& sig,
                                                     const std::optional<std::string>& sigs,
                                                     std::string_view fileName, std::string_view actualSha256Hex) {
  ReleaseSignaturesCheck out;
  if (!version.empty() && version.front() == 'v') version.remove_prefix(1);
  const auto releaseVersion = ParseReleaseVersion(version);
  if (version.empty() || fileName.find(version) == std::string_view::npos || !releaseVersion) {
    out.reason = std::string(fileName) + " does not carry the release version " + std::string(version);
    return out;
  }
  if (!requireBothFrom.empty() && state < SigState::State2) {
    const auto from = ParseReleaseVersion(requireBothFrom);
    if (!from) {
      out.reason = "the built-in RequireBothFrom is not a release version";
      return out;
    }
    if (!(*releaseVersion < *from)) {
      state = SigState::State2;
      out.log += "release " + std::string(version) + " is at or above " + std::string(requireBothFrom) +
                 ": both signatures are demanded; ";
    }
  }
  if (!sums && (sig || sigs)) {
    out.reason = "the release has signatures but no SHA256SUMS";
    return out;
  }
  std::string sigsError;
  std::optional<std::vector<SigLine>> lines;
  if (sigs) {
    lines = ParseSigs(*sigs, sigsError);
    if (!lines) out.log += "SHA256SUMS.sigs is unreadable: " + sigsError + "; ";
  }
  const auto combine = [](const std::vector<SigOutcome>& outcomes) {
    SigOutcome result = SigOutcome::Missing;
    for (SigOutcome o : outcomes) {
      if (o == SigOutcome::Bad) return SigOutcome::Bad;
      if (o == SigOutcome::Good) result = SigOutcome::Good;
    }
    return result;
  };
  if (sums) {
    std::vector<SigOutcome> ed;
    std::vector<SigOutcome> ml;
    const auto edVerifies = [&](const TrustedKey& key, const std::vector<std::uint8_t>& signature) {
      if (key.publicKey.size() != 32 || signature.size() != 64) return false;
      PublicKey publicKey{};
      std::array<std::uint8_t, 64> bytes{};
      std::memcpy(publicKey.data(), key.publicKey.data(), 32);
      std::memcpy(bytes.data(), signature.data(), 64);
      return VerifyEd25519(publicKey, bytes, *sums);
    };
    if (sig) {
      // SHA256SUMS.sig names no key: it must verify with one of ours
      std::string_view text = *sig;
      while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) text.remove_suffix(1);
      const auto bytes = DecodeBase64(text);
      bool good = false;
      for (const TrustedKey& key : keys) {
        if (key.kind == "ed25519" && bytes && edVerifies(key, *bytes)) good = true;
      }
      ed.push_back(good ? SigOutcome::Good : SigOutcome::Bad);
    }
    for (const SigLine& line : lines.value_or(std::vector<SigLine>{})) {
      for (const TrustedKey& key : keys) {
        if (key.kind != line.name || key.keyId != line.keyId) continue;
        if (line.name == "ed25519") {
          ed.push_back(edVerifies(key, line.signature) ? SigOutcome::Good : SigOutcome::Bad);
        } else if (line.name == "ml-dsa-87") {
          const bool good =
              urnw_mldsa87_verify(line.signature.data(), line.signature.size(),
                                  reinterpret_cast<const std::uint8_t*>(sums->data()), sums->size(),
                                  reinterpret_cast<const std::uint8_t*>(kReleaseContext.data()), kReleaseContext.size(),
                                  key.publicKey.data(), key.publicKey.size()) == 1;
          ml.push_back(good ? SigOutcome::Good : SigOutcome::Bad);
        }
      }
    }
    out.ed25519 = combine(ed);
    out.mlDsa87 = sigs && !lines ? SigOutcome::Bad : combine(ml);
  }
  out.log += std::string("signatures of release ") + std::string(version) + ": ed25519 " + OutcomeName(out.ed25519) +
             ", ml-dsa-87 " + OutcomeName(out.mlDsa87) + " (state " + std::to_string(static_cast<int>(state)) + ")";
  const auto refuse = [&](std::string reason) {
    out.verdict = SignatureVerdict::Refused;
    out.reason = std::move(reason);
    return out;
  };
  switch (state) {
    case SigState::State0:
      if (out.ed25519 == SigOutcome::Bad) return refuse("the Ed25519 signature of SHA256SUMS does not verify");
      break;
    case SigState::State1:
      if (out.ed25519 != SigOutcome::Good) return refuse(std::string("the Ed25519 signature of SHA256SUMS is ") + OutcomeName(out.ed25519));
      break;
    case SigState::State2:
      if (out.ed25519 != SigOutcome::Good || out.mlDsa87 != SigOutcome::Good) {
        return refuse(std::string("both signatures are demanded: ed25519 ") + OutcomeName(out.ed25519) + ", ml-dsa-87 " +
                      OutcomeName(out.mlDsa87));
      }
      break;
    case SigState::State3:
      if (out.mlDsa87 != SigOutcome::Good) return refuse(std::string("the ML-DSA-87 signature of SHA256SUMS is ") + OutcomeName(out.mlDsa87));
      break;
  }
  const bool trusted = out.mlDsa87 == SigOutcome::Good || (state != SigState::State3 && out.ed25519 == SigOutcome::Good);
  if (!trusted) {
    // only State0 gets here: no good signature, and none demanded
    out.verdict = SignatureVerdict::Unsigned;
    out.reason = "the release is not signed";
    return out;
  }
  const std::optional<std::string> want = SumsDigestFor(*sums, fileName);
  if (!want) return refuse("the signed SHA256SUMS has no single well-formed line for " + std::string(fileName));
  std::string actual(actualSha256Hex);
  for (char& c : actual) {
    if (c >= 'A' && c <= 'F') c = static_cast<char>(c - 'A' + 'a');
  }
  if (actual != *want) {
    return refuse("SHA-256 " + actual + " is not the signed SHA256SUMS's " + *want + " for " + std::string(fileName));
  }
  out.verdict = SignatureVerdict::Verified;
  out.reason = "the signed SHA256SUMS vouches for " + std::string(fileName);
  return out;
}

}  // namespace urnw::update
