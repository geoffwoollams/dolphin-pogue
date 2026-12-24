"""Small discs for the tests, made of tests/disc: images.py FOLDER. Uses dolphin-pogue-build's compiler."""
import os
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
                    f"clang-21 {flags} -Wl,-T,{here}/disc/{name}.ld {here}/disc/{name}.c {here}/disc/start.S -DOWN_STACK={at} -o /out/{name}.elf\n"
                    f"llvm-objcopy-21 -O binary /out/{name}.elf /out/{name}.bin" for name, at in (("game", 1), ("apploader", 0)))], check=True)
program, loader = open(f"{build}/game.bin", "rb").read(), open(f"{build}/apploader.bin", "rb").read()
assert len(program) <= 0x8000
CARD, NETWORK = 1, 2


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


def gcz(data):
    size, blocks, places, sums = 0x4000, b"", [], []
    for i in range(0, len(data), size):
        packed = zlib.compress(pad(data[i:i + size], size))
        places.append(len(blocks)), sums.append(zlib.adler32(packed))
        blocks += packed
    count = len(places)
    return (struct.pack("<IIQQII", 0xB10BC001, 0, len(blocks), len(data), size, count) + struct.pack(f"<{count}Q", *places) + struct.pack(f"<{count}I", *sums) + blocks)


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
write("europe/game.gcm", disc("GTSP01", "Prüfung", region=2))
write("two/one.iso", disc("GTTE01", "Two Discs", does=CARD))
write("two/two.iso", disc("GTTE01", "Two Discs", number=1))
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
write("odd/text.txt", b"Nothing to play\n")
os.makedirs(f"{out}/none", exist_ok=True)
