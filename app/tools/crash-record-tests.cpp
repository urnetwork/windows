// Executable spec for the record a crash leaves (App/CrashRecord.h): its text as
// the sdk reads it (sdk crash_files.go), written without allocating, and the name
// of a loaded binary read from the binary itself.
//
//   c++ -std=c++20 -I ../src/App crash-record-tests.cpp -o /tmp/crash-record-tests && /tmp/crash-record-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include "CrashRecord.h"

using urnw::crash::AppendFrame;
using urnw::crash::AppendHead;
using urnw::crash::ExportedName;
using urnw::crash::FixedText;
using urnw::crash::kMaxNameBytes;
using urnw::crash::SystemName;
using urnw::crash::UnixMillis;

namespace {

int gFailures = 0;
int gCases = 0;

void Same(const std::string& got, const std::string& want, const std::string& what) {
  ++gCases;
  if (got != want) {
    ++gFailures;
    std::cout << "  FAIL " << what << ": got \"" << got << "\", want \"" << want << "\"\n";
  }
}

template <std::size_t kCapacity>
std::string Text(const FixedText<kCapacity>& text) {
  return std::string(text.Data(), text.Size());
}

// A loaded 64-bit image with an export directory that names it.
struct Image {
  std::vector<unsigned char> bytes;

  static constexpr std::uint32_t kPe = 0x80;
  static constexpr std::uint32_t kOptional = kPe + 24;
  static constexpr std::uint32_t kExports = 0x1100;
  static constexpr std::uint32_t kName = 0x1200;

  explicit Image(const std::string& name) : bytes(0x2000, 0) {
    Put16(0, 0x5A4D);
    Put32(0x3C, kPe);
    Put32(kPe, 0x00004550);
    Put16(kOptional, 0x20B);
    Put32(kOptional + 56, static_cast<std::uint32_t>(bytes.size()));
    Put32(kOptional + 108, 16);
    Put32(kOptional + 112, kExports);
    Put32(kExports + 12, kName);
    for (std::size_t i = 0; i < name.size(); ++i) {
      bytes[kName + i] = static_cast<unsigned char>(name[i]);
    }
  }

  void Put16(std::uint32_t at, std::uint32_t value) {
    bytes[at] = static_cast<unsigned char>(value);
    bytes[at + 1] = static_cast<unsigned char>(value >> 8);
  }
  void Put32(std::uint32_t at, std::uint32_t value) {
    Put16(at, value & 0xFFFF);
    Put16(at + 2, value >> 16);
  }

  std::string Name() const {
    char name[kMaxNameBytes];
    return std::string(name, ExportedName(bytes.data(), name));
  }
};

void TestNumbers() {
  FixedText<64> text;
  text.AppendDecimal(0);
  text.Append(" ");
  text.AppendHex(0);
  Same(Text(text), "0 0x0", "zero");
  text.Clear();
  text.AppendDecimal(std::numeric_limits<std::uint64_t>::max());
  text.Append(" ");
  text.AppendHex(std::numeric_limits<std::uint64_t>::max());
  Same(Text(text), "18446744073709551615 0xffffffffffffffff", "the largest number");
}

void TestFullTextDropsWhatDoesNotFit() {
  FixedText<8> text;
  Same(text.Append("12345678") ? "yes" : "no", "yes", "a text that fills the buffer fits");
  Same(text.Append("9") ? "yes" : "no", "no", "one byte more does not");
  Same(Text(text), "12345678", "the text kept is whole");
}

void TestClock() {
  // 2026-12-25 00:00:00 UTC, 13 millis
  const std::uint64_t ticks = 116444736000000000ull + 1798156800013ull * 10000 + 9999;
  Same(std::to_string(UnixMillis(static_cast<std::uint32_t>(ticks >> 32),
                                 static_cast<std::uint32_t>(ticks))),
       "1798156800013", "Windows' clock as unix millis");
  Same(std::to_string(UnixMillis(0, 5)), "0", "a clock before 1970");
}

void TestRecord() {
  FixedText<512> text;
  AppendHead(text, 1798156800013, 0xC0000005);
  Same(Text(text),
       "urnetwork-native-crash 1\ntime_millis: 1798156800013\nexception: 0xc0000005\n\n",
       "the record's head, which is a record by itself");
  text.Clear();
  const std::string name = "URnetworkSdk.dll";
  AppendFrame(text, name.data(), name.size(), 0x1A2B3C);
  Same(Text(text), "frame URnetworkSdk.dll 0x1a2b3c\n", "a frame's line");
}

void TestExportedName() {
  Same(Image("ntdll.dll").Name(), "ntdll.dll", "a dll's own name");
  Same(Image(std::string(200, 'a')).Name(), std::string(kMaxNameBytes, 'a'), "a long name is cut");

  Image notAnImage("ntdll.dll");
  notAnImage.Put16(0, 0);
  Same(notAnImage.Name(), "", "no MZ");
  Image noSignature("ntdll.dll");
  noSignature.Put32(Image::kPe, 0);
  Same(noSignature.Name(), "", "no PE signature");
  Image farHeader("ntdll.dll");
  farHeader.Put32(0x3C, 0x7FFFFFFF);
  Same(farHeader.Name(), "", "a header outside the first page");
  Image image32("ntdll.dll");
  image32.Put16(Image::kOptional, 0x10B);
  Same(image32.Name(), "", "a 32-bit image, whose header is laid out differently");
  Image noExports("ntdll.dll");
  noExports.Put32(Image::kOptional + 112, 0);
  Same(noExports.Name(), "", "an exe exports nothing");
  Image farExports("ntdll.dll");
  farExports.Put32(Image::kOptional + 112, 0x1FFF);
  Same(farExports.Name(), "", "an export directory past the image's end");
  Image farName("ntdll.dll");
  farName.Put32(Image::kExports + 12, 0x2000);
  Same(farName.Name(), "", "a name past the image's end");
  Image nameAtEnd("");
  nameAtEnd.Put32(Image::kExports + 12, 0x1FFE);
  nameAtEnd.bytes[0x1FFE] = 'a';
  nameAtEnd.bytes[0x1FFF] = 'b';
  Same(nameAtEnd.Name(), "ab", "a name that runs to the image's end stops there");
}

void TestSystemName() {
  Same(SystemName(L"10.0.26100"), "Windows 11 (26100)", "Windows 11");
  Same(SystemName(L"10.0.22000"), "Windows 11 (22000)", "the first Windows 11");
  Same(SystemName(L"10.0.19045"), "Windows 10 (19045)", "Windows 10");
  for (const wchar_t* unread : {L"unknown", L"", L"10.0.", L"10.0.x", L"6.1.7601", L"10.0.123456789"}) {
    Same(SystemName(unread), "", "a version that does not read");
  }
}

}  // namespace

int main() {
  TestNumbers();
  TestFullTextDropsWhatDoesNotFit();
  TestClock();
  TestRecord();
  TestExportedName();
  TestSystemName();
  std::cout << gCases << " cases, " << gFailures << " failures\n";
  return gFailures == 0 ? 0 : 1;
}
