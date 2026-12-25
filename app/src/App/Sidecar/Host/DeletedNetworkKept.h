// The network whose sign-in ended here because its account or team was deleted. The app
// keeps it for its next starts, while nobody is signed in and this computer may still have
// something of it: the sidecar needs the id to look, and doesn't keep it itself. It is
// forgotten once that is erased.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string>

namespace urnw::sidecar {

struct DeletedNetwork {
  std::string id;
  // "" where the sign-in had none
  std::string name;
};

// The one that was kept last, with an empty id for none.
DeletedNetwork KeptDeletedNetwork();
void KeepDeletedNetwork(const DeletedNetwork& network);
void ForgetDeletedNetwork();

}  // namespace urnw::sidecar
