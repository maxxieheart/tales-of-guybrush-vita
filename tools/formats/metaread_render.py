"""Meshes (.d3dmesh = D3DMesh) and textures (.d3dtx = T3Texture) of the iPad build, on top of
metaread.py (installed by metaread.install_extras). docs/formats.md 2.2-2.3.

  python -I tools/formats/metaread.py check <archives>... --ext .d3dmesh,.d3dtx
  python -I tools/formats/metaread_render.py mesh <archive> <name.d3dmesh>   # summary + vertices
  python -I tools/formats/metaread_render.py tex <archive> <name.d3dtx> [out.png]

D3DMesh::MetaOperation_Serialize (0x2475bc): the members, then by mFlags (+0x14) the buffers:
  bit 0        T3IndexBuffer: members, then the indices; mFlags bit 0 = compressed
               (T3IndexBuffer::Decompress 0x24443c), else mNumIndicies x 2 or 4 bytes
  bit 1/2/0x40/0x80/0x100/0x200/0x400/0x10
               separate position / normal / UV / tangent / weight streams, each a T3VertexBuffer
               and its (optionally compressed) data - no Ch. 1 mesh has them (not read here)
  bit 0x20, 0x800 (if mbVertexAlphaSupport), 8 (if mbMeshHasSmoothNormalsSupport),
  0x200000, 0x400000
               T3VertexBuffer (generic members) + mNumVerts x mVertSize raw bytes
               (T3VertexBuffer::Serialize 0x24bffc). Ch. 1: one interleaved buffer (0x200000), plus
               0x400000 on skinned meshes.
D3DMesh::TriangleSet (0x246750): the members, a String, a second String if
mbHasPixelShader_RemoveMe, an Octree_Triangles if mbHasOctree.
"""
import os, struct, sys
sys.path.insert(0, os.path.dirname(__file__))
import metaread as mr

# mesh buffer bits -> name (D3DMesh member offsets +0x6c ...)
MESH_RAW_BUFFERS = [(0x20, 'bone_indices'), (0x800, 'colors'), (0x8, 'smooth_normals'),
                    (0x200000, 'vertices'), (0x400000, 'skin')]
MESH_UNSUPPORTED = 0x2 | 0x4 | 0x10 | 0x40 | 0x80 | 0x100 | 0x200 | 0x400


def bits(buf, pos, n):
    # BitBufferReadOffset (0x24062c): little-endian bit stream, bit 0 = lowest bit of byte 0
    if n == 0: return 0
    b = pos >> 3
    v = int.from_bytes(buf[b:b + 8].ljust(8, b'\0'), 'little')
    return (v >> (pos & 7)) & ((1 << n) - 1)


def read_indices(r, ib):
    n = ib['mNumIndicies']
    if not ib['mFlags']['mFlags'] & 1:
        size = 2 if ib['mFormat'] == 101 else 4
        raw = r.raw(n * size)
        return list(struct.unpack('<%d%s' % (n, 'H' if size == 2 else 'I'), raw))
    # T3IndexBuffer::Decompress 0x24443c: u16 first index, u32 nbytes, bit stream of runs:
    # 4 bits width w, 7 bits count c, then c x (1 bit sign, w bits magnitude): deltas
    cur = r.take('<H'); nb = r.take('<I'); buf = r.raw(nb)
    out = [cur]; pos = 0
    while len(out) < n:
        if pos + 11 > nb * 8: raise mr.ParseError('index stream ends early')
        w = bits(buf, pos, 4); c = bits(buf, pos + 4, 7); pos += 11
        for _ in range(c):
            s = bits(buf, pos, 1); m = bits(buf, pos + 1, w); pos += 1 + w
            cur = (cur - m if s else cur + m) & 0xffff
            out.append(cur)
    return out[:n]


def read_vertex_buffer(r):
    vb = r.generic('T3VertexBuffer')
    vb['data'] = r.raw(vb['mNumVerts'] * vb['mVertSize']) if vb['mNumVerts'] and vb['mVertSize'] else b''
    return vb


def read_d3dmesh(r, t):
    v = r.generic('D3DMesh')
    f = v['mFlags']['mFlags']
    if f & MESH_UNSUPPORTED:
        raise mr.ParseError('mesh with separate vertex streams (flags %#x) not handled' % f)
    if f & 1:
        ib = r.generic('T3IndexBuffer')
        ib['indices'] = read_indices(r, ib)
        v['index_buffer'] = ib
    for bit, name in MESH_RAW_BUFFERS:
        if not f & bit: continue
        if bit == 0x800 and not v['mbVertexAlphaSupport']: continue
        if bit == 0x8 and not v['mbMeshHasSmoothNormalsSupport']: continue
        v[name] = read_vertex_buffer(r)
    return v


def read_triangle_set(r, t):
    v = r.generic('D3DMesh::TriangleSet')
    v['shader_names'] = [r.string()]
    if v['mbHasPixelShader_RemoveMe']: v['shader_names'].append(r.string())
    if v['mbHasOctree']: raise mr.ParseError('Octree_Triangles not handled')   # none in Ch. 1
    return v


def read_toolprops(r, t):
    # ToolProps::MetaOperation_Serialize 0x4050f8: bool; when true a PropertySet (thrown away)
    return mr.read_propertyset(r, 'PropertySet') if r.take('<?') else None


# PVR v2 pixel formats (header +0x10, low byte), as T3Texture::MetaOperation_Serialize maps them
PVR_FORMATS = {0x0c: 'PVRTC2', 0x0d: 'PVRTC4', 0x10: 'RGBA4444', 0x11: 'RGBA5551', 0x13: 'RGB565'}


def read_t3texture(r, t):
    # T3Texture::MetaOperation_Serialize 0xe8108: the members, then
    #   mbHasTextureData: int n + n bytes (old data, skipped by the original)
    #   mTextureDataFormats & 2 and mTplTexutreDataSize > 0: that many bytes (skipped)
    #   & 0x400: int n + a PVR v2 file of n bytes (the image)
    #   & 8, & 0x20, & 0x10: another T3Texture each (& 0x10: a detail-brightness level)
    v = r.generic('T3Texture')
    fmts = v['mTextureDataFormats']['mFlags']
    if v['mbHasTextureData']:
        v['old_data'] = r.raw(r.take('<i'))
    if fmts & 2 and v['mTplTexutreDataSize'] > 0:
        r.raw(v['mTplTexutreDataSize'])
    if fmts & 0x400:
        pvr = r.raw(r.take('<i'))
        v['pvr'] = parse_pvr(pvr)
    for bit, name in ((8, 'sub8'), (0x20, 'sub20'), (0x10, 'sub10')):
        if fmts & bit: v[name] = read_t3texture(r, t)
    return v


def parse_pvr(b):
    # PVR v2 header (PowerVR SDK): size, height, width, mip count, flags (format in the low
    # byte), data size, bpp, r/g/b/a masks, 'PVR!', surface count
    (hsize, h, w, mips, flags, dsize, bpp, rm, gm, bm, am, tag, nsurf) = struct.unpack_from('<11I4sI', b)
    if tag != b'PVR!': raise mr.ParseError('not a PVR v2 image')
    return {'width': w, 'height': h, 'mips': mips + 1, 'format': PVR_FORMATS.get(flags & 0xff, flags & 0xff),
            'has_alpha': am != 0, 'data': b[hsize:hsize + dsize]}


def install(schema, custom, generic_ok, top):
    custom.update({'D3DMesh': read_d3dmesh, 'D3DMesh::TriangleSet': read_triangle_set,
                   'ToolProps': read_toolprops, 'T3Texture': read_t3texture,
                   # no member list in the dump; a 4-byte state word (inside its block)
                   'T3SamplerStateBlock': lambda r, t: r.take('<I')})
    top.update({'.d3dmesh': 'D3DMesh', '.d3dtx': 'T3Texture'})


def main(argv):
    from ttarch import TTArch
    schema = mr.Schema(); mr.install_extras(schema); names = mr.load_names(schema)
    t = TTArch(argv[2]); d = t.get(argv[3])
    if argv[1] == 'mesh':
        v, probs = mr.parse(schema, names, d, 'D3DMesh')
        print('flags %#x, %d triangle sets, problems %s' % (v['mFlags']['mFlags'], len(v['mTriangleSets']), probs))
        for ts in v['mTriangleSets']:
            print('  start %d prims %d verts %d-%d diffuse %s' % (ts['mStartIndex'], ts['mNumPrimitives'],
                  ts['mMinVertIndex'], ts['mMaxVertIndex'], ts['mhDiffuseMap'][1]))
        for k in ('vertices', 'skin', 'bone_indices', 'colors'):
            if k in v:
                vb = v[k]
                print(k, vb['mNumVerts'], 'x', vb['mVertSize'],
                      [(i, c['mOffset'], c['mCount'], c['mType']) for i, c in enumerate(vb['mComponents']) if c['mCount']])
    elif argv[1] == 'tex':
        v, probs = mr.parse(schema, names, d, 'T3Texture')
        def show(v, ind=''):
            p = v.get('pvr')
            print(ind + '%s %dx%d formats %#x %s' % (v['mName'], v['mWidth'], v['mHeight'], v['mTextureDataFormats']['mFlags'],
                  p and (p['format'], p['width'], p['height'], p['mips'], p['has_alpha'])))
            for k in ('sub8', 'sub20', 'sub10'):
                if k in v: show(v[k], ind + '  ' + k + ': ')
        show(v); print('problems', probs)


if __name__ == '__main__':
    main(sys.argv)
