#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
REPO_ROOT="${VORTEX_HOME:-$(cd "$SCRIPT_DIR/../.." && pwd -P)}"
BUILD_DIR="${BUILD_DIR:-$REPO_ROOT/build}"
TMP_FILES=()
trap 'rm -f "${TMP_FILES[@]}"' EXIT

cd "$BUILD_DIR"

run_case() {
  local label="$1"
  local cfg="$2"
  local out_file
  out_file="$(mktemp)"
  TMP_FILES+=("$out_file")

  set +e
  CONFIGS="$cfg" ./ci/blackbox.sh \
    --driver=simx --cores=1 --warps=2 \
    --app=ghost --args="--mode=simple-ooo" --perf=1 >"$out_file" 2>&1
  local rc=$?
  set -e

  if [[ $rc -ne 0 ]] || ! grep -q "PASSED!" "$out_file"; then
    cat "$out_file" >&2
    return 1
  fi

  local perf_line instrs cycles ipc
  local capacity_stats max_occupancy max_ready
  perf_line="$(grep -E 'PERF: instrs=.*cycles=' "$out_file" | tail -n 1 || true)"
  instrs="$(echo "$perf_line" | sed -nE 's/.*instrs=([0-9]+).*/\1/p')"
  cycles="$(echo "$perf_line" | sed -nE 's/.*cycles=([0-9]+).*/\1/p')"
  ipc="$(echo "$perf_line" | sed -nE 's/.*IPC=([0-9.]+).*/\1/p')"
  if [[ -z "$instrs" || -z "$cycles" || -z "$ipc" ]]; then
    cat "$out_file" >&2
    echo "Missing PERF counters for $label" >&2
    return 1
  fi

  capacity_stats="$(awk '
    $1 == "[GHOST_DBG]" {
      occupancy = 0
      ready = 0
      for (i = 2; i <= NF; ++i) {
        split($i, field, "=")
        if (field[1] == "occupied") occupancy = field[2]
        if (field[1] == "ready") ready = field[2]
      }
      if (!seen || occupancy > max_occupancy) max_occupancy = occupancy
      if (!seen || ready > max_ready) max_ready = ready
      seen = 1
    }
    END {
      if (seen) printf "%u|%u", max_occupancy, max_ready
      else printf "-|-"
    }
  ' "$out_file")"
  max_occupancy="${capacity_stats%%|*}"
  max_ready="${capacity_stats#*|}"

  printf "| %s | PASSED | %s | %s | %s | %s | %s |\n" \
    "$label" "$instrs" "$cycles" "$ipc" "$max_occupancy" "$max_ready"
}

echo "| Configuration | Correctness | Instructions | Cycles | IPC | Max IsB occupancy | Max ready |"
echo "|---|---:|---:|---:|---:|---:|---:|"
run_case "Baseline" ""
run_case "GhOST IsB=8 ITab=2" \
  "-DSIMX_GHOST_ENABLE -DSIMX_GHOST_ISB_SIZE=8 -DSIMX_GHOST_ITAB_SIZE=2"
