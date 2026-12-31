#!/bin/sh
# From repository root, on the same musl cross-toolchain used by the SDK.
set -eu
export MUSL_CC=${MUSL_CC:-musl-gcc}
mkdir -p build/voice
(
cd build/voice
curl -fLsS https://deb.debian.org/debian/pool/main/f/flite/flite_2.2.orig.tar.gz -o flite.tgz
curl -fLsS https://files.pythonhosted.org/packages/ce/89/23e37c19bf30f0570088b7c4b548a666ca94331a6aa5a59b34402becc2d5/pocketsphinx-5.0.4.tar.gz -o ps.tgz
sha256sum -c <<'CHECK'
ab1555fe5adc3f99f1d4a1a0eb1596d329fd6d74f1464a0097c81f53c0cf9e5c  flite.tgz
17d2971e998490def9554b6ba41886708422af5b4ae888723b1b077aab0fe8d4  ps.tgz
CHECK
tar -xzf flite.tgz
tar -xzf ps.tgz
(cd flite-2.2
 CC="$MUSL_CC" LDFLAGS=-static ./configure --with-audio=none
 for f in src lang/cmulex lang/usenglish lang/cmu_us_kal; do make -C "$f"; done)
set -e
cd pocketsphinx-5.0.4
cat >config.h <<'EOF'
#define HAVE_LONG_LONG 1
#define HAVE_SNPRINTF 1
#define HAVE_SYS_STAT_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_UNISTD_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_STDINT_H 1
#define SIZEOF_LONG 8
#define SIZEOF_LONG_LONG 8
#define PACKAGE_VERSION "5.0.4"
#define PACKAGE_NAME "PocketSphinx"
#define DEFAULT_RADIX 12
EOF
cp config.h include/pocketsphinx/sphinx_config.h
cd src
sed -n '2,/^  )/p' CMakeLists.txt |grep '\.c$'|xargs -P4 -n8 $MUSL_CC -DHAVE_CONFIG_H -include sys/resource.h -include unistd.h -include sys/time.h -I.. -I. -I../include -DPOCKETSPHINX_EXPORTS -DSPHINXBASE_EXPORTS -ffunction-sections -fdata-sections -O2 -c
ar rcs ../libps.a *.o
)
sh tools/voice/link.sh build/voice
