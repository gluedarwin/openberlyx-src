#!/bin/sh
# Packages for building and testing OpenBerlyx on Debian.
set -eu
exec sudo apt-get install build-essential linux-libc-dev nasm binutils python3 python3-pil python3-pycdlib \
    ca-certificates curl liblz4-1 musl-tools musl bzip2 xz-utils grub-efi-amd64-bin grub-common mtools ovmf fonts-dejavu-core librsvg2-bin imagemagick qemu-system-x86 qemu-system-gui openssl e2fsprogs xfsprogs exfatprogs
