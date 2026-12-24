// Whether two reads of the providers' identities are the same identities
// (App/ProviderIdentityRow.h), as a C++ spec. The device collects them from a
// map, so each read of the same ones comes in another order; compared in order,
// the provider locations sheet was drawn again at almost every read (owner,
// 2026-12-18: the comparison is independent of order).
//
//   c++ -std=c++20 -Wall -Wextra -Werror -I ../src/App provider-identity-tests.cpp -o /tmp/provider-identity-tests && /tmp/provider-identity-tests
//
// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "ProviderIdentityRow.h"

namespace {

int failures = 0;
void Expect(bool ok, char const* what) {
  if (ok) return;
  ++failures;
  std::printf("FAIL: %s\n", what);
}

urnw::ProviderIdentityRow Row(std::string const& id) {
  urnw::ProviderIdentityRow row;
  row.clientId = "client-" + id;
  row.hash = "hash-" + id;
  return row;
}

}  // namespace

int main() {
  using Rows = std::vector<urnw::ProviderIdentityRow>;
  Rows rows = {Row("a"), Row("b"), Row("c"), Row("d")};
  const Rows shown = rows;
  int draws = 0;
  do {
    if (!urnw::SameProviderIdentityRows(rows, shown)) ++draws;
  } while (std::next_permutation(rows.begin(), rows.end(),
                                 [](auto const& x, auto const& y) { return x.clientId < y.clientId; }));
  std::printf("%d of 24 reads of the same identities drawn again\n", draws);
  Expect(draws == 0, "the same identities in another order are a change");

  // what is a change stays one, in any order
  const Rows three = {Row("a"), Row("b"), Row("c")};
  Expect(!urnw::SameProviderIdentityRows({Row("d"), Row("c"), Row("b"), Row("a")}, three),
         "a session that verified is not a change");
  Expect(!urnw::SameProviderIdentityRows({Row("c"), Row("a")}, three),
         "a session that ended is not a change");
  Rows rekeyed = {Row("c"), Row("b"), Row("a")};
  rekeyed[1].hash = "hash-new";
  Expect(!urnw::SameProviderIdentityRows(rekeyed, three), "another key is not a change");
  Rows rendered = {Row("c"), Row("b"), Row("a")};
  rendered[0].badgeIdenticonPng = {1};
  Expect(!urnw::SameProviderIdentityRows(rendered, three), "a badge raster that landed is not a change");
  Expect(!urnw::SameProviderIdentityRows({Row("a"), Row("a"), Row("b")}, three) &&
             !urnw::SameProviderIdentityRows(three, {Row("a"), Row("a"), Row("b")}),
         "one identity twice is taken for two");
  Expect(urnw::SameProviderIdentityRows({}, {}), "no identities differ from none");
  std::printf("%s\n", failures == 0 ? "ok" : "failed");
  return failures == 0 ? 0 : 1;
}
