// Runs the primitives of Common/UpdateSignature.h, and the ML-DSA-87 check
// Common/ReleaseSignatures.h makes through third_party/mldsa-native, on cases
// read from stdin, so tests/update_signature_parity_test.go can compare every
// answer with Go's standard library. One case a line, one answer a line; bytes
// are hex and "-" is no bytes:
//
//   sha512 MESSAGE                        the digest
//   point KEY                             whether KEY encodes a point, 1 or 0
//   verify KEY SIGNATURE MESSAGE          1 or 0
//   mldsa87 KEY SIGNATURE MESSAGE CONTEXT 1 or 0
//   base64 TEXT                           the decoded bytes, or "refused"
//
//   cc -std=c99 -O2 -I ../third_party/mldsa-native/mldsa -c ../third_party/mldsa-native/urnw_mldsa87.c -o /tmp/mldsa87.o
//   c++ -std=c++20 -O2 -I ../src/Common -I ../third_party/mldsa-native update-signature-parity.cpp /tmp/mldsa87.o
//
// SPDX-License-Identifier: MPL-2.0

#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>

#include "UpdateSignature.h"
#include "urnw_mldsa87.h"

using namespace urnw::update;

namespace {

std::string FromHex(const std::string& hex) {
  std::string out;
  if (hex == "-") return out;
  auto v = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
  for (std::size_t i = 0; i + 1 < hex.size(); i += 2) out.push_back(static_cast<char>(v(hex[i]) * 16 + v(hex[i + 1])));
  return out;
}

template <typename Bytes>
std::string ToHex(const Bytes& bytes) {
  static constexpr char kDigits[] = "0123456789abcdef";
  std::string out;
  for (const std::uint8_t b : bytes) {
    out.push_back(kDigits[b >> 4]);
    out.push_back(kDigits[b & 15]);
  }
  return out.empty() ? "-" : out;
}

}  // namespace

int main() {
  std::string kind;
  while (std::cin >> kind) {
    if (kind == "sha512") {
      std::string message;
      std::cin >> message;
      message = FromHex(message);
      std::cout << ToHex(sig_detail::Sha512(reinterpret_cast<const std::uint8_t*>(message.data()), message.size())) << "\n";
    } else if (kind == "point") {
      std::string key;
      std::cin >> key;
      key = FromHex(key);
      if (key.size() != 32) return 2;
      sig_detail::gf point[4];
      std::cout << (sig_detail::UnpackNegative(point, reinterpret_cast<const std::uint8_t*>(key.data())) ? 1 : 0) << "\n";
    } else if (kind == "verify") {
      std::string key, signature, message;
      std::cin >> key >> signature >> message;
      key = FromHex(key);
      signature = FromHex(signature);
      message = FromHex(message);
      PublicKey publicKey{};
      std::array<std::uint8_t, 64> sig{};
      if (key.size() != publicKey.size() || signature.size() != sig.size()) return 2;
      std::memcpy(publicKey.data(), key.data(), key.size());
      std::memcpy(sig.data(), signature.data(), signature.size());
      std::cout << (VerifyEd25519(publicKey, sig, message) ? 1 : 0) << "\n";
    } else if (kind == "mldsa87") {
      std::string key, signature, message, context;
      std::cin >> key >> signature >> message >> context;
      key = FromHex(key);
      signature = FromHex(signature);
      message = FromHex(message);
      context = FromHex(context);
      const auto bytes = [](const std::string& s) { return reinterpret_cast<const std::uint8_t*>(s.data()); };
      std::cout << urnw_mldsa87_verify(bytes(signature), signature.size(), bytes(message), message.size(), bytes(context),
                                       context.size(), bytes(key), key.size())
                << "\n";
    } else if (kind == "base64") {
      std::string text;
      std::cin >> text;
      const auto bytes = DecodeBase64(FromHex(text));
      std::cout << (bytes ? ToHex(*bytes) : "refused") << "\n";
    } else {
      return 2;
    }
  }
  return 0;
}
