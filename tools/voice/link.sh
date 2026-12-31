#!/bin/sh
set -eu
root=$1
fl=$root/flite-2.2
ps=$root/pocketsphinx-5.0.4
${MUSL_CC:-musl-gcc} -Os -static -no-pie -I"$fl/include" -I"$ps/include" -s tools/voice/worker.c "$ps/libps.a" "$fl"/build/*/lib/libflite_cmu_us_kal.a "$fl"/build/*/lib/libflite_usenglish.a "$fl"/build/*/lib/libflite_cmulex.a "$fl"/build/*/lib/libflite.a -Wl,--gc-sections -lm -o vendor/voice/obvoice
