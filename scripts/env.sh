# Single source of truth for this repo's paths. Source it; never hand-set these.
#   HURDKIT  the hurdkit checkout — read-only for us (never edited, never pushed from here)
#   SCRATCH  throwaway VM files (overlays, pidfile, serial log) — never inside hurdkit
#   PREFIX   where hurdkit installs the x86_64-gnu cross toolchain (make toolchain)
REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export HURDKIT="${HURDKIT:-$(cd "$REPO_ROOT/../hurdkit" && pwd)}"
export SCRATCH="${SCRATCH:-/tmp/opencode/node-hurd}"
export PREFIX="${PREFIX:-$HOME/opt/x86_64-gnu}"

# cross_env: environment for cross-compiling Node. GYP builds host tools (mksnapshot, torque,
# js2c) natively and only the target toolset with the cross compiler, so the compilers are
# given per toolset. LD is deliberately not exported (it would be used for the host tools too).
cross_env() {
  if [ ! -x "$PREFIX/bin/x86_64-gnu-gcc" ]; then
    echo "cross toolchain missing: $PREFIX/bin/x86_64-gnu-gcc (run: make toolchain)" >&2
    return 1
  fi
  export PATH="$PREFIX/bin:$PATH"
  export CC_host=gcc CXX_host=g++ AR_host=ar
  export CC_target="$PREFIX/bin/x86_64-gnu-gcc" CXX_target="$PREFIX/bin/x86_64-gnu-g++"
  export AR_target="$PREFIX/bin/x86_64-gnu-ar"
}
