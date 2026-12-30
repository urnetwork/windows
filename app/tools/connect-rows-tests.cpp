// The Connect page's contract, session and peer rows between pushes, compiled
// with the methods tests/change_storms_test.go takes out of App/ConnectPage.cpp,
// over stand-ins for the XAML they use: a TextBlock that drops its selection
// when its text changes, and a panel that knows its children. All three lists
// were cleared and built again at every push, once a second and more while
// traffic moves: a client id being selected in Advanced (its text is selectable
// so it can be copied) lost its selection, and the peers list was built again
// for every stats push though no peer had changed.
//
// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "PeerLocation.h"

namespace winrt {
struct hstring : std::wstring {
  hstring() = default;
  explicit hstring(std::wstring const& text) : std::wstring(text) {}
};
hstring to_hstring(std::string const& text) { return hstring{std::wstring(text.begin(), text.end())}; }
namespace Microsoft::UI::Xaml {
enum class TextTrimming { CharacterEllipsis };
// handles on shared state, as the projection's types are
struct UIElement {
  struct State {
    std::wstring text;
    bool selectable = false;
    bool selected = false;
    std::vector<std::shared_ptr<State>> parts;  // a row's labels
  };
  std::shared_ptr<State> state = std::make_shared<State>();
};
struct TextBlock : UIElement {
  hstring Text() const { return hstring{state->text}; }
  void Text(hstring const& text) const {
    if (state->text != text) state->selected = false;
    state->text = text;
  }
  void IsTextSelectionEnabled(bool value) const { state->selectable = value; }
  void TextTrimming(Xaml::TextTrimming) const {}
};
struct Ellipse : UIElement {
  void Fill(int) const {}
};
struct Panel {
  struct Collection {
    std::vector<UIElement>* items;
    void Clear() const { items->clear(); }
    void Append(UIElement const& item) const { items->push_back(item); }
    void InsertAt(uint32_t index, UIElement const& item) const {
      items->insert(items->begin() + index, item);
    }
    void RemoveAt(uint32_t index) const { items->erase(items->begin() + index); }
  };
  std::vector<UIElement>* items;
  Collection Children() const { return {items}; }
};
namespace Automation {
struct AutomationProperties {
  static void SetName(UIElement const&, hstring const&) {}
};
}  // namespace Automation
}  // namespace Microsoft::UI::Xaml
}  // namespace winrt
using winrt::hstring;
namespace xaml = winrt::Microsoft::UI::Xaml;

namespace urnet {
struct NetworkPeer {
  std::optional<std::string> ClientId;
  bool ProvideEnabled = false;
  std::string DeviceSpec;
  std::string DeviceName;
};
using NetworkPeerList = std::vector<NetworkPeer>;
}  // namespace urnet

namespace urnw {
struct ContractPeerRow {
  std::string clientId;
  int64_t sendByteCount = 0;
  int64_t receiveByteCount = 0;
  int64_t lastActivityMillis = 0;
  bool closing = false;
};
std::string FormatBitRate(int64_t rate) { return std::to_string(rate); }
std::string FormatCountCompact(int64_t count) { return std::to_string(count); }
std::string FormatByteCountCompact(int64_t count) { return std::to_string(count); }
std::wstring Plural(char const*, int64_t count) { return std::to_wstring(count) + L" online"; }
namespace colors {
constexpr int kUrGreen = 1;
constexpr int kTextFaint = 2;
int MakeBrush(int color) { return color; }
}  // namespace colors
namespace kit {
struct PaneKeyValueRow {
  xaml::UIElement root;
  xaml::TextBlock key;
  xaml::TextBlock value;
};
struct PaneListRow {
  xaml::UIElement root;
  xaml::Ellipse dot;
  xaml::TextBlock title;
  xaml::TextBlock meta;
};
int rowsBuilt = 0;
PaneKeyValueRow MakePaneKeyValueRow(hstring const& key, hstring const& value = {}, double = 36) {
  ++rowsBuilt;
  PaneKeyValueRow row;
  row.key.Text(key);
  row.value.Text(value);
  row.root.state->parts = {row.key.state, row.value.state};
  return row;
}
PaneListRow MakePaneListRow(double) {
  ++rowsBuilt;
  PaneListRow row;
  row.root.state->parts = {row.title.state, row.meta.state};
  return row;
}
}  // namespace kit
}  // namespace urnw

hstring H(std::string const& text) { return winrt::to_hstring(text); }
hstring Loc(char const* key) { return H(key); }
hstring Adv(char const*, wchar_t const* english) { return hstring{english}; }
std::string ShortId(std::string const& id) { return id.substr(0, 4); }
struct PeerLineReading {
  bool remoteConnected = true;
  int64_t connectedPeerCount = 0;
};
bool PeerDiscoveryLive(PeerLineReading const& reading) { return reading.remoteConnected; }

struct Window {
  std::vector<xaml::UIElement> sessionRows;
  std::vector<xaml::UIElement> contracts;
  std::vector<xaml::UIElement> peers;
  xaml::TextBlock peersGroupCount;
  xaml::Panel SessionRowsHost() { return {&sessionRows}; }
  xaml::Panel ContractsHost() { return {&contracts}; }
  xaml::Panel PeersHost() { return {&peers}; }
  xaml::TextBlock PeersGroupCount() { return peersGroupCount; }
};

class ConnectPage {
 public:
  struct ContractRowEntry {
    std::string clientId;
    urnw::kit::PaneListRow row;
  };
  struct DrawnPeers {
    std::optional<urnet::NetworkPeerList> peers;
    winrt::hstring sentence;
  };
  ContractRowEntry BuildContractRow(std::string const& clientId);
  void UpdateContractRow(ContractRowEntry const& entry, urnw::ContractPeerRow const& peer);
  void ApplyContractsList();
  void ApplySessionRows();
  void AddAdvancedSessionFigures(std::vector<std::pair<winrt::hstring, winrt::hstring>>& figures);
  void ApplyPeersList();
  // stand-ins: whether the network has too many devices for the live list, and the
  // sentence with the button that stands in the rows' place then
  bool PeerListOff() const { return listOff_; }
  xaml::UIElement PeersOffRow(winrt::hstring const& sentence) {
    return urnw::kit::MakePaneKeyValueRow(sentence, Loc("manage_devices")).root;
  }

  Window w_;
  bool advancedMode_ = true;
  bool statsConnected_ = true;
  int64_t downBitsPerSecond_ = 0;
  int64_t upBitsPerSecond_ = 0;
  int64_t allowedCount_ = 0;
  int64_t blockedCount_ = 0;
  std::string rawConnectionStatus_ = "CONNECTED";
  std::vector<int> blockActions_;
  std::vector<int> exits_;
  std::vector<urnw::ContractPeerRow> contractRows_;
  std::vector<ContractRowEntry> contractRowEntries_;
  bool contractRowEntriesAdvanced_ = false;
  std::vector<urnw::kit::PaneKeyValueRow> sessionRows_;
  PeerLineReading peerLine_;
  std::optional<urnet::NetworkPeerList> peers_;
  std::optional<DrawnPeers> drawnPeers_;
  bool listOff_ = false;
};

// @ACTUAL_METHODS@

int failures = 0;
void Expect(bool ok, char const* what) {
  if (ok) return;
  ++failures;
  std::printf("FAIL: %s\n", what);
}

// The label showing `text` in a row still in its panel.
std::shared_ptr<xaml::UIElement::State> Shown(std::vector<xaml::UIElement> const& rows,
                                              std::wstring const& text) {
  for (auto const& row : rows) {
    for (auto const& part : row.state->parts) {
      if (part->text == text) return part;
    }
  }
  return nullptr;
}

void Contracts() {
  ConnectPage page;
  page.contractRows_ = {{"client-a", 1, 1, 1, false}, {"client-b", 1, 1, 1, false}};
  page.ApplyContractsList();
  Expect(page.w_.contracts.size() == 2, "two contracts draw two rows");
  const auto id = Shown(page.w_.contracts, L"client-a");
  Expect(id && id->selectable, "Advanced shows the whole id, selectable");
  if (id) id->selected = true;
  // a minute of traffic: the counts move, and the sdk's activity order swaps
  urnw::kit::rowsBuilt = 0;
  for (int second = 1; second <= 60; ++second) {
    for (auto& peer : page.contractRows_) peer.sendByteCount += 1000;
    if (second % 10 == 0) std::swap(page.contractRows_[0], page.contractRows_[1]);
    page.ApplyContractsList();
  }
  std::printf("contracts: %d rows built in 60 pushes\n", urnw::kit::rowsBuilt);
  Expect(urnw::kit::rowsBuilt == 0, "a push builds no row for a peer already listed");
  const auto after = Shown(page.w_.contracts, L"client-a");
  Expect(after && after == id && after->selected, "the id the user selected is still selected");
  // a peer that joins is one new row, where the feed lists it, and one that
  // leaves goes
  page.contractRows_.insert(page.contractRows_.begin(), {"client-c", 5, 5, 1, false});
  page.ApplyContractsList();
  Expect(urnw::kit::rowsBuilt == 1 && page.w_.contracts.size() == 3, "a new peer is one new row");
  Expect(page.w_.contracts.front().state->parts[0]->text == L"client-c", "the feed's order shows");
  page.contractRows_.pop_back();
  page.ApplyContractsList();
  Expect(urnw::kit::rowsBuilt == 1 && page.w_.contracts.size() == 2, "a peer that left goes");
  page.advancedMode_ = false;
  page.ApplyContractsList();
  Expect(Shown(page.w_.contracts, L"clie") && page.w_.contracts.size() == 2, "the mode redraws the ids");
  page.contractRows_.clear();
  page.ApplyContractsList();
  Expect(page.w_.contracts.size() == 1, "no contracts draw the one sentence");
  page.contractRows_ = {{"client-a", 1, 1, 1, false}};
  page.ApplyContractsList();
  Expect(page.w_.contracts.size() == 1 && Shown(page.w_.contracts, L"clie"),
         "a contract takes the sentence's place");
}

void SessionFigures() {
  ConnectPage page;
  page.ApplySessionRows();
  const size_t figures = page.w_.sessionRows.size();
  Expect(figures == 7, "Advanced has seven figures");
  urnw::kit::rowsBuilt = 0;
  for (int second = 1; second <= 60; ++second) {
    page.downBitsPerSecond_ = second;
    page.ApplySessionRows();
    page.allowedCount_ = 100 + second;
    page.ApplySessionRows();
  }
  std::printf("session figures: %d rows built in 120 pushes\n", urnw::kit::rowsBuilt);
  Expect(urnw::kit::rowsBuilt == 0, "a push builds no session row");
  Expect(Shown(page.w_.sessionRows, L"160") != nullptr, "the figures are the last push's");
  page.advancedMode_ = false;
  page.ApplySessionRows();
  Expect(page.w_.sessionRows.size() == figures - 2, "the mode changes the rows");
}

void Peers() {
  ConnectPage page;
  page.ApplyPeersList();
  Expect(page.w_.peers.size() == 1 && Shown(page.w_.peers, L"0 online"), "no peers draw the sentence");
  page.peerLine_.connectedPeerCount = 2;
  page.ApplyPeersList();
  Expect(Shown(page.w_.peers, L"2 online") != nullptr, "the sentence follows the count");
  page.peers_ = urnet::NetworkPeerList{{"a", true, "Windows 11", "Desk"}, {"b", true, "Android 16", "Phone"}};
  page.ApplyPeersList();
  Expect(page.w_.peers.size() == 2 && page.w_.peersGroupCount.Text() == L"2", "two peers draw two rows");
  urnw::kit::rowsBuilt = 0;
  for (int push = 1; push <= 60; ++push) {
    // the same peers, in the order the device's map gave this time
    if (push % 2 == 0) std::swap((*page.peers_)[0], (*page.peers_)[1]);
    page.ApplyPeersList();
  }
  std::printf("peers: %d rows built in 60 stats pushes\n", urnw::kit::rowsBuilt);
  Expect(urnw::kit::rowsBuilt == 0, "a stats push builds no peer row");
  (*page.peers_)[0].DeviceName = "Renamed";
  page.ApplyPeersList();
  Expect(Shown(page.w_.peers, L"Renamed") && page.w_.peers.size() == 2, "a renamed peer is redrawn");
  page.peers_.reset();
  page.ApplyPeersList();
  Expect(Shown(page.w_.peers, L"2 online") != nullptr, "the sentence comes back");
  // too many devices for the live list: said once, with the way to all of them
  page.listOff_ = true;
  urnw::kit::rowsBuilt = 0;
  for (int push = 1; push <= 60; ++push) {
    page.peerLine_.connectedPeerCount = push;
    page.ApplyPeersList();
  }
  Expect(urnw::kit::rowsBuilt == 1 && page.w_.peers.size() == 1, "a stats push builds no row while the list is off");
  Expect(Shown(page.w_.peers, L"network_peers_list_off") && Shown(page.w_.peers, L"manage_devices"),
         "the list that is off says so, with the way to every device");
  page.listOff_ = false;
  page.ApplyPeersList();
  Expect(page.w_.peers.size() == 1 && Shown(page.w_.peers, L"60 online"), "the list that is on again says who is online");
}

int main() {
  Contracts();
  SessionFigures();
  Peers();
  std::printf("%s\n", failures == 0 ? "ok" : "failed");
  return failures == 0 ? 0 : 1;
}
