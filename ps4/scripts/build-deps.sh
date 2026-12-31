#!/bin/sh
# Builds FFmpeg (H.264 decoder and scaler only) and Opus for the PS4 into ps4/deps.
set -eu
: "${OO_PS4_TOOLCHAIN:?set OO_PS4_TOOLCHAIN to the OpenOrbis PS4Toolchain directory}"
ps4=$(cd "$(dirname "$0")/.." && pwd)
prefix=$ps4/deps
work=$ps4/build/deps
T=$OO_PS4_TOOLCHAIN
flags="--target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -march=btver2 -isysroot $T -isystem $T/include"
mkdir -p "$work" "$prefix"
cd "$work"
[ -d ffmpeg ] || git clone -q --depth 1 -b n7.1.1 https://github.com/FFmpeg/FFmpeg ffmpeg
[ -d opus ] || git clone -q --depth 1 -b v1.5.2 https://github.com/xiph/opus opus

# FFmpeg 7.1.1 leaves a file h2645_sei.c needs out of an H.264-only build.
sed -i 's/^\(OBJS-$(CONFIG_H264_SEI) .*h264_sei.o h2645_sei.o\)$/\1 aom_film_grain.o/' ffmpeg/libavcodec/Makefile

# Nothing is linked while configuring: the checks only compile, and the functions the PS4 lacks
# are turned off by hand.
(cd ffmpeg && ./configure --prefix="$prefix" --enable-cross-compile --target-os=freebsd --arch=x86_64 \
    --cc="clang $flags" --ld="$ps4/scripts/check-ld.sh" --ar=llvm-ar --ranlib=llvm-ranlib --nm=llvm-nm \
    --enable-static --disable-shared --disable-everything --disable-autodetect --disable-programs \
    --disable-doc --disable-network --disable-avdevice --disable-avformat --disable-avfilter \
    --disable-swresample --enable-decoder=h264 --enable-swscale --enable-pthreads \
    && sed -i -E 's/(define HAVE_(SYSCTL|SCHED_GETAFFINITY)) 1/\1 0/' config.h \
    && make -s -j"$(nproc)" install)

cmake -S opus -B opus-build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" \
    -DCMAKE_SYSTEM_NAME=FreeBSD -DCMAKE_SYSTEM_PROCESSOR=x86_64 -DCMAKE_C_COMPILER=clang \
    -DCMAKE_C_FLAGS="$flags" -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY -DCMAKE_AR="$(command -v llvm-ar)" \
    -DOPUS_STACK_PROTECTOR=OFF -DOPUS_FORTIFY_SOURCE=OFF
cmake --build opus-build
cmake --install opus-build
