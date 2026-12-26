// Telltale's Blowfish for .lenc scripts: see lenc.h.
#include "lenc.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

#include "platform.h"

namespace tt {
namespace lenc {
namespace {

uint32_t P[18], S[4][256];
bool g_ready;

inline uint32_t F(uint32_t x) {
    return ((S[0][x >> 24] + S[1][(x >> 16) & 255]) ^ S[2][(x >> 8) & 255]) + S[3][x & 255];
}

// Blowfish's 16 rounds; `order` says which of the 18 key words each step takes
void run_block(uint32_t &l, uint32_t &r, const uint8_t (&order)[18]) {
    for (int i = 0; i < 16; i++) {
        l ^= P[order[i]];
        r ^= F(l);
        std::swap(l, r);
    }
    std::swap(l, r);
    r ^= P[order[16]];
    l ^= P[order[17]];
}

void encrypt_block(uint32_t &l, uint32_t &r) {      // standard (used by the key schedule)
    static const uint8_t order[18] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17};
    run_block(l, r, order);
}

// Standard decryption takes the key words from the last to the first. The game's files need
// the last five in another order: 2, 1, 4, 3, 0.
void decrypt_block(uint32_t &l, uint32_t &r) {
    static const uint8_t order[18] = {17, 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 2, 1, 4, 3, 0};
    run_block(l, r, order);
}

uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
void wr32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

}  // namespace

bool init_from_exe(const char *exe_path, std::string *err) {
    g_ready = false;
    FILE *f = fopen(exe_path, "rb");
    if (!f) { *err = std::string("cannot open ") + exe_path; return false; }
    std::vector<uint8_t> d;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    d.resize(n > 0 ? n : 0);
    size_t got = d.empty() ? 0 : fread(d.data(), 1, d.size(), f);
    fclose(f);
    if (got != d.size() || d.size() < 0x400 || d[0] != 'M' || d[1] != 'Z') { *err = "not a PE file"; return false; }
    // Blowfish's own tables, the same in every program that uses it: the S-boxes, the P array right behind them. The key
    // stands 0xb8 before (chapter 1's exe: S 0x8468c8, key 0x846810; chapter 2's: 0x8478b0, 0x8477f8)
    static const uint8_t sbox[16] = {0xa6, 0x0b, 0x31, 0xd1, 0xac, 0xb5, 0xdf, 0x98, 0xdb, 0x72, 0xfd, 0x2f, 0xb7, 0xdf, 0x1a, 0xd0};
    const auto at = std::search(d.begin(), d.end(), sbox, sbox + 16);
    const size_t ps = (size_t)(at - d.begin()), pp = ps + 4096, pk = ps - 0xb8;
    if (ps < 0xb8 || pp + 72 > d.size() || rd32(&d[pp]) != 0x243f6a88) {
        *err = "not one of the game's exes (2011 builds)";
        return false;
    }
    std::vector<uint8_t> key;
    for (size_t i = pk; i < ps && d[i]; i++) key.push_back(d[i]);
    if (key.size() != 55) { *err = "unexpected key length"; return false; }
    for (int i = 0; i < 18; i++) P[i] = rd32(&d[pp + 4 * i]);
    for (int b = 0; b < 4; b++)
        for (int i = 0; i < 256; i++) S[b][i] = rd32(&d[ps + 4 * (256 * b + i)]);
    // key schedule (0x5ad350): standard
    size_t j = 0;
    for (int i = 0; i < 18; i++) {
        uint32_t w = 0;
        for (int k = 0; k < 4; k++) w = w << 8 | key[j++ % key.size()];
        P[i] ^= w;
    }
    uint32_t l = 0, r = 0;
    for (int i = 0; i < 18; i += 2) { encrypt_block(l, r); P[i] = l; P[i + 1] = r; }
    for (int b = 0; b < 4; b++)
        for (int i = 0; i < 256; i += 2) { encrypt_block(l, r); S[b][i] = l; S[b][i + 1] = r; }
    g_ready = true;
    return true;
}

int init_from_data(std::string *err) {
    static int chapter;
    if (g_ready && chapter) return chapter;
    for (int n = 1; n <= 5; n++)
        for (const char *dir : {"/", "/../"}) {
            const std::string exe = plat_data_root() + (dir + ("MonkeyIsland10" + std::to_string(n) + ".exe"));
            FILE *f = fopen(exe.c_str(), "rb");
            if (!f) continue;
            fclose(f);
            if (init_from_exe(exe.c_str(), err)) return chapter = n;
        }
    return 0;
}

bool ready() { return g_ready; }

void decrypt(uint8_t *data, size_t size) {
    for (size_t i = 0; i + 8 <= size; i += 8) {
        uint32_t a = rd32(data + i), b = rd32(data + i + 4);
        decrypt_block(a, b);
        wr32(data + i, a);
        wr32(data + i + 4, b);
    }
}

}  // namespace lenc
}  // namespace tt
