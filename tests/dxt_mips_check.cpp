// render/dxt_mips.h against the plain way it replaces (decode, average, compress: texture.cpp with
// TOMI_SLOW_MIPS), on made-up pictures of every kind; prints the first difference. With a file of
// real level 0s (int w, h, fourcc, bytes; the bytes ...) those too.
//   dxt_mips_check [pictures.bin]
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "render/dxt_mips.h"

namespace tt { void dxt_mips_plain(int w, int h, int fourcc, int want, std::vector<std::vector<uint8_t>> &levels); }

static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

static long bad = 0, pics = 0;
static double t_fast = 0, t_plain = 0;

static void one(int w, int h, int cc, const std::vector<uint8_t> &top) {
    std::vector<std::vector<uint8_t>> a{top}, b{top};
    double t = now();
    tt::dxt_mips_fast(w, h, cc, 32, a);
    t_fast += now() - t;
    t = now();
    tt::dxt_mips_plain(w, h, cc, 32, b);
    t_plain += now() - t;
    pics++;
    if (a.size() != b.size()) { if (!bad++) printf("%dx%d DXT%d: %zu levels, plain %zu\n", w, h, cc, a.size(), b.size()); return; }
    for (size_t l = 0; l < a.size(); l++)
        if (a[l] != b[l]) {
            if (bad++) return;
            size_t k = 0;
            while (k < a[l].size() && k < b[l].size() && a[l][k] == b[l][k]) k++;
            printf("%dx%d DXT%d: level %zu differs at byte %zu of %zu / %zu\n", w, h, cc, l, k, a[l].size(), b[l].size());
            return;
        }
}

int main(int argc, char **argv) {
    uint32_t s = 12345;
    auto rnd = [&] { s = s * 1664525u + 1013904223u; return s >> 24; };
    const int sizes[][2] = {{4, 4}, {8, 8}, {16, 16}, {32, 64}, {64, 4}, {4, 128}, {128, 32}, {12, 20}, {256, 256}};
    for (int round = 0; round < 40; round++)
        for (const auto &wh : sizes)
            for (int cc : {1, 3, 5}) {
                std::vector<uint8_t> top((size_t)(wh[0] / 4) * (wh[1] / 4) * (cc == 1 ? 8 : 16));
                const int kind = round % 4;   // noise; smooth; few colours; near equal ends
                for (size_t i = 0; i < top.size(); i++)
                    top[i] = (uint8_t)(kind == 0 ? rnd() : kind == 1 ? (i * 7 + rnd() % 9) : kind == 2 ? (rnd() & 0x81) : 0x40 + rnd() % 3);
                one(wh[0], wh[1], cc, top);
            }
    printf("made-up: %ld pictures, %ld different\n", pics, bad);
    if (argc > 1) {
        t_fast = t_plain = 0;
        pics = 0;
        FILE *f = fopen(argv[1], "rb");
        int h[4];
        const long limit = argc > 2 ? atol(argv[2]) : 1L << 30;
        while (f && pics < limit && fread(h, 4, 4, f) == 4) {
            std::vector<uint8_t> top((size_t)h[3]);
            if (fread(top.data(), 1, top.size(), f) != top.size()) break;
            one(h[0], h[1], h[2], top);
        }
        printf("real: %ld pictures, %ld different; fast %.2f s, plain %.2f s (%.1f x)\n", pics, bad, t_fast, t_plain, t_plain / t_fast);
    }
    return bad != 0;
}
