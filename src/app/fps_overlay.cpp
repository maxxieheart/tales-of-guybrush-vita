#include "fps_overlay.h"

#include <cstdio>

extern "C" {
#include "gfx_gl.h"
#include "gl_api.h"
}

namespace {

// 3 x 5 digits, one row per 3 bits (top row first, bit 2 = left column)
const uint8_t kDigits[10][5] = {
    {7, 5, 5, 5, 7}, {2, 6, 2, 2, 7}, {7, 1, 7, 4, 7}, {7, 1, 7, 1, 7}, {5, 5, 7, 1, 1},
    {7, 4, 7, 1, 7}, {7, 4, 7, 5, 7}, {7, 1, 1, 1, 1}, {7, 5, 7, 5, 7}, {7, 5, 7, 1, 7},
};

void box(float x, float y, float w, float h, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    GfxVertex2D v[4] = {
        {x, y, 0, 0, {r, g, b, a}}, {x + w, y, 0, 0, {r, g, b, a}},
        {x, y + h, 0, 0, {r, g, b, a}}, {x + w, y + h, 0, 0, {r, g, b, a}},
    };
    gfx_gl_draw_quad(0, v);
}

// a number (digits and one optional decimal point) at x, y; px = size of one font pixel
void number(const char *s, float x, float y, float px, const uint8_t rgb[3]) {
    for (; *s; s++) {
        if (*s == '.') {
            box(x, y + 4 * px, px, px, rgb[0], rgb[1], rgb[2], 255);
            x += 2 * px;
            continue;
        }
        if (*s < '0' || *s > '9') { x += 4 * px; continue; }
        const uint8_t *d = kDigits[*s - '0'];
        for (int r = 0; r < 5; r++)
            for (int c = 0; c < 3; c++)
                if (d[r] & (4 >> c)) box(x + c * px, y + r * px, px, px, rgb[0], rgb[1], rgb[2], 255);
        x += 4 * px;
    }
}

}  // namespace

bool FpsOverlay::frame(uint64_t now_us, uint64_t update_us, uint64_t draw_us) {
    if (!start_) start_ = now_us;
    frames_++;
    upd_sum_ += update_us;
    draw_sum_ += draw_us;
    if (now_us - start_ < 1000000) return false;
    float secs = (float)(now_us - start_) / 1e6f;
    fps_ = (int)(frames_ / secs + 0.5f);
    upd_ms_ = (float)upd_sum_ / frames_ / 1000.0f;
    draw_ms_ = (float)draw_sum_ / frames_ / 1000.0f;
    start_ = now_us;
    frames_ = 0;
    upd_sum_ = draw_sum_ = 0;
    return true;
}

void FpsOverlay::draw(int fb_w, int fb_h) const {
    // in the back buffer's own pixels (no letterbox), top left
    gfx_gl_set_2d(fb_w, fb_h, fb_w, fb_h);
    float px = fb_h >= 700 ? 4.0f : 3.0f;
    box(4, 4, 18 * px, 20 * px, 0, 0, 0, 160);
    char a[16], b[16], c[16];
    snprintf(a, sizeof a, "%d", fps_);
    snprintf(b, sizeof b, "%.1f", upd_ms_);
    snprintf(c, sizeof c, "%.1f", draw_ms_);
    static const uint8_t green[3] = {80, 255, 80}, yellow[3] = {255, 230, 60}, cyan[3] = {80, 220, 255};
    number(a, 4 + px, 4 + px, px, green);
    number(b, 4 + px, 4 + 7 * px, px, yellow);
    number(c, 4 + px, 4 + 13 * px, px, cyan);
}
