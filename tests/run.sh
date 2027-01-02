#!/bin/bash
# Tests dist/dolphin-pogue with small discs of its own (tests/images.py): no games, no sound, and only on a hidden desktop.
# usage: tests/run.sh [PART...]    What it made stays in build/tests/ to look at. Needs docker for the discs' program, Xvfb and gamescope.
# KIND=wayland|x11: the hidden desktop.
cd "$(dirname "$0")/.." || exit 1
work=$PWD/build/${WORK:-tests} program=${DOLPHIN_POGUE:-$PWD/dist/dolphin-pogue}
rm -rf "${work:?}"; mkdir -p "$work/discs"
export LAN_TEST_TAILSCALE=/nonexistent # not this computer's
python3 tests/images.py "$work/discs" "$work/extras" || exit 1
mkdir -p "$work/discs/none"
before=$(cd "$work" && find discs extras | sort | xargs -d '\n' stat -c '%n %s %Y' | sha256sum)
passed=0 failed=0
ok() { passed=$((passed + 1)); }
bad() { failed=$((failed + 1)); echo "FAILED: $1"; }
is() { [ "$2" = "$3" ] && ok || bad "$1: $2, not $3"; }
# a value in JSON: json FILE EXPRESSION
json() { python3 -I -c 'import json, sys
d = json.load(open(sys.argv[1]))
print(eval(sys.argv[2]))' "$1" "$2" 2>&1 | tail -1; }
export DOLPHIN_POGUE_DATA=$work/commands
info() { # PATH EXPRESSION EXPECTED
    local out=$work/info-$BASHPID.json
    timeout 60 "$program" info "$work/discs/$1" --icons "$work/icons" > "$out" 2> /dev/null
    is "info $1: $2" "$(json "$out" "$2")" "$3"
}
play() { # NAME PATH EXPECTED-STATUS [OPTION...] < SCRIPT, whose @ is the test's own folder
    local name=$1 path=$2 status=$3; shift 3
    local dir=$work/$name; mkdir -p "$dir"; sed "s#@#$dir/#g" > "$dir/script"
    # (a home of its own: the menu's screenshots go there, not among the player's pictures)
    echo "XDG_PICTURES_DIR=\"$dir\"" > "$dir/user-dirs.dirs"
    SDL_AUDIO_DRIVER=${AUDIO:-dummy} DOLPHIN_POGUE_DATA="${DATA:-$dir/data}" HOME="$dir" XDG_CONFIG_HOME="$dir" XDG_CACHE_HOME="$work/cache" __GL_SHADER_DISK_CACHE_PATH="$work/cache" DOLPHIN_POGUE_SCRIPT="$dir/script" \
        timeout -k 5 "${LIMIT:-120}" tests/hidden-desktop.sh "${KIND:-wayland}" ${ENDS:+python3 -I tests/ends.py "$dir/took"} "$program" launch "$path" --windowed "$@" > "$dir/out" 2> "$dir/err"
    is "$name: exit status" $? "$status"
}
code() { is "$1: code" "$(json "$work/$1/out" 'd["error"]["code"]')" "$2"; }
log() { grep -q -- "$2" "$work/$1/data/log.txt" && ok || bad "$1: no \"$2\" in log.txt"; }
red() { # NAME PICTURE
    local r g b; read -r r g b <<< "$(python3 -I tests/colour.py "$work/$1/$2.png" 2>&1 | tail -1)"
    [ "${r:-0}" -gt 200 ] 2> /dev/null && [ "${g:-99}" -lt 60 ] && [ "${b:-99}" -lt 60 ] && ok || bad "$1: picture $2 is $r $g $b, not red"
}
quick() { local took; took=$(cat "$work/$1/took" 2> /dev/null); [ "${took:-99999}" -lt 2500 ] && ok || bad "$1 took $took ms to end"; }
# how often the memory card says that the game was started
starts() { is "$1: the memory card" "$(grep -o 'started [0-9]* times' "$work/$1/data/log.txt" | tail -1)" "started $2 times"; }
game="$work/discs/Test Game.iso"

if [ -n "${EMULATED:-}" ]; then # tests/aarch64.sh, where a second of a game takes a minute: one game, all the way through
    play emulated "$game" 0 <<< "10 shot @1.png
20 save 1
30 load 1
40 shot @2.png
60 close"
    red emulated 1; red emulated 2; log emulated "^state 1: saved"; log emulated "^state 1: loaded"; log emulated "^ended"; starts emulated 1
    grep -q '^error' "$work/emulated/data/log.txt" && bad "emulated: an error in the log" || ok
    echo "$passed passed, $failed failed"
    [ "$failed" = 0 ]; exit
fi

part_commands() {
    local wrong; wrong=$(python3 -I tests/words.py) && ok || bad "its own words: $wrong"
    info "Test Game.iso" 'd[0]["name"], d[0]["system"], d[0]["id"], d[0]["region"], d[0]["disc"], d[0]["revision"]' "('Test Game: The Beginning', 'gamecube', 'GTSE01', 'NTSC-U', 1, 2)"
    is "the picture" "$(python3 -I -c 'import struct, sys
print(struct.unpack(">II", open(sys.argv[1], "rb").read()[16:24]))' "$work/icons/GTSE01.png" 2>&1 | tail -1)" "(96, 32)"
    is "its colour" "$(python3 -I tests/colour.py "$work/icons/GTSE01.png")" "255 0 0"
    info packed 'sorted(x["id"] for x in d)' "['GTSE01', 'GTSE01', 'GTSE01']"
    info packed/game.gcz 'd[0]["id"], d[0]["icon"] is not None' "('GTSE01', True)"
    info packed/game.rvz 'd[0]["id"], d[0]["icon"] is not None' "('GTSE01', True)"
    info europe 'd[0]["name"], d[0]["region"]' "('Prüfung', 'PAL')"
    info two 'len(d), [x.split("/")[-1] for x in d[0]["discs"]], d[0]["path"].split("/")[-1]' "(1, ['one.iso', 'two.iso'], 'one.iso')"
    info program/hello.dol 'd[0]["name"], d[0]["id"], d[0]["region"], d[0]["icon"]' "('hello', '', None, None)"
    info . 'len(d) >= 7' True
    local each
    for each in cut.iso:incomplete cut.gcz:incomplete cut.ciso:incomplete noise.iso:not-a-game noise.rvz:incomplete noise.wad:incomplete noise.dol:incomplete \
        no-blocks.gcz:incomplete large-blocks.gcz:incomplete no-chunks.rvz:incomplete partitions.rvz:incomplete parts.rvz:incomplete groups.rvz:incomplete \
        content.wad:incomplete many-files.iso:incomplete nested.iso:incomplete partitions.iso:incomplete \
        empty.iso:not-a-game text.txt:not-a-game nothing-here:no-file; do
        info "odd/${each%:*}" 'd["error"]["code"]' "${each#*:}"
    done
    info none d "[]"; is "a folder without games: status" "$("$program" info "$work/discs/none" > /dev/null; echo $?)" 0
    "$program" settings > "$work/settings.json"; is settings "$(json "$work/settings.json" 'all("default" in x and "about" in x for x in d)')" True
    "$program" controllers > "$work/controllers.json"; is controllers "$(json "$work/controllers.json" 'type(d).__name__')" list
    "$program" saves "$game" > "$work/saves.json"; is saves "$(json "$work/saves.json" d)" "{'saves': ['cards/GTSE01'], 'shared': False}"
    "$program" saves "$game" --set memory_card=shared > "$work/saves.json"; is "shared saves" "$(json "$work/saves.json" d)" "{'saves': ['cards/shared'], 'shared': True}"
    "$program" update now 2> /dev/null; is "update takes nothing else" $? 2
    mkdir -p "$work/pogue/a/runtime"; cp "$program" "$work/pogue/a/runtime/dolphin-pogue"
    is "update of Pogue's own copy" "$("$work/pogue/a/runtime/dolphin-pogue" update 2>&1; echo $?)" "dolphin-pogue: this one belongs to Pogue, which updates it
1"
    "$program" nonsense 2> /dev/null; is "a command that isn't one" $? 2
    "$program" launch 2> /dev/null; is "launch without a game" $? 2
    local setting
    for setting in nonsense=1 resolution=9 volume=101 "player_name=1st" lan=maybe core.Nowhere.Core.x=1; do
        "$program" launch "$game" --set "$setting" > "$work/setting.json" 2> /dev/null; is "$setting" "$? $(json "$work/setting.json" 'd["error"]["code"]')" "1 bad-setting"
    done
    [ -e "$work/commands" ] && bad "the commands wrote something" || ok
}
part_starts() {
    play starts "$game" 0 --title "A Game" <<< "60 shot @1.png
90 save 3
200 load 3
260 shot @2.png
280 keydown Left_Shift
281 key Escape
289 keyup Left_Shift
340 press down
355 press down
370 press down
385 press down
400 press down
415 press a
500 press b
600 hold back
603 press b
612 release back
660 press up
680 press a
740 press up
760 press a
2000 crash"
    red starts 1; red starts 2; log starts "^state 3: saved"; log starts "^state 3: loaded"
    is "the menu's screenshot" "$(find "$work/starts" -name 'A Game *.png' | wc -l)" 1
    is "the state's file" "$(ls "$work/starts/data/states/GTSE01")" slot3.state
    is "no log is left on the output" "$(cat "$work/starts/out")" ""
    play goes-on "$game" 0 <<< "1 quit"
    mkdir -p "$work/state"; cp -r "$work/starts/data" "$work/state/data"
    # what another version left: its shaders go, the lists of those that each game uses stay
    local cache=$work/state/data/core/Cache
    echo half > "$work/state/data/states/GTSE01/slot3.state123.tmp" # and what a save left that was cut short
    echo old > "$cache/version"; echo old > "$cache/Shaders/old.cache"; echo old > "$cache/GTXE01.uidcache"
    play state "$game" 0 --state 3 <<< "50 volume 30
51 volume 45
60 shot @1.png
90 quit"
    is "states that were never finished" "$(ls "$work/state/data/states/GTSE01")" slot3.state
    is "the volume" "$(cat "$work/state/data/volume")" 45
    is "another version's shaders" "$(ls "$cache/Shaders" | grep -c '^old'; cat "$cache/GTXE01.uidcache")" "0
old"
    [ "$(cat "$cache/version")" != old ] && ok || bad "the cache still says that it is another version's"
    red state 1; is "a state goes on in the middle" "$(grep -c 'test: started' "$work/state/data/log.txt")" 0
    play no-state "$game" 1 --state 4 <<< "1 quit"; code no-state bad-state
}
part_controllers() {
    play pads "$game" 0 <<< "pads 2
60 hold a
90 release a
120 hold lt
150 release lt
180 hold lx 1
210 release lx
240 keydown Space
260 keyup Space
300 menu
400 press b
500 hold y
530 release y
600 quit"
    log pads "pad 1: 0880" # the menu paused the game, and it goes on with the controller
    log pads "pad 1: 0180"; log pads "pad 1: 00c0"; log pads "pad 1: 0080 e580"
    play pads-two "$game" 0 --player keyboard=2 <<< "60 keydown C
90 keyup C
120 quit"
    log pads-two "pad 2: 0480"
    play no-pads "$game" 0 <<< "pads 0
120 quit"
    log no-pads "pad 1: 0080 8080"
}
part_x11() {
    VK_DRIVER_FILES=/nonexistent KIND=x11 play x11 "$game" 0 --set resolution=2 --set picture=sharp --set show_fps=on --set volume=40 --set graphics=opengl <<< "100 fullscreen on
200 shot @1.png
210 size 700 500
260 save 1
600 load 1
900 term"
    red x11 1; log x11 "told to end"; log x11 "OpenGL.*2 times the resolution"; log x11 "^state 1: loaded"
    AUDIO=nonsense play silent "$game" 0 <<< "120 quit"
    # the graphics card's part takes long to begin
    cc -shared -fPIC -o "$work/hurry.so" tests/slow.c || bad "hurry.so"
    LD_PRELOAD=$work/hurry.so HURRY=1 play late "$game" 0 <<< "60 quit"
    [ "${KIND:-wayland}" = x11 ] || log late "^graphics: Vulkan"
    play program "$work/discs/program/hello.dol" 0 <<< "60 shot @1.png
90 quit"
    red program 1
    play gcz "$work/discs/packed/game.gcz" 0 <<< "60 shot @1.png
90 quit"
    red gcz 1
    play ciso "$work/discs/packed/game.ciso" 0 <<< "60 shot @1.png
90 quit"
    red ciso 1
    # its other discs are found among other games, also in another format
    play swaps "$work/discs/beside/two.iso" 0 <<< "60 disc 1
160 disc 2
260 disc 3
360 quit"
    log swaps "^disc: 1"; log swaps "^disc: 2"; log swaps "^disc: 3"
}
part_saves() {
    local how i
    export ENDS=1
    for how in quit close term; do
        DATA=$work/ends/data play "ends-$how" "$game" 0 <<< "200 $how"
        quick "ends-$how"; mkdir -p "$work/ends-$how/data"; cp "$work/ends/data/log.txt" "$work/ends-$how/data/"
    done
    starts ends-quit 1; starts ends-close 2; starts ends-term 3
    # and when nothing answers any more
    export TERM_AT="hanging"
    for how in "hang window" "hang game" "hang game
240 menu"; do
        i=ends-$(tr -cs a-z - <<< "${how//240/}"); i=${i%-}
        DATA=$work/stuck/data play "$i" "$game" 0 <<< "240 $how"
        is "$i: ended in time" "$([ "$(cat "$work/$i/took")" -lt 7500 ] && echo yes)" yes
    done
    unset TERM_AT
    ENDS=
    DATA=$work/stuck/data play stuck "$game" 0 <<< "100 quit"; mkdir -p "$work/stuck/data"; starts stuck 4
    # the program is gone at once, some seconds after the game saved
    mkdir -p "$work/killed"
    cp -r "$work/ends/data" "$work/killed/data"
    play killed "$game" 139 <<< "400 crash"; code killed crashed; starts killed 4
    play killed "$game" 0 <<< "100 quit"; starts killed 5
    # a card cut short is put aside
    mkdir -p "$work/cut/data/cards/GTSE01"; head -c 5000 "$work/killed/data/cards/GTSE01/card.USA.251.raw" > "$work/cut/data/cards/GTSE01/card.USA.251.raw"
    play cut "$game" 0 <<< "150 quit"; starts cut 1
    is "the damaged card" "$(stat -c %s "$work/cut/data/cards/GTSE01/card.USA.251.raw.damaged")" 5000
    is "the new one" "$(stat -c %s "$work/cut/data/cards/GTSE01/card.USA.251.raw")" 2097152
    # one that can't be written
    mkdir -p "$work/full/data/cards/GTSE01/card.USA.251.raw.new"; touch "$work/full/data/cards/GTSE01/card.USA.251.raw.new/x"
    play full "$game" 1 <<< "200 quit"; code full card-not-saved
    # a game that only looks changes nothing
    play looks "$work/discs/europe/game.gcm" 0 <<< "150 quit"; is "a card nobody wrote on" "$(ls "$work/looks/data/cards/GTSP01")" ""
    # started again while the card is still being written: it waits
    cc -shared -fPIC -o "$work/slow.so" tests/slow.c || bad "slow.so"
    mkdir -p "$work/again-2"; : > "$work/again-2/err"
    LD_PRELOAD=$work/slow.so SLOW_UNTIL=$work/written DATA=$work/again play again-1 "$game" 0 <<< "120 quit" &
    for ((i = 0; i < 600; ++i)); do grep -qs "^ending" "$work/again/log.txt" && break; sleep 0.1; done
    (for ((i = 0; i < 100; ++i)); do grep -qs "still ending" "$work/again-2/err" && break; sleep 0.1; done; sleep 0.3; touch "$work/written") &
    DATA=$work/again play again-2 "$game" 0 <<< "60 quit"; wait
    mkdir -p "$work/again-2/data"; cp "$work/again/log.txt" "$work/again-2/data/"
    log again-2 "^the last game was still ending: waited"; starts again-2 2
    DATA=$work/twice play twice-1 "$game" 0 <<< "600 quit" &
    for ((i = 0; i < 600; ++i)); do grep -qs "first picture" "$work/twice/log.txt" && break; sleep 0.1; done
    DATA=$work/twice play twice-2 "$game" 1 <<< "1 quit"; code twice-2 already-running; wait $!
}
within() { # NAME KIND GAME [MORE...]: a test in Python, which ends with how many passed and failed
    mkdir -p "$work/$1"
    SCREEN=1920x1080 timeout -k 5 400 tests/hidden-desktop.sh "$2" python3 -I "tests/$1.py" "$program" "$3" "$work/$1" "${@:4}" > "$work/$1/found" 2>&1
    grep -v '^[0-9]* [0-9]*$' "$work/$1/found"
    read -r passed failed <<< "$(grep '^[0-9]* [0-9]*$' "$work/$1/found" || echo "0 1")"
}
# several copies side by side: each made-up controller (pads.c) is for one of them
part_players() {
    cc -shared -fPIC -O1 -o "$work/pads.so" tests/pads.c || { bad "tests/pads.c doesn't compile"; return; }
    VK_DRIVER_FILES=/nonexistent within players x11 "$game" "$work/pads.so"
}
part_parent() { VK_DRIVER_FILES=/nonexistent within part x11 "$game"; }
# downloadable content stays where it is
part_content() {
    local each words title="$work/discs/title/Test Title.wad"
    listed() { # PATH EXPRESSION EXPECTED [GAME]
        timeout 60 "$program" content list "$work/extras/$1" ${4:+--game "$4"} > "$work/listed.json" 2> /dev/null
        is "content list $1: $2" "$(json "$work/listed.json" "$2")" "$3"
    }
    local all='[(x["kind"], x["title_id"], x["games"], x["whole"], x["fits"], x["why"]) for x in d]'
    listed content.wad "$all" "[('dlc', 'wTSE', ['WTSE'], True, 'yes', '')]" "$title"
    listed content.wad 'd[0]["name"], d[0]["fits"], d[0]["path"].endswith("/extras/content.wad"), d[0]["size"] > 70000' "('content', 'unknown', True, True)"
    listed content.wad "$all" "[('dlc', 'wTSE', ['WTSE'], True, 'no', 'another-game')]" "$game"
    listed more '[(x["title_id"], x["games"], x["fits"]) for x in d]' "[('wTSE', ['WTSE'], 'yes'), ('wTXE', ['WTXE'], 'no'), ('sZCE', ['SZCE', 'SZAE', 'SZBE'], 'no')]" "$title"
    listed odd '[(x["title_id"], x["whole"]) for x in d]' "[('wTSE', False)]"
    for each in ../discs nothing-here; do listed $each d "[]"; done
    "$program" content nonsense "$work/extras" 2> /dev/null; is "content takes nothing else" $? 2
    info ../extras/more d "[]"; info ../extras/content.wad 'd["error"]["code"]' not-a-game
    info title 'd[0]["name"], d[0]["id"], d[0]["system"]' "('Test Title', 'WTSE01', 'wii')"
    words="tickets 1,parts 3,opened 1,shared part opened 1,wrong at the start 0,wrong in the middle 0,wrong at the end 0,wrong in the shared part 0,written 0,removed 0,files 4,shop 1,"
    heard() { sed -n 's/.*OSREPORT.*content: \([a-z ]* -\?[0-9]*\).*/\1/p' "$work/$1/data/log.txt" | grep -v again | tr '\n' ','; }
    play content "$title" 0 --content "$work/extras/content.wad" --content "$work/extras/more" --content "$work/nowhere" --content "$work/extras/odd/cut.wad" <<< "150 save 1
250 load 1
400 shot @1.png
410 quit"
    is "what the game found" "$(heard content)" "$words"
    red content 1; log content "^state 1: loaded"; log content "wrong again 0"
    is "read again, wrong" "$(grep -c 'wrong again -\?[1-9]' "$work/content/data/log.txt")" 0
    log content "nothing at .*nowhere"; log content "left out, as there is a newer edition"; log content "left out, as it is damaged"; log content "left out, as it belongs to another game"
    is "nothing is copied" "$(find "$work/content/data/nand" -path '*00010005*' | wc -l)" 0
    # without it: the game starts, and a state from before is loaded
    mkdir -p "$work/content-away"; cp -r "$work/content/data" "$work/content-away/"
    play content-away "$title" 0 <<< "60 load 1
260 shot @1.png
270 quit"
    red content-away 1; log content-away "content: opened 0"
}
part_lan() { within lan "${KIND:-wayland}" "$work/discs"; }

parts=("$@"); [ $# -gt 0 ] || parts=(commands content starts controllers x11 saves parent players lan)
for each in "${parts[@]}"; do
    { passed=0 failed=0; "part_$each"; echo "$passed $failed" > "$work/$each.count"; } > "$work/$each.log" 2>&1 &
done
wait
after=$(cd "$work" && find discs extras | sort | xargs -d '\n' stat -c '%n %s %Y' | sha256sum)
is "nothing written beside the discs" "$after" "$before"
for each in "${parts[@]}"; do
    cat "$work/$each.log"
    read -r p f < "$work/$each.count" || f=1
    passed=$((passed + p)) failed=$((failed + f))
done
# The picture of the window and what the desktop knows it by
mkdir -p "$work/icon"
env -u VK_DRIVER_FILES HOME="$work/icon" XDG_CONFIG_HOME="$work/icon" XDG_CACHE_HOME="$work/icon/cache" SDL_AUDIO_DRIVER=dummy DOLPHIN_POGUE_DATA="$work/icon/data" \
    timeout -k 5 $((400 * ${slower:-1})) tests/hidden-desktop.sh x11 python3 -I tests/icon.py "$program" launch "$game" --windowed
case $? in 0) ok ;; 77) echo "(not tried: the window's picture or what the desktop knows it by, which needs an X server with xprop and xwininfo)" ;; *) bad "the window's picture or what the desktop knows it by" ;; esac
echo "$passed passed, $failed failed"
[ $failed = 0 ]
