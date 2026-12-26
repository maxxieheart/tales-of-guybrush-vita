"""Names of the iPad build's global Symbols (property keys such as Scene::kSceneTransientKey).

Static initialisers construct them with Symbol::Symbol(char const*) (0xa2f4 / 0xa318), r0 = the
global, r1 = the string, both PC-relative (ldr rX,[pc,#imm]; add rX,pc,rX), the same pattern
tools/survey/lua_reg.py follows. Scans all of __text (ARM code).
  python -I tools/survey/symbol_globals.py exe/ios-ch1-1.1 > out/survey/symbol_globals.tsv
Output: global address, global's name, string.
"""
import bisect, os, struct, sys
sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', 'formats'))
from macho import MachO

CTOR = {0xa2f4, 0xa318}

def main(dirn):
    m = MachO(os.path.join(dirn, 'MonkeyIsland101')); d = m.d
    funcs, data = set(), {}
    for l in open(os.path.join(dirn, 'MonkeyIsland101_symbols.tsv'), encoding='utf-8'):
        a, t, n = l.rstrip('\n').split('\t', 2)
        if t in 'tT': funcs.add(int(a, 16))
        else: data.setdefault(int(a, 16), n)
    seg, sn, t0, tsz, toff = [s for s in m.sects if s[1] == '__text'][0]
    r, out = {}, {}
    for pc in range(t0, t0 + tsz, 4):
        if pc in funcs: r = {}
        w = struct.unpack_from('<I', d, m.off(pc))[0]
        if (w & 0x0f7f0000) == 0x051f0000:
            imm = w & 0xfff
            r[(w >> 12) & 15] = m.u32(pc + 8 + (imm if w & (1 << 23) else -imm))
        elif (w & 0x0fff0ff0) == 0x079f0000:
            rd, rm = (w >> 12) & 15, w & 15
            r.pop(rd, None)
            if rm in r:
                try: r[rd] = m.u32((r[rm] + pc + 8) & 0xffffffff)
                except Exception: pass
        elif (w & 0x0fff0ff0) == 0x01a00000:
            rd, rm = (w >> 12) & 15, w & 15
            if rm in r: r[rd] = r[rm]
            else: r.pop(rd, None)
        elif (w & 0x0fff0ff0) == 0x008f0000:
            rd, rm = (w >> 12) & 15, w & 15
            if rm in r: r[rd] = (r[rm] + pc + 8) & 0xffffffff
        elif (w & 0x0f000000) == 0x0b000000 and (w >> 28) == 14:
            off = w & 0xffffff
            if off & 0x800000: off -= 0x1000000
            if pc + 8 + off * 4 in CTOR and 0 in r and 1 in r:
                try: out[r[0]] = m.cstr(r[1])
                except Exception: pass
            r = {k: v for k, v in r.items() if k >= 4}
    for a in sorted(out):
        print('%08x\t%s\t%s' % (a, data.get(a, '?'), out[a]))
    print('%d global symbols' % len(out), file=sys.stderr)

if __name__ == '__main__':
    main(sys.argv[1])
