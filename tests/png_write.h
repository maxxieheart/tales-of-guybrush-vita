// write_png: an RGBA picture (top row first) as a PNG file (zlib only). Shared by render_shot and
// play.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <zlib.h>

inline bool write_png(const char *path, int w, int h, const uint8_t *rgba) {
    std::vector<uint8_t> raw;
    raw.reserve((size_t)(w * 4 + 1) * h);
    for (int y = 0; y < h; y++) {
        raw.push_back(0);
        raw.insert(raw.end(), rgba + (size_t)y * w * 4, rgba + (size_t)(y + 1) * w * 4);
    }
    uLongf zn = compressBound((uLong)raw.size());
    std::vector<uint8_t> z(zn);
    if (compress2(z.data(), &zn, raw.data(), (uLong)raw.size(), 6) != Z_OK) return false;
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    auto be32 = [](uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16 & 255; p[2] = v >> 8 & 255; p[3] = v & 255; };
    auto chunk = [&](const char *type, const uint8_t *data, size_t n) {
        uint8_t hdr[8];
        be32(hdr, (uint32_t)n);
        memcpy(hdr + 4, type, 4);
        fwrite(hdr, 1, 8, f);
        if (n) fwrite(data, 1, n, f);
        uLong c = crc32(0, hdr + 4, 4);
        if (n) c = crc32(c, data, (uInt)n);
        uint8_t cb[4];
        be32(cb, (uint32_t)c);
        fwrite(cb, 1, 4, f);
    };
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    uint8_t ihdr[13];
    be32(ihdr, (uint32_t)w);
    be32(ihdr + 4, (uint32_t)h);
    ihdr[8] = 8; ihdr[9] = 6; ihdr[10] = ihdr[11] = ihdr[12] = 0;
    chunk("IHDR", ihdr, 13);
    chunk("IDAT", z.data(), zn);
    chunk("IEND", nullptr, 0);
    fclose(f);
    return true;
}
