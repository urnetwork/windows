#!/usr/bin/env bash
# Exercise the actual suite script with an offline Go recorder. No Go tool,
# C++ compiler, network gate or repository source is executed by these controls.
set -euo pipefail

case_name="${1:?control name required}"
suite="${2:?suite script required}"
work="${3:?isolated work directory required}"
mkdir -p "$work/bin" "$work/root/windows/tests/insufficientbalance" "$work/root/build/all/windows" "$work/root/sdk" "$work/root/tests"
cp "$suite" "$work/root/windows/test.sh"
chmod +x "$work/root/windows/test.sh"
cat > "$work/root/tests/network-intensive-suite-lock.sh" <<'SH'
#!/usr/bin/env bash
[[ "$#" == 2 && "$1" == --verify-held && "$2" == run-all ]]
SH
cat > "$work/bin/go" <<'SH'
#!/usr/bin/env bash
set -euo pipefail
printf '%s\n' BEGIN "$@" END >> "$WINDOWS_SUITE_CONTROL_RECORD"
if [[ "${WINDOWS_SUITE_CONTROL_FAIL_FIRST:-}" == 1 ]]; then
  exit 42
fi
SH
# The CPU count the suite may read: getconf and nproc print
# WINDOWS_SUITE_CONTROL_CPUS, and fail like an absent tool when it is empty.
for tool in getconf nproc; do
  cat > "$work/bin/$tool" <<'SH'
#!/usr/bin/env bash
[[ -n "${WINDOWS_SUITE_CONTROL_CPUS:-}" ]] || exit 1
printf '%s\n' "$WINDOWS_SUITE_CONTROL_CPUS"
SH
done
chmod +x "$work/bin/go" "$work/bin/getconf" "$work/bin/nproc" "$work/root/tests/network-intensive-suite-lock.sh"
export PATH="$work/bin:$PATH"
export URNETWORK_ROOT="$work/root"
export URNETWORK_NETWORK_TEST_LOCK_HELD=1
unset URNETWORK_WINDOWS_HOST_OFFLINE_ADMISSION
export WINDOWS_SUITE_CONTROL_RECORD="$work/argv"
export GOFLAGS='-mod=readonly -p=2 -parallel=1 -count=1'

# run_suite GOMAXPROCS CPUS NUMBER_OF_PROCESSORS ARGS...: one run of the suite
# script, "-" leaving that variable unset, recorded afresh
run_suite() {
  local gomaxprocs="$1" cpus="$2" processors="$3"
  shift 3
  : > "$work/argv"
  (
    unset GOMAXPROCS NUMBER_OF_PROCESSORS WINDOWS_SUITE_CONTROL_CPUS
    [[ "$gomaxprocs" == - ]] || export GOMAXPROCS="$gomaxprocs"
    [[ "$cpus" == - ]] || export WINDOWS_SUITE_CONTROL_CPUS="$cpus"
    [[ "$processors" == - ]] || export NUMBER_OF_PROCESSORS="$processors"
    "$work/root/windows/test.sh" "$@"
  )
}

# Resolve repeated Go flags in their real order: GOFLAGS first, explicit argv
# second. Records 1 to 3 are the parts of the Windows mutation package and
# records 6 and 7 those of its sdk-header package; all eight suite commands
# must still be dispatched, in order.
record_flags() {
  local record="$1" args=() n=0 arg next=''
  parallel=1 timeout=''
  while IFS= read -r arg; do
    if [[ "$arg" == BEGIN ]]; then n=$((n + 1)); continue; fi
    [[ "$arg" == END ]] && { [[ "$n" == "$record" ]] && break; continue; }
    [[ "$n" == "$record" ]] && args+=("$arg")
  done < "$work/argv"
  for arg in "${args[@]}"; do
    if [[ -n "$next" ]]; then
      case "$next" in parallel) parallel="$arg" ;; timeout) timeout="$arg" ;; esac
      next=''; continue
    fi
    case "$arg" in
      -parallel) next=parallel ;;
      -parallel=*) parallel="${arg#*=}" ;;
      -timeout) next=timeout ;;
      -timeout=*) timeout="${arg#*=}" ;;
    esac
  done
}

require_first_command() {
  local label="$1" wanted_parallel="$2" wanted_timeout="$3" wanted_sdk_timeout="$4"
  local parallel timeout part
  for part in 1 2 3; do
    record_flags "$part"
    if [[ "$parallel" != "$wanted_parallel" ]]; then
      echo "WINDOWS_COMPILER_DEFAULT_SERIALIZED: $label part $part got=$parallel want=$wanted_parallel" >&2; exit 1
    fi
    if [[ "$timeout" != "$wanted_timeout" ]]; then
      echo "WINDOWS_COMPILER_BUDGET_CHANGED: $label part $part got=$timeout want=$wanted_timeout" >&2; exit 1
    fi
  done
  local first_timeout="$timeout"
  for part in 1 2; do
    record_flags "$((part + 5))"
    if [[ "$parallel" != "$wanted_parallel" ]]; then
      echo "WINDOWS_COMPILER_DEFAULT_SERIALIZED: $label sdkpresentation part $part got=$parallel want=$wanted_parallel" >&2; exit 1
    fi
    if [[ "$timeout" != "$wanted_sdk_timeout" ]]; then
      echo "WINDOWS_COMPILER_BUDGET_CHANGED: $label sdkpresentation part $part got=$timeout want=$wanted_sdk_timeout" >&2; exit 1
    fi
  done
  [[ "$(awk '$0 == "BEGIN" { n++ } END { print n+0 }' "$work/argv")" == 8 ]]
  awk '
    $0 == "BEGIN" { n++; next }
    $0 == "./tests" && n <= 3 { parts++ }
    $0 == "./tests/insufficientbalance" && n == 4 { balance=1 }
    $0 == "./..." && n == 5 { build=1 }
    $0 == "./tests/sdkpresentation" && (n == 6 || n == 7) { sdk_parts++ }
    $0 == "-check" && n == 8 { licenses=1 }
    END { exit !(parts == 3 && balance && build && sdk_parts == 2 && licenses) }
  ' "$work/argv"
  echo "WINDOWS_COMPILER_BUDGET_CONTROL: case=$case_name $label parallel=$parallel timeout=$first_timeout sdkpresentation_timeout=$timeout commands=8"
}

case "$case_name" in
  inherited-default)
    # one compiler slot per CPU granted: GOMAXPROCS when it is a positive
    # count, else the CPU count (getconf or nproc, or Windows'
    # NUMBER_OF_PROCESSORS), else 1
    run_suite 3 5 -
    require_first_command gomaxprocs=3 3 30m 35m
    run_suite 7 5 -
    require_first_command gomaxprocs=7 7 30m 35m
    run_suite - 5 -
    require_first_command gomaxprocs-unset 5 30m 35m
    run_suite 0 5 -
    require_first_command gomaxprocs=0 5 30m 35m
    run_suite two 5 -
    require_first_command gomaxprocs=two 5 30m 35m
    run_suite 007 5 -
    require_first_command gomaxprocs=007 7 30m 35m
    run_suite - two 6
    require_first_command cpu-count=two 6 30m 35m
    run_suite - - 6
    require_first_command number-of-processors 6 30m 35m
    run_suite - - -
    require_first_command no-cpu-count 1 30m 35m
    ;;
  caller-overrides)
    run_suite 3 5 - -parallel=1 -timeout=7m
    require_first_command gomaxprocs=3 1 7m 7m
    ;;
  first-command-failure)
    export WINDOWS_SUITE_CONTROL_FAIL_FIRST=1
    if run_suite 3 5 -; then
      echo 'WINDOWS_SUITE_FAILURE_IGNORED' >&2; exit 1
    else
      status=$?
    fi
    [[ "$status" == 42 && "$(awk '$0 == "BEGIN" { n++ } END { print n+0 }' "$work/argv")" == 1 ]]
    echo 'WINDOWS_SUITE_FAIL_FAST_PRESERVED'; exit 0 ;;
  *) echo "unknown control: $case_name" >&2; exit 2 ;;
esac
