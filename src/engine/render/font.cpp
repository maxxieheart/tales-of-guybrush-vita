#include "render/font.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>

#include "meta/meta.h"
#include "platform.h"
#include "resource.h"

#if __has_include("render/cyrillic_glyphs.inc")
#include "render/cyrillic_glyphs.inc"
#define TOMI_CYRILLIC 1
#endif

namespace tt {

bool g_fonts_cyrillic = false;
void fonts_use_cyrillic(bool on) { g_fonts_cyrillic = on && fonts_have_cyrillic(); }
#ifdef TOMI_CYRILLIC
bool fonts_have_cyrillic() { return true; }
#else
bool fonts_have_cyrillic() { return false; }
#endif

namespace {

// The font's own baseline and capital height (font units, from the top of its line), measured on
// its "M": the rows of its cell with opaque pixels
bool cap_metrics(const FontData &f, float &base, float &cap) {
    const FontData::Glyph &g = f.glyph('M');
    if (g.page < 0 || (size_t)g.page >= f.pages.size() || f.pages[g.page].levels.empty()) return false;
    const TextureImage &p = f.pages[g.page];
    if (p.format != TextureImage::RGBA8) return false;
    const int x0 = (int)(g.left * p.width), x1 = (int)(g.right * p.width);
    const int y0 = (int)(g.top * p.height), y1 = (int)(g.bottom * p.height);
    int top = -1, bottom = -1;
    for (int y = y0; y < y1 && y < p.height; y++)
        for (int x = x0; x < x1 && x < p.width; x++)
            if (p.levels[0][((size_t)y * p.width + x) * 4 + 3] > 128) {
                if (top < 0) top = y;
                bottom = y;
                break;
            }
    if (top < 0 || y1 <= y0) return false;
    const float unit = g.height / (float)(y1 - y0);   // font units per page pixel
    base = (bottom + 1 - y0) * unit;
    cap = (bottom + 1 - top) * unit;
    return cap > 1;
}

// A flag's colour at (x, y), x 0..3 and y 0..2 (top down): 0 English, 1 French, 2 German, 3 Russian
void flag_color(int which, float x, float y, float rgb[3]) {
    auto set = [&](float r, float g, float b) { rgb[0] = r; rgb[1] = g; rgb[2] = b; };
    const float third = 2.0f / 3.0f;
    switch (which) {
    case 1:   // France: blue, white, red (upright bands)
        if (x < 1) set(0.0f, 0.33f, 0.64f); else if (x < 2) set(1, 1, 1); else set(0.94f, 0.25f, 0.21f);
        return;
    case 2:   // Germany: black, red, gold
        if (y < third) set(0.05f, 0.05f, 0.05f); else if (y < 2 * third) set(0.87f, 0.0f, 0.0f); else set(1.0f, 0.81f, 0.0f);
        return;
    case 3:   // Russia: white, blue, red
        if (y < third) set(1, 1, 1); else if (y < 2 * third) set(0.0f, 0.22f, 0.65f); else set(0.84f, 0.17f, 0.12f);
        return;
    default: {   // the Union Jack (fitted to 3:2): blue; white diagonals with red ones beside their middle; white cross, red cross
        const float blue[3] = {0.0f, 0.14f, 0.49f}, red[3] = {0.78f, 0.06f, 0.18f};
        const float *c = blue;
        const float s1 = (2 * x - 3 * y) / 3.6056f, s2 = (2 * x + 3 * y - 6) / 3.6056f;   // distances to the diagonals
        static const float white[3] = {1, 1, 1};
        if (std::fabs(s1) < 0.2f || std::fabs(s2) < 0.2f) c = white;
        const bool left = x < 1.5f;
        if ((left ? (s1 > 0 && s1 < 0.12f) : (s1 < 0 && s1 > -0.12f)) || (left ? (s2 < 0 && s2 > -0.12f) : (s2 > 0 && s2 < 0.12f))) c = red;
        if (std::fabs(x - 1.5f) < 0.33f || std::fabs(y - 1) < 0.33f) c = white;
        if (std::fabs(x - 1.5f) < 0.2f || std::fabs(y - 1) < 0.2f) c = red;
        set(c[0], c[1], c[2]);
        return;
    }
    }
}

// The flags as glyphs (codes kFlagFirst..): one small page of four cells, each a line high, the flag
// 3:2 round the capitals' middle, about their height, with a thin dark edge so it stands out on any background
void add_flags(FontData &f) {
    float base = 0, cap = 0;
    if (f.height <= 0 || !cap_metrics(f, base, cap)) return;
    const int P = 48;                         // a cell's height in pixels (the font's line)
    const float u = f.height / (float)P;      // font units per pixel
    const float fh = cap * 1.05f / u, fw = fh * 1.5f;            // the flag, in pixels
    const float edge = std::max(1.0f, fh / 24.0f);
    const float mid = (base - cap * 0.5f) / u;                  // the capitals' middle
    const float fy0 = mid - fh * 0.5f, fx0 = edge + 1;
    const int cw = (int)std::ceil(fw + 2 * edge + 2);
    if (fy0 - edge < 0 || fy0 + fh + edge > P) return;
    TextureImage img;
    img.width = cw * kFlagCount;
    img.height = P;
    std::vector<uint8_t> px((size_t)img.width * P * 4, 0);
    const int S = 4;                          // samples per pixel side
    for (int k = 0; k < kFlagCount; k++)
        for (int y = 0; y < P; y++)
            for (int x = 0; x < cw; x++) {
                float acc[3] = {0, 0, 0}, a = 0;
                for (int sy = 0; sy < S; sy++)
                    for (int sx = 0; sx < S; sx++) {
                        const float X = x + (sx + 0.5f) / S - fx0, Y = y + (sy + 0.5f) / S - fy0;
                        float rgb[3], w;
                        if (X >= 0 && X < fw && Y >= 0 && Y < fh) {
                            flag_color(k, X / fw * 3, Y / fh * 2, rgb);
                            w = 1;
                        } else if (X >= -edge && X < fw + edge && Y >= -edge && Y < fh + edge) {
                            rgb[0] = 0.12f; rgb[1] = 0.09f; rgb[2] = 0.06f;
                            w = 0.85f;
                        } else {
                            continue;
                        }
                        for (int q = 0; q < 3; q++) acc[q] += rgb[q] * w;
                        a += w;
                    }
                uint8_t *o = &px[((size_t)y * img.width + (size_t)(k * cw + x)) * 4];
                if (a > 0)
                    for (int q = 0; q < 3; q++) o[q] = (uint8_t)std::lround(std::min(1.0f, acc[q] / a) * 255);
                o[3] = (uint8_t)std::lround(a / (S * S) * 255);
            }
    img.levels.push_back(std::move(px));
    const int page = (int)f.pages.size();
    f.pages.push_back(std::move(img));
    f.flags.assign(2 * kFlagCount, FontData::Glyph());
    for (int k = 0; k < 2 * kFlagCount; k++) {
        FontData::Glyph &g = f.flags[k];
        const int cell = k % kFlagCount;
        g.page = page;
        g.left = cell * cw / (float)(cw * kFlagCount);
        g.right = (cell + 1) * cw / (float)(cw * kFlagCount);
        g.top = 0;
        g.bottom = 1;
        g.width = cw * u;
        g.height = f.height;
        g.image = true;
        g.alpha = k < kFlagCount ? 1.0f : 0.4f;
    }
}

#ifdef TOMI_CYRILLIC
// The atlas (white, its coverage as alpha), decoded once
const TextureImage &cyr_atlas() {
    static TextureImage img = [] {
        TextureImage t;
        t.width = kCyrWidth;
        t.height = kCyrHeight;
        std::vector<uint8_t> px((size_t)kCyrWidth * kCyrHeight * 4, 255);
        size_t o = 0;
        for (size_t i = 0; i + 1 < sizeof kCyrRle && o < (size_t)kCyrWidth * kCyrHeight; i += 2)
            for (int n = 0; n < kCyrRle[i] && o < (size_t)kCyrWidth * kCyrHeight; n++) px[o++ * 4 + 3] = kCyrRle[i + 1];
        t.levels.push_back(std::move(px));
        return t;
    }();
    return img;
}

void add_cyrillic(FontData &f) {
    float base = 0, cap = 0;
    if (f.height <= 0 || !cap_metrics(f, base, cap)) return;
    const float k = cap / (float)kCyrCap;              // font units per atlas pixel
    const float win = f.height / k;                     // the font's line, in atlas pixels
    const int page = (int)f.pages.size();
    f.pages.push_back(cyr_atlas());
    f.cyr.assign(256, FontData::Glyph());
    for (const auto &c : kCyrGlyphs) {
        FontData::Glyph g;
        g.page = page;
        const float top = c.y + kCyrBase - base / k;     // the line's top, so the baselines meet
        g.left = c.x / (float)kCyrWidth;
        g.right = (c.x + c.adv) / (float)kCyrWidth;
        g.top = top / (float)kCyrHeight;
        g.bottom = (top + win) / (float)kCyrHeight;
        g.width = c.adv * k;
        g.height = f.height;
        f.cyr[c.code] = g;
    }
    plat_log(PLAT_LOG_DEBUG, "font %s: Cyrillic letters added (baseline %.1f, capital height %.1f)", f.name.c_str(), base, cap);
}
#endif

}  // namespace

const FontData *load_font(ResourceSystem &res, const std::string &name) {
    static std::map<std::string, std::unique_ptr<FontData>> cache;
    const std::string key = lower(name);
    return shared_cached(cache, key, [&] {
    std::unique_ptr<FontData> f;
    std::vector<uint8_t> buf;
    MetaReader r;
    MetaValue v;
    if (res.load(key, buf) && r.parse(buf.data(), buf.size(), "Font", v)) {
        f = std::make_unique<FontData>();
        f->name = key;
        if (const MetaValue *m = v.member("mHeight")) f->height = (float)m->f;
        if (const MetaValue *m = v.member("mFontScale")) f->font_scale = m->f > 0 ? (float)m->f : 1.0f;
        if (const MetaValue *m = v.member("mbFiltered")) f->filtered = m->i != 0;
        if (const MetaValue *gi = v.member("mGlyphInfo"))
            for (const auto &g : gi->items) {
                FontData::Glyph gl;
                if (const MetaValue *m = g.member("mTexturePage")) gl.page = (int)m->i;
                if (const MetaValue *rc = g.member("mGlyph")) {
                    auto fl = [&](const char *n) { const MetaValue *x = rc->member(n); return x ? (float)x->f : 0.0f; };
                    gl.left = fl("left"); gl.right = fl("right"); gl.top = fl("top"); gl.bottom = fl("bottom");
                }
                if (const MetaValue *m = g.member("mWidth")) gl.width = (float)m->f;
                if (const MetaValue *m = g.member("mHeight")) gl.height = (float)m->f;
                f->glyphs.push_back(gl);
            }
        if (const MetaValue *tp = v.member("mTexturePages"))
            for (const auto &p : tp->items) {
                TextureImage img;
                if (!decode_texture(p, key + " page", img, false)) img = TextureImage();
                f->pages.push_back(std::move(img));
            }
#ifdef TOMI_CYRILLIC
        add_cyrillic(*f);
#endif
        add_flags(*f);
        plat_log(PLAT_LOG_DEBUG, "font %s: height %.1f scale %.2f, %zu glyphs, %zu pages", key.c_str(), f->height,
                 f->font_scale, f->glyphs.size(), f->pages.size());
    } else {
        plat_log(PLAT_LOG_WARN, "font %s: cannot read", key.c_str());
    }
    return f;
    });
}

}  // namespace tt
