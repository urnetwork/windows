// Why a repository gets no plan of a template (the sdk's SidecarTemplateRepository* ids), as
// keys of the words, with how many names the words have a place for: a connection's, an
// enclave's or the repository's, and with two the other connection's.
//
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <string_view>

namespace urnw::sidecar {

struct RepositoryProblemWords {
  // null for an id of a later sdk
  const char* key = nullptr;
  int names = 0;
};

inline RepositoryProblemWords RepositoryProblemWordsOf(std::string_view id) {
  if (id == "connect") return {"templates_repository_connect"};
  if (id == "two_connections") return {"templates_repository_two_connections", 2};
  if (id == "models") return {"templates_repository_models", 1};
  if (id == "write") return {"templates_repository_write", 1};
  if (id == "read") return {"templates_repository_read", 1};
  if (id == "host") return {"templates_repository_host"};
  if (id == "renamed") return {"templates_repository_renamed", 1};
  if (id == "enclave") return {"templates_repository_enclave", 1};
  if (id == "empty") return {"templates_repository_empty"};
  if (id == "large") return {"templates_repository_large"};
  if (id == "name") return {"templates_repository_name"};
  if (id == "browser") return {"templates_repository_browser"};
  return {};
}

}  // namespace urnw::sidecar
