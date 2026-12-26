PYTHON ?= python3
.PHONY: build test test-mini test-binary
build:
	$(PYTHON) -m PyInstaller --noconfirm --clean --onefile --strip --name fix fix.py
test:
	sh tests/smoke.sh
test-mini:
	sh tests/smoke.sh --mini
test-binary: build
	FIX_BINARY="$(CURDIR)/dist/fix" sh tests/smoke.sh
