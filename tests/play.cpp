// Plays the game in a window on the PC: the scripts, the renderer every frame, the game's sound,
// and the mouse / wheel / keyboard feeding the game's input maps (src/engine/input).
//   play <data root> <archive>... [-x frame:lua]... [-i frame:code:type:x:y]... [--size WxH]
//        [--shot frame:file.png]... [--quit frame] [--mute] [--new-game] [-I frame:code:type:x:y]...
// Run from disc/ios-ch1/Pack:  play . $(ls *.ttarch) --new-game
// --new-game starts a new game at frame 300 (as Game_New() from the menu, which cannot be drawn
// yet). F12 saves a screenshot to tmp/play_<frame>.png. -i, --shot and --quit are for tests; -i
// takes viewport coordinates, -I window coordinates (through the letterbox, as the mouse).
//
// Pointer positions: the window position mapped through the renderer's 4:3 letterbox to the
// viewport (0..1). As the iPad's GameWindow_PlayMode handlers (0x334f30 ...): mouse move -> code
// 784 (begin); buttons -> 768 / 769 / 770 begin / end with the agent under the pointer; the end of
// a double click also 772 (end); wheel -> 801 up / 802 down (begin and end); keys -> their
// virtual-key code, begin / end.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

extern "C" {
#include "gfx_gl.h"
#include "gl_api.h"
}
#include "dialog/dialog_manager.h"
#include "input/input.h"
#include "platform.h"
#include "png_write.h"
#include "props/property_set.h"
#include "render/renderer.h"
#include "resource.h"
#include "scene/world.h"
#include "script/script_manager.h"
namespace tt { std::string dialog_item_text(ScriptManager &m, const std::string &dlg, const std::string &item); }
#include "sound/sound_system.h"
#include "scene/footsteps.h"

namespace {

// the walk animators' clocks for the renderer (scene/footsteps.h keeps them)
inline void renderer_clocks(tt::ScriptManager &sm, std::map<std::string, tt::Renderer::WalkClock> &out) {
    out.clear();
    for (const auto &s : tt::footstep_system(sm).states()) out[s.first] = {s.second.time, s.second.contribution};
}

// window (0..1) -> viewport (0..1) through the letterbox of Renderer::draw_scene
void to_viewport(float wx, float wy, int win_w, int win_h, const tt::World &w, float &vx, float &vy) {
    float win_aspect = (float)win_w / (float)win_h, vp_aspect = (float)w.viewport_w / (float)w.viewport_h;
    vx = wx;
    vy = wy;
    if (win_aspect > vp_aspect) {          // bars left and right
        float f = vp_aspect / win_aspect;
        vx = (wx - (1 - f) * 0.5f) / f;
    } else {                               // bars top and bottom
        float f = win_aspect / vp_aspect;
        vy = (wy - (1 - f) * 0.5f) / f;
    }
}

bool save_shot(const std::string &path) {
    int fw = 0, fh = 0;
    plat_video_drawable_size(&fw, &fh);
    std::vector<uint8_t> px((size_t)fw * fh * 4), flipped(px.size());
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, fw, fh, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    for (int y = 0; y < fh; y++) memcpy(&flipped[(size_t)y * fw * 4], &px[(size_t)(fh - 1 - y) * fw * 4], (size_t)fw * 4);
    for (size_t i = 3; i < flipped.size(); i += 4) flipped[i] = 255;
    bool ok = write_png(path.c_str(), fw, fh, flipped.data());
    printf("screenshot %dx%d -> %s%s\n", fw, fh, path.c_str(), ok ? "" : " (write failed)");
    return ok;
}

// the scenes to draw: shown, with a view camera, by priority (lowest first)
std::vector<tt::Scene *> scenes_to_draw(tt::World &w) {
    std::vector<tt::Scene *> out;
    for (auto &s : w.scenes())
        if (!s->hidden && s->view_camera()) out.push_back(s.get());
    std::stable_sort(out.begin(), out.end(), [](tt::Scene *a, tt::Scene *b) { return a->priority < b->priority; });
    return out;
}

}  // namespace

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: play <data root> <archive>... [-x frame:lua] [-i frame:code:type:x:y] [--size WxH] "
                        "[--shot frame:file] [--quit frame] [--mute] [--new-game]\n");
        return 2;
    }
    plat_set_data_root(argv[1]);
    int win_w = 1024, win_h = 768, quit_at = -1;
    bool mute = false;
    std::vector<std::pair<int, std::string>> inject, shots;
    struct Inp { int frame, code, type; float x, y; bool window; };
    std::vector<Inp> inputs;
    tt::ResourceSystem res;
    for (int i = 2; i < argc; i++) {
        auto frame_arg = [&](std::vector<std::pair<int, std::string>> &v) {
            std::string x = argv[++i];
            size_t c = x.find(':');
            v.push_back({atoi(x.substr(0, c).c_str()), x.substr(c + 1)});
        };
        if (!strcmp(argv[i], "-x") && i + 1 < argc) frame_arg(inject);
        else if (!strcmp(argv[i], "--shot") && i + 1 < argc) frame_arg(shots);
        else if (!strcmp(argv[i], "--new-game")) inject.push_back({300, "Game_New()"});
        else if (!strcmp(argv[i], "-i") && i + 1 < argc) {
            Inp c{};
            if (sscanf(argv[++i], "%d:%d:%d:%f:%f", &c.frame, &c.code, &c.type, &c.x, &c.y) == 5) inputs.push_back(c);
        } else if (!strcmp(argv[i], "-I") && i + 1 < argc) {   // the same in window coordinates
            Inp c{};
            c.window = true;
            if (sscanf(argv[++i], "%d:%d:%d:%f:%f", &c.frame, &c.code, &c.type, &c.x, &c.y) == 5) inputs.push_back(c);
        } else if (!strcmp(argv[i], "--size") && i + 1 < argc) sscanf(argv[++i], "%dx%d", &win_w, &win_h);
        else if (!strcmp(argv[i], "--quit") && i + 1 < argc) quit_at = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--mute")) mute = true;
        else res.mount(argv[i]);
    }
    printf("%zu files mounted\n", res.file_count());

    tt::PropCache props(res);
    tt::World world(res, props);
    tt::ScriptManager sm(res, world);
    tt::InputSystem &input = tt::input_system(sm);

    if (plat_video_init("Tales of Monkey Island (tomi-vita)", win_w, win_h) != 0) { fprintf(stderr, "no window\n"); return 1; }
    plat_video_interval(1);
    tt::Renderer ren(world);
    if (!ren.init()) { fprintf(stderr, "renderer: shaders do not build\n"); return 1; }
    ren.text_lookup = [&sm](const std::string &d, const std::string &i) { return tt::dialog_item_text(sm, d, i); };
    ren.text_progress = [&sm](const std::string &a) { return tt::dialog_system(sm).subtitles.display_progress(a); };
    ren.set_lipsync(&tt::dialog_system(sm).subtitles.lipsync);
    if (getenv("TOMI_DOF")) ren.set_depth_of_field(true);   // depth of field on (off by default)
    if (!mute && plat_audio_open(tt::SoundSystem::kRate, [](int16_t *out, int n, void *u) {
            tt::sound_system(*(tt::ScriptManager *)u).render(out, n);
        }, &sm) != 0)
        printf("no audio output\n");

    sm.initialize();
    sm.run_project_script();
    sm.request_load("_boot.lua");

    const int fps = 30;
    auto t0 = std::chrono::steady_clock::now();
    bool running = true;
    for (int f = 0; running; f++) {
        // ---- input
        int ww = 1, wh = 1;
        plat_video_drawable_size(&ww, &wh);   // aspect only: window and drawable scale alike
        PlatEvent ev[64];
        int n = plat_poll_events(ev, 64);
        for (int k = 0; k < n; k++) {
            const PlatEvent &e = ev[k];
            float vx = 0, vy = 0;
            to_viewport(e.x, e.y, ww, wh, world, vx, vy);
            switch (e.type) {
            case PLAT_EV_QUIT: running = false; break;
            case PLAT_EV_MOVE:
                input.set_cursor(vx, vy);
                input.queue(tt::InputSystem::kMouseMove, tt::InputSystem::kBegin);
                break;
            case PLAT_EV_DOWN:
                input.pointer(tt::InputSystem::kMouseLeft + e.button, tt::InputSystem::kBegin, vx, vy, sm);
                break;
            case PLAT_EV_UP:
                input.pointer(tt::InputSystem::kMouseLeft + e.button, tt::InputSystem::kEnd, vx, vy, sm);
                if (e.button == 0 && e.clicks == 2) input.pointer(tt::InputSystem::kMouseDouble, tt::InputSystem::kEnd, vx, vy, sm);
                break;
            case PLAT_EV_WHEEL: {
                int code = e.button > 0 ? tt::InputSystem::kWheelUp : tt::InputSystem::kWheelDown;
                input.queue(code, tt::InputSystem::kBegin, vx, vy);
                input.queue(code, tt::InputSystem::kEnd, vx, vy);
                break;
            }
            case PLAT_EV_KEY_DOWN:
                if (e.key == 123) { save_shot("../../../tmp/play_" + std::to_string(f) + ".png"); break; }   // F12
                input.key(e.key, tt::InputSystem::kBegin, sm);
                break;
            case PLAT_EV_KEY_UP:
                if (e.key != 123) input.key(e.key, tt::InputSystem::kEnd, sm);
                break;
            }
        }
        for (auto &c : inputs)
            if (c.frame == f) {
                float vx = c.x, vy = c.y;
                if (c.window) to_viewport(c.x, c.y, ww, wh, world, vx, vy);
                printf("-- frame %d: input %d type %d at (%.3f, %.3f)\n", f, c.code, c.type, vx, vy);
                if (c.code >= 768 && c.code <= 772) input.pointer(c.code, c.type, vx, vy, sm);
                else { input.set_cursor(vx, vy); input.key(c.code, c.type, sm); }
            }
        for (auto &x : inject)
            if (x.first == f) { printf("-- frame %d: %s\n", f, x.second.c_str()); sm.execute(x.second); }

        // ---- game
        sm.update(1.0f / fps);

        // ---- picture
        static std::map<std::string, tt::Renderer::WalkClock> walks;
        renderer_clocks(sm, walks);
        ren.set_clocks(sm.total_time(), &walks);
        bool first = true;
        for (tt::Scene *s : scenes_to_draw(world)) {
            ren.draw_scene(*s, ww, wh, first);
            first = false;
        }
        if (first) {   // nothing to draw yet (start-up, menus without 3D)
            glClearColor(0, 0, 0, 1);
            glClear(GL_COLOR_BUFFER_BIT);
        }
        for (auto &s : shots)
            if (s.first == f) save_shot(s.second);
        plat_video_present();
        if (f == quit_at) running = false;

        // 30 updates a second
        auto due = t0 + std::chrono::microseconds((long long)(f + 1) * 1000000 / fps);
        std::this_thread::sleep_until(due);
    }
    printf("%d script errors\n", sm.errors());
    plat_audio_close();
    plat_video_shutdown();
    return 0;
}
