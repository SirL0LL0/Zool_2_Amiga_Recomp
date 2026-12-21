"""A strip of cropped frames, one under the other (to see a movement frame by frame).
usage: python -I tools/striscia.py output.png x0 y0 x1 y1 scale file1.bmp file2.bmp ..."""
import sys, zlib, struct, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bmp_png
out, x0, y0, x1, y1, s = sys.argv[1], *map(int, sys.argv[2:7])
righe = []
for f in sys.argv[7:]:
    _, h, r = bmp_png.leggi_bmp(f)
    for y in range(y0, y1):
        riga = bytearray()
        for x in range(x0, x1):
            riga += bytes(r[y][x * 3:x * 3 + 3]) * s
        for _ in range(s): righe.append(bytes(riga))
    righe.append(b'\xff\x00\xff' * ((x1 - x0) * s))
w = (x1 - x0) * s
raw = b''.join(b'\x00' + r for r in righe)
def ch(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
open(out, 'wb').write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', w, len(righe), 8, 2, 0, 0, 0)) +
                     ch(b'IDAT', zlib.compress(raw)) + ch(b'IEND', b''))
