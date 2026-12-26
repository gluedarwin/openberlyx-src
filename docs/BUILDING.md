# Build and test

On x86-64 Debian, review setup-debian.sh for the host package list. Use a recent Python 3 with tarfile data filters. The root Makefile builds the active kernel and user programs from local sources. The default compiler for user programs is musl-gcc and MUSL_LD points to /lib/ld-musl-x86_64.so.1. Override both if the toolchain is installed elsewhere.

    make -j5 iso uefi
    make test
    make test-abi
    make test-commands
    make test-uefi
    make test-compositor
    python3 tests/roles.py
    python3 tests/native_sdk.py
    python3 tests/toolchain.py
    python3 tests/webpage.py
    make -C fix test

The build machine needs liblz4.so.1 for tools/gcc.py. The installer tests create disposable 512 MiB VM disks. Allow several minutes for the compiler tests in QEMU.

tools/sdk.py packs the vendored musl tools, headers and Python libraries alongside the compiled OB user programs. The browser uses the supplied QuickJS source and prebuilt script bundle, so the OS build needs no JavaScript package downloads.

The BIOS-only ISO is build/openberlyx-native.iso. The dual-boot ISO is build/openberlyx-uefi.iso. build/commands.tsv records the dispatch table. The UEFI test uses OVMF_CODE_4M.fd and OVMF_VARS_4M.fd under OVMF_DIR. The ABI test uses the host's x86-64 glibc echo binary and two short-lived loopback echo sockets.

The command suite uses a new diskless guest for each group. It compiles a small fixture for local DNS, WHOIS and swap tests. For an individual group run `python3 tests/commands.py admin` or replace admin with files, text, archives, system, jobs, net, modules or services. Set MUSL_CC in the environment if needed. The sessions test uses only temporary guest accounts and checks the guest power controls.

## Import files

Supply a static x86-64 ELF file through the launcher. The file is read-only and available in the guest as /bin/program.

    OB_ELF=./program sh tools/run.sh --live

To import a dynamically linked binary, include its ELF interpreter and libraries at the paths used by that binary. For a common Debian x86-64 installation the following commands build a bundle for GNU echo.

    python3 tools/elfpack.py sample.ob \
      /bin/say=/usr/bin/echo \
      /lib64/ld-linux-x86-64.so.2=/lib64/ld-linux-x86-64.so.2 \
      /lib/x86_64-linux-gnu/libc.so.6=/lib/x86_64-linux-gnu/libc.so.6
    OB_ELF=./sample.ob sh tools/run.sh --live

Inside the VM enter `berlyx-utils say hello`. The product archive places run.sh and elfpack.py directly in the extracted folder. Omit the tools/ prefix there. Bundles accept up to 44 paths with 5 MiB total including headers. Choose a new output filename. The packer reads inputs without running them.

## Install on a fresh VM disk

Use `sh tools/run.sh --install` to create NewDisk.raw. Open Installer with F9 and confirm both steps. The installer checks the disk model, serial, size and empty space before writing. To add an EFI partition to a stopped, BIOS-installed disk, use the converter in the source tree.

    python3 tools/disks.py --input NewDisk.raw --output Dual.raw --efi build/efi.img

## Desktop, reader and hardware tests

Run the following after building the BIOS ISO. The reader test uses a temporary local TLS endpoint. The USB test creates disposable images under build and requires mtools, e2fsprogs, exfatprogs and xfsprogs. It uses no physical drives. An optional list of layouts selects specific tests, for example `python3 tests/usb.py fat16 xfs`.

    python3 tests/desktop.py
    python3 tests/editor_close.py
    python3 tests/reader.py
    python3 tests/usb.py
