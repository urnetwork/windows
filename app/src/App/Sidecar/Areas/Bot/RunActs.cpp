// See RunActs.h.
//
// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Bot/RunActs.h"

#include <algorithm>
#include <utility>

#include "PageContext.h"
#include "Sidecar/Core/RunActWords.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/Parts.h"
#include "Sidecar/Shell/Words.h"

namespace urnw::sidecar::bot {

using pages::Loc;

namespace {

// a long message is still told from the others, and leaves room for them
constexpr int kMessageLines = 3;

bool Has(const std::vector<std::string>& ids, const std::string& id) {
  return !id.empty() && std::find(ids.begin(), ids.end(), id) != ids.end();
}

}  // namespace

const std::vector<std::string>& StoppingJobs(const RunActs& acts) {
  static const std::vector<std::string> kNone;
  return acts ? ValuesOf(acts->stopping_job_ids) : kNone;
}

bool IsStoppingJob(const RunActs& acts, const std::string& jobId) { return Has(StoppingJobs(acts), jobId); }

void AddQueued(std::vector<kit::Item>& items, const std::optional<urnet::SidecarQueuedMessageList>& queued,
               const RunActs& acts, std::function<void(const std::string& messageId)> takeBack) {
  kit::Group group;
  for (const urnet::SidecarQueuedMessage& message : ValuesOf(queued)) {
    kit::Row row{.key = "queued-" + message.id,
                 .title = NameText(message.text),
                 .titleLines = kMessageLines,
                 .supporting = Loc(QueuedHowKey(message.how))};
    if (message.can_take_back && takeBack) {
      row.end = acts && Has(ValuesOf(acts->taking_back_ids), message.id)
                    ? kit::End::Busy(Loc("run_act_take_back"))
                    : kit::End::Act({.label = Loc("run_act_take_back"),
                                     .run = [takeBack, id = message.id] { takeBack(id); }});
    }
    group.rows.push_back(std::move(row));
  }
  if (group.rows.empty()) return;
  items.push_back({.key = "queued-title", .part = kit::SectionTitle{Loc("run_act_queued")}});
  items.push_back({.key = "queued", .part = std::move(group)});
}

std::vector<std::string> QueuedEdition(const std::optional<urnet::SidecarQueuedMessageList>& queued) {
  std::vector<std::string> edition;
  for (const urnet::SidecarQueuedMessage& message : ValuesOf(queued)) {
    edition.push_back(message.id + "\n" + message.how + (message.can_take_back ? "\n1\n" : "\n0\n") + message.text);
  }
  return edition;
}

void AddRunActFailed(std::vector<kit::Item>& items, const RunActs& acts) {
  const char* key = acts ? RunActFailedKey(acts->failed, acts->failed_id) : nullptr;
  if (key) AddSaid(items, "act-failed", Loc(key), kit::Tone::Danger);
}

}  // namespace urnw::sidecar::bot
