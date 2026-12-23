#!/usr/bin/env bash
# Assemble the binary distribution the way Node's official tarballs are laid out:
# bin/node, bin/npm + bin/npx (symlinks), lib/node_modules/npm, include/node,
# share/man/man1/node.1, share/doc/node, LICENSE, README.md, CHANGELOG.md.
# Uses Node's own tools/install.py, which only copies files on the host (it never
# runs the target binary and needs no built docs), then tars the staged tree.
#   scripts/dist.sh  ->  dist/node-v<version>-hurd-x64.tar.gz
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SRC=""
for d in "$ROOT"/build/*/; do
  [ -f "$d/.git/HEAD" ] && SRC="${d%/}"
done
[ -n "$SRC" ] || { echo "dist: no source tree under $ROOT/build" >&2; exit 1; }
VERSION=$(awk '/^#define NODE_MAJOR_VERSION /{maj=$3} /^#define NODE_MINOR_VERSION /{min=$3} /^#define NODE_PATCH_VERSION /{p=$3} END{print maj"."min"."p}' "$SRC/src/node_version.h")
[[ "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "dist: cannot parse node_version.h in $SRC (got '$VERSION')" >&2; exit 1; }
[ -x "$SRC/out/Release/node" ] || { echo "dist: missing $SRC/out/Release/node (run: make node)" >&2; exit 1; }
NAME="node-v$VERSION-hurd-x64"
STAGE_ROOT="$ROOT/build/dist"
STAGE="$STAGE_ROOT/$NAME"
OUT_DIR="$ROOT/dist"
OUT="$OUT_DIR/$NAME.tar.gz"

rm -rf "$STAGE_ROOT" "$OUT"
mkdir -p "$STAGE" "$OUT_DIR"
( cd "$SRC" && python3 tools/install.py install --dest-dir "$STAGE" --prefix / )
cp "$SRC/README.md" "$SRC/LICENSE" "$SRC/CHANGELOG.md" "$STAGE/"

# Sanity-check the layout before packing: the native-addon toolchain needs the headers.
for f in bin/node bin/npm bin/npx lib/node_modules/npm/bin/npm-cli.js \
         include/node/node.h include/node/node_api.h include/node/v8.h \
         share/man/man1/node.1 LICENSE; do
  [ -e "$STAGE/$f" ] || { echo "dist: staged tree is missing $f" >&2; exit 1; }
done
chmod -R go+rX "$STAGE"
tar -czf "$OUT" -C "$STAGE_ROOT" "$NAME"
echo "dist: $OUT"
echo "dist: $(find "$STAGE" -type f | wc -l) files, $(du -h "$OUT" | cut -f1) compressed"
echo "dist: sha256 $(sha256sum "$OUT" | cut -d' ' -f1)"
