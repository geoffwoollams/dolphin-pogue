#!/usr/bin/env python3
# Takes the cheats out of a folder of Dolphin's settings for games: what is left are settings, and the patches that Dolphin turns
# on by itself because a game doesn't run right without them. usage: scripts/game-settings.py FOLDER
import pathlib
import re
import sys

KEEP = {"Core", "DSP", "Video", "Video_Settings", "Video_Hacks", "Video_Enhancements", "Video_Hardware", "Video_Stereoscopy", "Wii", "Controls"}


def sections(text):
    name, lines = None, []
    for line in text.splitlines():
        head = re.match(r"\[([^\]]+)\]\s*$", line)
        if head:
            yield name, lines
            name, lines = head[1], []
        else:
            lines.append(line)
    yield name, lines


def patches(lines, wanted):
    on = False
    for line in lines:
        if line.startswith("$"):
            on = line.strip() in wanted
        if on:
            yield line


for path in sorted(pathlib.Path(sys.argv[1]).glob("*.ini")):
    found = list(sections(path.read_text(encoding="utf-8", errors="surrogateescape")))
    wanted = {line.strip() for name, lines in found if name == "OnFrame_Enabled" for line in lines if line.startswith("$")}
    out = []
    for name, lines in found:
        if name == "OnFrame":
            lines = list(patches(lines, wanted))
        elif name == "OnFrame_Enabled" or name is None:
            pass
        elif name not in KEEP:
            continue
        kept = [line for line in lines if line.strip() and (name is None or not line.startswith("#"))]
        if kept:
            out += ([f"[{name}]"] if name else []) + kept + [""]
    if any(line.startswith("[") for line in out):
        path.write_text("\n".join(out), encoding="utf-8", errors="surrogateescape")
    else:
        path.unlink()
