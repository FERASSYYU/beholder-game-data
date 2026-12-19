#!/bin/sh
# Minimal FFmpeg feature set used by the AICHA media reader (host tests and Android).
# Run from the FFmpeg source directory; extra arguments go to configure (prefix, cross flags).
# Covers the codecs and containers listed below. Adding a codec means adding it here
# (codecs that need external libraries, such as AV1 via dav1d or Opus via libopus, are not included).
set -eu
exec ./configure \
  --disable-everything --disable-programs --disable-doc --disable-debug \
  --disable-network --disable-avdevice --disable-avfilter --disable-postproc \
  --disable-bzlib --disable-lzma --disable-iconv --disable-libxml2 --disable-asm \
  --disable-vulkan --disable-hwaccels \
  --enable-avcodec --enable-avformat --enable-avutil --enable-swscale --enable-swresample \
  --enable-decoder=h264,hevc,vp8,vp9,mpeg4,mpeg2video,mpeg1video,mjpeg,theora,wmv3,vc1 \
  --enable-decoder=mp3float,mp3,aac,flac,vorbis,pcm_s16le,pcm_s16be,pcm_u8,pcm_s24le,pcm_s32le,pcm_f32le \
  --enable-demuxer=mov,matroska,avi,mp3,wav,ogg,flac,aac,mpegts,flv,h264,hevc,yuv4mpegpipe \
  --enable-parser=h264,hevc,vp8,vp9,mpeg4video,mpegaudio,aac,flac,vorbis,mpegvideo \
  --enable-bsf=h264_mp4toannexb,hevc_mp4toannexb \
  --enable-protocol=file \
  "$@"
