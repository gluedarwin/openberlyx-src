# OB compiler distribution

The x86-64 musl GCC, G++, libstdc++ and compiler dependencies are Alpine v3.23 main packages from https://dl-cdn.alpinelinux.org/alpine/v3.23/main/x86_64/. Each APK retains the package metadata and original Alpine signature. The packages were verified with apk and the distro public keys. tools/gcc.py checks SHA256SUMS before packing the files and link aliases with liblz4. The native OB ELF loader executes the programs and handles system calls.

The matching source distribution includes Alpine 3.23 APKBUILD files, patches and corresponding upstream source archives for GCC, GMP, MPFR, MPC and ISL in SDK-source. These come from the 3.23-stable aports tree and distfiles.alpinelinux.org. The SHA512 lists are in each APKBUILD. GCC is built by Alpine from version 15.2.0 with package revision 2. libbz2 and liblzma are included for CPython's source archive decompression.

The pkgsrc search snapshot was generated using tools/catalog.py on https://cdn.netbsd.org/pub/pkgsrc/packages/NetBSD/amd64/10.1/All/pkg_summary.gz. Only the package paths and short descriptions are included. NetBSD source and patch files in vendor/pkgsrc come from the NetBSD/pkgsrc tree and the NetBSD distfiles mirror. Run fix in the guest for builds.
