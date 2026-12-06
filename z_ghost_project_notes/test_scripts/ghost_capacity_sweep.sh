#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
REPO_ROOT="${VORTEX_HOME:-$(cd "$SCRIPT_DIR/../.." && pwd -P)}"
BUILD_DIR="${BUILD_DIR:-$REPO_ROOT/build}"
ISB_SIZES=(4 8 16 32)
ITAB_SIZES=(1 2 4 8)
PRESSURE_LEVELS=(4 8 16)
MEMORY_LATENCY=160
TMP_FILES=()
trap 'rm -f "${TMP_FILES[@]}"' EXIT

cd "$BUILD_DIR"

run_case() {
  local label="$1"
  local cfg="$2"
  local args="$3"
  local out_file
  out_file="$(mktemp)"
  TMP_FILES+=("$out_file")

  set +e
  cfg="-DVX_CFG_PLATFORM_MEMORY_LATENCY=${MEMORY_LATENCY} ${cfg}"
  CONFIGS="$cfg" ./ci/blackbox.sh \
    --driver=simx --cores=1 --warps=2 \
    --app=ghost --args="--mode=capacity-pressure $args" --perf=1 >"$out_file" 2>&1
  local rc=$?
  set -e

  if [[ $rc -ne 0 ]] || ! grep -q "PASSED!" "$out_file"; then
    cat "$out_file" >&2
    return 1
  fi

  local perf_line instrs cycles ipc
  local capacity_stats max_occupancy max_ready max_itab
  perf_line="$(grep -E 'REGION: instrs=.*cycles=' "$out_file" | tail -n 1 || true)"
  instrs="$(echo "$perf_line" | sed -nE 's/.*instrs=([0-9]+).*/\1/p')"
  cycles="$(echo "$perf_line" | sed -nE 's/.*cycles=([0-9]+).*/\1/p')"
  ipc="$(echo "$perf_line" | sed -nE 's/.*IPC=([0-9.]+).*/\1/p')"
  if [[ -z "$instrs" || -z "$cycles" || -z "$ipc" ]]; then
    cat "$out_file" >&2
    echo "Missing REGION counters for $label" >&2
    return 1
  fi

  capacity_stats="$(awk '
    $1 == "[GHOST_DBG]" {
      occupancy = 0
      ready = 0
      chosen = 0
      for (i = 2; i <= NF; ++i) {
        split($i, field, "=")
        if (field[1] == "occupied") occupancy = field[2]
        if (field[1] == "ready") ready = field[2]
        if (field[1] == "chosen") chosen = field[2]
      }
      if (!seen || occupancy > max_occupancy) max_occupancy = occupancy
      if (!seen || ready > max_ready) max_ready = ready
      if (!seen || chosen > max_itab) max_itab = chosen
      seen = 1
    }
    END {
      if (seen) printf "%u|%u|%u", max_occupancy, max_ready, max_itab
      else printf "-|-|-"
    }
  ' "$out_file")"
  IFS='|' read -r max_occupancy max_ready max_itab <<< "$capacity_stats"

  printf "| %s | PASSED | %s | %s | %s | %s | %s | %s |\n" \
    "$label" "$instrs" "$cycles" "$ipc" "$max_occupancy" "$max_ready" "$max_itab"
}

echo "Synthetic sweep DRAM latency: ${MEMORY_LATENCY} cycles"
echo "| Configuration | Correctness | Region instructions | Region cycles | Region IPC | Max IsB occupancy | Max ready | Max ITab candidates |"
echo "|---|---:|---:|---:|---:|---:|---:|---:|"
for pressure in "${PRESSURE_LEVELS[@]}"; do
  run_case "Baseline pressure=${pressure}" "" "--pressure=${pressure}"
done
for isb in "${ISB_SIZES[@]}"; do
  for itab in "${ITAB_SIZES[@]}"; do
    if (( itab > isb )); then
      continue
    fi
    cfg="-DSIMX_GHOST_ENABLE -DSIMX_GHOST_ISB_SIZE=${isb} -DSIMX_GHOST_ITAB_SIZE=${itab}"
    for pressure in "${PRESSURE_LEVELS[@]}"; do
      run_case "IsB=${isb} ITab=${itab} pressure=${pressure}" \
        "$cfg" "--pressure=${pressure}"
    done
  done
done
