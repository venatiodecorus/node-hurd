#!/usr/bin/env bash
# Compile and run the platform probes (tests/platform) inside the guest and record the
# output under results/. Compare against results/platform-*.txt when the image changes.
set -euo pipefail
. "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/env.sh"
VM="$REPO_ROOT/scripts/vm.sh"
image="${BASE_IMG:-$HURDKIT/img/hurd.packages.qcow2}"
out="$REPO_ROOT/results/platform-$(basename "$image" .qcow2)-$(date +%F).txt"

"$VM" up >/dev/null
tmp="$("$VM" run 'mktemp -d /tmp/probe.XXXXXX' | tr -d '\r')"
"$VM" putdir "$REPO_ROOT/tests/platform" "$tmp"
{
  echo "# platform probe $(date -Is)"
  echo "# image: $(basename "$image")   uname: $("$VM" run uname -a)"
  echo "=== build"; "$VM" run "cd '$tmp' && "'for c in mprot sysprobe soerr halfclose tput; do gcc -O2 -o $c $c.c -lpthread || exit 1; done' || echo "(build exit $?)"
  for c in mprot sysprobe soerr; do
    echo "=== $c"; "$VM" run "cd '$tmp' && ./$c" || echo "($c exit $?)"
  done
  for m in shutdown close server; do
    echo "=== halfclose $m"; "$VM" run "cd '$tmp' && ./halfclose $m" || echo "(halfclose $m exit $?)"
  done
  for m in A B C; do
    echo "=== tput $m"; "$VM" run "cd '$tmp' && ./tput $m 134217728" || echo "(tput $m exit $?)"
  done
  echo "=== consts"; "$VM" run "cd '$tmp' && bash consts.sh" || echo "(consts exit $?)"
} > "$out" 2>&1
"$VM" run "rm -rf '$tmp'"
echo "probe results: $out"
