# node-hurd — Node.js cross-built for GNU/Hurd x86_64 with the hurdkit toolchain. See PLAN.md.
#
# Everything that touches the cross compiler goes through scripts/env.sh; the VM is only ever
# booted through scripts/vm.sh (a throwaway overlay; the staged images are never written to).
NODE_VERSION ?= v26.15.1
JOBS         ?= $(shell nproc)
HURDKIT      ?= $(abspath ../hurdkit)
SCRATCH      ?= /tmp/opencode/node-hurd
VIRTIO_DIR   ?= $(HOME)/src/virtio
VM           := scripts/vm.sh
BUILDROOT    := build
SRC          := $(BUILDROOT)/$(NODE_VERSION)
FETCHED      := $(BUILDROOT)/$(NODE_VERSION).fetched
NODE         := $(SRC)/out/Release/node
DIST         := https://nodejs.org/dist/$(NODE_VERSION)
# The patch queue, in order. patches/series lists file names, one per line; '#' starts a comment.
PATCHES := $(addprefix $(CURDIR)/patches/,\
            $(shell sed -e 's/#.*//' -e '/^[[:space:]]*$$/d' patches/series 2>/dev/null))
# Reverse order, to verify the tree is exactly "pristine + patches/series".
REV_PATCHES := $(shell printf '%s\n' $(PATCHES) 2>/dev/null | sed -e '1!G;h;$$!d')
# Generated files inside the source tree. They are untracked there, so they are listed in
# that repo's .git/info/exclude to survive the `git clean` of a re-patch.
INNER_EXCLUDES := out/ config.gypi config.mk config.status icu_config.gypi deps/icu-tmp/ __pycache__/

.DEFAULT_GOAL := help
.DELETE_ON_ERROR:
.PHONY: help toolchain toolchain-smoke fetch patch configure node deploy smoke probe vm-up vm-down vm-list vm-run clean distclean

$(BUILDROOT):
	mkdir -p $@

help: ## show this help
	@sed -n 's/^\([a-zA-Z0-9_-]*\):[^#]*##[[:space:]]*/\1: /p' $(MAKEFILE_LIST) | column -t -s:

toolchain: ## build the hurdkit x86_64-gnu cross toolchain (clones the virtio drivers if needed)
	@[ -d "$(VIRTIO_DIR)/.git" ] || git clone https://github.com/hurdkit/virtio "$(VIRTIO_DIR)"
	@$(MAKE) -C "$(HURDKIT)" toolchain

toolchain-smoke: ## cross-compile tests/toolchain-smoke.cc with the hurdkit toolchain and run it in the VM
	@mkdir -p "$(SCRATCH)/smoke"
	. ./scripts/env.sh && cross_env && "$$CXX_target" -std=c++20 -O2 -Wall -pthread tests/toolchain-smoke.cc -o "$(SCRATCH)/smoke/smoke" -ldl -lmachuser -lhurduser
	@file "$(SCRATCH)/smoke/smoke" | sed 's/^/  /'
	$(VM) up
	$(VM) put "$(SCRATCH)/smoke/smoke" /tmp/smoke
	$(VM) run '/tmp/smoke'

# The extracted tree is made its own git repo with a single "pristine" commit: `make patch`
# resets to it before applying the series, so patching is repeatable without re-extracting.
# Node's own .gitignore keeps out/ out of that repo, so builds survive a re-patch.
$(FETCHED): | $(BUILDROOT)
	curl -fsSLo "$(BUILDROOT)/node-$(NODE_VERSION).tar.xz" "$(DIST)/node-$(NODE_VERSION).tar.xz"
	curl -fsSLo "$(BUILDROOT)/SHASUMS256.txt" "$(DIST)/SHASUMS256.txt"
	cd "$(BUILDROOT)" && grep " node-$(NODE_VERSION).tar.xz\$$" SHASUMS256.txt | sha256sum -c -
	tar -xJf "$(BUILDROOT)/node-$(NODE_VERSION).tar.xz" -C "$(BUILDROOT)"
	rm -rf "$(SRC)" && mv "$(BUILDROOT)/node-$(NODE_VERSION)" "$(SRC)"
	cd "$(SRC)" && git init -q && git add -A && git -c user.name=node-hurd -c user.email=node-hurd@localhost commit -qm "Pristine node-$(NODE_VERSION)"
	@printf '%s\n' $(INNER_EXCLUDES) > "$(SRC)/.git/info/exclude"
	@touch $@

fetch: $(FETCHED) ## download and verify the Node.js source tarball

patch: $(FETCHED) ## apply patches/series on a pristine tree (never discards foreign edits)
	@cd "$(SRC)" && \
	 if [ -n "$(REV_PATCHES)" ] && git apply --check --reverse --whitespace=nowarn $(REV_PATCHES) 2>/dev/null; then \
	   echo "patched: unchanged ($(words $(PATCHES)) patch(es))"; exit 0; \
	 elif [ -z "$$(git status --porcelain)" ]; then \
	   n=0; for p in $(PATCHES); do \
	     git apply --whitespace=nowarn "$$p" || { echo "patch failed: $$p" >&2; exit 1; }; n=$$((n+1)); \
	   done; echo "patched: $$n patch(es) applied"; \
	 else \
	   echo "source tree has edits beyond patches/series: save them with scripts/make-patches.sh, or run: make clean" >&2; exit 1; \
	 fi

configure: patch ## run Node's configure with the cross environment (scripts/configure-node.sh)
	./scripts/configure-node.sh "$(SRC)"

# Named `node`, not `build`: build/ is the directory holding the source tree.
node: configure ## cross-build Node -> $(NODE)
	$(MAKE) -C "$(SRC)" -j$(JOBS)

deploy: node ## boot the VM if needed and install the binary as /opt/node/bin/node
	$(VM) up
	$(VM) run 'mkdir -p /opt/node/bin /opt/node/tests'
	$(VM) put "$(NODE)" /opt/node/bin/node.incoming
	$(VM) run 'mv /opt/node/bin/node.incoming /opt/node/bin/node && chmod 755 /opt/node/bin/node && file /opt/node/bin/node'

smoke: deploy ## run tests/smoke/*.js in the VM
	$(VM) putdir tests/smoke /opt/node/tests/smoke
	$(VM) run 'cd /opt/node/tests/smoke && fail=0; for t in *.js; do if out=$$(/opt/node/bin/node $$t 2>&1); then echo "PASS $$t"; else echo "FAIL $$t (exit $$?)"; echo "$$out" | tail -8 | sed "s/^/      /"; fail=1; fi; done; exit $$fail'

SUITE_DIRS ?= test/parallel
SUITE_JOBS ?= 4

suite: deploy ## launch Node's own test suite inside the VM (nohup; watch with: make suite-log)
	$(VM) run 'command -v python3 >/dev/null || { echo "guest lacks python3" >&2; exit 1; }'
	$(VM) run 'mkdir -p /opt/node/out/Release && cp /opt/node/bin/node /opt/node/out/Release/node && chmod 755 /opt/node/out/Release/node'
	$(VM) putdir "$(SRC)/test" /opt/node/test
	$(VM) putdir "$(SRC)/tools" /opt/node/tools
	$(VM) run 'cd /opt/node && rm -rf test/tmp suite.log suite.exit && nohup sh -c "python3 tools/test.py -p tap -j $(SUITE_JOBS) $(SUITE_DIRS) > suite.log 2>&1; echo $$? > suite.exit" >/dev/null 2>&1 & echo "suite launched: dirs=$(SUITE_DIRS) jobs=$(SUITE_JOBS); watch: make suite-log"'

suite-log: ## tail the in-VM suite run
	$(VM) run 'tail -25 /opt/node/suite.log 2>/dev/null; if [ -f /opt/node/suite.exit ]; then echo "FINISHED exit=$$(cat /opt/node/suite.exit) ok/not-ok lines: $$(grep -c "^ok \|^not ok " /opt/node/suite.log)"; else echo "(running; ok/not-ok so far: $$(grep -c "^ok \|^not ok " /opt/node/suite.log))"; fi'

suite-wait: ## block until the in-VM suite run finishes, then exit with its status
	$(VM) run 'while [ ! -f /opt/node/suite.exit ]; do sleep 15; done; tail -5 /opt/node/suite.log; exit $$(cat /opt/node/suite.exit)'

.PHONY: dist dist-test soak soak-log soak-fetch suite suite-log suite-wait

SOAK_MINUTES ?= 60

soak: ## launch the mixed-load soak in a fresh VM (SOAK_MINUTES, default 60); watch: make soak-log
	SOAK_MINUTES=$(SOAK_MINUTES) ./scripts/soak.sh

soak-log: ## show soak progress (node samples + system samples + done marker)
	-$(VM) run 'tail -4 /opt/node/soak.log 2>/dev/null; echo "--- sys:"; tail -3 /opt/node/soak-sys.log 2>/dev/null; if [ -f /opt/node/soak.done ]; then echo "FINISHED exit=$$(cat /opt/node/soak.done)"; else echo "(running)"; fi'

soak-fetch: ## copy the soak logs into results/
	@mkdir -p results
	-$(VM) run 'cat /opt/node/soak.log' > results/soak-node-$$(date +%Y-%m-%d).log
	-$(VM) run 'cat /opt/node/soak-sys.log' > results/soak-sys-$$(date +%Y-%m-%d).log
	@echo "crash reports after soak: $$(grep -c 'killing task' /tmp/opencode/node-hurd/vm-serial.log 2>/dev/null)"

dist: node ## build dist/node-v<version>-hurd-x64.tar.gz (bin/node, npm/npx, headers, man page)
	./scripts/dist.sh

dist-test: ## install the dist tarball into a fresh VM and run the M4 checks -> results/
	./scripts/dist-test.sh

probe: ## run the platform probes in the VM -> results/platform-<image>-<date>.txt
	./scripts/probe.sh

vm-up: ## boot a throwaway VM (VM_NAME selects the instance, default node-hurd; hurdkit packages image, MODE=rumpdisk)
	$(VM) up

vm-down: ## shut VM_NAME's VM down and delete its overlay
	$(VM) down

vm-list: ## list every VM instance under SCRATCH and whether it is up
	$(VM) list

vm-run: ## run a command in the VM, e.g. make vm-run CMD='ls /'
	$(VM) run $(CMD)

clean: ## remove the extracted Node tree (keeps the downloaded tarball)
	rm -rf "$(SRC)" "$(FETCHED)"

distclean: clean ## also remove build output and shut the VM down
	-$(VM) down
	rm -rf "$(BUILDROOT)" dist
