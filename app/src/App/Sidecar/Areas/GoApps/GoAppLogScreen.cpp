// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/GoApps/GoAppLogScreen.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Bot/FeedScreen.h"
#include "Sidecar/Areas/GoApps/GoAppSamples.h"
#include "Sidecar/Areas/GoApps/GoAppWords.h"
#include "Sidecar/Shell/ControllerScreen.h"

namespace urnw::sidecar::bot {

namespace {

using Controller = urnet::SidecarGoAppLogViewController;
using Snapshot = urnet::SidecarGoAppLogSnapshot;
using Line = urnet::SidecarGoAppLogRow;

// One line as it was printed. What the app itself said stands in its own type, so nothing
// a Go app prints looks like it.
class LogLineRow final : public kit::WindowRow {
 public:
  explicit LogLineRow(std::function<const Line&(size_t index)> lineAt) : lineAt_(std::move(lineAt)) {}
  kit::FrameworkElement root() const override { return lines_.root(); }
  void Show(const kit::RowPlace& at) override {
    const Line& line = lineAt_(at.index);
    const bool app = line.stream_id == urnet::SidecarGoAppLogApp;
    lines_.Show({{.text = NameText(line.text), .selects = true, .code = !app}});
  }
  hstring Name() const override { return lines_.Name(); }

 private:
  const std::function<const Line&(size_t index)> lineAt_;
  QuietLines lines_;
};

class GoAppLogScreen final : public ControllerScreen<Controller, Snapshot> {
 public:
  explicit GoAppLogScreen(const ScreenContext& context)
      : ControllerScreen(context, Loc("go_app_log")),
        lines_(Loc("go_app_log"), Loc("go_app_log_failed"),
               {.makeRow =
                    [this] {
                      return std::make_shared<LogLineRow>([this](size_t index) -> const Line& { return lines_.At(index); });
                    }},
               {.loadOlder = [this] { Act([](const Controller& c) { c.loadOlder(); }); },
                .loadNewer = [this] { Act([](const Controller& c) { c.loadNewer(); }); },
                .atNewest = [this](bool at) { Act([at](const Controller& c) { c.setAtNewest(at); }); }},
               NewestAt::End) {
    LoadLook();
    SetBody(lines_.root());
    const std::vector<std::string> ids = IdsOf(route().argument);
    if (2 < ids.size()) deviceName_ = ids[2];
  }

  void OpenController() {
    const std::vector<std::string> ids = IdsOf(route().argument);
    const auto id = [&ids](size_t at) { return at < ids.size() ? ids[at] : std::string(); };
    Open([key = id(0), device = id(1), search = search_](const urnet::Sidecar& sidecar, const urnet::Api& api) {
      Controller controller = sidecar.openGoAppLogViewController(api, key);
      if (!controller) return controller;
      if (!device.empty()) controller.setDevice(device);
      if (const std::string words = search->Get(); !words.empty()) controller.setSearch(words);
      return controller;
    });
  }

 protected:
  void Draw(const Snapshot* snapshot) override {
    std::vector<kit::Item> head;
    if (snapshot && snapshot->can_search) {
      head.push_back({.key = "search",
                      .part = kit::Search{.name = Loc("go_app_log_search"),
                                          .query = winrt::to_hstring(snapshot->search),
                                          .changed = [this](std::string words) {
                                            search_->Set(words);
                                            Act([words](const Controller& c) { c.setSearch(words); });
                                          }}});
    }
    const auto read = snapshot ? snapshot->read : std::optional<urnet::SidecarReadState>{};
    head.push_back(ReadItem(snapshot, GoAppLogWords(read, deviceName_, snapshot ? snapshot->search : std::string())));
    if (const hstring age = GoAppLogAgeWords(snapshot ? snapshot->as_of_millis : 0, deviceName_); !age.empty()) {
      head.push_back({.key = "age", .part = kit::Note{age}});
    }
    lines_.ShowHead(std::move(head));
    if (snapshot) lines_.Show(snapshot->list, snapshot->rows);
  }

 private:
  std::string deviceName_;
  const std::shared_ptr<KeptText> search_ = std::make_shared<KeptText>();
  RowList<Line> lines_;
};

}  // namespace

void AddGoAppLog(Areas& areas) {
  areas.AddScreen(kGoAppLogRoute, [](const ScreenContext& context) {
    auto screen = std::make_shared<GoAppLogScreen>(context);
    screen->OpenController();
    return screen;
  });
  const auto add = [&areas](const char* name, Snapshot sample) {
    AddBotPreview(areas, name, {}, MakesSample<GoAppLogScreen>(std::move(sample)));
  };
  add("goapps.log", SampleGoAppLog(400));
  add("goapps.log-empty", SampleGoAppLogState(urnet::SidecarReadEmpty));
  add("goapps.log-failed", SampleGoAppLogState(urnet::SidecarReadFailed));
}

}  // namespace urnw::sidecar::bot
