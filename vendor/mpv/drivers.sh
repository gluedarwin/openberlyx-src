#!/bin/sh
# Apply to a clean mpv 0.36.0 source tree before configuring Meson.
set -eu
cd "$1"
for stream in audio video; do
    ident=$(printf %.1s "$stream")o
    cp "$2/${ident}_ob.c" "$stream/out/"
    sed -i "/'$stream\\/out\\/${ident}_null.c',/i\\    '$stream/out/${ident}_ob.c'," meson.build
    sed -i "/^extern const struct ${ident}_driver ${stream}_out_null;/i\\extern const struct ${ident}_driver ${stream}_out_ob;
        /    \\&${stream}_out_null,/i\\    \\&${stream}_out_ob," "$stream/out/$ident.c"
done
