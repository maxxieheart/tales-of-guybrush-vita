"""Convert 24-bit BMP files (the oracle's screenshots) to PNG, optionally shrunk by an integer
factor. Usage: python -I tools/bmp2png.py [--shrink N] a.bmp ... (writes a.png next to each)."""
import struct
import sys
import zlib


def read_bmp(p):
    d = open(p, 'rb').read()
    off, w, h, bpp = struct.unpack_from('<I', d, 10)[0], *struct.unpack_from('<ii', d, 18), struct.unpack_from('<H', d, 28)[0]
    assert bpp == 24, 'only 24-bit'
    row = (w * 3 + 3) & ~3
    rows = []
    for y in range(abs(h)):
        src = y if h < 0 else abs(h) - 1 - y
        r = d[off + src * row: off + src * row + w * 3]
        rows.append(bytes(b for i in range(0, len(r), 3) for b in (r[i + 2], r[i + 1], r[i])))
    return w, abs(h), rows


def write_png(p, w, h, rows):
    raw = b''.join(b'\0' + r for r in rows)
    def chunk(t, c):
        return struct.pack('>I', len(c)) + t + c + struct.pack('>I', zlib.crc32(t + c) & 0xffffffff)
    open(p, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) +
                       chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b''))


args = sys.argv[1:]
k = 1
if args and args[0] == '--shrink':
    k = int(args[1])
    args = args[2:]
for p in args:
    w, h, rows = read_bmp(p)
    if k > 1:
        rows = [bytes(r[x * 3 * k + c] for x in range(w // k) for c in range(3)) for r in rows[::k]]
        w, h = w // k, len(rows)
    write_png(p[:-4] + '.png', w, h, rows)
    print(p[:-4] + '.png', w, h)
