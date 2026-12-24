#!/bin/bash
# Write upstream/ from upstream.txt, without what that says is left out. Building needs none of this: the source is here.
# usage: scripts/update-source.sh [--check] [NAME [COMMIT]]
#   NAME         only this one, or everything
#   NAME COMMIT  at another commit, branch or tag, which goes into upstream.txt. Then: scripts/prepare.sh, which says
#                whether patches/ still fit
#   --check      changes nothing, and says what in upstream/ isn't as it is there
# This is the one script that downloads source. It needs docker for the crates.
set -euo pipefail
cd "$(dirname "$0")/.."
check=
if [ "${1:-}" = --check ]; then check=1; shift; fi
only=${1:-} wanted=${2:-}
[ -z "$check" ] || [ -z "$wanted" ] || { echo "--check goes by upstream.txt's commits" >&2; exit 2; }
[ -z "$only" ] || grep -q "^$only " upstream.txt || { echo "upstream.txt has no $only" >&2; exit 2; }
mkdir -p build
all=$(mktemp -d "$PWD/build/source.XXXXXX")
trap 'rm -rf "${all:?}"' EXIT
mapfile -t names < <(grep -oP '^[^#\s]\S*' upstream.txt)
differs=0

left_out() { # NAME: its patterns
    echo '.git*'
    awk -v name="$1" '/^[^#[:space:]]/ { on = $1 == name; next } on && /^[[:space:]]/ { sub(/^[[:space:]]+/, ""); print }' upstream.txt
}
record() { # NAME COMMIT
    [ -n "$check" ] || sed -i -E "s|^($1 [^ ]+) .*|\1 $2|" upstream.txt
}
put() { # NAME: $work/new becomes upstream/NAME, or is compared with it
    local inside=() n changes
    for n in "${names[@]}"; do [[ $n == "$1"/* ]] && inside+=("--exclude=/${n#"$1"/}"); done
    if [ -z "$check" ]; then
        mkdir -p "upstream/$1"
        rsync -rlEc --delete "${inside[@]}" "$work/new/" "upstream/$1/"
        echo "  $(find "$work/new" ! -type d | wc -l) files, $(wc -l < "$work/out") left out"
    elif changes=$(rsync -rlEcni --delete "${inside[@]}" "$work/new/" "upstream/$1/" | grep -v '^\.d') && [ -n "$changes" ]; then
        echo "  DIFFERS:"; sed 's/^/    /' <<< "$changes"; differs=1
    else
        echo "  the same: $(find "$work/new" ! -type d | wc -l) files, $(wc -l < "$work/out") left out"
    fi
}

while read -r name url commit; do
    [ -z "$only" ] || [ "$only" = "$name" ] || continue
    [ -z "$wanted" ] || commit=$wanted
    echo "== $name $commit"
    work=$(mktemp -d "$all/XXXXXX"); mkdir "$work/new"; : > "$work/out"
    case $name in
        crates)
            image=$(docker build -q docker)
            docker run --rm --init -u "$(id -u):$(id -g)" -e HOME=/tmp -e CARGO_HOME=/tmp/cargo -v "$PWD/upstream:/upstream:ro" -v "$work:/work" \
                "$image" /opt/cargo/bin/cargo vendor -q --locked --versioned-dirs --manifest-path "/upstream/${commit%.lock}.toml" /work/new > /dev/null < /dev/null
            # each crate has a list of its files, which cargo goes by
            left_out "$name" | tail -n +2 > "$work/exclude"
            python3 -I - "$work/new" "$work/exclude" > "$work/out" << 'END' ;;
import json, pathlib, sys
new = pathlib.Path(sys.argv[1])
for pattern in open(sys.argv[2]).read().split("\n"):
    if pattern.startswith("#") or not pattern:
        continue
    found = list(new.glob(pattern.strip("/")))
    if not found:
        sys.exit("nothing to leave out: " + pattern)
    for path in found:
        path.unlink()
        crate = new / path.relative_to(new).parts[0]
        sums = crate / ".cargo-checksum.json"
        text = json.loads(sums.read_text())
        del text["files"][str(path.relative_to(crate))]
        sums.write_text(json.dumps(text, separators=(",", ":"), ensure_ascii=False))
        print(path.relative_to(new))
END
        *)
            git init -q --bare "$work/git"
            # the files as they are in the commit, whatever attributes they or this computer have
            echo '* -text !eol -ident -filter -working-tree-encoding' > "$work/git/info/attributes"
            g() { git --git-dir="$work/git" --work-tree="$work/new" -c core.autocrlf=false -c core.symlinks=true -c core.fileMode=true "$@"; }
            g fetch -q --depth 1 "$url" "$commit"
            commit=$(g rev-parse 'FETCH_HEAD^{commit}')
            g read-tree "$commit"
            left_out "$name" > "$work/exclude"
            g ls-files -z -c -i -X "$work/exclude" > "$work/out0"
            tr '\0' '\n' < "$work/out0" > "$work/out"
            g update-index -z --force-remove --stdin < "$work/out0"
            g checkout-index -a
            # (where a submodule goes, which is listed by itself if it is needed)
            find "${work:?}/new" -mindepth 1 -type d -empty -delete
            [ "$name" != dolphin ] || scripts/game-settings.py "$work/new/Data/Sys/GameSettings"
            record "$name" "$commit" ;;
    esac
    put "$name"
done < <(grep '^[^#[:space:]]' upstream.txt)
exit "$differs"
