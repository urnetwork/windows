// How the list of models (T4) works for others: a screen asks for a model, and the list
// gives it back. The route argument says what the list is for.
//
//   context().open({"T4", models->Ask(task, [this](const std::string& model) { ... }, weak_from_this())});
//
// One for each shell, made with the area.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "Sidecar/Areas/Bot/BotParts.h"

namespace urnw::sidecar::bot {

class ModelLink {
 public:
  // The argument for a list whose choice saves nothing and is `chosen`'s, on the UI
  // thread, unless what asked is gone by then. Going back chooses nothing. `task` is a
  // SidecarModelTask* value, "" for Chat; `pick` is the model it has now.
  std::string Ask(const std::string& task, std::function<void(const std::string& model)> chosen,
                  std::weak_ptr<void> alive, const std::string& pick = {}) {
    asks_ = {.id = asks_.id + 1, .chosen = std::move(chosen), .alive = std::move(alive)};
    return ArgumentOf({urnet::SidecarModelUseChoice, task, std::to_string(asks_.id), "", pick});
  }
  // For the model of a program, which the list saves itself.
  static std::string ForProgram(const std::string& task, const std::string& programId, const std::string& version,
                                const std::string& pick) {
    return ArgumentOf({urnet::SidecarModelUseProgram, task, programId, version, pick});
  }

  // The list chose for `ask`. An ask that another took the place of gets nothing.
  void Choose(const std::string& ask, const std::string& model) {
    if (ask != std::to_string(asks_.id)) return;
    const auto chosen = std::exchange(asks_.chosen, nullptr);
    if (chosen && !asks_.alive.expired() && !model.empty()) chosen(model);
  }

  // The type of task that the person's own list shows, which their next session is for.
  const std::string& task() const { return task_; }
  void SetTask(const std::string& task) {
    if (task == task_) return;
    task_ = task;
    if (onTask_) onTask_(task_);
  }
  void OnTask(std::function<void(const std::string& task)> onTask) { onTask_ = std::move(onTask); }

 private:
  struct Asked {
    int id = 0;
    std::function<void(const std::string& model)> chosen;
    std::weak_ptr<void> alive;
  };
  Asked asks_;
  std::string task_;
  std::function<void(const std::string& task)> onTask_;
};

}  // namespace urnw::sidecar::bot
