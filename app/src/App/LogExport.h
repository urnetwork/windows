// Export logs: the app's log, copied to where the person asked for it, with every
// urnetwork: link in it reduced to its host and a length (authlink::RedactLogText) and the
// rest masked by the caller's mask, the sdk's (urnet::maskLogText), which android's, apple's
// and linux's exports go through too. The log itself is never opened for writing, renamed or
// removed.
//
// Pure standard C++ with no Windows header: tools/log-export-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <istream>
#include <string>
#include <string_view>
#include <system_error>

#include "AuthLink.h"

namespace urnw::logexport {

// `log`, a whole log, through authlink::RedactLogText and `mask`. The mask takes and gives a
// text that ends at its first NUL, so the parts between NULs go through it one by one, and the
// NULs stay.
template <class Mask>
std::string MaskedLog(std::string_view log, const Mask& mask) {
  std::string masked;
  for (;;) {
    const size_t end = log.find('\0');
    if (end != 0 && !log.empty()) masked += mask(authlink::RedactLogText(log.substr(0, end)));
    if (end == std::string_view::npos) return masked;
    masked += '\0';
    log.remove_prefix(end + 1);
  }
}

// Everything that `in` has left, `size` bytes or more: a log grows while it is read. False when
// a read broke off, so that what was read is not taken for the whole. A file stream can give a
// failed read as the file's end, so fewer bytes than `size` are a read that broke off too.
inline bool ReadAll(std::istream& in, std::uintmax_t size, std::string& bytes) {
  std::string chunk(64 * 1024, '\0');
  while (in.read(chunk.data(), static_cast<std::streamsize>(chunk.size())) || in.gcount() > 0) {
    bytes.append(chunk, 0, static_cast<size_t>(in.gcount()));
  }
  return !in.bad() && bytes.size() >= size;
}

// The log through MaskedLog, written to `destination`. False when either file could not be used.
// What the mask throws goes to the caller, and leaves an existing destination as it was.
//
// Nothing is opened for writing before the source has been found to be a regular file and read
// open, and `destination` has been found not to be the source: the picker suggests the log's own
// name, a file opened to be written is emptied first, and saving over the log would then empty the
// live log and say it had saved. A source that is not a regular file or cannot be opened leaves an
// existing destination as it was. That it opens does not make it a file: Linux opens a directory
// for reading, and only the read fails.
template <class Mask>
bool CopyMasked(const std::filesystem::path& source, const std::filesystem::path& destination, const Mask& mask) {
  std::error_code unknown;
  if (!std::filesystem::is_regular_file(source, unknown)) return false;
  std::ifstream in(source, std::ios::binary);
  if (!in) return false;
  if (std::filesystem::equivalent(source, destination, unknown)) return false;
  const std::uintmax_t size = std::filesystem::file_size(source, unknown);
  if (unknown) return false;
  std::string log;
  if (!ReadAll(in, size, log)) return false;
  const std::string masked = MaskedLog(log, mask);
  std::ofstream out(destination, std::ios::binary | std::ios::trunc);
  if (!out) return false;
  out.write(masked.data(), static_cast<std::streamsize>(masked.size()));
  out.flush();
  return out.good();
}

}  // namespace urnw::logexport
