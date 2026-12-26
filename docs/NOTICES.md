# Sources and licenses

OpenBerlyx is distributed under the license in LICENSE. The independent user executables and bundled libraries retain their own licenses.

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
