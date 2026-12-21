"""A game buffer (4 interleaved bitplanes) from a memory dump to a PNG, colour index as grey, for debugging.

    python tools/render_buffer.py memory.bin <address> <plane-line bytes> <lines> out.png [first byte]

<address>: hexadecimal; the PNG is plane-line*8 pixels wide; [first byte] (default 0) starts each line earlier
(negative offset, e.g. 6 to see the columns left of column 0).
"""
import struct
import sys
import zlib

mem = open(sys.argv[1], "rb").read()
base = int(sys.argv[2], 16)
pl = int(sys.argv[3])
lines = int(sys.argv[4])
out = sys.argv[5]
pre = int(sys.argv[6]) if len(sys.argv) > 6 else 0
w = pl * 8
rows = []
for y in range(lines):
    row = bytearray()
    for x in range(w):
        col = 0
        for p in range(4):
            a = base + y * pl * 4 + p * pl - pre + x // 8
            b = mem[a] if 0 <= a < len(mem) else 0
            col |= ((b >> (7 - x % 8)) & 1) << p
        row.append(col * 17)
    rows.append(b"\0" + bytes(row))
raw = zlib.compress(b"".join(rows))


def chunk(t, d):
    return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)


open(out, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, lines, 8, 0, 0, 0, 0)) +
                      chunk(b"IDAT", raw) + chunk(b"IEND", b""))
