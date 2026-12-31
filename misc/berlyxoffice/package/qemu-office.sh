#!/bin/sh
# Give OpenBerlyx predictable time slices under QEMU software emulation.
# The stock launcher supplies the installed disk, firmware and import.
set -eu
exec "${BERLYX_QEMU:-qemu-system-x86_64}" -icount shift=0,sleep=off "$@"
