// The previews of each kind of file that is more than its text (T43 to T46).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "Sidecar/Areas/Bot/FileDocumentParts.h"

namespace urnw::sidecar::bot {

struct FileDocumentSample {
  const char* name;
  std::string path;
  urnet::FileDocument document;
  std::shared_ptr<const FileSample> rows;
  bool editable = true;

  // `view` of any open file with this one in its place.
  void Fill(urnet::FileEditorView& view) const;
};
std::vector<FileDocumentSample> FileDocumentSamples();

}  // namespace urnw::sidecar::bot
