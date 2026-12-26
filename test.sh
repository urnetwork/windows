#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
#
# Run host-portable Windows and Windows-build contract tests. Guest PowerShell
# helper tests remain owned by the ordinary/default Windows release build because
# their native process and path assertions require Windows.

set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="${URNETWORK_ROOT:-$(dirname "$here")}"
readonly root
network_test_gate="$root/tests/network-intensive-suite-lock.sh"
if [ ! -x "$network_test_gate" ]; then
  echo "Windows host test suite gate is missing or not executable: $network_test_gate" >&2
  exit 127
fi
offline_admission="${URNETWORK_WINDOWS_HOST_OFFLINE_ADMISSION:-}"
if [ -n "$offline_admission" ]; then
  if [ "$offline_admission" != windows-host-darwin-network-denied-v1 ] ||
     [ "$(uname -s)" != Darwin ] || [ "${GOPROXY:-}" != off ] ||
     [ "${GOSUMDB:-}" != off ] || [ "${GOVCS:-}" != '*:off' ] ||
     [ "${GOTOOLCHAIN:-}" != local ] || [ "${GOWORK:-}" != off ]; then
    echo 'Windows offline-host admission scope or offline dependency policy is invalid' >&2
    exit 70
  fi
  # The marker selects the lane; only actual parent+child OS denial admits it.
  python3 "$root/tests/windows-host-network-deny.py"
else
  if [ "${URNETWORK_NETWORK_TEST_LOCK_HELD:-}" != 1 ]; then
    exec "$network_test_gate" run-all run-all-windows-host -- \
      "$here/test.sh" "$@"
  fi
  if ! "$network_test_gate" --verify-held run-all; then
    echo "Windows host test suite inherited an invalid network-intensive lock" >&2
    exit 70
  fi
fi

# positive_count VALUE prints VALUE as a count above 0, read as Go reads
# GOMAXPROCS (decimal digits, leading zeros dropped), or fails.
positive_count() {
  case "$1" in
    '' | *[!0-9]*) return 1 ;;
  esac
  set -- "${1#"${1%%[!0]*}"}"
  [ -n "$1" ] || return 1
  printf '%s' "$1"
}

# The tests that build against the sdk's generated urnetwork_sdk.hpp read the
# sdk checkout beside this one (its committed cgo/include), and in strict mode
# a missing sdk input fails the test instead of skipping it. A caller's own
# URNETWORK_SDK_INCLUDE or URNETWORK_WINDOWS_TESTS_STRICT=0 still wins.
if [ -z "${URNETWORK_SDK_INCLUDE:-}" ] && [ -d "$root/sdk/cgo/include" ]; then
  export URNETWORK_SDK_INCLUDE="$root/sdk/cgo/include"
fi
export URNETWORK_WINDOWS_TESTS_STRICT="${URNETWORK_WINDOWS_TESTS_STRICT:-1}"

# The C++ specification and mutation census is two packages, ./tests, in three
# parts, and ./tests/sdkpresentation (below), in two; each part has its own
# alarm.
# Declare their aggregate budgets and one compiler slot per CPU the suite is
# granted: GOMAXPROCS when it is set (RUN-ALL sets it to the suite's share of
# the host), else the host's CPU count (nproc or getconf; Windows'
# NUMBER_OF_PROCESSORS), at least 1. Inherited -parallel=1 would serialize
# every C++ build. Caller flags still override both defaults.
compiler_slots="$(positive_count "${GOMAXPROCS:-}" ||
  positive_count "$(nproc 2>/dev/null)" ||
  positive_count "$(getconf _NPROCESSORS_ONLN 2>/dev/null)" ||
  positive_count "${NUMBER_OF_PROCESSORS:-}" ||
  printf 1)"
# Every go test here runs with -v so each skipped test is printed with its
# reason: RUN-ALL counts skips and fails a run on one its allowlist doesn't
# name (tests/run-all-skip-allowlist/windows.tsv). Without -v Go prints only
# failures, so the json.hpp skips went unseen.
#
# ./tests runs in three parts by test name: in one it took 1,715 of its alarm's
# 1,800 seconds at host load 32 to 53 with a GOMAXPROCS of 4, nearly all of it
# C++ compiles with every slot busy. The first runs the tests named from A to K,
# the second those from L to Si, and the last every other name. Each part names
# what it leaves out, so a caller's -run still selects.
(cd "$here" && go test -timeout 30m -parallel "$compiler_slots" -skip '^([^T]|Test([^A-K]|$))' -v "$@" ./tests)
(cd "$here" && go test -timeout 30m -parallel "$compiler_slots" -skip '^([^T]|Test([^L-S]|S[j-z]|$))' -v "$@" ./tests)
(cd "$here" && go test -timeout 30m -parallel "$compiler_slots" -skip '^Test([A-R]|S([^j-z]|$))' -v "$@" ./tests)
# the insufficient-balance acceptance driver (test-insufficient-balance-driver)
(cd "$here" && go test -v "$@" ./tests/insufficientbalance)
(cd "$root/build/all/windows" && go test -v "$@" ./...)

# The census's specs that build against the sdk's generated header or the
# committed nlohmann/json have their own package: they are half its compile
# time, and with them ./tests outran 30 minutes. They run in two parts by test
# name, A to O and every other name: in one they took 1,311 of their alarm's
# 2,100 seconds at host load 34 to 53 with a GOMAXPROCS of 4.
(cd "$here" && go test -timeout 35m -parallel "$compiler_slots" -skip '^([^T]|Test([^A-O]|$))' -v "$@" ./tests/sdkpresentation)
(cd "$here" && go test -timeout 35m -parallel "$compiler_slots" -skip '^Test[A-O]' -v "$@" ./tests/sdkpresentation)

# License drift: the Go modules and vendored libraries (sdk/licenses/extra.yml)
# the windows app ships must match sdk/license.yml, which the SDK embeds and the
# app's Settings -> Licenses page shows. It runs here, on the macOS build host,
# where run.sh runs this script with the sdk sibling checked out beside this
# repo and the SDK's Go module cache already warm. Not in app/build.ps1: the
# app build inside the Windows VM uses no Go (only build-sdk.ps1 does), and a
# drift found there would cost a VM boot, a sync and an SDK build first. -check
# compares entry identities (origin, name, version, apps), never the license
# texts, so it needs no network.
(cd "$here" && go -C "$root/sdk" run ./licenses -check windows)
