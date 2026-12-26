/* dxt_store.h - a DXT picture's blocks in the order the Vita's graphics chip reads them.
 *
 * In the file, and for OpenGL, the 4 x 4 blocks lie row by row. The chip wants them "swizzled": two blocks one below the
 * other, then the two to their right, then the same again with these four as one, and so on - the bits of the block's
 * row and column by turns, the row's first. A picture that is not square is a run of such squares along its longer side.
 * The levels follow each other without a gap.
 *
 * vitaGL has the graphics chip do this, level by level. That went wrong without a word (the wiki, Porting-to-the-PS-Vita 7.4) and takes three
 * copies; the processor does it in one, straight into the picture's memory (gfx_gl.c gfx_gl_texture_dxt). dst is written
 * from front to back: it is memory the processor does not cache. Checked by tests/dxt_store_check.c. */
#ifndef DXT_STORE_H
#define DXT_STORE_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

/* sides that are powers of two and at least one block (the only ones dxt_store takes) */
static inline int dxt_store_fits(int w, int h) { return w >= 4 && h >= 4 && !(w & (w - 1)) && !(h & (h - 1)); }

static inline size_t dxt_level_size(int w, int h, int dxt) { return (size_t)((w + 3) / 4) * (size_t)((h + 3) / 4) * (dxt == 1 ? 8 : 16); }

static inline size_t dxt_chain_size(int w, int h, int dxt, int nlevels)
{
    size_t n = 0;
    for (int m = 0; m < nlevels; m++) {
        n += dxt_level_size(w, h, dxt);
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
    return n;
}

/* every second bit of v, pushed together */
static inline uint32_t dxt_even_bits(uint32_t v)
{
    v &= 0x55555555;
    v = (v | (v >> 1)) & 0x33333333;
    v = (v | (v >> 2)) & 0x0f0f0f0f;
    v = (v | (v >> 4)) & 0x00ff00ff;
    return (v | (v >> 8)) & 0x0000ffff;
}

/* two blocks into dst, one after the other: 16 bytes at a time where the processor can (uncached memory likes that) */
#ifdef __ARM_NEON
#define DXT_PUT2_8(d, a, b) vst1q_u8((d), vcombine_u8(vld1_u8(a), vld1_u8(b)))
#define DXT_PUT2_16(d, a, b) do { vst1q_u8((d), vld1q_u8(a)); vst1q_u8((d) + 16, vld1q_u8(b)); } while (0)
#else
#define DXT_PUT2_8(d, a, b) do { memcpy((d), (a), 8); memcpy((d) + 8, (b), 8); } while (0)
#define DXT_PUT2_16(d, a, b) do { memcpy((d), (a), 16); memcpy((d) + 16, (b), 16); } while (0)
#endif

/* one level of bw x bh blocks (powers of two) of N bytes */
#define DXT_STORE_LEVEL(NAME, N)                                                                                        \
static void NAME(uint8_t *dst, const uint8_t *src, uint32_t bw, uint32_t bh)                                            \
{                                                                                                                       \
    const uint32_t side = bw < bh ? bw : bh, squares = (bw < bh ? bh : bw) / side;                                      \
    const size_t row = (size_t)bw * (N);                                                                                \
    for (uint32_t s = 0; s < squares; s++) {                                                                            \
        const uint8_t *sq = src + (bw > bh ? (size_t)s * side * (N) : (size_t)s * side * row);                          \
        if (side < 4) {                                                                                                 \
            for (uint32_t d = 0; d < side * side; d++, dst += (N))                                                      \
                memcpy(dst, sq + dxt_even_bits(d) * row + (size_t)dxt_even_bits(d >> 1) * (N), (N));                    \
            continue;                                                                                                   \
        }                                                                                                               \
        for (uint32_t t = 0; t < side * side / 16; t++) {      /* 4 x 4 blocks at a time */                             \
            const uint8_t *a = sq + (size_t)dxt_even_bits(t) * 4 * row + (size_t)dxt_even_bits(t >> 1) * 4 * (N);       \
            const uint8_t *b = a + row, *c = b + row, *e = c + row;                                                     \
            for (int half = 0; half < 2; half++, a += 2 * (N), b += 2 * (N), c += 2 * (N), e += 2 * (N), dst += 8 * (N)) { \
                DXT_PUT2_##N(dst, a, b);                                                                                \
                DXT_PUT2_##N(dst + 2 * (N), a + (N), b + (N));                                                          \
                DXT_PUT2_##N(dst + 4 * (N), c, e);                                                                      \
                DXT_PUT2_##N(dst + 6 * (N), c + (N), e + (N));                                                          \
            }                                                                                                           \
        }                                                                                                               \
    }                                                                                                                   \
}
DXT_STORE_LEVEL(dxt_store_level8, 8)
DXT_STORE_LEVEL(dxt_store_level16, 16)
#undef DXT_STORE_LEVEL
#undef DXT_PUT2_8
#undef DXT_PUT2_16

/* the picture's levels (row by row, as in the file) into dst: dxt_chain_size bytes. dxt: 1, 3 or 5 */
static inline void dxt_store(uint8_t *dst, int w, int h, int dxt, int nlevels, const uint8_t *const *levels)
{
    for (int m = 0; m < nlevels; m++) {
        const uint32_t bw = (uint32_t)(w + 3) / 4, bh = (uint32_t)(h + 3) / 4;
        if (dxt == 1) dxt_store_level8(dst, levels[m], bw, bh);
        else dxt_store_level16(dst, levels[m], bw, bh);
        dst += dxt_level_size(w, h, dxt);
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
}

#endif
