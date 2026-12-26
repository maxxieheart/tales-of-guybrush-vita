"""Write src/engine/meta/meta_schema_pc.inc from tools/ghidra/pc_layouts.py's table (tmp/pc_layouts.tsv).

Only classes whose PC layout differs from the iPad schema (meta_schema.inc) are written: a different
member list (names or types), or a class the iPad does not have. Type flags (kMetaFlagNoBlock = 2:
"no block around it") come from the iPad entry of the same name, else from the PC builder's own
"desc.flags |= N" (tmp/pcl_b*.c). Member flags are the PC records' (bit 0: not serialized).

Usage: python tools/ghidra/gen_pc_schema.py   (after pc_layouts.py)"""
import glob
import os
import re

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
TMP = os.path.join(ROOT, 'tmp')
OUT = os.path.join(ROOT, 'src', 'engine', 'meta', 'meta_schema_pc.inc')


# read by their own code, which already handles the PC files: Symbol (the PC registers its one
# member twice), PropertySet (its reader takes the members it finds; PC scenes and props parse)
KEEP_IPAD = {'Symbol', 'PropertySet'}


def fix_name(n):
    # MSVC template value arguments: $0 + digit d = d + 1 ("SArray<unsigned_short,$02>" -> 3)
    return re.sub(r'\$0(\d)', lambda m: str(int(m.group(1)) + 1), n)


def ipad_schema():
    s = open(os.path.join(ROOT, 'src', 'engine', 'meta', 'meta_schema.inc'), encoding='utf-8').read().split('\n')
    mem = []
    types = {}
    for l in s:
        m = re.match(r'\s*\{"([^"]+)", "([^"]+)", (0x[0-9a-f]+)\}', l)
        if m:
            mem.append((m.group(1), m.group(2), int(m.group(3), 16)))
            continue
        t = re.match(r'\s*\{"([^"]+)", (0x[0-9a-f]+), (\d+), (\d+), (\d+), (\d+)\}', l)
        if t:
            types[t.group(1)] = (int(t.group(2), 16), int(t.group(3)), int(t.group(4)), int(t.group(5)))
    return {n: (fl, cu, [(a, b) for a, b, _ in mem[f:f + c]]) for n, (fl, cu, f, c) in types.items()}


def builder_flags():
    out = {}
    for f in glob.glob(os.path.join(TMP, 'pcl_b*.c')):
        text = open(f, encoding='utf-8', errors='replace').read()
        for part in re.split(r'\n(?=// [0-9a-f]{8} )', text):
            m = re.match(r'\s*// ([0-9a-f]{8})', part)
            if not m:
                continue
            fl = 0
            for mm in re.finditer(r'\(param_1 \+ 0x10\) = \*\(uint \*\)\(param_1 \+ 0x10\) \| (0x[0-9a-f]+|\d+);', part):
                fl |= int(mm.group(1), 0)
            out[int(m.group(1), 16)] = fl
    return out


def main():
    ipad = ipad_schema()
    bflags = builder_flags()
    types, members = [], {}
    for line in open(os.path.join(TMP, 'pc_layouts.tsv')):
        r = line.rstrip('\n').split('\t')
        if r[0] == 'type':
            # a class met through two getters is listed twice: keep the first list of members
            dup = fix_name(r[1]) in members
            types.append((fix_name(r[1]), r[2], int(r[3], 16) if r[3] else None))
        elif r[0] == 'member' and not dup:
            members.setdefault(fix_name(r[1]), []).append((r[2], int(r[3], 16), fix_name(r[4])))
    # the top-level classes the crawl started from (their members, from tmp/pc_<class>.tsv)
    gname = {}
    for name, size, builder in types:
        pass
    for line in open(os.path.join(TMP, 'pc_layouts.tsv')):
        r = line.rstrip('\n').split('\t')
        if r[0] == 'type':
            gname[int(r[4], 16)] = fix_name(r[1])
    for cls, fn, size in (('D3DMesh', 'pc_d3dmesh.tsv', ''), ('T3Texture', 'pc_t3texture.tsv', '256'),
                          ('StyleGuide', 'pc_styleguide.tsv', ''),
                          # the mesh's buffers (builders 0x5ce580 / 0x5ce4a0, read off by hand)
                          ('T3IndexBuffer', 'pc_t3indexbuffer.tsv', ''), ('T3VertexBuffer', 'pc_t3vertexbuffer.tsv', '')):
        ms = []
        for line in open(os.path.join(TMP, fn)):
            if line.startswith('#'):
                continue
            n, off, fl, gt = line.rstrip('\n').split('\t')
            mf = re.search(r'(0x[0-9a-f]+|\b\d+)\s*$', fl)
            a = int(re.search(r'([0-9a-f]{8})', gt).group(1), 16)
            ms.append((n, int(mf.group(1), 0) if mf else 0, gname.get(a, '?%x' % a)))
        if cls not in members:
            types.append((cls, size, None))
            members[cls] = ms
    out = []
    seen = set()
    for name, size, builder in types:
        ms = members.get(name)
        # Symbol: the PC registers its one member twice; the iPad's reading (custom) is the same
        if not ms or name in seen or name.startswith('?') or name in KEEP_IPAD:
            continue
        seen.add(name)
        mine = [(n, t) for n, _, t in ms]
        if name in ipad and ipad[name][2] == mine:
            continue    # same as the iPad's
        if any(t.startswith('?') for _, t in mine):
            print('skipped %s: an untyped member' % name)
            continue
        if name in ipad:
            tflags, custom = ipad[name][0], ipad[name][1]
        else:
            tflags, custom = (2 if (bflags.get(builder, 0) & 2) else 0), 0
        out.append((name, tflags, custom, size, ms))
    ident = lambda n: 'kPc_' + re.sub(r'[^A-Za-z0-9]', '_', n)
    with open(OUT, 'w', newline='\n') as f:
        f.write('// The PC 2011 build\'s class layouts that differ from the iPad\'s (meta_schema.inc), extracted\n'
                '// from MonkeyIsland101.exe by tools/ghidra/pc_layouts.py and written by gen_pc_schema.py\n'
                '// (RECON.md). Used when the mounted archives are the PC\'s (version 8). Generated: do not edit.\n\n')
        for name, tflags, custom, size, ms in out:
            f.write('// %s: %d members, %s bytes\n' % (name, len(ms), size))
            f.write('static const MetaMemberDef %s[] = {\n' % ident(name))
            for n, fl, t in ms:
                f.write('    {"%s", "%s", 0x%x},\n' % (n, t, fl))
            f.write('};\n')
        f.write('\n#define TOMI_PC_TYPES \\\n')
        for name, tflags, custom, size, ms in out:
            f.write('    {"%s", 0x%x, %d, 0, %d, %s, %s}, \\\n' % (name, tflags, custom, len(ms), size or 0, ident(name)))
        f.write('\n')
    print('%d PC classes -> %s' % (len(out), OUT))
    for name, tflags, custom, size, ms in out:
        print('  %-60s flags 0x%x custom %d  %s' % (name, tflags, custom, 'new' if name not in ipad else 'differs'))


if __name__ == '__main__':
    main()
