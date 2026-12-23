#!/usr/bin/env bash
# Launch the mixed-load soak (PLAN.md L4) inside a FRESH VM overlay: the node binary,
# tests/soak.js and the system sampler, all anchored with nohup so host session loss
# cannot kill them. Watch with: make soak-log; collect with: make soak-fetch.
#   scripts/soak.sh [minutes]   (default 60)
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
VM="$ROOT/scripts/vm.sh"
export BASE_IMG="${BASE_IMG:-/home/tony/dev/irc/hurdkit/img/hurd.vm.qcow2}"
export CPU_NUM="${CPU_NUM:-2}"
MINUTES="${1:-${SOAK_MINUTES:-60}}"
NODE_BIN="$ROOT/build/v26.15.1/out/Release/node"
[ -x "$NODE_BIN" ] || { echo "soak: missing $NODE_BIN (run: make node)" >&2; exit 1; }

"$VM" down >/dev/null 2>&1          # fresh overlay: the soak starts from a clean boot
"$VM" up >/dev/null 2>&1 || { echo "soak: boot failed" >&2; exit 1; }
"$VM" run 'mkdir -p /opt/node/bin /opt/node/tests' >/dev/null
"$VM" put "$NODE_BIN" /opt/node/bin/node >/dev/null || { echo "soak: deploy failed" >&2; exit 1; }
"$VM" put "$ROOT/tests/soak.js" /opt/node/tests/soak.js >/dev/null
"$VM" put "$ROOT/tests/soak-sys.sh" /opt/node/tests/soak-sys.sh >/dev/null

# Crash-report baseline for the forensics diff afterwards (serial log is host-side).
SERIAL=/tmp/opencode/node-hurd/vm-serial.log
echo "crash reports before soak: $(grep -c 'killing task' "$SERIAL" 2>/dev/null)"

"$VM" run "cd /opt/node && rm -f soak.log soak-sys.log soak.done soak.stdout && \
  nohup sh -c 'SOAK_MINUTES=$MINUTES /opt/node/bin/node tests/soak.js > soak.stdout 2>&1; echo \$? > soak.done' >/dev/null 2>&1 & \
  nohup sh /opt/node/tests/soak-sys.sh >/dev/null 2>&1 & \
  echo \"soak launched: $MINUTES minutes at \$(date +%T); watch: make soak-log\""
