#!/usr/bin/env python3
# the colour in the middle of a PNG, as red green blue
import struct, sys, zlib
data = open(sys.argv[1], "rb").read()
width, height, depth, kind = struct.unpack(">IIBB", data[16:26])
at, packed = 8, b""
while at < len(data):
    size, name = struct.unpack(">I4s", data[at:at + 8])
    if name == b"IDAT": packed += data[at + 8:at + 8 + size]
    at += size + 12
each = {2: 3, 6: 4}[kind]
rows, before = zlib.decompress(packed), bytes(width * each)
for y in range(height // 2 + 1):
    how, row = rows[y * (width * each + 1)], bytearray(rows[y * (width * each + 1) + 1:(y + 1) * (width * each + 1)])
    for i in range(len(row)):
        a, b, c = row[i - each] if i >= each else 0, before[i], before[i - each] if i >= each else 0
        p = a + b - c
        near = min((abs(p - a), 0, a), (abs(p - b), 1, b), (abs(p - c), 2, c))[2]
        row[i] = row[i] + [0, a, b, (a + b) // 2, near][how] & 255
    before = row
print(*before[width // 2 * each:width // 2 * each + 3])
