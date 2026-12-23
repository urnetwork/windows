// SPDX-License-Identifier: MPL-2.0
#include "pch.h"

#include "Sidecar/Shell/Areas.h"

#include "Sidecar/Shell/AccountList.h"

namespace urnw::sidecar {

Areas MakeAreas() {
  Areas areas;
  areas.AddScreen("A1", [](const ScreenContext& context) { return std::make_shared<AccountList>(context); });
  AddBurner(areas);
  AddBot(areas);
  AddSupport(areas);
  AddAccount(areas);
  AddStorage(areas);
  AddSettings(areas);
  AddPreviews(areas);
  return areas;
}

}  // namespace urnw::sidecar
