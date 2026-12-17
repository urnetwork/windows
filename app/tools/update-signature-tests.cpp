// Executable spec for the update's second signature check
// (Common/UpdateSignature.h): SHA-512 and Ed25519 against known answers, the
// SHA256SUMS line format, and what CheckReleaseSignature decides for each
// shape of release, with a test key injected in place of the release key.
// The test key is the one Go's crypto/ed25519 derives from the seed
// 01 02 .. 20, and its signature below is Go's over kSums.
//
//   c++ -std=c++20 -I ../src/Common update-signature-tests.cpp -o /tmp/update-signature-tests
//   /tmp/update-signature-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "ReleaseSignatures.h"
#include "UpdateSignature.h"

using namespace urnw::update;

namespace {

int gFailures = 0;
int gCases = 0;

void Check(bool condition, const std::string& what) {
  ++gCases;
  if (!condition) {
    ++gFailures;
    std::cout << "  FAIL " << what << "\n";
  }
}

std::string Hex(const std::uint8_t* data, std::size_t size) {
  static constexpr char kDigits[] = "0123456789abcdef";
  std::string out;
  for (std::size_t i = 0; i < size; ++i) {
    out.push_back(kDigits[data[i] >> 4]);
    out.push_back(kDigits[data[i] & 15]);
  }
  return out;
}

template <std::size_t N>
std::array<std::uint8_t, N> FromHex(std::string_view hex) {
  std::array<std::uint8_t, N> out{};
  auto v = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
  for (std::size_t i = 0; i < N; ++i) out[i] = static_cast<std::uint8_t>(v(hex[2 * i]) * 16 + v(hex[2 * i + 1]));
  return out;
}

std::string FromHexString(std::string_view hex) {
  std::string out;
  auto v = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
  for (std::size_t i = 0; i + 1 < hex.size(); i += 2) out.push_back(static_cast<char>(v(hex[i]) * 16 + v(hex[i + 1])));
  return out;
}

constexpr std::string_view kAsset = "URnetwork-2026.11.25-x64.msi";
constexpr std::string_view kAssetSha = "1483b22fc51e1d3556f0622b4e9de2ce65a546f482b54d6d67cbacf181cc03a5";
const std::string kSums =
    "1483b22fc51e1d3556f0622b4e9de2ce65a546f482b54d6d67cbacf181cc03a5  URnetwork-2026.11.25-x64.msi\n"
    "0000000000000000000000000000000000000000000000000000000000000001  URnetwork-2026.11.25-arm64.msi\n";
const std::string kSig =
    "GcKfyipzcOsbGLq/SYu8q+/oSA47RNGzOAmmg3BvcASMsl9Pm977Wl9Vt9YjyXtrW4jm82gbC5qccX36DkWXDQ==\n";
const PublicKey kTestKey = *DecodePublicKey("ebVWLo/mVPlAeLES6KmLp5AfhTrmlb7X4OORC60ElmQ=");
const PublicKey kOtherKey = *DecodePublicKey("J07WsmgF0v6NBgUp7povKHY7aXbZxf0d7jj/NrO3aTk=");

void Sha512KnownAnswers() {
  const auto abc = sig_detail::Sha512(reinterpret_cast<const std::uint8_t*>("abc"), 3);
  Check(Hex(abc.data(), 64) ==
            "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
            "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f",
        "SHA-512 of abc");
  std::uint8_t bytes[200];
  for (int i = 0; i < 200; ++i) bytes[i] = static_cast<std::uint8_t>(i);
  const auto two = sig_detail::Sha512(bytes, 200);
  Check(Hex(two.data(), 64) ==
            "986058e9895e2c2ab8f9e8cbdf801db12a44842a56a91d5a4e87b1fc98b29372"
            "2c4664142e42c3c551ff898646268cd92b84ed230b8c94bed7798d4f27cd7465",
        "SHA-512 of 200 bytes, two blocks");
}

void Rfc8032() {
  const auto pk1 = FromHex<32>("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a");
  const auto sig1 = FromHex<64>(
      "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b");
  Check(VerifyEd25519(pk1, sig1, ""), "RFC 8032 test 1 verifies");
  Check(!VerifyEd25519(pk1, sig1, "x"), "RFC 8032 test 1 on another message does not");
  const auto pk2 = FromHex<32>("3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c");
  const auto sig2 = FromHex<64>(
      "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00");
  Check(VerifyEd25519(pk2, sig2, FromHexString("72")), "RFC 8032 test 2 verifies");
  Check(!VerifyEd25519(pk1, sig2, FromHexString("72")), "test 2's signature under test 1's key does not");
  auto flipped = sig2;
  flipped[10] ^= 1;
  Check(!VerifyEd25519(pk2, flipped, FromHexString("72")), "a flipped R bit does not");
  // S + L: the same signature, malleated; refused by the S < L check.
  auto malleated = sig2;
  int carry = 0;
  for (int i = 0; i < 32; ++i) {
    const int sum = malleated[32 + i] + sig_detail::kL[i] + carry;
    malleated[32 + i] = static_cast<std::uint8_t>(sum);
    carry = sum >> 8;
  }
  Check(!VerifyEd25519(pk2, malleated, FromHexString("72")), "S + L is refused");
  auto sEqualsL = sig2;
  for (int i = 0; i < 32; ++i) sEqualsL[32 + i] = sig_detail::kL[i];
  Check(!VerifyEd25519(pk2, sEqualsL, FromHexString("72")), "S = L is refused");
  auto flippedS = sig2;
  flippedS[40] ^= 1;
  Check(!VerifyEd25519(pk2, flippedS, FromHexString("72")), "a flipped S bit does not");
  auto flippedKey = pk2;
  flippedKey[3] ^= 1;
  Check(!VerifyEd25519(flippedKey, sig2, FromHexString("72")), "a flipped key bit does not");
  Check(!VerifyEd25519(pk2, sig2, FromHexString("73")), "a flipped message bit does not");

  const auto pk3 = FromHex<32>("fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025");
  const auto sig3 = FromHex<64>(
      "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a");
  Check(VerifyEd25519(pk3, sig3, FromHexString("af82")), "RFC 8032 test 3 verifies");
  Check(!VerifyEd25519(pk3, sig3, FromHexString("af83")), "RFC 8032 test 3 on a flipped message bit does not");

  // Non-canonical encodings (RFC 8032 5.1.3: y >= p fails; x = 0 with the
  // sign bit set fails). A key that decodes to the identity makes [S]B = R
  // the whole check, so S = 1 and R = B "verify" under it unless the
  // encoding is refused.
  std::array<std::uint8_t, 64> baseSig{};
  baseSig[0] = 0x58;
  for (int i = 1; i < 32; ++i) baseSig[i] = 0x66;
  baseSig[32] = 1;
  std::array<std::uint8_t, 32> identity{};
  identity[0] = 1;
  Check(VerifyEd25519(identity, baseSig, "m"), "control: the canonical identity key accepts R = B, S = 1");
  std::array<std::uint8_t, 32> yPlusP{};  // y = p + 1
  yPlusP[0] = 0xee;
  for (int i = 1; i < 31; ++i) yPlusP[i] = 0xff;
  yPlusP[31] = 0x7f;
  Check(!VerifyEd25519(yPlusP, baseSig, "m"), "a key with y >= p is refused");
  auto negZero = identity;  // x = 0, sign bit 1
  negZero[31] |= 0x80;
  Check(!VerifyEd25519(negZero, baseSig, "m"), "a key with x = 0 and the sign bit set is refused");
  auto nonCanonicalR = baseSig;  // R = B's y + p: same point, other bytes
  {
    int carry = 0;
    for (int i = 0; i < 32; ++i) {
      const int pByte = i == 0 ? 0xed : i == 31 ? 0x7f : 0xff;
      const int sum = nonCanonicalR[i] + pByte + carry;
      nonCanonicalR[i] = static_cast<std::uint8_t>(sum);
      carry = sum >> 8;
    }
  }
  Check(!VerifyEd25519(identity, nonCanonicalR, "m"), "a non-canonical R is refused");
}

void Base64() {
  Check(DecodeBase64("") && DecodeBase64("")->empty(), "empty base64");
  Check(DecodeBase64("TWFu") == std::vector<std::uint8_t>{'M', 'a', 'n'}, "Man");
  Check(DecodeBase64("TWE=") == std::vector<std::uint8_t>{'M', 'a'}, "Ma");
  Check(DecodeBase64("TQ==") == std::vector<std::uint8_t>{'M'}, "M");
  Check(!DecodeBase64("TWE"), "unpadded is refused");
  Check(!DecodeBase64("TR=="), "bits in the padding are refused");
  Check(!DecodeBase64("T=E="), "data after = is refused");
  Check(!DecodeBase64("TW-u"), "url-safe alphabet is refused");
  Check(DecodePublicKey(kReleasePublicKeyBase64).has_value(), "the embedded release key decodes to 32 bytes");
  Check(ReleasePublicKey() != PublicKey{}, "the release key is not all zero");
}

void Sums() {
  Check(SumsDigestFor(kSums, kAsset) == std::string(kAssetSha), "the installer's line");
  Check(!SumsDigestFor(kSums, "URnetwork-2026.11.25-x86.msi"), "no line for another name");
  Check(!SumsDigestFor(kSums, "URnetwork-2026.11.25-x64.ms"), "a prefix of a name is not it");
  Check(!SumsDigestFor(kSums.substr(0, kSums.size() - 1), kAsset), "a last line without a newline");
  Check(!SumsDigestFor(kSums + kSums, kAsset), "two lines for the name are refused");
  Check(!SumsDigestFor(std::string(kAssetSha) + " " + std::string(kAsset) + "\n", kAsset), "one space");
  Check(!SumsDigestFor("zz" + kSums.substr(2), kAsset), "non-hex digits");
  Check(!SumsDigestFor(kSums + "\n", kAsset), "an empty line");
  Check(SumsDigestFor(std::string(kAssetSha) + " *" + std::string(kAsset) + "\n", kAsset) ==
            std::string(kAssetSha),
        "sha256sum's binary marker");
  std::string upper(kSums);
  for (std::size_t i = 0; i < 64; ++i) upper[i] = static_cast<char>(std::toupper(upper[i]));
  Check(SumsDigestFor(upper, kAsset) == std::string(kAssetSha), "uppercase hex reads lowercase");
}

void Decisions() {
  using V = SignatureVerdict;
  auto check = [](const std::optional<std::string>& sums, const std::optional<std::string>& sig,
                  std::string_view actual, bool required, const PublicKey& key) {
    return CheckReleaseSignature(sums, sig, kAsset, actual, required, key).verdict;
  };
  Check(check(kSums, kSig, kAssetSha, false, kTestKey) == V::Verified, "signed and matching verifies");
  Check(check(kSums, kSig, kAssetSha, true, kTestKey) == V::Verified, "and so when required");
  Check(check(kSums, kSig.substr(0, kSig.size() - 1), kAssetSha, false, kTestKey) == V::Verified,
        "a .sig without its newline still reads");
  std::string upperActual(kAssetSha);
  for (char& c : upperActual) c = static_cast<char>(std::toupper(c));
  Check(check(kSums, kSig, upperActual, false, kTestKey) == V::Verified, "case of the hash is ignored");

  Check(check(kSums, kSig, kAssetSha, false, kOtherKey) == V::Refused, "another key refuses");
  Check(check(kSums, kSig, kAssetSha, false, ReleasePublicKey()) == V::Refused,
        "the test signature does not verify under the release key");
  std::string tampered = kSums;
  tampered[0] = '2';
  Check(check(tampered, kSig, kAssetSha, false, kTestKey) == V::Refused, "a changed SHA256SUMS refuses");
  Check(check(kSums + "\n", kSig, kAssetSha, false, kTestKey) == V::Refused,
        "a newline added to SHA256SUMS refuses: the signature is over its exact bytes");
  Check(check(kSums, kSig, std::string(64, '0'), false, kTestKey) == V::Refused,
        "an installer that is not its line refuses");
  Check(check(kSums, "not base64\n", kAssetSha, false, kTestKey) == V::Refused, "a malformed .sig refuses");
  Check(check(kSums, "TWFu\n", kAssetSha, false, kTestKey) == V::Refused, "a .sig of the wrong length refuses");
  Check(check(kSums, std::string(""), kAssetSha, false, kTestKey) == V::Refused, "an empty .sig refuses");
  Check(check(std::nullopt, kSig, kAssetSha, false, kTestKey) == V::Refused, ".sig without SHA256SUMS refuses");
  Check(CheckReleaseSignature(kSums, kSig, "URnetwork-2026.11.25-x86.msi", kAssetSha, false, kTestKey).verdict ==
            V::Refused,
        "a signed SHA256SUMS without the installer's line refuses");

  Check(check(std::nullopt, std::nullopt, kAssetSha, false, kTestKey) == V::Unsigned,
        "unsigned, not required: warn and go on");
  Check(check(kSums, std::nullopt, kAssetSha, false, kTestKey) == V::Unsigned,
        "SHA256SUMS alone, not required: warn and go on");
  Check(check(std::nullopt, std::nullopt, kAssetSha, true, kTestKey) == V::Refused, "unsigned, required: refused");
  Check(check(kSums, std::nullopt, kAssetSha, true, kTestKey) == V::Refused, "SHA256SUMS alone, required: refused");
  Check(!kRequireUpdateSignature, "the signature is staged: not yet required");
}

}  // namespace

// ReleaseSignatures.h: what is built in, and the strict reading of
// SHA256SUMS.sigs and of release versions.
void ReleaseSignaturesBasics() {
  Check(kSigState == SigState::State1,
        "since release A+1 the helper demands Ed25519 (State1), as connect/releasesig's DefaultPolicy");
  Check(kBothAfterReleaseADays == 28, "both signatures 28 days after release A (owner 2026-12-17)");
  Check(!kReleaseA.empty(),
        "kReleaseA is empty: fill in the day release A landed (connect/releasesig ReleaseA) before release A+1 merges");
  Check(!RequireBothFrom().empty() && RequireBothFrom() == BothFrom(kReleaseA),
        "RequireBothFrom() is kReleaseA plus 28 days: \"" + RequireBothFrom() + "\"");
  // years far from release A, so no row can be the built-in day
  for (const auto& [releaseA, want] : std::vector<std::pair<std::string_view, std::string_view>>{
           {"2030.12.16", "2031.1.13"}, {"2030.12.23", "2031.1.20"}, {"2030.12.31", "2031.1.28"},
           {"2031.1.4", "2031.2.1"}, {"2031.2.1", "2031.3.1"}, {"2032.2.1", "2032.2.29"}, {"2032.2.10", "2032.3.9"},
           // not a day written yyyy.m.d
           {"", ""}, {"2030.12", ""}, {"2030.12.23.1", ""}, {"v2030.12.23", ""}, {"2030.12.23-1127000000", ""},
           {"2030.12.03", ""}, {"2030.2.30", ""}, {"2030.13.1", ""}, {"2030.0.1", ""}, {"2030.12.+3", ""},
           {"30.12.23", ""}, {"2030.12.a", ""}, {"2030..23", ""}, {"2030.12.", ""}, {".12.23", ""}}) {
    Check(BothFrom(releaseA) == want,
          "BothFrom(\"" + std::string(releaseA) + "\") is \"" + BothFrom(releaseA) + "\", want \"" + std::string(want) + "\"");
  }
  const auto& keys = ReleaseKeys();
  Check(keys.size() == 4, "four built-in keys: a daily key and a spare of each kind");
  Check(keys[0].kind == "ed25519" && keys[0].publicKey.size() == 32 &&
            std::equal(keys[0].publicKey.begin(), keys[0].publicKey.end(), ReleasePublicKey().begin()),
        "today's Ed25519 key comes first");
  for (const auto& key : keys) {
    Check(key.publicKey.size() == (key.kind == "ed25519" ? 32u : 2592u), "built-in key " + key.keyId + " decodes");
  }
  Check(ParseReleaseVersion("2026.12.4-1112000000").has_value(), "a release version parses");
  Check(ParseReleaseVersion("v2026.12.4").has_value(), "a date version parses");
  Check(!ParseReleaseVersion("2026.12").has_value(), "a version needs a day");
  Check(!ParseReleaseVersion("2026.12.4-").has_value(), "a dash needs a number");
  Check(!ParseReleaseVersion("26.12.4").has_value(), "a year has four digits");
  std::string error;
  Check(ParseSigs("urnetwork-signatures 1\n", error).has_value(), "a header alone is a readable, empty file");
  for (std::string_view bad : {"", "urnetwork-signatures 1", "urnetwork-signatures 2\n", "urnetwork-signatures 1\n\n",
                               "urnetwork-signatures 1\nED25519 0011223344556677 AAAA\n",
                               "urnetwork-signatures 1\ned25519 00112233445566 AAAA\n",
                               "urnetwork-signatures 1\ned25519 0011223344556677 AA AA\n",
                               "urnetwork-signatures 1\ned25519 0011223344556677 A\n",
                               "urnetwork-signatures 1\ned25519 0011223344556677 AAAA\ned25519 0011223344556677 AAAA\n"}) {
    Check(!ParseSigs(bad, error).has_value(), "unreadable: " + std::string(bad));
  }
}

// A release version's day moved by `days` (yyyy.m.d, unpadded).
std::string AddDays(std::string_view version, int days) {
  const auto parts = ParseReleaseVersion(version);
  if (!parts) return "";
  const std::chrono::year_month_day day{std::chrono::year{static_cast<int>((*parts)[0])},
                                        std::chrono::month{static_cast<unsigned>((*parts)[1])},
                                        std::chrono::day{static_cast<unsigned>((*parts)[2])}};
  const std::chrono::year_month_day moved{std::chrono::sys_days{day} + std::chrono::days{days}};
  return std::to_string(static_cast<int>(moved.year())) + "." + std::to_string(static_cast<unsigned>(moved.month())) +
         "." + std::to_string(static_cast<unsigned>(moved.day()));
}

// What the helper decides with its built-in kSigState and RequireBothFrom(),
// as ApplyUpdate.cpp calls it: a release without a good Ed25519 signature is
// refused (State0 let it through on GitHub's SHA-256), one signed with
// Ed25519 alone installs before RequireBothFrom(), and from that date on the
// state applied is State2, so ML-DSA-87 is demanded too. Every date follows
// from kReleaseA.
void BuiltInPolicy() {
  using V = SignatureVerdict;
  const std::string from = RequireBothFrom();
  if (from.empty()) {
    Check(false, "built in: no RequireBothFrom() while kReleaseA is empty");
    return;
  }
  const auto decide = [&from](const std::vector<TrustedKey>& keys, std::string_view version,
                              const std::optional<std::string>& sums, const std::optional<std::string>& sig,
                              std::string_view file) {
    return CheckReleaseSignatures(keys, kSigState, from, version, sums, sig, std::nullopt, file, kAssetSha);
  };
  const auto msi = [](std::string_view version) { return "URnetwork-" + std::string(version) + "-x64.msi"; };
  // a release the day after release A
  const std::string version = AddDays(kReleaseA, 1) + "-1121000000";
  const std::string sums = std::string(kAssetSha) + "  " + msi(version) + "\n";
  Check(decide(ReleaseKeys(), version, std::nullopt, std::nullopt, msi(version)).verdict == V::Refused,
        "built in: a release without SHA256SUMS is refused");
  Check(decide(ReleaseKeys(), version, sums, std::nullopt, msi(version)).verdict == V::Refused,
        "built in: SHA256SUMS without a signature is refused");

  // the test key in place of the release key: Ed25519 alone, before the date
  const std::vector<TrustedKey> testKeys{
      {"ed25519", "0000000000000000", std::vector<std::uint8_t>(kTestKey.begin(), kTestKey.end())}};
  const ReleaseSignaturesCheck signedBefore = decide(testKeys, "2026.11.25", kSums, kSig, kAsset);
  Check(signedBefore.verdict == V::Verified && signedBefore.log.find("ed25519 good, ml-dsa-87 missing (state 1)") != std::string::npos,
        "built in: Ed25519 alone installs before RequireBothFrom(): " + signedBefore.log);

  const std::string dayBefore = AddDays(from, -1) + "-1130000000";
  const ReleaseSignaturesCheck before = decide(ReleaseKeys(), dayBefore, std::nullopt, std::nullopt, msi(dayBefore));
  Check(before.log.find("(state 1)") != std::string::npos && before.log.find("at or above") == std::string::npos,
        "built in: the day before RequireBothFrom() is State1: " + before.log);
  for (const std::string& onOrAfter : {from, from + "-1130100000", AddDays(from, 25) + "-1133000000"}) {
    const ReleaseSignaturesCheck check = decide(ReleaseKeys(), onOrAfter, std::nullopt, std::nullopt, msi(onOrAfter));
    Check(check.verdict == V::Refused && check.log.find("at or above " + from) != std::string::npos &&
              check.log.find("(state 2)") != std::string::npos,
          "built in: " + onOrAfter + " is State2: " + check.log);
  }
}

// The shared cases of connect/releasesig, as tests/update_signature_test.go
// writes them: "key <kind> <id> <base64>" lines, then per case "case <name>",
// "version", "file", "require", "actual", "sums"/"sig"/"sigs" (base64, "-"
// for a file the release does not have, "=" for an empty one)
// and "want <state 0> <state 1> <state 2> <state 3>".
void SharedCases(const char* path) {
  std::ifstream in(path);
  Check(in.good(), std::string("read the shared cases ") + path);
  std::vector<TrustedKey> keys;
  int cases = 0;
  std::string line;
  std::string name, version, file, require, actual;
  std::optional<std::string> files[3];
  const auto field = [](const std::string& value) -> std::optional<std::string> {
    if (value == "-") return std::nullopt;
    if (value == "=") return std::string();  // there, and empty
    const auto bytes = DecodeBase64(value);
    return bytes ? std::optional(std::string(bytes->begin(), bytes->end())) : std::optional<std::string>("(bad base64)");
  };
  while (std::getline(in, line)) {
    std::istringstream words(line);
    std::string kind;
    words >> kind;
    if (kind == "key") {
      std::string keyKind, keyId, base64;
      words >> keyKind >> keyId >> base64;
      keys.push_back({keyKind, keyId, DecodeBase64(base64).value_or(std::vector<std::uint8_t>{})});
    } else if (kind == "case") {
      std::getline(words >> std::ws, name);
      files[0] = files[1] = files[2] = std::nullopt;
    } else if (kind == "version") {
      words >> version;
    } else if (kind == "file") {
      words >> file;
    } else if (kind == "require") {
      words >> require;
      if (require == "-") require.clear();
    } else if (kind == "actual") {
      words >> actual;
    } else if (kind == "sums" || kind == "sig" || kind == "sigs") {
      std::string value;
      words >> value;
      files[kind == "sums" ? 0 : kind == "sig" ? 1 : 2] = field(value);
    } else if (kind == "want") {
      ++cases;
      for (int state = 0; state < 4; ++state) {
        std::string want;
        words >> want;
        const ReleaseSignaturesCheck check = CheckReleaseSignatures(
            keys, static_cast<SigState>(state), require, version, files[0], files[1], files[2], file, actual);
        const std::string got = check.verdict == SignatureVerdict::Verified   ? "accept"
                                : check.verdict == SignatureVerdict::Unsigned ? "accept-unsigned"
                                                                              : "refuse";
        Check(got == want, name + ", state " + std::to_string(state) + ": " + got + " (" + check.reason + "), want " + want);
      }
    }
  }
  Check(cases >= 25, "the shared cases ran: " + std::to_string(cases));
}

int main(int argc, char** argv) {
  Sha512KnownAnswers();
  Rfc8032();
  Base64();
  Sums();
  Decisions();
  ReleaseSignaturesBasics();
  BuiltInPolicy();
  if (argc > 1) SharedCases(argv[1]);
  // tests/update_signature_test.go checks this against kReleaseA plus 28 days
  std::cout << "require-both-from " << RequireBothFrom() << "\n";
  std::cout << (gFailures == 0 ? "PASS" : "FAIL") << " update-signature-tests: " << gCases << " checks, "
            << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
