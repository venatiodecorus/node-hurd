# node-hurd — Node.js 26 port to GNU/Hurd (x86_64)

A port of **Node.js v26.15.1** (V8 14.6, libuv 1.52.1, OpenSSL 3.5.10) to GNU/Hurd,
cross-compiled with the [hurdkit](https://github.com/hurdkit) `x86_64-gnu` toolchain
and tested in hurdkit VM images (stock `hurd.packages.qcow2` and the SMP
`hurd.vm.qcow2`).

**Status (2026-12-31):** milestones M1–M4 complete.

- `node` builds, links (152 MB PIE), and runs on Hurd; `process.platform === 'linux'`
  by design (GYP `linux` flavour + `target_hurd=1`), while C/C++ sees `__GNU__`.
- Node's own suite (`test/parallel`, chunked in-VM runs): **5097/5097 pass
  (100%)** on the 24-patch build. The latest hurdkit image refresh fixed the six
  pfinet reset tests, SQLite WAL locking, and zlib FIFO `O_NOFOLLOW` handling;
  patch `0024` fixes libuv posix-poll descriptor ordering, resolving
  `test-http-writable-true-after-close` (`test-process-kill-pid` passed this run
  but remains intermittent under shared-pgrp concurrency).
- 60-minute mixed-load soak: **PASS** on rerun (run 1 hung its fs chain — intermittent
  ext2fs churn hang, see `results/soak-rerun-2026-12-22.md`).
- `dist/node-v26.15.1-hurd-x64.tar.gz` installs in a fresh overlay; npm registry
  installs, native addons (V8-API, Node-API, `node-gyp`) verified
  (recorded locally in `results/dist-test-2026-12-27.txt`).
- TypeScript runs at upstream parity: built-in type stripping works; full TS via
  `tsc`/`tsx` from npm works (Node 26 dropped transform mode upstream).
- The `.4` release adds Hurd tolerance for non-EBADF `fstat` failures in Node's
  stdio setup/cleanup (patch 0025, e.g. `ESTALE` on PTY fds in subhurd overlays);
  it includes `.3`'s libuv posix-poll descriptor-order fix and 5097/5097 (100%)
  result on Node's `test/parallel` suite, `.2`'s Hurd libuv proctitle/filesystem-watcher
  support, V8 CPU-sampler SIGBUS fix, and bench-runner child-exit ack fix.

The port is **25 patches** (`patches/series`) over pristine Node — no changes to
Node's own `lib/`/`src/` behaviour beyond the Hurd-specific fixes in the queue.
Full plan, design decisions and patch table: [`PLAN.md`](PLAN.md).
(Test evidence is kept locally under `results/`, which is git-ignored.)

## Prerequisites

- A [hurdkit](https://github.com/hurdkit) checkout as a sibling directory (`../hurdkit`)
  with the cross toolchain built (`make -C ../hurdkit toolchain`) and VM images built
  (`make -C ../hurdkit packages`, and `hurd-vm-image` for the SMP image).
- Host tools: `patchelf` and `bc` (hurdkit toolchain stages), `meson`/`ninja`/
  `pkg-config`, `qemu` + `qemu-img`, Python 3.

## Build

```bash
make fetch       # download + verify node-v26.15.1.tar.xz, init the throwaway tree
make patch       # apply patches/series (refuses to discard uncommitted edits)
make configure   # Node configure with the cross environment (scripts/configure-node.sh)
make node        # cross-build -> build/v26.15.1/out/Release/node
```

Never run Node's `configure` or `make` by hand inside `build/` — configure records
whichever compiler it finds (`scripts/configure-node.sh` + `scripts/env.sh` are the
only sanctioned path). All source changes live in `patches/`; turn tree edits into
patches with `scripts/make-patches.sh` *before* any `make deploy`/`make clean`.

## Test

```bash
make deploy      # boot VM, install binary as /opt/node/bin/node
make smoke       # tests/smoke/*.js (14 feature tests) in the VM
make suite       # Node's test/parallel in the VM (VM_NAME=suite to run beside another VM)
make soak        # 60-minute mixed-load soak (SOAK_MINUTES=... to shorten)
make dist        # dist/node-v26.15.1-hurd-x64.tar.gz
make dist-test   # fresh-overlay install gate: versions, smoke, fetch, npm, addons
make vm-up       # throwaway VM lifecycle (make vm-list, vm-down, vm-run CMD='...')
```

VMs are managed by `scripts/vm.sh` on top of hurdkit's `hurd_vm.sh`; multiple
instances can run at once via `VM_NAME=` (see [`AGENTS.md`](AGENTS.md)).

## Layout

| Path | What |
|---|---|
| `PLAN.md` | Port plan, design decisions, patch table, risks, verified Hurd facts |
| `patches/` | The 25-patch series applied to pristine Node (`patches/series` order) |
| `scripts/` | `env.sh` (cross env), `configure-node.sh`, `vm.sh` (multi-instance VM wrapper), `dist.sh`, `dist-test.sh`, `soak.sh`, `suite-chunks.sh`, `make-patches.sh` |
| `tests/` | Smoke tests, platform probes, soak harness, native-addon fixtures, suite skip list (`hurd-skips.txt`) |
| `results/` | Local evidence (git-ignored, not committed): baseline TAPs, triage, soak/dist-test logs, wedge forensics |
| `Makefile` | All entry points (`fetch patch configure node deploy smoke suite soak dist dist-test vm-*`) |

`build/` (2.9 GB) and `dist/` are git-ignored build products.
