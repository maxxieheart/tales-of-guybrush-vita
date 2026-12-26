#include "loading_screen.h"

#include <vector>

extern "C" {
#include "gfx_gl.h"
}
#include "platform.h"
#include "render/texture.h"
#include "resource.h"

namespace tt {

void LoadingScreen::show(const std::string &texture) {
    std::string name = lower(texture);
    if (name.size() < 6 || name.compare(name.size() - 6, 6, ".d3dtx") != 0) name += ".d3dtx";
    auto it = tex_.find(name);
    if (it == tex_.end()) {
        Picture p;
        TextureImage img;
        std::vector<uint8_t> rgba;
        // (the Vita: compressed, as the file has it, 0.5 MB. Unpacked, the ring's three took 12 of the 58 MB of video memory just while
        // a location's pictures came, some of which had to go into the slower main memory, and 0.2 s each every time)
        static const bool plain = getenv("TOMI_LOADING_PLAIN") != nullptr;
        if (load_texture(res_, name, img, !plain && gfx_gl_has_pvrtc() != 0)) {
            const int dxt = img.format == TextureImage::DXT1 ? 1 : img.format == TextureImage::DXT3 ? 3 : img.format == TextureImage::DXT5 ? 5 : 0;
            if (dxt && !img.levels.empty()) {
                const uint8_t *level = img.levels[0].data();
                const int size = (int)img.levels[0].size();
                p.id = gfx_gl_texture_dxt(img.width, img.height, dxt, 1, &level, &size);
                p.small = p.id != 0;
            }
            if (!p.id && texture_level_rgba(img, 0, rgba)) p.id = gfx_gl_texture_rgba(img.width, img.height, rgba.data());
        }
        if (!p.id) plat_log(PLAT_LOG_WARN, "loading screen: no picture %s", name.c_str());
        else plat_log(PLAT_LOG_INFO, "loading screen: %s", name.c_str());
        it = tex_.emplace(name, p).first;
    }
    plat_video_sync();   // (the Vita: no frame of ours still drawing)
    int w = 0, h = 0;
    plat_video_drawable_size(&w, &h);
    gfx_gl_begin_frame(w, h, 0, 0, 0);
    if (it->second.id) {
        gfx_gl_set_2d(w, h, w, h);
        const float fw = (float)w, fh = (float)h;
        GfxVertex2D v[4] = {{0, 0, 0, 0, {255, 255, 255, 255}}, {fw, 0, 1, 0, {255, 255, 255, 255}},
                            {0, fh, 0, 1, {255, 255, 255, 255}}, {fw, fh, 1, 1, {255, 255, 255, 255}}};
        gfx_gl_draw_quad(it->second.id, v);
    }
    plat_video_present();
}

static const char *const kRing[3] = {"ui_loading_1", "ui_loading_2", "ui_loading_3"};

void LoadingScreen::spin() {
    const unsigned long long now = plat_ticks_us();
    if (last_us_ && now - last_us_ < 100000) return;
    last_us_ = now;
    show(kRing[next_]);
    next_ = (next_ + 1) % 3;
}

void LoadingScreen::again() { show(kRing[(next_ + 2) % 3]); }

void LoadingScreen::show_progress(float done) {
    if (!white_) {   // (16 x 16: vitaGL is not given textures under 16 pixels a side)
        std::vector<uint8_t> px(16 * 16 * 4, 255);
        white_ = gfx_gl_texture_rgba(16, 16, px.data());
        if (!white_) return;
    }
    done = done < 0 ? 0 : done > 1 ? 1 : done;
    plat_video_sync();
    int w = 0, h = 0;
    plat_video_drawable_size(&w, &h);
    gfx_gl_begin_frame(w, h, 0, 0, 0);
    gfx_gl_set_2d(w, h, w, h);
    auto rect = [&](float x, float y, float rw, float rh, uint8_t c) {
        GfxVertex2D v[4] = {{x, y, 0, 0, {c, c, c, 255}}, {x + rw, y, 1, 0, {c, c, c, 255}},
                            {x, y + rh, 0, 1, {c, c, c, 255}}, {x + rw, y + rh, 1, 1, {c, c, c, 255}}};
        gfx_gl_draw_quad(white_, v);
    };
    const float bw = w * 0.5f, bh = h * 0.03f, x0 = (w - bw) / 2, y0 = h * 0.6f, b = 3;
    rect(x0 - b, y0 - b, bw + 2 * b, bh + 2 * b, 110);   // the frame
    rect(x0, y0, bw, bh, 0);
    rect(x0, y0, bw * done, bh, 225);                    // how far
    plat_video_present();
}

void LoadingScreen::release() {
    for (auto it = tex_.begin(); it != tex_.end();) {
        if (it->second.small && it->first.rfind("ui_loading_", 0) == 0) { ++it; continue; }
        if (it->second.id) gfx_gl_texture_free(it->second.id);
        it = tex_.erase(it);
    }
    if (white_) { gfx_gl_texture_free(white_); white_ = 0; }
}

}  // namespace tt
