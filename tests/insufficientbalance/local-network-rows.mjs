#!/usr/bin/env node
// SPDX-License-Identifier: MPL-2.0
//
// Turns the driver's `local-network` answer (local_network.go
// localNetworkResult) into the root matrix's rows, `windows<TAB>case<TAB>
// PASS|FAIL|SKIP<TAB>detail`: exactly the three checks, once each, each with a
// one-line detail. Anything else exits 1 and writes nothing.
import fs from "node:fs";
import { pathToFileURL } from "node:url";

export const LOCAL_NETWORK_CASES = ["lan-reachable", "lan-discovery", "lan-blocked"];

export function localNetworkRows(text) {
  const result = JSON.parse(text);
  const rows = Array.isArray(result?.rows) ? result.rows : null;
  if (!rows || rows.length !== LOCAL_NETWORK_CASES.length) {
    throw new Error("the answer does not hold one row per check");
  }
  const seen = new Set();
  return rows.map((row) => {
    if (!LOCAL_NETWORK_CASES.includes(row?.case) || seen.has(row.case)) {
      throw new Error("an unknown or repeated check");
    }
    seen.add(row.case);
    if (!["PASS", "FAIL", "SKIP"].includes(row.status)) throw new Error("an unknown status");
    const detail = String(row.detail ?? "").replace(/[\t\r\n]+/g, " ").trim();
    if (!detail) throw new Error("a row without a detail");
    if (row.status === "SKIP" && !detail.includes("capability: ")) {
      throw new Error("a skip without its capability reason");
    }
    return `windows\t${row.case}\t${row.status}\t${detail}\n`;
  }).join("");
}

if (import.meta.url === pathToFileURL(process.argv[1]).href) {
  try {
    process.stdout.write(localNetworkRows(fs.readFileSync(process.argv[2], "utf8")));
  } catch (error) {
    process.stderr.write(`local network rows: ${error.message}\n`);
    process.exit(1);
  }
}
