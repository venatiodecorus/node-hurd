# Port of nodejs to GNU/Hurd

- hurdkit (VM images, cross toolchain) is a tool checkout at `../hurdkit`. Never edit it from here.
- Images: `make -C ../hurdkit packages` once, which builds `../hurdkit/img/hurd.packages.qcow2`.
- Before touching the VM, load a hurdkit skill by ID:
  - `@CROSS_TESTING` to boot the VM, copy a binary in and run it
  - `@CROSSCOMPILING` to build on the host with the cross toolchain
  - `@BOOT` only when the image pipeline itself must change
- Boot throwaway VMs with `../hurdkit/scripts/hurd_vm.sh` (NAME, SSH_PORT, BASE_IMG, DAEMONIZE=1, WAIT_SSH).
  From this repo use the wrapper instead: `scripts/vm.sh` (`make vm-up`, `make vm-run CMD='...'`, `make vm-down`).
  It boots an overlay of `hurd.packages.qcow2` in `MODE=rumpdisk` — the stock image does not boot in
  virtio mode — with scratch under `/tmp/opencode/node-hurd`. Always `make vm-down` when done.
  Multiple VMs can run at once via instances (added 2026-12-22):
  - Select an instance with `VM_NAME=<name>` (alias `NAME=`; letters/digits/`.`/`_`/`-` only).
    Default is `node-hurd`: SSH port 3344, state flat under `$SCRATCH` — behaviour unchanged.
    A named instance keeps its state under `$SCRATCH/<name>/` (overlay `vm.snapshot.qcow2`,
    `vm.pid`, `vm-serial.log`, `vm-monitor.sock`, plus `vm.port`/`vm.meta` written at boot)
    and derives a deterministic SSH port in 3400–3799 from the name (`cksum` hash), so separate
    shells/agents agree without coordination. Set `SSH_PORT=<n>` explicitly to override the
    derivation; then pass the same `SSH_PORT=` on every later command for that instance.
  - Every subcommand acts only on the selected instance: `up`, `down`, `status`, `run`, `ssh`,
    `put`, `get`, `putdir`. `scripts/vm.sh list` (or `make vm-list`) shows all instances with
    port, up/down state, pid and base image. `down` removes only that instance's overlay/pid
    (its serial log is kept for forensics); always down every instance you booted when done.
  - Boot-time settings are per-instance env at `up` time and are recorded in the instance's
    `vm.meta`: `BASE_IMG=` (default `hurd.packages.qcow2`; `hurd.vm.qcow2` auto-selects
    `MODE=virtio`, anything else `rumpdisk`), `MODE=`, `RAM_MB=` (default 4096), `CPU_NUM=`
    (default 1; use 2 for the SMP `hurd.vm.qcow2` image), `QEMU_EXTRA=`. Changing them later
    does not reconfigure a running instance — down/up it.
  - Examples:
    ```
    VM_NAME=suite CPU_NUM=2 BASE_IMG=$HURDKIT/img/hurd.vm.qcow2 ./scripts/vm.sh up
    VM_NAME=suite ./scripts/vm.sh run 'uname -a'          # talk to that instance
    VM_NAME=suite ./scripts/vm.sh put ./out/Release/node /opt/node/bin/node
    make vm-list                                          # who is running what, where
    VM_NAME=suite ./scripts/vm.sh down
    ```
  - Higher-level targets inherit `VM_NAME` from the environment, so workloads can overlap:
    `VM_NAME=suite CPU_NUM=2 make suite` (chunked suite), `VM_NAME=soak make soak`,
    `VM_NAME=disttest make dist-test` — each boots/reboots only its own instance. Mind total
    host resources: every instance reserves `RAM_MB` and `CPU_NUM` vCPUs.
  - If `up` reports the port already answers SSH but the instance has no live qemu, another
    instance (or a stale VM) squats the derived port — pick a different name or set `SSH_PORT=`.
- Cross builds only through `make` (`scripts/env.sh` + `scripts/configure-node.sh`): configure records
  whichever compiler it finds, so never run configure or make by hand inside `build/` without that environment.
- The Node source tree under `build/` is throwaway. Every change to it lives in `patches/` (applied in
  `patches/series` order by `make patch`); produce patches with `git diff` inside `build/<version>`.
- Hurd's ABI constants (errno, signals, `PROT_*`, `MAP_*`, `RLIMIT_*`) have different numeric values than
  Linux's. Use header names, never numbers (PLAN.md Appendix A).
- hurdkit org repos (`github.com/hurdkit/*`): changes are developed in a separate local fork and handed
  over as patches. Never push from here, and never edit `../hurdkit`'s `3p/` checkouts.
