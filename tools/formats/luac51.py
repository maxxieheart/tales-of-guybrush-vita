"""Lua 5.1 bytecode reader / disassembler for Telltale's scripts (iPad build: lua_Number = 4-byte float).

  python -I tools/formats/luac51.py dis <file.lua>                  # disassemble
  python -I tools/formats/luac51.py globals <dir|files...>          # GETGLOBAL / SETGLOBAL name counts
  python -I tools/formats/luac51.py usage <lua_api.tsv> <dir|files...>   # API call-site counts

Header checked: "\\x1bLua" 0x51 format 0, little-endian, int 4, size_t 4, Instruction 4,
lua_Number 4 or 8, integral flag. Opcodes are renumbered (TT_OPS below).
"""
import os, struct, sys, collections

OPS = ('MOVE LOADK LOADBOOL LOADNIL GETUPVAL GETGLOBAL GETTABLE SETGLOBAL SETUPVAL SETTABLE '
       'NEWTABLE SELF ADD SUB MUL DIV MOD POW UNM NOT LEN CONCAT JMP EQ LT LE TEST TESTSET CALL '
       'TAILCALL RETURN FORLOOP FORPREP TFORLOOP SETLIST CLOSE CLOSURE VARARG').split()

# Telltale's numbering: the stock 38 opcodes in stock order with 7 dummy slots (X0..X6) inserted
# (luaP_opmodes at 0x5482b0 in the iPad build: 45 entries, the dummies have mode A=1 B=R C=N).
TT_OPS = ('X0 MOVE LOADK LOADBOOL LOADNIL GETUPVAL GETGLOBAL GETTABLE X1 SETGLOBAL SETUPVAL SETTABLE '
          'NEWTABLE X2 SELF X3 ADD SUB MUL DIV MOD POW UNM NOT LEN CONCAT X4 JMP EQ LT LE TEST TESTSET '
          'CALL TAILCALL X5 RETURN FORLOOP FORPREP TFORLOOP SETLIST X6 CLOSE CLOSURE VARARG').split()
TT_TO_STOCK = [OPS.index(n) if n in OPS else -1 for n in TT_OPS]


class Proto:
    pass


class Reader:
    def __init__(self, data, name='?'):
        self.d, self.p, self.name = data, 0, name
        h = data[:12]
        if h[:5] != b'\x1bLuaQ':
            raise ValueError('%s: not Lua 5.1 bytecode (%r)' % (name, h[:5]))
        fmt, endian, self.isz, self.ssz, insz, self.nsz, integral = h[5:12]
        if (fmt, endian, self.isz, self.ssz, insz) != (0, 1, 4, 4, 4):
            raise ValueError('%s: unexpected header %s' % (name, h.hex()))
        self.numfmt = {4: '<f', 8: '<d'}[self.nsz] if not integral else {4: '<i', 8: '<q'}[self.nsz]
        self.header = h
        self.p = 12
        self.main = self.function()

    def u8(self):
        v = self.d[self.p]; self.p += 1; return v
    def int(self):
        v = struct.unpack_from('<i', self.d, self.p)[0]; self.p += 4; return v
    def string(self):
        n = struct.unpack_from('<I', self.d, self.p)[0]; self.p += 4
        if n == 0: return None
        v = self.d[self.p:self.p + n - 1].decode('latin-1'); self.p += n; return v

    def function(self):
        f = Proto()
        f.source = self.string(); f.line = self.int(); f.lastline = self.int()
        f.nups, f.nparams, f.vararg, f.maxstack = self.u8(), self.u8(), self.u8(), self.u8()
        n = self.int(); f.code = list(struct.unpack_from('<%dI' % n, self.d, self.p)); self.p += 4 * n
        f.k = []
        for _ in range(self.int()):
            t = self.u8()
            if t == 0: f.k.append(None)
            elif t == 1: f.k.append(bool(self.u8()))
            elif t == 3:
                f.k.append(struct.unpack_from(self.numfmt, self.d, self.p)[0]); self.p += self.nsz
            elif t == 4: f.k.append(self.string())
            else: raise ValueError('constant type %d' % t)
        f.p = [self.function() for _ in range(self.int())]
        n = self.int(); f.lineinfo = struct.unpack_from('<%di' % n, self.d, self.p); self.p += 4 * n
        f.locvars = []
        for _ in range(self.int()):
            f.locvars.append((self.string(), self.int(), self.int()))
        f.upvalues = [self.string() for _ in range(self.int())]
        return f


def decode(w):
    """-> stock opcode number (-1 for a Telltale dummy), A, B, C, Bx, sBx"""
    op = TT_TO_STOCK[w & 63] if (w & 63) < len(TT_TO_STOCK) else -2; a = (w >> 6) & 255; c = (w >> 14) & 511; b = (w >> 23) & 511; bx = w >> 14
    return op, a, b, c, bx, bx - 131071


def walk(f):
    yield f
    for p in f.p:
        yield from walk(p)


def dis(f, out, depth=0):
    ind = '  ' * depth
    out.write('%sfunction <%s:%d,%d> params %d vararg %d stack %d ups %d\n' % (
        ind, f.source, f.line, f.lastline, f.nparams, f.vararg, f.maxstack, f.nups))
    for i, w in enumerate(f.code):
        op, a, b, c, bx, sbx = decode(w)
        name = OPS[op] if op >= 0 else 'DUMMY%d' % (w & 63)
        rk = lambda x: ('K(%r)' % (f.k[x - 256],)) if x >= 256 else 'R%d' % x
        if op in (1, 5, 7): arg = 'R%d %r' % (a, f.k[bx])
        elif op in (22, 31, 32): arg = '%d -> %d' % (sbx, i + 1 + sbx)
        elif op == 36: arg = 'R%d proto %d' % (a, bx)
        elif op in (6, 9, 11, 12, 13, 14, 15, 16, 17, 23, 24, 25): arg = 'R%d %s %s' % (a, rk(b), rk(c))
        else: arg = '%d %d %d' % (a, b, c)
        ln = f.lineinfo[i] if i < len(f.lineinfo) else 0
        out.write('%s  %4d [%4d] %-9s %s\n' % (ind, i, ln, name, arg))
    for p in f.p:
        dis(p, out, depth + 1)


def files(args):
    for a in args:
        if os.path.isdir(a):
            for n in sorted(os.listdir(a)):
                if n.lower().endswith('.lua'): yield os.path.join(a, n)
        else:
            yield a


def global_sites(path):
    """(name, kind) for every GETGLOBAL/SETGLOBAL, and called globals: a GETGLOBAL whose register
    is the function slot of a later CALL/TAILCALL in the same function (no other write between)."""
    r = Reader(open(path, 'rb').read(), path)
    got, sets, calls = collections.Counter(), collections.Counter(), collections.Counter()
    for f in walk(r.main):
        pend = {}
        for w in f.code:
            op, a, b, c, bx, sbx = decode(w)
            if op == 5:
                got[f.k[bx]] += 1; pend[a] = f.k[bx]
            elif op == 7:
                sets[f.k[bx]] += 1
            elif op in (28, 29):
                if a in pend: calls[pend[a]] += 1
                for x in [x for x in pend if x >= a]: del pend[x]
            elif op in (0, 1, 2, 3, 4, 6, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 36, 37):
                pend.pop(a, None)
                if op == 11: pend.pop(a + 1, None)
                if op == 3:
                    for x in range(a, b + 1): pend.pop(x, None)
    return got, sets, calls


def main(argv):
    cmd = argv[1]
    if cmd == 'dis':
        dis(Reader(open(argv[2], 'rb').read(), argv[2]).main, sys.stdout)
    elif cmd == 'globals':
        g = collections.Counter()
        for p in files(argv[2:]):
            got, sets, calls = global_sites(p); g.update(got)
        for n, c in g.most_common(): print('%6d %s' % (c, n))
    elif cmd == 'usage':
        api = [l.rstrip('\n').split('\t') for l in open(argv[2]).readlines()[1:]]
        got, calls, where = collections.Counter(), collections.Counter(), collections.defaultdict(set)
        for p in files(argv[3:]):
            g, s, c = global_sites(p)
            got.update(g); calls.update(c)
            for n in g: where[n].add(os.path.basename(p))
        print('name\tcalls\trefs\tscripts\tcollection\tfunction')
        for name, addr, fn, coll in sorted(api, key=lambda x: (-got[x[0]], x[0])):
            print('%s\t%d\t%d\t%d\t%s\t%s' % (name, calls[name], got[name], len(where[name]), coll.lstrip('_'), fn))


if __name__ == '__main__':
    main(sys.argv)
