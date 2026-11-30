// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Localization.h"

#include <winrt/Microsoft.Windows.ApplicationModel.Resources.h>

#include <algorithm>
#include <optional>

#include "../Common/Strings.h"
#include "LanguageTag.h"
#include "PluralCategory.h"

namespace urnw {
namespace {

using winrt::Microsoft::Windows::ApplicationModel::Resources::ResourceLoader;
using winrt::Microsoft::Windows::ApplicationModel::Resources::ResourceManager;

// The app's default resource map ("Resources" == Strings/<lang>/Resources.resw),
// out of the resources.pri MakePri writes next to the exe (App.vcxproj indexes
// the resw as PRIResource; the MSI installs the pri).
//
// This is MRT Core (Microsoft.Windows.ApplicationModel.Resources), *not* the OS
// ResourceLoader (Windows.ApplicationModel.Resources): the OS one resolves
// through the package's resource view and has no default view in a process
// without package identity, which this app is (WindowsPackageType=None). MRT
// Core reads the pri file directly and works packaged or not.
//
// Null when there is no readable resources.pri, in which case every lookup falls
// back to the key id — visibly wrong rather than silently empty.
std::optional<ResourceLoader>& Loader() {
  static std::optional<ResourceLoader> loader = []() -> std::optional<ResourceLoader> {
    try {
      return ResourceLoader{ResourceLoader::GetDefaultResourceFilePath(), L"Resources"};
    } catch (...) {
      return std::nullopt;  // never let a missing pri take the app down
    }
  }();
  return loader;
}

}  // namespace

// The language MRT resolved the resources with, e.g. "pt-BR". Read from MRT's own
// context so the plural rule always matches the .resw that is actually loaded.
// MRT's Language qualifier is the user's languages in preference order,
// separated by semicolons ("en-US;zh-Hans-CN"): this is its first entry, one tag
// (LanguageTag.h), never the list.
std::string PrimaryLanguage() {
  static const std::string lang = [] {
    try {
      // The manager MUST outlive every context it hands out. A ResourceContext
      // keeps a NON-owning handle into its manager, and ~ResourceManager tears
      // that manager down (MrmDestroyResourceManager). Written the obvious way —
      //     auto context = ResourceManager().CreateResourceContext();
      // — the manager is a temporary that dies at the end of THAT statement, so
      // the next line reads through a freed handle. MRM then calls a virtual on
      // the destroyed object, lands on the pure-virtual thunk, and abort()s the
      // process: STATUS_STACK_BUFFER_OVERRUN / 0xC0000409.
      //
      // That is a FAIL-FAST, not an exception. It walks straight past the catch
      // below, past AppController::ShowWindow's handler, and past every other
      // guard in this app — the process vanished between "creating the main
      // window" and "main window created" with nothing logged. The named local
      // is the entire fix; do not collapse it back into one expression.
      ResourceManager manager;
      auto context = manager.CreateResourceContext();
      winrt::hstring value = context.QualifierValues().Lookup(L"Language");
      // the list's first language: the server refuses a client event whose
      // locale is a list, and GetLocaleInfoEx finds no locale named by one
      const std::string first = FirstLanguageTag(Narrow(std::wstring{value}));
      if (!first.empty()) return first;
    } catch (...) {
      // no pri / no Language qualifier: fall back to the user's locale
    }
    wchar_t name[LOCALE_NAME_MAX_LENGTH]{};
    if (0 < ::GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH)) return Narrow(name);
    return std::string{"en"};
  }();
  return lang;
}

std::wstring Localized(std::string_view key) {
  auto& loader = Loader();
  if (loader) {
    // MakePri indexes a '.' in a .resw name as a resource-map subtree separator
    // ("host_count.one" -> Resources/host_count/one) and GetString takes the path
    // form, so the dots have to become slashes. Store ids are snake_case; the only
    // segmented names are the "<id>.<category>" composites Plural() builds.
    std::string name{key};
    std::replace(name.begin(), name.end(), '.', '/');
    try {
      winrt::hstring value = loader->GetString(winrt::to_hstring(name));
      if (!value.empty()) return std::wstring{value};
    } catch (...) {
      // missing resource: fall through to the key id
    }
  }
  return Widen(key);
}

std::wstring PluralRaw(std::string_view key, int64_t count) {
  const std::string name =
      std::string{key} + "." + std::string{PluralCategory(PrimaryLanguage(), count)};
  std::wstring fmt = Localized(name);
  if (fmt == Widen(name)) fmt = Localized(std::string{key} + ".other");  // fallback
  return fmt;
}

std::wstring Plural(std::string_view key, int64_t count) {
  return std::vformat(PluralRaw(key, count), std::make_wformat_args(count));
}

}  // namespace urnw
