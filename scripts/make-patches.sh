#!/usr/bin/env bash
# Regenerate patches/ from the dirty source tree in build/v*: one patch per area,
# listed in patches/series in apply order (what `make patch` consumes).
# New files are included (they are staged with git add -A before diffing).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SRC=""
for d in "$ROOT"/build/*/; do
  [ -f "$d/.git/HEAD" ] && SRC="$d"
done
[ -n "$SRC" ] || { echo "no source repo under $ROOT/build" >&2; exit 1; }
OUT="$ROOT/patches"; mkdir -p "$OUT"

# name|paths (space-separated, relative to the source tree root)
groups='
0001-v8config|deps/v8/include/v8config.h
0002-v8-platform-hurd|deps/v8/src/base/platform/platform-hurd.cc tools/v8_gypfiles/v8.gyp
0003-v8-platform-posix|deps/v8/src/base/platform/platform-posix.cc
0004-v8-trap-handler|deps/v8/src/trap-handler/handler-inside-posix.h
0005-abseil-hurd-config|deps/v8/third_party/abseil-cpp/absl/base/config.h deps/v8/third_party/abseil-cpp/absl/debugging/symbolize_elf.inc
0006-uv-gyp-hurd-sources|deps/uv/uv.gyp
0007-uv-hurd-src|deps/uv/src/unix/hurd.c deps/uv/src/unix/tcp.c
0008-cares-hurd-config|deps/cares/cares.gyp deps/cares/config/hurd/ares_config.h
0009-common-gypi-pathmax|common.gypi
0010-v8-wasm-memfd|deps/v8/src/wasm/wasm-objects.cc
0011-v8-undef-ed|deps/v8/src/codegen/x64/assembler-x64.h
0012-openssl-arch-dispatch|deps/openssl/config/bn_conf_asm.h deps/openssl/config/bn_conf_no-asm.h deps/openssl/config/dso_conf_asm.h deps/openssl/config/dso_conf_no-asm.h deps/openssl/config/configuration_asm.h deps/openssl/config/configuration_no-asm.h
0013-abseil-monotonic-raw|deps/v8/third_party/abseil-cpp/absl/base/internal/sysinfo.cc
0014-uv-utime-guards|deps/uv/src/unix/fs.c
0015-uv-getrusage-thread|deps/uv/src/unix/core.c
0016-rm-eopnotsupp|deps/uv/include/uv.h deps/uv/include/uv/errno.h lib/internal/fs/rimraf.js
0017-dotenv-ordonly-and-iovmax|src/node_dotenv.cc deps/uv/src/unix/core.c
0018-rmsync-eopnotsupp|src/node_file.cc
0019-uv-rmdir-enotempty|deps/uv/src/unix/fs.c
'

cd "$SRC"
git add -A   # include new files; generated files are kept out via .git/info/exclude

: > "$OUT/series"
n=0
while IFS= read -r line; do
  [ -z "$line" ] && continue
  name=${line%%|*}; paths=${line#*|}
  git diff --cached -- $paths > "$OUT/$name.patch"
  if [ -s "$OUT/$name.patch" ]; then
    echo "$name.patch" >> "$OUT/series"
    n=$((n+1))
  else
    rm -f "$OUT/$name.patch"
  fi
done <<< "$groups"

echo "wrote $n patch(es) into patches/series"
echo "verify with: make patch (resets the tree and applies them in order)"
