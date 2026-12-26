"""Telltale meta streams ("ERTM" = MTRE, Tales of Monkey Island generation): header and class list.

  python -I tools/formats/metastream.py <file>...      # print the class table of each file

Header (little-endian): "ERTM", u32 n, n x (u64 type-name CRC64, u32 version CRC32).
Type CRC64 = CRC-64/ECMA-182 (poly 0x42F0E1EBA9EA3693, not reflected, init 0, no xorout) of the
lower-case type name, plain C++ spelling without "class " (e.g. "Scene", "Scene::AgentInfo",
"Handle<Scene>"). Candidate names come from out/meta_names.txt, made from the iPad symbol table:
  python -I tools/formats/metastream.py --names exe/ios-ch1-1.1/MonkeyIsland101_symbols.tsv
"""
import os, re, struct, sys

POLY = 0x42F0E1EBA9EA3693
_T = []
for i in range(256):
    c = i << 56
    for _ in range(8):
        c = ((c << 1) ^ POLY) if c & (1 << 63) else (c << 1)
    _T.append(c & 0xffffffffffffffff)

def crc64(s):
    c = 0
    for b in s.lower().encode('latin-1'):
        c = (_T[((c >> 56) ^ b) & 255] ^ (c << 8)) & 0xffffffffffffffff
    return c

# TOMI_ROOT: the checkout that holds out/ (a git worktree has none of the git-ignored folders)
ROOT = os.environ.get('TOMI_ROOT') or os.path.join(os.path.dirname(__file__), '..', '..')
NAMES_FILE = os.path.join(ROOT, 'out', 'meta_names.txt')

def load_names():
    if not os.path.exists(NAMES_FILE): return {}
    return {crc64(n): n for n in open(NAMES_FILE, encoding='latin-1').read().splitlines() if n}

def header(d):
    assert d[:4] == b'ERTM', d[:4]
    n = struct.unpack_from('<I', d, 4)[0]
    cls = [struct.unpack_from('<QI', d, 8 + 12 * i) for i in range(n)]
    return cls, 8 + 12 * n

BASIC = ['bool', 'char', 'short', 'int', 'long', 'float', 'double', 'int8', 'uint8', 'int16', 'uint16',
         'int32', 'uint32', 'int64', 'uint64', 'unsigned char', 'unsigned short', 'unsigned int',
         'unsigned long', 'unsigned __int64', '__int64', 'String', 'Symbol', 'Flags', 'Vector2',
         'Vector3', 'Vector4', 'Quaternion', 'Color', 'Rect', 'Transform', 'BoundingBox', 'Sphere']

def names_from_symbols(path):
    out = set(BASIC)
    for l in open(path, encoding='utf-8'):
        n = l.rstrip('\n').split('\t', 2)[2]
        for m in re.finditer(r'MetaClassDescription_Typed<(.+?)>::', n): out.add(m.group(1))
        for m in re.finditer(r'([A-Za-z_]\w*(?:::[A-Za-z_]\w*)*(?:<[^()]*?>)?)::', n): out.add(m.group(1))
        for m in re.finditer(r'[(,]\s*(?:const )?([A-Za-z_][\w:]*(?:<[^()]*?>)?)', n): out.add(m.group(1))
    return sorted(out)

if __name__ == '__main__':
    if sys.argv[1] == '--names':
        open(NAMES_FILE, 'w', encoding='latin-1').write('\n'.join(names_from_symbols(sys.argv[2])) + '\n')
        sys.exit()
    names = load_names()
    for p in sys.argv[1:]:
        cls, end = header(open(p, 'rb').read())
        print(p, 'classes', len(cls), 'data at', end)
        for c, v in cls: print('   %016x %08x %s' % (c, v, names.get(c, '?')))
