#!/usr/bin/env bash
# Chunked M3 suite runner: a fresh VM per chunk bounds wedge blast radius
# (the full run deadlocks the guest; see results/hurd-vm-wedge-forensics-*.md).
#   scripts/suite-chunks.sh [chunk-size] [start-chunk]
# Resumable: results land in results/suite-hurd.vm-smp-chunks.tap; the chunk
# number that wedged (rc=124) is the triage pointer.
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
VM="$ROOT/scripts/vm.sh"
BASE_IMG="${BASE_IMG:-/home/tony/dev/irc/hurdkit/img/hurd.vm.qcow2}"
export BASE_IMG
CPU_NUM="${CPU_NUM:-2}"
export CPU_NUM
NODE_BIN="$ROOT/build/v26.15.1/out/Release/node"
NCHUNKS=${1:-10}   # number of interleaved groups (test.py -r i,m semantics)
# Platform skip list (substring patterns; see tests/hurd-skips.txt for reasons)
SKIP_PATTERNS=$(grep -vE '^\s*(#|$)' "$ROOT/tests/hurd-skips.txt" 2>/dev/null | tr '\n' ',' | sed 's/,$//')
SKIP_ARGS=""
[ -n "$SKIP_PATTERNS" ] && SKIP_ARGS="--skip-tests $SKIP_PATTERNS"
START=${2:-0}
OUT="$ROOT/results/suite-hurd.vm-smp-chunks.tap"
LOG=/tmp/opencode/node-hurd/logs/suite-chunks.log
mkdir -p "$ROOT/results" "$(dirname "$LOG")"
[ "$START" = 0 ] && : > "$OUT" || true

for ((i=START; i<NCHUNKS; i++)); do
  echo "=== chunk $i/$((NCHUNKS-1)) (-r group $i of $NCHUNKS) start $(date -Is)" | tee -a "$LOG"
  "$VM" down >/dev/null 2>&1
  if ! "$VM" up >/dev/null 2>&1; then echo "chunk $i: BOOT FAILED" | tee -a "$LOG"; continue; fi
  "$VM" run 'mkdir -p /opt/node/bin /opt/node/tests /opt/node/out/Release' >/dev/null 2>&1
  "$VM" put "$NODE_BIN" /opt/node/bin/node >/dev/null 2>&1 || { echo "chunk $i: DEPLOY FAILED" | tee -a "$LOG"; continue; }
  "$VM" run 'cp /opt/node/bin/node /opt/node/out/Release/node && chmod 755 /opt/node/out/Release/node' >/dev/null
  "$VM" putdir "$ROOT/build/v26.15.1/test" /opt/node/test >/dev/null 2>&1 || echo "chunk $i: test copy failed" | tee -a "$LOG"
  "$VM" putdir "$ROOT/build/v26.15.1/lib" /opt/node/lib >/dev/null 2>&1
  "$VM" putdir "$ROOT/build/v26.15.1/tools" /opt/node/tools >/dev/null 2>&1 || echo "chunk $i: tools copy failed" | tee -a "$LOG"
  # benchmark/, doc/ and these deps/ subtrees are read by the tests themselves
  "$VM" putdir "$ROOT/build/v26.15.1/benchmark" /opt/node/benchmark >/dev/null 2>&1
  "$VM" putdir "$ROOT/build/v26.15.1/doc" /opt/node/doc >/dev/null 2>&1
  # tests also read node's own sources (node_options.cc etc.)
  "$VM" putdir "$ROOT/build/v26.15.1/src" /opt/node/src >/dev/null 2>&1
  "$VM" put "$ROOT/build/v26.15.1/CHANGELOG.md" /opt/node/CHANGELOG.md >/dev/null 2>&1
  for d in acorn npm amaro undici http-parser; do
    "$VM" run "mkdir -p /opt/node/deps/$d" >/dev/null 2>&1
    "$VM" putdir "$ROOT/build/v26.15.1/deps/$d" "/opt/node/deps/$d" >/dev/null 2>&1
  done
  "$VM" run 'mkdir -p /opt/node/deps/v8/tools /opt/node/deps/v8/src /opt/node/deps/icu-small/source/data/in' >/dev/null 2>&1
  "$VM" run 'mkdir -p /opt/node/deps/v8/src/objects' >/dev/null 2>&1
  for f in deps/v8/tools/tickprocessor.js deps/v8/src/platform-linux.cc deps/v8/src/platform-win32.cc deps/v8/src/objects/intl-objects.h; do
    "$VM" put "$ROOT/build/v26.15.1/$f" "/opt/node/$f" >/dev/null 2>&1
  done
  "$VM" put "$ROOT/build/v26.15.1/deps/icu-small/source/data/in/icudt78l.dat.bz2" /opt/node/deps/icu-small/source/data/in/ >/dev/null 2>&1
  # -r i,m = interleaved group i of m (test.py semantics); interleaving also
  # spreads crash-heavy test classes across chunks.
  # 20-minute inner cap: a wedged guest just loses this chunk; the next reboot recovers.
  timeout 700 "$VM" run "cd /opt/node && timeout 600 python3 tools/test.py -p tap -j 2 -r $i,$NCHUNKS ${SKIP_ARGS} test/parallel 2>&1" >> "$OUT"
  echo "=== chunk $i end rc=$? $(date -Is)" | tee -a "$LOG"
done
"$VM" down >/dev/null 2>&1
echo "=== all chunks done $(date -Is)" | tee -a "$LOG"
