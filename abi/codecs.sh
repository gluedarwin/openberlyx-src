#!/bin/sh
set -eu
mkdir -p build/xz build/zstd
tar xf vendor/xz.tar.xz -C build/xz --strip-components=1
tar xf vendor/zstd.tar.xz -C build/zstd --strip-components=1
cd build/xz
CC="${MUSL_CC:-musl-gcc}" CFLAGS="-Os -fPIC" ./configure --host=x86_64-linux-musl --build=x86_64-linux-gnu --disable-shared --disable-nls --disable-threads --disable-doc --disable-xz --disable-xzdec --disable-lzmadec --disable-lzmainfo --disable-scripts --disable-assembler >/dev/null
make -j4 -C src/liblzma >/dev/null
cd ../zstd
make -j4 -C lib CC="${MUSL_CC:-musl-gcc}" CFLAGS="-Os -fPIC -DZSTD_HEAPMODE=1" ZSTD_LEGACY_SUPPORT=0 ZSTD_LIB_DICTBUILDER=0 ZSTD_LIB_DEPRECATED=0 libzstd.a >/dev/null
