// A program's file on its way to the place the person picked. The sdk writes it where no
// file stands, so it is written in a folder of its own among the person's temporary files
// and then moved. What is not placed is deleted with this, and so is the empty file that
// the system made at the place.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>

namespace urnw::sidecar::bot {

class SavedFile {
 public:
  // `place` is the path the person picked.
  explicit SavedFile(std::wstring place);
  ~SavedFile();
  SavedFile(const SavedFile&) = delete;
  SavedFile& operator=(const SavedFile&) = delete;

  // Where the sdk writes it, in utf-8. "" where no folder could be made.
  std::string path() const;
  // Moves what was written to the place, which may take a while on another drive. False:
  // it isn't there, and what was written is still here.
  bool Place();
  // Another place, after one that it could not be moved to.
  void SetPlace(std::wstring place);

 private:
  void LeavePlace();

  std::wstring place_;
  std::wstring folder_;
  bool placed_ = false;
};

}  // namespace urnw::sidecar::bot
