"""Minimal Mach-O (32-bit, little-endian, thin) reader: segments/sections, address <-> file offset.
   python -I tools/formats/macho.py <exe>     # print sections"""
import struct, sys

class MachO:
    def __init__(self, path):
        self.d = d = open(path, 'rb').read()
        mg, cpu, sub, ft, nc, sc, fl = struct.unpack_from('<7I', d, 0)
        assert mg == 0xfeedface, 'thin 32-bit LE Mach-O only'
        p = 28; self.sects = []; self.segs = []
        for _ in range(nc):
            c, s = struct.unpack_from('<II', d, p)
            if c == 1:  # LC_SEGMENT
                seg = d[p+8:p+24].rstrip(b'\0').decode(); va, vs, fo, fs, _, _, ns, _ = struct.unpack_from('<8I', d, p+24)
                self.segs.append((seg, va, vs, fo, fs))
                q = p + 56
                for _ in range(ns):
                    sn = d[q:q+16].rstrip(b'\0').decode(); a, sz, off = struct.unpack_from('<3I', d, q+32)
                    self.sects.append((seg, sn, a, sz, off)); q += 68
            p += s
    def off(self, va):
        for seg, a, vs, fo, fs in self.segs:
            if a <= va < a + fs: return fo + va - a
        return None
    def va(self, off):
        for seg, a, vs, fo, fs in self.segs:
            if fo <= off < fo + fs and fs: return a + off - fo
        return None
    def u32(self, va): return struct.unpack_from('<I', self.d, self.off(va))[0]
    def cstr(self, va):
        o = self.off(va); e = self.d.index(b'\0', o); return self.d[o:e].decode('latin-1')

if __name__ == '__main__':
    m = MachO(sys.argv[1])
    for s in m.sects: print('%-8s %-18s %08x %8x off %x' % s)
