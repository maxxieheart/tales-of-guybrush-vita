// Meshes (.d3dmesh = D3DMesh) and textures (.d3dtx = T3Texture) of the iPad build: the
// class-specific serializers (docs/formats.md 2.3), on top of the generic reader in meta.cpp.
// MetaReader::read() hands these types here. Python twin: tools/formats/metaread_render.py.
//
// What the result holds beyond the generic members:
//   D3DMesh: "mIndexBuffer" (T3IndexBuffer members + "mIndices": the decompressed indices as raw
//   little-endian u16, or u32 for format 0x66), and per vertex buffer present an object of the
//   T3VertexBuffer members + "mData" (mNumVerts x mVertSize raw bytes): "mVertices" (mFlags
//   0x200000), "mSkin" (0x400000), "mBoneIndices" (0x20), "mColors" (0x800), "mSmoothNormals" (8).
//   T3Texture: "mImage" (the PVR v2 file, raw) and nested textures "mSub8" / "mSub20" / "mSub10".
#include <cstring>

#include "meta.h"

namespace tt {

namespace {

// BitBufferReadOffset (0x24062c): little-endian bit stream, bit 0 = lowest bit of byte 0
uint32_t read_bits(const uint8_t *b, size_t nbytes, size_t pos, int n) {
    uint32_t v = 0;
    for (int k = 0; k < n; k++) {
        size_t p = pos + (size_t)k;
        if ((p >> 3) < nbytes && (b[p >> 3] >> (p & 7) & 1)) v |= 1u << k;
    }
    return v;
}

void put_u16(std::string &s, uint32_t v) { s += (char)(v & 255); s += (char)(v >> 8 & 255); }

// room for the members and what follows them (references to earlier members stay valid)
void reserve_object(MetaValue &v) {
    v.items.reserve(80);
    v.names.reserve(80);
}

}  // namespace

// Returns true when `t` is one of the types of this file; `ok` is then the result of reading it.
bool MetaReader::read_render(const std::string &t, MetaValue &v, bool &ok) {
    if (t == "D3DMesh") { ok = d3dmesh(v); return true; }
    if (t == "D3DMesh::TriangleSet") { ok = triangle_set(v); return true; }
    if (t == "T3Texture") { ok = t3texture(v); return true; }
    if (t == "ToolProps") {
        // ToolProps::MetaOperation_Serialize 0x4050f8: a bool; when true a PropertySet (the
        // original reads it into a local and throws it away)
        uint32_t b;
        v.kind = MetaValue::Bool;
        if (!(ok = u8(b))) return true;
        v.i = b == '1';
        if (v.i) {
            MetaValue ps;
            ok = property_set(ps);
        }
        return true;
    }
    if (t == "T3SamplerStateBlock") {
        // no member list in the schema dump (set up inline); one 4-byte state word in its block
        uint32_t x;
        ok = u32(x);
        v.kind = MetaValue::Int;
        v.i = x;
        return true;
    }
    return false;
}

// D3DMesh::TriangleSet::MetaOperation_Serialize (0x246750): the members, a String, a second String
// when mbHasPixelShader_RemoveMe (+0x10c), an Octree_Triangles when mbHasOctree (+0x84; none in
// Ch. 1, not read).
bool MetaReader::triangle_set(MetaValue &v) {
    reserve_object(v);
    // (chapter 1's files on the PC lack the last member, mOverride3DAlpha; those of the other chapters have the iPad's layout)
    static const uint64_t cls = crc64("D3DMesh::TriangleSet");
    bool later = false;
    for (const auto &c : classes) later = later || (c.first == cls && c.second == 0xb3c77f19);
    if (!generic(later ? meta_type_ipad("D3DMesh::TriangleSet") : meta_type("D3DMesh::TriangleSet"), v)) return false;
    if (!string(add(v, "mShaderName1").s)) return false;
    const MetaValue *ps = v.member("mbHasPixelShader_RemoveMe");
    if (ps && ps->i && !string(add(v, "mShaderName2").s)) return false;
    const MetaValue *oct = v.member("mbHasOctree");
    if (oct && oct->i) return fail("D3DMesh::TriangleSet with an octree (not handled)");
    return true;
}

// T3IndexBuffer::Serialize (0x24469c) / Decompress (0x24443c). mFlags bit 0: compressed - u16 first
// index, u32 nbytes, then a bit stream of runs: 4 bits width w, 7 bits count c, c x (1 bit sign, w
// bits magnitude), each a delta to the previous index. Else mNumIndicies x 2 (format 0x65) or 4
// (0x66) bytes.
bool MetaReader::index_buffer(MetaValue &v) {
    reserve_object(v);
    if (!generic(meta_type("T3IndexBuffer"), v)) return false;
    const MetaValue *nv = v.member("mNumIndicies"), *fm = v.member("mFormat"), *fl = v.member("mFlags");
    int64_t n = nv ? nv->i : 0;
    const MetaValue *flv = fl ? fl->member("mFlags") : nullptr;
    if (n < 0 || n > (int64_t)(n_ - p_) * 8) return fail("bad index count");
    MetaValue &out = add(v, "mIndices");
    out.kind = MetaValue::Str;
    out.type = "bytes";
    if (!(flv && (flv->i & 1))) {
        size_t size = (fm && fm->i == 0x66) ? 4 : 2;
        return bytes((size_t)n * size, out);
    }
    uint32_t first, nb;
    if (!u16(first) || !u32(nb) || nb > n_ - p_) return fail("bad compressed index buffer");
    const uint8_t *b = d_ + p_;
    p_ += nb;
    std::string &s = out.s;
    s.reserve((size_t)n * 2);
    uint32_t cur = first;
    if (n > 0) put_u16(s, cur);
    int64_t have = n > 0 ? 1 : 0;
    size_t pos = 0, bits = (size_t)nb * 8;
    while (have < n) {
        if (pos + 11 > bits) return fail("compressed index stream ends early");
        int w = (int)read_bits(b, nb, pos, 4);
        uint32_t c = read_bits(b, nb, pos + 4, 7);
        pos += 11;
        for (uint32_t k = 0; k < c && have < n; k++) {
            uint32_t sign = read_bits(b, nb, pos, 1), mag = read_bits(b, nb, pos + 1, w);
            pos += 1 + (size_t)w;
            cur = (sign ? cur - mag : cur + mag) & 0xffff;
            put_u16(s, cur);
            have++;
        }
    }
    return true;
}

// T3VertexBuffer (generic members) + mNumVerts x mVertSize raw bytes (T3VertexBuffer::Serialize
// 0x24bffc).
bool MetaReader::vertex_buffer(MetaValue &v) {
    reserve_object(v);
    if (!generic(meta_type("T3VertexBuffer"), v)) return false;
    const MetaValue *nv = v.member("mNumVerts"), *vs = v.member("mVertSize");
    int64_t n = nv ? nv->i : 0, size = vs ? vs->i : 0;
    if (n < 0 || size < 0 || (n && size && (uint64_t)(n * size) > n_ - p_)) return fail("bad vertex buffer size");
    return bytes((size_t)(n * size), add(v, "mData"));
}

// D3DMesh::MetaOperation_Serialize (0x2475bc): the members, then by mFlags (+0x14):
//   bit 0: the T3IndexBuffer;
//   bits 1, 2, 0x10, 0x40, 0x80, 0x100, 0x200, 0x400: separate position / normal / weight / UV /
//     tangent streams with their own (optionally compressed) data - no Ch. 1 mesh has them;
//   0x20, 0x800 (if mbVertexAlphaSupport), 8 (if mbMeshHasSmoothNormalsSupport), 0x200000,
//     0x400000: a T3VertexBuffer with raw data each, in this order.
// Ch. 1: one interleaved buffer (0x200000); skinned meshes also 0x400000 (positions, normals and
// weights), with the texture coordinates in the first.
bool MetaReader::d3dmesh(MetaValue &v) {
    reserve_object(v);
    if (!generic(meta_type("D3DMesh"), v)) return false;
    const MetaValue *fl = v.member("mFlags");
    const MetaValue *flv = fl ? fl->member("mFlags") : nullptr;
    uint32_t f = flv ? (uint32_t)flv->i : 0;
    if (meta_pc_layouts()) return d3dmesh_pc(v, f);
    if (f & (0x2 | 0x4 | 0x10 | 0x40 | 0x80 | 0x100 | 0x200 | 0x400))
        return fail("D3DMesh with separate vertex streams (not handled)");
    if ((f & 1) && !index_buffer(add(v, "mIndexBuffer"))) return false;
    auto flag = [&](const char *m) { const MetaValue *x = v.member(m); return x && x->i; };
    struct B { uint32_t bit; const char *name; bool cond; };
    const B bufs[] = {{0x20, "mBoneIndices", true},
                      {0x800, "mColors", flag("mbVertexAlphaSupport")},
                      {0x8, "mSmoothNormals", flag("mbMeshHasSmoothNormalsSupport")},
                      {0x200000, "mVertices", true},
                      {0x400000, "mSkin", true}};
    for (const B &b : bufs)
        if ((f & b.bit) && b.cond && !vertex_buffer(add(v, b.name))) return false;
    return true;
}

// The PC 2011 build's D3DMesh serializer (0x5cc020): after the members, by mFlags: bit 0 the
// T3IndexBuffer (0x772f30: as the iPad's); then one T3VertexBuffer per stream, in this order (the
// usage it is declared with at the end): 2 positions (0, float3), 4 normals (2), 0x10 blend
// weights (3), 0x20 bone indices (4, 4 bytes), 0x40 / 0x80 / 0x100 / 0x200 texture coordinates
// (1, 9 ..., float2), 0x400 (7, tangents), 0x800 colours (5; only if mbVertexAlphaSupport), 8
// smooth normals (8; only if mbMeshHasSmoothNormalsSupport). Each: the members, then - mFlags bit
// 0 clear - mNumVerts x mVertSize raw bytes (0x5c0410); set, a compressed form (0x75ef30
// positions, 0x75f040 normals, 0x75f7c0 weights).
bool MetaReader::d3dmesh_pc(MetaValue &v, uint32_t f) {
    if ((f & 1) && !index_buffer(add(v, "mIndexBuffer"))) return false;
    auto flag = [&](const char *m) { const MetaValue *x = v.member(m); return x && x->i; };
    struct S { uint32_t bit; const char *name; bool cond; };
    const S streams[] = {{0x2, "mPositions", true},     {0x4, "mNormals", true},
                         {0x10, "mWeights", true},      {0x20, "mBoneIndices", true},
                         {0x40, "mUV0", true},          {0x80, "mUV1", true},
                         {0x100, "mUV2", true},         {0x200, "mUV3", true},
                         {0x400, "mTangents", true},
                         {0x800, "mColors", flag("mbVertexAlphaSupport")},
                         {0x8, "mSmoothNormals", flag("mbMeshHasSmoothNormalsSupport")}};
    for (const S &s : streams) {
        if (!(f & s.bit) || !s.cond) continue;
        MetaValue &b = add(v, s.name);
        reserve_object(b);
        if (!generic(meta_type("T3VertexBuffer"), b)) return false;
        const MetaValue *fl = b.member("mFlags");
        const MetaValue *flv = fl ? fl->member("mFlags") : nullptr;
        if (flv && (flv->i & 1)) return fail(std::string("PC compressed vertex stream ") + s.name + " (not handled)");
        const MetaValue *nv = b.member("mNumVerts"), *vs = b.member("mVertSize");
        int64_t n = nv ? nv->i : 0, size = vs ? vs->i : 0;
        if (n < 0 || size < 0 || (n && size && (uint64_t)(n * size) > n_ - p_)) return fail("bad vertex buffer size");
        if (!bytes((size_t)(n * size), add(b, "mData"))) return false;
    }
    return true;
}

// T3Texture::MetaOperation_Serialize (0xe8108): the members, then
//   mbHasTextureData (+0x36): int n + n bytes (old data; the original skips them);
//   mTextureDataFormats & 2 and mTplTexutreDataSize > 0: that many bytes (skipped);
//   & 0x400: int n + n bytes, a PVR v2 file (the picture: PVRTC 2 / 4 bpp, RGBA4444 ...);
//   & 8, & 0x20, & 0x10: one more T3Texture each (+0x144, +0x140, a level of +0x14c).
bool MetaReader::t3texture(MetaValue &v) {
    reserve_object(v);
    if (!generic(meta_type("T3Texture"), v)) return false;
    if (meta_pc_layouts()) {
        // the PC 2011 build (T3Texture serializer 0x5893b0): the members, then when mbHasTextureData
        // an int n + n bytes - a DDS file (0x5b8790 hands it to D3DXCreateTextureFromFileInMemoryEx;
        // decrypted first when mbEncrypted) - kept as "mDDS"; then by mTextureDataFormats bits:
        // 2 mTplTexutreDataSize bytes, 0x100 mTplAlphaDataSize bytes, 4 mJPEGTextureDataSize
        // bytes, 0x200 / 0x400 int n + n bytes each (skipped)
        auto num = [&](const char *name) {
            const MetaValue *x = v.member(name);
            return x ? (int64_t)x->i : 0;
        };
        const MetaValue *fm = v.member("mTextureDataFormats");
        const MetaValue *fmv = fm ? fm->member("mFlags") : nullptr;
        uint32_t f = fmv ? (uint32_t)fmv->i : 0;
        if (num("mbHasTextureData")) {
            int32_t n;
            if (!i32(n) || n < 0 || (size_t)n > n_ - p_) return fail("bad PC texture data size");
            if (!bytes((size_t)n, add(v, "mDDS"))) return false;
        }
        auto skip = [&](int64_t n) {
            if (n < 0 || (size_t)n > n_ - p_) return fail("bad PC texture extra size");
            p_ += (size_t)n;
            return true;
        };
        if ((f & 2) && num("mTplTexutreDataSize") > 0 && !skip(num("mTplTexutreDataSize"))) return false;
        if ((f & 0x100) && num("mTplAlphaDataSize") > 0 && !skip(num("mTplAlphaDataSize"))) return false;
        if ((f & 4) && num("mJPEGTextureDataSize") > 0 && !skip(num("mJPEGTextureDataSize"))) return false;
        for (uint32_t bit : {0x200u, 0x400u})
            if (f & bit) {
                int32_t n;
                if (!i32(n) || !skip(n)) return false;
            }
        // then one more T3Texture each for 8 and 0x20 (the bump maps' second picture), a counted
        // set of them for 0x10, and for 0x800 a raw picture (u32 width, u32 height, w x h x 4 bytes)
        if ((f & 8) && !t3texture(add(v, "mSub8"))) return false;
        if ((f & 0x20) && !t3texture(add(v, "mSub20"))) return false;
        if (f & 0x10) {
            int32_t n;
            if (!i32(n) || n < 0 || n > 64) return fail("bad PC texture set count");
            MetaValue &set = add(v, "mSub10");
            set.kind = MetaValue::List;
            for (int32_t k = 0; k < n; k++) {
                int32_t level;
                if (!i32(level)) return false;
                set.items.emplace_back();
                if (!t3texture(set.items.back())) return false;
            }
        }
        if (f & 0x800) {
            uint32_t w, h;
            if (!u32(w) || !u32(h) || !skip((int64_t)w * h * 4)) return false;
        }
        return true;
    }
    const MetaValue *fm = v.member("mTextureDataFormats");
    const MetaValue *fmv = fm ? fm->member("mFlags") : nullptr;
    uint32_t f = fmv ? (uint32_t)fmv->i : 0;
    const MetaValue *has = v.member("mbHasTextureData");
    if (has && has->i) {
        int32_t n;
        if (!i32(n) || n < 0 || (size_t)n > n_ - p_) return fail("bad texture data size");
        p_ += (size_t)n;
    }
    const MetaValue *tpl = v.member("mTplTexutreDataSize");
    if ((f & 2) && tpl && tpl->i > 0) {
        if ((size_t)tpl->i > n_ - p_) return fail("bad tpl data size");
        p_ += (size_t)tpl->i;
    }
    if (f & 0x400) {
        int32_t n;
        if (!i32(n) || n < 0 || !bytes((size_t)n, add(v, "mImage"))) return fail("bad texture image");
    }
    if ((f & 8) && !t3texture(add(v, "mSub8"))) return false;
    if ((f & 0x20) && !t3texture(add(v, "mSub20"))) return false;
    if ((f & 0x10) && !t3texture(add(v, "mSub10"))) return false;
    v.type = "T3Texture";
    return true;
}

}  // namespace tt
