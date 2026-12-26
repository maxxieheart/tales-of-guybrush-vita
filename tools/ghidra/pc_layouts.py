"""Extract the PC 2011 build's class layouts (MetaClassDescriptions) by crawling its type getters.

A type getter (MetaClassDescription_Typed<T>::GetMetaClassDescription) on the PC looks like
    if ((desc.flags & 0x20000000) == 0) { [flags = ...;] Initialize(&type_info_ptr); desc.size = N;
                                          [builder(&desc);] }   return &desc;
and a builder (T::InternalGetMetaClassDescription) fills static member records: +0 name, +4 offset,
+8 flags, +0x10 next record, +0x18 the member type's getter; the first record goes to param_1[7].
Starting from root getters, each round decompiles the new getters and builders (one Ghidra run,
tools/ghidra/DumpFuncs.java on the project tomi_pc), names each type from its MSVC type_info
(".?AV?$DCArray@VTriangleSet@D3DMesh@@@@" -> "DCArray<D3DMesh::TriangleSet>") and parses the
members. Output: a TSV of classes and their members (tmp/pc_layouts.tsv) for gen_pc_schema.

Usage (from the project folder): python tools/ghidra/pc_layouts.py <getter hex>... [--rounds N]
The PC executable is the user's own copy (pc/...); nothing of it goes into git but this tool."""
import os
import re
import struct
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
EXE = os.path.join(ROOT, 'pc', 'Tales of Monkey Island', 'Tales of Monkey Island 1', 'MonkeyIsland101.exe')
GHIDRA = os.environ.get('GHIDRA_HEADLESS', 'analyzeHeadless')   # Ghidra's analyzeHeadless (on PATH by default)
TMP = os.path.join(ROOT, 'tmp')

# ---- the executable's bytes, by virtual address ------------------------------------------------
_exe = open(EXE, 'rb').read()
_pe = struct.unpack_from('<I', _exe, 0x3c)[0]
_base = struct.unpack_from('<I', _exe, _pe + 24 + 28)[0]
_secs = []
_o = _pe + 24 + struct.unpack_from('<H', _exe, _pe + 20)[0]
for _i in range(struct.unpack_from('<H', _exe, _pe + 6)[0]):
    vs, va, rs, ra = struct.unpack_from('<IIII', _exe, _o + 8)
    _secs.append((_base + va, rs, ra))
    _o += 40


def at(va, n=4):
    for v, rs, ra in _secs:
        if v <= va < v + rs:
            return _exe[ra + va - v: ra + va - v + n]
    return None


def u32(va):
    b = at(va)
    return struct.unpack('<I', b)[0] if b and len(b) == 4 else None


def cstr(va):
    for v, rs, ra in _secs:
        if v <= va < v + rs:
            o = ra + va - v
            e = _exe.index(b'\0', o)
            return _exe[o:e].decode('latin1')
    return None


# ---- MSVC type names -> the schema's spelling ---------------------------------------------------
PRIM = {'H': 'int', 'I': 'unsigned_int', 'J': 'long', 'K': 'unsigned_long', 'M': 'float', 'N': 'double',
        'D': 'char', 'E': 'unsigned_char', 'F': 'short', 'G': 'unsigned_short', '_N': 'bool',
        '_J': '__int64', '_K': 'unsigned___int64', 'X': 'void'}


class Demangle:
    def __init__(self, s):
        self.s, self.p, self.names = s, 0, []

    def name_list(self):   # a qualified name: Name@Outer@...@ (inner first), templates ?$Name@args@
        parts = []
        while self.p < len(self.s) and self.s[self.p] != '@':
            parts.append(self.one_name())
        self.p += 1
        return '::'.join(reversed(parts))

    def one_name(self):
        s = self.s
        if s[self.p].isdigit():   # a back reference
            n = self.names[int(s[self.p])]
            self.p += 1
            return n
        if s.startswith('?$', self.p):   # a template
            self.p += 2
            e = s.index('@', self.p)
            base = s[self.p:e]
            self.p = e + 1
            saved = self.names
            self.names = [base]
            args = []
            while self.s[self.p] != '@':
                args.append(self.type())
            self.p += 1
            self.names = saved
            n = '%s<%s>' % (base, ','.join(args))
            self.names.append(n)
            return n
        e = s.index('@', self.p)
        n = s[self.p:e]
        self.p = e + 1
        self.names.append(n)
        return n

    def type(self):
        s = self.s
        for k in ('_N', '_J', '_K'):
            if s.startswith(k, self.p):
                self.p += 2
                return PRIM[k]
        c = s[self.p]
        if c in PRIM:
            self.p += 1
            return PRIM[c]
        if c in 'VUT':   # class / struct / union
            self.p += 1
            return self.name_list()
        if c == 'W':     # enum: W4Name@@
            self.p += 2
            return self.name_list()
        if c in 'PQ':    # pointer: PAVx@@ -> Ptr-ish; kept as the pointee
            self.p += 2
            return self.type() + '*'
        if c == '$':     # template value argument ($0x)
            e = s.index('@', self.p)
            v = s[self.p:e]
            self.p = e + 1
            return v
        raise ValueError('cannot demangle %r at %d' % (s, self.p))


def type_name(mangled):
    # ".?AVT3Texture@@" / ".?AU..." / ".?AW4..." / ".?AH" (int)
    s = mangled[3:] if mangled.startswith('.?A') else mangled
    try:
        d = Demangle(s)
        t = d.type() if s[0] not in 'VUTW' else None
        if t is None:
            d.p = 0
            t = d.type()
        return t.replace('std::less<String>', 'less<String>')
    except Exception:
        return mangled


# ---- one Ghidra run: decompile the given functions ---------------------------------------------
def decompile(addrs, tag):
    out = os.path.join(TMP, 'pcl_%s.c' % tag)
    args = [GHIDRA, os.path.join(ROOT, 'ghidra'), 'tomi_pc', '-process', 'MonkeyIsland101.exe', '-readOnly',
            '-noanalysis', '-scriptPath', os.path.join(ROOT, 'tools', 'ghidra'), '-postScript', 'DumpFuncs.java',
            out] + ['%x' % a for a in addrs]
    subprocess.run(args, stdout=open(os.path.join(TMP, 'pcl_ghidra.log'), 'w'), stderr=subprocess.STDOUT)
    text = open(out, encoding='utf-8', errors='replace').read() if os.path.exists(out) else ''
    funcs = {}
    for part in re.split(r'\n(?=// [0-9a-f]{8} )', '\n' + text):
        m = re.match(r'\s*// ([0-9a-f]{8})', part)
        if m:
            funcs[int(m.group(1), 16)] = part
    return funcs


# getters of basic types carry no type_info: named by matching member names with the iPad schema
# (the same member names there have these types: int 2567 times, float 17, bool 29 ...)
KNOWN = {0x42aeb0: 'int', 0x628440: 'float', 0x628480: 'bool', 0x427a20: 'unsigned_int',
         0x5b35d0: 'unsigned_long', 0x40c300: 'unsigned___int64'}


def parse_getter(src):
    """(type name, size, builder address or None, desc address)"""
    init = re.search(r'FUN_0043fff0\(&(?:PTR_)*(?:PTR|DAT)_([0-9a-f]{8})\)', src)
    desc = re.search(r'return &DAT_([0-9a-f]{8});', src)
    name = None
    if init:
        # the argument leads (through one or two pointers) to the MSVC type_info: its name at +8
        q = int(init.group(1), 16)
        for _ in range(3):
            n = cstr(q + 8) if q else None
            if n and n.startswith('.?'):
                name = type_name(n)
                break
            q = u32(q) if q else None
    size = None
    builder = None
    if desc:
        d = int(desc.group(1), 16)
        m = re.search(r'_DAT_%08x = (0x[0-9a-f]+|\d+);' % (d + 0x14), src)
        if m:
            size = int(m.group(1), 0)
        b = re.search(r'(?:FUN|LAB)_([0-9a-f]{8})\(&DAT_%08x\)' % d, src)
        if b:
            builder = int(b.group(1), 16)
    return name, size, builder


def parse_builder(src):
    assign = {}
    for m in re.finditer(r'_?DAT_([0-9a-f]{8})\s*=\s*([^;]+);', src):
        assign[int(m.group(1), 16)] = m.group(2).strip()
    names = {a: v.strip('"') for a, v in assign.items() if v.startswith('"')}
    # names given as the address of the string (&DAT_x): read it from the program
    for a, v in assign.items():
        mm = re.match(r'&DAT_([0-9a-f]{8})$', v)
        if mm and a not in names:
            t = cstr(int(mm.group(1), 16))
            if t and re.match(r'^(m[A-Za-z0-9_]+|Baseclass_[A-Za-z0-9_:<>,]+)$', t):
                names[a] = t
    # the first record: param_1[7] or *(param_1 + 0x1c)
    m = re.search(r'param_1\[7\]\s*=\s*&DAT_([0-9a-f]{8})', src) or \
        re.search(r'\(param_1 \+ 0x1c\)\s*=\s*&DAT_([0-9a-f]{8})', src)
    r = int(m.group(1), 16) if m else None
    out, seen = [], set()

    def ref(v):
        mm = re.match(r'&?(?:DAT|LAB|FUN)_([0-9a-f]{8})', v or '')
        return int(mm.group(1), 16) if mm else None
    while r is not None and r in names and r not in seen:
        seen.add(r)
        fl = assign.get(r + 8, '0')
        mf = re.search(r'(0x[0-9a-f]+|\b\d+)\s*$', fl)
        flags = int(mf.group(1), 0) if (mf and fl.strip() != '0') else 0
        out.append((names[r], flags, ref(assign.get(r + 0x18))))
        r = ref(assign.get(r + 0x10))
    return out


def serializer_of(src):
    """the builder's specialised meta operation 0x14 (Serialize): `X = 0x14; X+4 = FUN_y;`"""
    for m in re.finditer(r'_DAT_([0-9a-f]{8}) = 0x14;\s*\n\s*_DAT_([0-9a-f]{8}) = &?(?:FUN|LAB)_([0-9a-f]{8});', src):
        if int(m.group(2), 16) == int(m.group(1), 16) + 4:
            return int(m.group(3), 16)
    return None


def inline_getters(src):
    """getter bodies copied into other functions (a container's serializer has its element's):
    Initialize(&type_info chain); desc.size = N; builder(&desc). -> [(desc, name, size, builder)]"""
    out = []
    for m in re.finditer(r'FUN_0043fff0\(&(?:PTR_)*(?:PTR|DAT)_([0-9a-f]{8})\);\s*\n\s*_DAT_([0-9a-f]{8}) = (0x[0-9a-f]+|\d+);'
                         r'\s*\n\s*(?:FUN|LAB)_([0-9a-f]{8})\(&DAT_([0-9a-f]{8})\)', src):
        desc = int(m.group(5), 16)
        if int(m.group(2), 16) != desc + 0x14:
            continue
        q, name = int(m.group(1), 16), None
        for _ in range(3):
            n = cstr(q + 8) if q else None
            if n and n.startswith('.?'):
                name = type_name(n)
                break
            q = u32(q) if q else None
        out.append((desc, name or '?d%x' % desc, int(m.group(3), 0), int(m.group(4), 16)))
    return out


def called_getters(src):
    """functions called without arguments (a container's serializer asks its element's getter)"""
    return {int(m.group(1), 16) for m in re.finditer(r'FUN_([0-9a-f]{8})\(\)', src)}


def main():
    # roots: getter addresses, or Name=builder for classes whose getter is out of reach (inlined
    # where the pattern does not match: the acting classes' serializers)
    argv = sys.argv[1:]
    if '--rounds' in argv:
        k = argv.index('--rounds')
        argv = argv[:k] + argv[k + 2:]
    args = [a for a in argv if not a.startswith('--')]
    roots = [int(a, 16) for a in args if '=' not in a]
    named = [a.split('=') for a in args if '=' in a]
    rounds = 12
    if '--rounds' in sys.argv:
        rounds = int(sys.argv[sys.argv.index('--rounds') + 1])
    types = {}       # getter -> (name, size, builder)
    members = {}     # builder -> [(member, flags, getter)]
    todo = set(roots)
    pending = []     # builders of types met through inlined getters
    for n, bh in named:
        types[0x10000000 + int(bh, 16)] = (n, None, int(bh, 16))
        pending.append(int(bh, 16))
    for rnd in range(rounds):
        getters = sorted(g for g in todo if g not in types)
        if not getters and not pending:
            break
        funcs = decompile(getters, 'g%d' % rnd) if getters else {}
        builders = [b for b in pending if b not in members]
        pending = []
        for g in getters:
            name, size, builder = parse_getter(funcs.get(g, ''))
            types[g] = (KNOWN.get(g) or name or '?%x' % g, size, builder)
            if builder and builder not in members:
                builders.append(builder)
        todo = set()
        if builders:
            bfuncs = decompile(builders, 'b%d' % rnd)
            sers = []
            for b in builders:
                ms = parse_builder(bfuncs.get(b, ''))
                members[b] = ms
                for _, _, mg in ms:
                    if mg and mg not in types:
                        todo.add(mg)
                # a container (template name): its element type comes from its serializer
                # every class with its own serializer: the types it reads beyond its members (a
                # container's elements; the acting classes' lists of palettes, groups, resources)
                so = serializer_of(bfuncs.get(b, ''))
                if so:
                    sers.append(so)
            if sers:
                sfuncs = decompile(sers, 's%d' % rnd)
                for so in sers:
                    for g in called_getters(sfuncs.get(so, '')):
                        if g not in types:
                            todo.add(g)
                    # element types whose getter is inlined there: known at once, builder next
                    for desc, name, size, builder in inline_getters(sfuncs.get(so, '')):
                        if desc not in types:
                            types[desc] = (name, size, builder)
                            if builder not in members:
                                pending.append(builder)
        print('round %d: %d getters, %d builders, %d types known' % (rnd, len(getters), len(builders), len(types)),
              file=sys.stderr)
    with open(os.path.join(TMP, 'pc_layouts.tsv'), 'w') as f:
        for g, (name, size, builder) in sorted(types.items(), key=lambda kv: kv[1][0]):
            f.write('type\t%s\t%s\t%s\t%x\n' % (name, size if size is not None else '', '%x' % builder if builder else '', g))
            for mn, fl, mg in members.get(builder, []):
                f.write('member\t%s\t%s\t0x%x\t%s\n' % (name, mn, fl, types.get(mg, ('?%x' % mg if mg else '?',))[0]))
    print('%d types -> tmp/pc_layouts.tsv' % len(types), file=sys.stderr)


if __name__ == '__main__':
    main()
