// The form of an SSH key (DESIGN-UI.md T80): this device makes one, or the person brings
// their own, as a file or as copied text.
//
// A private key is never drawn: the form says what was picked by its name. Its bytes and
// the passphrase stand here and nowhere else, for another try after a wrong passphrase,
// and are overwritten with the form, or once another key is picked. Nothing looks for a
// key: a file is read once the person chose it, and copied text at the press of Paste.
//
// UI thread only.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Sidecar/Areas/Bot/BotParts.h"
#include "Sidecar/Areas/Settings/SecretField.h"
#include "Sidecar/Kit/Kit.h"
#include "urnetwork_sdk.hpp"

namespace urnw::sidecar::bot {

class GitKeyForm : private Lives {
 public:
  struct Calls {
    std::function<void(std::function<void(const urnet::SidecarGitViewController&)>)> act;
    // it is to be drawn again
    std::function<void()> changed;
  };

  // `replaces` is the key whose place the new one takes, "" for a further one, and `name`
  // what that is called.
  GitKeyForm(Calls calls, std::string replaces, std::string name);

  // `before` says what the key is for, "" where the title does.
  void AddTo(std::vector<kit::Item>& items, const urnet::SidecarGitSnapshot& now, const kit::hstring& before);
  kit::Action SendAction(const urnet::SidecarGitSnapshot& now);
  // Overwrites the key and the passphrase.
  void Clear();

 private:
  bool CanSend() const { return !brings_ || key_ != nullptr; }
  void Send();
  void Brings(bool brings);
  // Null for what can't be a key.
  void Take(settings::SecretPtr key, std::string name);
  void ChooseFile();
  void Paste();

  const Calls calls_;
  const std::string replaces_;
  std::string name_;
  bool brings_ = false;
  settings::SecretPtr key_;
  // the file's name, or "Copied text"
  std::string keyName_;
  bool unreadable_ = false;
  std::unique_ptr<settings::SecretField> passphrase_;
};

}  // namespace urnw::sidecar::bot
