// The record the app leaves when it crashes, as the sdk reads it at the next
// start (sdk crash_files.go): the moment, the exception, and one line for each
// frame of the crashed thread, as a binary's name and an offset into it.
//
//   urnetwork-native-crash 1
//   time_millis: 1766700000000
//   exception: 0xc0000005
//
//   frame URnetwork.exe 0x1234
//
// It is written by a process that has crashed, whose heap and whose locks may be
// what broke: everything here works in memory the caller already has, allocates
// nothing, throws nothing and calls nothing. CrashHandler.cpp is its caller, and
// app/tools/crash-record-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace urnw::crash {

// the name and the first line the sdk looks for
inline constexpr char kPendingFileName[] = "native-crash-pending.txt";
inline constexpr char kPendingHeader[] = "urnetwork-native-crash 1";

// the frames kept, from the crash outward
inline constexpr int kMaxFrames = 64;
// a binary's name past this is cut
inline constexpr std::size_t kMaxNameBytes = 64;

// How a crash that is not a Windows exception is named: abort(), which is also
// where an unhandled C++ exception ends (STATUS_FATAL_APP_EXIT), and a XAML
// failure that brought no code of its own (STATUS_STOWED_EXCEPTION).
inline constexpr std::uint32_t kAbortCode = 0x40000015;
inline constexpr std::uint32_t kStowedExceptionCode = 0xC000027B;

// Text in a buffer of its own. What does not fit is dropped whole, so a line is
// never cut in the middle.
template <std::size_t kCapacity>
class FixedText {
 public:
  void Clear() { size_ = 0; }
  const char* Data() const { return data_; }
  std::size_t Size() const { return size_; }

  bool Append(const char* text, std::size_t size) {
    if (kCapacity - size_ < size) return false;
    for (std::size_t i = 0; i < size; ++i) data_[size_ + i] = text[i];
    size_ += size;
    return true;
  }

  bool Append(const char* text) {
    std::size_t size = 0;
    while (text[size] != '\0') ++size;
    return Append(text, size);
  }

  bool AppendDecimal(std::uint64_t value) { return AppendNumber(value, 10); }
  bool AppendHex(std::uint64_t value) { return Append("0x", 2) && AppendNumber(value, 16); }

 private:
  bool AppendNumber(std::uint64_t value, unsigned base) {
    char digits[20];
    std::size_t at = sizeof(digits);
    do {
      digits[--at] = "0123456789abcdef"[value % base];
      value /= base;
    } while (value != 0);
    return Append(digits + at, sizeof(digits) - at);
  }

  char data_[kCapacity];
  std::size_t size_ = 0;
};

// Windows' clock (100 ns steps since 1601) as unix milliseconds.
constexpr std::int64_t UnixMillis(std::uint32_t fileTimeHigh, std::uint32_t fileTimeLow) {
  constexpr std::uint64_t kUnixEpoch = 116444736000000000ull;
  const std::uint64_t ticks = (static_cast<std::uint64_t>(fileTimeHigh) << 32) | fileTimeLow;
  return ticks < kUnixEpoch ? 0 : static_cast<std::int64_t>((ticks - kUnixEpoch) / 10000);
}

// The record up to its frames. It reads as a whole record without any, so a
// stack that cannot be walked still leaves the crash.
template <std::size_t kCapacity>
bool AppendHead(FixedText<kCapacity>& out, std::int64_t unixMillis, std::uint32_t code) {
  return out.Append(kPendingHeader) && out.Append("\ntime_millis: ") &&
         out.AppendDecimal(unixMillis < 0 ? 0 : static_cast<std::uint64_t>(unixMillis)) &&
         out.Append("\nexception: ") && out.AppendHex(code) && out.Append("\n\n");
}

// One frame's line.
template <std::size_t kCapacity>
bool AppendFrame(FixedText<kCapacity>& out, const char* name, std::size_t nameSize,
                 std::uint64_t offset) {
  return out.Append("frame ") && out.Append(name, nameSize) && out.Append(" ") &&
         out.AppendHex(offset) && out.Append("\n");
}

// The name a loaded binary carries in its own export directory ("ntdll.dll"),
// copied into `name`; 0 when it has none, as an exe has none. Read from the
// binary's memory, because asking Windows for it takes the loader's lock, which
// the crashed thread may hold. Nothing outside the image's own size is read.
inline std::size_t ExportedName(const unsigned char* image, char (&name)[kMaxNameBytes]) {
  const auto u16 = [image](std::uint32_t at) {
    return static_cast<std::uint32_t>(image[at] | (image[at + 1] << 8));
  };
  const auto u32 = [&u16](std::uint32_t at) { return u16(at) | (u16(at + 2) << 16); };
  constexpr std::uint32_t kHeadersBytes = 0x1000;  // a loaded image's first page
  if (u16(0) != 0x5A4D) return 0;                  // "MZ"
  const std::uint32_t pe = u32(0x3C);
  // the signature, the file header, and the optional header to its first directory
  constexpr std::uint32_t kThroughExports = 4 + 20 + 112 + 8;
  if (kHeadersBytes - kThroughExports < pe) return 0;
  if (u32(pe) != 0x00004550) return 0;  // "PE\0\0"
  const std::uint32_t optional = pe + 4 + 20;
  if (u16(optional) != 0x20B) return 0;  // a 64-bit image
  const std::uint32_t imageBytes = u32(optional + 56);
  if (u32(optional + 108) == 0) return 0;  // no directories
  const std::uint32_t exports = u32(optional + 112);
  constexpr std::uint32_t kExportDirectoryBytes = 40;
  if (exports == 0 || imageBytes < kExportDirectoryBytes ||
      imageBytes - kExportDirectoryBytes < exports) {
    return 0;
  }
  const std::uint32_t text = u32(exports + 12);
  if (text == 0) return 0;
  std::size_t size = 0;
  for (std::uint32_t at = text; size < kMaxNameBytes && at < imageBytes && image[at] != '\0'; ++at) {
    name[size++] = static_cast<char>(image[at]);
  }
  return size;
}

// "10.0.26100" as the sdk's reports name a system, "Windows 11 (26100)"; ""
// when it does not read. Only a build number tells 11 from 10.
inline std::string SystemName(std::wstring_view version) {
  constexpr std::wstring_view kTen = L"10.0.";
  constexpr int kFirstBuildOf11 = 22000;
  if (version.substr(0, kTen.size()) != kTen) return {};
  int build = 0;
  std::string digits;
  for (const wchar_t c : version.substr(kTen.size())) {
    if (c < L'0' || L'9' < c || 6 < digits.size()) return {};
    digits += static_cast<char>(c);
    build = build * 10 + (c - L'0');
  }
  if (digits.empty()) return {};
  return std::string(kFirstBuildOf11 <= build ? "Windows 11 (" : "Windows 10 (") + digits + ")";
}

}  // namespace urnw::crash
