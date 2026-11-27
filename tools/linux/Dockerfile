# Name:        tools/linux/Dockerfile
# Description: Linux release build environment: Ubuntu 22.04 (glibc 2.35), GCC/CMake, SDL2 2.32.4 built from source
#              (bundled beside gunball), and ffmpeg for MP4 recording verification
# Version:     0.1.0
# Created:     27-11-2026
#
# license:BSD-3-Clause
# After Makaimura Recomp's tools/linux/Dockerfile (BSD-3-Clause).
FROM ubuntu:22.04

ARG SDL2_VERSION=2.32.4
ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential cmake python3 curl ca-certificates pkg-config file binutils ffmpeg \
        libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev libxinerama-dev libxss-dev \
        libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev libegl1-mesa-dev libgl1-mesa-dev \
        libgles2-mesa-dev libdrm-dev libgbm-dev libpulse-dev libasound2-dev libpipewire-0.3-dev libdbus-1-dev \
        libudev-dev libibus-1.0-dev \
    && rm -rf /var/lib/apt/lists/*

RUN curl -sSL -o /tmp/sdl2.tar.gz \
        https://github.com/libsdl-org/SDL/releases/download/release-${SDL2_VERSION}/SDL2-${SDL2_VERSION}.tar.gz \
    && tar -xzf /tmp/sdl2.tar.gz -C /tmp \
    && cmake -S /tmp/SDL2-${SDL2_VERSION} -B /tmp/sdl2-build -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX=/opt/sdl2 -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST=OFF \
    && cmake --build /tmp/sdl2-build -j"$(nproc)" \
    && cmake --install /tmp/sdl2-build \
    && cp /tmp/SDL2-${SDL2_VERSION}/LICENSE.txt /opt/sdl2/LICENSE.txt \
    && rm -rf /tmp/sdl2.tar.gz /tmp/SDL2-${SDL2_VERSION} /tmp/sdl2-build
