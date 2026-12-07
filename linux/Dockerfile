# Build environment for the Linux package: Ubuntu 22.04 (glibc 2.35), so the binary runs on
# Ubuntu 22.04+, Linux Mint 21+, Debian 12+, Fedora 36+ and other distributions of the same age or newer.
FROM ubuntu:22.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential cmake ninja-build pkg-config patchelf file wget xz-utils ca-certificates nasm \
        libsdl2-dev libsdl2-image-dev libsdl2-ttf-dev libsdl2-net-dev libvorbis-dev \
        libgl-dev libopenal-dev liblua5.4-dev libminiupnpc-dev libcurl4-openssl-dev zlib1g-dev \
        libwebp7 \
    && rm -rf /var/lib/apt/lists/*

# A small FFmpeg with only what the game's videos need (the distribution's one pulls ~100 MB of codecs):
# MPEG-1 + MP2 (the CD's .MPG), MS Video 1 + PCM (Metropolis Dawn's .AVI) and a few common ones
ARG FFMPEG=4.4.5
RUN wget -q https://ffmpeg.org/releases/ffmpeg-$FFMPEG.tar.xz && tar -xJf ffmpeg-$FFMPEG.tar.xz \
    && cd ffmpeg-$FFMPEG && ./configure --prefix=/opt/ffmpeg --enable-shared --disable-static \
        --disable-programs --disable-doc --disable-network --disable-autodetect --disable-everything \
        --disable-avdevice --disable-avfilter --disable-postproc \
        --enable-swscale --enable-swresample --enable-protocol=file \
        --enable-demuxer=mpegps,mpegvideo,mpegts,avi,mov,ogg,matroska,wav,mp3 \
        --enable-parser=mpegvideo,mpegaudio,h264,mpeg4video,vorbis \
        --enable-decoder=mpeg1video,mpeg2video,mpeg4,h264,msvideo1,cinepak,theora,vp8,mp2,mp3,pcm_s16le,pcm_u8,adpcm_ms,adpcm_ima_wav,vorbis,aac \
    && make -j$(nproc) && make install && cd .. && rm -rf ffmpeg-$FFMPEG*
ENV PKG_CONFIG_PATH=/opt/ffmpeg/lib/pkgconfig
ENV CMAKE_PREFIX_PATH=/opt/ffmpeg
ENV LD_LIBRARY_PATH=/opt/ffmpeg/lib
