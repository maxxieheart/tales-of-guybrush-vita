// See dxt_mips.h.
#include "render/dxt_mips.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
#define TT_NEON 1
#endif

namespace tt {

namespace {

inline uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }

// 5- and 6-bit channels as 8 bits (x * 255 / 31, x * 255 / 63: texture.cpp rgb565)
struct Expand {
    uint8_t c5[32], c6[64];
    Expand() {
        for (int i = 0; i < 32; i++) c5[i] = (uint8_t)(i * 255 / 31);
        for (int i = 0; i < 64; i++) c6[i] = (uint8_t)(i * 255 / 63);
    }
};
const Expand kExp;

// the block's four colours (texture.cpp dxt_colour); three: the three-colour mode, whose fourth is
// transparent black
inline bool palette(uint32_t c0, uint32_t c1, bool dxt1, uint8_t c[4][4]) {
    c[0][0] = kExp.c5[c0 >> 11 & 31]; c[0][1] = kExp.c6[c0 >> 5 & 63]; c[0][2] = kExp.c5[c0 & 31]; c[0][3] = 255;
    c[1][0] = kExp.c5[c1 >> 11 & 31]; c[1][1] = kExp.c6[c1 >> 5 & 63]; c[1][2] = kExp.c5[c1 & 31]; c[1][3] = 255;
    const bool four = c0 > c1 || !dxt1;
    for (int k = 0; k < 3; k++) {
        const uint32_t a = c[0][k], b = c[1][k];
        if (four) {
            c[2][k] = (uint8_t)((2 * a + b + 1) * 21846u >> 16);   // (/ 3, exact to 766)
            c[3][k] = (uint8_t)((a + 2 * b + 1) * 21846u >> 16);
        } else {
            c[2][k] = (uint8_t)((a + b) >> 1);
            c[3][k] = 0;
        }
    }
    c[2][3] = 255;
    c[3][3] = four ? 255 : 0;
    return !four;
}

// ---- level 0 -> level 1 ------------------------------------------------------------------------

// The 2 x 2 averages of one block: four pixels RGBA. Sums of four 8-bit values, two to a word
// (red | blue << 16, green | alpha << 16).
inline void block_average(const uint8_t *b, int fourcc, uint32_t out[4]) {
    const uint8_t *cb = b + (fourcc == 1 ? 0 : 8);
    uint8_t c[4][4];
    palette((uint32_t)(cb[0] | cb[1] << 8), (uint32_t)(cb[2] | cb[3] << 8), fourcc == 1, c);
    uint32_t rb[4], ga[4];
    for (int i = 0; i < 4; i++) {
        rb[i] = c[i][0] | (uint32_t)c[i][2] << 16;
        ga[i] = c[i][1] | (uint32_t)(fourcc == 1 ? c[i][3] : 0) << 16;
    }
    const uint32_t idx = rd32(cb + 4);
    uint32_t asum[4] = {0, 0, 0, 0};
    if (fourcc == 3) {
        for (int q = 0; q < 4; q++) {
            const int x = (q & 1) * 2, y = (q >> 1) * 2;
            uint32_t s = 0;
            for (int dy = 0; dy < 2; dy++) {
                const uint8_t v = b[(y + dy) * 2 + x / 2];
                s += (uint32_t)((v & 15) + (v >> 4)) * 17;
            }
            asum[q] = s;
        }
    } else if (fourcc == 5) {
        const uint32_t a0 = b[0], a1 = b[1];
        const uint32_t lo = rd32(b + 2) & 0xffffff, hi = (uint32_t)(b[5] | b[6] << 8 | b[7] << 16);
        if (a0 == a1 && a0 == 255 && !lo && !hi) {   // (opaque: most blocks)
            asum[0] = asum[1] = asum[2] = asum[3] = 1020;
        } else {
            uint32_t a[8] = {a0, a1};
            if (a0 > a1) for (uint32_t k = 2; k < 8; k++) a[k] = ((8 - k) * a0 + (k - 1) * a1) / 7;
            else {
                for (uint32_t k = 2; k < 6; k++) a[k] = ((6 - k) * a0 + (k - 1) * a1) / 5;
                a[6] = 0;
                a[7] = 255;
            }
            for (int h = 0; h < 2; h++) {   // two rows of four 3-bit indices each
                const uint32_t v = h ? hi : lo;
                asum[h * 2] = a[v & 7] + a[v >> 3 & 7] + a[v >> 12 & 7] + a[v >> 15 & 7];
                asum[h * 2 + 1] = a[v >> 6 & 7] + a[v >> 9 & 7] + a[v >> 18 & 7] + a[v >> 21 & 7];
            }
        }
    }
    for (int q = 0; q < 4; q++) {
        const uint32_t v = idx >> ((q >> 1) * 16 + (q & 1) * 4);   // its pixels: bits 0, 2, 8, 10
        const uint32_t i0 = v & 3, i1 = v >> 2 & 3, i2 = v >> 8 & 3, i3 = v >> 10 & 3;
        const uint32_t srb = rb[i0] + rb[i1] + rb[i2] + rb[i3] + 0x00020002u;
        const uint32_t sga = ga[i0] + ga[i1] + ga[i2] + ga[i3] + (asum[q] << 16) + 0x00020002u;
        out[q] = (srb >> 2 & 0x00ff00ffu) | (sga >> 2 & 0x00ff00ffu) << 8;
    }
}

#ifdef TT_NEON
// The same for eight blocks side by side: a vector's lanes are the blocks. The 2 x 2 pixels' sum is each of the block's
// four colours as many times as they have it.

// a DXT5 block's alpha over each 2 x 2 pixels: the four sums
inline uint16x4_t alpha_sums(const uint8_t *b) {
    // the eight alphas: (w0 * a0 + w1 * a1) / 5 or / 7 (`share`: exact for all of them), and 0 and 255 in the first way
    struct Way { uint8_t w0[8], w1[8], more[8]; int16_t share; };
    static const Way kWays[2] = {{{5, 0, 4, 3, 2, 1, 0, 0}, {0, 5, 1, 2, 3, 4, 0, 0}, {0, 0, 0, 0, 0, 0, 0, 255}, 6554},
                                 {{7, 0, 6, 5, 4, 3, 2, 1}, {0, 7, 1, 2, 3, 4, 5, 6}, {0, 0, 0, 0, 0, 0, 0, 0}, 4682}};
    // two rows' 3-bit indices, 0 1 4 5 2 3 6 7 - those of a 2 x 2 together: the two bytes that hold each, and how far down it is
    static const uint8_t kAt[2][16] = {{2, 3, 2, 3, 3, 4, 3, 4, 2, 3, 3, 4, 4, 5, 4, 5}, {5, 6, 5, 6, 6, 7, 6, 7, 5, 6, 6, 7, 7, 8, 7, 8}};
    static const int16_t kDown[8] = {0, -3, -4, -7, -6, -1, -2, -5};
    const Way &way = kWays[b[0] > b[1]];
    const uint8x8_t v = vld1_u8(b);
    uint16x8_t t = vmlal_u8(vmull_u8(vdup_n_u8(b[0]), vld1_u8(way.w0)), vdup_n_u8(b[1]), vld1_u8(way.w1));
    t = vreinterpretq_u16_s16(vqdmulhq_n_s16(vreinterpretq_s16_u16(t), way.share));
    const uint8x8_t alphas = vorr_u8(vmovn_u16(t), vld1_u8(way.more));
    const int16x8_t down = vld1q_s16(kDown);
    const uint16x8_t seven = vdupq_n_u16(7);
    uint16x4_t half[2];
    for (int h = 0; h < 2; h++) {
        const uint8x16_t at = vld1q_u8(kAt[h]);
        const uint16x8_t two = vreinterpretq_u16_u8(vcombine_u8(vtbl1_u8(v, vget_low_u8(at)), vtbl1_u8(v, vget_high_u8(at))));
        const uint8x8_t index = vmovn_u16(vandq_u16(vshlq_u16(two, down), seven));
        half[h] = vpaddl_u8(vtbl1_u8(alphas, index));
    }
    return vpadd_u16(half[0], half[1]);
}

// how many of each 2 x 2's pixels have the colours 0, 1, 2 and 3: two 2 x 2s of each block
struct Counts { uint8x16_t n0, n1, n2, n3; };

inline Counts count(uint8x16_t q) {   // (q: a 2 x 2's four indices to a byte)
    const uint8x16_t odd = vandq_u8(q, vdupq_n_u8(0x55)), high = vandq_u8(vshrq_n_u8(q, 1), vdupq_n_u8(0x55));
    const uint8x16_t n3 = vcntq_u8(vandq_u8(odd, high)), n1 = vcntq_u8(vbicq_u8(odd, high)), n2 = vcntq_u8(vbicq_u8(high, odd));
    return Counts{vsubq_u8(vsubq_u8(vdupq_n_u8(4), n3), vaddq_u8(n1, n2)), n1, n2, n3};
}

// one channel of the two rows, from the end colours' 8 bits of it (a, b). three: DXT1's blocks of three colours, the
// third half way between the ends, the fourth transparent black
template <bool kDxt1>
inline __attribute__((always_inline)) void channel(const Counts &u, const Counts &l, uint16x8_t three, uint16x8_t a, uint16x8_t b,
                                                   uint8x16_t &row0, uint8x16_t &row1) {
    const uint16x8_t sum = vaddq_u16(vaddq_u16(a, b), vdupq_n_u16(1));
    uint16x8_t e = vreinterpretq_u16_s16(vqdmulhq_n_s16(vreinterpretq_s16_u16(vaddq_u16(sum, a)), 10923));   // (/ 3)
    uint16x8_t f = vreinterpretq_u16_s16(vqdmulhq_n_s16(vreinterpretq_s16_u16(vaddq_u16(sum, b)), 10923));
    if (kDxt1) {
        e = vbslq_u16(three, vhaddq_u16(a, b), e);
        f = vbicq_u16(f, three);
    }
    const uint8x8_t k0 = vmovn_u16(a), k1 = vmovn_u16(b), k2 = vmovn_u16(e), k3 = vmovn_u16(f);
#define TT_MEAN(c, half) vrshrn_n_u16(vmlal_u8(vmlal_u8(vmlal_u8(vmull_u8(half(c.n0), k0), half(c.n1), k1), half(c.n2), k2), half(c.n3), k3), 2)
    const uint8x8x2_t y0 = vzip_u8(TT_MEAN(u, vget_low_u8), TT_MEAN(u, vget_high_u8));
    const uint8x8x2_t y1 = vzip_u8(TT_MEAN(l, vget_low_u8), TT_MEAN(l, vget_high_u8));
#undef TT_MEAN
    row0 = vcombine_u8(y0.val[0], y0.val[1]);
    row1 = vcombine_u8(y1.val[0], y1.val[1]);
}

template <bool kDxt1>
inline void average_eight(const uint8_t *d, uint8_t *r0, uint8_t *r1) {
    uint16x8_t c0, c1, i01, i23;      // the end colours; the indices of the upper and of the lower two rows
    uint8x8_t alpha[4];
    if (kDxt1) {
        const uint16x8x4_t v = vld4q_u16((const uint16_t *)(const void *)d);
        c0 = v.val[0]; c1 = v.val[1]; i01 = v.val[2]; i23 = v.val[3];
    } else {
        const uint16x8x4_t a = vld4q_u16((const uint16_t *)(const void *)d), b = vld4q_u16((const uint16_t *)(const void *)(d + 64));
        const uint16x8x2_t w0 = vuzpq_u16(a.val[0], b.val[0]), w1 = vuzpq_u16(a.val[1], b.val[1]);
        const uint16x8x2_t w2 = vuzpq_u16(a.val[2], b.val[2]), w3 = vuzpq_u16(a.val[3], b.val[3]);
        c0 = w0.val[1]; c1 = w1.val[1]; i01 = w2.val[1]; i23 = w3.val[1];
        const uint16x8_t opaque = vbicq_u16(vceqq_u16(w0.val[0], vdupq_n_u16(0xffff)), vorrq_u16(vtstq_u16(w1.val[0], w1.val[0]),
                                  vorrq_u16(vtstq_u16(w2.val[0], w2.val[0]), vtstq_u16(w3.val[0], w3.val[0]))));
        const uint32x2_t all = vreinterpret_u32_u8(vmovn_u16(opaque));
        if (vget_lane_u32(vand_u32(all, vrev64_u32(all)), 0) == 0xffffffffu) {
            alpha[0] = alpha[1] = alpha[2] = alpha[3] = vdup_n_u8(255);
        } else {
            uint16_t s[32];
            for (int k = 0; k < 8; k++) vst1_u16(s + k * 4, alpha_sums(d + k * 16));
            const uint16x8x4_t q = vld4q_u16(s);
            for (int k = 0; k < 4; k++) alpha[k] = vrshrn_n_u16(q.val[k], 2);
        }
    }
    // each 2 x 2's four indices in one byte
    const uint8x8_t row0 = vmovn_u16(i01), row1 = vshrn_n_u16(i01, 8), row2 = vmovn_u16(i23), row3 = vshrn_n_u16(i23, 8);
    const uint8x16_t upper = vcombine_u8(vsli_n_u8(row0, row1, 4), vsri_n_u8(row1, row0, 4));
    const uint8x16_t lower = vcombine_u8(vsli_n_u8(row2, row3, 4), vsri_n_u8(row3, row2, 4));
    const Counts u = count(upper), l = count(lower);
    const uint16x8_t three = kDxt1 ? vcleq_u16(c0, c1) : vdupq_n_u16(0);
    // (x * 255 / 31 and x * 255 / 63, exactly)
    auto five = [](uint16x8_t x) { return vshrq_n_u16(vmulq_n_u16(x, 2106), 8); };
    auto six = [](uint16x8_t x) { return vshrq_n_u16(vmlaq_n_u16(vdupq_n_u16(12), x, 1036), 8); };
    uint8x16x4_t out0, out1;
    channel<kDxt1>(u, l, three, five(vshrq_n_u16(c0, 11)), five(vshrq_n_u16(c1, 11)), out0.val[0], out1.val[0]);
    channel<kDxt1>(u, l, three, six(vandq_u16(vshrq_n_u16(c0, 5), vdupq_n_u16(63))), six(vandq_u16(vshrq_n_u16(c1, 5), vdupq_n_u16(63))), out0.val[1], out1.val[1]);
    channel<kDxt1>(u, l, three, five(vandq_u16(c0, vdupq_n_u16(31))), five(vandq_u16(c1, vdupq_n_u16(31))), out0.val[2], out1.val[2]);
    if (kDxt1) {
        const uint8x8_t gone = vmovn_u16(three);
        const uint16x8_t whole = vdupq_n_u16(1020);
        alpha[0] = vrshrn_n_u16(vmlsl_u8(whole, vget_low_u8(u.n3), gone), 2);
        alpha[1] = vrshrn_n_u16(vmlsl_u8(whole, vget_high_u8(u.n3), gone), 2);
        alpha[2] = vrshrn_n_u16(vmlsl_u8(whole, vget_low_u8(l.n3), gone), 2);
        alpha[3] = vrshrn_n_u16(vmlsl_u8(whole, vget_high_u8(l.n3), gone), 2);
    }
    const uint8x8x2_t y0 = vzip_u8(alpha[0], alpha[1]), y1 = vzip_u8(alpha[2], alpha[3]);
    out0.val[3] = vcombine_u8(y0.val[0], y0.val[1]);
    out1.val[3] = vcombine_u8(y1.val[0], y1.val[1]);
    vst4q_u8(r0, out0);
    vst4q_u8(r1, out1);
}
#endif

// a whole picture (sides multiples of 4, at least 4) into its half-size RGBA level
void average_top(const uint8_t *d, int w, int h, int fourcc, uint8_t *rgba) {
    const int bsize = fourcc == 1 ? 8 : 16, bw = w / 4, bh = h / 4, nw = w / 2;
    for (int by = 0; by < bh; by++) {
        uint8_t *r0 = rgba + (size_t)by * 2 * nw * 4, *r1 = r0 + (size_t)nw * 4;
        int bx = 0;
#ifdef TT_NEON
        if (fourcc == 1)
            for (; bx + 8 <= bw; bx += 8, d += 64, r0 += 64, r1 += 64) average_eight<true>(d, r0, r1);
        else if (fourcc == 5)
            for (; bx + 8 <= bw; bx += 8, d += 128, r0 += 64, r1 += 64) average_eight<false>(d, r0, r1);
#endif
        for (; bx < bw; bx++, d += bsize, r0 += 8, r1 += 8) {
            uint32_t px[4];
            block_average(d, fourcc, px);
            memcpy(r0, px, 8);
            memcpy(r1, px + 2, 8);
        }
    }
}

// ---- RGBA level -> half size -------------------------------------------------------------------

void average_rgba(const uint8_t *src, int w, int h, uint8_t *dst) {
    const int nw = std::max(w / 2, 1), nh = std::max(h / 2, 1);
    for (int y = 0; y < nh; y++) {
        const uint8_t *s0 = src + (size_t)std::min(y * 2, h - 1) * w * 4, *s1 = src + (size_t)std::min(y * 2 + 1, h - 1) * w * 4;
        uint8_t *o = dst + (size_t)y * nw * 4;
        int x = 0;
#ifdef TT_NEON
        if (w >= 8)
            for (; x + 4 <= nw; x += 4, s0 += 32, s1 += 32, o += 16) {
                const uint32x4x2_t a = vld2q_u32((const uint32_t *)s0), b = vld2q_u32((const uint32_t *)s1);
                const uint8x16_t a0 = vreinterpretq_u8_u32(a.val[0]), a1 = vreinterpretq_u8_u32(a.val[1]);
                const uint8x16_t b0 = vreinterpretq_u8_u32(b.val[0]), b1 = vreinterpretq_u8_u32(b.val[1]);
                uint16x8_t lo = vaddl_u8(vget_low_u8(a0), vget_low_u8(a1)), hi = vaddl_u8(vget_high_u8(a0), vget_high_u8(a1));
                lo = vaddw_u8(vaddw_u8(lo, vget_low_u8(b0)), vget_low_u8(b1));
                hi = vaddw_u8(vaddw_u8(hi, vget_high_u8(b0)), vget_high_u8(b1));
                vst1q_u8(o, vcombine_u8(vrshrn_n_u16(lo, 2), vrshrn_n_u16(hi, 2)));
            }
        s0 -= (size_t)x * 8;
        s1 -= (size_t)x * 8;
        o -= (size_t)x * 4;
#endif
        for (; x < nw; x++) {
            const int x0 = std::min(x * 2, w - 1) * 4, x1 = std::min(x * 2 + 1, w - 1) * 4;
            const uint32_t p0 = rd32(s0 + x0), p1 = rd32(s0 + x1), p2 = rd32(s1 + x0), p3 = rd32(s1 + x1);
            const uint32_t m = 0x00ff00ffu;
            const uint32_t e = (p0 & m) + (p1 & m) + (p2 & m) + (p3 & m) + 0x00020002u;
            const uint32_t f = (p0 >> 8 & m) + (p1 >> 8 & m) + (p2 >> 8 & m) + (p3 >> 8 & m) + 0x00020002u;
            const uint32_t v = (e >> 2 & m) | (f >> 2 & m) << 8;
            memcpy(o + x * 4, &v, 4);
        }
    }
}

// ---- RGBA -> DXT blocks (texture.cpp encode_colour / encode_alpha5, the same choices) ------------

inline uint32_t to565(int r, int g, int b) {
    return (uint32_t)(((r * 31 + 127) / 255) << 11 | ((g * 63 + 127) / 255) << 5 | ((b * 31 + 127) / 255));
}

void encode_colour(const uint8_t px[64], bool dxt1, uint8_t *o) {
    int lo[3] = {255, 255, 255}, hi[3] = {0, 0, 0}, n = 0;   // the opaque pixels' box
    for (int i = 0; i < 16; i++) {
        if (dxt1 && px[i * 4 + 3] < 128) continue;
        for (int k = 0; k < 3; k++) { lo[k] = std::min(lo[k], (int)px[i * 4 + k]); hi[k] = std::max(hi[k], (int)px[i * 4 + k]); }
        n++;
    }
    const bool transparent = n < 16;
    if (n == 0) { memset(o, 0, 4); memset(o + 4, 0xff, 4); return; }   // (all transparent: c0 = c1, index 3)
    for (int k = 0; k < 3; k++) {
        const int inset = (hi[k] - lo[k]) / 16;
        lo[k] += inset;
        hi[k] -= inset;
    }
    uint32_t c0 = to565(hi[0], hi[1], hi[2]), c1 = to565(lo[0], lo[1], lo[2]);
    if (transparent ? c0 > c1 : c0 < c1) std::swap(c0, c1);   // (the mode is picked by the order)
    o[0] = (uint8_t)c0; o[1] = (uint8_t)(c0 >> 8); o[2] = (uint8_t)c1; o[3] = (uint8_t)(c1 >> 8);
    uint8_t pal[4][4];   // what the GPU will show
    palette(c0, c1, dxt1, pal);
    uint32_t idx = 0;
    for (int i = 0; i < 16; i++) {
        uint32_t best = 0;
        const uint8_t *q = px + i * 4;
        if (transparent && q[3] < 128) {
            best = 3;
        } else if (c0 != c1) {
            int bd = 1 << 30;
            for (int k = 0; k < (transparent ? 3 : 4); k++) {
                const int dr = pal[k][0] - q[0], dg = pal[k][1] - q[1], db = pal[k][2] - q[2];
                const int d = dr * dr + dg * dg + db * db;
                if (d < bd) { bd = d; best = (uint32_t)k; }
            }
        }
        idx |= best << (2 * i);
    }
    o[4] = (uint8_t)idx; o[5] = (uint8_t)(idx >> 8); o[6] = (uint8_t)(idx >> 16); o[7] = (uint8_t)(idx >> 24);
}

void encode_alpha5(const uint8_t px[64], uint8_t *o) {
    int a0 = 0, a1 = 255;
    for (int i = 0; i < 16; i++) { a0 = std::max(a0, (int)px[i * 4 + 3]); a1 = std::min(a1, (int)px[i * 4 + 3]); }
    o[0] = (uint8_t)a0;
    o[1] = (uint8_t)a1;
    if (a0 == a1) { memset(o + 2, 0, 6); return; }
    int a[8] = {a0, a1};
    for (int k = 2; k < 8; k++) a[k] = ((8 - k) * a0 + (k - 1) * a1) / 7;   // (a0 > a1: eight steps)
    for (int h = 0; h < 2; h++) {   // eight 3-bit indices to three bytes
        uint32_t x = 0;
        for (int i = 0; i < 8; i++) {
            int best = 0, bd = 1 << 30;
            for (int k = 0; k < 8; k++) {
                const int d = std::abs(a[k] - px[(h * 8 + i) * 4 + 3]);
                if (d < bd) { bd = d; best = k; }
            }
            x |= (uint32_t)best << (3 * i);
        }
        o[2 + h * 3] = (uint8_t)x; o[3 + h * 3] = (uint8_t)(x >> 8); o[4 + h * 3] = (uint8_t)(x >> 16);
    }
}

#ifdef TT_NEON
// The same choices for a 4 x 4 block of DXT1 without holes or of DXT5 (its rows `row` bytes apart). False: a DXT1
// block with holes (alpha under 128)
template <bool kDxt1>
inline bool encode_block(const uint8_t *s, size_t row, uint8_t *o) {
    // the pixels apart by channel
    const uint8x16x2_t s01 = vuzpq_u8(vld1q_u8(s), vld1q_u8(s + row)), s23 = vuzpq_u8(vld1q_u8(s + row * 2), vld1q_u8(s + row * 3));   // (r b ..., g a ...)
    const uint8x16x2_t rb = vuzpq_u8(s01.val[0], s23.val[0]), ga = vuzpq_u8(s01.val[1], s23.val[1]);
    const uint8x16_t r = rb.val[0], g = ga.val[0], b = rb.val[1], a = ga.val[1];
    // the box of all four channels: r g b a, twice
    uint8x8_t lo = vpmin_u8(vpmin_u8(vpmin_u8(vget_low_u8(r), vget_high_u8(r)), vpmin_u8(vget_low_u8(g), vget_high_u8(g))),
                            vpmin_u8(vpmin_u8(vget_low_u8(b), vget_high_u8(b)), vpmin_u8(vget_low_u8(a), vget_high_u8(a))));
    lo = vpmin_u8(lo, lo);
    if (kDxt1 && (int32_t)vget_lane_u32(vreinterpret_u32_u8(lo), 0) >= 0) return false;
    uint8x8_t hi = vpmax_u8(vpmax_u8(vpmax_u8(vget_low_u8(r), vget_high_u8(r)), vpmax_u8(vget_low_u8(g), vget_high_u8(g))),
                            vpmax_u8(vpmax_u8(vget_low_u8(b), vget_high_u8(b)), vpmax_u8(vget_low_u8(a), vget_high_u8(a))));
    hi = vpmax_u8(hi, hi);
    if (!kDxt1) {
        const uint32_t a0 = vget_lane_u8(hi, 3), a1 = vget_lane_u8(lo, 3);
        if (a0 == a1) {
            const uint32_t both[2] = {a0 | a0 << 8, 0};
            memcpy(o, both, 8);
        } else {
            static const uint8_t kW0[8] = {7, 0, 6, 5, 4, 3, 2, 1}, kW1[8] = {0, 7, 1, 2, 3, 4, 5, 6};
            uint16x8_t t = vmlal_u8(vmull_u8(vdup_lane_u8(hi, 3), vld1_u8(kW0)), vdup_lane_u8(lo, 3), vld1_u8(kW1));
            const uint8x8_t eight = vmovn_u16(vreinterpretq_u16_s16(vqdmulhq_n_s16(vreinterpretq_s16_u16(t), 4682)));   // (/ 7)
            uint8x16_t bd = vabdq_u8(a, vdupq_lane_u8(eight, 0)), best = vdupq_n_u8(0);
#define TT_NEARER(k) { const uint8x16_t e = vabdq_u8(a, vdupq_lane_u8(eight, k)); best = vbslq_u8(vcltq_u8(e, bd), vdupq_n_u8(k), best); bd = vminq_u8(bd, e); }
            TT_NEARER(1) TT_NEARER(2) TT_NEARER(3) TT_NEARER(4) TT_NEARER(5) TT_NEARER(6) TT_NEARER(7)
#undef TT_NEARER
            // eight 3-bit indices to 24 bits: two together, four, eight
            uint16x8_t x = vreinterpretq_u16_u8(best);
            x = vorrq_u16(vandq_u16(x, vdupq_n_u16(7)), vshrq_n_u16(x, 5));
            uint32x4_t y = vreinterpretq_u32_u16(x);
            y = vorrq_u32(vandq_u32(y, vdupq_n_u32(63)), vshrq_n_u32(y, 10));
            uint64x2_t z = vreinterpretq_u64_u32(y);
            z = vorrq_u64(vandq_u64(z, vdupq_n_u64(4095)), vshrq_n_u64(z, 20));
            const uint32_t x0 = vgetq_lane_u32(vreinterpretq_u32_u64(z), 0), x1 = vgetq_lane_u32(vreinterpretq_u32_u64(z), 2);
            const uint32_t w[2] = {a0 | a1 << 8 | x0 << 16, x0 >> 16 | x1 << 8};
            memcpy(o, w, 8);
        }
        o += 8;
    }
    // the end colours: the box, a sixteenth of it in from either end, as 5, 6 and 5 bits - hi's in lanes 0 - 2, lo's in 4 - 6
    const uint8x8_t inset = vshr_n_u8(vsub_u8(hi, lo), 4);
    hi = vsub_u8(hi, inset);
    lo = vadd_u8(lo, inset);
    const uint8x8_t ends = vreinterpret_u8_u32(vtrn_u32(vreinterpret_u32_u8(hi), vreinterpret_u32_u8(lo)).val[0]);
    static const uint8_t kSteps[8] = {31, 63, 31, 0, 31, 63, 31, 0};
    static const uint16_t kPlace[8] = {2048, 32, 1, 0, 2048, 32, 1, 0}, kWide[8] = {2106, 1036, 2106, 0, 2106, 1036, 2106, 0};
    static const uint16_t kUp[8] = {0, 12, 0, 0, 0, 12, 0, 0};
    uint16x8_t e = vmull_u8(ends, vld1_u8(kSteps));
    e = vmovl_u8(vraddhn_u16(e, vrshrq_n_u16(e, 8)));                    // ((x * steps + 127) / 255)
    const uint16x8_t placed = vmulq_u16(e, vld1q_u16(kPlace));
    uint16x4_t c = vpadd_u16(vget_low_u16(placed), vget_high_u16(placed));
    c = vpadd_u16(c, c);
    const uint32_t both = vget_lane_u32(vreinterpret_u32_u16(c), 0);     // c0 | c1 << 16 (c0 >= c1: no channel of hi is under lo's)
    if (both >> 16 == (both & 0xffff)) {
        const uint32_t flat[2] = {both, 0};
        memcpy(o, flat, 8);
        return true;
    }
    // the four colours that the GPU will show, r g b: the ends in `two`, those between in `more`
    e = vshrq_n_u16(vmlaq_u16(vld1q_u16(kUp), e, vld1q_u16(kWide)), 8);
    const uint8x8_t two = vmovn_u16(e);
    e = vaddq_u16(vaddq_u16(e, e), vaddq_u16(vextq_u16(e, e, 4), vdupq_n_u16(1)));
    const uint8x8_t more = vmovn_u16(vreinterpretq_u16_s16(vqdmulhq_n_s16(vreinterpretq_s16_u16(e), 10923)));
    // each pixel's nearest one. The squares of a pixel's three differences are added saturating: the nearest one's
    // sum stays under 43,500 (the colours lie on the diagonal of the pixels' own box), so what saturates is never the answer
    uint16x8_t dl[4], dh[4];
#define TT_FAR(k, v, i) { \
        uint8x16_t t = vabdq_u8(r, vdupq_lane_u8(v, i)); \
        uint16x8_t l = vmull_u8(vget_low_u8(t), vget_low_u8(t)), h = vmull_u8(vget_high_u8(t), vget_high_u8(t)); \
        t = vabdq_u8(g, vdupq_lane_u8(v, i + 1)); \
        l = vqaddq_u16(l, vmull_u8(vget_low_u8(t), vget_low_u8(t))); h = vqaddq_u16(h, vmull_u8(vget_high_u8(t), vget_high_u8(t))); \
        t = vabdq_u8(b, vdupq_lane_u8(v, i + 2)); \
        dl[k] = vqaddq_u16(l, vmull_u8(vget_low_u8(t), vget_low_u8(t))); dh[k] = vqaddq_u16(h, vmull_u8(vget_high_u8(t), vget_high_u8(t))); }
    TT_FAR(0, two, 0) TT_FAR(1, two, 4) TT_FAR(2, more, 0) TT_FAR(3, more, 4)
#undef TT_FAR
    // (of two alike the first: 1 only where nearer than 0, 3 than 2, and 2 or 3 than both)
    auto nearer = [](uint16x8_t al, uint16x8_t ah, uint16x8_t bl, uint16x8_t bh) {
        return vuzpq_u8(vreinterpretq_u8_u16(vcltq_u16(al, bl)), vreinterpretq_u8_u16(vcltq_u16(ah, bh))).val[0];
    };
    const uint8x16_t n1 = nearer(dl[1], dh[1], dl[0], dh[0]), n3 = nearer(dl[3], dh[3], dl[2], dh[2]);
    const uint8x16_t n23 = nearer(vminq_u16(dl[2], dl[3]), vminq_u16(dh[2], dh[3]), vminq_u16(dl[0], dl[1]), vminq_u16(dh[0], dh[1]));
    static const uint8_t kLow[16] = {1, 4, 16, 64, 1, 4, 16, 64, 1, 4, 16, 64, 1, 4, 16, 64};
    const uint8x16_t low = vld1q_u8(kLow);
    const uint8x16_t bits = vorrq_u8(vandq_u8(vbslq_u8(n23, n3, n1), low), vandq_u8(n23, vaddq_u8(low, low)));
    uint8x8_t q = vpadd_u8(vget_low_u8(bits), vget_high_u8(bits));
    q = vpadd_u8(q, q);
    const uint32_t w[2] = {both, vget_lane_u32(vreinterpret_u32_u8(q), 0)};
    memcpy(o, w, 8);
    return true;
}

#endif

void encode_level(const uint8_t *rgba, int w, int h, int fourcc, std::vector<uint8_t> &out) {
    const int bsize = fourcc == 1 ? 8 : 16;
    const int bw = std::max((w + 3) / 4, 1), bh = std::max((h + 3) / 4, 1);
    out.resize((size_t)bw * bh * bsize);
    uint8_t *b = out.data();
    alignas(16) uint8_t px[64];
    const size_t row = (size_t)w * 4;
    for (int by = 0; by < bh; by++) {
        const uint8_t *s = rgba + (size_t)by * 4 * row;
        int bx = 0;
#ifdef TT_NEON
        // (a DXT1 block with holes: the way below, then on with these)
        const int whole = by * 4 + 4 <= h && fourcc != 3 ? w / 4 : 0;
#endif
        for (; bx < bw; bx++, b += bsize, s += 16) {
#ifdef TT_NEON
            if (fourcc == 1) while (bx < whole && encode_block<true>(s, row, b)) { bx++; b += 8; s += 16; }
            else while (bx < whole) { encode_block<false>(s, row, b); bx++; b += 16; s += 16; }
            if (bx >= bw) break;
#endif
            if (bx * 4 + 4 <= w && by * 4 + 4 <= h) {
                for (int y = 0; y < 4; y++) memcpy(px + y * 16, s + (size_t)y * row, 16);
            } else {   // (edges past the picture: its last row / column again)
                for (int i = 0; i < 16; i++)
                    memcpy(px + i * 4, rgba + ((size_t)std::min(by * 4 + i / 4, h - 1) * w + std::min(bx * 4 + (i & 3), w - 1)) * 4, 4);
            }
            if (fourcc == 3) {
                memset(b, 0, 8);
                for (int i = 0; i < 16; i++) b[i / 2] |= (uint8_t)(((px[i * 4 + 3] * 15 + 127) / 255) << (4 * (i & 1)));
            } else if (fourcc == 5) {
                encode_alpha5(px, b);
            }
            encode_colour(px, fourcc == 1, b + (bsize - 8));
        }
    }
}

}  // namespace

void dxt_mips_fast(int w, int h, int fourcc, int want, std::vector<std::vector<uint8_t>> &levels) {
    if (levels.empty() || (int)levels.size() >= want || (w <= 1 && h <= 1)) return;
    levels.reserve((size_t)std::min(want, 16));   // (levels[0] is read below: no move meanwhile)
    int nw = std::max(w / 2, 1), nh = std::max(h / 2, 1);
    std::vector<uint8_t> cur((size_t)nw * nh * 4), nxt;
    average_top(levels[0].data(), w, h, fourcc, cur.data());
    for (;;) {
        std::vector<uint8_t> enc;
        encode_level(cur.data(), nw, nh, fourcc, enc);
        levels.push_back(std::move(enc));
        if ((int)levels.size() >= want || (nw <= 1 && nh <= 1)) return;
        const int mw = std::max(nw / 2, 1), mh = std::max(nh / 2, 1);
        nxt.resize((size_t)mw * mh * 4);
        average_rgba(cur.data(), nw, nh, nxt.data());
        cur.swap(nxt);
        nw = mw;
        nh = mh;
    }
}

}  // namespace tt
