#!/usr/bin/env python3
"""The program's own words (words.cpp): every language of the menu has them all, and the menu's fonts, which only have the
Chinese, Japanese and Korean characters named in hosts.txt, have theirs. Prints what is wrong."""
import pathlib
import re
import sys

root = pathlib.Path(__file__).resolve().parent.parent
overlay = root / "upstream/pogue-overlay"
rows = re.findall(r'^  \{"([\w-]+)", \{(.*)\}\},$', (root / "src/words.cpp").read_text(encoding="utf8"), re.M)
words = {language: re.findall(r'"((?:[^"\\]|\\.)*)"', texts) for language, texts in rows}
fonts = dict(line.split(": ", 1) for line in (overlay / "core/fonts/hosts.txt").read_text(encoding="utf8").splitlines())
wrong = [f"no {each}" for each in {"en", *(po.stem for po in (overlay / "i18n").glob("*.po"))} - words.keys()]
for language, texts in words.items():
    if len(texts) != len(words["en"]) or not all(texts):
        wrong.append(f"{language}: {len(texts)} words")
    if language in fonts:
        # (accents and punctuation are in all of them)
        wrong += [f"{language}: hosts.txt has no {c}" for c in sorted(set("".join(texts)) - set(fonts[language])) if ord(c) >= 0x3400 and ord(c) < 0xFF00]
print("\n".join(wrong), end="")
sys.exit(bool(wrong))
