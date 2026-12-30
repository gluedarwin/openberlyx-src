# mpv 0.36.0 for OpenBerlyx

The port uses Meson and statically linked FFmpeg 6.1.3. The OB audio backend writes 48 kHz signed stereo PCM to /dev/dsp. The BGR0 video backend sends bounded frames to the foreground terminal. The kernel copies them from the process and scales large frames to fit 960 × 540. The port targets local files. See ffbuild.sh for the enabled codecs and demuxers. It has no streaming protocol support, GPU acceleration or subtitle overlay.

The release source archive contains mpv, FFmpeg, the libass headers and Git sources listed in upstream.sha256. In a clean directory run `sh /path/to/vendor/mpv/build.sh /absolute/path/to/archives`. It creates out/mpv. The OS build packs the executable and additional shared libraries listed in SHA256SUMS. To update them, copy out/mpv to this directory and regenerate SHA256SUMS with `sha256sum mpv lib*.so.* >SHA256SUMS`.

The shared objects come from Alpine x86_64 musl packages. See packages.tsv for upstream names, versions and licenses. Other shared objects are already supplied in the OB SDK. The actual executable runs in an OB user address space.
