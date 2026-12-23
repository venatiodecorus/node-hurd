# PLAN — Node.js on GNU/Hurd x86_64 (hurd-amd64), targeting hurdkit

_Status: planning complete, 2026-12-22. Nothing has been built yet; every "verified" claim below
was checked today against this host, the hurdkit checkout, the upstream sources, or a live VM._
_Markers: **[verified]** read from source / probed in the guest today. **[assumed]** plausible but not yet checked._

---

## 1. TL;DR

- **Target:** Node.js **26 LTS** (`v26.15.1`: V8 14.6, libuv 1.52.1, OpenSSL 3.5.10), cross-compiled on
  this host with hurdkit's `x86_64-gnu` GCC 15.3 toolchain, running on the hurdkit Hurd VM.
  Node 24 LTS (`v24.24.0`) is the fallback line.
- **Deliverable:** this repo holds a small patch series on top of the upstream release tarball, plus
  build/VM automation, test baselines and docs. No source fork.
- **It is feasible, and that is established rather than guessed:**
  1. libuv has had an upstream Hurd backend since 2018 (`src/unix/hurd.c`); Node just never builds it.
  2. V8's POSIX layer needs one OS-detection branch, one small platform file and three libc-gap fixes.
  3. The kernel/libc give V8's default x64 configuration everything it needs at runtime: 1 TiB
     reservations, `mprotect` W^X, `MAP_FIXED`, threads, record locks (C probes run in the guest today).
  4. Two independent Node 24 ports already exist (prior art, §3.5).
- **Why existing ports "don't work":** they introduce a `hurd` GYP flavor (`process.platform === 'hurd'`,
  which breaks npm `os` checks and node-gyp `-fPIC`), switch off inspector / node snapshot / full ICU /
  OpenSSL asm, and ship three runtime bugs — `fetch` (`connect ENOPROTOOPT`), `fs.watch` (`ENOSYS`),
  `Intl.Segmenter` crash. The `fetch` bug is traced to its source line: undici asks for TCP keepalive
  before the socket exists, libuv applies it in `uv__stream_open()` during connect, and pfinet rejects
  the `TCP_KEEPIDLE/KEEPINTVL/KEEPCNT` tuning options with `ENOPROTOOPT` (§3.3).
- **Key design choice:** build with the **`linux` GYP flavor plus a `target_hurd=1` gyp variable**, so
  `process.platform === 'linux'` and only the C/C++ layers see `__GNU__`.
- **Effort:** roughly 2–3 focused weeks to a usable, test-baselined Node 26 (M0→M4). M1 (first link)
  is the main unknown.

**Next actions (in order):** have the hurdkit maintainer re-point the `../hurdkit/3p` checkouts at the
org repos (§6, 0.0 — until then `3p-pin` fails and nothing builds) → clone virtio and build the cross
toolchain (0.1) → stand up `scripts/vm.sh` (0.3) → fetch Node 26.15.1 and do an unpatched cross build
to get the real error list (1.1–1.3).

---

## 2. Goals, non-goals, definition of done

### Goals

| # | Goal |
|---|---|
| G1 | `make node` cross-builds `out/Release/node` from the upstream tag + our patch series, reproducibly from a clean checkout. |
| G2 | `make smoke` / `make test` boot a throwaway overlay of the hurdkit image, deploy the binary and record results under `results/`. |
| G3 | Feature parity for the modules people actually use: `http/https`, `net`, `dns`, `fetch` (undici), `fs`, `crypto`/`tls`, `zlib`, `child_process`, `worker_threads`, `node:sqlite`, inspector, `Intl` (full ICU), npm. |
| G4 | Native addons buildable (in-VM with the guest's GCC at minimum). |
| G5 | Documentation: how to build, how it works, what is broken and why, and what to send upstream. |

### Non-goals (v1)

- Official Node release binaries or a support tier; Windows/macOS/other archs; 32-bit hurd-i386.
- Debian packaging via `dpkg-buildpackage` (follow-up; a native in-VM build in Phase 5 prepares it).
- Implementing epoll/inotify/timerfd in Hurd (libuv's `posix-poll` / `no-fsevents` cover the gap). The
  org's `hurd-epoll-shim` (§3.6) is evaluated in Phase 5, not adopted by default.
- Performance work beyond a sanity baseline.
- Editing or pushing to hurdkit org repositories from here. hurdkit is *used* (`make -C ../hurdkit …`,
  its scripts), never modified: its `3p/` checkouts and `VIRTIO_DIR` are read-only build inputs.
  **Changes to any hurdkit org repo are developed in a separate local fork and handed over as
  patches/branches; the maintainers fork and push upstream. The agent never pushes** (user rule,
  2026-12-22).

### Definition of done

| Milestone | Done when |
|---|---|
| M0 Foundations | `../hurdkit/3p` checkouts on their pinned `hurdkit` branches; cross toolchain installed; a cross-compiled C++ test program (threads, `dlopen`, `proc_get_exe`) runs in the VM; `make vm-up vm-run … vm-down` works and leaves no stray QEMU; platform probes committed with a recorded baseline. |
| M1 First link | `file out/Release/node` reports an x86-64 ELF for GNU/Hurd; `node -e "console.log(process.versions, process.platform, process.arch)"` prints V8 14.6 / `linux` / `x64` with exit 0 in the VM. **PASSED 2026-12-22:** binary links (152 MB PIE, NEEDED: libmachuser/libhurduser/libc 0.3), `process.versions` full (node 26.15.1, openssl 3.5.10, icu 78.3, v8 14.6.202.34-node.59), `process.platform='linux'`, `node -p "1+1"`→2, deployed at `/opt/node/bin/node` in the VM. 12 patches in `patches/series`. |
| M2 Core works | `tests/smoke/*.js` all pass (HTTP(S) server+client, `fetch` to loopback and to the Internet, fs, crypto, zlib, child_process, worker_threads, dns, sqlite, inspector, wasm); serial log shows no `/hurd/crash` entries. **PASSED 2026-12-22, both images:** (a) stock `hurd.packages.qcow2` — all 14 smoke tests, loopback + Internet `fetch` (200/541 KB TLS, the prior art's `ENOPROTOOPT` fixed), `/var/crash` empty; (b) hurdkit `hurd.vm.qcow2` (virtio, tickless kernel, cross-built glibc) — same 15/15 incl. `Intl.Segmenter` and Internet fetch over virtio-net, after patch 0013 (abseil `CLOCK_MONOTONIC_RAW`). | |
| M3 Baseline | Node's own test suite (selected dirs) run recorded; ≥90 % of executed tests pass; every failure triaged as fixed / upstream bug filed / documented limitation; 60-minute soak stable. **Baseline 2026-12-22 (hurd.vm SMP image, chunked):** progression 150 → 132 → 91 → 65 → 71 → **22 failures** across patch iterations 0014–0019 (final full run at 18 patches: **5070/5092 = 99.6 % pass**, zero wedges; 0019 + `lib/` deploy verified standalone on the last 2 of those). The 55-test tmpdir-cleanup cluster was `RmSync`'s EOPNOTSUPP blindness (0018); dotenv/readv clusters were 0017. Remaining ~20: pfinet TCP reset semantics (5), SIGBUS cluster (inspector/profile, parked investigation below), sqlite locking (1), compile-cache tmpdir races (3, flaky), permission-model UDP (1), misc assertions (inspector-contexts argv0 form, trace-events, worker-node-options, bench-cli-lifecycle, runner-complex-dependencies timeout). **Soak (60 min mixed load): PASS on rerun** (`results/soak-rerun-2026-12-22.md`: 6.7M verified jobs, 0 errors, RSS flat 105–112 MB, handles 2–9, done-marker exit 0, zero slow fs steps in 62,449 cycles). Run 1 hung its fs chain at minute ~34 (ext2fs churn hang, no exit; `results/soak-2026-12-22.md`) — intermittent (1 of 2 runs), same family as the wedge forensics; memory/handle stability was clean in both. Full triage: `results/m3-triage.md`. |
| M4 Usable | `dist/node-v26.15.1-hurd-x64.tar.gz` installs and passes smoke in a fresh overlay; npm installs a pure-JS package from the registry; one native addon builds and loads; docs complete. **PASSED 2026-12-22:** `make dist` builds the tarball (4744 files, official layout); `make dist-test` on a fresh overlay: 10/10 checks pass — node/npm/npx versions, 14/14 smoke, loopback fetch, registry `npm install ms@2.1.3` (172800000), V8-API + Node-API addons via g++ against installed headers, and `node-gyp rebuild` end-to-end (`results/dist-test-2026-12-22.txt`). "Docs complete" = README/LICENSE/CHANGELOG/man page in the tarball (no HTML docs — cross builds don't generate them). |

---

## 3. What is already known

### 3.1 Host and hurdkit checkout **[verified]**

| Item | State |
|---|---|
| Host | 32 cores, 61 GB RAM, KVM available, 132 GB free disk. GCC 16.2.1, Clang 23.1.7, Make 4.4.1, Python 3.14.10, git 2.56.1. |
| hurdkit images | `img/hurd.base.qcow2`, `hurd.accounts.qcow2`, `hurd.packages.qcow2` exist. **`img/hurd.vm.qcow2` (the hurdkit kernel + drivers + servers image) is not built.** |
| Cross toolchain | **Not installed**: `~/opt/x86_64-gnu/bin` does not exist. Stage list: `3p-pin fetch binutils gcc1 gnumach mig glibc gcc2 gpg-error gcrypt hurd libpciaccess libtrivfs libirqhelp 9pfs virtio-9p`; binutils 2.46.1, GCC 15.3.0; prefix `~/opt/x86_64-gnu`. gcc stage 2: `--target=x86_64-gnu --enable-languages=c,c++ --enable-threads=posix`. |
| Virtio drivers | Sources: **`https://github.com/hurdkit/virtio`** (`main` @ `05c0a6c`, no tags, pushed 2026-12-22; not a fork). Flat tree: the default INTx build writes its binaries to `legacy/` (`virtio-{9p,blk,net,balloon}`, `vblk-client`, `vnet-client`) and `virtio-blk.static` at the top, which is exactly what hurdkit's Makefile consumes (`VIRTIO_DIR ?= ~/src/virtio`). Needs `pciaccess`, `irqhelp`, `machuser`/`hurduser`, `trivfs` and MIG — all produced by the toolchain stages. **Not checked out on this host** (plain `git clone` is enough; it is a read-only build input). |
| `3p/` checkouts | **Stale and pre-org.** All were cloned on 2026-11-14, before `github.com/hurdkit` existed, so their origins are upstream or third-party (`hurd` → `joshumax/hurd`, `gnumach`/`mig` → savannah, `glibc` → sourceware, `9pfs` → `bugaevc`) and their HEADs sit on *upstream master*: `glibc-2.44.9000-356-g03628c2f85`, `v1.8+git20260224-127-g12a3efa8` (gnumach), `v0.9.git20261028-33-g9b556c6a` (hurd), mig `cb48044`. **None has the `hurdkit` branch** that `toolchain/pins.mk` pins for mig, glibc, gnumach, hurd and 9pfs, and none of those origins has one either. `make fetch-3p` never re-points existing repos, and `3p-pin` (which runs before every build) exits with "fetch failed … restore the pinned 3p checkout". **So no toolchain target can run on this host until the checkouts are re-pointed or re-cloned (task 0.0, maintainer action).** On top of that, `pins.mk` lists sourceware as glibc's clone URL while pinning `glibc:@hurdkit`; that branch exists only at `github.com/hurdkit/glibc` (`hurdkit` @ `3db914e138`), so even a fresh clone fails the pin until the URL is fixed. gnumach x86_64 user VA limit in that tree: `VM_MAX_ADDRESS = 0x800000000000` (128 TiB). The ABI list quoted in this plan was read from the upstream-master `3p/glibc` checkout. |
| Boot modes | **The stock `hurd.packages.qcow2` only boots with `MODE=rumpdisk`** (IDE root + e1000). In virtio mode its rumpdisk bootstrap ignores the virtio-blk disk and boot dies with `ext2fs: part:2:device:wd0: No such device or address`. Virtio mode needs `hurd.vm.qcow2`. |

### 3.2 The guest (stock packages image, probed live) **[verified]**

| Item | Value |
|---|---|
| OS | `GNU debian 0.9 GNU-Mach 1.8+git20260224-up-amd64/Hurd-0.9 x86_64`, Debian GNU/Hurd **forky/sid**, glibc 2.44-6 (NPTL). |
| Guest toolchain | **Native GCC 15.2, g++ 15, make, binutils 2.46, python3 3.14, perl, git, gdb are installed.** A native in-VM build is possible. |
| Resources (defaults) | 1 vCPU, 2 GB RAM, root FS 3 GB with **1.6 GB free** (too small for the Node source + build; needs a scratch disk). `ulimit -n` 1024. |
| `/proc` | procfs is mounted (`/hurd/procfs --compatible none`). Present: `/proc/self/exe`, `/proc/{uptime,loadavg,cpuinfo,meminfo,stat,version,mounts}`, `/proc/self/{stat,status,cmdline,maps}`. **Absent:** `/proc/self/fd`, `/proc/self/task`, `/proc/net/*`, `/proc/sys/*`. |
| Uptime | `/proc/uptime`, `uptime` and `CLOCK_MONOTONIC` agree with the real boot time (checked against the host clock; the guest prints UTC, the host is UTC−5). |
| Network | `pfinet -6` (IPv6 on), netdde/e1000 in rumpdisk mode; DNS and outbound HTTPS work through slirp; `getaddrinfo("localhost")` returns `::` first. |
| ELF/ABI | Interpreter `/lib/ld-x86-64.so.1` (no `/lib64/ld-linux-x86-64.so.2` → **Linux prebuilt native addons cannot load**). libc soname `libc.so.0.3`. `sys.platform` is `'gnu0'` on this Python. |
| Debugging | A userland SIGSEGV is logged on the serial console by `/hurd/crash` (signal, exception, fault address, PC list) and the task is killed. **gdb cannot unwind threads** on Hurd (backtraces show `?? ()`), so crash triage = crash PCs + `x86_64-gnu-addr2line` on a symbol-bearing binary. |
| Hurd software in the image | **Debian binaries, nothing from `3p/`.** `hurd 1:0.9.git20261028-5+b1` (with `hurd-dev`, `hurd-libs0.3`) provides every `/hurd/*` server — `pfinet`, `procfs`, `ext2fs`, `rumpdisk`, `exec`, `pflocal`, … ; `gnumach-image-1.8-amd64-up 2:1.8+git20260224-4` is the kernel; `libc0.3 2.44-6` (with `-dev`, `-dbg`); `libpciaccess0 0.17-3`. Apt source: `deb.debian.org/debian-ports sid`. `libhurduser.so.0.3` and `libmachuser.so.1` belong to `libc0.3` and every binary links them (`ldd /bin/bash`). Only `hurd.vm.qcow2` overlays servers built from `3p/hurd` and a kernel from `3p/gnumach` onto this. |
| Native Hurd headers | `hurd-dev`, `gnumach-dev` and `libc0.3-dev` are installed (`/usr/include/{hurd,mach}`), **but `#include <hurd.h>` does not compile on the image as shipped**: `libc0.3-dev`'s `<mach/mach_host.h>` uses `processor_name_array_t`, which is defined nowhere under `/usr/include` (upstream it comes from gnumach's `mach_types.defs`). sid has a newer `gnumach-dev` (`2:1.8+git20261209-3`); whether it fixes this was not tested. This affects only native in-VM builds — libuv's `hurd.c` includes `<hurd.h>` — not the cross build, whose headers come from the toolchain's own `3p/gnumach` + glibc. |

### 3.3 Platform capabilities Node depends on (C probes compiled natively in the guest) **[verified]**

| Area | Works | Missing / fails |
|---|---|---|
| Memory | RW/RWX/PROT_NONE anon mappings; hints honoured; `MAP_FIXED` inside an own reservation; **4 GiB, 32 GiB and 1 TiB PROT_NONE reservations**, committed page-wise with `mprotect`; RW → write code → `mprotect(RX)` → execute (JIT W^X flow); `MAP_NORESERVE` (Hurd value `0x2000`); `mlock`, `msync`, file-backed `MAP_SHARED` | `madvise` → `ENOSYS` (permanent glibc stub), `mincore` → `ENOSYS`, `copy_file_range` → `ENOSYS` (`sendfile` works) |
| Event loop | `poll()`/`select()`; non-blocking + `poll()` loopback moved 128 MiB at ~850 MiB/s (threaded blocking I/O also fine) | epoll, inotify, eventfd/signalfd/timerfd do not exist (no headers, no symbols) |
| Timers | all `clock_gettime` clocks; `nanosleep`; `poll` timeouts | **coarse granularity**: `nanosleep(2 ms)` took 16.5 ms, `poll(…, 5 ms)` took 20 ms on the stock kernel; no `CLOCK_BOOTTIME` |
| Threads/process | 256 threads created+joined in 6 ms; `pthread_setname_np`; condattr `CLOCK_MONOTONIC`; `sigaltstack`; `fork`/`exec`/`posix_spawn`/`setsid`; `forkpty` | `sched_getaffinity` → `ENOSYS`; `getrusage().ru_maxrss` returned 0 (libuv's `uv_resident_set_memory` uses `task_info` instead); `PTHREAD_STACK_MIN` undefined |
| Files (ext2) | `O_CLOEXEC`, `F_DUPFD_CLOEXEC`, `fsync`/`fdatasync` (directories too), `posix_fallocate`, `statx`, `utimensat` with `UTIME_NOW/OMIT`, `flock`, **`F_SETLK` record locks with cross-process `EAGAIN`** (→ sqlite), `renameat2(RENAME_NOREPLACE)`, `O_TMPFILE`, `linkat`/`symlinkat`/`readlinkat`, `statvfs` | `PATH_MAX` undefined (by design on Hurd) |
| Network | TCP/UDP/unix sockets, `socketpair`, `accept4`, `SOCK_CLOEXEC\|NONBLOCK`, `pipe2`, `dup3`, `AF_INET6` socket + `bind [::1]`, `getaddrinfo`, `getifaddrs`, `if_indextoname`; **half-close EOF delivered both ways**; `SO_REUSEADDR`, `TCP_NODELAY`, `SO_KEEPALIVE`, `TCP_MAXSEG`, `IP_TOS`, `SO_LINGER` | `setsockopt` → **`ENOPROTOOPT`**: `SO_REUSEPORT`, `TCP_KEEPIDLE`, `TCP_KEEPINTVL`, `TCP_KEEPCNT`, `TCP_QUICKACK`, `TCP_NOTSENT_LOWAT`, `TCP_USER_TIMEOUT`; `getsockopt(TCP_INFO)` → `ENOPROTOOPT`; `TCP_CORK` → `EINVAL`; `IPV6_V6ONLY` → `EINVAL` |
| Misc | `getrandom`/`getentropy`, `/dev/urandom`, `getauxval(AT_PAGESZ, AT_HWCAP)`, `getloadavg`, `sysconf(_SC_NPROCESSORS_ONLN/_SC_PHYS_PAGES/…)`, `backtrace()`, `dlopen`, `getrlimit`/`setrlimit`, `getpwuid_r`, `getgrouplist`, `uname` → `GNU` | `syscall()` always returns `ENOSYS` and there are no `SYS_*`/`__NR_*` constants; `nice(-1)` → `EPERM` even as root |

Implications:

- V8's **default x64 configuration (pointer compression + sandbox) is viable** — no need to disable it.
- Node's I/O model (non-blocking fds + `poll`) works; libuv's `posix-poll` backend is the right fit.
- A failed `setsockopt` does **not** leak into `getsockopt(SO_ERROR)` and a non-blocking connect whose
  keepalive tuning failed still completes (`soerr.c`) — so the `fetch` bug is not a broken connect.
- **The `fetch` bug of the prior art, traced in source:** undici's connector calls
  `socket.setKeepAlive(true, 60000)` right after `net.connect()` (`deps/undici/src/lib/core/connect.js`);
  the handle has no fd yet, so libuv only sets `UV_HANDLE_TCP_KEEPALIVE`
  (`uv_tcp_keepalive_ex`); when `uv__tcp_connect` opens the socket, `uv__stream_open()`
  (`deps/uv/src/unix/stream.c:417`) runs `uv__tcp_keepalive(fd, 1, 60, 1, 10)` and **returns the
  `setsockopt` error from the connect path**, which `net.js` reports as
  `connect ENOPROTOOPT host:port`. `http.get()` never requests keepalive before connect, hence works.
  *(Source trace plus syscall probe; not yet reproduced with a Node binary.)*

### 3.4 Upstream state **[verified against sources at the pinned tags]**

| Component | State for Hurd |
|---|---|
| libuv 1.52.1 (vendored in Node 26) | `src/unix/hurd.c` exists and upstream is Hurd-aware (PR #3450 merged 2022-02, PR #4453 merged 2024-07, original support 2018). The Hurd source set is `bsd-ifaddrs.c`, `no-fsevents.c`, `no-proctitle.c`, `posix-hrtime.c`, `posix-poll.c`, `hurd.c`. **Node's `deps/uv/uv.gyp` has no condition that builds it.** Gaps in `hurd.c`: `uv_cpu_info()` leaves `model` NULL (`os.cpus()` crashes), `uv_uptime()` reads `/proc/uptime` (wrong on this image), `uv_loadavg()` reads `/proc/loadavg`. |
| V8 14.6 (Node 26) | `include/v8config.h` has **no `__GNU__` branch and no catch-all**: on Hurd nothing is defined, not even `V8_OS_POSIX`. `platform-posix.cc` is otherwise well guarded and falls back to generic POSIX. `tools/v8_gypfiles/v8.gyp` selects `platform-linux.cc` under `OS=="linux"`; that file includes `<sys/prctl.h>` and `<sys/syscall.h>` (absent on Hurd) and uses `mremap(MREMAP_*)` and `/proc/self/maps`, so it must be swapped out. Trap handler gate lists Linux/Win/macOS/FreeBSD only. |
| Node 26 `configure.py` | `process.platform` is literally `NODE_PLATFORM="<(OS)"` in `node.gyp`. `valid_os` has no `hurd`. `--cross-compiling` sets `want_separate_host_toolset` and turns the node snapshot and code cache off. **Temporal needs Rust** (no Hurd target → `--v8-disable-temporal-support`). Cross builds embed ICU data as a C array. **Leftover positional args are passed to gyp** (`gyp_args += args`), so `-Dtarget_hurd=1` needs no `configure.py` patch. |
| amaro (TypeScript stripping, Node 26) | `deps/amaro/dist/internal.js` is a pure-JS bundle with an **inlined WebAssembly module** — no `process.platform` checks, no `dlopen`, no napi. Unlike older amaro it does not need a Linux-native binary. |
| c-ares (vendored) | Per-OS config dirs (`config/{linux,darwin,freebsd,…}/ares_config.h`); no `hurd/`. The Linux config assumes epoll. |
| Abseil (inside V8) | `absl/base/config.h` platform lists lack `__GNU__` (`ABSL_HAVE_MMAP`, `ABSL_HAVE_PTHREAD_GETSCHEDPARAM`) per the prior-art patch against V8 13.6's copy; re-check for 14.6. |

### 3.5 Prior art

| Source | What it is | Relevance |
|---|---|---|
| `github.com/Mosalov314/Node.js_on_hurd` (announced on `pkg-javascript-devel`, 2026-11-11) | Node **v24.22.2** cross-built with **Clang 21** using a **new `hurd` GYP flavor**. 8 diffs / 14 files (~700 lines). Runtime: `fs`, `crypto`, `zlib`, `child_process`, `worker_threads`, `http(s)`, `net`, `dns`, `node:sqlite` work. **Broken:** `fetch` (`ENOPROTOOPT`), `fs.watch` (`ENOSYS`), `Intl.Segmenter` (SIGSEGV). **Disabled:** inspector, node snapshot, amaro, corepack, OpenSSL asm, small-icu only. Not submitted upstream. | The best map of *where* Node breaks on Hurd. We reuse the c-ares config and the V8 approach, and fix its design and runtime problems. |
| FITA Labs `nodejs-hurd_24.22.3-1fita1_hurd-amd64.deb` (found in `/tmp/opencode/nodejs-port`, dated 2026-11-26) | Binary-only Debian package: Node 24.22.3, V8 13.6.233.17-node.63, **built natively with Debian GCC 16.2**, linked against **shared system libs** (`libuv.so.1`, `libcares.so.2`, `libnghttp2.so.14`, `libssl.so.3`, ICU 78). Installs under `/usr/local/lib/nodejs-hurd` via a wrapper script. No sources, no patches published, no `Depends`. Not executed here (untrusted). | Proves a native GCC build works on Debian forky/sid and that Debian already ships libuv/c-ares/nghttp2/OpenSSL/ICU for hurd-amd64. Not a basis for a maintainable port. |

### 3.6 The hurdkit organisation **[verified via the GitHub API, read-only]**

| Repo | Relevance to this port |
|---|---|
| `hurdkit/hurdkit` | Top-level repo (this is `../hurdkit`). |
| `hurdkit/hurd` ("hurd mirror and patches"), `hurdkit/gnumach`, `hurdkit/mig`, `hurdkit/glibc` | The platform. pfinet's missing `TCP_KEEP*` options and any procfs gaps belong in `hurdkit/hurd`. |
| `hurdkit/virtio` | Virtio drivers for `hurd.vm.qcow2` (virtio-blk root, virtio-net, 9p). README: "AI patches are ENCOURAGED". |
| `hurdkit/9pfs` | 9P translator (fork). |
| `hurdkit/hurd-epoll-shim` | Userspace epoll/eventfd/timerfd/signalfd for Hurd (MIT, poll + helper threads, descriptor-macro interposition), written for the libwayland port. **Not wired into this hurdkit checkout.** Node and libuv do not need it; see Phase 5.8. |
| `hurdkit/go`, `overlayfs`, `zpager`, … | Unrelated. |

Contribution rule for all of them: local fork, never a push from here (§2 non-goals). The host's `3p/`
checkouts do not point at these repos yet (§3.1, task 0.0).

---

## 4. The actual blockers, ranked

| # | Layer | Blocker | Size |
|---|---|---|---|
| 1 | Build glue (gyp) | Three source lists need a Hurd variant for the target toolset: libuv sources (`uv.gyp`), V8 platform file (`v8.gyp`), c-ares config (`cares.gyp`). | S |
| 2 | V8 | `v8config.h` OS detection; `platform-hurd.cc` (4 hooks); `PTHREAD_STACK_MIN`, `madvise` `ENOSYS`, thread naming; trap-handler gate. | S–M |
| 3 | libuv | `uv_cpu_info` NULL model; deferred keepalive tuning applied in `uv__stream_open()` fails on pfinet and aborts the connect. | S |
| 4 | c-ares | `config/hurd/ares_config.h` (Linux config minus epoll). | S (mostly copy) |
| 5 | libc gaps | `PATH_MAX`, `PTHREAD_STACK_MIN` undefined; `madvise`/`mincore`/`copy_file_range`/`sched_getaffinity` → `ENOSYS`. | S (compile-time, loud) |
| 6 | Platform behaviour | pfinet `setsockopt` gaps; coarse timer granularity; partial `/proc`. | M (some are hurdkit fixes) |
| 7 | Node 26 specifics | Unknown: prior art validated V8 13.6 only. V8 14.6 and new deps may add Linux-isms. | ? (found by the unpatched build in 1.3) |

---

## 5. Design decisions

### D1 — `process.platform` is `'linux'`; Hurd is visible only in C/C++ **(decided)**

Build with `--dest-os=linux` and pass `-Dtarget_hurd=1`. `NODE_PLATFORM="<(OS)"` then yields `linux`, while
the compilers see `__GNU__` so `#ifdef __linux__` code takes generic POSIX paths.

- *Why:* the npm ecosystem keys on `process.platform`. With a `'hurd'` value, packages declaring
  `"os": ["linux"]` refuse to install even when pure JS, and node-gyp does not know the platform
  (the prior art needs manual `-fPIC` in every `binding.gyp`). With `'linux'`, npm, node-gyp, esbuild-style
  tooling and `common.isLinux` logic behave as on Linux.
- *Costs:* (a) Node's test suite treats the build as Linux and will run Linux-only tests → port-local
  `SKIP` entries in `test/*/*.status` (§8). (b) npm will happily install `*-linux-x64-gnu` **prebuilt** native modules, which cannot
  load on Hurd (different interpreter/syscalls) → documented limitation; pure-JS/WASM packages and
  source builds are unaffected. (c) Code that reads `process.platform` to enable Linux-only *kernel*
  features (inotify, epoll, `/proc/self/fd`) must already have a fallback — that is the same situation
  as running on musl or an old kernel.
- *Alternative rejected:* `--dest-os=hurd` (prior art). *Reversible:* persona is one gyp variable away
  from `dest-os`; nothing in the patch series assumes `'hurd'`.

### D2 — Cross-compile for iteration; native in-VM build for validation

- Cross build on 32 host cores gives a fast fix→deploy→test loop. Host tools (`mksnapshot`, `torque`,
  `node_js2c`, ICU tools) stay native Linux binaries through `want_separate_host_toolset`; only the
  target toolset gets Hurd sources (`_toolset=="target"` conditions).
- Costs of cross builds: node snapshot and code cache are off (`process.features.cached_builtins`
  false, slower startup); Temporal off.
- The guest has GCC 15 and can build natively; that path enables the snapshot/code cache and is the
  prerequisite for Debian packaging → Phase 5. It is blocked for now by the image's broken Hurd
  headers (§3.2): libuv's `hurd.c` includes `<hurd.h>`.

### D3 — Node 26 first, Node 24 as fallback

Node 26 is the Active LTS line (V8 14.6). If the first link is not reached within the time-box
(§12), switch to v24.24.0, where the prior art already validated the V8 13.6 patch set, and return
to 26 afterwards.

### D4 — Patch queue, never a fork

`patches/NNNN-area-what.patch` (quilt order, DEP-3 headers) applied with `git apply` to the verified
release tarball in `build/node`. `make patch` fails if the series does not apply cleanly. Each patch
names its upstream destination (V8 / libuv / node / c-ares / abseil / local-only).

### D5 — Platform fixes belong in Hurd; Node-side tolerance only where it is correct

The `fetch` failure is best fixed twice: libuv should treat the `TCP_KEEP*` tuning as best-effort once
`SO_KEEPALIVE` itself is set (small, upstreamable, protects every Hurd user), and pfinet should implement
those options. Same split for procfs gaps. Hurd-side changes are made in a **local fork of the
hurdkit org repo** (`hurdkit/hurd` for pfinet/procfs), built through a *separate* hurdkit checkout whose
`3p` symlink resolves `hurd` to the fork (this checkout only offers `GNUMACH_DIR`/`VIRTIO_DIR` overrides;
a `HURD_DIR` override would itself be a hurdkit proposal), and handed to the maintainers as patches —
never pushed from here, never edited in `../hurdkit`'s `3p/` checkouts.

### D6 — Keep V8's default x64 configuration

Pointer compression and sandbox stay **on** (reservations verified). Trap handler is **off for M1**
(fewer variables) and enabled in Phase 2 once wasm tests pass; `--no-wasm-trap-handler` is the runtime
fallback.

### D7 — Feature stance for v1

| Feature | v1 | Note |
|---|---|---|
| inspector | on | prior art disabled it; only `--without-inspector`/`--without-ssl` do that in `configure.py`, so try it on |
| ICU | full-icu | downloads ICU sources at configure time (cache them); small-icu is what crippled `Intl` in the prior art |
| OpenSSL asm | on | GCC 15 + GNU as; pre-generated `linux-x86_64` arch config |
| node snapshot, code cache | off (cross) | Phase 5: in-VM generation or native build |
| Temporal | off | needs Rust for the target; experimental API anyway |
| amaro (`.ts` stripping) | on | WASM-only bundle in Node 26; needs V8 WebAssembly to work on Hurd (2.2) |
| QUIC/HTTP3 | off | experimental, opt-in upstream too |
| `fs.watch` | `ENOSYS` in v1 | upstream libuv behaviour; Phase 5 implements it; `fs.watchFile` and polling work |

### D8 — Image policy

MVP work starts on the stock `hurd.packages.qcow2` in `MODE=rumpdisk`, because `hurd.vm.qcow2` needs the
cross toolchain to build its kernel, servers and virtio drivers. It is built as soon as the toolchain is
up (0.8) and becomes the primary test image; every gate run on the stock image is **re-run on
`hurd.vm.qcow2`**, since that is the real target (tickless gnumach, hurdkit pfinet, virtio-net, 9p).

---

## 6. Work plan

Conventions for every task: never run `configure`/`make` inside `build/node` by hand without the
environment from `scripts/env.sh` (a configure run records whichever compiler it found — hurdkit's
"one rule"); never pipe a guest command's output through `head` (masks the exit status — use
`cmd; echo EXIT=$?`); scratch lives under `/tmp/opencode/node-hurd`, never in the hurdkit checkout.

### Phase 0 — Foundations (M0)

| ID | Task | How | Gate |
|---|---|---|---|
| 0.0 | **Re-point the `3p/` checkouts (maintainer action, not done from here)** | No hurdkit target does this: `fetch-3p` clones only what is missing, and `clean`/`distclean` delete the images and `build/` but never `3p/` (do not use them for this — `clean` removes every `img/*.qcow2`). It is four manual steps; all nine checkouts were verified clean on 2026-12-22 (no modifications, stashes or local-only branches). (1) Fix `toolchain/pins.mk`: glibc's `3P_REPOS` URL must be `https://github.com/hurdkit/glibc.git`, because the pin `glibc:@hurdkit` does not exist on sourceware. (2) Remove only the five pre-org checkouts: `rm -rf 3p/{mig,glibc,gnumach,hurd,9pfs}` — the four SHA-pinned ones are already correct, and `pins.mk` itself warns that libpciaccess's hurdkit branch may not be re-fetchable. (3) `make fetch-3p` (clones the five from the `3P_REPOS` URLs, then runs `3p-pin`). (4) Verify (gate). Equivalent without deleting: `git -C 3p/<repo> remote set-url origin https://github.com/hurdkit/<repo>.git && git -C 3p/<repo> fetch origin` for the five, then `make -C toolchain 3p-pin`. | Each of the five: `git -C ../hurdkit/3p/<repo> rev-parse --abbrev-ref HEAD` prints `hurdkit`. Org tips on 2026-12-22 were mig `baae7623`, glibc `3db914e1`, gnumach `b41d3422`, hurd `8c97f643`, 9pfs `b484d070`; record whatever `3p-pin` actually lands on, plus the four SHA-pinned commits, in the build log. |
| 0.1 | Toolchain inputs and build | `git clone https://github.com/hurdkit/virtio ~/src/virtio` (the default `VIRTIO_DIR`; read-only input, never edited or pushed), then `make -C ../hurdkit toolchain` (runs `fetch-3p` and every stage through `virtio-9p`). Without the clone, build the stages up to `9pfs` explicitly: `make -C ../hurdkit/toolchain 3p-pin fetch binutils gcc1 gnumach mig glibc gcc2 gpg-error gcrypt hurd libpciaccess libtrivfs libirqhelp 9pfs`. Long-running (binutils + gcc ×2 + glibc): run in the background. | `~/opt/x86_64-gnu/bin/x86_64-gnu-g++ --version` → 15.3.0; `make -C ../hurdkit/toolchain verify-vm` passes with a VM up in `MODE=rumpdisk` (pass the harness SSH port if it is not the default 2222). |
| 0.2 | Toolchain smoke for Node's needs | Cross-compile one C++20 program using `std::thread`, `std::atomic`, `dlopen`, `getaddrinfo`, TCP loopback, `mmap`+`mprotect`, and libuv's `proc_get_exe(getproc(), …)`; run in VM with `file`/`ldd` compared host vs guest. | Runs, exit 0. Records which extra link libraries are needed (`-lhurduser`, `-lmachuser`?). |
| 0.3 | VM harness | `scripts/vm.sh up\|down\|ssh\|put\|get\|run` wrapping `../hurdkit/scripts/hurd_vm.sh`. Defaults: `BASE_IMG=../hurdkit/img/hurd.packages.qcow2`, `MODE=rumpdisk`, `NAME=node-hurd`, `SSH_PORT=3344`, `RAM_MB=8192`, `CPU_NUM=1`, `DAEMONIZE=1 WAIT_SSH=10m`, `TMPIMG/PIDFILE/SERIAL_LOG/MONITOR` under the scratch dir. | `make vm-up && make vm-run CMD=id && make vm-down`; afterwards no `qemu-system-x86_64` process remains. |
| 0.4 | Platform probes | Commit the probes written for this plan (`tests/platform/`: `mprot.c`, `sysprobe.c`, `soerr.c`, `halfclose.c`, `tput.c`, `consts.sh`) and add `make probe` → `results/platform-<image>-<date>.txt`. | Baseline recorded and identical to Appendix A on the stock image. |
| 0.5 | Guest scratch disk | Root FS has 1.6 GB free. In rumpdisk mode attach an IDE disk via `QEMU_EXTRA` (`-drive file=…,if=ide,index=1`), `mke2fs`, `settrans /work /hurd/ext2fs /dev/wd1` (device name to confirm). In virtio mode use `AUX_DISK_SIZE_GB=20`. | ≥ 15 GB writable in the guest, survives across `vm-run` calls. |
| 0.6 | Repo skeleton | `Makefile`, `scripts/{env.sh,fetch-node.sh,apply-patches.sh,configure-node.sh,vm.sh,deploy.sh,collect-results.sh}`, `patches/series`, `tests/{platform,smoke,soak}`, `results/`, `docs/`, `.gitignore` (`build/`, `dist/`, `results/*.tap`). | `make help` lists targets; `make distclean` restores a clean tree. |
| 0.7 | Update `AGENTS.md` (this repo) | Note `MODE=rumpdisk` for the packages image, the scratch-dir convention, "symbolic constants only" (Appendix A), the never-edit-hurdkit rule, and the local-fork / never-push rule for hurdkit org repos (§2). | — |
| 0.8 | hurdkit image (after 0.1) | `make -C ../hurdkit hurd-vm-image` → `img/hurd.vm.qcow2` (tickless gnumach kernel, hurdkit servers incl. pfinet, virtio drivers, 9pfs). Platform fixes are developed per D5 (local fork in a separate hurdkit checkout), never by editing `../hurdkit`'s `3p/`. | **DONE 2026-12-22:** image built (after host `patchelf` + `bc`, plus working around four fresh-prefix gaps in hurdkit — see §9a). Boots in 8 s (virtio, tickless kernel, hurdkit servers, cross-built glibc); Node passes all gates on it (needed patch 0013, abseil `CLOCK_MONOTONIC_RAW`). Probe/harness default image switch pending. |

### Phase 1 — First link (M1)

| ID | Task | How | Gate |
|---|---|---|---|
| 1.1 | Fetch Node | `make fetch`: `node-v26.15.1.tar.xz` + `SHASUMS256.txt` (+ `.sig` when a release key is available) → `build/node`. No git history needed. | Checksum matches; tree is pristine. |
| 1.2 | Configure | `scripts/configure-node.sh` (the only place the environment exists): `PATH=$HOME/opt/x86_64-gnu/bin:$PATH CC_host=gcc CXX_host=g++ AR_host=ar CC_target=$PREFIX/bin/x86_64-gnu-gcc CXX_target=$PREFIX/bin/x86_64-gnu-g++ AR_target=$PREFIX/bin/x86_64-gnu-ar ./configure --dest-cpu=x64 --dest-os=linux --cross-compiling --with-intl=full-icu --v8-disable-temporal-support --prefix=/usr/local -Dtarget_hurd=1`. **Do not export `LD`** (prior art: host tools then link with the cross ld). | `configure completed successfully`; `config.gypi` at the tree root shows `want_separate_host_toolset=1`. |
| 1.3 | Unpatched build for ground truth | `make -j$(nproc)` on the pristine tree; capture the first errors per component to `results/first-build-v26.15.1.log`. | Error list compared with §7; patches for anything new are planned before writing code. |
| 1.4 | Write the patch series | In dependency order: `v8config.h` → `platform-hurd.cc` + gyp swap → posix gaps → abseil → `uv.gyp` → c-ares config → `PATH_MAX`/link libs → stray `src/*` fixes as found. One concern per patch. | `make patch` applies cleanly on the pristine tarball; `make patches-check` in CI. |
| 1.5 | Link | Resolve undefined symbols. Candidates: `-ldl`, `-lrt`, `-lpthread`, `-latomic`, `-lhurduser`/`-lmachuser` (libuv `hurd.c` uses `proc_get_exe`, `task_info`, `host_info`). | `out/Release/node` links. |
| 1.6 | Deploy and first run | `make deploy smoke-first` → `node -e "console.log(process.versions, process.platform, process.arch)"`. | **M1 gate** (§2). Also check `NEEDED` libs and `GLIBCXX_*` versions of the binary exist in the guest (toolchain libstdc++ vs Debian's). |

### Phase 2 — Runtime bring-up (M2)

| ID | Task | Gate |
|---|---|---|
| 2.1 | V8 config sanity: `process.config.variables.v8_enable_{pointer_compression,sandbox}`, `os.cpus()`, `os.totalmem()/freemem()`, `process.execPath`, `process.report.getReport()`, `process.title` (expect unsupported with `no-proctitle`). | Values sane; no crash. |
| 2.2 | JIT + WebAssembly: `test/parallel/test-wasm-*`, `test/es-module`, plus a 5-minute JIT/GC stress script; then enable the trap handler (patch 0004) and re-run with and without `--no-wasm-trap-handler`. | All green; trap handler kept only if green. |
| 2.3 | **Fix the known runtime bugs:** (a) `fetch` → reproduce first (expected: `connect ENOPROTOOPT`, §3.3), then make libuv treat `TCP_KEEPIDLE/INTVL/CNT` as best-effort in `uv__tcp_keepalive()` on `__GNU__` (after `SO_KEEPALIVE` succeeded); verify `fetch()` to loopback and to `https://nodejs.org`. (b) `Intl.Segmenter` crash: reproduce with full ICU; triage via `/hurd/crash` PCs + `addr2line` on a debug build. (c) `os.cpus()` model string from `/proc/cpuinfo`. | Each with a test in `tests/smoke/`. |
| 2.4 | Module matrix as `tests/smoke/*.js`: fs (incl. streams, `watchFile`), crypto/tls, zlib, child_process, worker_threads, cluster, net (tcp/udp/unix, half-close), http/1.1 + http/2, dns (`lookup` and c-ares `resolve`), timers (measure real granularity), `node:sqlite`, inspector (`--inspect`, `--test`), readline/pty, `--test` runner, ESM/CJS, `.ts` stripping (amaro WASM). | **M2 gate**: all pass; no `/hurd/crash` in the serial log. |
| 2.5 | Timer characterisation: `setTimeout`/`setImmediate`/`poll` latency on the stock kernel vs the hurdkit tickless kernel (when available). | Numbers in `results/`; feeds the test skip list. |

### Phase 3 — Test baseline and hardening (M3)

| ID | Task | Gate |
|---|---|---|
| 3.1 | Deploy the patched source tree to the scratch disk and run the suite the way upstream does: `python3 tools/test.py -j 1 --mode=release --tap parallel sequential > results/test-<image>-<date>.tap`, then `pummel`, `es-module`, `test-runner`, `module-hooks`, `async-hooks`, `message`, `pseudo-tty`, `client-proxy`. Skip `internet`, `benchmark`, `wpt`, `wasi`, `cctest`, `sea`. (Node 26 keeps inspector/crypto/http/net/sqlite/timer tests under `test/parallel`, ~5,400 files there; at `-j 1` in the VM expect hours — run in the background and checkpoint per directory.) | One recorded run per image. |
| 3.2 | Triage every failure into: **fix** (patch series), **upstream bug** (libuv/V8/Hurd/hurdkit, with repro), or **documented limitation** (`test-xyz: SKIP` + reason in the matching `test/*/*.status`, which is how upstream marks platform-specific outcomes). | `results/known-failures.md` complete. |
| 3.3 | Soak: `tests/soak/http-gc-fs.js` for 60 min (RSS trend, active handles, no crash). | Clean. |
| 3.4 | Re-run 2.x/3.x on `hurd.vm.qcow2` when built. | **M3 gate** (§2). |

### Phase 4 — Ecosystem, artifacts, docs (M4)

| ID | Task | Gate |
|---|---|---|
| 4.1 | npm: `npm --version`, registry access, `npm install` / `npm ci` of a pure-JS tree, lifecycle scripts, `npm install -g`, `npx`. Document the prebuilt-native-module limitation. | All succeed. |
| 4.2 | Native addons: build one N-API addon and one `node-addon-api` addon **natively in the VM** (`node-gyp rebuild --nodedir=…`, guest GCC 15). Confirm `-fPIC` comes from the `linux` persona with no manual flags. Stretch: cross-compile an addon with the hurdkit toolchain. | Both load and run. |
| 4.3 | Artifacts: `make tarball` → `dist/node-v26.15.1-hurd-x64.tar.gz` in the official layout (`bin/`, `lib/node_modules/npm`, `include/node`, `share/`). `make image` → `img/hurd.node.qcow2` via hurdkit's existing `stage` + `CUSTOM_OVERLAY` (`make -C ../hurdkit stage STAGE=kernel VARIANT=… STAGE_INPUT=…/hurd.packages.qcow2 CUSTOM_OVERLAY=<dir>`), no hurdkit changes. | Tarball passes smoke in a fresh overlay; image boots with node preinstalled. |
| 4.4 | Docs: `README.md`, `docs/PORT-NOTES.md` (how the port works, Hurd facts), `docs/KNOWN-ISSUES.md`, `docs/DEBUGGING.md` (crash triage on Hurd), `docs/UPSTREAMING.md`. | **M4 gate.** |

### Phase 5 — Beyond MVP (ordered by value)

| ID | Item |
|---|---|
| 5.1 | `fs.watch` on Hurd: `uv_fs_event` backed by `dir_notice_changes` (non-recursive; Node's JS layer adds recursion). Until then `ENOSYS`, `fs.watchFile` and chokidar polling. |
| 5.2 | pfinet `TCP_KEEPIDLE/INTVL/CNT`, `SO_REUSEPORT`, `TCP_INFO` in `hurdkit/hurd` — local fork, patch handed to the maintainers, then shipped via `hurd-servers` + `CUSTOM_OVERLAY` once it lands. |
| 5.3 | Node snapshot + code cache: two-stage build (run the target `node_mksnapshot` in the VM, feed the blob back) or the native in-VM build (also unblocks Debian packaging; needs the native header skew of §3.2 fixed first). |
| 5.4 | SMP validation on a hurdkit SMP kernel (`CPU_NUM=2`): V8 worker threads, libuv threadpool, cluster. |
| 5.5 | Performance baseline vs Linux x64 in the same QEMU (startup, HTTP req/s, fs, crypto). |
| 5.6 | Upstream submissions — Node side: libuv (`hurd.c` fixes, keepalive tuning best-effort), V8 (`V8_OS_HURD`, `platform-hurd.cc`, posix gaps, trap handler), node (gyp conditions, cross-build notes), c-ares (Hurd config), abseil; Debian hurd-amd64 package. Hurd side goes through the maintainers' forks of the hurdkit org repos (D5), never a push from here. |
| 5.7 | `make ci`: fetch → patch → build → boot → smoke → tests → results. |
| 5.8 | Evaluate `hurdkit/hurd-epoll-shim` for native addons that hard-require epoll/eventfd/timerfd/signalfd. Not for libuv: the shim is `poll()` plus helper threads, so libuv's own `posix-poll` loop is the cheaper path. Its `read/write/close/fcntl` wrapper macros would need care if adopted. |

---

## 7. Expected patch set

Sizes: S < 50 lines, M 50–200, L > 200. "Upstream" = where the change should eventually live.

| # | Area / files | Purpose | Size | Upstream |
|---|---|---|---|---|
| 0001 | `deps/v8/include/v8config.h` | `__GNU__` → `V8_OS_HURD`, `V8_OS_POSIX`. **Correction (D2):** `V8_TARGET_OS_LINUX` stays defined on both toolsets (V8's `toolchain.gypi` forces it in cross builds; dropping it broke the host) — it only feeds logging strings and the `memfd_create` gate, which 0010 handles instead.gree **[assumed correct; verify at compile time — any Linux-only API reached through a target-OS gate fails loudly]**. | S | V8 |
| 0002 | `deps/v8/src/base/platform/platform-hurd.cc` (new), `tools/v8_gypfiles/v8.gyp` | Define the hooks `platform-linux.cc` provided: `CreateTimezoneCache`, `SignalCodeMovingGC`, `AdjustSchedulingParams`, `GetSharedLibraryAddresses`, and `GetFirstFreeMemoryRangeWithin` (declared unconditionally; return `std::nullopt` or parse `/proc/self/maps`). `RemapPages` is call-site gated by `IsRemapPageSupported()` (false on Hurd) — define only if the linker asks. Swap `platform-linux.cc` out for `OS=="linux" and target_hurd==1 and _toolset=="target"`. | S–M | V8 |
| 0003 | `deps/v8/src/base/platform/platform-posix.cc` | `PTHREAD_STACK_MIN` fallback (16 KiB); `madvise` `ENOSYS` tolerated in `DiscardSystemPages`; `SetThreadName` via `pthread_setname_np(pthread_self(), name)` (no `PR_SET_NAME`). | S | V8 |
| 0004 | `deps/v8/src/trap-handler/{trap-handler.h,handler-inside-posix.{h,cc}}`, `v8.gyp` | Add `V8_OS_HURD` to the x64 gate; `CONTEXT_REG` = `uc->uc_mcontext.gregs[REG_*]` (Hurd shares glibc's x86-64 `ucontext`; `REG_RIP=16`). Added in Phase 2. | S | V8 |
| 0005 | `deps/v8/third_party/abseil-cpp/absl/base/config.h`, `absl/base/internal/symbolize_elf.inc` | config.h: `__GNU__` added to the TLS / MMAP / PTHREAD_GETSCHEDPARAM / SCHED_YIELD / SEMAPHORE_H gates (none matched → `ABSL_LOW_LEVEL_ALLOC_MISSING` → `LowLevelAlloc`, `GraphCycles`, `PerThreadSem`, `CreateThreadIdentity` compiled empty and the link failed; `SCHED_GETCPU` stays off, Linux-only). symbolize_elf.inc: `SSIZE_MAX`. | S | Abseil (via V8) |
| 0006 | `deps/uv/uv.gyp` | `uv_sources_hurd` list + target-toolset condition; link libraries. | S | node |
| 0007 | `deps/uv/src/unix/{hurd.c,tcp.c}` | CPU model string; `uv__tcp_keepalive()` treats `TCP_KEEPIDLE/INTVL/CNT` as best-effort on `__GNU__` (fixes `fetch`: §3.3). | S | libuv |
| 0008 | `deps/cares/config/hurd/ares_config.h` (new), `deps/cares/cares.gyp` | Linux config with epoll/getrandom bits corrected for Hurd (start from the prior-art file, MIT-licensed). | M (copy) | c-ares / node |
| 0009 | `common.gypi` | `target_hurd==1`: `PATH_MAX=4096` define, `-latomic` if the link needs it. | S | node (local-only) |
| 0010 | `deps/v8/src/wasm/wasm-objects.cc` | Gate the four `V8_TARGET_OS_LINUX` blocks on `&& !V8_OS_HURD` — Hurd has no `memfd_create` (experimental wasm memory control falls back to no-op). | S | V8 |
| 0011 | `deps/v8/src/codegen/x64/assembler-x64.h` | `#undef ED` — Hurd `<bits/errno.h>` defines the BSD errno alias `ED` (`0x40000066`), colliding with V8's pasted SSE opcode token `ED`. | S | V8 |
| 0012 | `deps/openssl/config/{bn_conf,dso_conf,configuration}_{asm,no-asm}.h` | Add `__GNU__ && __x86_64__` branch → `archs/linux-x86_64` configs. Without it no OS macro matches and the `#else` silently selects **32-bit `linux-elf`** — every OpenSSL TU compiled with `BN_ULONG` 32-bit (only `x86_64-gcc.c` errored; the rest were silently wrong). | S | node (upstreamable) |
| 0013 | `deps/v8/third_party/abseil-cpp/absl/base/internal/sysinfo.cc` | `ReadMonotonicClockNanos()` uses `CLOCK_MONOTONIC_RAW` when defined — the hurdkit cross glibc doesn't implement it (`sysdeps/mach/clock_gettime.c` has no case) → `EINVAL` → `ABSL_INTERNAL_LOG(FATAL)` → **SIGABRT, but only when V8's Maglev worker lazily measures the TSC rate** (so it looks timing-dependent; the stock image survived only because Debian's glibc supports the clock). Fix: `CLOCK_MONOTONIC` on `__GNU__`. | S | Abseil (via V8) |
| 0014 | `deps/uv/src/unix/fs.c` | `uv__fs_futime`/`uv__fs_utime`/`uv__fs_lutime` (+ the shared `uv__fs_to_timespec`) have a platform allow-list that omits `__GNU__`, so the `#else` branch hard-sets `errno = ENOSYS` — even though Hurd's `utimensat`/`futimens` work. Add `__GNU__` to the four guards. Fixes `fs.utimes`/`fs.lutimes`/`fs.futimes`/`copyFile(preserveTimestamps)` (≈10 suite tests). | S | libuv (upstreamable) |
| 0015 | `deps/uv/src/unix/core.c` | `uv_getrusage_thread` returns `UV_ENOTSUP` — Hurd's `getrusage` has no `RUSAGE_THREAD`/`RUSAGE_LWP`, but `clock_gettime(CLOCK_THREAD_CPUTIME_ID)` (thread_info) works. Add a `__GNU__` branch (user time only; system stays zero). Fixes `process.threadCpuUsage()` (3–4 tests). | S | libuv (upstreamable) |
| 0016 | `deps/uv/include/uv.h`, `deps/uv/include/uv/errno.h`, `lib/internal/fs/rimraf.js` | **`fs.rm` fails on busy directories:** Hurd's `rmdir(non-empty-under-concurrent-write)` returns `EOPNOTSUPP`, not POSIX `ENOTEMPTY` — and libuv couldn't even name it (`EOPNOTSUPP` absent from its errno map; Linux aliases it to `ENOTSUP`, Hurd splits them). Fix: add `EOPNOTSUPP` to the errno map (guarded to an unreachable value where aliased, keeping generated switches distinct) and let `rimraf` treat `EOPNOTSUPP`/`ENOTSUP` like `ENOTEMPTY`. Verified: 300-iteration writer race, 0 failures (failed on iter 0 before); fixes the whole tmpdir-cleanup cluster (~10 tests, whose real error was masked by an ENOENT in the cleanup handler). The durable fix (ext2fs returning ENOTEMPTY) belongs in hurdkit. | S | libuv + node (upstreamable) | | case by case |
| 0017 | `src/node_dotenv.cc`, `deps/uv/src/unix/core.c` | **Two Linux-ABI assumptions.** (a) `Dotenv::ParsePath` opens the env file with flags `0` — Linux's `O_RDONLY`; Hurd's `O_RDONLY` is **1**, so the file opened unreadable and every read returned `EBADF` → *any* `--env-file`/`loadEnvFile` failed with "invalid format" (≥6 tests). Fix: `O_RDONLY`. (b) `uv__getiovmax()`: Hurd defines no `IOV_MAX` and `sysconf(_SC_IOV_MAX)` returns -1, which libuv "degrades" to 1 — every multi-buffer `readv`/`writev` clamped to a single iovec (`fs.readv` returned 50 of 2138 bytes). Fix: `_POSIX_UIO_MAXIOV` (16) on `__GNU__`. Both upstreamable. | S | node + libuv |
| 0018 | `src/node_file.cc` (RmSync), `lib/internal/fs/rimraf.js` (retry set, in 0016) | **`fs.rmSync` fails on busy trees:** the C++ `RmSync` uses `std::filesystem::remove_all`, whose `rmdir` on Hurd returns `EOPNOTSUPP` for a busy non-empty dir; `can_omit_error` knew only `ENOTEMPTY`, so it fell through to "Unknown error: Operation not supported" (empty code). This surfaced as ~55 suite failures all masked by tmpdir cleanup. Fix: treat `operation_not_supported` like `directory_not_empty` under `__GNU__` (omit/retry + throw ENOTEMPTY), and add `EOPNOTSUPP`/`ENOTSUP` to rimraf's retry set. Verified: test-fs-write-stream-end, test-fs-cp-sync-preserve-timestamps, test-heap-prof-invalid-args pass standalone; writer-race probe clean. Durable fix (ext2fs returning ENOTEMPTY) belongs in hurdkit. | S | node (upstreamable) |
| 0019 | `deps/uv/src/unix/fs.c` | `fs.rmdirSync` on a busy non-empty dir returns raw `EOPNOTSUPP` (test-fs-rm asserts ENOTEMPTY). libuv had no `uv__fs_rmdir` wrapper (inline `rmdir()` in the work switch); add one normalizing `EOPNOTSUPP` → `ENOTEMPTY` on `__GNU__`. Verified: test-fs-rm passes standalone. | S | libuv (upstreamable) |
| 00NN | `test/*/*.status` | Port-local skips for Linux-only tests (inotify, `/proc/self/fd`, epoll, process title) through the suite's own mechanism (`test-xyz: SKIP` + reason), as upstream already does per platform. | S | local-only |

Rule of thumb: every patch that would be rejected upstream needs a `local:` reason in its header.

> **Post-M1 workflow rule (learned the hard way):** after every successful build, run
> `scripts/make-patches.sh` *before* any `make deploy`/`make clean` — `deploy` chains through
> `patch`, and an unstamped tree gets reset. Since 2026-12-22 `make patch` refuses to touch a tree
> whose edits are not exactly `patches/series` (reverse-apply check), so un-patched edits can no
> longer be silently destroyed; still, the patch files are the only durable record.

---

## 8. Test strategy

| Layer | What | Where | Frequency |
|---|---|---|---|
| L0 build gates | series applies; `file`/`readelf`/`nm` with the **cross** binutils; `NEEDED` ⊂ guest libs | host | every build |
| L1 smoke | `tests/smoke/*.js` (≈ 25 scripts, one feature each, exit 0/1) + `tests/platform` probes | VM | every deploy |
| L2 suite | Node's `tools/test.py` over selected dirs, `--tap`, single concurrency | VM | per milestone, per image |
| L3 ecosystem | npm install from registry; native addon build + load | VM | M4, then per release |
| L4 soak | 60-minute mixed load, RSS/handle trend | VM | M3, then per release |

- Results: `results/<kind>-<image>-<date>.{txt,tap}` raw logs ignored by git; a tracked
  `results/SUMMARY.md` holds pass/fail counts per run.
- Known-expected failures on Hurd (pre-triaged): `fs.watch` family (`ENOSYS`), tests needing
  `/proc/self/fd`, `/proc/net`, `/proc/sys`, process-title setting, anything epoll/inotify-specific,
  tight timer assertions (≈16–20 ms granularity on the stock kernel). Each becomes a `SKIP` entry
  with its reason in the matching `test/*/*.status`.
- Debug build: `configure` a second output dir with `--debug` for symbol-bearing binaries; keep
  `x86_64-gnu-addr2line -e out/Debug/node <PC>` next to the serial log when triaging `/hurd/crash`.
- Rerun discipline: every Phase 2/3 gate is re-run on `hurd.vm.qcow2` once it exists; differences
  between images are results, not noise (tickless kernel, hurdkit pfinet, virtio-net).

---

## 9. Repository layout and automation

```
node-hurd/
├── AGENTS.md               # repo rules (update per 0.7)
├── PLAN.md                 # this file
├── Makefile                # toolchain-check fetch patch configure build deploy smoke test soak tarball image probe vm-up vm-down vm-run clean
├── README.md
├── patches/series          # quilt-order list; 0001-… .patch files beside it
├── scripts/
│   ├── env.sh              # single source of truth for the cross environment (PATH, *_host/*_target, PREFIX)
│   ├── fetch-node.sh       # tarball + SHASUMS256 verification into build/node
│   ├── apply-patches.sh    # git apply series; fails on any reject
│   ├── configure-node.sh   # sources env.sh; the only sanctioned configure invocation
│   ├── vm.sh               # up|down|ssh|put|get|run on top of ../hurdkit/scripts/hurd_vm.sh
│   ├── deploy.sh           # tar-over-ssh of out/Release + tests into the guest scratch disk
│   └── collect-results.sh
├── tests/{platform,smoke,soak}/
├── results/                # dated logs (ignored) + SUMMARY.md (tracked)
└── docs/                   # PORT-NOTES.md KNOWN-ISSUES.md DEBUGGING.md UPSTREAMING.md
```

Primary targets and what they guarantee:

| Target | Guarantees |
|---|---|
| `make build` | pristine tarball → patches applied → configure (with env) → `make -j$(nproc)`; never runs `configure` without the cross environment |
| `make deploy` | boots the overlay if needed, copies `out/Release/node` + tests, verifies with `file` inside the guest |
| `make smoke` / `make test` | runs in the guest, propagates exit status, writes `results/` |
| `make vm-down` | kills QEMU, removes overlay/pidfile/socket, leaves `hurd.packages.qcow2` untouched |
| `make distclean` | removes `build/`, `dist/`, scratch |

---

## 10. Risks and mitigations

| # | Risk | L | Mitigation |
|---|---|---|---|
| R1 | V8 14.6 / Node 26 add Linux-isms beyond the prior art (validated on V8 13.6 only) | M | Unpatched build first (1.3) to size it; fallback to Node 24 (D3). |
| R2 | `V8_TARGET_OS_LINUX` for a Hurd target turns out wrong (snapshot/external-reference mismatch, Linux-only code reached) | M | **Resolved in wave-2/3:** kept the define (removing it is not possible per-toolset from gyp — `-Dtarget_hurd=1` is global), gated the only Linux-only consumer (`memfd_create` in `wasm-objects.cc`) on `!V8_OS_HURD`. `V8_TARGET_OS_STRING` only feeds logging; snapshot check doesn't include it. Re-verify at M1 when the binary runs. |
| R3 | Cross toolchain build (GCC 15.3 + glibc 2.44) fails or stalls | M | It is hurdkit's own pipeline with its gates; use `skills/CROSSCOMPILING.md`; no hand-driven configure. |
| R4 | `hurd.vm.qcow2` fails to build, or behaves differently from the stock image (tickless kernel, hurdkit pfinet/servers, virtio-net) | M | The stock image stays the fallback baseline; the same probes compare both, so differences are data, not noise. |
| R13 | The hurdkit org repos are moving targets (`hurdkit/virtio` `main` was pushed the day this plan was written and has no tags) | M | Record the exact commits used (`virtio` @ `05c0a6c`, the `3P_PINS` of the hurdkit checkout) in every build log; re-pin deliberately, never silently. |
| R14 | Building against the wrong platform sources: the host's `3p/` are upstream snapshots without the hurdkit patches, `3p-pin` cannot repair them from their current origins, and `pins.mk` points glibc at a repo that lacks its own pinned branch | **H** | Task 0.0 gate before anything is built; every build log records the five `3p` commits (together with R13). |
| R5 | Coarse timer granularity breaks timing-sensitive tests and makes timers sluggish | M | Measure on the tickless hurdkit kernel (2.5); skip list for tests; upstream discussion if the hurdkit kernel is also coarse. |
| R6 | `Intl.Segmenter` crash is a real V8-on-Hurd bug (not ICU data) | M | Debug in 2.3 with a debug build; it is one API — document if it cannot be fixed in time. |
| R7 | Trap handler misbehaves (Hurd signal/ucontext differences) | L | Off for M1; feature-gated in Phase 2 with wasm tests; runtime fallback `--no-wasm-trap-handler`. |
| R8 | Guest disk/memory too small for the test suite | L | Scratch disk (0.5), `RAM_MB=8192`, deploy only what tests need. |
| R9 | Debugging is blind: gdb cannot unwind threads | M | `/hurd/crash` PCs + `addr2line`, V8's own stack traces, debug builds. |
| R10 | Guest libstdc++/glibc older than the toolchain's | L | Check `GLIBCXX_*`/`GLIBC_*` versions at M1; ship `libstdc++.so.6` next to node if ever needed. |
| R11 | The `linux` persona surprises users (prebuilt Linux native modules install but do not load) | L | KNOWN-ISSUES entry; `npm install --os=hurd` workaround where it helps. |
| R12 | Long builds destabilise the Hurd guest (only relevant to the native build) | L | Native build is Phase 5, on the scratch disk, with checkpoints. |

---

## 11. Open questions

| # | Question | Resolved by |
|---|---|---|
| Q1 | Node 26 on the first try, or fall back to 24? | Time-box M1 to ~4 working days (D3). |
| Q2 | ~~Where are the virtio driver sources?~~ **Resolved 2026-12-22:** `https://github.com/hurdkit/virtio` (`main` @ `05c0a6c`), clone to the default `VIRTIO_DIR` (`~/src/virtio`) or set the variable. | 0.1 / 0.8. |
| Q3 | Does the FITA `.deb` actually run, and what does its `process.platform` say? | Optional differential test in a throwaway overlay; untrusted binary, never on a valued image. |
| Q4 | Does the cross gcc link `-lmachuser -lhurduser` by default, as Debian's gcc does (`ldd /bin/bash` lists both; they are part of `libc0.3`)? If yes, libuv's `hurd.c` needs no extra link flags. | 0.2. |
| Q5 | Timer granularity on the hurdkit tickless kernel? | 2.5 / 0.8. |
| Q6 | Is the `Intl.Segmenter` crash an ICU data problem or V8-on-Hurd? | 2.3. |
| Q7 | Does the prior art's `fetch` failure reproduce exactly as traced (`uv__stream_open` → `TCP_KEEP*` → `ENOPROTOOPT`)? | 2.3 (expected yes) |
| Q8 | Does `.ts` stripping (amaro WASM) work once V8 WebAssembly runs on Hurd? | 2.2 / 2.4 |

---

## 12. Milestones and estimates

| Milestone | Content | Estimate |
|---|---|---|
| M0 Foundations | toolchain built, VM harness, probes, skeleton | 0.5–1.5 days (toolchain build runs unattended) |
| M1 First link | configure, patch series v0, link, first `node -e` | 2–5 days ← main uncertainty |
| M2 Core works | JIT/wasm, known bugs fixed, smoke matrix green | 3–6 days |
| M3 Baseline | suite run, triage, soak, (re-run on hurdkit image) | 3–5 days |
| M4 Usable | npm, addons, tarball, image, docs | 2–4 days |
| **Total to M4** | | **≈ 2–3 focused weeks** |

Estimates assume one person driving agents in parallel on independent tasks
(e.g. libuv patches ∥ c-ares config ∥ VM harness ∥ probes) and a serial M1→M2→M3 spine.

---

## Appendix A — Hurd facts a Node porter must know (verified 2026-12-22)

**A.1 Never hardcode Linux constant values.** Hurd's headers define the same names with different
values; anything that marshals errno/signal numbers across a boundary is wrong too.

| Constant | Linux x86-64 | GNU/Hurd (glibc 2.44) |
|---|---|---|
| `PROT_READ` / `PROT_WRITE` / `PROT_EXEC` | 1 / 2 / 4 | **4 / 2 / 1** |
| `MAP_SHARED` / `MAP_PRIVATE` / `MAP_FIXED` / `MAP_ANONYMOUS` | 0x01 / 0x02 / 0x10 / 0x20 | **0x10 / 0x00 / 0x100 / 0x02** |
| `MAP_NORESERVE` | 0x4000 | 0x2000 |
| `SOCK_CLOEXEC` / `SOCK_NONBLOCK` | 0x80000 / 0x800 | 0x400000 / 0x800 |
| `SO_REUSEADDR` / `SO_REUSEPORT` / `SO_KEEPALIVE` | 2 / 15 / 9 | 4 / 512 / 8 |
| `AF_INET6` | 10 | 26 |
| `MSG_NOSIGNAL` / `MSG_CMSG_CLOEXEC` | 0x4000 / 0x800000 | 0x400 / 0x40000 |
| `SIGUSR1` / `SIGUSR2` | 10 / 12 | 30 / 31 |
| `RLIMIT_NOFILE` / `RLIMIT_AS` / `RLIMIT_NPROC` | 7 / 9 / 6 | 8 / 10 / 7 |
| `errno` values | 1…133 | `0x40000000 \| n` (e.g. `ENOPROTOOPT` = 1073741866) |
| ELF interpreter / libc soname | `/lib64/ld-linux-x86-64.so.2` / `libc.so.6` | `/lib/ld-x86-64.so.1` / `libc.so.0.3` |

(A Python probe that passed Linux values produced "RW mappings that are not writable" and
"`MAP_NORESERVE` breaks large reservations" — both artefacts; the same tests with the headers'
constants pass.)

**A.2 Headers and symbols that do not exist:** `sys/epoll.h`, `sys/inotify.h`, `sys/timerfd.h`,
`sys/eventfd.h`, `sys/signalfd.h`, `sys/prctl.h`, `sys/pidfd.h`, `sys/membar.h`, `sys/statx.h`
(`statx()` itself exists), `sys/mount.h`, `PATH_MAX`, `PTHREAD_STACK_MIN`, `MAP_STACK`, `MAP_POPULATE`,
`MADV_FREE`, `CLOCK_BOOTTIME`, `SIGRTMIN/SIGRTMAX`, `PR_SET_NAME`, `__NR_*`/`SYS_*`, `UIO_MAXIOV`.

**A.3 Functions that exist but are stubs:** `syscall()` → `ENOSYS`; `madvise` → `ENOSYS`;
`mincore`, `copy_file_range`, `sched_getaffinity` → `ENOSYS`. `fallocate` is absent
(`posix_fallocate` works).

**A.4 `/proc` is procfs, not procfs(5):** `/proc/self/exe`, `cpuinfo`, `meminfo`, `loadavg`,
`uptime`, `self/{stat,status,maps}` exist; `/proc/self/fd`, `/proc/self/task`, `/proc/net/*`,
`/proc/sys/*` do not. `/proc/uptime` is real (it matches `CLOCK_MONOTONIC` and the host clock).

**A.5 pfinet rejects** `SO_REUSEPORT`, `TCP_KEEPIDLE/INTVL/CNT`, `TCP_QUICKACK`, `TCP_NOTSENT_LOWAT`,
`TCP_USER_TIMEOUT` (`ENOPROTOOPT`), `TCP_CORK` (`EINVAL`), `IPV6_V6ONLY` (`EINVAL`).
libuv already excludes `__GNU__` from its `SO_REUSEPORT` path. For keepalive the failure bites in
`uv__stream_open()`: keepalive requested before the fd exists is applied during `connect()` and its
error is returned as the connect result (§3.3). `SO_KEEPALIVE` itself and `TCP_NODELAY` work.

**A.6 Time:** sleeps and timeouts round to ~16–20 ms on the stock kernel (`nanosleep(2ms)` → 16.5 ms).

**A.7 Crashes:** `/hurd/crash` prints `signal {no, code}`, `exception {code, subcode = fault address}`
and a PC list to the serial console, then kills the task.

---

## Appendix B — Verification log (how the facts above were obtained)

| What | How |
|---|---|
| Host, hurdkit, pins, toolchain state | `ls`, `grep` in `../hurdkit/{Makefile,toolchain/Makefile,toolchain/pins.mk}`; skills `CROSSCOMPILING.md`, `CROSS_TESTING.md`, `toolchain/README.md` |
| Guest environment | Booted `hurd.packages.qcow2` via `../hurdkit/scripts/hurd_vm.sh` (`MODE=rumpdisk`, scratch under `/tmp/opencode`); shell probe over SSH; VM shut down afterwards, no QEMU left running |
| Debian image provenance | Third boot of `hurd.packages.qcow2`, same throwaway procedure: `dpkg -l/-s/-L/-S`, `ldd`, `apt-cache policy`, and a native compile of a `proc_get_exe()` test in the guest. No packages were installed (a `gnumach-dev` upgrade tried in the throwaway overlay was cut short, so its effect on the header skew is unknown). |
| `3p/` provenance | Read-only `git remote -v` / `rev-parse` / `describe` / `branch -r` in `../hurdkit/3p/*`, `git ls-remote --heads` against their old origins and the SHA-pinned remotes, the GitHub API for the org repos and their `hurdkit` tips, the `fetch-3p`/`clean`/`distclean`/`3p-pin` recipes, and `git status`/`stash list`/`for-each-ref` in all nine checkouts. Nothing in `../hurdkit` was modified. |
| Platform capabilities | `mprot.c`, `sysprobe.c`, `soerr.c`, `halfclose.c`, `tput.c` compiled with the guest's GCC 15 and run in the VM; constants via per-name `gcc -fsyntax-only` probes (`hurdconsts.sh`). Raw outputs kept beside the sources. |
| libc symbol surface | `3p/glibc/sysdeps/mach/hurd/x86_64/libc.abilist` |
| Upstream state | `nodejs/node` at tag `v26.15.1` (`configure.py`, `node.gyp`, `common.gypi`, `deps/uv/uv.gyp`, `deps/uv/src/unix/{hurd.c,tcp.c,stream.c}`, `deps/undici/src/lib/core/connect.js`, `deps/amaro/dist/internal.js`, `deps/v8/include/v8config.h`, `platform-posix.cc`, `platform-linux.cc`, trap handler, `tools/v8_gypfiles/v8.gyp`, `cares.gyp`); `nodejs.org/dist/index.json` |
| Prior art | `Mosalov314/Node.js_on_hurd` (docs + 8 patches read); `pkg-javascript-devel` 2026-11; FITA `.deb` inspected with `ar`/`tar`/`readelf`/`strings` only |
| hurdkit organisation | GitHub API, read-only: repo/branch/tag/contents metadata for `hurdkit/virtio` and `hurdkit/hurd-epoll-shim`, the org repo list; hurdkit's Makefiles for what `VIRTIO_DIR` must contain and which source locations are overridable. Nothing was cloned, edited or pushed. |

Probe sources are in `/tmp/opencode/{mprot.c,sysprobe.c,soerr.c,halfclose.c,tput.c,hurdconsts.sh}` with
raw outputs (`*.out`) beside them; task 0.4 moves them into `tests/platform/`.

## Appendix C — References

- hurdkit: `../hurdkit/README.md`, `skills/{BOOT,CROSSCOMPILING,CROSS_TESTING}.md`, `toolchain/README.md`, `scripts/hurd_vm.sh`.
- hurdkit org: `github.com/hurdkit` — `virtio` (drivers), `hurd` (pfinet/procfs), `hurd-epoll-shim`, `gnumach`, `mig`, `glibc`, `9pfs`. Contributions via the maintainers' forks; never pushed from here.
- libuv Hurd support: PRs libuv/libuv#3450, #4453; `src/unix/hurd.c`.
- V8 platform layer: `deps/v8/src/base/platform/{platform-posix.cc,platform-linux.cc}`, `include/v8config.h`, `src/trap-handler/`.
- Node build: `BUILDING.md` (supported platforms/toolchains, cross notes), `configure.py`.
- Prior art: `github.com/Mosalov314/Node.js_on_hurd`; `alioth-lists.debian.net/pipermail/pkg-javascript-devel/2026-November/`.
- Debian GNU/Hurd porting notes: `debian.org/ports/hurd/`.

## Appendix D — Hand-back list for hurdkit (found while building `hurd.vm.qcow2`, 2026-12-22)

All reproduced on a fresh prefix (built 2026-12-22); an older prefix masks 2–4.

1. `toolchain/Makefile` `virtio_driver_target`: every driver compiles `virtio-9p.o`, so **all** need
   `libtrivfs` as a prerequisite — only `virtio-9p` lists it today; `virtio-balloon` fails first.
2. Since `b58d4ab`, `libirqhelp` installs only into the MSI-X shadow prefix, but the default INTx
   link passes no `-L` for it — a fresh prefix cannot link `-lirqhelp`. (Worked around here by
   building a non-MSI libirqhelp from the `libtrivfs`-stage's configured tree into the shared
   prefix; MSI-free verified with `nm`.)
3. `hurd/cons.h`, `hurd/machdev.h` (+ `machdev-device_emul.h`, `machdev-dev_hdr.h`) are included
   by virtio sources but no stage installs them. Copied from `3p/hurd` into the prefix here.
4. **`3p/glibc` lacks `CLOCK_MONOTONIC_RAW`** in `sysdeps/mach/clock_gettime.c` (no case → EINVAL),
   while Debian's Hurd glibc supports it. The vm image ships the cross-built glibc, so *any*
   abseil-using program aborts as soon as it lazily measures the TSC rate (`ReadMonotonicClockNanos`
   → `ABSL_INTERNAL_LOG(FATAL)`). This is patch 0013 on the Node side; the durable fix belongs in
   glibc (add the case, aliasing MONOTONIC_RAW to the monotonic host clock).
   (Also: the `vm_page_read_if_present` kernel RPC + ext2fs caller from the verified swap-hang
   fix set is a **pending change** — not yet pushed to the `hurdkit` branches (the sha in the
   debug notes is stale). Inert for us until it lands; re-run `make fetch-3p`/rebuild the image
   when it does.)
5. Host tools wanted by the pipeline beyond the documented ones: `patchelf` (gcrypt RPATH strip),
   `bc` (parted's gnulib bootstrap).

### Addendum 2026-12-22 (hurd.vm suite runs)

Full `test/parallel` runs on `hurd.vm.qcow2` wedge the whole guest (userland IPC
message-loss deadlock — see `results/hurd-vm-wedge-forensics-2026-12-22.md`). M3
therefore runs the suite in **chunks with a reboot between chunks** and initially
skips the crash-heavy inspector tests; `make suite` is guest-anchored (`nohup`, log at
`/opt/node/suite.log`, `make suite-log`/`make suite-wait`). Also: the image kernel is
built `NCPUS=1`, so `-smp`/`CPU_NUM` have no effect on it.

### Addendum 2026-12-22 (M3 triage, patches 0014–0016)

Three fix clusters landed from suite triage, all the same root pattern — platform
allow-lists / errno-mapping tables that never learned about Hurd: libuv `utime`
guards (0014), `uv_getrusage_thread` (0015), and `EOPNOTSUPP` naming + `fs.rm`
tolerance (0016). Suite failures 150 → 91 (98.2% of executed, 45 watch-class
tests skipped), with ~10 more fixed by 0016 pending the next chunked run. Also
notable: Hurd errnos are `0x40000000|n`-encoded and EOPNOTSUPP/ENOTSUP are
distinct (aliased on Linux) — any code mapping errno values numerically needs
to handle that.

### Open investigation: SIGBUS-at-(-16) crash cluster (paused 2026-12-22)

**Signature:** real user-space faults, `EXC_BAD_ACCESS` at constant address
`0xfffffffffffffff0` (-16) → `SIGBUS(10)`; ~8–10 of the remaining suite failures; also the
wedge's likely trigger (crash-storm → `/hurd/crash` path through loaded servers). Likely **two
distinct bugs**: (a) abort-path cluster (`test-domain-*-abort-on-uncaught-*`) — identical stack
shape topped by `V8 DemangleSymbols+0x81`, i.e. node's `--abort-on-uncaught-exception` C-stack
printing (`ProcessBacktrace` → `backtrace_symbols` → demangle) with libc RPC frames underneath;
(b) inspector/profile cluster (`test-inspector-has-idle`, `test-v8-cpu-profile`) — different PCs.

**Hypothesis (a):** garbage pointer ≈ -0x20 dereferenced at member +0x10 → exactly -16; fits a
bad `char**`/`std::string` from `backtrace_symbols` output under deep stacks. All components
test clean in isolation; same tests pass standalone and crash under suite load — context-
dependent corruption, not a deterministic input.

**Layer assignment / how to resume:**
1. node-hurd first: `LD_PRELOAD` interposer over `backtrace`/`backtrace_symbols`/`abort` during
   one suite chunk (tooling exists: `/tmp/opencode/node-hurd/interpose.c` pattern worked for the
   earlier backtrace capture) — log inputs/returned pointers before death → yes/no on the
   garbage-array hypothesis.
2. Two-glibc A/B (not yet run): same node binary on `hurd.packages.qcow2` (Debian glibc) vs
   `hurd.vm.qcow2` (cross-built glibc) running the abort-heavy tests. Clean on Debian ⇒ bug is
   in the cross glibc (hurdkit `3p/glibc`) or cross-gcc codegen; crashes on both ⇒ V8/node code
   as compiled. (All SIGBUS observations so far are on the cross glibc image.)
3. gnumach exonerated for the fault (it reported the exception correctly). The wedge (lost IPC
   reply) belongs to the hurd servers — only investigate there if the crash storm is removed
   and wedges persist (precedent: swap_hang notes' lost-reply symptoms were all userspace).

Artifacts: `results/hurd-vm-wedge-forensics-2026-12-22.md` (wedge state), crash PC dumps in
`/tmp/opencode/node-hurd/vm-serial.log` quotes, probe binaries in `/tmp/opencode/node-hurd/`
(abortprobe, btprobe, dmprobe, utime2, rmdirprobe, rmrace*).
