// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Host/ComputeBalance.h"

#include <utility>

namespace urnw::sidecar {

ComputeBalance::ComputeBalance(Loops loops)
    : holder_(std::move(loops), [this](const std::shared_ptr<const Snapshot>&) { Changed(); }) {
  // until the window is in front
  holder_.SetShown(false);
}

void ComputeBalance::Open(std::function<urnet::Api()> openApi) {
  holder_.Open([openApi = std::move(openApi)]() -> Controller {
    const urnet::Api api = openApi();
    return api ? api.openSidecarComputeBarViewController() : Controller{};
  });
  Changed();
}

void ComputeBalance::Close() {
  on_ = false;
  holder_.Close();
  Changed();
}

void ComputeBalance::SetOn(bool on) {
  if (std::exchange(on_, on) == on) return;
  holder_.Act([on](const Controller& controller) { controller.setOn(on); });
  // off, the bars go now and not with the controller's next word
  Changed();
}

void ComputeBalance::Attach(std::shared_ptr<const urnet::Sidecar> sidecar) {
  holder_.Act([sidecar = std::move(sidecar)](const Controller& controller) {
    if (sidecar) {
      controller.attachSidecar(*sidecar);
    } else {
      controller.attachSidecar(urnet::Sidecar{});
    }
  });
}

void ComputeBalance::Refresh() {
  holder_.Act([](const Controller& controller) { controller.refresh(); });
}

void ComputeBalance::ShowSample(Snapshot sample) {
  sample_ = std::move(sample);
  Changed();
}

ComputeBalance::Listening ComputeBalance::Listen(std::function<void()> changed) {
  auto listening = std::make_shared<const std::function<void()>>(std::move(changed));
  listeners_.push_back(listening);
  return listening;
}

void ComputeBalance::Changed() {
  std::erase_if(listeners_, [](const auto& listener) { return listener.expired(); });
  // one may open a page with a bar of its own, or close one
  const auto listeners = listeners_;
  for (const auto& listener : listeners) {
    if (const Listening living = listener.lock()) (*living)();
  }
}

}  // namespace urnw::sidecar
