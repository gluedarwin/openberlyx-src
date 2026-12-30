set -eu
export dest=$PWD/stage
cd ffmpeg-6.1.3
./configure --enable-cross-compile --arch=x86_64 --target-os=linux --prefix="$dest" --cc=musl-gcc --enable-small --enable-pic --disable-debug --disable-programs --disable-doc --disable-autodetect --disable-network --disable-everything --disable-x86asm --disable-asm --disable-avdevice --disable-postproc --disable-encoders --disable-muxers --enable-demuxer=wav,pcm_s16le,mp3,mov,matroska,ogg,flac,image2 --enable-parser=aac,h264,mpegaudio,flac --enable-decoder=mp3,mp3float,pcm_s16le,pcm_s24le,pcm_s32le,pcm_u8,pcm_f32le,aac,flac,vorbis,h264,mjpeg,bmp --enable-filter=scale,format,aresample,aformat,volume --enable-protocol=file,pipe --enable-static --extra-cflags="-ffunction-sections -fdata-sections -Os"
make -j4 install
