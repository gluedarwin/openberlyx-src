# Sources and licenses

Original OpenBerlyx code retains the BSD terms in LICENSE. This build includes GPLv2 code in the kernel and distributes the combined kernel under GPLv2. See vendor/GPL-2. Independent user executables, libraries and artwork retain their respective licenses.

- Theropoda adapts duplicate-line and selection handling from [Mousepad](https://github.com/xfce-mirror/mousepad/blob/5d0a92444a5dccf92bacd6f8f7d6a1c80aef261e/mousepad/mousepad-view.c) for the native UTF-8 buffer in desktop/theropoda/edit.h (GPLv2 or later).
- The line comment logic in desktop/theropoda/lines.h adapts [Helix](https://github.com/helix-editor/helix/blob/ffcec2edeb996a0169ca50e5d3e707cf1a1fb4b4/helix-core/src/comment.rs) to C and a single contiguous selection. That file remains under MPL 2.0, see vendor/HELIX-LICENSE. Its source is included in the source archive.
- drivers/connman_state.h adapts Ethernet service state names and connection checks from [ConnMan](https://github.com/aldebaran/connman/blob/914cf2749d4fc24b54f4a0c44f690090d08af147/src/service.c), copyright Intel Corporation, GPLv2 only. OB handles transitions and DHCP through its own driver and lwIP. The ConnMan daemon and Wi-Fi stack are absent.
- The four SVG application icons in desktop/assets/apps are vector interpretations of the supplied logo references.

- BusyBox 1.37.0 is GPLv2. The corresponding source archive is vendor/busybox.tar.bz2. Build configuration and compilation are in abi/busybox.sh.
- LuaJIT 2.1 OpenResty, snapshot 20250117, is MIT licensed. See vendor/luajit.tar.xz and vendor/LUAJIT-LICENSE.
- The musl dynamic linker and libc use the MIT license. See vendor/MUSL-LICENSE and https://musl.libc.org/releases/.
- The OB utilities link liblzma from XZ Utils 5.8.1 under 0BSD and Zstandard 1.5.7 under its BSD license. See vendor/xz.tar.xz, vendor/zstd.tar.xz, vendor/LZMA-LICENSE and vendor/ZSTD-LICENSE.
- LVGL 8.3.11 uses the MIT license. lwIP 2.2.1 and BearSSL 0.6 retain their respective licenses. See the vendor archives and license files.
- Lato and Vazirmatn use the SIL Open Font License 1.1. See desktop/assets/fonts. Google Material Design icons use Apache 2.0. See desktop/assets/material/LICENSE and https://github.com/google/material-design-icons. Additional round symbols are from @material-design-icons/svg 0.14.15.
- The EFI image includes GNU GRUB. The source distribution includes the matching Debian GRUB source archives and packaging under GRUB.

The product archive includes license notices. Its matching source archive is provided alongside it.

- The reader includes a C adaptation of Firefox’s HTML character tables and indexing code. See vendor/firefox for the Mozilla license, upstream source and character reference notices. Source from https://github.com/mozilla-firefox/firefox/tree/main/parser/html.
- The standalone drive executable uses ChaN FatFs R0.16 and lwext4. Its source and configuration are in tools/drive.c, tools/xfs.c, Makefile and vendor/usb. See FATFS-LICENSE and LWEXT4-LICENSE for terms, including GPLv2 and individual source file notices. Upstream sources are https://elm-chan.org/fsw/ff/arc/ff16.zip and https://github.com/gkostka/lwext4.

- See vendor/sdk/README.md in the source release for the musl tools, libraries and JavaScript bundle. Corresponding build sources and packaging for GNU Make, GNU Binutils and TinyCC are included under SDK-source. The licenses folder in the product includes GNU GPL and LGPL texts, the Python license, bmake, jansson and compression library notices.
- QuickJS is MIT licensed. stb_image is available under MIT or public domain terms. Preact, Sucrase and their dependencies are covered by TYPED-LICENSE. The puff decoder uses the zlib license.
- FIGlet 2.2.5 and Par 1.53.0 are included as upstream source archives with NetBSD pkgsrc metadata under vendor/pkgsrc. See the FIGlet and Par notices in the product.

- GCC 15.2.0, G++, libgcc and libstdc++ are supplied under their upstream licenses, including GPLv3 and the GCC Runtime Library Exception where applicable. The matching source archive includes GCC, GMP, MPC, MPFR and ISL source and Alpine packaging files under SDK-source. Package signatures and checksums are retained in vendor/gcc.
- libbz2 and liblzma enable additional Python archive formats. The native OB block decoder consumes data compressed on the build machine with liblz4.
- The offline NetBSD source tree includes Lzip 1.26, Pigz 2.8, PNGCheck 4.0.1 and pkgsrc devel/zlib 1.3.1. Their source files retain their licenses. The searchable paths and comments are extracted from the NetBSD amd64 10.1 pkg_summary.gz with tools/catalog.py.

## Bixie

The icon adapts the supplied dotted orb. The FloatLM 190M token vocabulary and merge tables are converted from the Apache-2.0 tokenizer at the revision in tools/bixie/catalog.json. See vendor/bixie/LICENSE. Model weights download separately.

## Luma and Git

Luma was adapted from the supplied Luma-Native source modules and integration patch. The [package branch](https://github.com/gluedarwin/openberlyx-src/tree/OBports-pkgs) carries the source. The IDE uses the OB widget library under its BSD 3-Clause license. Git 2.56.1 and the HTTP transport were built for the guest with the included vendor/git scripts. See vendor/git/GIT-COPYING. The release source archive includes the original Git sources.

## Media

The mpv 0.36.0 port includes two OB output backends and a limited FFmpeg 6.1.3 build. See vendor/mpv for copyright, licenses, upstream digests, enabled features and the additional shared library inventory. The release's OpenBerlyx-Media-Git-Sources.zip contains the corresponding mpv, FFmpeg, libass and Git archives. The OB platform variables in fix/OpenBerlyx.mk derive from the NetBSD pkgsrc Minix.mk revision 1.11.
