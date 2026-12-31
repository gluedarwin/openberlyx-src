SHELL = /bin/sh
TARGET = x86_64-unknown-linux-musl
ELF = target/$(TARGET)/ob/berlyxoffice
PYTHON ?= python3
MUSL_CC ?= musl-gcc
JOBS ?= 4
OB_SRC ?= ../openberlyx-src
OUT = dist/port
export CC_x86_64_unknown_linux_musl = $(MUSL_CC)
export CARGO_TARGET_X86_64_UNKNOWN_LINUX_MUSL_RUSTFLAGS = -C relocation-model=static -C link-arg=-Wl,--image-base=0x04000000

.PHONY: all build package serve test test-package test-guest
all: package
build:
	cargo build --locked --profile ob -p berlyxoffice --target $(TARGET) -j$(JOBS)
package: build
	$(PYTHON) package/pack.py $(ELF) $(OUT) --cc $(MUSL_CC)
	$(PYTHON) package/bundle.py $(OUT)/install.py dist/office.ob
serve:
	$(PYTHON) -m http.server 8743 --bind 127.0.0.1 --directory $(OUT)
test: package
	$(PYTHON) tests/smoke.py $(ELF)
	$(PYTHON) tests/terminal_test.py $(ELF)
	$(MAKE) test-package
test-package:
	$(PYTHON) tests/layout_test.py $(ELF) $(OUT)
	$(PYTHON) tests/package_test.py "$(OB_SRC)" $(OUT)
test-guest: package
	$(PYTHON) tests/guest.py "$(OB_SRC)"

.PHONY: run-vm
run-vm:
	@test -f dist/office.ob || { echo 'Run make package first.' >&2; exit 1; }
	@OB_ELF="$(CURDIR)/dist/office.ob" BERLYX_QEMU="$${QEMU:-qemu-system-x86_64}" \
	  QEMU="$(CURDIR)/package/qemu-office.sh" sh "$(OB_SRC)/tools/run.sh"
