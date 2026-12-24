#!/bin/bash
# Build dist/dolphin-pogue (x86_64) and dist/dolphin-pogue-aarch64 (ARM64) in containers (docker/), so they run on glibc 2.35 and later.
# The source is in upstream/ (upstream.txt): only the containers' own packages are downloaded, once.
# usage: scripts/build.sh [--fast] [x86_64] [aarch64]    both, unless one is named
#   --fast leaves out link-time optimisation, for trying a change
# JOBS=N changes how many files are compiled at once (6).
# OPTIONS="-DNAME=VALUE ..." is given to cmake as well.
# ARM64_IMAGE=NAME takes a container image that is there already, with what docker/arm64/Dockerfile has, for the ARM64 one.
set -euo pipefail
cd "$(dirname "$0")/.."
lto=ON kind=release
if [ "${1:-}" = --fast ]; then lto=OFF kind=fast; shift; fi
[ $# -gt 0 ] || set -- x86_64 aarch64
for arch; do [[ $arch =~ ^(x86_64|aarch64)$ ]] || { echo "no such architecture: $arch" >&2; exit 2; }; done
options=${OPTIONS:-}
version=$(cat VERSION 2>/dev/null || git describe --tags --always --dirty 2>/dev/null || echo dev)
[ -d build/dolphin ] || scripts/prepare.sh
[ "$*" = aarch64 ] && [ -n "${ARM64_IMAGE:-}" ] || docker build -q -t dolphin-pogue-build docker >/dev/null
mkdir -p dist build/cargo
printf '[source.crates-io]\nreplace-with = "upstream"\n[source.upstream]\ndirectory = "%s"\n' "$PWD/upstream/crates" > build/cargo/config.toml
for arch; do
    out=build/$kind image=dolphin-pogue-build program=dist/dolphin-pogue overlay= more=
    if [ "$arch" = aarch64 ]; then
        out=build/$kind-aarch64 program=dist/dolphin-pogue-aarch64 image=${ARM64_IMAGE:-dolphin-pogue-build-arm64}
        [ -n "${ARM64_IMAGE:-}" ] || docker build -q -t $image docker/arm64 >/dev/null
        overlay="nice cargo build --locked --release --lib --target aarch64-unknown-linux-gnu --manifest-path upstream/pogue-overlay/core/Cargo.toml --target-dir $PWD/$out/cargo"
        more="-DCMAKE_TOOLCHAIN_FILE=$PWD/docker/arm64/toolchain.cmake -DPOGUE_OVERLAY_LIBRARY=$PWD/$out/cargo/aarch64-unknown-linux-gnu/release/libpogue_overlay.a"
    fi
    mkdir -p $out
    docker run --rm --init --network none -u "$(id -u):$(id -g)" -e HOME=/tmp -e CARGO_HOME="$PWD/build/cargo" -e CARGO_NET_OFFLINE=true -e RUSTFLAGS="--remap-path-prefix=$PWD/=" -e CARGO_BUILD_JOBS="${JOBS:-6}" \
        -v "$PWD:$PWD" -v "$PWD/upstream:$PWD/upstream:ro" -w "$PWD" "$image" bash -euo pipefail -c "
        export PATH=/opt/cargo/bin:\$PATH
        $overlay
        cmake -S build/dolphin -B $out -G Ninja -DCMAKE_BUILD_TYPE=Release -DENABLE_LTO=$lto $more \
            -DCMAKE_C_FLAGS=-ffile-prefix-map=$PWD/= -DCMAKE_CXX_FLAGS=-ffile-prefix-map=$PWD/= \
            -DUSE_SYSTEM_LIBS=OFF -DUSE_SYSTEM_ICONV=ON -DENABLE_QT=OFF -DENABLE_NOGUI=OFF -DENABLE_CLI_TOOL=OFF -DENABLE_TESTS=OFF \
            -DENABLE_LLVM=OFF -DUSE_UPNP=OFF -DUSE_DISCORD_PRESENCE=OFF -DUSE_MGBA=OFF -DUSE_RETRO_ACHIEVEMENTS=OFF -DENABLE_AUTOUPDATE=OFF \
            -DENABLE_ANALYTICS=OFF -DENCODE_FRAMEDUMPS=OFF -DENABLE_SDL=OFF -DENABLE_EVDEV=OFF -DENABLE_HWDB=OFF -DENABLE_ALSA=OFF -DENABLE_CUBEB=OFF \
            -DENABLE_PULSEAUDIO=OFF -DFRONT=$PWD/src -DPOGUE_OVERLAY=$PWD/upstream/pogue-overlay -DDOLPHIN_POGUE_VERSION=$version $options > $out/cmake.log 2>&1 || { tail -40 $out/cmake.log; exit 1; }
        nice ninja -k ${KEEP:-1} -j ${JOBS:-6} -C $out ${TARGET:-dolphin-pogue}
        llvm-strip-21 -o $program $out/Binaries/dolphin-pogue"
    ls -l $program
done
# what the program reads from beside it
rsync -rlEc --delete build/dolphin/Data/Sys/ dist/sys/
