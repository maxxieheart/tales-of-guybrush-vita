"""Telltale Tool .ttarch archives (versions 8 = PC 2011 reissue, 9 = iPad / iPhone).

Usage:
  python -I tools/formats/ttarch.py list  <archive.ttarch>           # name, size per file
  python -I tools/formats/ttarch.py types <archive.ttarch> [...]      # counts per extension
  python -I tools/formats/ttarch.py extract <archive.ttarch> <outdir> [pattern]
  python -I tools/formats/ttarch.py header <archive.ttarch>

Layout (little-endian; worked out from the files, 2026-12-08, see RECON.md):
  u32 version            8 or 9
  u32 info_mode          0 = file table in clear (all archives seen so far)
  u32 type2              2 (PC v8), 7 (iPad v9)
  u32 files_mode         1 = data stored raw, 2 = data in zlib-compressed chunks
  u32 nchunks            0 when raw; else nchunks x u32 compressed chunk sizes follow
  u32 data_size          raw: size of the data block; compressed: total compressed size
  u32 priority, u32 priority2 (9999999), u32 0, u32 0
  u32 chunk_kb           64 (iPad) / 128 (PC data) - uncompressed chunk size in KB
  u8  0
  [v9] u32 crc
  u32 info_size          (uncompressed size of the file table)
  [files_mode 2] u32 zsize, then the table as raw deflate (zlib wbits -15)
  info table (info_size bytes):
    u32 nfolders, nfolders x (u32 len, chars)
    u32 nfiles,   nfiles x (u32 len, chars, u32 0, u32 offset, u32 size)
  data (raw), or the compressed chunks back to back (raw deflate, each inflating to chunk_kb KB);
  offsets are into the uncompressed data.
"""
import os, struct, sys, zlib, fnmatch, collections


class TTArch:
    def __init__(self, path):
        self.path = path
        f = self.f = open(path, 'rb')
        rd = lambda: struct.unpack('<I', f.read(4))[0]
        h = self.h = {}
        h['version'] = rd()
        if h['version'] not in (8, 9):
            raise ValueError('ttarch version %d not handled' % h['version'])
        h['info_mode'], h['type2'], h['files_mode'] = rd(), rd(), rd()
        n = rd()
        self.chunks = [rd() for _ in range(n)]
        h['data_size'], h['priority'], h['priority2'], h['z1'], h['z2'], h['chunk_kb'] = (rd() for _ in range(6))
        h['b1'] = f.read(1)[0]
        h['crc'] = rd() if h['version'] >= 9 else None
        h['info_size'] = rd()
        if h['info_mode'] != 0:
            raise ValueError('encrypted file table (info_mode %d) not handled' % h['info_mode'])
        if h['files_mode'] == 2:            # compressed archive: file table is raw deflate too
            zsize = rd()
            info = zlib.decompress(f.read(zsize), -15)
        else:
            info = f.read(h['info_size'])
        self.data_start = f.tell()
        p = 0
        def u32():
            nonlocal p
            v = struct.unpack_from('<I', info, p)[0]; p += 4; return v
        def s():
            nonlocal p
            n = u32(); v = info[p:p + n].decode('latin-1'); p += n; return v
        self.folders = [s() for _ in range(u32())]
        self.files = []
        for _ in range(u32()):
            name = s(); z = u32(); off = u32(); size = u32()
            self.files.append((name, off, size, z))
        if p != len(info):
            print('warning: %d bytes left in file table' % (len(info) - p), file=sys.stderr)
        self.chunk_size = h['chunk_kb'] * 1024
        self.chunk_off = []
        o = self.data_start
        for c in self.chunks:
            self.chunk_off.append(o); o += c
        self._cache = (None, None)

    def _chunk(self, i):
        if self._cache[0] == i:
            return self._cache[1]
        self.f.seek(self.chunk_off[i])
        raw = self.f.read(self.chunks[i])
        d = zlib.decompress(raw, -15) if raw[:1] not in (b'\x78',) else zlib.decompress(raw)
        self._cache = (i, d)
        return d

    def read(self, off, size):
        if not self.chunks:
            self.f.seek(self.data_start + off)
            return self.f.read(size)
        out = bytearray()
        while size > 0:
            i, o = divmod(off, self.chunk_size)
            d = self._chunk(i)[o:o + size]
            out += d; off += len(d); size -= len(d)
            if not d:
                raise ValueError('read past end of data')
        return bytes(out)

    def get(self, name):
        for n, off, size, _ in self.files:
            if n.lower() == name.lower():
                return self.read(off, size)
        raise KeyError(name)


def main(argv):
    cmd = argv[1]
    if cmd == 'header':
        a = TTArch(argv[2])
        print(a.h, 'chunks', len(a.chunks), 'folders', len(a.folders), 'files', len(a.files), 'data at', a.data_start)
        for fo in a.folders[:10]: print('  folder', fo)
    elif cmd == 'list':
        a = TTArch(argv[2])
        for n, off, size, z in a.files: print('%10d %10d %s' % (off, size, n))
    elif cmd == 'types':
        c = collections.Counter(); b = collections.Counter()
        for p in argv[2:]:
            for n, off, size, z in TTArch(p).files:
                e = os.path.splitext(n)[1].lower() or '(none)'; c[e] += 1; b[e] += size
        for e, k in c.most_common(): print('%-12s %6d %12d' % (e, k, b[e]))
    elif cmd == 'extract':
        a = TTArch(argv[2]); out = argv[3]; pat = argv[4] if len(argv) > 4 else '*'
        os.makedirs(out, exist_ok=True); k = 0
        for n, off, size, z in a.files:
            if fnmatch.fnmatch(n.lower(), pat.lower()):
                open(os.path.join(out, n), 'wb').write(a.read(off, size)); k += 1
        print('extracted', k, 'files to', out)


if __name__ == '__main__':
    main(sys.argv)
