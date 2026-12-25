// The Outbox: what was written and not sent, what waits for an approval, what did not
// go, and what is on its way. A press opens it where it was left.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include <string>
#include <utility>
#include <vector>

#include "PageContext.h"
#include "Sidecar/Areas/Burner/BurnerParts.h"
#include "Sidecar/Areas/Burner/BurnerScreens.h"

namespace urnw::sidecar::burner {

using pages::Loc;

namespace {

using Outbox = urnet::SidecarMailOutboxViewController;
using OutboxSnapshot = urnet::SidecarMailOutboxSnapshot;

class OutboxScreen final : public ControllerScreen<Outbox, OutboxSnapshot> {
 public:
  explicit OutboxScreen(const ScreenContext& context) : ControllerScreen(context, Loc("burner_outbox")) {}

  void Connect() {
    Open([](const urnet::Sidecar& sidecar, const urnet::Api& api) { return sidecar.openMailOutboxViewController(api); });
  }

  void Draw(const OutboxSnapshot* snapshot) override {
    if (!snapshot) {
      ReadWords words;
      words.unavailable = Localized("burner_unavailable");
      Show({{.key = "read", .part = kit::Read{.view = ViewOf(std::optional<urnet::SidecarReadState>{}, words)}}});
      return;
    }
    held_.Take(snapshot->list, snapshot->rows);
    std::vector<kit::Item> items;
    if (held_.rows().empty()) {
      items.push_back(MessageItem("empty", Loc("burner_outbox_empty")));
    } else {
      std::vector<kit::Row> rows;
      for (const auto& message : held_.rows()) rows.push_back(RowOf(*message));
      items.push_back({.key = "rows", .part = kit::Group{std::move(rows)}});
      // on this device, or by the app alone while it is open
      items.push_back({.key = "line", .part = kit::Note{Loc(snapshot->kept ? "burner_outbox_kept" : "burner_outbox_line")}});
    }
    Show(std::move(items));
  }

 private:
  kit::Row RowOf(const urnet::SidecarMailOutboxRow& message) {
    std::vector<std::string> names;
    for (const std::string& address : ValuesOf(message.recipients)) names.push_back(winrt::to_string(AddressText(address)));
    const int64_t more = message.recipient_count - static_cast<int64_t>(names.size());
    const hstring subject = NameText(message.subject);
    const Line state = OutboxState(message.state);
    return {.key = message.key,
            .title = names.empty() ? Loc("burner_no_recipient") : winrt::to_hstring(NamesText(names, more)),
            .supporting = subject.empty() ? Loc("burner_no_subject") : subject,
            .supportingLines = 1,
            .end = kit::End::Chip(WordsOf(state.key), ToneOf(state.shade)),
            .press = [this, key = message.key] { context().open({place::kKept, key}); }};
  }

  HeldList<urnet::SidecarMailOutboxRow> held_;
};

}  // namespace

ScreenPtr MakeOutbox(const ScreenContext& context) {
  auto screen = std::make_shared<OutboxScreen>(context);
  screen->Connect();
  return screen;
}

ScreenPtr PreviewOutbox(const ScreenContext& context, const std::string& outbox) {
  auto screen = std::make_shared<OutboxScreen>(context);
  screen->ShowSample(SnapshotOf<OutboxSnapshot>(outbox).value_or(OutboxSnapshot{}));
  return screen;
}

}  // namespace urnw::sidecar::burner
