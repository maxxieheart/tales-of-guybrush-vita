"""Resolve the decompiler's PC-relative "DAT_xxxx + yyyy" pairs of the iPad build to strings or symbols.
  python -I tools/survey/pcstr.py <dat_addr>:<offset> ...      (hex)
  python -I tools/survey/pcstr.py --file out/decomp/x.c         (every pair in a decompiled file)"""
import os, re, sys
sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', 'formats'))
from macho import MachO

def main(args):
    m = MachO('exe/ios-ch1-1.1/MonkeyIsland101')
    syms = {}
    for l in open('exe/ios-ch1-1.1/MonkeyIsland101_symbols.tsv', encoding='utf-8'):
        a, t, n = l.rstrip('\n').split('\t', 2); syms.setdefault(int(a, 16), n)
    pairs = []
    if args[0] == '--file':
        txt = open(args[1], encoding='utf-8', errors='replace').read()
        pairs = [(int(a, 16), int(b, 16)) for a, b in re.findall(r'DAT_([0-9a-f]{8}) \+ 0x([0-9a-f]+)', txt)]
    else:
        pairs = [tuple(int(x, 16) for x in p.split(':')) for p in args]
    seen = set()
    for dat, off in pairs:
        if (dat, off) in seen: continue
        seen.add((dat, off))
        try: a = (m.u32(dat) + off) & 0xffffffff
        except Exception: continue
        desc = syms.get(a & ~1)
        if desc is None:
            try:
                s = m.cstr(a)
                desc = repr(s) if s and all(32 <= ord(c) < 127 for c in s) else '?'
            except Exception: desc = '?'
        print('DAT_%08x + 0x%x -> %08x %s' % (dat, off, a, desc))

if __name__ == '__main__':
    main(sys.argv[1:])
