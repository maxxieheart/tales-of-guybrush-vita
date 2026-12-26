#include "episodes.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

extern "C" {
#include "gfx_gl.h"
}
#include "platform.h"
#include "render/texture.h"
#include "resource.h"

namespace tt {

std::vector<Episode> find_episodes(const std::string &data, const std::string &saves) {
    std::vector<Episode> out;
    for (int n = 1; n <= 5; n++) {
        Episode e;
        e.number = n;
        e.data = n == 1 ? data : data + std::to_string(n);
        e.saves = n == 1 ? saves : saves + std::to_string(n);
        e.exe = "MonkeyIsland10" + std::to_string(n) + ".exe";
        if (FILE *f = fopen((e.data + "/" + e.exe).c_str(), "rb")) {
            fclose(f);
            out.push_back(e);
        }
    }
    return out;
}

namespace {

struct Picture { unsigned id = 0; int w = 0, h = 0; };

// (compressed, as the file has it, where the platform can: the frame is 1024 x 1024)
Picture picture(ResourceSystem &res, const char *name) {
    Picture p;
    TextureImage img;
    if (!load_texture(res, name, img, gfx_gl_has_pvrtc() != 0) || img.levels.empty()) {
        plat_log(PLAT_LOG_WARN, "chapters: no picture %s", name);
        return p;
    }
    p.w = img.width;
    p.h = img.height;
    const int dxt = img.format == TextureImage::DXT1 ? 1 : img.format == TextureImage::DXT3 ? 3 : img.format == TextureImage::DXT5 ? 5 : 0;
    if (dxt) {
        const uint8_t *level = img.levels[0].data();
        const int size = (int)img.levels[0].size();
        p.id = gfx_gl_texture_dxt(img.width, img.height, dxt, 1, &level, &size);
    }
    std::vector<uint8_t> rgba;
    if (!p.id && texture_level_rgba(img, 0, rgba)) p.id = gfx_gl_texture_rgba(img.width, img.height, rgba.data());
    return p;
}

// the archive with a chapter's pictures (4_MonkeyIsland10<n>_pc_tx.ttarch)
std::string picture_archive(const Episode &e) {
    plat_set_data_root(e.data.c_str());
    std::string name;
    plat_data_list([](const char *n, void *u) {
        const std::string l = lower(n);
        if (l.size() > 13 && l.compare(l.size() - 13, 13, "_pc_tx.ttarch") == 0) *static_cast<std::string *>(u) = n;
    }, &name);
    return name;
}

// (w < 0: mirrored)
void quad(const Picture &p, float cx, float cy, float w, float h, float r, float g, float b, float a = 1) {
    if (!p.id || a <= 0) return;
    auto c = [](float v) { return (uint8_t)(v < 0 ? 0 : v > 1 ? 255 : v * 255 + 0.5f); };
    const uint8_t R = c(r), G = c(g), B = c(b), A = c(a);
    const float x0 = cx - w / 2, x1 = cx + w / 2, y0 = cy - h / 2, y1 = cy + h / 2;
    GfxVertex2D v[4] = {{x0, y0, 0, 0, {R, G, B, A}}, {x1, y0, 1, 0, {R, G, B, A}}, {x0, y1, 0, 1, {R, G, B, A}}, {x1, y1, 1, 1, {R, G, B, A}}};
    gfx_gl_draw_quad(p.id, v);
}

}  // namespace

int choose_episode(const std::vector<Episode> &all, int first) {
    if (all.empty()) return -1;
    int sel = std::min(std::max(first, 0), (int)all.size() - 1);
    // what they share comes from the first archive that has it, the titles each from its own chapter's
    Picture trees, frame, logo, arrow;
    std::vector<Picture> title(all.size());
    for (size_t i = 0; i < all.size(); i++) {
        const std::string arc = picture_archive(all[i]);
        auto res = std::make_unique<ResourceSystem>();
        if (arc.empty() || !res->mount(arc)) {
            plat_log(PLAT_LOG_WARN, "chapters: no pictures of chapter %d in %s", all[i].number, all[i].data.c_str());
            continue;
        }
        title[i] = picture(*res, ("ui_chapterscreen_title10" + std::to_string(all[i].number) + ".d3dtx").c_str());
        if (!trees.id) trees = picture(*res, "ui_menu_bgtrees1.d3dtx");
        if (!frame.id) frame = picture(*res, "ui_menu_content_background.d3dtx");
        if (!logo.id) logo = picture(*res, "ui_titlecards_monkeylogo.d3dtx");
        if (!arrow.id) arrow = picture(*res, "ui_menu_arrow.d3dtx");
    }

    float at = (float)sel, dark = 1;          // which one is in the middle; how dark the picture is (it fades in and out)
    int chosen = -1, stick = 0, shown = 0;
    bool done = false, quit = false, touched = false;
    float down_x = 0, clock = 0;
    static const char *auto_choice = getenv("TOMI_CHAPTER_KEYS");   // tests: "RRX" - one of these every 20 pictures
    uint64_t last = plat_ticks_us();
    while (!quit && !(done && dark >= 1)) {
        int w = 0, h = 0;
        plat_video_drawable_size(&w, &h);
        if (w < 1) w = 1;
        if (h < 1) h = 1;
        // (drawn in a picture of 960 x 544, whatever the window has)
        const float W = 960, H = 544, step = 430;
        int move = 0;
        bool start = false;
        PlatEvent ev[32];
        const int n = plat_poll_events(ev, 32);
        for (int i = 0; i < n; i++) {
            const PlatEvent &e = ev[i];
            if (e.type == PLAT_EV_QUIT) quit = true;
            if (e.type == PLAT_EV_KEY_DOWN) {
                if (e.key == 37 || e.key == 67) move = -1;                     // left, L
                else if (e.key == 39 || e.key == 16) move = 1;                 // right, R
                else if (e.key == 13 || e.key == 32) start = true;             // CROSS
#ifdef __vita__
                else if (e.key == 27) start = true;                            // START
#else
                else if (e.key == 27) quit = true;
#endif
            }
#ifdef __vita__
            if (e.type == PLAT_EV_DOWN && e.button == 1) quit = true;          // CIRCLE: leaves the program
#endif
            // (a finger: a tap in the middle starts, one at a side goes there, drawn across the screen it turns them)
            if (e.type == PLAT_EV_DOWN && e.button == 0) { touched = true; down_x = e.x * W; }
            if (e.type == PLAT_EV_UP && e.button == 0 && touched) {
                touched = false;
                const float x = e.x * W, dx = x - down_x;
                if (std::fabs(dx) > 70) move = dx < 0 ? 1 : -1;
                else if (std::fabs(x - W / 2) < 215) start = true;
                else move = x < W / 2 ? -1 : 1;
            }
        }
        PlatPad pad;
        memset(&pad, 0, sizeof pad);
        plat_poll_pad(&pad);
        const int push = pad.axis[0] < -0.6f ? -1 : pad.axis[0] > 0.6f ? 1 : 0;
        if (push && push != stick) move = push;
        stick = push;
        if (auto_choice && *auto_choice && ++shown % 20 == 0) {
            const char k = *auto_choice++;
            if (k == 'L') move = -1;
            if (k == 'R') move = 1;
            if (k == 'X') start = true;
            if (k == 'Q') quit = true;
        }
        if (!done && move) sel = std::min(std::max(sel + move, 0), (int)all.size() - 1);
        if (!done && start) { done = true; chosen = sel; }

        const uint64_t now = plat_ticks_us();
        const float dt = std::min(0.05f, (float)(now - last) * 1e-6f);
        last = now;
        clock += dt;
        at += ((float)sel - at) * (1 - std::exp(-12 * dt));
        dark = done ? std::min(1.0f, dark + dt * 4) : std::max(0.0f, dark - dt * 4);
        const float light = 1 - dark;

        plat_video_sync();   // (the Vita: no frame of ours still drawing)
        gfx_gl_begin_frame(w, h, 0, 0, 0);
        gfx_gl_set_2d(w, h, (int)W, (int)H);
        // the jungle behind, moving a little less than the frames
        const float shift = (at - (float)(all.size() - 1) / 2) * -40;
        quad(trees, W / 2 + shift, H / 2 - 30, 1140, 760, 0.5f * light, 0.6f * light, 0.6f * light);
        // the far ones first, the one in the middle last
        std::vector<int> order;
        for (int i = 0; i < (int)all.size(); i++) order.push_back(i);
        std::sort(order.begin(), order.end(), [&](int a, int b) { return std::fabs((float)a - at) > std::fabs((float)b - at); });
        for (int i : order) {
            const float d = (float)i - at, near = std::max(0.0f, 1 - std::fabs(d));
            const float s = 0.74f + 0.26f * near, lit = (0.34f + 0.66f * near) * light;
            const float cx = W / 2 + d * step, cy = H / 2 + 6, fw = 452 * s, fh = 524 * s;
            quad(frame, cx, cy, fw, fh, lit, lit, lit);
            const float ink = lit * 0.16f;
            quad(logo, cx, cy - 0.055f * fh, fw * 0.60f, fh * 0.32f, ink, ink * 0.65f, ink * 0.35f);
            quad(title[(size_t)i], cx - 0.01f * fw, cy + 0.205f * fh, fw * 0.52f, fh * 0.225f, ink, ink * 0.65f, ink * 0.35f);
        }
        // there is another one that way
        const float nudge = 5 * std::sin(clock * 4);
        if (sel > 0) quad(arrow, 36 - nudge, H / 2, 46, 46, 1.0f * light, 0.92f * light, 0.7f * light);
        if (sel + 1 < (int)all.size()) quad(arrow, W - 36 + nudge, H / 2, -46, 46, 1.0f * light, 0.92f * light, 0.7f * light);
        plat_video_present();
    }
    plat_video_sync();
    for (Picture *p : {&trees, &frame, &logo, &arrow}) if (p->id) gfx_gl_texture_free(p->id);
    for (Picture &p : title) if (p.id) gfx_gl_texture_free(p.id);
    if (quit) return -1;
    plat_log(PLAT_LOG_INFO, "chapter %d chosen (of %zu)", all[(size_t)chosen].number, all.size());
    return chosen;
}

}  // namespace tt
