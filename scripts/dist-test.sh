#!/usr/bin/env bash
# M4 gate (PLAN.md): install the dist tarball into a FRESH VM overlay and verify
#   node/npm/npx on PATH, the smoke suite, `npm install` of a pure-JS package from
#   the registry, and a native addon (V8 API + Node-API) that builds against the
#   installed headers and loads. Evidence -> results/dist-test-<date>.txt.
#   scripts/dist-test.sh
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
VM="$ROOT/scripts/vm.sh"
export BASE_IMG="${BASE_IMG:-/home/tony/dev/irc/hurdkit/img/hurd.vm.qcow2}"
export CPU_NUM="${CPU_NUM:-2}"
TARBALL=$(ls "$ROOT"/dist/node-v*-hurd-x64.tar.gz 2>/dev/null | tail -1)
[ -n "$TARBALL" ] || { echo "dist-test: no dist/node-v*-hurd-x64.tar.gz (run: make dist)" >&2; exit 1; }
OUT="$ROOT/results/dist-test-$(date +%Y-%m-%d).txt"
: > "$OUT"
PASS=0; FAIL=0
log() { echo "$*" | tee -a "$OUT"; }
check() {  # check <name> <expected-substring> <command>
  local name=$1 want=$2 cmd=$3 out
  [ -n "$want" ] || { log "HARNESS BUG: check '$name' has an empty expectation"; FAIL=$((FAIL+1)); return; }
  out=$("$VM" run "export PATH=/usr/local/bin:\$PATH; $cmd" 2>&1 | tr '\n' ' ' | cut -c1-220)
  if [[ "$out" == *"$want"* ]]; then
    log "PASS $name: $out"; PASS=$((PASS+1))
  else
    log "FAIL $name: wanted '$want' got: $out"; FAIL=$((FAIL+1))
  fi
}

log "=== dist-test $(date -Is) tarball=$(basename "$TARBALL") sha256=$(sha256sum "$TARBALL" | cut -d' ' -f1)"
"$VM" down >/dev/null 2>&1          # fresh overlay: nothing from earlier sessions persists
"$VM" up >/dev/null 2>&1 || { log "FAIL boot"; exit 1; }
log "fresh overlay, node on PATH before install: $("$VM" run 'command -v node || echo none')"
"$VM" run 'mkdir -p /tmp/dist /opt/nodetest' >/dev/null
"$VM" put "$TARBALL" /tmp/dist/node.tar.gz >/dev/null || { log "FAIL tarball copy"; exit 1; }
"$VM" run 'cd /usr/local && tar xzf /tmp/dist/node.tar.gz --strip-components=1' || { log "FAIL extract"; exit 1; }
"$VM" putdir "$ROOT/tests/smoke" /opt/nodetest/smoke >/dev/null
"$VM" putdir "$ROOT/tests/addons" /opt/nodetest/addons >/dev/null
"$VM" put "$ROOT/tests/fetch-smoke.js" /opt/nodetest/fetch-smoke.js >/dev/null

# 1. the install itself
check "node --version" "v26.15.1" 'node --version'
check "npm --version" "11." 'npm --version'   # npm 11.x ships with Node 26
check "npx --version" "11." 'npx --version'
check "versions" "openssl=3.5.10" "node -p \"'v8='+process.versions.v8+' openssl='+process.versions.openssl+' '+process.platform+' '+process.arch\""

# 2. smoke suite with the installed binary
out=$("$VM" run 'export PATH=/usr/local/bin:$PATH; cd /opt/nodetest/smoke && p=0; f=0; for t in *.js; do if node "$t" >/dev/null 2>&1; then p=$((p+1)); else f=$((f+1)); echo "FAILED: $t"; fi; done; echo "smoke pass=$p fail=$f"' 2>&1 | tr '\n' ' ')
if [[ "$out" == *"pass=14 fail=0"* ]]; then log "PASS smoke: $out"; PASS=$((PASS+1)); else log "FAIL smoke: $out"; FAIL=$((FAIL+1)); fi
check "fetch loopback" "hello-hurd" 'node /opt/nodetest/fetch-smoke.js'

# 3. npm installs a pure-JS package from the registry
check "npm registry install (ms)" "172800000" \
  'cd /tmp && rm -rf npmtest && mkdir npmtest && cd npmtest && npm init -y >/dev/null 2>&1 && npm install --no-audit --no-fund ms@2.1.3 2>&1 | tail -1 && node -e "console.log(require(\"ms\")(\"2 days\"))"'

# 4. native addons against the installed headers
check "native addon (V8 API, g++)" "native addon on GNU/Hurd" \
  'cd /opt/nodetest/addons/hello && g++ -std=c++20 -shared -fPIC -I/usr/local/include/node hello.cc -o hello.node && node -e "console.log(require(\"./hello.node\").hello())"'
check "native addon (Node-API, g++)" "Node-API on GNU/Hurd" \
  'cd /opt/nodetest/addons/hello-napi && g++ -std=c++20 -shared -fPIC -I/usr/local/include/node hello.cc -o hello_napi.node && node -e "console.log(require(\"./hello_napi.node\").hello())"'
check "native addon via node-gyp" "native addon on GNU/Hurd" \
  'cd /opt/nodetest/addons/hello && node /usr/local/lib/node_modules/npm/node_modules/node-gyp/bin/node-gyp.js rebuild 2>&1 | tail -2 && node -e "console.log(require(\"./build/Release/hello.node\").hello())"'

log "=== dist-test result: PASS=$PASS FAIL=$FAIL"
[ "$FAIL" -eq 0 ]
