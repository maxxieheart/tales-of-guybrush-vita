#include "render/mesh.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "meta/meta.h"
#include "platform.h"
#include "resource.h"

namespace tt {

namespace {

float f32(const uint8_t *p) { float f; memcpy(&f, p, 4); return f; }
int16_t s16(const uint8_t *p) { return (int16_t)(p[0] | p[1] << 8); }
uint16_t u16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

struct Comp { int offset = 0, count = 0, type = 0; };

struct Buffer {
    int nverts = 0, size = 0;
    Comp comps[12];
    const uint8_t *data = nullptr;
    bool read(const MetaValue *vb) {
        if (!vb) return false;
        const MetaValue *n = vb->member("mNumVerts"), *s = vb->member("mVertSize"), *c = vb->member("mComponents"),
                        *d = vb->member("mData");
        if (!n || !s || !c || !d) return false;
        nverts = (int)n->i;
        size = (int)s->i;
        for (size_t k = 0; k < c->items.size() && k < 12; k++) {
            const MetaValue &e = c->items[k];
            if (const MetaValue *x = e.member("mOffset")) comps[k].offset = (int)x->i;
            if (const MetaValue *x = e.member("mCount")) comps[k].count = (int)x->i;
            if (const MetaValue *x = e.member("mType")) {   // an enum: {mVal} or a plain int
                const MetaValue *val = x->member("mVal");
                comps[k].type = (int)(val ? val->i : x->i);
            }
        }
        data = (const uint8_t *)d->s.data();
        return d->s.size() >= (size_t)nverts * size;
    }
    bool has(int slot) const { return comps[slot].count > 0; }
    // component `slot` of vertex i as floats: float, signed bytes / 127, shorts / 32767 (x scale)
    void get(int slot, int i, float *out, int n, const float *scale = nullptr) const {
        const Comp &c = comps[slot];
        const uint8_t *p = data + (size_t)i * size + c.offset;
        for (int k = 0; k < n; k++) {
            float v = 0;
            if (k < c.count) {
                switch (c.type) {
                case 1: v = f32(p + 4 * k); break;
                case 2: v = (int8_t)p[k] / 127.0f; break;
                case 3: v = p[k] / 255.0f; break;
                case 4: v = s16(p + 2 * k) / 32767.0f; break;
                case 5: v = u16(p + 2 * k) / 65535.0f; break;
                }
                if (scale && (c.type == 4 || c.type == 5)) v *= scale[k];
            }
            out[k] = v;
        }
    }
};

Vec3 vec3(const MetaValue *v) {
    if (!v || v->items.size() < 3) return {};
    return {(float)v->items[0].f, (float)v->items[1].f, (float)v->items[2].f};
}

std::string handle(const MetaValue *v) { return v ? v->s : std::string(); }

// the name of entry `idx` of a DCArray<D3DMesh::Texture>
std::string texture_at(const MetaValue *list, int64_t idx) {
    if (!list || idx < 0 || idx >= (int64_t)list->items.size()) return {};
    const MetaValue &e = list->items[(size_t)idx];
    if (e.kind == MetaValue::Str) return e.s;   // the PC build's DCArray<String>
    return handle(e.member("mName"));
}

// The PC 2011 build's streams (meta_render.cpp d3dmesh_pc): one T3VertexBuffer each, mNumVerts x
// mVertSize raw bytes; float3 positions / normals, float2 texture coordinates, three float
// weights and four byte bone indices (4 x the position in the triangle set's bone palette; the
// fourth unused in Ch. 1), a D3DCOLOR colour.
struct Stream {
    int nverts = 0, size = 0;
    const uint8_t *data = nullptr;
    bool read(const MetaValue *vb) {
        if (!vb) return false;
        const MetaValue *n = vb->member("mNumVerts"), *sz = vb->member("mVertSize"), *d = vb->member("mData");
        if (!n || !sz || !d) return false;
        nverts = (int)n->i;
        size = (int)sz->i;
        data = (const uint8_t *)d->s.data();
        return nverts > 0 && size > 0 && d->s.size() >= (size_t)nverts * size;
    }
    const uint8_t *at(int i) const { return data + (size_t)i * size; }
    void floats(int i, float *out, int n) const {
        for (int k = 0; k < n; k++) out[k] = 4 * k + 4 <= size ? f32(at(i) + 4 * k) : 0.0f;
    }
};

bool load_streams_pc(const MetaValue &v, const std::string &name, MeshData &out) {
    Stream pos, nrm, uv, uv2, col, wt, bi, tan;
    if (!pos.read(v.member("mPositions"))) { plat_log(PLAT_LOG_WARN, "mesh %s: no vertices", name.c_str()); return false; }
    const int n = pos.nverts;
    auto same = [&](Stream &s, const char *m) { return s.read(v.member(m)) && s.nverts == n; };
    bool has_nrm = same(nrm, "mNormals"), has_uv = same(uv, "mUV0"), has_uv2 = same(uv2, "mUV1");
    bool has_col = same(col, "mColors"), has_skin = same(wt, "mWeights") && same(bi, "mBoneIndices");
    bool has_tan = same(tan, "mTangents");
    out.nverts = n;
    out.pos.resize((size_t)n * 3);
    out.normal.assign((size_t)n * 3, 0.0f);
    out.uv.assign((size_t)n * 2, 0.0f);
    if (has_uv2) out.uv2.resize((size_t)n * 2);
    if (has_col) out.alpha.resize((size_t)n);
    if (has_tan) out.tangent.resize((size_t)n * 3);
    for (int i = 0; i < n; i++) {
        pos.floats(i, &out.pos[(size_t)i * 3], 3);
        if (has_nrm) nrm.floats(i, &out.normal[(size_t)i * 3], 3);
        else out.normal[(size_t)i * 3 + 1] = 1;
        if (has_uv) uv.floats(i, &out.uv[(size_t)i * 2], 2);
        if (has_uv2) uv2.floats(i, &out.uv2[(size_t)i * 2], 2);
        if (has_tan) tan.floats(i, &out.tangent[(size_t)i * 3], 3);
        // the vertex alpha: mColors holds one 32-bit float a vertex (mVertSize 4), as the real game
        // passes it to the shader (oracle hazesnap.txt, the smoke waves' TEXCOORD1: bytes 00 00 80 3e
        // = 0.25, 00 00 00 3f = 0.5). (It was read as the third byte over 128, which roughly fits
        // values near 1 - fx_sphererain - but made the 0.25 - 0.5 smoke waves near invisible.)
        static const char *ab = getenv("TOMI_ALPHA_BYTE");   // (test: a byte instead, and its scale)
        if (has_col && ab) {
            out.alpha[(size_t)i] = std::min(col.at(i)[ab[0] - '0'] / (ab[1] == 'f' ? 255.0f : 128.0f), 1.0f);
        } else if (has_col) {
            float a = col.size >= 4 ? f32(col.at(i)) : 1.0f;
            out.alpha[(size_t)i] = std::isfinite(a) ? std::max(a, 0.0f) : 1.0f;
        }
    }
    if (!has_skin) {
        // Rigid parts: no per-vertex bones, but each triangle set names one bone (mBonePalettes
        // [mBonePaletteIndex][mBoneMatrixIndex]) that moves its vertices whole. Club 41's door: the
        // slit plate (set 3) is on its second bone, the rest on the first; the slit-open animation
        // turns that bone. The port drew such meshes unposed (the slit never opened). Only meshes
        // whose sets use more than one bone are posed this way (single-bone props stay cheap).
        // TOMI_NO_RIGID_SETS=1: as before
        static const bool off = getenv("TOMI_NO_RIGID_SETS") != nullptr;
        const MetaValue *pals = v.member("mBonePalettes"), *sets = v.member("mTriangleSets");
        if (off || !pals || !sets) return true;
        std::vector<uint64_t> names;
        std::vector<int> set_bone;
        for (const auto &ts : sets->items) {
            const MetaValue *pi = ts.member("mBonePaletteIndex"), *mi = ts.member("mBoneMatrixIndex");
            int p = pi ? (int)pi->i : -1, m = mi ? (int)mi->i : -1, idx = -1;
            if (p >= 0 && (size_t)p < pals->items.size() && m >= 0 && (size_t)m < pals->items[(size_t)p].items.size()) {
                const MetaValue *nm = pals->items[(size_t)p].items[(size_t)m].member("mBoneName");
                uint64_t sym = nm ? nm->sym() : 0;
                for (size_t k = 0; k < names.size(); k++) if (names[k] == sym) idx = (int)k;
                if (idx < 0) { idx = (int)names.size(); names.push_back(sym); }
            }
            set_bone.push_back(idx);
        }
        if (names.size() < 2) return true;
        out.skinned = true;
        out.bones = names;
        out.vbones.assign((size_t)n * 3, -1);
        out.vweights.assign((size_t)n * 3, 0);
        for (size_t k = 0; k < sets->items.size(); k++) {
            const MetaValue &ts = sets->items[k];
            const MetaValue *lo = ts.member("mMinVertIndex"), *hi = ts.member("mMaxVertIndex");
            if (!lo || !hi || set_bone[k] < 0) continue;
            for (int64_t i = lo->i; i <= hi->i && i < n; i++) {
                if (i < 0) continue;
                out.vbones[(size_t)i * 3] = (int16_t)set_bone[k];
                out.vweights[(size_t)i * 3] = 1;
            }
        }
        if (getenv("TOMI_MESH_LOG")) plat_log(PLAT_LOG_INFO, "mesh %s: rigid sets on %zu bones", name.c_str(), names.size());
        return true;
    }
    // the bones: every palette's names, each once; a vertex's byte index goes through the palette
    // of the triangle set that uses it (mBonePaletteIndex)
    const MetaValue *pals = v.member("mBonePalettes");
    std::vector<std::vector<int>> pal_bone;   // palette entry -> index into out.bones
    if (pals)
        for (const auto &p : pals->items) {
            pal_bone.emplace_back();
            for (const auto &e : p.items) {
                const MetaValue *nm = e.member("mBoneName");
                uint64_t sym = nm ? nm->sym() : 0;
                int idx = -1;
                for (size_t k = 0; k < out.bones.size(); k++) if (out.bones[k] == sym) idx = (int)k;
                if (idx < 0) { idx = (int)out.bones.size(); out.bones.push_back(sym); }
                pal_bone.back().push_back(idx);
            }
        }
    out.skinned = true;
    out.vbones.assign((size_t)n * 3, -1);
    out.vweights.assign((size_t)n * 3, 0);
    std::vector<int> vpal((size_t)n, -1);
    if (const MetaValue *sets = v.member("mTriangleSets"))
        for (const auto &ts : sets->items) {
            const MetaValue *pi = ts.member("mBonePaletteIndex"), *lo = ts.member("mMinVertIndex"), *hi = ts.member("mMaxVertIndex");
            if (!pi || !lo || !hi) continue;
            for (int64_t k = std::max<int64_t>(lo->i, 0); k <= hi->i && k < n; k++) vpal[(size_t)k] = (int)pi->i;
        }
    if (getenv("TOMI_MESH_LOG")) {   // the raw bone bytes against the palettes
        int maxb[4] = {0}, mult3 = 0, nz = 0;
        for (int i = 0; i < n; i++)
            for (int k = 0; k < 4; k++) {
                int x = bi.at(i)[k];
                maxb[k] = std::max(maxb[k], x);
                if (x) { nz++; if (x % 3 == 0) mult3++; }
            }
        std::string ps;
        for (auto &p : pal_bone) ps += std::to_string(p.size()) + " ";
        plat_log(PLAT_LOG_INFO, "mesh %s: bone bytes max %d %d %d %d, %d of %d non-zero ones multiples of 3; palettes: %s",
                 name.c_str(), maxb[0], maxb[1], maxb[2], maxb[3], mult3, nz, ps.c_str());
        for (int i = 0; i < 6 && i * 500 < n; i++) {
            float w[3];
            wt.floats(i * 500, w, 3);
            const uint8_t *r = bi.at(i * 500);
            plat_log(PLAT_LOG_INFO, "  vertex %d: palette %d bytes %d %d %d %d weights %.3f %.3f %.3f", i * 500, vpal[(size_t)i * 500], r[0], r[1], r[2], r[3], w[0], w[1], w[2]);
        }
    }
    int dropped = 0, unplaced = 0;
    double lost = 0;
    for (int i = 0; i < n; i++) {
        int p = vpal[(size_t)i];
        if (p < 0 || p >= (int)pal_bone.size()) { unplaced++; continue; }
        float w[4];
        wt.floats(i, w, 3);
        w[3] = 1 - w[0] - w[1] - w[2];   // the fourth weight: what the three leave (D3D blending)
        // the bytes are palette positions times 4 (a bone matrix takes four shader registers: Guybrush's
        // reach 68 with palettes of 18)
        const uint8_t *raw = bi.at(i);
        uint8_t b[4];
        for (int k = 0; k < 4; k++) b[k] = (uint8_t)(raw[k] / 4);
        // up to four (bone, weight); the renderer takes three: the largest, scaled to sum 1
        int order[4] = {0, 1, 2, 3};
        std::sort(order, order + 4, [&](int a, int c) { return w[a] > w[c]; });
        if (w[order[3]] > 0.001f) { dropped++; lost += w[order[3]]; }
        float sum = 0;
        for (int j = 0; j < 3; j++) sum += std::max(w[order[j]], 0.0f);
        for (int j = 0; j < 3; j++) {
            int k = order[j];
            if (w[k] <= 0 || b[k] >= pal_bone[(size_t)p].size()) continue;
            out.vbones[(size_t)i * 3 + j] = (int16_t)pal_bone[(size_t)p][b[k]];
            out.vweights[(size_t)i * 3 + j] = sum > 0 ? w[k] / sum : 0;
        }
    }
    if (unplaced) plat_log(PLAT_LOG_WARN, "mesh %s: %d of %d vertices in no triangle set's bone palette", name.c_str(), unplaced, n);
    if (dropped && getenv("TOMI_MESH_LOG"))
        plat_log(PLAT_LOG_INFO, "mesh %s: %d vertices had a fourth bone (mean weight %.3f, left out)", name.c_str(), dropped, lost / dropped);
    return true;
}

}  // namespace

bool load_mesh(ResourceSystem &res, const std::string &name, MeshData &out) {
    std::vector<uint8_t> buf;
    if (!res.load(lower(name), buf)) {
        plat_log(PLAT_LOG_WARN, "mesh %s: cannot read", name.c_str());
        return false;
    }
    return mesh_from_bytes(buf.data(), buf.size(), name, out);
}

bool mesh_from_bytes(const uint8_t *bytes, size_t size, const std::string &name, MeshData &out) {
    MetaReader r;
    MetaValue v;
    if (!r.parse(bytes, size, "D3DMesh", v)) {
        plat_log(PLAT_LOG_WARN, "mesh %s: cannot read%s%s", name.c_str(), r.error().empty() ? "" : ": ", r.error().c_str());
        return false;
    }
    out = MeshData();
    out.name = lower(name);
    if (const MetaValue *bb = v.member("mBoundingBox")) {
        out.box_min = vec3(bb->member("mMin"));
        out.box_max = vec3(bb->member("mMax"));
    }
    float dscale[2] = {1, 1}, lscale[2] = {1, 1};
    if (const MetaValue *s = v.member("mDiffuseScale"); s && s->items.size() >= 2) { dscale[0] = (float)s->items[0].f; dscale[1] = (float)s->items[1].f; }
    if (const MetaValue *s = v.member("mLightMapScale"); s && s->items.size() >= 2) { lscale[0] = (float)s->items[0].f; lscale[1] = (float)s->items[1].f; }

    const bool pc = v.member("mPositions") != nullptr;   // the PC build's separate streams
    if (pc && !load_streams_pc(v, name, out)) return false;
    Buffer main, skin;
    bool has_main = !pc && main.read(v.member("mVertices")), has_skin = !pc && skin.read(v.member("mSkin"));
    if (!pc && !has_main && !has_skin) { plat_log(PLAT_LOG_WARN, "mesh %s: no vertices", name.c_str()); return false; }
    const Buffer &geo = has_skin ? skin : main;   // positions / normals
    int n = pc ? out.nverts : geo.nverts;
    if (has_main && main.nverts != n) { plat_log(PLAT_LOG_WARN, "mesh %s: buffer sizes differ", name.c_str()); return false; }
    if (!pc) {
    out.nverts = n;
    out.pos.resize((size_t)n * 3);
    out.normal.resize((size_t)n * 3);
    out.uv.resize((size_t)n * 2);
    bool has_uv2 = has_main && main.has(9), has_alpha = has_main && main.has(5);
    if (has_uv2) out.uv2.resize((size_t)n * 2);
    if (has_alpha) out.alpha.resize((size_t)n);
    for (int i = 0; i < n; i++) {
        geo.get(0, i, &out.pos[(size_t)i * 3], 3);
        if (geo.has(2)) geo.get(2, i, &out.normal[(size_t)i * 3], 3);
        else { out.normal[(size_t)i * 3 + 1] = 1; }
        const Buffer &tb = main.has(1) ? main : geo;
        if (tb.has(1)) tb.get(1, i, &out.uv[(size_t)i * 2], 2, dscale);
        if (has_uv2) main.get(9, i, &out.uv2[(size_t)i * 2], 2, lscale);
        if (has_alpha) main.get(5, i, &out.alpha[(size_t)i], 1);
    }
    }   // !pc

    if (const MetaValue *ib = v.member("mIndexBuffer")) {
        const MetaValue *data = ib->member("mIndices"), *fm = ib->member("mFormat");
        bool wide = fm && fm->i == 0x66;
        if (data) {
            const uint8_t *p = (const uint8_t *)data->s.data();
            size_t cnt = data->s.size() / (wide ? 4 : 2);
            out.indices.resize(cnt);
            for (size_t k = 0; k < cnt; k++)
                out.indices[k] = wide ? (uint32_t)(p[4 * k] | p[4 * k + 1] << 8 | p[4 * k + 2] << 16 | (uint32_t)p[4 * k + 3] << 24)
                                      : u16(p + 2 * k);
        }
    }

    // A triangle set's mTriStrips (the PC build): after its mNumPrimitives listed triangles the set's
    // indices (mNumTotalIndices of them) go on as triangle strips, the list holding where each strip
    // starts in the index buffer (the last one running to the set's end). The port drew only the
    // listed triangles: sk20_guybrush.d3dmesh's face set ends in a 23-index strip (21 triangles) -
    // without it a hole in Guybrush's left cheek (on the Vita, 2026-12-16). The strips become
    // listed triangles here (every second one's winding turned, degenerate ones left out), appended
    // to their set; meshes without strips keep their index buffer as it is.
    std::vector<uint32_t> rebuilt;
    bool has_strips = false;
    if (const MetaValue *sets = v.member("mTriangleSets"))
        for (const auto &ts : sets->items)
            if (const MetaValue *st = ts.member("mTriStrips"); st && !st->items.empty()) has_strips = true;
    int strip_tris = 0;

    const MetaValue *dtex = v.member("mDiffuseTextures"), *ltex = v.member("mLightmapTextures");
    if (!dtex) dtex = v.member("mDiffuseTextureNames");     // the PC build: plain names
    if (!ltex) ltex = v.member("mLightmapTextureNames");
    if (const MetaValue *sets = v.member("mTriangleSets"))
        for (const auto &ts : sets->items) {
            MeshData::Set s;
            auto i = [&](const char *m) { const MetaValue *x = ts.member(m); return x ? x->i : 0; };
            s.start = (int)i("mStartIndex");
            s.count = (int)i("mNumPrimitives") * 3;
            s.min_vert = (int)i("mMinVertIndex");
            s.max_vert = (int)i("mMaxVertIndex");
            s.alpha_mode = (int)i("mAlphaMode");
            s.double_sided = i("mbDoubleSided") != 0;
            s.vertex_alpha = i("mbVertexAlpha") != 0;
            s.self_lit = i("mbSelfIlluminated") != 0;
            if (i("mUVGenMode") == 1) {
                if (const MetaValue *us = ts.member("mUVScreenSpaceScaling")) s.screen_uv = (float)us->f;
                s.screen_zoom = i("mUVScreenSpaceZoom") != 0;
            }
            if (const MetaValue *lg = ts.member("mLightingGroup")) s.lighting_group = (uint64_t)lg->i;
            if (!out.skinned)
                if (const MetaValue *pals = v.member("mBonePalettes")) {
                    const MetaValue *pi = ts.member("mBonePaletteIndex"), *mi = ts.member("mBoneMatrixIndex");
                    if (pi && mi && pi->i >= 0 && (size_t)pi->i < pals->items.size()) {
                        const MetaValue &pal = pals->items[(size_t)pi->i];
                        if (mi->i >= 0 && (size_t)mi->i < pal.items.size())
                            if (const MetaValue *bn = pal.items[(size_t)mi->i].member("mBoneName")) s.rigid_bone = bn->sym();
                    }
                }
            s.diffuse = handle(ts.member("mhDiffuseMap"));
            s.bump = handle(ts.member("mhBumpMap"));
            s.env = handle(ts.member("mhEnvMap"));
            if (const MetaValue *rf = ts.member("mfReflectivity"); rf && !s.env.empty()) s.reflectivity = (float)rf->f;
            s.spec_map = handle(ts.member("mhSpecularColorMap"));
            if (const MetaValue *ec = ts.member("mfEccentricity")) s.eccentricity = (float)ec->f;
            if (const MetaValue *rf = ts.member("mfReflectivity")) s.spec_strength = (float)rf->f;
            if (const MetaValue *so = ts.member("mSpecularOnAlpha")) s.spec_on_alpha = (float)so->f;
            if (const MetaValue *sc = ts.member("mSpecularColor")) {
                const char *ch[4] = {"r", "g", "b", "a"};
                for (int k = 0; k < 4; k++) if (const MetaValue *c = sc->member(ch[k])) s.spec_color[k] = (float)c->f;
            }
            if (const MetaValue *ac = ts.member("mAmbientColor")) {
                const MetaValue *c[3] = {ac->member("r"), ac->member("g"), ac->member("b")};
                s.own_ambient = Vec3{c[0] ? (float)c[0]->f : 0.0f, c[1] ? (float)c[1]->f : 0.0f, c[2] ? (float)c[2]->f : 0.0f};
                if (s.own_ambient.x != 0 || s.own_ambient.y != 0 || s.own_ambient.z != 0) {
                    uint32_t u[3];
                    memcpy(u, &s.own_ambient, sizeof u);
                    s.own_ambient_key = (u[0] * 0x9E3779B97F4A7C15ull) ^ (u[1] * 0xC2B2AE3D27D4EB4Full) ^ (u[2] * 0x165667B19E3779F9ull) ^ 1;
                }
            }
            if (const MetaValue *bs = ts.member("mBoundingSphere")) {
                s.ball_c = vec3(bs->member("mCenter"));
                if (const MetaValue *r = bs->member("mRadius")) s.ball_r = (float)r->f;
            }
            if (const MetaValue *bh = ts.member("mfBumpHeight")) s.bump_height = (float)bh->f;
            if (const MetaValue *gl = ts.member("mGlowIntensity")) s.glow = (float)gl->f;
            if (s.diffuse.empty()) s.diffuse = texture_at(dtex, i("mDiffuseTextureIndex"));
            if (!s.diffuse.empty()) s.diffuse_crc = crc64(s.diffuse);
            s.diffuse_lower = lower(s.diffuse);
            s.lightmap = handle(ts.member("mhLightMap"));
            if (s.lightmap.empty()) s.lightmap = texture_at(ltex, i("mLightMapTextureIndex"));
            if (const MetaValue *lt = ts.member("mLocalTransform")) {
                if (const MetaValue *q = lt->member("mRot"); q && q->items.size() >= 4)
                    s.local.rot = {(float)q->items[0].f, (float)q->items[1].f, (float)q->items[2].f, (float)q->items[3].f};
                s.local.trans = vec3(lt->member("mTrans"));
            }
            if (s.start < 0 || s.count < 0 || (size_t)(s.start + s.count) > out.indices.size()) {
                plat_log(PLAT_LOG_WARN, "mesh %s: triangle set outside the index buffer", name.c_str());
                continue;
            }
            if (has_strips) {
                const int first = (int)rebuilt.size();
                rebuilt.insert(rebuilt.end(), out.indices.begin() + s.start, out.indices.begin() + s.start + s.count);
                const MetaValue *st = ts.member("mTriStrips");
                const int64_t total = i("mNumTotalIndices"), end = std::min<int64_t>(s.start + std::max<int64_t>(total, s.count), (int64_t)out.indices.size());
                if (st && !st->items.empty())
                    for (size_t k = 0; k < st->items.size(); k++) {
                        int64_t a = st->items[k].i, b = k + 1 < st->items.size() ? st->items[k + 1].i : end;
                        if (a < s.start) { a += s.start; b = k + 1 < st->items.size() ? b + s.start : end; }   // (relative to the set)
                        a = std::max<int64_t>(a, s.start + s.count);
                        b = std::min(b, end);
                        for (int64_t j = a; j + 2 < b; j++) {
                            uint32_t x = out.indices[(size_t)j], y = out.indices[(size_t)j + 1], z = out.indices[(size_t)j + 2];
                            if (x == y || y == z || x == z) continue;
                            if ((j - a) & 1) std::swap(x, y);
                            rebuilt.push_back(x); rebuilt.push_back(y); rebuilt.push_back(z);
                            strip_tris++;
                        }
                    }
                s.start = first;
                s.count = (int)rebuilt.size() - first;
            }
            out.sets.push_back(s);
        }
    if (has_strips) {
        out.indices.swap(rebuilt);
        if (getenv("TOMI_MESH_LOG")) plat_log(PLAT_LOG_INFO, "mesh %s: %d triangles from strips", name.c_str(), strip_tris);
    }

    if (has_skin) {
        out.skinned = true;
        if (const MetaValue *bd = v.member("mBoneData"))
            for (const auto &b : bd->items) {
                const MetaValue *nm = b.member("mBoneName");
                out.bones.push_back(nm ? nm->sym() : 0);
            }
        out.vbones.assign((size_t)n * 3, -1);
        out.vweights.assign((size_t)n * 3, 0);
        int at = 0;
        if (const MetaValue *sd = v.member("mSkinningData"))
            for (const auto &e : sd->items) {
                const MetaValue *nv = e.member("mNumVerts"), *bc = e.member("mBoneCount"), *bi = e.member("mBoneIndex");
                int cnt = nv ? (int)nv->i : 0, nb = bc ? (int)bc->i : 0;
                for (int k = 0; k < cnt && at < n; k++, at++) {
                    float w[2] = {1, 0};
                    if (skin.has(3)) skin.get(3, at, w, 2);
                    float wt[3] = {w[0], w[1], 1 - w[0] - w[1]};
                    if (nb == 1) { wt[0] = 1; wt[1] = wt[2] = 0; }
                    if (nb == 2) { wt[1] = 1 - wt[0]; wt[2] = 0; }
                    for (int j = 0; j < 3 && j < nb && bi && j < (int)bi->items.size(); j++) {
                        int64_t b = bi->items[(size_t)j].i;
                        if (b >= 0 && b < (int64_t)out.bones.size()) {
                            out.vbones[(size_t)at * 3 + j] = (int16_t)b;
                            out.vweights[(size_t)at * 3 + j] = wt[j];
                        }
                    }
                }
            }
        if (at != n) plat_log(PLAT_LOG_WARN, "mesh %s: skinning runs cover %d of %d vertices", name.c_str(), at, n);
    }
    return true;
}

}  // namespace tt
