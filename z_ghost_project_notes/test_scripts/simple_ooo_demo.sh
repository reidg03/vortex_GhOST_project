#!/usr/bin/env bash

# run simple-ooo kernel
# print trace and tag OoO instrs
# (tag is a bit misleading, it only indicates that the instruction was issued out-of-order relative to the previous instruction in the same warp)
# WILL PRINT SETUP AND EXIT INSTRS TOO

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd -P)"
BUILD_DIR="${BUILD_DIR:-$REPO_ROOT/build}"

cd "$BUILD_DIR"


CONFIGS="-DSIMX_GHOST_ENABLE -DSIMX_GHOST_ISB_SIZE=16 -DSIMX_GHOST_ITAB_SIZE=4" \
  ./ci/blackbox.sh --driver=simx --cores=1 --warps=2 --app=ghost --args="--mode=simple-ooo" --debug=3

grep -E "DEBUG Instr:|pipeline issue:" "$BUILD_DIR/run.log" | awk '
/^DEBUG Instr:/ {
  if (match($0, /^DEBUG Instr: (.*) \(#([0-9]+)\)/, m)) {
    instr[m[2]] = m[1];
  }
}
/pipeline issue:/ {
  match($0, /TRACE[[:space:]]+([0-9]+):.*wid=([0-9]+).*PC=(0x[0-9a-fA-F]+).*\(#([0-9]+)\)/, p);
  cyc = p[1];
  wid = p[2];
  pc  = p[3];
  u   = p[4] + 0;
  ooo = (wid in max_u && u < max_u[wid]) ? " [OoO]" : "";
  if (!(wid in max_u) || u > max_u[wid]) max_u[wid] = u;
  printf "%s cyc=%-4s wid=%s #%-3d %-8s %-32s\n", ooo, cyc, wid, u, pc, instr[u];
}'
grep -E "PERF|PASSED|FAILED" "$BUILD_DIR/run.log"