#!/bin/bash
# Build what a dolphin-pogue release publishes into dist/<tag>/, and write downloads_gamecube.txt for it.
# usage: scripts/release.sh [--no-arm64] <tag>    on a clean checkout, tagged <tag>. ARM64_ROOT as for tests/aarch64.sh
# Then publish dist/<tag>/* as the GitHub release <tag> and commit downloads_gamecube.txt.
set -euo pipefail
cd "$(dirname "$0")/.."
arm64=1; [ "${1:-}" != --no-arm64 ] || { arm64=; shift; }
arches="x86_64${arm64:+ aarch64}"
tag=$1 out=dist/$1
[ "$(git describe --tags --always --dirty)" = "$tag" ] || { echo "not a clean checkout of $tag" >&2; exit 1; }
[ -x upstream/pogue-overlay/update/release_deltas.py ] || { echo "upstream/pogue-overlay is too old: it has no update/release_deltas.py" >&2; exit 1; }
upstream/pogue-overlay/update/release_deltas.py --check || exit 1
scripts/prepare.sh
scripts/build.sh $arches
# for resolving crash reports later
scripts/keep-unstripped.sh "$tag" build/release/Binaries/dolphin-pogue=dolphin-pogue=dist/dolphin-pogue \
    ${arm64:+build/release-aarch64/Binaries/dolphin-pogue=aarch64/dolphin-pogue=dist/dolphin-pogue-aarch64}
tests/run.sh
[ -z "$arm64" ] || tests/aarch64.sh
work=$(mktemp -d)
trap 'rm -rf "${work:?}"' EXIT
mkdir -p "$out" "$work/dolphin-pogue" "$work/source"
pack() { # <folder> <archive>
    tar -C "$1" --owner=0 --group=0 --mtime=@0 --sort=name -cJf "$2" .
}
cp -r dist/dolphin-pogue dist/sys LICENSE NOTICE "$work/dolphin-pogue/"
scripts/licences.sh "$tag" > "$work/dolphin-pogue/THIRD-PARTY"
pack "$work/dolphin-pogue" "$out/dolphin-pogue-x86_64.tar.xz"
if [ -n "$arm64" ]; then
    cp dist/dolphin-pogue-aarch64 "$work/dolphin-pogue/dolphin-pogue"
    scripts/licences.sh "$tag" aarch64 > "$work/dolphin-pogue/THIRD-PARTY"
    pack "$work/dolphin-pogue" "$out/dolphin-pogue-aarch64.tar.xz"
fi
# The source
git archive --prefix="dolphin-pogue-$tag/" "$tag" | tar -C "$work/source" -xf -
echo "$tag" > "$work/source/dolphin-pogue-$tag/VERSION"
pack "$work/source" "$out/dolphin-pogue-source.tar.xz"
{
    sed -n '1,/^# ---- entries/p' downloads_gamecube.txt
    echo
    for each in runtime:x86_64 ${arm64:+runtime/arm64:aarch64}; do
        file=dolphin-pogue-${each#*:}.tar.xz
        echo "${each%:*} $tag $(sha256sum "$out/$file" | cut -d' ' -f1) 0 https://github.com/geoffwoollams/dolphin-pogue/releases/download/$tag/$file"
    done
} > "$work/list"
# the deltas from the release before, SHA256SUMS, and the list's lines about what is in each .xz
upstream/pogue-overlay/update/release_deltas.py dolphin-pogue "$tag" "$out" dolphin-pogue-x86_64.tar.xz ${arm64:+dolphin-pogue-aarch64.tar.xz} --list "$work/list"
cp "$work/list" downloads_gamecube.txt
ls -l "$out"
