// How the Bot's other screens act on its run and on its agents' feed.
//
// The run (T1), which alone has the session: go on
// with another agent's, compact the one there is, start anew. The run is the section's
// first screen, so it is there before any of them; what is asked before it is made waits
// for it. One for each shell, made with the area.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "Sidecar/Areas/Bot/ModelLink.h"

namespace urnw::sidecar::bot {

class RunLink {
 public:
  // What the run does when it is asked.
  struct Acts {
    // goes on with this agent's session, one of this device
    std::function<void(const std::string& agentId)> select;
    std::function<void()> compact;
    std::function<void()> startNew;
    // asks for a task for the open session of another harness that a list of models
    // offered: a whole task goes there, so the offer chooses no model
    std::function<void(const std::string& offerId)> writeTask;
  };

  void Attach(Acts acts) {
    acts_ = std::move(acts);
    if (const auto waits = std::exchange(waits_, nullptr)) waits(acts_);
  }
  void Detach() { acts_ = {}; }

  void Select(const std::string& agentId) {
    Do([agentId](const Acts& acts) { acts.select(agentId); });
  }
  void Compact() {
    Do([](const Acts& acts) { acts.compact(); });
  }
  void StartNew() {
    Do([](const Acts& acts) { acts.startNew(); });
  }

  void WriteTask(const std::string& offerId) {
    Do([offerId](const Acts& acts) { acts.writeTask(offerId); });
  }

  // How the list of models (T4) gives one to whoever asks.
  const std::shared_ptr<ModelLink>& models() const { return models_; }

  // The agent whose session the run has, "" for none.
  const std::string& agentId() const { return agentId_; }
  void SetAgent(const std::string& agentId) { agentId_ = agentId; }

 private:
  void Do(std::function<void(const Acts&)> act) {
    if (acts_.select) {
      // its own copy: the run may go meanwhile
      const Acts acts = acts_;
      act(acts);
    } else {
      waits_ = std::move(act);
    }
  }

  Acts acts_;
  std::function<void(const Acts&)> waits_;
  std::string agentId_;
  const std::shared_ptr<ModelLink> models_ = std::make_shared<ModelLink>();
};

// Writes to one agent in the feed (T5), wherever that stands: beside, or opened over
// what asks for it.
class FeedLink {
 public:
  void Attach(std::function<void(const std::string& name)> message) {
    message_ = std::move(message);
    if (const std::string name = std::exchange(waits_, {}); !name.empty()) message_(name);
  }
  void Detach() { message_ = nullptr; }
  void Message(const std::string& name) {
    if (message_) {
      message_(name);
    } else {
      waits_ = name;
    }
  }

 private:
  std::function<void(const std::string& name)> message_;
  std::string waits_;
};

}  // namespace urnw::sidecar::bot
