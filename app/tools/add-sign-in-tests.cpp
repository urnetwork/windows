// Executable spec for adding a sign-in method (App/AddSignIn.h): Settings'
// add sheet offers the same options as ur.io and the other apps (the single
// sign-on stack's Google, Apple, Microsoft and X, a Solana or Bittensor wallet,
// email or phone), a provider only while the sign-on stack lists it (the
// stack's rules, App/SsoStack.h, are here too), and adding one only ever posts
// the credential to addAuth on the current network; it never signs in as the
// added identity. Run against the SAME headers the app compiles, on any host
// with a C++20 compiler, with a fake session that holds each answer until the
// test releases it.
//
//   c++ -std=c++20 -I ../src/App add-sign-in-tests.cpp -o /tmp/add-sign-in-tests && /tmp/add-sign-in-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <cctype>
#include <functional>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "AddSignIn.h"
#include "BittensorWalletFlow.h"
#include "SsoStack.h"

namespace asi = urnw::add_sign_in;
namespace sso = urnw::sso;

namespace {

int gFailures = 0;
int gCases = 0;

void Expect(const char* name, bool ok) {
  ++gCases;
  if (!ok) {
    ++gFailures;
    std::cerr << "FAIL " << name << "\n";
  }
}

// The words of a refused sign-in as the sdk answers them (sdk
// sign_in_refusal_text.go SignInRefusalText): the server's sentence, trimmed
// and with a leading HTTP status dropped, or "" for an empty message or a
// single protocol code.
std::string SdkRefusalText(std::string const& message) {
  const auto trim = [](std::string const& value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    return value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1);
  };
  std::string text = trim(message);
  const auto digit = [&text](std::size_t at) {
    return at < text.size() && std::isdigit(static_cast<unsigned char>(text[at]));
  };
  if (digit(0) && text[0] >= '1' && text[0] <= '5' && digit(1) && digit(2) && text.size() > 3 &&
      text[3] == ' ') {
    text = trim(text.substr(3));
  }
  const bool code = std::all_of(text.begin(), text.end(), [](unsigned char c) {
    return std::isalnum(c) || c == '_' || c == '.' || c == ':' || c == '/' || c == '-';
  });
  return text.empty() || code ? std::string() : text;
}

// Records every call. The session has no way to sign in or to install a jwt,
// so `calls` is the whole of what an add can do.
class FakeSession : public asi::AddSignInSession {
 public:
  std::vector<std::string> calls;
  std::function<void(std::string, std::string)> pendingToken;
  std::function<void(asi::WalletSignature, std::string)> pendingWallet;
  std::function<void(std::string)> pendingAdd;
  asi::AddAuthBody lastBody;

  void ProviderToken(std::string_view provider,
                     std::function<void(std::string, std::string)> done) override {
    calls.push_back("providerToken " + std::string(provider));
    pendingToken = std::move(done);
  }
  void SignWallet(asi::WalletChain chain, std::string_view walletId,
                  std::function<void(asi::WalletSignature, std::string)> done) override {
    calls.push_back(std::string("signWallet ") +
                    std::string(asi::WalletChainBlockchain(chain)) + " " + std::string(walletId));
    pendingWallet = std::move(done);
  }
  void AddAuth(asi::AddAuthBody const& body, std::function<void(std::string)> done) override {
    calls.push_back("addAuth");
    lastBody = body;
    pendingAdd = std::move(done);
  }
  void Cancel() override { calls.push_back("cancel"); }
  // the sdk's rule; not a call: it asks nothing of the server
  std::string RefusalText(std::string const& message) override { return SdkRefusalText(message); }
};

void TestOptions() {
  // every option, in the sign-on stack's order, then a wallet and an email
  Expect("six methods", asi::kMethodCount == 6);
  Expect("google first", asi::kMethods[0] == asi::Method::Google);
  Expect("apple second", asi::kMethods[1] == asi::Method::Apple);
  Expect("microsoft third", asi::kMethods[2] == asi::Method::Microsoft);
  Expect("x fourth", asi::kMethods[3] == asi::Method::X);
  Expect("wallet fifth", asi::kMethods[4] == asi::Method::Wallet);
  Expect("email last", asi::kMethods[5] == asi::Method::Email);
  Expect("opens on email", asi::kDefaultMethod == asi::Method::Email);
  Expect("two wallet chains", asi::kWalletChainCount == 2);
  Expect("solana first", asi::kWalletChains[0] == asi::WalletChain::Solana);
  Expect("bittensor second", asi::kWalletChains[1] == asi::WalletChain::Bittensor);
  Expect("labels", asi::MethodLabelKey(asi::Method::Apple) == "apple" &&
                       asi::MethodLabelKey(asi::Method::Google) == "google" &&
                       asi::MethodLabelKey(asi::Method::Microsoft) == "microsoft" &&
                       asi::MethodLabelKey(asi::Method::X) == "x" &&
                       asi::MethodLabelKey(asi::Method::Wallet) == "wallet" &&
                       asi::MethodLabelKey(asi::Method::Email) == "site_app_email");
  // the sign-in screen's labels: one button, one label, on both screens
  Expect("provider buttons", asi::ProviderButtonKey(asi::Method::Apple) == "sign_in_with_apple" &&
                                 asi::ProviderButtonKey(asi::Method::Google) == "sign_in_with_google" &&
                                 asi::ProviderButtonKey(asi::Method::Microsoft) == "sign_in_with_microsoft" &&
                                 asi::ProviderButtonKey(asi::Method::X) == "sign_in_with_x" &&
                                 asi::ProviderButtonKey(asi::Method::Wallet).empty() &&
                                 asi::ProviderButtonKey(asi::Method::Email).empty());
  // the auth_jwt_type each provider's token is added with (the sdk's
  // AuthJwtTypeMicrosoft for Microsoft and AuthJwtTypeX for X)
  Expect("providers", asi::SsoProvider(asi::Method::Apple) == "apple" &&
                          asi::SsoProvider(asi::Method::Google) == "google" &&
                          asi::SsoProvider(asi::Method::Microsoft) == "microsoft" &&
                          asi::SsoProvider(asi::Method::X) == "x" &&
                          asi::SsoProvider(asi::Method::Wallet).empty() &&
                          asi::SsoProvider(asi::Method::Email).empty());
  Expect("chain labels", asi::WalletChainLabelKey(asi::WalletChain::Solana) == "solana_wallet" &&
                             asi::WalletChainLabelKey(asi::WalletChain::Bittensor) == "bittensor_wallet");
  Expect("chain hints",
         asi::WalletChainHintKey(asi::WalletChain::Solana) == "connect_solana_wallet_to_add_sign_in_method" &&
             asi::WalletChainHintKey(asi::WalletChain::Bittensor) ==
                 "connect_bittensor_wallet_to_add_sign_in_method");
  Expect("provider hints", asi::MethodHintKey(asi::Method::Apple) == "sign_in_with_your_apple_id_to" &&
                               asi::MethodHintKey(asi::Method::Google) == "sign_in_with_google_to_add_it" &&
                               asi::MethodHintKey(asi::Method::Microsoft) ==
                                   "sign_in_with_microsoft_to_add_it" &&
                               asi::MethodHintKey(asi::Method::X) == "sign_in_with_x_to_add_it" &&
                               asi::MethodHintKey(asi::Method::Wallet).empty());
  Expect("only email has a code", asi::NeedsVerification(asi::Method::Email) &&
                                      !asi::NeedsVerification(asi::Method::Apple) &&
                                      !asi::NeedsVerification(asi::Method::Google) &&
                                      !asi::NeedsVerification(asi::Method::Microsoft) &&
                                      !asi::NeedsVerification(asi::Method::X) &&
                                      !asi::NeedsVerification(asi::Method::Wallet));
  Expect("added lines", asi::AddedMessageKey(asi::Method::Apple) == "apple_sign_in_method_added" &&
                            asi::AddedMessageKey(asi::Method::Google) == "google_sign_in_method_added" &&
                            asi::AddedMessageKey(asi::Method::Microsoft) == "microsoft_sign_in_method_added" &&
                            asi::AddedMessageKey(asi::Method::X) == "x_sign_in_method_added" &&
                            asi::AddedMessageKey(asi::Method::Wallet) == "wallet_sign_in_method_added");
  // the shared chooser's wallets are the Bittensor option's wallets
  Expect("bittensor add purpose", asi::kBittensorPurpose == "add" &&
                                      urnw::bittensor::kPurposeAdd == asi::kBittensorPurpose);
}

// The single sign-on stack: the sdk's order, the providers' names in the api,
// the build's list (every provider: each runs in the browser), the same
// label on both screens, and the sdk's default stack as the buttons to show
// while its rows are not open, in its order.
void TestSsoStack() {
  Expect("four providers", sso::kProviderCount == 4);
  Expect("stack order: google, apple, microsoft, x",
         sso::kProviders[0] == sso::Provider::Google && sso::kProviders[1] == sso::Provider::Apple &&
             sso::kProviders[2] == sso::Provider::Microsoft && sso::kProviders[3] == sso::Provider::X);
  // the sdk's SignInMethod* names, also the auth_jwt_type (AuthJwtTypeX for X)
  Expect("method names", sso::MethodName(sso::Provider::Google) == "google" &&
                             sso::MethodName(sso::Provider::Apple) == "apple" &&
                             sso::MethodName(sso::Provider::Microsoft) == "microsoft" &&
                             sso::MethodName(sso::Provider::X) == "x");
  bool roundTrip = true;
  for (sso::Provider provider : sso::kProviders) {
    roundTrip = roundTrip && sso::ProviderFor(sso::MethodName(provider)) == provider;
  }
  Expect("names round trip", roundTrip);
  Expect("an unknown name is no provider",
         !sso::ProviderFor("facebook") && !sso::ProviderFor("") && !sso::ProviderFor("wallet"));
  Expect("button labels", sso::ButtonKey(sso::Provider::Google) == "sign_in_with_google" &&
                              sso::ButtonKey(sso::Provider::Apple) == "sign_in_with_apple" &&
                              sso::ButtonKey(sso::Provider::Microsoft) == "sign_in_with_microsoft" &&
                              sso::ButtonKey(sso::Provider::X) == "sign_in_with_x");
  // the app's own line for a refusal that came with no words a person can read
  Expect("refusal lines", sso::RefusalLineKey("x") == "error_signing_in_with_x" &&
                              sso::RefusalLineKey("microsoft") == "error_signing_in_with_microsoft" &&
                              sso::RefusalLineKey("google") == "there_was_an_error_logging_in" &&
                              sso::RefusalLineKey("apple") == "there_was_an_error_logging_in" &&
                              sso::RefusalLineKey("") == "there_was_an_error_logging_in");
  Expect("the build runs every provider, in order",
         sso::BuildMethods() == std::vector<std::string>{"google", "apple", "microsoft", "x"});
  Expect("the full stack",
         sso::StackProviders({"google", "apple", "microsoft", "x"}) ==
             std::vector<sso::Provider>{sso::Provider::Google, sso::Provider::Apple,
                                        sso::Provider::Microsoft, sso::Provider::X});
  // a default of two services: Microsoft and X have no button
  Expect("a stack of two",
         sso::StackProviders({"google", "apple"}) ==
             std::vector<sso::Provider>{sso::Provider::Google, sso::Provider::Apple});
  // exactly the sdk's answer, in its order: nothing is added or reordered
  Expect("the sdk's order is kept",
         sso::StackProviders({"x", "google"}) ==
             std::vector<sso::Provider>{sso::Provider::X, sso::Provider::Google});
  Expect("an unknown or repeated name draws no button",
         sso::StackProviders({"google", "facebook", "google", "x"}) ==
             std::vector<sso::Provider>{sso::Provider::Google, sso::Provider::X});
  Expect("an empty stack", sso::StackProviders({}).empty());
  Expect("service names", sso::ServiceNameKey(sso::Provider::Google) == "google" &&
                              sso::ServiceNameKey(sso::Provider::Apple) == "apple" &&
                              sso::ServiceNameKey(sso::Provider::Microsoft) == "microsoft" &&
                              sso::ServiceNameKey(sso::Provider::X) == "x");
}

// A row as the sdk hands it over (urnet::SignInMethodRow).
struct SdkRow {
  std::string Method;
  bool Off{};
};

// The sdk's rows as the buttons to show: a service the server switched off
// keeps its place in the stack.
void TestSignInRows() {
  using P = sso::Provider;
  const std::vector<SdkRow> all{{"google"}, {"apple"}, {"microsoft"}, {"x"}};
  Expect("nothing off", sso::StackRows(all) == std::vector<sso::Row>{
                            {P::Google, false}, {P::Apple, false}, {P::Microsoft, false}, {P::X, false}});
  const auto rows = sso::StackRows(
      std::vector<SdkRow>{{"google"}, {"apple", true}, {"microsoft"}, {"x"}});
  Expect("one off keeps its place",
         sso::ProvidersOf(rows) == sso::ProvidersOf(sso::StackRows(all)));
  Expect("only it is off", sso::IsOff(rows, P::Apple) && !sso::IsOff(rows, P::Google) &&
                               !sso::IsOff(rows, P::Microsoft) && !sso::IsOff(rows, P::X));
  Expect("an unknown or repeated row draws no button",
         sso::StackRows(std::vector<SdkRow>{
             {"google", true}, {"facebook", true}, {"google"}, {"x"}}) ==
             std::vector<sso::Row>{{P::Google, true}, {P::X, false}});
  Expect("a service with no row is not off",
         !sso::IsOff(sso::StackRows(std::vector<SdkRow>{{"google", true}}), P::Apple));
  Expect("no rows", sso::StackRows(std::vector<SdkRow>{}).empty() && !sso::IsOff({}, P::Google));
}

// The add sheet offers a provider only while the sign-on stack lists it, in
// the stack's order, and always a wallet and an email after them.
void TestSheetMethodsFollowTheStack() {
  using M = asi::Method;
  // an api that has no Microsoft and no X client: they are not offered
  const auto defaults = asi::SheetMethods({sso::Provider::Google, sso::Provider::Apple});
  Expect("google and apple: google, apple, wallet, email",
         defaults == std::vector<M>{M::Google, M::Apple, M::Wallet, M::Email});
  // an api that completes all four
  Expect("full stack", asi::SheetMethods({sso::Provider::Google, sso::Provider::Apple,
                                          sso::Provider::Microsoft, sso::Provider::X}) ==
                           std::vector<M>{M::Google, M::Apple, M::Microsoft, M::X, M::Wallet, M::Email});
  // an api that completes X but has no Microsoft client
  Expect("x without microsoft",
         asi::SheetMethods({sso::Provider::Google, sso::Provider::Apple, sso::Provider::X}) ==
             std::vector<M>{M::Google, M::Apple, M::X, M::Wallet, M::Email});
  // Microsoft configured, X not yet
  Expect("microsoft without x",
         asi::SheetMethods({sso::Provider::Google, sso::Provider::Apple, sso::Provider::Microsoft}) ==
             std::vector<M>{M::Google, M::Apple, M::Microsoft, M::Wallet, M::Email});
  // an api that completes none: a wallet and an email are still offered, and
  // the sheet's default with them
  const auto none = asi::SheetMethods({});
  Expect("empty stack", none == std::vector<M>{M::Wallet, M::Email});
  Expect("the default method is always offered",
         std::find(none.begin(), none.end(), asi::kDefaultMethod) != none.end() &&
             std::find(defaults.begin(), defaults.end(), asi::kDefaultMethod) != defaults.end());
  // a provider's option and back
  bool roundTrip = true;
  for (sso::Provider provider : sso::kProviders) {
    roundTrip = roundTrip && asi::ProviderOf(asi::MethodFor(provider)) == provider;
  }
  Expect("provider options round trip", roundTrip);
  Expect("a wallet and an email have no provider",
         !asi::ProviderOf(M::Wallet) && !asi::ProviderOf(M::Email));
}

// A return from an add-owned browser attempt goes to addAuth, never authLogin.
void TestSsoReturnRoute() {
  Expect("add return adds", asi::RouteSsoReturn(asi::SsoPurpose::Add) == asi::SsoReturnRoute::AddAuth);
  Expect("login return logs in",
         asi::RouteSsoReturn(asi::SsoPurpose::SignIn) == asi::SsoReturnRoute::AuthLogin);
}

void TestProvider(asi::Method method, std::string_view provider) {
  FakeSession session;
  asi::AddSignInFlow flow(session);
  flow.StartProvider(method);
  Expect("provider: asks for the token", session.calls.size() == 1 &&
                                             session.calls[0] == "providerToken " + std::string(provider));
  Expect("provider: busy", flow.Busy());
  session.pendingToken("synthetic.id.token", "");
  Expect("provider: token goes to addAuth", session.calls.size() == 2 && session.calls[1] == "addAuth");
  Expect("provider: body", session.lastBody.auth_jwt == std::string("synthetic.id.token") &&
                               session.lastBody.auth_jwt_type == std::string(provider) &&
                               !session.lastBody.user_auth && !session.lastBody.wallet_auth);
  Expect("provider: not added before addAuth answers", !flow.Added());
  session.pendingAdd("");
  Expect("provider: added", flow.Added() == method && !flow.Busy());
  // nothing else: no sign-in, no session swap
  Expect("provider: only token and addAuth", session.calls.size() == 2);
}

void TestWallet(asi::WalletChain chain, std::string_view walletId, std::string_view blockchain) {
  FakeSession session;
  asi::AddSignInFlow flow(session);
  flow.StartWallet(chain, walletId);
  Expect("wallet: signs a challenge",
         session.calls.size() == 1 &&
             session.calls[0] == "signWallet " + std::string(blockchain) + " " + std::string(walletId));
  session.pendingWallet({"synthetic-address", "0xsynthetic-signature", "Sign in to URnetwork\nChallenge: c\nTimestamp: 1"}, "");
  Expect("wallet: body", session.lastBody.wallet_auth &&
                             session.lastBody.wallet_auth->blockchain == blockchain &&
                             session.lastBody.wallet_auth->address == "synthetic-address" &&
                             session.lastBody.wallet_auth->signature == "0xsynthetic-signature" &&
                             session.lastBody.wallet_auth->message ==
                                 "Sign in to URnetwork\nChallenge: c\nTimestamp: 1" &&
                             !session.lastBody.auth_jwt && !session.lastBody.user_auth);
  session.pendingAdd("");
  Expect("wallet: added", flow.Added() == asi::Method::Wallet);
  Expect("wallet: only sign and addAuth", session.calls.size() == 2);
}

void TestErrors() {
  {
    FakeSession session;
    asi::AddSignInFlow flow(session);
    flow.StartProvider(asi::Method::Google);
    session.pendingToken("", "superseded by the add sheet closing");
    Expect("quiet cancel shows nothing", flow.Error().empty() && flow.ErrorKey().empty() && !flow.Busy());
    Expect("quiet cancel adds nothing", session.calls.size() == 1 && !flow.Added());
  }
  {
    // backed out on Microsoft's own page: nothing to say, and the method can
    // be started again
    FakeSession session;
    asi::AddSignInFlow flow(session);
    flow.StartProvider(asi::Method::Microsoft);
    session.pendingToken("", std::string(asi::kProviderCancelled));
    Expect("provider cancel shows nothing",
           flow.Error().empty() && flow.ErrorKey().empty() && !flow.Busy() && !flow.Added());
    Expect("provider cancel is quiet", asi::IsQuietCancel(asi::kProviderCancelled) &&
                                           !asi::IsQuietCancel("cancelled") &&
                                           !asi::IsQuietCancel(""));
    flow.StartProvider(asi::Method::Microsoft);
    Expect("provider cancel: starts again", flow.Busy() && session.calls.size() == 2);
  }
  {
    // the same on X's page
    FakeSession session;
    asi::AddSignInFlow flow(session);
    flow.StartProvider(asi::Method::X);
    session.pendingToken("", std::string(asi::kProviderCancelled));
    Expect("x cancel shows nothing",
           flow.Error().empty() && flow.ErrorKey().empty() && !flow.Busy() && !flow.Added());
    flow.StartProvider(asi::Method::X);
    Expect("x cancel: starts again", flow.Busy() && session.calls.size() == 2 &&
                                         session.calls[1] == "providerToken x");
  }
  {
    // X's sign-in is not configured on the server: its line is shown, nothing
    // is added
    FakeSession session;
    asi::AddSignInFlow flow(session);
    flow.StartProvider(asi::Method::X);
    session.pendingToken("", "Sign in with X isn't available yet. Try another way to sign in.");
    Expect("x unavailable shown, not added",
           flow.Error() == "Sign in with X isn't available yet. Try another way to sign in." &&
               !flow.Added() && !flow.Busy() && session.calls.size() == 1);
  }
  {
    // a wallet or an email has no provider step
    FakeSession session;
    asi::AddSignInFlow flow(session);
    flow.StartProvider(asi::Method::Wallet);
    flow.StartProvider(asi::Method::Email);
    Expect("no provider step for a wallet or an email", session.calls.empty() && !flow.Busy());
  }
  {
    FakeSession session;
    asi::AddSignInFlow flow(session);
    flow.StartWallet(asi::WalletChain::Bittensor, "talisman");
    session.pendingWallet({}, "Rejected in the wallet");
    Expect("wallet error shown", flow.Error() == "Rejected in the wallet" && !flow.Added());
  }
  {
    FakeSession session;
    asi::AddSignInFlow flow(session);
    flow.StartProvider(asi::Method::Apple);
    session.pendingToken("", "");
    Expect("no token: generic line", flow.Error().empty() &&
                                         flow.ErrorKey() == asi::AddSignInFlow::kGenericErrorKey);
  }
  {
    FakeSession session;
    asi::AddSignInFlow flow(session);
    flow.StartProvider(asi::Method::Google);
    session.pendingToken("synthetic.id.token", "");
    session.pendingAdd("This sign-in is already used by another network");
    Expect("addAuth refusal shown, not added",
           flow.Error() == "This sign-in is already used by another network" && !flow.Added() && !flow.Busy());
  }
  {
    // cancelled while the browser is open: the late token is dropped
    FakeSession session;
    asi::AddSignInFlow flow(session);
    flow.StartProvider(asi::Method::Google);
    auto late = session.pendingToken;
    flow.Cancel();
    late("synthetic.id.token", "");
    Expect("cancel tells the session", session.calls.size() == 2 && session.calls[1] == "cancel");
    Expect("late token after cancel is dropped", !flow.Added() && !flow.Busy());
  }
  {
    // one at a time
    FakeSession session;
    asi::AddSignInFlow flow(session);
    flow.StartProvider(asi::Method::Google);
    flow.StartWallet(asi::WalletChain::Solana, asi::kSolanaPhantom);
    Expect("second start while busy ignored", session.calls.size() == 1);
  }
}

// A refused add shows the server's words (the session's RefusalText, the sdk's
// SignInRefusalText), and the sheet's generic line only when there are none
// (owner 2026-12-06, Question 90): a bare code is no words for a person.
void TestAddRefusalShowsTheServersWords() {
  const std::string noEmail =
      "Your X account has no confirmed email address. Add one in X's settings and try again, or "
      "sign in another way.";
  const auto refusedWith = [](asi::Method method, std::string const& refusal) {
    struct Outcome {
      std::string error;
      std::string errorKey;
      bool added = false;
      bool busy = false;
    };
    FakeSession session;
    asi::AddSignInFlow flow(session);
    flow.StartProvider(method);
    session.pendingToken("synthetic.id.token", "");
    session.pendingAdd(refusal);
    return Outcome{flow.Error(), flow.ErrorKey(), flow.Added().has_value(), flow.Busy()};
  };
  const auto words = refusedWith(asi::Method::X, noEmail);
  Expect("addAuth refused X for no confirmed email: the server's words",
         words.error == noEmail && words.errorKey.empty() && !words.added && !words.busy);
  const auto code = refusedWith(asi::Method::X, "invalid_request");
  Expect("addAuth refused X with a code: the generic line",
         code.error.empty() && code.errorKey == asi::AddSignInFlow::kGenericErrorKey && !code.added);
  const auto status = refusedWith(asi::Method::Google, " 401 invalid_grant ");
  Expect("addAuth refused with a status and a code: the generic line",
         status.error.empty() && status.errorKey == asi::AddSignInFlow::kGenericErrorKey && !status.added);
  const auto sentence = refusedWith(asi::Method::Microsoft, "401 This sign-in is already used by another network");
  Expect("addAuth refused with a status and a sentence: the sentence",
         sentence.error == "This sign-in is already used by another network" && !sentence.added);
}

void TestBodies() {
  Expect("sso body supplies", asi::SuppliesMethod(asi::SsoBody("google", "t")));
  Expect("empty token does not", !asi::SuppliesMethod(asi::SsoBody("google", "")));
  Expect("wallet body supplies",
         asi::SuppliesMethod(asi::WalletBody(asi::WalletChain::Solana, "a", "s", "m")));
  Expect("wallet with no signature does not",
         !asi::SuppliesMethod(asi::WalletBody(asi::WalletChain::Solana, "a", "", "m")));
  Expect("empty body does not", !asi::SuppliesMethod(asi::AddAuthBody{}));
}

}  // namespace

int main() {
  TestOptions();
  TestSsoStack();
  TestSignInRows();
  TestSheetMethodsFollowTheStack();
  TestSsoReturnRoute();
  TestProvider(asi::Method::Google, "google");
  TestProvider(asi::Method::Apple, "apple");
  TestProvider(asi::Method::Microsoft, "microsoft");
  TestProvider(asi::Method::X, "x");
  TestWallet(asi::WalletChain::Solana, asi::kSolanaPhantom, "SOL");
  TestWallet(asi::WalletChain::Solana, asi::kSolanaSolflare, "SOL");
  for (int i = 0; i < urnw::bittensor::kChooserWalletCount; ++i) {
    TestWallet(asi::WalletChain::Bittensor, urnw::bittensor::kChooserWallets[i], "TAO");
  }
  TestErrors();
  TestAddRefusalShowsTheServersWords();
  TestBodies();
  if (gFailures) {
    std::cerr << gFailures << " of " << gCases << " add sign-in checks failed\n";
    return 1;
  }
  std::cout << gCases << " add sign-in checks passed\n";
  return 0;
}
