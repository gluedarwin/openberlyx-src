#!/bin/sh
# Build Git for the guest against the same musl, zlib and curl as OpenBerlyx.
set -eu
os=$(realpath "$1")
dest=$(realpath "$2")
mkdir -p "$dest"
cd "$dest"
version=2.56.1
tarball=git-$version.tar.xz
if ! test -s "$tarball"; then
  curl -fsSL "https://www.kernel.org/pub/software/scm/git/$tarball" -o "$tarball"
fi
echo "f0b0bf89264b9bd2e1c640363e7529643989da76281600473c50745cd34a607f  $tarball" | sha256sum -c -
test -f "git-$version/Makefile" || tar xf "$tarball"
mkdir -p lib include
cp -r /usr/include/x86_64-linux-gnu/curl include/
cp /usr/include/zlib.h /usr/include/zconf.h include/
python3 - "$os" <<'PY'
from pathlib import Path
import sys, tarfile, zipfile
v=Path(sys.argv[1])/'vendor'
with zipfile.ZipFile(v/'ports/payload.zip') as z:
    Path('lib/libcurl.so').write_bytes(z.read('usr/lib/libcurl.so.4'))
with tarfile.open(v/'sdk/zlib.apk','r:gz',ignore_zeros=True) as z:
    for m in z:
        if m.isfile() and 'libz.so.' in m.name:
            Path('lib/libz.so').write_bytes(z.extractfile(m).read())
PY
make -C "git-$version" -j4 CC=musl-gcc prefix=/usr bindir=/bin gitexecdir=/bin \
  NO_RUST=YesPlease NO_GETTEXT=YesPlease NO_TCLTK=YesPlease NO_OPENSSL=YesPlease NO_EXPAT=YesPlease \
  NO_PERL=YesPlease NO_PYTHON=YesPlease NO_ICONV=YesPlease NO_PTHREADS=YesPlease \
  NO_SYS_POLL_H=YesPlease NO_REGEX=YesPlease NO_MMAP=YesPlease NO_D_TYPE_IN_DIRENT=YesPlease \
  NO_LIBGEN_H=YesPlease NO_CURL= CURL_LDFLAGS=-lcurl CURL_CONFIG=false \
  CFLAGS="-Os -ffunction-sections -fdata-sections -I$dest/include" \
  LDFLAGS="-s -Wl,--gc-sections,--allow-shlib-undefined -L$dest/lib" git git-remote-http
cp git-$version/git git-$version/git-remote-http .
cp git-$version/COPYING GIT-COPYING
