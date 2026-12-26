# SDK inputs

tools/sdk.py extracts selected files directly from these Alpine v3.23 x86_64 packages. The package archives retain their .PKGINFO metadata and signatures. They supply user programs and libraries to the OB ELF loader. The guest boots only the OpenBerlyx kernel.

- CPython 3.12.16-r0, PSF-2.0
- TinyCC 0.9.27_git20250619-r0 and libraries, LGPL-2.1-or-later
- musl-dev 1.2.5-r24, MIT
- GNU Make 4.4.1-r3, GPL-3.0-or-later
- bmake 20251111-r0, BSD
- GNU Binutils 2.45.1-r0, GNU GPL, LGPL and BSD notices included with the source
- Jansson 2.14.1-r0, MIT
- zlib 1.4-r0 and Mark Adler's puff decoder 2.3, zlib license
- zstd-libs 1.6.0-r1, BSD-3-Clause

Alpine package sources are indexed at https://pkgs.alpinelinux.org/packages?branch=v3.23 and https://gitlab.alpinelinux.org/alpine/aports. The matching source release includes the compiler, make and binutils sources and packaging.

The browser uses https://bellard.org/quickjs/quickjs-2025-09-13.tar.xz and stb_image 2.34 from https://github.com/nothings/stb. typed.min.js bundles typed.js with Sucrase 3.35.0 and Preact 10.27.2. To regenerate it in a development directory with these dependencies, run `esbuild typed.js --bundle --platform=browser --minify --outfile=typed.min.js` with esbuild 0.25.12. Preserve TYPED-LICENSE.

The offline packages use https://github.com/NetBSD/pkgsrc under misc/figlet and textproc/par. Their upstream tarballs are available from https://cdn.netbsd.org/pub/pkgsrc/distfiles/. The guest checks both digests and the size recorded in distinfo.
