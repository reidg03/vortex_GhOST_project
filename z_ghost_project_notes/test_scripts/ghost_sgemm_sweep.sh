#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
REPO_ROOT="${VORTEX_HOME:-$(cd "$SCRIPT_DIR/../.." && pwd -P)}"
BUILD_DIR="${BUILD_DIR:-$REPO_ROOT/build}"

cd "$BUILD_DIR"

# Customize your sweep lists here:
MATRIX_SIZES=(64 128 256)
ISB_SIZES=(8 16 32)
ITAB_SIZES=(2 4 8)

CORES=1
WARPS=2
APP="sgemm"

TMP_LOG="$(mktemp)"
trap 'rm -f "$TMP_LOG"' EXIT

run_case() {
  local n="$1"
  local label="$2"
  local cfg="$3"
  local out_file
  out_file="$(mktemp)"

  set +e
  CONFIGS="$cfg" ./ci/blackbox.sh \
    --driver=simx --cores="$CORES" --warps="$WARPS" \
    --app="$APP" --args="-n${n}" --perf=1 >"$out_file" 2>&1
  local rc=$?
  set -e

  local status="PASSED"
  if [[ $rc -ne 0 ]] || grep -q "FAILED" "$out_file"; then
    status="FAILED"
  fi

  local perf_line instrs cycles ipc
  perf_line="$(grep -E 'PERF: instrs=.*cycles=' "$out_file" | tail -n 1 || true)"
  instrs="$(echo "$perf_line" | sed -nE 's/.*instrs=([0-9]+).*/\1/p')"
  cycles="$(echo "$perf_line" | sed -nE 's/.*cycles=([0-9]+).*/\1/p')"
  ipc="$(echo "$perf_line" | sed -nE 's/.*IPC=([0-9.]+).*/\1/p')"

  : "${instrs:=N/A}"
  : "${cycles:=N/A}"
  : "${ipc:=N/A}"

  printf "%s|%s|%s|%s|%s|%s\n" "$n" "$label" "$status" "$instrs" "$cycles" "$ipc" >> "$TMP_LOG"
  echo "[n=${n} | ${label}] -> ${status} (instrs=${instrs}, cycles=${cycles}, IPC=${ipc})" >&2
  rm -f "$out_file"
}

for n in "${MATRIX_SIZES[@]}"; do
  run_case "$n" "Baseline" ""

  for isb in "${ISB_SIZES[@]}"; do
    for itab in "${ITAB_SIZES[@]}"; do
      if (( itab > isb )); then
        continue
      fi
      cfg="-DSIMX_GHOST_ENABLE -DSIMX_GHOST_ISB_SIZE=${isb} -DSIMX_GHOST_ITAB_SIZE=${itab}"
      label="GhOST IsB=${isb}, ITab=${itab}"
      run_case "$n" "$label" "$cfg"
    done
  done
done

echo ""
echo "| Matrix (-n) | Config | Status | Instrs | Cycles | IPC | vs. Baseline |"
echo "|---:|---|---|---:|---:|---:|---:|"

for n in "${MATRIX_SIZES[@]}"; do
  base_cycles="$(awk -F'|' -v n="$n" '$1 == n && $2 == "Baseline" {print $5; exit}' "$TMP_LOG")"

  while IFS='|' read -r row_n label status instrs cycles ipc; do
    [[ "$row_n" == "$n" ]] || continue

    delta="—"
    if [[ "$label" != "Baseline" && "$status" == "PASSED" && "$cycles" != "N/A" && "$base_cycles" =~ ^[0-9]+$ && "$cycles" =~ ^[0-9]+$ ]]; then
      diff=$((cycles - base_cycles))
      if (( diff < 0 )); then
        delta="${diff} cycles"
      elif (( diff > 0 )); then
        delta="+${diff} cycles"
      else
        delta="0 cycles"
      fi
    fi

    printf "| %s | %s | %s | %s | %s | %s | %s |\n" \
      "$row_n" "$label" "$status" "$instrs" "$cycles" "$ipc" "$delta"
  done < "$TMP_LOG"
done