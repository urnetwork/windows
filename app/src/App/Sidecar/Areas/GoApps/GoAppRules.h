// What the pages of a person's Go apps work out for themselves, apart from how they draw
// it: how a line of a file is named, which lines of a log stand together, and which files
// lead from the editor to a build. What may be done, and when, is the sdk's.
//
// Pure and header-only: tools/sidecar-goapps-tests.cpp runs it on any host.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace urnw::sidecar::bot {

// "main.go:14", and the path alone where the line isn't known. "" for no path.
inline std::string PlaceInFile(std::string_view path, int64_t line) {
  std::string place(path);
  if (!place.empty() && 0 < line) place += ":" + std::to_string(line);
  return place;
}

// The line in a route's argument. 0, for none, where it is no number.
inline int64_t LineOf(std::string_view id) {
  int64_t line = 0;
  const auto [end, error] = std::from_chars(id.data(), id.data() + id.size(), line);
  return error == std::errc{} && end == id.data() + id.size() && 0 < line ? line : 0;
}

// Whether the file is one that a Go app is built from, by its name alone: T44 then has the
// way to the build, which says so where the folder is none of a Go app.
inline bool IsGoSource(std::string_view path) {
  const std::string_view name = path.substr(path.find_last_of("/\\") + 1);
  return name == "go.mod" || (3 < name.size() && name.ends_with(".go"));
}

// What an area that a Go app uses is called: the sdk's id, and under `other` the name that
// the core gave, for an area that the sdk has no id for.
inline std::string AreaNameOf(const std::string& id, const std::string& name, std::string_view other) {
  return id == other ? name : id;
}

// Lines of a log that follow one another and are of one kind, drawn as one text. What the
// app itself said is never in a block with what the Go app printed.
struct LogBlock {
  bool app = false;
  std::string text;

  bool operator==(const LogBlock&) const = default;
};
// The last `count` of `rows`, each of them the sdk's SidecarGoAppLogRow or a pointer to one.
template <class Rows>
std::vector<LogBlock> LogBlocksOf(const Rows& rows, size_t count, std::string_view appStream) {
  std::vector<LogBlock> blocks;
  for (size_t i = rows.size() - (count < rows.size() ? count : rows.size()); i < rows.size(); ++i) {
    const auto& row = *rows[i];
    const bool app = row.stream_id == appStream;
    if (blocks.empty() || blocks.back().app != app) {
      blocks.push_back({app, row.text});
    } else {
      blocks.back().text += "\n" + row.text;
    }
  }
  return blocks;
}

}  // namespace urnw::sidecar::bot
