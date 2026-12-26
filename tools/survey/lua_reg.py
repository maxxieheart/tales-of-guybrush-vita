"""Dump the Lua script-API registration of the iPad build (MonkeyIsland101, ARMv7 Mach-O).

Every API function is registered by a static constructor
("global constructors keyed to gLuaCollection<Name>") that calls
  LuaFunctionRegObject::LuaFunctionRegObject(LuaFunctionCollection&, int (*)(lua_State*), char const*)
(0x3317c -> 0x33164) with r2 = function and r3 = script name, both computed PC-relative
(ldr rX,[pc,#imm]; add rX,pc,rX). This scans those constructors (ARM mode) and tracks just
that pattern.

  python -I tools/survey/lua_reg.py exe/ios-ch1-1.1 > out/survey/lua_api.tsv
Output: script name, function address, C++ name, collection.
"""
import bisect, os, struct, sys
sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', 'formats'))
from macho import MachO

REG = {0x3317c, 0x33164}

def main(dirn):
    m = MachO(os.path.join(dirn, 'MonkeyIsland101')); d = m.d
    syms = {}
    for l in open(os.path.join(dirn, 'MonkeyIsland101_symbols.tsv'), encoding='utf-8'):
        a, t, n = l.rstrip('\n').split('\t', 2)
        if t in 'tT': syms.setdefault(int(a, 16), n)
    addrs = sorted(syms)
    data = {}
    for l in open(os.path.join(dirn, 'MonkeyIsland101_symbols.tsv'), encoding='utf-8'):
        a, t, n = l.rstrip('\n').split('\t', 2)
        if t == 'd': data.setdefault(int(a, 16), n)
    ctors = [a for a in addrs if syms[a].startswith('global constructors keyed to gLuaCollection')]
    # the registrations sit in the static initialisers (__static_initialization_and_destruction_0),
    # not always right after their constructor stub: scan all of __text, register state reset at
    # every function symbol; the collection comes from r1 (pointer loaded through the GOT).
    seg, sn, t0, tsz, toff = [s for s in m.sects if s[1] == '__text'][0]
    starts = set(addrs)
    rows, missed = [], 0
    if True:
        r = {}
        for pc in range(t0, t0 + tsz, 4):
            if pc in starts: r = {}
            w = struct.unpack_from('<I', d, m.off(pc))[0]
            cond = w >> 28
            if (w & 0x0f7f0000) == 0x051f0000:            # ldr rd, [pc, #+-imm]
                rd = (w >> 12) & 15; imm = w & 0xfff
                lit = pc + 8 + (imm if w & (1 << 23) else -imm)
                r[rd] = m.u32(lit)
            elif (w & 0x0fff0ff0) == 0x079f0000:          # ldr rd, [pc, rm]
                rd = (w >> 12) & 15; rm = w & 15
                r.pop(rd, None)
                if rm in r:
                    try: r[rd] = m.u32((r[rm] + pc + 8) & 0xffffffff)
                    except Exception: pass
            elif (w & 0x0fff0ff0) == 0x01a00000:          # mov rd, rm
                rd = (w >> 12) & 15; rm = w & 15
                if rm in r: r[rd] = r[rm]
                else: r.pop(rd, None)
            elif (w & 0x0fff0ff0) == 0x008f0000:          # add rd, pc, rm
                rd = (w >> 12) & 15; rm = w & 15
                if rm in r: r[rd] = (r[rm] + pc + 8) & 0xffffffff
            elif (w & 0x0f000000) == 0x0b000000 and cond == 14:   # bl
                off = w & 0xffffff
                if off & 0x800000: off -= 0x1000000
                t = pc + 8 + off * 4
                if t in REG:
                    if 2 in r and 3 in r:
                        f = r[2] & ~1
                        coll = data.get(r.get(1), '?').replace('gLuaCollection', '')
                        rows.append((m.cstr(r[3]), f, syms.get(f, '?'), coll))
                    else:
                        missed += 1
                r = {k: v for k, v in r.items() if k >= 4}       # r0-r3 clobbered by the call
    print('name\taddr\tfunction\tcollection')
    for n, f, s, c in rows:
        print('%s\t%08x\t%s\t%s' % (n, f, s, c))
    print('%d constructors, %d registrations, %d unresolved' % (len(ctors), len(rows), missed), file=sys.stderr)

if __name__ == '__main__':
    main(sys.argv[1])
