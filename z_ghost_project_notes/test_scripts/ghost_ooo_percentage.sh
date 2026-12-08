#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
REPO_ROOT="${VORTEX_HOME:-$(cd "$SCRIPT_DIR/../.." && pwd -P)}"
BUILD_DIR="${BUILD_DIR:-$REPO_ROOT/build}"
LOG_DIR="${LOG_DIR:-$BUILD_DIR/ghost_ooo_logs}"
CORES=1
WARPS=2
GHOST_CONFIGS="-DSIMX_GHOST_ENABLE -DSIMX_GHOST_ISB_SIZE=8 -DSIMX_GHOST_ITAB_SIZE=2"

cd "$BUILD_DIR"
mkdir -p "$LOG_DIR"

run_case() {
  local app="$1"
  local args="$2"
  local mode="$3"
  local cfg=""
  local log_file="$LOG_DIR/${app}_${mode}.log"
  local output_file
  output_file="$(mktemp)"

  if [[ "$mode" == "ghost" ]]; then
    cfg="$GHOST_CONFIGS"
  fi

  echo "Running $app ($mode); log: $log_file" >&2
  if ! CONFIGS="$cfg" ./ci/blackbox.sh \
      --driver=simx --cores="$CORES" --warps="$WARPS" \
      --app="$app" --args="$args" --debug=3 --log="$log_file" \
      >"$output_file" 2>&1; then
    cat "$output_file" >&2
    if [[ -f "$log_file" ]]; then
      tail -100 "$log_file" >&2
    fi
    rm -f "$output_file"
    return 1
  fi

  if ! grep -q "PASSED!" "$log_file"; then
    cat "$output_file" >&2
    tail -100 "$log_file" >&2
    rm -f "$output_file"
    echo "$app ($mode) did not report PASSED!" >&2
    return 1
  fi
  rm -f "$output_file"
}

echo "Counts the full SIMX run, including setup and exit events." >&2
echo "| Application | OoO issue events | Accepted GhOST issue events | OoO percentage |"
echo "|---|---:|---:|---:|"
for app in demo vecadd sgemm; do
  args=""
  if [[ "$app" == "sgemm" ]]; then
    args="-n64"
  fi
  run_case "$app" "$args" baseline
  run_case "$app" "$args" ghost
  python3 "$SCRIPT_DIR/ghost_ooo_percentage.py" \
    --app "$app" \
    --baseline "$LOG_DIR/${app}_baseline.log" \
    --ghost "$LOG_DIR/${app}_ghost.log"
done
