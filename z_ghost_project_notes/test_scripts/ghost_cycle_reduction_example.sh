#!/bin/bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
REPO_ROOT="${VORTEX_HOME:-$(cd "$SCRIPT_DIR/../.." && pwd -P)}"
BUILD_DIR="${BUILD_DIR:-$REPO_ROOT/build}"

cd "$BUILD_DIR"

run_case() {
  local label="$1"
  local cfg="$2"
  local out_file rc perf_line instrs cycles ipc
  out_file="$(mktemp)"

  if CONFIGS="$cfg" ./ci/blackbox.sh \
    --driver=simx --cores=1 --warps=2 --app=sgemm --args="-n256" --perf=1 \
    >"$out_file" 2>&1; then
    rc=0
  else
    rc=$?
  fi

  perf_line="$(grep -E 'PERF: instrs=.*cycles=' "$out_file" | tail -n 1 || true)"
  instrs="$(sed -nE 's/.*instrs=([0-9]+).*/\1/p' <<< "$perf_line")"
  cycles="$(sed -nE 's/.*cycles=([0-9]+).*/\1/p' <<< "$perf_line")"
  ipc="$(sed -nE 's/.*IPC=([0-9.]+).*/\1/p' <<< "$perf_line")"

  if (( rc != 0 )) || ! grep -q 'PASSED!' "$out_file" ||
     [[ -z "$instrs" || -z "$cycles" || -z "$ipc" ]]; then
    cat "$out_file" >&2
    rm -f "$out_file"
    echo "Failed to collect successful PERF results for $label" >&2
    return 1
  fi

  printf "| %s | PASSED | %s | %s | %s |\n" \
    "$label" "$instrs" "$cycles" "$ipc"
  rm -f "$out_file"
}

echo "| Configuration | Correctness | Instructions | Cycles | IPC |"
echo "|---|---:|---:|---:|---:|"
run_case "Baseline" ""
run_case "GhOST IsB=16, ITab=4" \
  "-DSIMX_GHOST_ENABLE -DSIMX_GHOST_ISB_SIZE=16 -DSIMX_GHOST_ITAB_SIZE=4"
run_case "GhOST Forced In-Order" \
  "-DSIMX_GHOST_ENABLE -DSIMX_GHOST_FORCE_INORDER -DSIMX_GHOST_ISB_SIZE=16 -DSIMX_GHOST_ITAB_SIZE=4"