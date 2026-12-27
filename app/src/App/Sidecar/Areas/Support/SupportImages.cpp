// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Support/SupportImages.h"

#include <filesystem>
#include <optional>
#include <system_error>
#include <utility>

#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Storage.h>

#include "Log.h"
#include "Paths.h"
#include "Strings.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::support {

namespace imaging = winrt::Windows::Graphics::Imaging;
namespace storage = winrt::Windows::Storage;
namespace streams = winrt::Windows::Storage::Streams;

namespace {

// Encodes `picture` as `encoderId`, a JPEG at `quality`.
winrt::Windows::Foundation::IAsyncOperation<streams::IRandomAccessStream> Encode(imaging::SoftwareBitmap picture,
                                                                                 winrt::guid encoderId, float quality,
                                                                                 ImageSize size) {
  imaging::BitmapPropertySet settings;
  if (encoderId == imaging::BitmapEncoder::JpegEncoderId()) {
    settings.Insert(L"ImageQuality",
                    imaging::BitmapTypedValue(winrt::box_value(quality), winrt::Windows::Foundation::PropertyType::Single));
  }
  streams::InMemoryRandomAccessStream stream;
  const auto encoder = co_await imaging::BitmapEncoder::CreateAsync(encoderId, stream, settings);
  encoder.SetSoftwareBitmap(picture);
  if (ImageSize{static_cast<uint32_t>(picture.PixelWidth()), static_cast<uint32_t>(picture.PixelHeight())} != size) {
    encoder.BitmapTransform().ScaledWidth(size.width);
    encoder.BitmapTransform().ScaledHeight(size.height);
    encoder.BitmapTransform().InterpolationMode(imaging::BitmapInterpolationMode::Fant);
  }
  co_await encoder.FlushAsync();
  stream.Seek(0);
  co_return stream;
}

// "screenshot-1f0c9a2e"
std::wstring NewName() {
  const std::wstring id = winrt::to_hstring(winrt::Windows::Foundation::GuidHelper::CreateNewGuid()).c_str();
  // past its brace
  return L"screenshot-" + id.substr(1, 8);
}

// The copy's name in `folder`, or "" for a file that is no picture or can't be made
// small enough.
winrt::Windows::Foundation::IAsyncOperation<winrt::hstring> CopyOne(std::wstring path, std::wstring folder,
                                                                    ImageSettings settings) {
  const auto file = co_await storage::StorageFile::GetFileFromPathAsync(path);
  const auto source = co_await file.OpenReadAsync();
  const auto decoder = co_await imaging::BitmapDecoder::CreateAsync(source);
  // turned as the file says it stands, in the colours of a screen
  const auto picture = co_await decoder.GetSoftwareBitmapAsync(
      imaging::BitmapPixelFormat::Bgra8, imaging::BitmapAlphaMode::Premultiplied, imaging::BitmapTransform(),
      imaging::ExifOrientationMode::RespectExifOrientation, imaging::ColorManagementMode::ColorManageToSRgb);
  const ImageSize size = ScaledTo(
      {static_cast<uint32_t>(picture.PixelWidth()), static_cast<uint32_t>(picture.PixelHeight())},
      settings.maxEdgePixelCount);

  const wchar_t* extension = L".png";
  auto encoded = co_await Encode(picture, imaging::BitmapEncoder::PngEncoderId(), 1, size);
  for (const float quality : settings.jpegQualities) {
    if (encoded.Size() <= settings.maxByteCount) break;
    extension = L".jpg";
    encoded = co_await Encode(picture, imaging::BitmapEncoder::JpegEncoderId(), quality, size);
  }
  if (encoded.Size() == 0 || settings.maxByteCount < encoded.Size()) co_return L"";

  streams::Buffer bytes(static_cast<uint32_t>(encoded.Size()));
  const auto read = co_await encoded.ReadAsync(bytes, bytes.Capacity(), streams::InputStreamOptions::None);
  const auto place = co_await storage::StorageFolder::GetFolderFromPathAsync(folder);
  const std::wstring name = NewName() + extension;
  const auto copy = co_await place.CreateFileAsync(name, storage::CreationCollisionOption::FailIfExists);
  co_await storage::FileIO::WriteBufferAsync(copy, read);
  co_return winrt::hstring{name};
}

winrt::fire_and_forget CopyAll(std::shared_ptr<SupportImages> images, ImageSettings settings,
                               std::vector<std::wstring> paths, Post main,
                               std::function<void(const std::string& path)> made,
                               std::function<void(std::vector<PickedImage>, size_t)> then) {
  co_await winrt::resume_background();
  const std::filesystem::path folder = Widen(images->directory());
  std::vector<PickedImage> picked;
  for (const std::wstring& path : paths) {
    if (folder.empty()) break;
    try {
      const winrt::hstring name = co_await CopyOne(path, folder.wstring(), settings);
      if (name.empty()) continue;
      PickedImage image{.name = winrt::to_string(name), .path = Narrow((folder / name.c_str()).wstring())};
      made(image.path);
      picked.push_back(std::move(image));
    } catch (const winrt::hresult_error& error) {
      // no picture this computer can read
      LogWarn("sidecar: a picture was not copied: {:#x}", static_cast<uint32_t>(error.code()));
    } catch (const std::exception&) {
      LogWarn("sidecar: a picture was not copied");
    }
  }
  const size_t failedCount = paths.size() - picked.size();
  main([then = std::move(then), picked = std::move(picked), failedCount] {
    then(picked, failedCount);
  });
}

winrt::fire_and_forget Fill(winrt::Microsoft::UI::Xaml::Media::Imaging::BitmapImage bitmap, std::wstring path) {
  const winrt::apartment_context ui;
  try {
    const auto file = co_await storage::StorageFile::GetFileFromPathAsync(path);
    const auto stream = co_await file.OpenReadAsync();
    co_await ui;
    co_await bitmap.SetSourceAsync(stream);
  } catch (const winrt::hresult_error& error) {
    LogWarn("sidecar: a picture was not shown: {:#x}", static_cast<uint32_t>(error.code()));
  }
}

}  // namespace

SupportImages::SupportImages(std::string directory)
    : directory_(std::move(directory)),
      settings_{.maxByteCount = static_cast<uint64_t>(urnet::SidecarSupportPictureMaxByteCount),
                .maxEdgePixelCount = static_cast<uint32_t>(urnet::SidecarSupportPictureMaxEdgePixelCount)} {}

std::shared_ptr<SupportImages> SupportImages::Make() {
  const std::filesystem::path directory = StorageRoot(/*isService=*/false) / L"support_files";
  std::error_code error;
  std::filesystem::create_directories(directory, error);
  if (error) LogWarn("sidecar: no place for the pictures of a message: {}", error.message());
  return std::shared_ptr<SupportImages>(new SupportImages(error ? std::string() : Narrow(directory.wstring())));
}

void SupportImages::CopyIn(std::vector<std::wstring> paths, Post main,
                           std::function<void(std::vector<PickedImage>, size_t)> then) {
  CopyAll(
      shared_from_this(), settings_, std::move(paths), std::move(main),
      [this](const std::string& path) {
        const std::lock_guard<std::mutex> lock(mutex_);
        copied_.insert(path);
      },
      std::move(then));
}

namespace {

winrt::fire_and_forget SweepAll(std::shared_ptr<SupportImages> images, std::function<void()> sweep) {
  co_await winrt::resume_background();
  sweep();
}

}  // namespace

void SupportImages::Sweep(std::set<std::string> named) {
  if (directory_.empty()) return;
  SweepAll(shared_from_this(), [this, named = std::move(named)] {
    std::error_code error;
    for (const auto& file : std::filesystem::directory_iterator(Widen(directory_), error)) {
      const std::string path = Narrow(file.path().wstring());
      {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (named.contains(path) || copied_.contains(path)) continue;
      }
      std::error_code gone;
      std::filesystem::remove(file.path(), gone);
    }
    const std::lock_guard<std::mutex> lock(mutex_);
    for (const std::string& path : named) copied_.erase(path);
  });
}

winrt::Microsoft::UI::Xaml::Controls::Image MakePicture(const std::string& path, int size) {
  winrt::Microsoft::UI::Xaml::Media::Imaging::BitmapImage bitmap;
  bitmap.DecodePixelType(winrt::Microsoft::UI::Xaml::Media::Imaging::DecodePixelType::Logical);
  bitmap.DecodePixelWidth(size);
  Fill(bitmap, Widen(path));
  winrt::Microsoft::UI::Xaml::Controls::Image picture;
  picture.Source(bitmap);
  return picture;
}

}  // namespace urnw::sidecar::support
