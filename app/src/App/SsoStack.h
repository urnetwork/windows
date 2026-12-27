// The single sign-on stack of the sign-in screen and of Settings' Add sign-in
// method sheet: Google, Apple, Microsoft and X, in that order, as buttons of
// one look (SsoButton.h). The sdk decides which of them show, and which the
// server switched off for now (sign_in_methods_view_controller.go, followed by
// SignInMethods.h): a service with a security problem can be switched off for
// everyone at once. The sign-in screen draws what the sdk knows at once, and
// asks the server when it shows: an app that is signed in asks nothing. A
// service that is off keeps its place there, greyed, and a click on it says what
// to do instead of starting a sign-in the server refuses. The Add sign-in method
// sheet draws the sdk's default stack (SdkHost::SignInStack) and shows the
// server's refusal.
//
// This build runs all four, each in the default browser: Google's and Apple's
// own web flows with the api's callback, Microsoft's and X's through the api's
// start url (SdkHost::SignInWithSso).
//
// Header-only and free of WinRT and the SDK, so tools/add-sign-in-tests.cpp
// runs it on any host.
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace urnw::sso {

enum class Provider { Google, Apple, Microsoft, X };

// The stack's order (sdk signInMethodOrder).
inline constexpr Provider kProviders[] = {Provider::Google, Provider::Apple, Provider::Microsoft,
                                          Provider::X};
inline constexpr int kProviderCount = 4;

// The provider's name in the api (sdk SignInMethod*): its sign-in method, the
// auth_jwt_type of its identity token and SdkHost's sso provider. Microsoft's
// is the sdk's AuthJwtTypeMicrosoft and X's its AuthJwtTypeX.
constexpr std::string_view MethodName(Provider provider) {
  switch (provider) {
    case Provider::Google:
      return "google";
    case Provider::Apple:
      return "apple";
    case Provider::Microsoft:
      return "microsoft";
    case Provider::X:
      return "x";
  }
  return "";
}

// The provider the api's name is for, or nullopt for a name this build does
// not know.
inline std::optional<Provider> ProviderFor(std::string_view method) {
  for (Provider provider : kProviders) {
    if (MethodName(provider) == method) return provider;
  }
  return std::nullopt;
}

// The button's label, the same on the sign-in screen and in the add sheet.
constexpr std::string_view ButtonKey(Provider provider) {
  switch (provider) {
    case Provider::Google:
      return "sign_in_with_google";
    case Provider::Apple:
      return "sign_in_with_apple";
    case Provider::Microsoft:
      return "sign_in_with_microsoft";
    case Provider::X:
      return "sign_in_with_x";
  }
  return "";
}

// The service's name, in the line that says its sign-in is off.
constexpr std::string_view ServiceNameKey(Provider provider) {
  switch (provider) {
    case Provider::Google:
      return "google";
    case Provider::Apple:
      return "apple";
    case Provider::Microsoft:
      return "microsoft";
    case Provider::X:
      return "x";
  }
  return "";
}

// The app's own line for a refused sign-in with `provider` (an api name)
// whose server sent no words a person can read (the sdk's SignInRefusalText
// answered ""): Microsoft's and X's own, the sign-in screen's for Google,
// Apple and any other. The server's words come first (owner 2026-12-06,
// Question 90: a refusal says what to do).
constexpr std::string_view RefusalLineKey(std::string_view provider) {
  if (provider == MethodName(Provider::Microsoft)) return "error_signing_in_with_microsoft";
  if (provider == MethodName(Provider::X)) return "error_signing_in_with_x";
  return "there_was_an_error_logging_in";
}

// The providers this build runs, the sdk's build list: every one.
inline std::vector<std::string> BuildMethods() {
  std::vector<std::string> methods;
  for (Provider provider : kProviders) methods.emplace_back(MethodName(provider));
  return methods;
}

// SignInStack's answer as the buttons to show, in its order. The sdk lists only
// the providers it knows; a name this build does not know, or one listed
// twice, is skipped rather than drawn as a button that does nothing.
inline std::vector<Provider> StackProviders(std::vector<std::string> const& stack) {
  std::vector<Provider> providers;
  for (auto const& method : stack) {
    const std::optional<Provider> provider = ProviderFor(method);
    if (!provider) continue;
    if (std::find(providers.begin(), providers.end(), *provider) != providers.end()) continue;
    providers.push_back(*provider);
  }
  return providers;
}

// One button of the sign-in screen: its service, and whether the server switched
// it off for now.
struct Row {
  Provider provider = Provider::Google;
  bool off = false;
  friend bool operator==(Row const&, Row const&) = default;
};

// The sdk's rows (urnet::SignInMethodRow: Method, Off) as the buttons to show,
// in its order; a name is skipped as StackProviders skips it.
template <typename SdkRows>
std::vector<Row> StackRows(SdkRows const& sdkRows) {
  std::vector<Row> rows;
  for (auto const& sdkRow : sdkRows) {
    const std::optional<Provider> provider = ProviderFor(sdkRow.Method);
    if (!provider) continue;
    if (std::any_of(rows.begin(), rows.end(),
                    [&](Row const& row) { return row.provider == *provider; })) {
      continue;
    }
    rows.push_back({*provider, sdkRow.Off});
  }
  return rows;
}

inline std::vector<Provider> ProvidersOf(std::vector<Row> const& rows) {
  std::vector<Provider> providers;
  for (Row const& row : rows) providers.push_back(row.provider);
  return providers;
}

// Whether the server switched the service off. One that is not among the rows
// is not off: nothing is known of it, and the server answers for itself.
inline bool IsOff(std::vector<Row> const& rows, Provider provider) {
  return std::any_of(rows.begin(), rows.end(),
                     [&](Row const& row) { return row.provider == provider && row.off; });
}

}  // namespace urnw::sso
