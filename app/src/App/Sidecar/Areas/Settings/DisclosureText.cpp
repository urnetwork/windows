// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Areas/Settings/DisclosureText.h"

#include "PageContext.h"
#include "Sidecar/Shell/ControllerScreen.h"
#include "Sidecar/Shell/TextCard.h"

namespace urnw::sidecar {

using kit::hstring;
using pages::Loc;

namespace {

void AddLines(std::vector<kit::Item>& items, const char* part, const std::vector<std::string>& texts) {
  std::vector<hstring> lines;
  for (const std::string& text : texts) {
    if (!text.empty()) lines.push_back(winrt::to_hstring(text));
  }
  if (!lines.empty()) items.push_back(TextCard(part, std::move(lines)));
}

}  // namespace

void AddDisclosure(std::vector<kit::Item>& items, const urnet::SidecarDisclosureText& text) {
  AddLines(items, "disclosure", {text.summary, text.label_text, text.asks_text});
  if (!ValuesOf(text.exposed).empty()) {
    items.push_back({.key = "exposed-title", .part = kit::SectionTitle{Loc("bot_run_exposed")}});
    AddLines(items, "exposed", *text.exposed);
  }
  if (!ValuesOf(text.private_).empty()) {
    items.push_back({.key = "private-title", .part = kit::SectionTitle{Loc("bot_run_private")}});
    AddLines(items, "private", *text.private_);
  }
  // the id of the yes for a service that may not get what a session read names nothing a
  // person knows
  const hstring named = text.id.starts_with("limited:")
                            ? hstring{}
                            : Say("support_notice_version", InSentence(text.id), text.text_version);
  items.push_back(
      {.key = "edition",
       .part = kit::Note{FactsLine(
           {named, Say("settings_auto_approval_revision", InSentence(text.locale), text.text_revision)})}});
}

std::string DisclosureKey(const urnet::SidecarDisclosureText& text) {
  return text.id + "\n" + std::to_string(text.text_version) + "\n" + std::to_string(text.text_revision) + "\n" +
         text.locale;
}

urnet::SidecarDisclosureText SampleDisclosure() {
  urnet::SidecarDisclosureText text;
  text.version = 1;
  text.id = "web-search";
  text.text_version = 3;
  text.text_revision = 1;
  text.locale = "en";
  text.label_text = "Web search";
  text.summary = "When an agent searches the web, the search provider sees the words it searches for.";
  text.exposed = urnet::StringList{"The words of each search, which can hold parts of what you are working on.",
                                   "The time of each search and the address it comes from."};
  text.private_ = urnet::StringList{"Your name, your network and your conversations."};
  text.asks = true;
  text.asks_text = "An agent searches only after you agree to this.";
  return text;
}

}  // namespace urnw::sidecar
