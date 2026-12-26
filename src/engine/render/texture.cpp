#include "render/texture.h"
#include "render/dxt_mips.h"

#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <new>

#include "meta/meta.h"
#include "platform.h"
#include "resource.h"

namespace tt {

namespace {

uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

// PVRTC 1 block order: Morton (Z) order of the block coordinates, y in the lower bit of each
// pair; for a non-square picture the larger side's remaining bits go on top.
uint32_t block_index(uint32_t x, uint32_t y, uint32_t xblocks, uint32_t yblocks) {
    uint32_t mn = std::min(xblocks, yblocks), t = 0, bit = 1, out = 1, shift = 0;
    while (bit < mn) {
        if (y & bit) t |= out;
        if (x & bit) t |= out << 1;
        bit <<= 1;
        out <<= 2;
        shift++;
    }
    uint32_t rest = xblocks > yblocks ? x >> shift : y >> shift;
    return t | rest << (2 * shift);
}

struct Rgba { float r, g, b, a; };

// The block's two base colours (the colour word: B in bits 16-31, A in bits 0-15; each opaque
// (top bit set: 5-5-5 bits, A's blue 4 bits) or translucent (3-bit alpha, 4-4-4 bits, A's blue 3)).
Rgba colour_a(uint32_t c) {
    if (c & 0x8000)
        return {((c >> 10) & 31) / 31.0f, ((c >> 5) & 31) / 31.0f, (((c >> 1) & 15) * 2 + ((c >> 4) & 1)) / 31.0f, 1};
    float a = ((c >> 12) & 7) * 2 / 15.0f;
    float r = ((c >> 8) & 15), g = ((c >> 4) & 15), b = ((c >> 1) & 7);
    return {(r * 2 + r / 8) / 31.0f, (g * 2 + g / 8) / 31.0f, (b * 4 + b / 2) / 31.0f, a};
}
Rgba colour_b(uint32_t c) {
    if (c & 0x80000000u) return {((c >> 26) & 31) / 31.0f, ((c >> 21) & 31) / 31.0f, ((c >> 16) & 31) / 31.0f, 1};
    float a = ((c >> 28) & 7) * 2 / 15.0f;
    float r = ((c >> 24) & 15), g = ((c >> 20) & 15), b = ((c >> 16) & 15);
    return {(r * 2 + r / 8) / 31.0f, (g * 2 + g / 8) / 31.0f, (b * 2 + b / 8) / 31.0f, a};
}

const int kRep0[4] = {0, 3, 5, 8};   // 2-bit modulation values in eighths (standard mode)

}  // namespace

void decode_pvrtc(const uint8_t *data, size_t size, int w, int h, int bpp, uint8_t *rgba) {
    const int bw = bpp == 2 ? 8 : 4, bh = 4;
    // the picture as the blocks cover it (at least 2 x 2 blocks)
    int xb = std::max(w / bw, 2), yb = std::max(h / bh, 2);
    int W = xb * bw, H = yb * bh;
    if (size < (size_t)xb * yb * 8) { memset(rgba, 0, (size_t)w * h * 4); return; }
    std::vector<Rgba> ca((size_t)xb * yb), cb((size_t)xb * yb);
    // per pixel: modulation in eighths (-1: punch-through, value 4 and alpha 0) and, for 2 bpp
    // blocks in their second mode, how an unstored pixel is interpolated (1 H+V, 2 H, 3 V)
    std::vector<int8_t> mod((size_t)W * H), interp((size_t)W * H, 0);
    for (int by = 0; by < yb; by++)
        for (int bx = 0; bx < xb; bx++) {
            const uint8_t *blk = data + (size_t)block_index((uint32_t)bx, (uint32_t)by, (uint32_t)xb, (uint32_t)yb) * 8;
            uint32_t m = rd32(blk), c = rd32(blk + 4);
            ca[(size_t)by * xb + bx] = colour_a(c);
            cb[(size_t)by * xb + bx] = colour_b(c);
            bool mode = c & 1;
            int8_t *mrow = &mod[(size_t)by * bh * W + (size_t)bx * bw];
            int8_t *irow = &interp[(size_t)by * bh * W + (size_t)bx * bw];
            if (bpp == 4) {
                for (int i = 0; i < 16; i++) {
                    int v = (m >> (2 * i)) & 3, x = i & 3, y = i >> 2;
                    mrow[(size_t)y * W + x] = (int8_t)(!mode ? kRep0[v] : v == 0 ? 0 : v == 1 ? 4 : v == 2 ? -1 : 8);
                }
            } else if (!mode) {
                for (int i = 0; i < 32; i++) mrow[(size_t)(i >> 3) * W + (i & 7)] = (m >> i & 1) ? 8 : 0;
            } else {
                int how = 1;
                if (m & 1) {
                    how = (m & (1u << 20)) ? 3 : 2;
                    if (m & (1u << 21)) m |= 1u << 20; else m &= ~(1u << 20);
                }
                if (m & 2) m |= 1; else m &= ~1u;
                for (int y = 0; y < 4; y++)
                    for (int x = 0; x < 8; x++) {
                        if (((x ^ y) & 1) == 0) {
                            mrow[(size_t)y * W + x] = (int8_t)kRep0[m & 3];
                            m >>= 2;
                        } else {
                            irow[(size_t)y * W + x] = (int8_t)how;
                        }
                    }
            }
        }
    auto at = [&](int x, int y) { return (int)mod[(size_t)((y + H) % H) * W + (size_t)((x + W) % W)]; };
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            int how = interp[(size_t)y * W + x];
            if (!how) continue;
            int l = at(x - 1, y), r = at(x + 1, y), u = at(x, y - 1), d = at(x, y + 1);
            int v = how == 1 ? (l + r + u + d + 2) / 4 : how == 2 ? (l + r + 1) / 2 : (u + d + 1) / 2;
            mod[(size_t)y * W + x] = (int8_t)v;
        }
    // base colours: bilinear between the four nearest blocks, each anchored at its block's
    // origin + (bw / 2, bh / 2); wrapping around the edges
    for (int y = 0; y < h; y++) {
        float fy = (float)(y - bh / 2) / bh;
        int y0 = (int)std::floor(fy);
        float ty = fy - (float)y0;
        int ya = (y0 % yb + yb) % yb, yc = (ya + 1) % yb;
        for (int x = 0; x < w; x++) {
            float fx = (float)(x - bw / 2) / bw;
            int x0 = (int)std::floor(fx);
            float tx = fx - (float)x0;
            int xa = (x0 % xb + xb) % xb, xc = (xa + 1) % xb;
            auto lerp4 = [&](const std::vector<Rgba> &c) {
                const Rgba &p = c[(size_t)ya * xb + xa], &q = c[(size_t)ya * xb + xc];
                const Rgba &r = c[(size_t)yc * xb + xa], &s = c[(size_t)yc * xb + xc];
                float w0 = (1 - tx) * (1 - ty), w1 = tx * (1 - ty), w2 = (1 - tx) * ty, w3 = tx * ty;
                return Rgba{p.r * w0 + q.r * w1 + r.r * w2 + s.r * w3, p.g * w0 + q.g * w1 + r.g * w2 + s.g * w3,
                            p.b * w0 + q.b * w1 + r.b * w2 + s.b * w3, p.a * w0 + q.a * w1 + r.a * w2 + s.a * w3};
            };
            Rgba a = lerp4(ca), b = lerp4(cb);
            int m = mod[(size_t)y * W + x];
            bool punch = m < 0;
            float k = (punch ? 4 : m) / 8.0f;
            uint8_t *o = rgba + ((size_t)y * w + x) * 4;
            o[0] = (uint8_t)std::lround((a.r + (b.r - a.r) * k) * 255);
            o[1] = (uint8_t)std::lround((a.g + (b.g - a.g) * k) * 255);
            o[2] = (uint8_t)std::lround((a.b + (b.b - a.b) * k) * 255);
            o[3] = punch ? 0 : (uint8_t)std::lround((a.a + (b.a - a.a) * k) * 255);
        }
    }
}

namespace {

// the T3Texture (or a nested one) that holds the picture
// (that texture)
const MetaValue *find_image(const MetaValue &t, const MetaValue **owner = nullptr) {
    // (an empty picture is skipped: the PC bump maps, bmap_*.d3dtx, keep theirs in the nested
    // mSub20 texture - the normal map, mType 3, DXT5 with x in alpha and y in green)
    for (const char *m : {"mImage", "mDDS"})
        if (const MetaValue *im = t.member(m); im && im->s.size() >= 52) {
            if (owner) *owner = &t;
            return im;
        }
    for (const char *sub : {"mSub20", "mSub8", "mSub10"})
        if (const MetaValue *s = t.member(sub)) {
            if (s->kind == MetaValue::List) {
                for (const MetaValue &e : s->items)
                    if (const MetaValue *im = find_image(e, owner)) return im;
            } else if (const MetaValue *im = find_image(*s, owner)) {
                return im;
            }
        }
    return nullptr;
}

// The PC textures keep only their top level: mbIsMipMapped 1 with mbEmbedMipMaps 0 asks the engine
// to build the rest at load (e.g. env_gelatoisland_cliffrocksc: 512 x 512 DXT1, 131200 bytes = the
// header + level 0, mNumMipLevels 10). Without them far surfaces sample the full-size texels: the
// rock island at 160 m came out green and contrasty where the real one is an even blue-grey.
// Each level here is the 2 x 2 box average of the one above (RGBA8). TOMI_NO_GEN_MIPS=1: off.
void build_dxt_mips(TextureImage &out, int want);

void build_mips(const MetaValue &tex, TextureImage &out) {
    static const bool off = getenv("TOMI_NO_GEN_MIPS") != nullptr;
    const MetaValue *mm = tex.member("mbIsMipMapped"), *em = tex.member("mbEmbedMipMaps"), *nl = tex.member("mNumMipLevels");
    if (off || !mm || !mm->i || (em && em->i) || out.levels.size() != 1) return;
    int want = nl && nl->i > 1 ? (int)nl->i : 32;
    // kept compressed (the Vita reads DXT itself): the smaller levels decoded, averaged and
    // compressed again (build_dxt_mips)
    if (out.format == TextureImage::DXT1 || out.format == TextureImage::DXT3 || out.format == TextureImage::DXT5) {
        build_dxt_mips(out, want);
        return;
    }
    if (out.format != TextureImage::RGBA8) return;
    int w = out.width, h = out.height;
    while ((int)out.levels.size() < want && (w > 1 || h > 1)) {
        const int nw = std::max(w / 2, 1), nh = std::max(h / 2, 1);
        const std::vector<uint8_t> &src = out.levels.back();
        std::vector<uint8_t> dst((size_t)nw * nh * 4);
        for (int y = 0; y < nh; y++)
            for (int x = 0; x < nw; x++) {
                const int x0 = std::min(x * 2, w - 1), x1 = std::min(x * 2 + 1, w - 1);
                const int y0 = std::min(y * 2, h - 1), y1 = std::min(y * 2 + 1, h - 1);
                for (int c = 0; c < 4; c++) {
                    int sum = src[((size_t)y0 * w + x0) * 4 + c] + src[((size_t)y0 * w + x1) * 4 + c] +
                              src[((size_t)y1 * w + x0) * 4 + c] + src[((size_t)y1 * w + x1) * 4 + c];
                    dst[((size_t)y * nw + x) * 4 + c] = (uint8_t)((sum + 2) / 4);
                }
            }
        out.levels.push_back(std::move(dst));
        w = nw;
        h = nh;
    }
}

// ---- DDS (the PC build: a DDS file in each texture, D3DXCreateTextureFromFileInMemoryEx) -------
// "DDS ", a 124-byte header (height +12, width +16, mip count +28, pixel format +76: flags +80,
// FourCC +84, bits a pixel +88, R / G / B / A masks +92 ...), the levels from +128.

void rgb565(uint32_t c, uint8_t *o) {
    o[0] = (uint8_t)((c >> 11 & 31) * 255 / 31);
    o[1] = (uint8_t)((c >> 5 & 63) * 255 / 63);
    o[2] = (uint8_t)((c & 31) * 255 / 31);
    o[3] = 255;
}

// one 4 x 4 block of colour (8 bytes: two 565 colours, 2-bit indices); dxt1: 3-colour mode with
// transparent black when c0 <= c1
void dxt_colour(const uint8_t *b, bool dxt1, uint8_t out[16][4]) {
    uint32_t c0 = b[0] | b[1] << 8, c1 = b[2] | b[3] << 8;
    uint8_t c[4][4];
    rgb565(c0, c[0]);
    rgb565(c1, c[1]);
    for (int k = 0; k < 3; k++) {
        if (c0 > c1 || !dxt1) {
            c[2][k] = (uint8_t)((2 * c[0][k] + c[1][k] + 1) / 3);
            c[3][k] = (uint8_t)((c[0][k] + 2 * c[1][k] + 1) / 3);
        } else {
            c[2][k] = (uint8_t)((c[0][k] + c[1][k]) / 2);
            c[3][k] = 0;
        }
    }
    c[2][3] = 255;
    c[3][3] = (c0 > c1 || !dxt1) ? 255 : 0;
    uint32_t idx = rd32(b + 4);
    for (int i = 0; i < 16; i++) memcpy(out[i], c[idx >> (2 * i) & 3], 4);
}

void decode_dxt(const uint8_t *d, int w, int h, int fourcc, uint8_t *rgba) {
    const int bsize = fourcc == 1 ? 8 : 16;
    const int bw = std::max((w + 3) / 4, 1), bh = std::max((h + 3) / 4, 1);
    for (int by = 0; by < bh; by++)
        for (int bx = 0; bx < bw; bx++) {
            const uint8_t *b = d + ((size_t)by * bw + bx) * bsize;
            uint8_t px[16][4];
            dxt_colour(b + (bsize - 8), fourcc == 1, px);
            if (fourcc == 3) {          // explicit 4-bit alpha
                for (int i = 0; i < 16; i++) px[i][3] = (uint8_t)((b[i / 2] >> (4 * (i & 1)) & 15) * 17);
            } else if (fourcc == 5) {   // two alpha end points, 3-bit indices
                uint8_t a[8] = {b[0], b[1]};
                for (int k = 2; k < 8; k++)
                    a[k] = b[0] > b[1] ? (uint8_t)(((8 - k) * b[0] + (k - 1) * b[1]) / 7)
                         : k < 6       ? (uint8_t)(((6 - k) * b[0] + (k - 1) * b[1]) / 5)
                                       : (k == 6 ? 0 : 255);
                uint64_t bits = 0;
                for (int k = 0; k < 6; k++) bits |= (uint64_t)b[2 + k] << (8 * k);
                for (int i = 0; i < 16; i++) px[i][3] = a[bits >> (3 * i) & 7];
            }
            for (int i = 0; i < 16; i++) {
                int x = bx * 4 + (i & 3), y = by * 4 + i / 4;
                if (x < w && y < h) memcpy(rgba + ((size_t)y * w + x) * 4, px[i], 4);
            }
        }
}

// ---- DXT encoding (for the mip levels the PC textures leave to the engine) -------------------
// A plain range fit: per 4 x 4 block the colours' bounding box, inset by 1/16 of its size, gives
// the two end colours; each pixel takes the nearest of the four (DXT1 with transparent pixels: the
// three-colour mode, index 3 transparent). Alpha: DXT5 two end values and eight steps; DXT3 4 bits.

uint16_t to565(int r, int g, int b) {
    return (uint16_t)(((r * 31 + 127) / 255) << 11 | ((g * 63 + 127) / 255) << 5 | ((b * 31 + 127) / 255));
}

void encode_colour(const uint8_t px[16][4], bool dxt1, uint8_t *o) {
    bool transparent = false;
    int lo[3] = {255, 255, 255}, hi[3] = {0, 0, 0}, n = 0;
    for (int i = 0; i < 16; i++) {
        if (dxt1 && px[i][3] < 128) { transparent = true; continue; }
        for (int k = 0; k < 3; k++) { lo[k] = std::min(lo[k], (int)px[i][k]); hi[k] = std::max(hi[k], (int)px[i][k]); }
        n++;
    }
    if (n == 0) { memset(o, 0, 4); memset(o + 4, 0xff, 4); return; }   // (all transparent: c0 = c1, index 3)
    for (int k = 0; k < 3; k++) {
        const int inset = (hi[k] - lo[k]) / 16;
        lo[k] += inset;
        hi[k] -= inset;
    }
    uint16_t c0 = to565(hi[0], hi[1], hi[2]), c1 = to565(lo[0], lo[1], lo[2]);
    if (transparent ? c0 > c1 : c0 < c1) std::swap(c0, c1);   // (the mode is picked by the order)
    o[0] = (uint8_t)c0; o[1] = (uint8_t)(c0 >> 8); o[2] = (uint8_t)c1; o[3] = (uint8_t)(c1 >> 8);
    uint8_t pal[16][4];   // the decoder's own palette: what the GPU will show
    {
        uint8_t blk[8] = {o[0], o[1], o[2], o[3], 0xe4, 0xe4, 0xe4, 0xe4};   // indices 0 1 2 3 0 1 2 3 ...
        dxt_colour(blk, dxt1, pal);
    }
    uint32_t idx = 0;
    for (int i = 0; i < 16; i++) {
        int best = 0;
        if (transparent && px[i][3] < 128) {
            best = 3;
        } else if (c0 != c1) {
            int bd = 1 << 30;
            for (int k = 0; k < (transparent ? 3 : 4); k++) {
                const int dr = pal[k][0] - px[i][0], dg = pal[k][1] - px[i][1], db = pal[k][2] - px[i][2];
                const int d = dr * dr + dg * dg + db * db;
                if (d < bd) { bd = d; best = k; }
            }
        }
        idx |= (uint32_t)best << (2 * i);
    }
    o[4] = (uint8_t)idx; o[5] = (uint8_t)(idx >> 8); o[6] = (uint8_t)(idx >> 16); o[7] = (uint8_t)(idx >> 24);
}

void encode_alpha5(const uint8_t px[16][4], uint8_t *o) {
    int a0 = 0, a1 = 255;
    for (int i = 0; i < 16; i++) { a0 = std::max(a0, (int)px[i][3]); a1 = std::min(a1, (int)px[i][3]); }
    o[0] = (uint8_t)a0;
    o[1] = (uint8_t)a1;
    int a[8] = {a0, a1};
    for (int k = 2; k < 8; k++) a[k] = ((8 - k) * a0 + (k - 1) * a1) / 7;   // (a0 > a1: eight steps)
    uint64_t bits = 0;
    if (a0 > a1)
        for (int i = 0; i < 16; i++) {
            int best = 0, bd = 1 << 30;
            for (int k = 0; k < 8; k++) {
                const int d = std::abs(a[k] - px[i][3]);
                if (d < bd) { bd = d; best = k; }
            }
            bits |= (uint64_t)best << (3 * i);
        }
    for (int k = 0; k < 6; k++) o[2 + k] = (uint8_t)(bits >> (8 * k));
}

void encode_dxt(const uint8_t *rgba, int w, int h, int fourcc, std::vector<uint8_t> &out) {
    const int bsize = fourcc == 1 ? 8 : 16;
    const int bw = std::max((w + 3) / 4, 1), bh = std::max((h + 3) / 4, 1);
    out.assign((size_t)bw * bh * bsize, 0);
    for (int by = 0; by < bh; by++)
        for (int bx = 0; bx < bw; bx++) {
            uint8_t px[16][4];
            for (int i = 0; i < 16; i++) {   // (edges past the picture: its last row / column again)
                const int x = std::min(bx * 4 + (i & 3), w - 1), y = std::min(by * 4 + i / 4, h - 1);
                memcpy(px[i], rgba + ((size_t)y * w + x) * 4, 4);
            }
            uint8_t *b = out.data() + ((size_t)by * bw + bx) * bsize;
            if (fourcc == 3)
                for (int i = 0; i < 16; i++) b[i / 2] |= (uint8_t)(((px[i][3] * 15 + 127) / 255) << (4 * (i & 1)));
            else if (fourcc == 5)
                encode_alpha5(px, b);
            encode_colour(px, fourcc == 1, b + (bsize - 8));
        }
}

// the box-filtered chain of a compressed picture's level 0, each level compressed again: the plain way
// (TOMI_SLOW_MIPS=1, sizes that are not whole blocks, and tests/dxt_mips_check.cpp)
void plain_mips(int w, int h, int fourcc, int want, std::vector<std::vector<uint8_t>> &levels) {
    std::vector<uint8_t> cur((size_t)w * h * 4);
    decode_dxt(levels[0].data(), w, h, fourcc, cur.data());
    while ((int)levels.size() < want && (w > 1 || h > 1)) {
        const int nw = std::max(w / 2, 1), nh = std::max(h / 2, 1);
        std::vector<uint8_t> nxt((size_t)nw * nh * 4);
        for (int y = 0; y < nh; y++)
            for (int x = 0; x < nw; x++) {
                const int x0 = std::min(x * 2, w - 1), x1 = std::min(x * 2 + 1, w - 1);
                const int y0 = std::min(y * 2, h - 1), y1 = std::min(y * 2 + 1, h - 1);
                for (int c = 0; c < 4; c++) {
                    const int sum = cur[((size_t)y0 * w + x0) * 4 + c] + cur[((size_t)y0 * w + x1) * 4 + c] +
                                    cur[((size_t)y1 * w + x0) * 4 + c] + cur[((size_t)y1 * w + x1) * 4 + c];
                    nxt[((size_t)y * nw + x) * 4 + c] = (uint8_t)((sum + 2) / 4);
                }
            }
        std::vector<uint8_t> enc;
        encode_dxt(nxt.data(), nw, nh, fourcc, enc);
        levels.push_back(std::move(enc));
        cur.swap(nxt);
        w = nw;
        h = nh;
    }
}

// (the everyday way: render/dxt_mips.h - the same bytes, a quarter of the ARM instructions, and without the
// unpacked full-size picture in between)
void build_dxt_mips(TextureImage &out, int want) {
    const int fourcc = out.format == TextureImage::DXT1 ? 1 : out.format == TextureImage::DXT3 ? 3 : 5;
    static const bool slow = getenv("TOMI_SLOW_MIPS") != nullptr;
    if (!slow && out.width >= 4 && out.height >= 4 && out.width % 4 == 0 && out.height % 4 == 0)
        dxt_mips_fast(out.width, out.height, fourcc, want, out.levels);
    else
        plain_mips(out.width, out.height, fourcc, want, out.levels);
}

// a channel by its mask in a pixel of up to 32 bits, scaled to 0..255
uint8_t channel(uint32_t px, uint32_t mask, uint8_t none) {
    if (!mask) return none;
    int shift = 0;
    while (!(mask >> shift & 1)) shift++;
    uint32_t max = mask >> shift;
    return (uint8_t)(((px & mask) >> shift) * 255 / max);
}

bool decode_dds(const uint8_t *p, size_t n, const std::string &name, TextureImage &out, bool keep_compressed) {
    if (n < 128 || memcmp(p, "DDS ", 4) != 0) return false;
    uint32_t h = rd32(p + 12), w = rd32(p + 16), mips = std::max(rd32(p + 28), 1u);
    uint32_t pf = rd32(p + 80), cc = rd32(p + 84), bits = rd32(p + 88);
    uint32_t mr = rd32(p + 92), mg = rd32(p + 96), mb = rd32(p + 100), ma = rd32(p + 104);
    if (!w || !h || w > 4096 || h > 4096) return false;
    if (getenv("TOMI_DDS_LOG"))
        plat_log(PLAT_LOG_INFO, "dds %s: %ux%u, %u mips (flags %08x, caps %08x), %zu bytes, format %08x %.4s",
                 name.c_str(), w, h, rd32(p + 28), rd32(p + 8), rd32(p + 108), n, pf, (const char *)p + 84);
    int fourcc = 0;   // 1, 3, 5: DXT1 / DXT3 / DXT5
    if (pf & 4) {
        if (cc == 0x31545844u) fourcc = 1;
        else if (cc == 0x33545844u) fourcc = 3;
        else if (cc == 0x35545844u) fourcc = 5;
        else {
            plat_log(PLAT_LOG_WARN, "texture %s: DDS FourCC %.4s not handled", name.c_str(), (const char *)p + 84);
            return false;
        }
    } else if (bits != 8 && bits != 16 && bits != 24 && bits != 32) {
        plat_log(PLAT_LOG_WARN, "texture %s: DDS with %u bits a pixel not handled", name.c_str(), bits);
        return false;
    }
    const bool lum = (pf & 0x20000) != 0, alpha_only = (pf & 0x2) && !(pf & 0x40) && !lum;
    out.width = (int)w;
    out.height = (int)h;
    out.levels.clear();
    size_t at = 128;
    int lw = (int)w, lh = (int)h;
    for (uint32_t m = 0; m < mips; m++) {
        size_t lsize = fourcc ? (size_t)std::max((lw + 3) / 4, 1) * std::max((lh + 3) / 4, 1) * (fourcc == 1 ? 8 : 16)
                              : (size_t)lw * lh * (bits / 8);
        if (at + lsize > n) break;   // a shorter chain than the header says: keep what is there
        const uint8_t *d = p + at;
        if (fourcc && keep_compressed) {
            out.format = fourcc == 1 ? TextureImage::DXT1 : fourcc == 3 ? TextureImage::DXT3 : TextureImage::DXT5;
            out.levels.emplace_back(d, d + lsize);
        } else {
            std::vector<uint8_t> px((size_t)lw * lh * 4);
            if (fourcc) {
                decode_dxt(d, lw, lh, fourcc, px.data());
            } else {
                const int bpp = (int)bits / 8;
                for (int i = 0; i < lw * lh; i++) {
                    uint32_t v = 0;
                    for (int k = 0; k < bpp; k++) v |= (uint32_t)d[(size_t)i * bpp + k] << (8 * k);
                    uint8_t *o = &px[(size_t)i * 4];
                    if (alpha_only) {
                        o[0] = o[1] = o[2] = 255;
                        o[3] = channel(v, ma ? ma : 0xff, 255);
                    } else if (lum) {
                        o[0] = o[1] = o[2] = channel(v, mr ? mr : 0xff, 0);
                        o[3] = (pf & 1) ? channel(v, ma, 255) : 255;
                    } else {
                        o[0] = channel(v, mr, 0);
                        o[1] = channel(v, mg, 0);
                        o[2] = channel(v, mb, 0);
                        o[3] = (pf & 1) ? channel(v, ma, 255) : 255;
                    }
                }
            }
            out.format = TextureImage::RGBA8;
            out.levels.push_back(std::move(px));
        }
        at += lsize;
        lw = std::max(lw / 2, 1);
        lh = std::max(lh / 2, 1);
    }
    return !out.levels.empty();
}

}  // namespace

void dxt_mips_plain(int w, int h, int fourcc, int want, std::vector<std::vector<uint8_t>> &levels) {
    plain_mips(w, h, fourcc, want, levels);
}

bool texture_level_rgba(const TextureImage &img, size_t level, std::vector<uint8_t> &rgba) {
    if (level >= img.levels.size()) return false;
    const int w = std::max(img.width >> level, 1), h = std::max(img.height >> level, 1);
    if (img.format == TextureImage::RGBA8) { rgba = img.levels[level]; return true; }
    const int fourcc = img.format == TextureImage::DXT1 ? 1 : img.format == TextureImage::DXT3 ? 3 : img.format == TextureImage::DXT5 ? 5 : 0;
    if (!fourcc) return false;
    rgba.assign((size_t)w * h * 4, 0);
    decode_dxt(img.levels[level].data(), w, h, fourcc, rgba.data());
    return true;
}

// Out of memory while reading or decoding one picture (the Vita's C heap fragmented: 90 of 136 MB
// in use, but no gap for a picture's 1 - 3 MB - the crashes in decode_texture after 20+ min):
// that picture is not drawn (false, as for a missing one) instead of the game ending (std::bad_alloc
// -> abort); the location change's release forgets it, so it is read again later. The file's bytes
// go before the picture is decoded (the parsed copy holds them), so one copy less is held at once.
// TOMI_TEX_OOM_ABORT=1: as before (the exception ends the program).
bool load_texture(ResourceSystem &res, const std::string &name, TextureImage &out, bool keep_pvrtc) {
    static const bool abort_on_oom = getenv("TOMI_TEX_OOM_ABORT") != nullptr;
    try {
        MetaReader r;
        MetaValue v;
        {
            std::vector<uint8_t> buf;
            if (!res.load(lower(name), buf) || !r.parse(buf.data(), buf.size(), "T3Texture", v)) {
                plat_log(PLAT_LOG_WARN, "texture %s: cannot read%s%s", name.c_str(), r.error().empty() ? "" : ": ", r.error().c_str());
                return false;
            }
        }   // (the file's bytes freed here)
        return decode_texture(v, name, out, keep_pvrtc);
    } catch (const std::bad_alloc &) {
        if (abort_on_oom) throw;
        out.levels.clear();
        out.levels.shrink_to_fit();
        plat_log(PLAT_LOG_WARN, "texture %s: out of memory - not drawn (C heap free %.1f MB)", name.c_str(), plat_heap_free() / 1048576.0);
        return false;
    }
}

bool texture_from_bytes(std::unique_ptr<uint8_t[]> &bytes, size_t size, const std::string &name, TextureImage &out, bool keep_pvrtc) {
    try {
        MetaReader r;
        MetaValue v;
        if (!bytes || !r.parse(bytes.get(), size, "T3Texture", v)) return false;
        bytes.reset();
        return decode_texture(v, name, out, keep_pvrtc);
    } catch (const std::bad_alloc &) {
        out = TextureImage();
        return false;
    }
}

bool decode_texture(const MetaValue &v, const std::string &name, TextureImage &out, bool keep_pvrtc) {
    if (const MetaValue *m = v.member("mAlphaMode")) out.alpha_mode = (int)m->i;
    if (const MetaValue *m = v.member("mSamplerState")) {
        const MetaValue *d = m->member("mData");
        out.sampler_state = (int)(d ? d->i : m->i);
        if (getenv("TOMI_SAMPLER_LOG")) plat_log(PLAT_LOG_INFO, "texture %s: sampler state 0x%x", name.c_str(), out.sampler_state);
    }
    // the PC build has no mExactAlphaMode: its mAlphaMode says whether the picture has alpha
    if (const MetaValue *m = v.member("mExactAlphaMode")) out.exact_alpha_mode = (int)m->i;
    else out.exact_alpha_mode = out.alpha_mode;
    const MetaValue *owner = &v;
    const MetaValue *im = find_image(v, &owner);
    if (!im || im->s.size() < 52) { plat_log(PLAT_LOG_WARN, "texture %s: no picture", name.c_str()); return false; }
    const uint8_t *p = (const uint8_t *)im->s.data();
    size_t n = im->s.size();
    if (memcmp(p, "DDS ", 4) == 0) {
        if (!decode_dds(p, n, name, out, keep_pvrtc)) return false;
        build_mips(*owner, out);
        return true;
    }
    // PVR v2 header: size, height, width, mip count - 1, flags (format in the low byte), data size
    uint32_t hsize = rd32(p), h = rd32(p + 4), w = rd32(p + 8), mips = rd32(p + 12) + 1, fmt = rd32(p + 16) & 0xff;
    if (memcmp(p + 44, "PVR!", 4) != 0 || hsize > n || !w || !h || w > 4096 || h > 4096) {
        plat_log(PLAT_LOG_WARN, "texture %s: not a PVR v2 picture", name.c_str());
        return false;
    }
    out.width = (int)w;
    out.height = (int)h;
    out.levels.clear();
    size_t at = hsize;
    int lw = (int)w, lh = (int)h;
    for (uint32_t m = 0; m < mips; m++) {
        size_t lsize;
        int bpp = fmt == 0x0c ? 2 : fmt == 0x0d ? 4 : 0;
        if (bpp) lsize = (size_t)std::max(lw / (bpp == 2 ? 8 : 4), 2) * std::max(lh / 4, 2) * 8;
        else if (fmt == 0x12) lsize = (size_t)lw * lh * 4;
        else if (fmt == 0x10 || fmt == 0x11 || fmt == 0x13) lsize = (size_t)lw * lh * 2;
        else { plat_log(PLAT_LOG_WARN, "texture %s: PVR format %#x not handled", name.c_str(), fmt); return false; }
        if (at + lsize > n) break;   // a shorter chain than the header says: keep what is there
        const uint8_t *d = p + at;
        if (bpp && keep_pvrtc) {
            out.format = bpp == 2 ? TextureImage::PVRTC2 : TextureImage::PVRTC4;
            out.levels.emplace_back(d, d + lsize);
        } else {
            std::vector<uint8_t> px((size_t)lw * lh * 4);
            if (bpp) {
                decode_pvrtc(d, lsize, lw, lh, bpp, px.data());
            } else {
                for (int i = 0; i < lw * lh; i++) {
                    uint8_t *o = &px[(size_t)i * 4];
                    if (fmt == 0x12) { memcpy(o, d + (size_t)i * 4, 4); continue; }
                    uint32_t s = d[i * 2] | d[i * 2 + 1] << 8;
                    if (fmt == 0x10) {          // OGL_RGBA_4444: R in the top nibble
                        o[0] = (uint8_t)((s >> 12) * 17); o[1] = (uint8_t)((s >> 8 & 15) * 17);
                        o[2] = (uint8_t)((s >> 4 & 15) * 17); o[3] = (uint8_t)((s & 15) * 17);
                    } else if (fmt == 0x11) {   // OGL_RGBA_5551
                        o[0] = (uint8_t)((s >> 11) * 255 / 31); o[1] = (uint8_t)((s >> 6 & 31) * 255 / 31);
                        o[2] = (uint8_t)((s >> 1 & 31) * 255 / 31); o[3] = (s & 1) ? 255 : 0;
                    } else {                    // OGL_RGB_565
                        o[0] = (uint8_t)((s >> 11) * 255 / 31); o[1] = (uint8_t)((s >> 5 & 63) * 255 / 63);
                        o[2] = (uint8_t)((s & 31) * 255 / 31); o[3] = 255;
                    }
                }
            }
            out.format = TextureImage::RGBA8;
            out.levels.push_back(std::move(px));
        }
        at += lsize;
        lw = std::max(lw / 2, 1);
        lh = std::max(lh / 2, 1);
    }
    return !out.levels.empty();
}

}  // namespace tt
