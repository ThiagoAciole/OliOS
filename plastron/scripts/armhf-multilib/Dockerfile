FROM zyperos-cross-bookworm:latest
RUN dpkg --add-architecture armhf && \
    apt-get update && \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      gcc-arm-linux-gnueabihf g++-arm-linux-gnueabihf pkg-config ca-certificates curl xz-utils patch \
      libc6:armhf libstdc++6:armhf libgcc-s1:armhf \
      libdrm-dev:armhf libgbm-dev:armhf libegl-dev:armhf libgles-dev:armhf \
      libasound2-dev:armhf libevdev-dev:armhf \
      libgl1-mesa-dri:armhf libegl-mesa0:armhf libgles2:armhf libgbm1:armhf libdrm2:armhf \
      libopenal1:armhf libpng16-16:armhf zlib1g:armhf libjpeg62-turbo:armhf \
      libvorbisfile3:armhf libvorbis0a:armhf libogg0:armhf libtheora0:armhf libmpg123-0:armhf \
      libbz2-1.0:armhf libexpat1:armhf libuuid1:armhf libzstd1:armhf libelf1:armhf \
      libudev1:armhf libsdl2-image-2.0-0:armhf libsdl2-mixer-2.0-0:armhf libsdl2-ttf-2.0-0:armhf \
      libfreetype6:armhf libcurl4:armhf libssl3:armhf libflac12:armhf libopusfile0:armhf \
      libmodplug1:armhf libxmp4:armhf libfluidsynth3:armhf && \
    rm -rf /var/lib/apt/lists/*
