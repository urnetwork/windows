// How the page of a reviewer (T69) gives a template that is not installed yet the choice
// the person accepted: nothing is saved there, the choice goes into the template's plan.
//
//   context().open({"T69", reviewers->Ask([this](const std::string& model, const std::string& quote) { ... },
//                                         weak_from_this())});
//
// One for each shell, made with the area. UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "Sidecar/Areas/Bot/BotParts.h"

namespace urnw::sidecar::bot {

// The first of the argument's ids, where a template asks.
inline constexpr char kTemplateReviewer[] = "template";

class ReviewerLink {
 public:
  using Accepted = std::function<void(const std::string& model, const std::string& quote)>;

  // The argument for the page. Going back accepts nothing.
  std::string Ask(Accepted accepted, std::weak_ptr<void> alive) {
    ++id_;
    accepted_ = std::move(accepted);
    alive_ = std::move(alive);
    return ArgumentOf({kTemplateReviewer, std::to_string(id_)});
  }
  // The person accepted for `ask`. An ask that another took the place of gets nothing.
  void Accept(const std::string& ask, const std::string& model, const std::string& quote) {
    if (ask != std::to_string(id_)) return;
    const Accepted accepted = std::exchange(accepted_, nullptr);
    if (accepted && !alive_.expired()) accepted(model, quote);
  }

 private:
  int id_ = 0;
  Accepted accepted_;
  std::weak_ptr<void> alive_;
};

}  // namespace urnw::sidecar::bot
