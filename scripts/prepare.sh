#!/bin/bash
# Lay a copy of upstream/dolphin into build/dolphin, with patches/ over it. Changes made there that scripts/save-patches.sh
# hasn't saved are lost. scripts/build.sh does this if there is no copy yet.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
new=$(mktemp -d "$PWD/build/dolphin.XXXXXX")
trap 'rm -rf "${new:?}"' EXIT
cp -r upstream/dolphin/. "$new/"
for p in patches/*.patch; do
    [ -e "$p" ] || continue
    echo "== $p"
    # (as in a folder of its own: git apply passes over files outside the repository it is in without a word)
    GIT_CEILING_DIRECTORIES=$PWD/build git -C "$new" apply --whitespace=nowarn "$PWD/$p"
done
# only files that changed, so that what is built from the others stays
rsync -rlEc --delete "$new/" build/dolphin/
