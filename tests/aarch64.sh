#!/bin/bash
# Tests dist/dolphin-pogue-aarch64 on an x86_64 computer, a little: qemu-aarch64 does its instructions one by one, and Mesa draws without
# a graphics card. It says that the program starts, reads discs and plays, and nothing about speed, a real ARM64 processor or a
# real graphics card. Takes about ten minutes.
# usage: ARM64_ROOT=FOLDER tests/aarch64.sh    FOLDER has an ARM64 Linux with Mesa's Vulkan drivers (mesa-vulkan-drivers), and is only read
cd "$(dirname "$0")/.." || exit 1
root=${ARM64_ROOT:?a folder with an ARM64 Linux in it}
[ -e "$root/usr/lib/aarch64-linux-gnu/libvulkan_lvp.so" ] || { echo "no Vulkan for ARM64 in $root" >&2; exit 2; }
command -v qemu-aarch64 > /dev/null || { echo "qemu-aarch64 is missing" >&2; exit 2; }
mkdir -p build
printf '#!/bin/sh\nexec qemu-aarch64 "%s" "$@"\n' "${DOLPHIN_POGUE:-$PWD/dist/dolphin-pogue-aarch64}" > build/emulated
chmod +x build/emulated
export QEMU_LD_PREFIX=$root VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json LP_NUM_THREADS=${LP_NUM_THREADS:-3}
DOLPHIN_POGUE=$PWD/build/emulated WORK=tests-aarch64 EMULATED=1 LIMIT=${LIMIT:-1500} exec nice tests/run.sh
