// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/Pickers.h"

#include <shobjidl_core.h>

#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Interop.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.Pickers.h>
#include <winrt/Windows.Storage.h>

#include "Log.h"

namespace urnw::sidecar {

namespace {

namespace pickers = winrt::Windows::Storage::Pickers;

// A picker has no owner of its own in a desktop app: without one it refuses to open.
template <class Picker>
void SetOwner(const Picker& picker, const winrt::Microsoft::UI::Xaml::XamlRoot& root) {
  const HWND owner = winrt::Microsoft::UI::GetWindowFromWindowId(root.ContentIslandEnvironment().AppWindowId());
  winrt::check_hresult(picker.template as<::IInitializeWithWindow>()->Initialize(owner));
}

winrt::fire_and_forget ChooseFolder(winrt::Microsoft::UI::Xaml::XamlRoot root,
                                    std::function<void(std::string)> then) {
  try {
    pickers::FolderPicker picker;
    SetOwner(picker, root);
    picker.SuggestedStartLocation(pickers::PickerLocationId::DocumentsLibrary);
    // a folder's window asks for one, though it lists no files
    picker.FileTypeFilter().Append(L"*");
    const auto folder = co_await picker.PickSingleFolderAsync();
    if (folder) then(winrt::to_string(folder.Path()));
  } catch (const winrt::hresult_error& error) {
    LogWarn("sidecar: choosing a folder failed: {:#x}", static_cast<uint32_t>(error.code()));
  }
}

winrt::fire_and_forget ChooseFiles(winrt::Microsoft::UI::Xaml::XamlRoot root,
                                   std::function<void(std::vector<PickedFile>)> then) {
  try {
    pickers::FileOpenPicker picker;
    SetOwner(picker, root);
    picker.SuggestedStartLocation(pickers::PickerLocationId::PicturesLibrary);
    picker.FileTypeFilter().Append(L"*");
    const auto files = co_await picker.PickMultipleFilesAsync();
    std::vector<PickedFile> picked;
    for (const auto& file : files) picked.push_back({winrt::to_string(file.Name()), std::wstring(file.Path())});
    if (!picked.empty()) then(std::move(picked));
  } catch (const winrt::hresult_error& error) {
    LogWarn("sidecar: choosing files failed: {:#x}", static_cast<uint32_t>(error.code()));
  }
}

}  // namespace

void PickFolder(const winrt::Microsoft::UI::Xaml::XamlRoot& root, std::function<void(std::string)> then) {
  if (root) ChooseFolder(root, std::move(then));
}

void PickFiles(const winrt::Microsoft::UI::Xaml::XamlRoot& root, std::function<void(std::vector<PickedFile>)> then) {
  if (root) ChooseFiles(root, std::move(then));
}

}  // namespace urnw::sidecar
