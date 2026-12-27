// What the models' screens say (T4, T24, T47 to T49, T62): the words of the sdk's ids, and
// its prices, sizes and speeds as the person reads them. The catalog's own words, such as
// a plan's price, come as it wrote them.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "Sidecar/Areas/Bot/BotWords.h"

namespace urnw::sidecar::bot {

// Names in a sentence, one after the other: "Example Cloud, Sealed Models".
std::wstring NamesIn(const std::vector<hstring>& names);

// The types of task, in the order they show.
const std::vector<std::string>& ModelTasks();
hstring TaskWords(const std::string& task);
// What a type of task covers.
hstring TaskExample(const std::string& task);

hstring ModelGroupWords(const std::string& group);
// What the catalog calls each model of a row, a line each and whole; "" where the title
// says it.
hstring FullNamesWords(const std::optional<urnet::StringList>& names);
// Why a row is recommended, "" for one that isn't.
hstring ModelWhyWords(const std::string& whyId);
// Why a change wasn't made.
hstring ModelErrorWords(const std::string& act, const std::string& errorId);
hstring ModelSessionWords(const urnet::SidecarModelSession& session);

// "20×", with "projected" while no test measured it, or why there is no number.
hstring ModelTagWords(const std::optional<urnet::SidecarModelTag>& tag);
// "Local · free", the prices of a million tokens, or the catalog's words for a plan or a pair.
hstring ModelPriceWords(const urnet::SidecarModelRow& row);
hstring ModelSellersWords(const urnet::SidecarModelSellers& sellers);
// What a search costs, which is written as an exact decimal number; none for not known.
std::optional<int64_t> NanoUsdOf(const std::string& usd);
// Its company, label, harness and what it is told, whole. Its name is its row's title.
hstring ModelMemberWords(const urnet::SidecarModelMember& member);
// "US$0.04 per finished task · 83% success · 12 min".
hstring ModelFiguresWords(const urnet::SidecarModelFigures& figures);
// A day the catalog writes as 2027-01-04, in the person's language; as it is where it is
// no day.
hstring ModelDayText(const std::string& day);

// "81.25%": the part of a model's input that came from its cache, by its ten-thousandths.
hstring ShareOfBasisPoints(int64_t basisPoints);

// The file of a model of this device: its size, the memory it needs, and its speed.
hstring ModelFileWords(const urnet::SidecarModelLocal& file);
hstring ModelFileErrorWords(const std::string& errorId);

// Why no model runs on this computer (SidecarModelPickerSnapshot::local_none_id), "" where
// one can.
hstring LocalNoneWords(const std::string& noneId);
// Why a person has no model, which is a state and no error.
hstring NoModelWords(const std::string& whyId);
// One way to a model, by its words and the file that it takes; what it does is the page's.
// None for a way that this app doesn't know.
std::optional<kit::Row> NoModelWayRow(const urnet::SidecarNoModelWay& way);

// A way the calls leave, what the company sees then, and why it can't be chosen.
hstring WayWords(const std::string& kind, const std::string& target);
hstring WaySeesWords(const std::string& kind);
hstring WayRefusalWords(const urnet::SidecarModelExitRow& way);

// Who web searches go to, as one of the choices: a company's own name, or "Automatic".
hstring SearchEngineName(const urnet::SidecarModelSearchEngineRow& engine);
// What the choice at `at` means and costs, or why it can't be made.
hstring SearchEngineNote(const std::vector<urnet::SidecarModelSearchEngineRow>& engines, size_t at);
// That a search was sent to one company and `next` answered it: the first may have read it.
hstring SearchPassedWords(const urnet::SidecarThreadSearchPassed& passed, const std::string& next);

// Where models may run.
hstring ResidencyRuleWords(const std::string& rule);
hstring PlaceName(const std::string& place);
// "Allow · Germany, France", or the rule alone.
hstring ResidencyWords(const urnet::SidecarModelResidency& residency);

}  // namespace urnw::sidecar::bot
