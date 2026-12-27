// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/PictureOf.h"

#include <utility>

#include <winrt/Windows.Security.Cryptography.h>
#include <winrt/Windows.Storage.Streams.h>

#include "Log.h"

namespace urnw::sidecar {

namespace imaging = winrt::Microsoft::UI::Xaml::Media::Imaging;

winrt::fire_and_forget PictureOf(std::string data, std::function<void(imaging::BitmapImage)> then) {
  // every await comes back to the UI thread, where it began
  imaging::BitmapImage picture{nullptr};
  try {
    const auto bytes =
        winrt::Windows::Security::Cryptography::CryptographicBuffer::DecodeFromBase64String(winrt::to_hstring(data));
    winrt::Windows::Storage::Streams::InMemoryRandomAccessStream stream;
    co_await stream.WriteAsync(bytes);
    stream.Seek(0);
    const imaging::BitmapImage read;
    co_await read.SetSourceAsync(stream);
    picture = read;
  } catch (const winrt::hresult_error& error) {
    LogWarn("sidecar: a picture was not shown: {:#x}", static_cast<uint32_t>(error.code()));
  }
  then(picture);
}

}  // namespace urnw::sidecar
