#!/bin/bash
# Print the licences of everything linked into dolphin-pogue or built into it: a release's THIRD-PARTY.
# usage: scripts/licences.sh <tag> [aarch64]    after scripts/build.sh, of the x86_64 program or the ARM64 one
# Fails if one is missing. Adding a library: its name, and its licences' files under upstream/, go in the list.
set -euo pipefail
cd "$(dirname "$0")/.."
build=build/${KIND:-release}${2:+-$2}
show() { printf '\n======== %s\n\n' "$1"; cat; }

echo "What is in dolphin-pogue besides its own code, and the licences it comes under.

dolphin-pogue's own work is under the GPL 3.0 or later (LICENSE) and has an attribution that must be kept (NOTICE). It is made from
Dolphin (https://dolphin-emu.org), Copyright Dolphin Emulator Project, under the GPL 2.0 or later. Its source
is dolphin-pogue-$1-source.tar.xz in the same release: its own, Dolphin's, and that of the libraries below, with the scripts that
build it.

The second text is Dolphin's own list of what in it came from elsewhere. Some of what it names isn't in dolphin-pogue: Qt, LLVM, mGBA,
cubeb, cpp-ipc, Discord-RPC, MiniUPnPc, OpenAL Soft, gettext, libiconv, googletest, PulseAudio, libao and what is only for Windows or Android."
show "Dolphin: COPYING" < upstream/dolphin/COPYING
show "Dolphin: licenses.md" < upstream/dolphin/Externals/licenses.md
for f in upstream/dolphin/LICENSES/*; do show "Dolphin: ${f##*/}" < "$f"; done
show "Dolphin: the free fonts in sys/GC" < upstream/dolphin/Data/Sys/GC/font-licenses.txt
while read -r name files; do
    for f in $files; do show "$name: ${f##*/}" < "upstream/$f"; done
done <<'LIST'
bzip2 dolphin/Externals/bzip2/bzip2/LICENSE
cpp-optparse dolphin/Externals/cpp-optparse/cpp-optparse/LICENSE
enet dolphin/Externals/enet/enet/LICENSE
expr dolphin/Externals/expr/LICENSE
FatFs dolphin/Externals/FatFs/LICENSE.txt
fmt dolphin/Externals/fmt/fmt/LICENSE
glslang dolphin/Externals/glslang/glslang/LICENSE.txt
hidapi dolphin/Externals/hidapi/hidapi-src/LICENSE.txt dolphin/Externals/hidapi/hidapi-src/LICENSE-bsd.txt
imgui dolphin/Externals/imgui/imgui/LICENSE.txt
implot dolphin/Externals/implot/implot/LICENSE
liblzma dolphin/Externals/liblzma/COPYING
libspng dolphin/Externals/libspng/libspng/LICENSE
libusb dolphin/Externals/libusb/libusb/COPYING
lz4 dolphin/Externals/lz4/lz4/lib/LICENSE
LZO dolphin/Externals/LZO/COPYING
mbedtls dolphin/Externals/mbedtls/LICENSE
minizip-ng dolphin/Externals/minizip-ng/minizip-ng/LICENSE
picojson dolphin/Externals/picojson/LICENSE
pogue-overlay pogue-overlay/NOTICE pogue-overlay/COPYING.LIB pogue-overlay/THIRD-PARTY.md
pugixml dolphin/Externals/pugixml/pugixml/LICENSE.md
SFML dolphin/Externals/SFML/SFML/license.md
tinygltf dolphin/Externals/tinygltf/tinygltf/LICENSE
Vulkan-Headers dolphin/Externals/Vulkan-Headers/LICENSE.md dolphin/Externals/Vulkan-Headers/LICENSES/MIT.txt dolphin/Externals/Vulkan-Headers/LICENSES/Apache-2.0.txt
VulkanMemoryAllocator dolphin/Externals/VulkanMemoryAllocator/LICENSE.txt
watcher dolphin/Externals/watcher/watcher/license
xxhash dolphin/Externals/xxhash/xxHash/LICENSE
zlib-ng dolphin/Externals/zlib-ng/zlib-ng/LICENSE.md
zstd dolphin/Externals/zstd/zstd/LICENSE
LIST
scripts/sdl-licences.sh upstream/dolphin/Externals/SDL/SDL

# parts of others inside those libraries and inside Dolphin, with their notice in the file itself
notice() { # FILE WORDS: the comments with it, whether by /* */ or //
    awk -v what="$2" '
        function done() { if (text ~ what) { printf "%s\n", text; found = 1 } text = ""; kind = "" }
        kind == "" && /^[ \t]*\/\*/ { kind = "block" }
        kind == "" && /^[ \t]*\/\// { kind = "lines" }
        kind == "lines" && !/^[ \t]*\/\// { done(); if (/^[ \t]*\/\*/) kind = "block" }
        kind != "" { text = text $0 "\n" }
        kind == "block" && /\*\// { done() }
        END { if (kind != "") done(); exit !found }' "$1"
}
while IFS='|' read -r name file words; do
    text=$(notice "upstream/dolphin/$file" "$words") || { echo "no notice in $file" >&2; exit 1; }
    show "$name: ${file##*/}" <<< "$text"
done <<'LIST'
KissFFT, in FreeSurround|Externals/FreeSurround/source/KissFFTR.cpp|Mark Borgerding
FreeSurround|Externals/FreeSurround/include/FreeSurround/FreeSurroundDecoder.h|Christian Kothe
libpng, in libspng|Externals/libspng/libspng/spng/spng.c|PNG Reference Library License
libdivsufsort-lite, in zstd|Externals/zstd/zstd/lib/dictBuilder/divsufsort.c|Yuta Mori
xxHash, in LZ4|Externals/lz4/lz4/lib/xxhash.h|Yann Collet
JSON for Modern C++, in tinygltf|Externals/tinygltf/tinygltf/json.hpp|2013-2019 Niels Lohmann
Grisu2, in JSON for Modern C++|Externals/tinygltf/tinygltf/json.hpp|Florian Loitsch
the UTF-8 decoder, in JSON for Modern C++|Externals/tinygltf/tinygltf/json.hpp|Bjoern Hoehrmann
base64, in tinygltf|Externals/tinygltf/tinygltf/tiny_gltf.h|René Nyffenegger
dlib, in tinygltf|Externals/tinygltf/tinygltf/tiny_gltf.h|Davis E. King
stb_image, in tinygltf|Externals/tinygltf/tinygltf/stb_image.h|ALTERNATIVE A
stb_rect_pack, in imgui|Externals/imgui/imgui/imstb_rectpack.h|ALTERNATIVE A
stb_textedit, in imgui|Externals/imgui/imgui/imstb_textedit.h|ALTERNATIVE A
stb_truetype, in imgui|Externals/imgui/imgui/imstb_truetype.h|ALTERNATIVE A
ProggyClean, in imgui|Externals/imgui/imgui/imgui_draw.cpp|Tristan Grimmer
minizip, in minizip-ng|Externals/minizip-ng/minizip-ng/mz_strm_mem.c|Gilles Vollant
in Dolphin|Source/Core/Common/BitField.h|Tony Wasserka
in Dolphin|Source/Core/Common/CWDemangler.cpp|Luke Street
in Dolphin|Source/Core/Common/GekkoDisassembler.cpp|Frank Wille
in Dolphin|Source/Core/Common/GL/GLExtensions/gl_2_1.h|Khronos Group
in Dolphin|Source/Core/Common/SDCardUtil.cpp|Android Open Source Project
in Dolphin|Source/Core/Core/ARDecrypt.cpp|Parasyte
in Dolphin|Source/Core/Core/HW/EXI/EXI_DeviceIPL.cpp|Segher Boessenkool
in Dolphin|Source/Core/Core/HW/MagCard/C1231BR.cpp|tugpoat
in Dolphin|Source/Core/Core/HW/MagCard/C1231LR.cpp|wutno
in Dolphin|Source/Core/Core/HW/Sram.h|Wiedenbauer
in Dolphin|Source/Core/Core/HW/WiiSaveStructs.h|Segher Boessenkool
in Dolphin|Source/Core/Core/HW/WiimoteEmu/Encryption.cpp|Hector Martin
in Dolphin|Source/Core/Core/HW/DSPHLE/UCodes/ASnd.cpp|Hermes
in Dolphin|Source/Core/Core/IOS/IOSC.cpp|Hector Martin
in Dolphin|Source/Core/Core/IOS/USB/Bluetooth/hci.h|Maksim Yevmenkin
in Dolphin|Source/Core/Core/IOS/USB/Bluetooth/l2cap.h|Iain Hibbert
in Dolphin|Source/Core/VideoBackends/Software/Clipper.cpp|Markus Trenkwalder
in Dolphin|Source/Core/VideoCommon/Assets/CustomTextureData.cpp|Microsoft Corporation
LIST

# (one container for both of what is asked of it)
work=$(mktemp -d)
trap 'rm -rf "${work:?}"' EXIT
docker run --rm --init --network none -u "$(id -u):$(id -g)" -v "$PWD:$PWD:ro" -v "$work:/work" -w "$PWD/$build" dolphin-pogue-build \
    sh -c 'cat /usr/share/doc/libstdc++-*-dev/copyright > /work/libstdc++ && ninja -t deps > /work/deps'
show "libstdc++: copyright" < "$work/libstdc++"

# everything that went into the build is either listed above or known not to need it: under Dolphin's own licence, in its list, or shown apart from the first list
known=' Bochs_disasm FreeSurround SDL '
used=$(grep -oP "/Externals/\K[^/ ]+(?=/)" "$work/deps" | sort -u)
[ -n "$used" ] || { echo "no build to check against" >&2; exit 1; }
for d in $used; do
    [[ $known == *" $d "* ]] || grep -q "^$d " scripts/licences.sh || { echo "no licence listed for $d" >&2; exit 1; }
done
# pogue-overlay has the crates' licences
for c in upstream/crates/*/; do
    c=$(basename "$c")
    grep -qF "| ${c%-*} | ${c##*-} |" upstream/pogue-overlay/THIRD-PARTY.md || { echo "no licence listed for the crate $c" >&2; exit 1; }
done
