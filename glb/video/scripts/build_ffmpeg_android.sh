#!/bin/sh
# Cross-compiles the minimal FFmpeg for Android armeabi-v7a (API 21) with the NDK clang.
# Usage: build_ffmpeg_android.sh <ndk_root> <ffmpeg_src_dir> <install_prefix>
set -eu
NDK="$1"
SRC="$2"
PREFIX="$3"
HERE="$(cd "$(dirname "$0")" && pwd)"
TC="$NDK/toolchains/llvm/prebuilt/linux-x86_64"
CC="$TC/bin/armv7a-linux-androideabi21-clang"
CXX="$TC/bin/armv7a-linux-androideabi21-clang++"
cd "$SRC"
sh "$HERE/ffmpeg_features.sh" \
  --prefix="$PREFIX" \
  --enable-cross-compile --target-os=android --arch=arm --cpu=armv7-a \
  --cc="$CC" --cxx="$CXX" --ar="$TC/bin/llvm-ar" --ranlib="$TC/bin/llvm-ranlib" \
  --strip="$TC/bin/llvm-strip" --nm="$TC/bin/llvm-nm" \
  --sysroot="$TC/sysroot" \
  --extra-cflags="-fPIC -march=armv7-a -mfloat-abi=softfp -mfpu=neon"
make -j"$(nproc)"
make install
