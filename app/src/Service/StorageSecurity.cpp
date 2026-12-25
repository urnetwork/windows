// SPDX-License-Identifier: MPL-2.0
#include "StorageSecurity.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>

#include <format>

#include "Strings.h"

#pragma comment(lib, "advapi32.lib")

namespace urnw::storagesecurity {
namespace {

// How deep the walk goes. The service's tree is a few levels deep; a deeper
// one is not the service's, and is left as it is rather than walked forever.
constexpr int kMaxDepth = 16;

struct Descriptor {
  PSECURITY_DESCRIPTOR sd = nullptr;
  PSID owner = nullptr;
  PACL dacl = nullptr;

  explicit Descriptor(const wchar_t* sddl) {
    if (!::ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &sd,
                                                                nullptr)) {
      sd = nullptr;
      return;
    }
    BOOL ownerDefaulted = FALSE;
    BOOL present = FALSE;
    BOOL daclDefaulted = FALSE;
    if (!::GetSecurityDescriptorOwner(sd, &owner, &ownerDefaulted) ||
        !::GetSecurityDescriptorDacl(sd, &present, &dacl, &daclDefaulted) || !present) {
      owner = nullptr;
      dacl = nullptr;
    }
  }
  ~Descriptor() {
    if (sd) ::LocalFree(sd);
  }
  Descriptor(const Descriptor&) = delete;
  Descriptor& operator=(const Descriptor&) = delete;
  bool valid() const { return sd != nullptr && owner != nullptr && dacl != nullptr; }
};

// Enables the privileges a reset needs on a file whose access list no longer
// grants this process anything (backup and restore open it whatever it says;
// restore sets any owner), for as long as this lives, where the token holds
// them; puts the token back as it was after.
class Privileges {
 public:
  Privileges() {
    if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token_)) {
      token_ = nullptr;
      return;
    }
    const wchar_t* names[] = {SE_BACKUP_NAME, SE_RESTORE_NAME, SE_TAKE_OWNERSHIP_NAME};
    struct {
      DWORD count;
      LUID_AND_ATTRIBUTES privileges[3];
    } wanted{};
    for (const wchar_t* name : names) {
      LUID luid{};
      if (!::LookupPrivilegeValueW(nullptr, name, &luid)) continue;
      wanted.privileges[wanted.count].Luid = luid;
      wanted.privileges[wanted.count].Attributes = SE_PRIVILEGE_ENABLED;
      ++wanted.count;
    }
    DWORD size = sizeof(previous_);
    if (wanted.count == 0 ||
        !::AdjustTokenPrivileges(token_, FALSE, reinterpret_cast<TOKEN_PRIVILEGES*>(&wanted),
                                 sizeof(previous_), reinterpret_cast<TOKEN_PRIVILEGES*>(&previous_),
                                 &size)) {
      previous_.count = 0;
    }
  }
  ~Privileges() {
    if (!token_) return;
    if (previous_.count > 0) {
      ::AdjustTokenPrivileges(token_, FALSE, reinterpret_cast<TOKEN_PRIVILEGES*>(&previous_), 0,
                              nullptr, nullptr);
    }
    ::CloseHandle(token_);
  }
  Privileges(const Privileges&) = delete;
  Privileges& operator=(const Privileges&) = delete;

 private:
  HANDLE token_ = nullptr;
  struct {
    DWORD count;
    LUID_AND_ATTRIBUTES privileges[3];
  } previous_{};
};

std::string Text(const std::filesystem::path& path) { return Narrow(path.native()); }

bool IsLink(DWORD attributes) { return (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0; }

// Removes the link at `path` itself, never what it points to: a junction or a
// directory symbolic link is removed as a directory entry, a file link as a
// file.
void RemoveLink(const std::filesystem::path& path, DWORD attributes,
                std::vector<std::string>& notes) {
  const BOOL removed = (attributes & FILE_ATTRIBUTE_DIRECTORY) ? ::RemoveDirectoryW(path.c_str())
                                                               : ::DeleteFileW(path.c_str());
  notes.push_back(removed ? std::format("storage: removed a link at {}; the service makes none",
                                        Text(path))
                          : std::format("storage: a link at {} could not be removed: {}",
                                        Text(path), ::GetLastError()));
}

enum class Applied { Secured, Link, Failed };

// Gives the object at `path` the descriptor, through a handle opened on the
// object itself (a link there is opened as the link, never followed). A link,
// and a file with another name elsewhere (a hard link, which the service never
// makes and whose other name may be anyone's file), is Link: the caller
// removes this name of it and leaves the file alone.
Applied Apply(const std::filesystem::path& path, const Descriptor& descriptor,
              std::vector<std::string>& notes) {
  const HANDLE handle = ::CreateFileW(
      path.c_str(), READ_CONTROL | WRITE_DAC | WRITE_OWNER | FILE_READ_ATTRIBUTES,
      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
      FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
  if (handle == INVALID_HANDLE_VALUE) {
    notes.push_back(std::format("storage: {} could not be opened to secure it: {}", Text(path),
                                ::GetLastError()));
    return Applied::Failed;
  }
  BY_HANDLE_FILE_INFORMATION info{};
  if (!::GetFileInformationByHandle(handle, &info)) {
    ::CloseHandle(handle);
    return Applied::Failed;
  }
  if (IsLink(info.dwFileAttributes) ||
      (!(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && info.nNumberOfLinks > 1)) {
    ::CloseHandle(handle);
    return Applied::Link;
  }
  const DWORD set = ::SetSecurityInfo(
      handle, SE_FILE_OBJECT,
      OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
      descriptor.owner, nullptr, descriptor.dacl, nullptr);
  ::CloseHandle(handle);
  if (set != ERROR_SUCCESS) {
    notes.push_back(std::format("storage: {} could not be secured: {}", Text(path), set));
    return Applied::Failed;
  }
  return Applied::Secured;
}

// Makes `folder` a plain folder with the folder descriptor: created with it
// when missing; a link or a file in its place is removed first.
bool PrepareFolder(const std::filesystem::path& folder, const Descriptor& descriptor,
                   std::vector<std::string>& notes) {
  DWORD attributes = ::GetFileAttributesW(folder.c_str());
  if (attributes != INVALID_FILE_ATTRIBUTES && IsLink(attributes)) {
    RemoveLink(folder, attributes, notes);
    attributes = ::GetFileAttributesW(folder.c_str());
  }
  if (attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
    notes.push_back(std::format("storage: removed a file where the folder {} belongs",
                                Text(folder)));
    ::DeleteFileW(folder.c_str());
    attributes = ::GetFileAttributesW(folder.c_str());
  }
  if (attributes == INVALID_FILE_ATTRIBUTES) {
    SECURITY_ATTRIBUTES security{};
    security.nLength = sizeof(security);
    security.lpSecurityDescriptor = descriptor.sd;
    if (!::CreateDirectoryW(folder.c_str(), &security) &&
        ::GetLastError() != ERROR_ALREADY_EXISTS) {
      notes.push_back(std::format("storage: {} could not be created: {}", Text(folder),
                                  ::GetLastError()));
      return false;
    }
  }
  const DWORD now = ::GetFileAttributesW(folder.c_str());
  switch (Apply(folder, descriptor, notes)) {
    case Applied::Secured:
      return true;
    case Applied::Link:
      // it became a link after the check above: removed, and not used
      RemoveLink(folder, now, notes);
      return false;
    case Applied::Failed:
      return false;
  }
  return false;
}

// Gives everything below `folder` its descriptor, folder by folder, and
// removes every link, without following one.
void Walk(const std::filesystem::path& folder, const Descriptor& folderDescriptor,
          const Descriptor& fileDescriptor, int depth, std::vector<std::string>& notes) {
  if (depth > kMaxDepth) {
    notes.push_back(std::format("storage: {} is deeper than the service's tree; left as it is",
                                Text(folder)));
    return;
  }
  WIN32_FIND_DATAW entry{};
  const HANDLE find = ::FindFirstFileExW((folder / L"*").c_str(), FindExInfoBasic, &entry,
                                         FindExSearchNameMatch, nullptr, 0);
  if (find == INVALID_HANDLE_VALUE) return;
  std::vector<std::filesystem::path> folders;
  do {
    const std::wstring name = entry.cFileName;
    if (name == L"." || name == L"..") continue;
    const std::filesystem::path path = folder / name;
    if (IsLink(entry.dwFileAttributes)) {
      RemoveLink(path, entry.dwFileAttributes, notes);
      continue;
    }
    const bool isFolder = (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    switch (Apply(path, isFolder ? folderDescriptor : fileDescriptor, notes)) {
      case Applied::Secured:
        if (isFolder) folders.push_back(path);
        break;
      case Applied::Link: {
        // a hard link, or it became a link between the listing and the open:
        // this name is removed, nothing it names is touched or walked
        const DWORD now = ::GetFileAttributesW(path.c_str());
        RemoveLink(path, now == INVALID_FILE_ATTRIBUTES ? entry.dwFileAttributes : now, notes);
        break;
      }
      case Applied::Failed:
        break;
    }
  } while (::FindNextFileW(find, &entry));
  ::FindClose(find);
  for (const std::filesystem::path& child : folders) {
    Walk(child, folderDescriptor, fileDescriptor, depth + 1, notes);
  }
}

}  // namespace

std::vector<std::string> HardenServiceStorage(const std::filesystem::path& programData) {
  std::vector<std::string> notes;
  if (programData.empty()) {
    notes.push_back("storage: no %ProgramData% to secure");
    return notes;
  }
  const Descriptor folderDescriptor(kFolderSddl);
  const Descriptor fileDescriptor(kFileSddl);
  if (!folderDescriptor.valid() || !fileDescriptor.valid()) {
    notes.push_back(std::format("storage: the admin-only descriptors could not be built: {}",
                                ::GetLastError()));
    return notes;
  }
  const Privileges privileges;
  const std::filesystem::path root = programData / L"URnetwork";
  if (!PrepareFolder(root, folderDescriptor, notes)) return notes;
  if (!PrepareFolder(root / L"service", folderDescriptor, notes)) return notes;
  Walk(root, folderDescriptor, fileDescriptor, 0, notes);
  return notes;
}

}  // namespace urnw::storagesecurity
