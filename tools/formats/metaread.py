"""Read Telltale meta streams (ERTM, iPad build) into Python values, driven by the class schema
dumped from the executable (out/meta_descs.tsv, tools/ghidra/DumpMetaDescs.java).

  python -I tools/formats/metaread.py dump <archive.ttarch> <file name>     # print one file
  python -I tools/formats/metaread.py check <archive.ttarch>... [--ext .scene,.prop]
                                                                          # parse all, report

Rules (from Meta::MetaOperation_Serialize 0x1e99cc and the class-specific serializers):
  - a class without its own Serialize writes its members in order; a member is skipped when
    its type's flags or its own flags have bit 0; it is wrapped in a block (u32 size counting
    itself, then the data) unless the type's or the member's flags have bit 1;
  - class flags = the getter's (MetaClassDescription_Typed<T>::GetMetaClassDescription) | the
    builder's (T::InternalGetMetaClassDescription);
  - intrinsics, String, Symbol, Handle, containers and ~45 classes have their own code below.
"""
import os, re, struct, sys, collections
sys.path.insert(0, os.path.dirname(__file__))
import metastream as ms

ROOT = ms.ROOT
SCHEMA = os.path.join(ROOT, 'out', 'meta_descs.tsv')


def tname(s):
    m = re.match(r'^MetaClassDescription_Typed<(.*)>::GetMetaClassDescription$', s)
    return m.group(1) if m else s


class Schema:
    def __init__(self, path=SCHEMA):
        self.members = {}
        self.flags = collections.Counter()
        self.custom = set()
        for l in open(path, encoding='utf-8'):
            p = l.rstrip('\n').split('\t')
            if p[0] == 'C':
                self.members.setdefault(p[1], [])
                self.flags[p[1]] |= int(p[3].split('=')[1], 16)
                if re.search(r'(^|,|=)20:', p[5]): self.custom.add(p[1])
            elif p[0] == 'M':
                self.members.setdefault(p[1], []).append(
                    (p[3], tname(p[6].split('=', 1)[1]), int(p[5].split('=')[1], 16)))
            elif p[0] == 'T':
                self.flags[p[1]] |= int(p[3].split('=')[1], 16)
                if p[2] == 'e010df08':        # Ptr<T>: PtrBase_GetMetaClassDescription 0x10df08 sets flag 1
                    self.flags[p[1]] |= 1
        # Skeleton's member list is built inline in MetaClassDescription_Typed<Skeleton>::
        # GetMetaClassDescription (0x64bf0), which the dump did not run: one member at offset 4
        self.members.setdefault('Skeleton', [('mEntries', 'DCArray<Skeleton::Entry>', 0)])
        # names by CRC64 (PropertySet stores value types by Symbol)
        self.by_crc = {}
        for n in set(self.members) | set(self.flags):
            self.by_crc[ms.crc64(n.replace('_', ' ') if n in INTRINSIC_SPELL else n)] = n
            self.by_crc[ms.crc64(n)] = n
            self.by_crc[ms.crc64(n.replace('std::', ''))] = n   # Telltale's spelling: less<T>, no std::


INTRINSIC_SPELL = {'unsigned_int', 'unsigned_long', 'unsigned_char', 'unsigned_short', 'unsigned_long_long'}
PRIM = {'int': '<i', 'long': '<i', 'unsigned_int': '<I', 'unsigned_long': '<I', 'float': '<f',
        'double': '<d', 'bool': '<?', 'char': '<b', 'unsigned_char': '<B', 'short': '<h',
        'unsigned_short': '<H', 'unsigned_long_long': '<Q', 'long_long': '<q', '__int64': '<q',
        'unsigned___int64': '<Q',
        # enums without members or class code: stored as a 4-byte int (checked on the data)
        'SoundReverbPreset': '<i'}


class ParseError(Exception):
    pass


class Reader:
    def __init__(self, schema, data, names=None):
        self.s, self.d, self.p = schema, data, 0
        self.names = names or {}
        self.debug_strings = False
        self.problems = []
        cls, self.p = ms.header(data)
        self.versions = {c: v for c, v in cls}

    # -- primitives ------------------------------------------------------------------------
    def take(self, fmt):
        if fmt == '<?':                       # MetaStream::serialize_bool writes '0' / '1'
            if self.p >= len(self.d): raise ParseError('read past end at %d' % self.p)
            c = self.d[self.p]; self.p += 1
            if c not in (0x30, 0x31): self.problems.append('bool byte %#x at %d' % (c, self.p - 1))
            return c == 0x31
        n = struct.calcsize(fmt)
        if self.p + n > len(self.d): raise ParseError('read past end at %d' % self.p)
        v = struct.unpack_from(fmt, self.d, self.p)[0]; self.p += n; return v

    def raw(self, n):
        if n > len(self.d) - self.p: raise ParseError('read past end at %d' % self.p)
        v = self.d[self.p:self.p + n]; self.p += n; return v

    def string(self):
        n = self.take('<I')
        if n > len(self.d) - self.p: raise ParseError('bad string length %d at %d' % (n, self.p - 4))
        v = self.d[self.p:self.p + n].decode('latin-1'); self.p += n; return v

    def symbol(self):
        # Symbol::MetaOperation_Serialize: u64 CRC, then a DebugString (u32 length + chars;
        # length 0 in the shipped files)
        crc = self.take('<Q')
        dbg = self.string()
        return self.names.get(crc, dbg or '#%016x' % crc)

    def error(self, msg):
        return ParseError('%s at %d' % (msg, self.p))

    # -- dispatch ----------------------------------------------------------------------------
    def read(self, t):
        if t in PRIM: return self.take(PRIM[t])
        if t == 'String': return self.string()
        if t == 'Symbol': return self.symbol()
        m = re.match(r'^(Handle|HandleLock)<.*>$', t)
        if m or t == 'HandleBase': return ('handle', self.string())   # HandleBase 0x202a84
        m = re.match(r'^(DCArray|DArray|List|Set|std::vector|std::list|std::set|Deque)<(.*)>$', t)
        if m:
            inner = split_args(m.group(2))[0]
            n = self.take('<i')
            if n < 0 or n > 1000000: raise ParseError('bad count %d for %s' % (n, t))
            return [self.read(inner) for _ in range(n)]
        m = re.match(r'^(Map|std::map)<(.*)>$', t)
        if m:
            a = split_args(m.group(2)); n = self.take('<i')
            if n < 0 or n > 1000000: raise ParseError('bad count %d for %s' % (n, t))
            return [(self.read(a[0]), self.read(a[1])) for _ in range(n)]
        m = re.match(r'^SArray<(.*)>$', t)
        if m:
            a = split_args(m.group(1)); return [self.read(a[0]) for _ in range(int(a[1]))]
        f = CUSTOM.get(t)
        if f: return f(self, t)
        if t.startswith('DependencyLoader<'): return read_dependency_loader(self, t)
        if t.startswith('KeyframedValue<') and not t.endswith('::Sample'): return read_keyframed(self, t)
        m = re.match(r'^SingleValue<(.*)>$', t)
        if m: return self.read(m.group(1))          # SingleValue<T>::MetaOperation_Serialize: the value only
        if t in FLOATS: return [self.take('<f') for _ in range(FLOATS[t])]
        if t in self.s.custom and t not in GENERIC_OK:
            ASSUMED_GENERIC[t] += 1                  # class code = generic + bookkeeping (checked by hand)
        if t not in self.s.members:
            raise ParseError('unknown type %s' % t)
        return self.generic(t)

    def generic(self, t):
        out = {}
        for name, mt, mflags in self.s.members[t]:
            tf = self.s.flags[mt]
            if (tf | mflags) & 1: continue
            if (tf | mflags) & 2:
                out[name] = self.read(mt)
            else:
                start = self.p; size = self.take('<I'); end = start + size
                if size < 4 or end > len(self.d): raise ParseError('bad block %d for %s.%s at %d' % (size, t, name, start))
                out[name] = self.read(mt)
                if self.p != end:
                    self.problems.append('%s.%s: block %d, read %d' % (t, name, size, self.p - start))
                    self.p = end
        return out


def split_args(s):
    out, depth, cur = [], 0, ''
    for ch in s:
        if ch == '<': depth += 1
        if ch == '>': depth -= 1
        if ch == ',' and depth == 0: out.append(cur.strip()); cur = ''
        else: cur += ch
    out.append(cur.strip())
    return out


# -- class-specific serializers -----------------------------------------------------------------
def read_propertyset(r, t):
    v = r.generic('PropertySet')
    start = r.p; size = r.take('<I'); end = start + size
    groups = r.take('<i'); keys = {}
    for _ in range(groups):
        vt = r.symbol() if v.get('mPropVersion') else r.string()
        n = r.take('<i')
        vtn = r.s.by_crc.get(crc_of(vt), vt) if isinstance(vt, str) and vt.startswith('#') else vt
        for _ in range(n):
            k = r.symbol()
            keys[k] = (vtn, r.read(vtn))
    if v['mPropertyFlags']['mFlags'] & 0x400:       # 0x1396a0: a second, discarded PropertySet
        v['extra'] = read_propertyset(r, t)
    if r.p != end:
        r.problems.append('PropertySet keys: block %d, read %d' % (size, r.p - start)); r.p = end
    v['keys'] = keys
    return v


def crc_of(s):
    return int(s[1:], 16)


def read_scene(r, t):
    v = r.generic('Scene')
    # LinkedList<Scene::AgentInfo>::OwnerSerialize (0x32fa5c): block { int n, n x AgentInfo }
    start = r.p; size = r.take('<I'); n = r.take('<i')
    v['agents'] = [r.generic('Scene::AgentInfo') for _ in range(n)]
    if r.p != start + size:
        r.problems.append('Scene agents: block %d, read %d' % (size, r.p - start)); r.p = start + size
    return v


# Vector3 0x11e6e8, Quaternion 0x11d870: the floats, no blocks
FLOATS = {'Vector2': 2, 'Vector3': 3, 'Vector4': 4, 'Quaternion': 4}
ASSUMED_GENERIC = collections.Counter()


ANIM_TYPES = collections.Counter()


def read_animation(r, t):
    # Animation::MetaOperation_Serialize 0x1f139c: the members (mValues is skipped), then a block:
    #   int nvalues;
    #   mVersion < 4:  int ntypes; per type the class (String if mVersion 0, else Symbol), int n,
    #                  n values (each read by its SerializeIn);
    #   mVersion >= 4: int buffer size, int ntypes; per type (Symbol class, u16 n, u16 flags);
    #                  then the values of each type in that order;
    #   mVersion > 2:  per value an int (the value's mFlags);
    #   mVersion > 1:  u16 nbytes; 0 -> per value a Symbol (its name), else nbytes of bit-packed
    #                  symbols (SymbolTable::ReadSymbol, not decoded).
    v = r.generic('Animation')
    ver = v['mVersion']
    start = r.p; size = r.take('<I'); end = start + size
    if size < 4 or end > len(r.d): raise ParseError('bad Animation block %d at %d' % (size, start))
    nvalues = r.take('<i'); vals = []
    if ver < 4:
        for _ in range(r.take('<i')):
            ty = r.string() if ver == 0 else r.symbol()
            for _ in range(r.take('<i')):
                vals.append(anim_value(r, ty))
    else:
        v['buffer_size'] = r.take('<i'); types = []
        for _ in range(r.take('<i')):
            types.append((r.symbol(), r.take('<H'), r.take('<H')))
        for ty, n, fl in types:
            for _ in range(n):
                vals.append(anim_value(r, ty))
    if len(vals) != nvalues: r.problems.append('Animation: %d values, header says %d' % (len(vals), nvalues))
    if ver > 1:
        if ver != 2: v['value_flags'] = [r.take('<i') for _ in range(nvalues)]
        nb = r.take('<H')
        if nb == 0: v['value_names'] = [r.symbol() for _ in range(nvalues)]
        else: v['value_names_packed'] = r.raw(nb)
    v['values'] = vals
    if r.p != end:
        r.problems.append('Animation values: block %d, read %d' % (size, r.p - start)); r.p = end
    return v


def bytes8(r):
    # u8 size, 0xff -> u16 size; then that many bytes (CompressedTimeKeys::SerializeIn 0x1fd590)
    n = r.take('<B')
    if n == 0xff: n = r.take('<H')
    return r.raw(n)


def anim_value(r, ty):
    # AnimationValueInterfaceBase::SerializeIn (virtual): the base (0xc7dbc) runs the class's
    # Serialize; these classes have their own.
    ANIM_TYPES[ty] += 1
    if ty in ('CompressedTransformKeys', 'CompressedQuaternionKeys2', 'CompressedVector3Keys2',
              'CompressedPhonemeKeys'):           # 0x1fdb08 0x1fc394 0x1feecc 0x1fb92c
        return (ty, bytes8(r), bytes8(r))         # bit-packed keys, then CompressedTimeKeys
    if ty in ('CompressedVertexPositionKeys', 'CompressedVertexNormalKeys'):   # 0x200630 0x1ffc2c
        keys = r.raw(r.take('<H')); a = r.take('<H'); b = r.take('<H')
        return (ty, keys, a, b, bytes8(r))
    m = re.match(r'^CompressedKeys<(.*)>$', ty)
    if m:                                         # CompressedKeys<T>::SerializeIn (0x42f630 ...)
        n = r.take('<H')                          # n x (T, float time), then 2 bits per key
        vt = 'unsigned_char' if m.group(1) == 'bool' else m.group(1)   # <bool> 0x42f52c: a raw byte 0/1
        keys = [(r.read(vt), r.take('<f')) for _ in range(n)]
        return (ty, keys, r.raw((n + 3) >> 2))
    return (ty, r.read(ty))


def read_single_vector3(r, t):
    # SingleVector3Value 0x2014f4: u32; 0xffffffff -> a Vector3 follows, else the u32 is the
    # packed value (DecompressValue)
    x = r.take('<I')
    return [r.take('<f') for _ in range(3)] if x == 0xffffffff else ('packed', x)


def read_keyframed(r, t):
    # KeyFramedValueSerializer 0x1f7248: the generic layout (its fast path reads the same bytes)
    return r.generic(t)


def read_chore(r, t):
    # Chore::MetaOperation_Serialize 0x205788: the members, then mNumResources ChoreResource and
    # mNumAgents ChoreAgent, each by its own serializer (no block around them)
    v = r.generic('Chore')
    v['resources'] = [r.read('ChoreResource') for _ in range(v['mNumResources'])]
    v['agents'] = [r.read('ChoreAgent') for _ in range(v['mNumAgents'])]
    return v


def read_chore_resource(r, t):
    # ChoreResource::MetaOperation_Serialize 0x2113e0: the members; if mbEmbedded the embedded
    # object follows: its class and the class to cast it to (String if mVersion 0, else Symbol
    # each), then the object by its class's Serialize
    v = r.generic('ChoreResource')
    if v['mbEmbedded']:
        cls = r.string() if v['mVersion'] == 0 else r.symbol()
        base = r.string() if v['mVersion'] == 0 else r.symbol()
        v['embedded'] = (cls, base, r.read(cls))
    return v


def read_dependency_loader(r, t):
    # DependencyLoader<true> 0xbe5e0: bool; if true ReadHeapObjPtrToBase<DCArray<String>> 0xb7744:
    # the object's class (Symbol), then the object
    if not r.take('<?'): return None
    cls = r.symbol()
    return (cls, r.read(cls))


CUSTOM = {
    'Animation': read_animation,
    'Procedural_LookAt': read_animation,          # 0x1f7880: Animation's serializer
    'Procedural_LookAt_Value': lambda r, t: None,  # 0x1f780c: writes nothing
    'SingleVector3Value': read_single_vector3,
    'Chore': read_chore,
    'ChoreResource': read_chore_resource,
    'PropertySet': read_propertyset,
    'Scene': read_scene,
    'Scene::AgentInfo': lambda r, t: r.generic('Scene::AgentInfo'),
}
GENERIC_OK = set()


def install_extras(schema):
    import metaread_dialog        # .dlg / .dlog / .landb / .langdb (metaread_dialog.py)
    metaread_dialog.install(schema, CUSTOM, GENERIC_OK, TOP)
    import metaread_render        # .d3dmesh / .d3dtx (metaread_render.py)
    metaread_render.install(schema, CUSTOM, GENERIC_OK, TOP)


def load_names(schema):
    n = dict(ms.load_names())
    n.update(schema.by_crc)
    return n


def parse(schema, names, data, top):
    r = Reader(schema, data, names)
    v = r.read(top)
    if r.p != len(r.d): r.problems.append('%d bytes left' % (len(r.d) - r.p))
    return v, r.problems


TOP = {'.scene': 'Scene', '.prop': 'PropertySet', '.chore': 'Chore', '.wbox': 'WalkBoxes', '.imap': 'InputMapper', '.skl': 'Skeleton', '.anm': 'Animation', '.style': 'StyleGuide', '.ptable': 'PhonemeTable', '.font': 'Font', '.d3dmesh': 'D3DMesh', '.d3dtx': 'T3Texture', '.vox': 'VoiceData', '.aud': 'AudioData', '.t3fxb': 'T3EffectBinary'}


def main(argv):
    from ttarch import TTArch
    schema = Schema(); install_extras(schema); names = load_names(schema)
    if argv[1] == 'dump':
        t = TTArch(argv[2]); d = t.get(argv[3])
        v, probs = parse(schema, names, d, TOP[os.path.splitext(argv[3])[1]])
        import pprint; pprint.pprint(v, width=140)
        print('problems:', probs)
    elif argv[1] == 'check':
        exts = ['.scene', '.prop']
        if '--ext' in argv: i = argv.index('--ext'); exts = argv[i + 1].split(','); argv = argv[:i] + argv[i + 2:]
        stats = collections.Counter(); first = collections.defaultdict(list)
        for a in argv[2:]:
            t = TTArch(a)
            for n, off, size, z in t.files:
                e = os.path.splitext(n)[1]
                if e not in exts: continue
                try:
                    v, probs = parse(schema, names, t.read(off, size), TOP[e])
                    k = 'ok' if not probs else 'problems'
                    if probs and len(first[k]) < 8: first[k].append((n, probs[:3]))
                except ParseError as ex:
                    k = 'error'
                    if len(first[k]) < 8: first[k].append((n, str(ex)))
                stats[(e, k)] += 1
        for k, c in sorted(stats.items()): print(k, c)
        print('custom classes read generically:', dict(ASSUMED_GENERIC))
        for k, l in first.items():
            print('--', k)
            for x in l: print('  ', x)


if __name__ == '__main__':
    main(sys.argv)
