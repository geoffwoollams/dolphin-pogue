"""old_state.py STATE OUT VERSION: a state of the network test as a version of the core with other states would have written it. Those before
193 had less of the network adapter in them, which is taken out; its place is known by what the test sends."""
import struct
import sys

path, out, version = sys.argv[1], sys.argv[2], int(sys.argv[3])
data = open(path, "rb").read()
cookie, length = struct.unpack_from("<II", data, 24)
base = 32 + length
_, packed, offset, size = struct.unpack_from("<HHIQ", data, base)
at = begin = base + 16 + offset
if packed:
    whole = bytearray()
    while len(whole) < size:  # LZ4's blocks, each with its length
        end = at + 4 + struct.unpack_from("<I", data, at)[0]
        at += 4
        start = len(whole)
        while at < end:
            token = data[at]
            at += 1
            count = token >> 4
            if count == 15:
                while True:
                    count += data[at]
                    at += 1
                    if data[at - 1] != 255: break
            whole += data[at:at + count]
            at += count
            if at >= end: break
            back = data[at] | data[at + 1] << 8
            at += 2
            count = (token & 15) + 4
            if count == 19:
                while True:
                    count += data[at]
                    at += 1
                    if data[at - 1] != 255: break
            assert 0 < back <= len(whole) - start
            piece = bytes(whole[-back:])
            whole += (piece * (count // back + 1))[:count]
else: whole = bytearray(data[at:])
assert len(whole) == size, (len(whole), size)
if version < 193:
    address, found = b"\0\x09\xBF\0\0", []
    place = whole.find(address)
    while place >= 0:
        memory = place - 0x20
        # what it sent last is in front of its memory: to everyone, or to one of them, and from itself
        if memory >= 0x600 and whole[memory - 0x600 + 6:memory - 0x600 + 12] == whole[place:place + 6] and whole[memory - 0x600 + 12:memory - 0x600 + 14] == b"\x88\xB5": found.append(memory)
        place = whole.find(address, place + 1)
    assert len(found) == 1, found
    memory = found[0]
    del whole[memory + 0x1000:memory + 0x1102]
    del whole[memory - 0x600 + 1518:memory]
head = bytearray(data[:begin])
struct.pack_into("<I", head, 24, 0xBAADBABE + version)
struct.pack_into("<HHIQ", head, base, struct.unpack_from("<H", head, base)[0], 0, offset, len(whole))
with open(out, "wb") as file: file.write(head + whole)
