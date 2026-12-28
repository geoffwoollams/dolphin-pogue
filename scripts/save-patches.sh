#!/bin/bash
# Write the changes made in build/dolphin back to patches/ (scripts/prepare.sh throws them away otherwise).
set -euo pipefail
cd "$(dirname "$0")/.."
# upstream/dolphin in a repository that is gone again after this, to compare with
work=$(mktemp -d)
trap 'rm -rf "${work:?}"' EXIT
export GIT_DIR=$work/git GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_SYSTEM=/dev/null
git init -q --bare "$GIT_DIR"
echo '* -text' > "$GIT_DIR/info/attributes"
git --work-tree=upstream/dolphin add -Af
git --work-tree=build/dolphin add -AfN
changes() { git --work-tree="$PWD/build/dolphin" -C build/dolphin -c core.abbrev=10 diff --no-color "$@"; }
mkdir -p patches
save() { # <patch> <path>...
    changes -- "${@:2}" > "patches/$1"
}
C=Source/Core
save 01-build.patch CMakeLists.txt CMake Source/CMakeLists.txt $C/Common/CMakeLists.txt $C/Core/CMakeLists.txt $C/InputCommon $C/Common/HttpRequest.cpp $C/Common/FileUtil.cpp
save 02-picture.patch $C/VideoCommon $C/Core/HW/CPU.cpp $C/Core/HW/CPU.h
save 03-vulkan.patch $C/VideoBackends/Vulkan
save 04-sound.patch $C/AudioCommon
save 05-states.patch $C/Core/State.cpp $C/Core/State.h
save 06-memory-card.patch $C/Core/HW/GCMemcard
save 07-network-adapter.patch $C/Core/HW/EXI
save 08-wii.patch $C/Core/IOS $C/Core/HW/WiimoteReal $C/Core/WiiRoot.cpp
save 09-parts.patch $C/Core/System.cpp $C/Core/System.h
save 10-sdl.patch Externals/SDL
save 11-disc-images.patch $C/DiscIO
save 12-start.patch $C/Common/IniFile.cpp
save 13-timer.patch $C/Common/Timer.cpp $C/Common/Timer.h
# nothing left out
left=$(comm -23 <(changes --name-only | sort) <(sed -n 's|^diff --git a/.* b/||p' patches/*.patch | sort))
[ -z "$left" ] || { echo "in no patch: $left" >&2; exit 1; }
wc -l patches/*.patch | tail -13
