// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/FilePdfDraw.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <d2d1.h>
#include <d2d1helper.h>
#include <dwrite.h>
#include <wincodec.h>

#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Storage.Streams.h>

#include "Log.h"

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")

namespace urnw::sidecar::bot {

namespace xaml = winrt::Microsoft::UI::Xaml;
namespace pdf = winrt::Windows::Data::Pdf;
namespace imaging = winrt::Windows::Graphics::Imaging;
namespace streams = winrt::Windows::Storage::Streams;

namespace {

// a picture has its most, and no words of a form need as much
constexpr int64_t kMostPixels = 8'192;

void LogFailure(const wchar_t* what, const winrt::hresult_error& error) {
  // nothing of the file goes into the log
  LogWarn("sidecar: a PDF file: {} failed: {:#x}", winrt::to_string(what), static_cast<uint32_t>(error.code()));
}

// A page of 20 by 20 points with a form's field over all of it that is drawn as a black square.
FileBytes ProbeFile() {
  const std::string box = "0 0 0 rg 0 0 20 20 re f";
  const std::vector<std::string> objects{
      "<< /Type /Catalog /Pages 2 0 R /AcroForm << /Fields [4 0 R] >> >>",
      "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
      "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 20 20] /Annots [4 0 R] >>",
      "<< /Type /Annot /Subtype /Widget /FT /Tx /T (a) /F 4 /P 3 0 R /Rect [0 0 20 20] /AP << /N 5 0 R >> >>",
      "<< /Type /XObject /Subtype /Form /BBox [0 0 20 20] /Length " + std::to_string(box.size()) + " >>\nstream\n" + box +
          "\nendstream"};
  std::string file = "%PDF-1.4\n";
  std::string table = "xref\n0 " + std::to_string(objects.size() + 1) + "\n0000000000 65535 f \n";
  for (size_t at = 0; at < objects.size(); ++at) {
    const std::string place = std::to_string(file.size());
    table += std::string(10 - place.size(), '0') + place + " 00000 n \n";
    file += std::to_string(at + 1) + " 0 obj\n" + objects[at] + "\nendobj\n";
  }
  const size_t start = file.size();
  file += table + "trailer\n<< /Size " + std::to_string(objects.size() + 1) + " /Root 1 0 R >>\nstartxref\n" +
          std::to_string(start) + "\n%%EOF\n";
  return {file.begin(), file.end()};
}

winrt::Windows::Foundation::IAsyncOperation<streams::IRandomAccessStream> RenderPage(pdf::PdfDocument file, uint32_t at,
                                                                                   uint32_t pixels) {
  const pdf::PdfPage page = file.GetPage(at);
  pdf::PdfPageRenderOptions options;
  options.DestinationWidth(std::max<uint32_t>(1, pixels));
  const streams::InMemoryRandomAccessStream drawn;
  co_await page.RenderToStreamAsync(drawn, options);
  page.Close();
  drawn.Seek(0);
  co_return drawn;
}

FileBytes PngOf(IWICImagingFactory& factory, IWICBitmap& bitmap, UINT width, UINT height) {
  winrt::com_ptr<IStream> stream;
  winrt::check_hresult(::CreateStreamOnHGlobal(nullptr, TRUE, stream.put()));
  winrt::com_ptr<IWICBitmapEncoder> encoder;
  winrt::check_hresult(factory.CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
  winrt::check_hresult(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
  winrt::com_ptr<IWICBitmapFrameEncode> frame;
  winrt::check_hresult(encoder->CreateNewFrame(frame.put(), nullptr));
  winrt::check_hresult(frame->Initialize(nullptr));
  winrt::check_hresult(frame->SetSize(width, height));
  WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
  winrt::check_hresult(frame->SetPixelFormat(&format));
  winrt::check_hresult(frame->WriteSource(&bitmap, nullptr));
  winrt::check_hresult(frame->Commit());
  winrt::check_hresult(encoder->Commit());

  STATSTG size{};
  winrt::check_hresult(stream->Stat(&size, STATFLAG_NONAME));
  FileBytes made(static_cast<size_t>(size.cbSize.QuadPart));
  winrt::check_hresult(stream->Seek({}, STREAM_SEEK_SET, nullptr));
  ULONG read = 0;
  winrt::check_hresult(stream->Read(made.data(), static_cast<ULONG>(made.size()), &read));
  made.resize(read);
  return made;
}

// With the system's own letters, and those of any other font of it where that has none.
FileBytes Paint(const urnet::FileWords& words) {
  if (words.width <= 0 || words.height <= 0 || words.size <= 0 || kMostPixels < words.width || kMostPixels < words.height) {
    return {};
  }
  const auto width = static_cast<UINT>(words.width);
  const auto height = static_cast<UINT>(words.height);
  const auto wic = winrt::create_instance<IWICImagingFactory>(CLSID_WICImagingFactory);
  winrt::com_ptr<IWICBitmap> bitmap;
  winrt::check_hresult(wic->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));

  winrt::com_ptr<ID2D1Factory> direct;
  winrt::check_hresult(::D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), nullptr, direct.put_void()));
  winrt::com_ptr<ID2D1RenderTarget> target;
  // a pixel is a unit, whatever the screen's scale
  const auto properties = D2D1::RenderTargetProperties(
      D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
  winrt::check_hresult(direct->CreateWicBitmapRenderTarget(bitmap.get(), properties, target.put()));

  winrt::com_ptr<IDWriteFactory> letters;
  winrt::check_hresult(::DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                             reinterpret_cast<IUnknown**>(letters.put())));
  winrt::com_ptr<IDWriteTextFormat> format;
  winrt::check_hresult(letters->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                                 DWRITE_FONT_STRETCH_NORMAL, static_cast<float>(words.size), L"", format.put()));
  winrt::check_hresult(format->SetWordWrapping(words.is_long ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP));
  const winrt::hstring text = winrt::to_hstring(words.text);
  winrt::com_ptr<IDWriteTextLayout> layout;
  winrt::check_hresult(letters->CreateTextLayout(text.c_str(), text.size(), format.get(), static_cast<float>(width),
                                                 static_cast<float>(height), layout.put()));
  winrt::com_ptr<ID2D1SolidColorBrush> black;
  winrt::check_hresult(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), black.put()));
  target->BeginDraw();
  target->Clear(D2D1::ColorF(0, 0, 0, 0));
  target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
  target->DrawTextLayout({0, 0}, layout.get(), black.get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
  winrt::check_hresult(target->EndDraw());
  return PngOf(*wic, *bitmap, width, height);
}

}  // namespace

winrt::fire_and_forget AskPdfDrawsFields(std::function<void(bool draws)> then) {
  // on the UI thread alone
  static std::optional<bool> known;
  if (known) {
    then(*known);
    co_return;
  }
  const winrt::apartment_context ui;
  bool draws = false;
  try {
    co_await winrt::resume_background();
    const auto source = co_await FileStreamOf(std::make_shared<const FileBytes>(ProbeFile()));
    const pdf::PdfDocument file = co_await pdf::PdfDocument::LoadFromStreamAsync(source);
    const auto drawn = co_await RenderPage(file, 0, 20);
    const auto decoder = co_await imaging::BitmapDecoder::CreateAsync(drawn);
    const auto pixels = co_await decoder.GetPixelDataAsync(
        imaging::BitmapPixelFormat::Bgra8, imaging::BitmapAlphaMode::Ignore, imaging::BitmapTransform(),
        imaging::ExifOrientationMode::IgnoreExifOrientation, imaging::ColorManagementMode::DoNotColorManage);
    const auto bytes = pixels.DetachPixelData();
    const size_t middle =
        (static_cast<size_t>(decoder.PixelHeight() / 2) * decoder.PixelWidth() + decoder.PixelWidth() / 2) * 4;
    draws = middle + 2 < bytes.size() && bytes[middle] < 128 && bytes[middle + 1] < 128 && bytes[middle + 2] < 128;
  } catch (const winrt::hresult_error& error) {
    LogFailure(L"the first page", error);
  }
  co_await ui;
  known = draws;
  then(draws);
}

winrt::fire_and_forget OpenFilePdf(std::shared_ptr<const FileBytes> bytes, std::function<void(const FilePdfFile&)> then) {
  const winrt::apartment_context ui;
  pdf::PdfDocument file{nullptr};
  try {
    co_await winrt::resume_background();
    const auto stream = co_await FileStreamOf(bytes);
    file = co_await pdf::PdfDocument::LoadFromStreamAsync(stream);
  } catch (const winrt::hresult_error& error) {
    LogFailure(L"opening", error);
  }
  co_await ui;
  then(file);
}

winrt::fire_and_forget DrawFilePdfPage(FilePdfFile file, uint32_t at, uint32_t pixels,
                                       std::function<void(const xaml::Media::ImageSource&)> then) {
  const winrt::apartment_context ui;
  xaml::Media::ImageSource image{nullptr};
  try {
    co_await winrt::resume_background();
    if (at < file.PageCount()) {
      const auto drawn = co_await RenderPage(file, at, pixels);
      co_await ui;
      const xaml::Media::Imaging::BitmapImage bitmap;
      co_await bitmap.SetSourceAsync(drawn);
      image = bitmap;
    }
  } catch (const winrt::hresult_error& error) {
    LogFailure(L"drawing a page", error);
  }
  co_await ui;
  then(image);
}

winrt::fire_and_forget PaintFileWords(urnet::FileWords words, std::function<void(FileBytes)> then) {
  const winrt::apartment_context ui;
  FileBytes png;
  try {
    co_await winrt::resume_background();
    png = Paint(words);
  } catch (const winrt::hresult_error& error) {
    LogFailure(L"painting words", error);
  }
  co_await ui;
  then(std::move(png));
}

}  // namespace urnw::sidecar::bot
