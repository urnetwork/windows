// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Programs/SavedFile.h"

#include <filesystem>
#include <iterator>
#include <system_error>
#include <utility>

#include "Log.h"

namespace urnw::sidecar::bot {

namespace {

constexpr wchar_t kName[] = L"program.agentx";

// A new folder that only this person can read, as all of their temporary files. "" for
// none.
std::wstring NewFolder() {
  wchar_t temp[MAX_PATH + 1] = {};
  const DWORD length = ::GetTempPathW(static_cast<DWORD>(std::size(temp)), temp);
  GUID id{};
  wchar_t name[64] = {};
  if (length == 0 || std::size(temp) <= length || FAILED(::CoCreateGuid(&id)) ||
      ::StringFromGUID2(id, name, static_cast<int>(std::size(name))) == 0) {
    return {};
  }
  std::wstring folder = std::wstring(temp) + L"ur-program-" + name;
  return ::CreateDirectoryW(folder.c_str(), nullptr) ? folder : std::wstring();
}

}  // namespace

SavedFile::SavedFile(std::wstring place) : place_(std::move(place)), folder_(NewFolder()) {}

SavedFile::~SavedFile() {
  std::error_code error;
  if (!folder_.empty()) {
    std::filesystem::remove(std::filesystem::path(folder_) / kName, error);
    std::filesystem::remove(folder_, error);
  }
  LeavePlace();
}

void SavedFile::LeavePlace() {
  std::error_code error;
  // one that the person had there and chose to replace has something in it
  if (!placed_ && std::filesystem::file_size(place_, error) == 0 && !error) std::filesystem::remove(place_, error);
}

void SavedFile::SetPlace(std::wstring place) {
  LeavePlace();
  place_ = std::move(place);
}

std::string SavedFile::path() const {
  return folder_.empty() ? std::string() : winrt::to_string(folder_ + L"\\" + kName);
}

bool SavedFile::Place() {
  const std::wstring from = folder_ + L"\\" + kName;
  placed_ = ::MoveFileExW(from.c_str(), place_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH);
  // never the place: a path may name a person or their work
  if (!placed_) LogWarn("sidecar: a program's file could not be moved to its place: {}", ::GetLastError());
  return placed_;
}

}  // namespace urnw::sidecar::bot
