import test from "node:test";
import assert from "node:assert/strict";

import { localNetworkRows } from "./local-network-rows.mjs";

const answer = (rows) => JSON.stringify({ rows });
const healthy = [
  { case: "lan-reachable", status: "PASS", detail: "passed: the IPv4 lan peer answers" },
  { case: "lan-discovery", status: "SKIP", detail: "skipped: capability: no multicast\tpeer | passed: queries leave" },
  { case: "lan-blocked", status: "PASS", detail: "passed: the router's DNS is blocked" },
];

test("three checks become three matrix rows with one-line details", () => {
  assert.equal(
    localNetworkRows(answer(healthy)),
    "windows\tlan-reachable\tPASS\tpassed: the IPv4 lan peer answers\n" +
      "windows\tlan-discovery\tSKIP\tskipped: capability: no multicast peer | passed: queries leave\n" +
      "windows\tlan-blocked\tPASS\tpassed: the router's DNS is blocked\n",
  );
});

test("a missing, repeated, unknown or reasonless row is refused", () => {
  for (const rows of [
    healthy.slice(0, 2),
    [healthy[0], healthy[0], healthy[2]],
    [healthy[0], healthy[1], { case: "lan-other", status: "PASS", detail: "x" }],
    [healthy[0], { ...healthy[1], detail: "skipped: no reason" }, healthy[2]],
    [healthy[0], healthy[1], { ...healthy[2], status: "PASSED" }],
    [healthy[0], healthy[1], { ...healthy[2], detail: " " }],
  ]) {
    assert.throws(() => localNetworkRows(answer(rows)));
  }
  assert.throws(() => localNetworkRows("not json"));
  assert.throws(() => localNetworkRows(JSON.stringify({})));
});
