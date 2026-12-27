// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/Pickers.h"

#include <shellapi.h>
#include <shobjidl_core.h>

#include <filesystem>

#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.Pickers.h>
#include <winrt/Windows.Storage.h>

#include "Log.h"

namespace urnw::sidecar {

namespace {

namespace pickers = winrt::Windows::Storage::Pickers;

// A picker has no owner of its own in a desktop app: without one it refuses to open.
// The person pressed something of the app's, so its window is the active one.
template <class Picker>
void SetOwner(const Picker& picker) {
  winrt::check_hresult(picker.template as<::IInitializeWithWindow>()->Initialize(::GetActiveWindow()));
}

winrt::fire_and_forget ChooseFolder(std::function<void(std::string)> then) {
  try {
    pickers::FolderPicker picker;
    SetOwner(picker);
    picker.SuggestedStartLocation(pickers::PickerLocationId::DocumentsLibrary);
    // a folder's window asks for one, though it lists no files
    picker.FileTypeFilter().Append(L"*");
    const auto folder = co_await picker.PickSingleFolderAsync();
    if (folder) then(winrt::to_string(folder.Path()));
  } catch (const winrt::hresult_error& error) {
    LogWarn("sidecar: choosing a folder failed: {:#x}", static_cast<uint32_t>(error.code()));
  }
}

winrt::fire_and_forget OpenFolder(std::filesystem::path folder, std::wstring file) {
  // a folder on another computer can take its time to answer
  co_await winrt::resume_background();
  std::error_code error;
  // Explorer runs what isn't a folder, and reads what follows a quotation mark as its own
  if (!folder.is_absolute() || folder.native().find(L'"') != std::wstring::npos ||
      !std::filesystem::is_directory(folder, error)) {
    LogWarn("sidecar: the folder isn't there to open");
    co_return;
  }
  const std::filesystem::path first = folder / file;
  const std::wstring arguments = std::filesystem::is_regular_file(first, error)
                                     ? L"/select,\"" + first.native() + L"\""
                                     : L"\"" + folder.native() + L"\"";
  ::ShellExecuteW(nullptr, nullptr, L"explorer.exe", arguments.c_str(), nullptr, SW_SHOWNORMAL);
}

winrt::fire_and_forget ChooseFile(std::function<void(PickedFile)> then) {
  try {
    pickers::FileOpenPicker picker;
    SetOwner(picker);
    picker.FileTypeFilter().Append(L"*");
    const auto file = co_await picker.PickSingleFileAsync();
    if (file) then({winrt::to_string(file.Name()), std::wstring(file.Path())});
  } catch (const winrt::hresult_error& error) {
    LogWarn("sidecar: choosing a file failed: {:#x}", static_cast<uint32_t>(error.code()));
  }
}

winrt::fire_and_forget ChooseFiles(std::function<void(std::vector<PickedFile>)> then) {
  try {
    pickers::FileOpenPicker picker;
    SetOwner(picker);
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

winrt::fire_and_forget ChooseNewFile(std::wstring name, std::wstring extension, std::wstring kind,
                                     std::function<void(std::wstring)> then) {
  try {
    pickers::FileSavePicker picker;
    SetOwner(picker);
    picker.SuggestedStartLocation(pickers::PickerLocationId::DocumentsLibrary);
    picker.SuggestedFileName(name);
    picker.FileTypeChoices().Insert(kind, winrt::single_threaded_vector<winrt::hstring>({winrt::hstring{extension}}));
    const auto file = co_await picker.PickSaveFileAsync();
    if (file) then(std::wstring{file.Path()});
  } catch (const winrt::hresult_error& error) {
    LogWarn("sidecar: choosing a new file failed: {:#x}", static_cast<uint32_t>(error.code()));
  }
}

}  // namespace

void PickFolder(std::function<void(std::string)> then) { ChooseFolder(std::move(then)); }

void ShowFolder(const std::string& path, const std::wstring& file) {
  OpenFolder(std::wstring(winrt::to_hstring(path)), file);
}

void PickFile(std::function<void(PickedFile)> then) { ChooseFile(std::move(then)); }

void PickFiles(std::function<void(std::vector<PickedFile>)> then) { ChooseFiles(std::move(then)); }

void PickNewFile(const std::wstring& name, const std::wstring& extension, const std::wstring& kind,
                 std::function<void(std::wstring)> then) {
  ChooseNewFile(name, extension, kind, std::move(then));
}

void SendText(const std::wstring& title, const std::wstring& text) {
  namespace transfer = winrt::Windows::ApplicationModel::DataTransfer;
  try {
    const HWND window = ::GetActiveWindow();
    const auto interop = winrt::get_activation_factory<transfer::DataTransferManager, ::IDataTransferManagerInterop>();
    transfer::DataTransferManager manager{nullptr};
    winrt::check_hresult(
        interop->GetForWindow(window, winrt::guid_of<transfer::DataTransferManager>(), winrt::put_abi(manager)));
    // for this one time: the window asks once, and what was sent is gone from here with it
    const auto asked = std::make_shared<winrt::event_token>();
    *asked = manager.DataRequested([asked, title = winrt::hstring{title}, text = winrt::hstring{text}](
                                       const transfer::DataTransferManager& from,
                                       const transfer::DataRequestedEventArgs& args) {
      const auto data = args.Request().Data();
      data.Properties().Title(title);
      data.SetText(text);
      from.DataRequested(*asked);
    });
    winrt::check_hresult(interop->ShowShareUIForWindow(window));
  } catch (const winrt::hresult_error& error) {
    LogWarn("sidecar: the share window failed: {:#x}", static_cast<uint32_t>(error.code()));
  }
}

}  // namespace urnw::sidecar
