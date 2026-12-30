#!/bin/sh
# Pass the absolute path to the release source archives. Use an empty
# working directory with musl-gcc, pkg-config, Meson and Ninja in PATH.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
(cd "$1"; sha256sum -c "$here/upstream.sha256")
for archive in mp.tar.gz ff.tar.xz ass.tar.gz; do tar xf "$1/$archive"; done
sh "$here/ffbuild.sh"
sh "$here/drivers.sh" mpv-0.36.0 "$here"
mkdir -p stage/include/ass
cp libass-0.17.4/libass/ass*.h stage/include/ass/
cp "$here"/lib*.so.* stage/lib/
export PKG_CONFIG_LIBDIR="$PWD/stage/lib/pkgconfig"
cat >stage/lib/pkgconfig/libass.pc <<PKG
Name: libass
Description: subtitle renderer
Version: 0.17.4
Libs: -L$PWD/stage/lib -l:libass.so.9
Cflags: -I$PWD/stage/include
PKG
meson setup out mpv-0.36.0 --cross-file "$here/mpv.cross" -Dauto_features=disabled -Dgl=disabled \
    -Dbuildtype=minsize -Dstrip=true -Dc_link_args='-Wl,--allow-shlib-undefined,--gc-sections'
ninja -C out mpv
strip out/mpv
