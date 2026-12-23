#!/usr/bin/env bash
# Refresh patches/*.patch + Makefile NODE_VERSION from the venatiodecorus/node
# fork's hurdkit branch, rebased onto a new Node release tag. This makes the
# FORK BRANCH the source of truth: node-hurd's patches/ are generated from it.
#
#   scripts/refresh-patches.sh ~/dev/irc/node v26.16.0
#
#   $1  path to a full clone of venatiodecorus/node (needs the hurdkit branch)
#   $2  new base tag, e.g. v26.16.0  (default: newest v* tag from upstream)
#
# The old base is read from Makefile's NODE_VERSION. The rebase may conflict —
# resolve in the fork, commit, then re-run this script (it detects the finished
# rebase). Finally it regenerates patches/ in series order and bumps the Makefile.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
FORK="${1:-$HOME/dev/irc/node}"
NEW_TAG="${2:-}"

cd "$ROOT"
OLD_TAG=$(sed -n "s/^NODE_VERSION ?= //p" Makefile)
[ -n "$OLD_TAG" ] || { echo "refresh: cannot read NODE_VERSION from Makefile" >&2; exit 1; }
[ -n "$NEW_TAG" ] || {
    echo "refresh: no NEW_TAG given; newest v* tag from upstream:"
    NEW_TAG=$(git -C "$FORK" ls-remote --tags upstream 'refs/tags/v*' \
        | sed 's#.*refs/tags/##; s/\^{}$//' | sort -uV | tail -1)
    echo "  -> using $NEW_TAG"
}

cd "$FORK"
git fetch upstream --tags 2>&1 | tail -1 || true
git checkout -q -B hurdkit-rebase "$NEW_TAG"

if git rev-parse -q --verify "hurdkit" >/dev/null; then
    git rebase "$NEW_TAG" hurdkit || {
        echo "rebase conflicted. Resolve in this checkout, commit, then re-run:" >&2
        echo "  git -C $FORK rebase --continue; then scripts/refresh-patches.sh $NEW_TAG" >&2
        exit 1
    }
    git branch -f hurdkit-rebase-head hurdkit
else
    echo "refresh: no hurdkit branch in $FORK" >&2; exit 1
fi

# Regenerate patches/ from the rebased branch, in commit order.
OUT="$ROOT/patches"
rm -f "$OUT"/*.patch
git format-patch -o /tmp/opencode/refresh-patches "$OLD_TAG".."$(git rev-parse hurdkit)" >/dev/null
i=1
series=""
for f in $(ls /tmp/opencode/refresh-patches/*.patch | sort -t/ -k4 -V); do
    n=$(printf '%04d' $i)
    dest="$OUT/$(basename "$f")"
    # keep names aligned with series numbering: <nnnn>-<orig name>
    mv "$f" "$OUT/${n}-$(basename "$f" | sed 's/^[0-9]*-//')"
    dest="$OUT/${n}-$(basename "$f" | sed 's/^[0-9]*-//')"
    series="$series${dest##*/}\n"
    i=$((i+1))
done
rmdir /tmp/opencode/refresh-patches 2>/dev/null || true
printf "$series" > "$OUT/series"

# Bump the tracked version in the Makefile.
sed -i "s/^NODE_VERSION ?= .*/NODE_VERSION ?= $NEW_TAG/" "$ROOT/Makefile"

echo "refresh: $(ls "$OUT"/*.patch | wc -l) patches regenerated; Makefile tracks $NEW_TAG"
echo "refresh: verify with (in node-hurd): make patch && make configure && make node"
