// The system's own reader for a PDF file's pages (Windows.Data.Pdf), and words painted for a
// form whose own letters can't write them (DESIGN-UI.md T44).
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstdint>
#include <functional>
#include <memory>

#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.Data.Pdf.h>

#include "Sidecar/Areas/Bot/FileDocumentParts.h"

namespace urnw::sidecar::bot {

using FilePdfFile = winrt::Windows::Data::Pdf::PdfDocument;

// Whether this Windows draws what stands in a form's fields. Where it doesn't, the app draws
// that in its place. Found out once, on a page of its own; `then` runs on the UI thread.
winrt::fire_and_forget AskPdfDrawsFields(std::function<void(bool draws)> then);

// The file as the system reads it, null where it can't. `then` runs on the UI thread.
winrt::fire_and_forget OpenFilePdf(std::shared_ptr<const FileBytes> bytes, std::function<void(const FilePdfFile&)> then);

// The page `at` from 0, `pixels` wide; null where it can't be drawn. `then` runs on the UI
// thread.
winrt::fire_and_forget DrawFilePdfPage(FilePdfFile file, uint32_t at, uint32_t pixels,
                                       std::function<void(const winrt::Microsoft::UI::Xaml::Media::ImageSource&)> then);

// `words` black on nothing, in a PNG file of the size that they ask for; empty where that
// failed. `then` runs on the UI thread.
winrt::fire_and_forget PaintFileWords(urnet::FileWords words, std::function<void(FileBytes)> then);

}  // namespace urnw::sidecar::bot
