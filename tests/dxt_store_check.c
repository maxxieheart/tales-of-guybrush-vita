/* dxt_store_check.c - src/platform/dxt_store.h against the plain definition of the Vita's order: every shape from
 * 4 x 4 to 2048 x 2048, with all its levels.   gcc -O2 -Isrc/platform tests/dxt_store_check.c -o check && ./check */
#include <stdio.h>
#include <stdlib.h>

#include "dxt_store.h"

/* where the block in column x, row y of a bw x bh picture lies: squares of the shorter side along the longer one;
 * inside a square the bits of the row and of the column by turns */
static size_t place(uint32_t x, uint32_t y, uint32_t bw, uint32_t bh)
{
    const uint32_t side = bw < bh ? bw : bh;
    size_t in = 0;
    for (int b = 0; b < 16; b++) in |= (size_t)((y % side) >> b & 1) << (2 * b) | (size_t)((x % side) >> b & 1) << (2 * b + 1);
    return in + (size_t)(x / side + y / side) * side * side;
}

int main(void)
{
    int shapes = 0, bad = 0;
    srand(1);
    for (int dxt = 1; dxt <= 5; dxt += 2)
        for (int w = 4; w <= 2048; w *= 2)
            for (int h = 4; h <= 2048; h *= 2) {
                const size_t bs = dxt == 1 ? 8 : 16;
                const uint8_t *levels[16];
                uint8_t *own[16];
                int n = 0;
                for (int lw = w, lh = h;; lw = lw > 1 ? lw / 2 : 1, lh = lh > 1 ? lh / 2 : 1) {
                    const size_t size = dxt_level_size(lw, lh, dxt);
                    own[n] = (uint8_t *)malloc(size);
                    for (size_t i = 0; i < size; i++) own[n][i] = (uint8_t)(rand() >> 7);
                    levels[n] = own[n];
                    n++;
                    if (lw == 1 && lh == 1) break;
                }
                const size_t all = dxt_chain_size(w, h, dxt, n);
                uint8_t *got = (uint8_t *)malloc(all + 64);
                memset(got, 0xa5, all + 64);
                dxt_store(got, w, h, dxt, n, levels);
                int ok = dxt_store_fits(w, h);
                const uint8_t *at = got;
                for (int m = 0; m < n; m++) {
                    const uint32_t lw = w >> m ? w >> m : 1, lh = h >> m ? h >> m : 1, bw = (lw + 3) / 4, bh = (lh + 3) / 4;
                    for (uint32_t y = 0; y < bh; y++)
                        for (uint32_t x = 0; x < bw; x++)
                            if (memcmp(at + place(x, y, bw, bh) * bs, levels[m] + ((size_t)y * bw + x) * bs, bs)) ok = 0;
                    at += dxt_level_size((int)lw, (int)lh, dxt);
                }
                for (int i = 0; i < 64; i++) if (got[all + (size_t)i] != 0xa5) ok = 0;   /* nothing written behind it */
                if ((size_t)(at - got) != all) ok = 0;
                if (!ok) { bad++; printf("DXT%d %d x %d: wrong\n", dxt, w, h); }
                shapes++;
                free(got);
                for (int m = 0; m < n; m++) free(own[m]);
            }
    printf("%d shapes, %d wrong\n", shapes, bad);
    return bad != 0;
}
