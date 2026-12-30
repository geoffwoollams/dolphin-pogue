"""Small discs and titles for the tests, made of tests/disc: images.py FOLDER [CONTENT-FOLDER]. Uses dolphin-pogue-build's compiler."""
import hashlib
import os
import re
import struct
import subprocess
import sys
import zlib

out = os.path.abspath(sys.argv[1])
here = os.path.dirname(os.path.abspath(__file__))
build = f"{out}/../programs"
os.makedirs(build, exist_ok=True)
flags = "--target=powerpc-none-eabi -mcpu=750 -msoft-float -O1 -ffreestanding -fno-pic -fno-builtin -nostdlib -fuse-ld=lld-21 -Wl,--build-id=none -Wall"
subprocess.run(["docker", "run", "--rm", "--init", "--network", "none", "-u", f"{os.getuid()}:{os.getgid()}", "-v", f"{here}:{here}:ro", "-v", f"{build}:/out",
                "dolphin-pogue-build", "bash", "-ec", "\n".join(
                    f"clang-21 {flags} -Wl,-T,{here}/disc/{'game' if name == 'wii' else name}.ld {here}/disc/{name}.c {here}/disc/start.S -DOWN_STACK={at} -o /out/{name}.elf\n"
                    f"llvm-objcopy-21 -O binary /out/{name}.elf /out/{name}.bin" for name, at in (("game", 1), ("apploader", 0), ("wii", 1))) + f"""
                    clang-21 {flags} -Wl,-Ttext=0x80003400,-e,stub {here}/disc/title.S -o /out/title.elf
                    llvm-objcopy-21 -O binary -j .start /out/title.elf /out/title.bin"""], check=True)
program, loader = open(f"{build}/game.bin", "rb").read(), open(f"{build}/apploader.bin", "rb").read()
assert len(program) <= 0x8000
wii, stub = open(f"{build}/wii.bin", "rb").read(), open(f"{build}/title.bin", "rb").read()
assert len(wii) <= 0x20000 and len(stub) < 0xC00
CARD, NETWORK, CONTENT = 1, 2, 4


def pad(data, size): return data + bytes(size - len(data))


def game(does=0, color=0x515A51F0, own=1):
    at = program.index(b"SETUP!!\0") + 8
    return pad(program[:at] + struct.pack(">III", does, color, own) + program[at + 12:], 0x8000)


def banner(name, long_name):
    # 96x32 in blocks of 4x4: red, with a blue corner
    pixels = b"".join(struct.pack(">H", 0x801F if x < 8 and y < 8 else 0xFC00) for y in range(0, 32, 4) for x in range(0, 96, 4) for _ in range(16))
    text = pad(name.encode("cp1252"), 32) + pad(b"Us", 32) + pad(long_name.encode("cp1252"), 64) + pad(b"Us", 64) + pad(b"A test", 128)
    return b"BNR1" + bytes(28) + pixels + text


def disc(code, name, region=1, number=0, revision=0, title=None, **setup):
    files = [("opening.bnr", banner(name[:31], title or name)), ("last.bin", b"The end")]
    data = bytearray(0x60000)
    data[0:6], data[6], data[7] = code.encode(), number, revision
    data[0x1C:0x20] = bytes.fromhex("C2339F3D")
    data[0x20:0x20 + len(name)] = name.encode("cp1252")
    data[0x420:0x434] = struct.pack(">IIIII", 0xF000, 0x20000, 0x1000, 0x1000, 0x80003000)
    data[0x458:0x45C] = struct.pack(">I", region)
    data[0x2440:0x2450] = b"2026/12/25".ljust(16, b"\0")
    data[0x2450:0x245C] = struct.pack(">III", 0x81200000, len(loader), 0)
    data[0x2460:0x2460 + len(loader)] = loader
    # (a program's own header, for what reads the disc without starting it)
    data[0xF000:0xF100] = pad(struct.pack(">I", 0x1000), 0x48) + pad(struct.pack(">I", 0x80004000), 0x48) + pad(struct.pack(">I", 0x8000), 0x50) + pad(struct.pack(">I", 0x80004000), 0x20)
    data[0x10000:0x18000] = game(**setup)
    table, names, at = struct.pack(">III", 0x01000000, 0, len(files) + 1), b"", 0x30000
    for file, content in files:
        table += struct.pack(">III", len(names), at, len(content))
        names += file.encode() + b"\0"
        data[at:at + len(content)] = content
        at += 0x10000
    data[0x20000:0x20000 + len(table + names)] = table + names
    return bytes(data)


def ciso(data):
    size = 0x10000
    blocks = [data[i:i + size] for i in range(0, len(data), size)]
    there = [any(block) for block in blocks]
    return b"CISO" + struct.pack("<I", size) + pad(bytes(there), 0x8000 - 8) + b"".join(pad(b, size) for b, t in zip(blocks, there) if t)


def gcz(data, says=None):
    size, blocks, places, sums = 0x4000, b"", [], []
    for i in range(0, len(data), size):
        packed = zlib.compress(pad(data[i:i + size], size))
        places.append(len(blocks)), sums.append(zlib.adler32(packed))
        blocks += packed
    count = len(places)
    return (struct.pack("<IIQQII", 0xB10BC001, 0, len(blocks), len(data), size if says is None else says, count) + struct.pack(f"<{count}Q", *places) + struct.pack(f"<{count}I", *sums) + blocks)


# Not compressed. What it says of itself can be given, true or not: the numbers of its header that follow the disc's first bytes
def rvz(data, chunk=0x20000, partitions=(0, 0x30), raw=1, groups=None):
    start = 0x48 + 0xDC
    pieces = [pad(data[i:i + 0x20000], min(0x20000, len(data) - i)) for i in range(0, len(data), 0x20000)]
    table, places = start + 24, b""
    at = table + 12 * len(pieces) + 3 & ~3
    first = at
    for piece in pieces:
        places += struct.pack(">III", at >> 2, len(piece), 0)
        at += len(piece)
    entries = struct.pack(">QQII", 0x80, len(data) - 0x80, 0, len(pieces))
    second = (struct.pack(">IIiI", 1, 0, 0, chunk) + data[:0x80] + struct.pack(">IIQ", *partitions, start) + hashlib.sha1(b"").digest() +
              struct.pack(">IQIIQI", raw, start, 24, len(pieces) if groups is None else groups, table, len(places)) + bytes(8))
    head = b"RVZ\1" + struct.pack(">III", 0x01000000, 0x00030000, len(second)) + hashlib.sha1(second).digest() + struct.pack(">QQ", len(data), at)
    return pad(head + hashlib.sha1(head).digest() + second + entries + places, first) + b"".join(pieces)


# A title that says its one part is this large
def wad(size):
    contents = pad(struct.pack(">I", 0x10001), 0x18C) + struct.pack(">Q", 0x0001000154455354) + bytes(0x1DE - 0x194) + struct.pack(">HHH", 1, 0, 0)
    contents += struct.pack(">IHHQ", 0, 0, 1, size) + bytes(20)
    ticket = pad(pad(struct.pack(">I", 0x10001), 0x1DC) + struct.pack(">Q", 0x0001000154455354), 0x2A4)
    blocks = [struct.pack(">IIIIIIII", 0x20, 0x49730000, 0, 0, len(ticket), len(contents), 0x40, 0), ticket, contents, bytes(0x40)]
    return b"".join(pad(block, len(block) + 0x3F & ~0x3F) for block in blocks)


def changed(data, *changes):
    data = bytearray(data)
    for at, new in changes: data[at:at + len(new)] = new
    return bytes(data)


def nested(count): # folders in folders
    table = struct.pack(">III", 0x01000000, 0, count) + b"".join(struct.pack(">III", 0x01000000, max(i - 1, 0), count) for i in range(1, count)) + bytes(16)
    return changed(first + table, (0x424, struct.pack(">III", len(first), len(table), len(table))))


def dol(data):
    header = pad(struct.pack(">I", 0x100), 0x48) + pad(struct.pack(">I", 0x80004000), 0x48) + pad(struct.pack(">I", len(data)), 0x50) + struct.pack(">I", 0x80004000)
    return pad(header, 0x100) + data


def write(path, data):
    os.makedirs(os.path.dirname(f"{out}/{path}"), exist_ok=True)
    with open(f"{out}/{path}", "wb") as file: file.write(data)


first = disc("GTSE01", "Test Game", revision=2, title="Test Game: The Beginning", does=CARD)
write("Test Game.iso", first)
write("packed/game.ciso", ciso(first))
write("packed/game.gcz", gcz(first))
write("packed/game.rvz", rvz(first))
write("europe/game.gcm", disc("GTSP01", "Prüfung", region=2))
write("two/one.iso", disc("GTTE01", "Two Discs", does=CARD))
write("two/two.iso", disc("GTTE01", "Two Discs", number=1))
for name in "one.iso", "two.iso": write(f"beside/{name}", open(f"{out}/two/{name}", "rb").read())
write("beside/another.iso", first)
write("beside/another.rvz", rvz(first))
write("beside/three.rvz", rvz(disc("GTTE01", "Two Discs", number=2)))
write("program/hello.dol", dol(game()))
for each in 1, 2, 3: write(f"lan/{each}/game.iso", disc("GTLE01", "Network Test", does=NETWORK, own=each))
write("lan/other/game.iso", disc("GTOE01", "Another Game", does=NETWORK, own=9))
write("odd/cut.iso", first[:0x38000])
write("odd/cut.gcz", gcz(first)[:-200])
write("odd/cut.ciso", ciso(first)[:0x9000])
write("odd/noise.iso", bytes(i * 7919 >> 5 & 255 for i in range(100000)))
write("odd/noise.rvz", b"RVZ\1" + bytes(i * 31 & 255 for i in range(5000)))
write("odd/noise.wad", bytes(i * 31 & 255 for i in range(5000)))
write("odd/noise.dol", bytes(i * 31 & 255 for i in range(5000)))
write("odd/empty.iso", b"")
# Those that say what can't be
write("odd/no-blocks.gcz", gcz(first, 0))
write("odd/large-blocks.gcz", gcz(first, 0xFFFFFFF0))
write("odd/no-chunks.rvz", rvz(first, chunk=0))
write("odd/partitions.rvz", rvz(first, partitions=(0xFFFFFFFF, 0)))
write("odd/parts.rvz", rvz(first, raw=0xFFFFFFFF))
write("odd/groups.rvz", rvz(first, groups=0xFFFFFFFF))
write("odd/content.wad", wad(1 << 62))
write("odd/many-files.iso", changed(first, (0x20008, struct.pack(">I", 0x15555556))))
write("odd/nested.iso", nested(400000))
write("odd/partitions.iso", changed(first, (0, b"RTSE01"), (0x18, bytes.fromhex("5D1C9EA300000000")), (0x40000, struct.pack(">II", 0xFFFFFFFF, 0x40020 >> 2))))
write("odd/text.txt", b"Nothing to play\n")
os.makedirs(f"{out}/none", exist_ok=True)


def secret(key, start, data):
    return subprocess.run(["openssl", "enc", "-aes-128-cbc", "-nopad", "-K", key.hex(), "-iv", start.hex()], input=data, stdout=subprocess.PIPE, check=True).stdout


def title(kind, code, parts, boot=0, version=1):
    """A .wad as the Wii's shop had them: each part, with its type, is encrypted"""
    number = struct.pack(">I4s", kind, code.encode())
    with open(f"{here}/../upstream/dolphin/Source/Core/Core/IOS/IOSC.cpp") as source:
        common = bytes(int(x, 16) for x in re.findall("0x(..)", re.search(r"HANDLE_COMMON_KEY\] = \{.*?\{\{(.*?)\}\}", source.read(), re.S)[1]))
    key = b"A key for tests!"
    ticket = pad(struct.pack(">I", 0x10001) + b"test", 0x1BF) + secret(common, pad(number, 16), key)
    ticket = pad(pad(ticket, 0x1DC) + number + b"\xFF\xFF", 0x222) + b"\xFF" * 0x40
    about = pad(struct.pack(">I", 0x10001) + b"test", 0x184) + struct.pack(">Q", 0x100000000 + 58) + number + struct.pack(">IH", 1, 0x3031)
    about = pad(about, 0x1DC) + struct.pack(">HHHH", version, len(parts), boot, 0)
    data = b""
    for index, (sort, part) in enumerate(parts):
        about += struct.pack(">IHHQ", index, index, sort, len(part)) + hashlib.sha1(part).digest()
        whole = pad(part, len(part) + 15 & ~15)
        data += pad(secret(key, pad(struct.pack(">H", index), 16), whole), len(whole) + 0x3F & ~0x3F)
    blocks = [struct.pack(">IIIIIIII", 0x20, 0x49730000, 0, 0, 0x2A4, len(about), len(data), 0), pad(ticket, 0x2A4), about, data]
    return b"".join(pad(block, len(block) + 0x3F & ~0x3F) for block in blocks)


if len(sys.argv) > 2:
    at = wii.index(b"SETUP!!\0") + 8
    code = pad(wii[:at] + struct.pack(">I", CONTENT) + wii[at + 4:], len(wii) + 31 & ~31)
    header = pad(struct.pack(">II", 0x100, 0xD00), 0x48) + pad(struct.pack(">II", 0x80003400, 0x80004000), 0x48) + pad(struct.pack(">II", 0xC00, len(code)), 0x50) + pad(b"", 8) + struct.pack(">I", 0x80003400)
    write("title/Test Title.wad", title(0x10001, "WTSE", [(1, b"Nothing to see"), (1, pad(header, 0x100) + pad(stub, 0xC00) + code)], boot=1))
    out = os.path.abspath(sys.argv[2])
    words = bytes(i * 7 % 256 for i in range(70000))
    content = title(0x10005, "wTSE", [(1, b"A list of what there is"), (0x4001, words), (0x8001, words[:500])])
    write("content.wad", content)
    write("more/older.wad", title(0x10005, "wTSE", [(1, b"Old")], version=0))
    write("more/other.wad", title(0x10005, "wTXE", [(1, b"Another game's")]))
    write("more/shared.wad", title(0x10005, "sZCE", [(1, b"Songs")]))
    write("odd/cut.wad", content[:-30000])
    write("odd/noise.wad", bytes(i * 31 & 255 for i in range(5000)))
