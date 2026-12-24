# Build environment for dolphin-pogue: clang 21 on Ubuntu 22.04, so the program runs on glibc 2.35 and later (2022 on).
FROM ubuntu:22.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates curl gnupg software-properties-common \
 && add-apt-repository -y ppa:ubuntu-toolchain-r/test \
 && curl -fsSL https://apt.llvm.org/llvm-snapshot.gpg.key -o /etc/apt/trusted.gpg.d/llvm.asc \
 && echo "deb http://apt.llvm.org/jammy/ llvm-toolchain-jammy-21 main" > /etc/apt/sources.list.d/llvm.list \
 && apt-get update && apt-get install -y --no-install-recommends \
    clang-21 lld-21 llvm-21 g++-14 ninja-build git python3 python3-pip pkg-config make patch xz-utils \
    libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxtst-dev libxfixes-dev \
    libxkbcommon-dev libwayland-dev wayland-protocols libegl-dev libgl-dev libdecor-0-dev libdrm-dev libgbm-dev \
    libasound2-dev libpulse-dev libpipewire-0.3-dev libudev-dev libdbus-1-dev zlib1g-dev libevdev-dev libbluetooth-dev rsync \
 && pip3 install --no-cache-dir cmake==3.31.6 && rm -rf /var/lib/apt/lists/*
ENV CC=clang-21 CXX=clang++-21

# Rust, for pogue-overlay
ARG RUST=1.97.1
ENV RUSTUP_HOME=/opt/rustup CARGO_HOME=/opt/cargo PATH=/opt/cargo/bin:$PATH
RUN curl -fsSL https://sh.rustup.rs | sh -s -- -y --profile minimal --default-toolchain $RUST && chmod -R a+rX /opt
RUN ln -s /usr/bin/clang-21 /usr/local/bin/cc && ln -s /usr/bin/clang++-21 /usr/local/bin/c++
