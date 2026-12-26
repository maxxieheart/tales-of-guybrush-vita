// Runs the game headless to a frame, then opens a window, draws a scene from its view camera
// (src/engine/render) and saves the picture as a PNG.
//   render_shot <data root> <archive>... [-f frames] [-x frame:lua code]... [--scene name]
//               [-o out.png] [--size WxH] [--texture name.d3dtx]
// Run from disc/ios-ch1/Pack (the default -o is the project's tmp/render_shot.png). After the
// opening dialog the ship scene shows the ship, Guybrush and the sea: -f 4000 -x "300:Game_New()".
// --scene: the scene to draw (default: the scene with the most agents that have meshes).
// --texture: instead, decode one texture and save it as the PNG (checks the PVRTC decoder).
// TOMI_HIDDEN_WINDOW=1 keeps the window off the screen (the picture is still drawn and saved).
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>
#include "png_write.h"

extern "C" {
#include "gfx_gl.h"
#include "gl_api.h"
}
#include "dialog/dialog_manager.h"
#include "input/input.h"
#include "platform.h"
#include "profile.h"
#include "props/property_set.h"
#include "render/draw_copy.h"
#include "render/renderer.h"
#include "render/texture.h"
#include "resource.h"
#include "scene/world.h"
#include "script/lenc.h"
#include "script/script_manager.h"
namespace tt { std::string dialog_item_text(ScriptManager &m, const std::string &dlg, const std::string &item); }
#include "scene/footsteps.h"

// RGBA8 rows top to bottom -> PNG (filter 0, zlib)

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: render_shot <data root> <archive>... [-f frames] [-x frame:lua] [--scene name] [-o out.png] [--size WxH] [--texture name] [--scan N] [--pc exe]\n");
        return 2;
    }
    plat_set_data_root(argv[1]);
    int frames = 400, win_w = 1024, win_h = 768;
    int scan = 0;   // --scan N: check every Nth frame (numbers only)
    // --snap: drawn from the drawing's copy of the game (render/draw_copy.h, as tomi.exe), not the
    // live world; TOMI_SNAP_CHECK=1 compares the copy with the live world at each sync
    bool snap = false;
    int bench = 0;  // --bench F: from frame F to -f, every frame updated and drawn; the profile's
                    // average per frame printed at the end (a repeatable CPU timing, fixed 1/30 s steps)
    uint64_t bench_update = 0, bench_draw = 0;
    const char *pc_exe = nullptr;   // --pc MonkeyIsland101.exe: PC data (its .lenc scripts' key from the exe)
    std::vector<std::pair<int, std::string>> inject;
    std::string scene_name, out = "../../../tmp/render_shot.png", tex_name;   // tmp/ when run from disc/ios-ch1/Pack
    tt::ResourceSystem res;
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "-f") && i + 1 < argc) frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--scene") && i + 1 < argc) scene_name = argv[++i];
        else if (!strcmp(argv[i], "-o") && i + 1 < argc) out = argv[++i];
        else if (!strcmp(argv[i], "--scan") && i + 1 < argc) scan = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--bench") && i + 1 < argc) { bench = atoi(argv[++i]); scan = 1; }
        else if (!strcmp(argv[i], "--pc") && i + 1 < argc) pc_exe = argv[++i];
        else if (!strcmp(argv[i], "--snap")) snap = true;
        else if (!strcmp(argv[i], "--texture") && i + 1 < argc) tex_name = argv[++i];
        else if (!strcmp(argv[i], "--size") && i + 1 < argc) sscanf(argv[++i], "%dx%d", &win_w, &win_h);
        else if (!strcmp(argv[i], "-x") && i + 1 < argc) {
            std::string x = argv[++i];
            size_t c = x.find(':');
            inject.push_back({atoi(x.substr(0, c).c_str()), x.substr(c + 1)});
        } else res.mount(argv[i]);
    }
    printf("%zu files mounted\n", res.file_count());

    if (!tex_name.empty()) {   // one texture, decoded on the CPU
        tt::TextureImage img;
        if (!tt::load_texture(res, tex_name, img, false)) { fprintf(stderr, "cannot read %s\n", tex_name.c_str()); return 1; }
        bool ok = write_png(out.c_str(), img.width, img.height, img.levels[0].data());
        if (getenv("TOMI_TEX_DXT")) {   // the Vita's way (kept DXT, levels made and compressed again) against the PC's
            tt::TextureImage dx;
            if (tt::load_texture(res, tex_name, dx, true)) {
                printf("%s: format %d, %zu levels kept compressed (PC path: %zu RGBA levels)\n", tex_name.c_str(), (int)dx.format, dx.levels.size(), img.levels.size());
                for (size_t l = 0; l < dx.levels.size() && l < img.levels.size(); l++) {
                    std::vector<uint8_t> a;
                    if (!tt::texture_level_rgba(dx, l, a) || a.size() != img.levels[l].size()) { printf("  level %zu: cannot compare\n", l); continue; }
                    double err[4] = {0, 0, 0, 0}, mx = 0;
                    for (size_t i = 0; i < a.size(); i++) { double e = std::abs((int)a[i] - (int)img.levels[l][i]); err[i & 3] += e; mx = std::max(mx, e); }
                    const double n = a.size() / 4.0;
                    printf("  level %zu: mean error r %.2f g %.2f b %.2f a %.2f, largest %.0f\n", l, err[0] / n, err[1] / n, err[2] / n, err[3] / n, mx);
                    if (l == 2) write_png((out + ".level2.png").c_str(), std::max(dx.width >> 2, 1), std::max(dx.height >> 2, 1), a.data());
                }
            }
        }
        if (getenv("TOMI_TEX_LEVELS"))   // each stored mip level's mean RGBA (numbers only)
            for (size_t l = 0, w = (size_t)img.width, h = (size_t)img.height; l < img.levels.size(); l++, w = w > 1 ? w / 2 : 1, h = h > 1 ? h / 2 : 1) {
                const std::vector<uint8_t> &px = img.levels[l];
                double sum[4] = {0, 0, 0, 0};
                size_t n = std::min(px.size() / 4, w * h);
                for (size_t i = 0; i < n; i++) for (int c = 0; c < 4; c++) sum[c] += px[i * 4 + c];
                if (n) printf("  level %zu %zux%zu mean %.1f %.1f %.1f %.1f\n", l, w, h, sum[0] / n, sum[1] / n, sum[2] / n, sum[3] / n);
            }
        printf("%s: %dx%d, %zu levels, exact alpha mode %d -> %s%s\n", tex_name.c_str(), img.width, img.height,
               img.levels.size(), img.exact_alpha_mode, out.c_str(), ok ? "" : " (write failed)");
        return ok ? 0 : 1;
    }

    tt::PropCache props(res);
    tt::World world(res, props);
    tt::ScriptManager sm(res, world);
    if (pc_exe) {
        std::string err;
        if (!tt::lenc::init_from_exe(pc_exe, &err)) { fprintf(stderr, "--pc: %s\n", err.c_str()); return 2; }
        sm.pc_platform = true;
    }
    sm.initialize();
    sm.run_project_script();
    sm.request_load("_boot.lua");
    std::unique_ptr<tt::DrawCopy> copy;
    if (snap) copy = std::make_unique<tt::DrawCopy>(world, res);
    tt::World &draw_world = snap ? copy->world() : world;
    static const bool snap_check = getenv("TOMI_SNAP_CHECK") != nullptr;
    int snap_bad = 0;
    // --scan N: every N frames all shown scenes are drawn and checked - one line of numbers per
    // frame (camera, meshes, texts, missing textures, script errors so far, the picture's mean
    // brightness, contrast, share of near-black pixels); no pictures are written
    std::unique_ptr<tt::Renderer> scan_ren;
    if (scan > 0) {
        if (plat_video_init("tomi-vita render_shot", win_w, win_h) != 0) { fprintf(stderr, "no window\n"); return 1; }
        scan_ren = std::make_unique<tt::Renderer>(draw_world);
        if (!scan_ren->init()) { fprintf(stderr, "renderer: shaders do not build\n"); return 1; }
        scan_ren->text_lookup = [&sm](const std::string &d, const std::string &i) { return tt::dialog_item_text(sm, d, i); };
        scan_ren->text_progress = [&sm](const std::string &a) { return tt::dialog_system(sm).subtitles.display_progress(a); };
        scan_ren->set_lipsync(&tt::dialog_system(sm).subtitles.lipsync);
        if (getenv("TOMI_DOF")) scan_ren->set_depth_of_field(true);   // (as the main renderer)
        if (copy) copy->bind(*scan_ren);
    }
    for (int f = 0; f < frames; f++) {
        for (auto &x : inject)
            if (x.first == f) { printf("-- frame %d: %s\n", f, x.second.c_str()); sm.execute(x.second); }
        if (bench && f == bench) tt::profile_report(1);   // (clears what came before)
        static uint64_t gen0 = 0;
        if (bench && f == bench) gen0 = tt::PropertySet::generation();
        if (bench && f == frames - 1) printf("BENCH property structure changes: %llu over %d frames\n", (unsigned long long)(tt::PropertySet::generation() - gen0), frames - bench);
        const uint64_t tu0 = plat_ticks_us();
        // TOMI_STICK=from:to:x:y[;from:to:x:y...] - the left stick pushed (x, y) over those frames, queued
        // as the Vita build does (event 1024, InputSystem::queue), let go after each range
        if (const char *st = getenv("TOMI_STICK")) {
            const char *q = st;
            while (*q) {
                long a = 0, b = 0; float x = 0, y = 0; int used = 0;
                if (sscanf(q, "%ld:%ld:%f:%f%n", &a, &b, &x, &y, &used) < 4) break;
                if (f >= a && f <= b) tt::input_system(sm).queue(1024, tt::InputSystem::kBegin, x, y);
                else if (f == b + 1) tt::input_system(sm).queue(1024, tt::InputSystem::kBegin, 0.0f, 0.0f);
                q += used;
                if (*q == ';') q++;
            }
        }
        sm.update(1.0f / 30);
        if (getenv("TOMI_STRUCT_LOG")) plat_log(PLAT_LOG_INFO, "-- end of frame %d (memo generation %llu)", f, (unsigned long long)tt::PropertySet::memo_generation());
        if (bench && f >= bench) bench_update += plat_ticks_us() - tu0;
        if (static const char *sl = getenv("TOMI_SLOW_FRAMES"); sl) {   // debug: updates over N ms (default 30)
            const double ms = (plat_ticks_us() - tu0) / 1000.0;
            if (ms > (atoi(sl) > 0 ? atoi(sl) : 30)) printf("SLOW update frame %d: %.1f ms\n", f, ms);
        }
        if (bench && f < bench) continue;
        const uint64_t td0 = plat_ticks_us();
        if (copy && snap_check && !(scan > 0 && f % scan == 0)) {   // (the check on every frame)
            copy->mirror().sync();
            snap_bad += copy->mirror().check();
        }
        static const int scan_from = getenv("TOMI_SCAN_FROM") ? atoi(getenv("TOMI_SCAN_FROM")) : 0;   // --scan from this frame on
        if (scan > 0 && f % scan == 0 && f >= scan_from) {
            std::map<std::string, tt::Renderer::WalkClock> wk;
            for (const auto &s : tt::footstep_system(sm).states()) wk[s.first] = {s.second.time, s.second.contribution};
            scan_ren->set_clocks(sm.total_time(), &wk);
            if (copy) snap_bad += copy->take(sm, *scan_ren, snap_check);
            int sw = 0, shh = 0;
            plat_video_drawable_size(&sw, &shh);
            std::vector<tt::Scene *> all;
            for (auto &sc : draw_world.scenes())
                if (sc->drawable()) all.push_back(sc.get());
            std::stable_sort(all.begin(), all.end(), [](tt::Scene *a, tt::Scene *b) { return a->priority < b->priority; });
            bool first = true;
            int meshes = 0, texts = 0, missing = 0;
            std::string cams;
            {   // hidden scenes read ahead, as the game does
                std::vector<tt::Scene *> hidden;
                for (auto &sc : draw_world.scenes()) if (sc->hidden) hidden.push_back(sc.get());
                scan_ren->preload_hidden(hidden);
            }
            for (tt::Scene *sc : all) {
                scan_ren->draw_scene(*sc, sw, shh, first);
                first = false;
                meshes += scan_ren->stats().meshes;
                texts += scan_ren->stats().texts;
                missing += scan_ren->stats().missing_textures;
                if (scan_ren->stats().meshes > 0 && sc->priority < 10) {
                    cams += (cams.empty() ? "" : "+") + sc->view_camera()->agent->name;
                    if (getenv("TOMI_SCAN_CAMPOS")) {   // (and where it is: to pair frames with the real game's by camera)
                        const tt::Vec3 cp = tt::world_transform(sc->view_camera()->agent).trans;
                        char b[80];
                        snprintf(b, sizeof b, " at %.3f %.3f %.3f", cp.x, cp.y, cp.z);
                        cams += b;
                    }
                }
            }
            if (first) { glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT); }
            if (bench) {
                glFinish(); plat_video_present(); bench_draw += plat_ticks_us() - td0;
                if (static const char *sl = getenv("TOMI_SLOW_FRAMES"); sl) {   // debug: drawings over N ms
                    const double ms = (plat_ticks_us() - td0) / 1000.0;
                    if (ms > (atoi(sl) > 0 ? atoi(sl) : 30)) printf("SLOW draw frame %d: %.1f ms\n", f, ms);
                }
                continue;
            }
            std::vector<uint8_t> sp((size_t)sw * shh * 4);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, sw, shh, GL_RGBA, GL_UNSIGNED_BYTE, sp.data());
            plat_video_present();
            double sum = 0, sum2 = 0;
            size_t dark = 0, n = (size_t)sw * shh;
            for (size_t i = 0; i < n; i++) {
                double l = (sp[i * 4] + sp[i * 4 + 1] + sp[i * 4 + 2]) / 3.0;
                sum += l; sum2 += l * l;
                if (l < 8) dark++;
            }
            // TOMI_SCAN_SAVE=<folder>: each scanned frame also as <folder>/scan_<frame>.png
            if (static const char *dir = getenv("TOMI_SCAN_SAVE"); dir) {
                std::vector<uint8_t> fl(sp.size());
                for (int y = 0; y < shh; y++) memcpy(&fl[(size_t)y * sw * 4], &sp[(size_t)(shh - 1 - y) * sw * 4], (size_t)sw * 4);
                for (size_t i = 3; i < fl.size(); i += 4) fl[i] = 255;
                char name[512];
                snprintf(name, sizeof name, "%s/scan_%05d.png", dir, f);
                write_png(name, sw, shh, fl.data());
            }
            double mean = sum / n, sd = std::sqrt(std::max(0.0, sum2 / n - mean * mean));
            printf("SCAN frame %d (%.1f s): camera %s, %d meshes, %d texts, %d missing textures, %d script errors, "
                   "brightness %.0f, contrast %.0f, black %.0f%%\n", f, f / 30.0, cams.empty() ? "-" : cams.c_str(), meshes,
                   texts, missing, sm.errors(), mean, sd, 100.0 * dark / n);
            fflush(stdout);
        }
    }
    if (bench) {
        const int n = std::max(frames - bench, 1);
        printf("BENCH frames %d - %d: update %.2f ms, draw %.2f ms a frame\n", bench, frames, bench_update / 1000.0 / n, bench_draw / 1000.0 / n);
        printf("BENCH per frame (ms): %s\n", tt::profile_report(n).c_str());
        printf("after %d frames: %d script errors\n", frames, sm.errors());
        return 0;
    }
    if (copy) printf("snapshot: %s\n", snap_check ? ("checked, " + std::to_string(snap_bad) + " differences").c_str() : "drawn from the copy");
    if (scan > 0) { printf("after %d frames: %d script errors\n", frames, sm.errors()); return 0; }
    printf("after %d frames: %d script errors\n", frames, sm.errors());

    // the scene: named, or the one with the most agents that have a mesh
    tt::Scene *scene = nullptr;
    size_t best = 0;
    for (auto &s : world.scenes()) {
        size_t n = 0;
        for (auto &a : s->agents)
            if (a->props && a->props->find(tt::crc64("D3D Mesh"), props)) n++;
        printf("scene %s: %zu agents, %zu with a mesh, camera %s%s\n", s->name.c_str(), s->agents.size(), n,
               s->view_camera() ? s->view_camera()->agent->name.c_str() : "-", s->hidden ? ", hidden" : "");
        if (scene_name.empty() ? n > best : tt::lower(s->name) == tt::lower(scene_name)) { scene = s.get(); best = n; }
    }
    if (!scene) { fprintf(stderr, "no scene to draw\n"); return 1; }
    if (!scene->view_camera()) { fprintf(stderr, "%s has no view camera\n", scene->name.c_str()); return 1; }
    tt::Camera *cam = scene->view_camera();
    tt::Transform ct = tt::world_transform(cam->agent);
    printf("drawing %s from %s (fov %.1f, near %.2f, far %.1f) at (%.2f %.2f %.2f)\n", scene->name.c_str(),
           cam->agent->name.c_str(), cam->fov, cam->near_clip, cam->far_clip, ct.trans.x, ct.trans.y, ct.trans.z);
    for (const char *who : {"Guybrush", "obj_shipPirateA"})
        if (tt::Agent *a = world.find_agent(who)) {
            tt::Vec3 p = tt::world_transform(a).trans;
            tt::Vec3 v = tt::world_to_viewport(*cam, p, world.viewport_w, world.viewport_h);
            printf("  %s at (%.2f %.2f %.2f): viewport (%.3f, %.3f), depth %.2f\n", who, p.x, p.y, p.z, v.x, v.y, v.z);
        }
    // TOMI_WHERE=agent[,agent...]: their world position and local axes (x, y, z), and local position
    if (const char *wh = getenv("TOMI_WHERE")) {
        std::string all = std::string(wh) + ",", cur;
        for (char ch : all) {
            if (ch != ',') { cur += ch; continue; }
            if (tt::Agent *a = world.find_agent(cur)) {
                tt::Transform t = tt::world_transform(a);
                tt::Vec3 x = tt::rotate(t.rot, tt::Vec3{1, 0, 0}), y = tt::rotate(t.rot, tt::Vec3{0, 1, 0}), z = tt::rotate(t.rot, tt::Vec3{0, 0, 1});
                printf("  where %s: pos %.3f %.3f %.3f x %.3f %.3f %.3f y %.3f %.3f %.3f z %.3f %.3f %.3f local %.3f %.3f %.3f parent %s\n",
                       cur.c_str(), t.trans.x, t.trans.y, t.trans.z, x.x, x.y, x.z, y.x, y.y, y.z, z.x, z.y, z.z,
                       a->local.trans.x, a->local.trans.y, a->local.trans.z, a->parent ? a->parent->name.c_str() : "-");
            }
            cur.clear();
        }
    }

    if (plat_video_init("tomi-vita render_shot", win_w, win_h) != 0) { fprintf(stderr, "no window\n"); return 1; }
    printf("GL: %s\n", gfx_gl_describe());
    tt::Renderer ren(draw_world);
    if (!ren.init()) { fprintf(stderr, "renderer: shaders do not build\n"); return 1; }
    ren.text_lookup = [&sm](const std::string &d, const std::string &i) { return tt::dialog_item_text(sm, d, i); };
    ren.text_progress = [&sm](const std::string &a) { return tt::dialog_system(sm).subtitles.display_progress(a); };
    ren.set_lipsync(&tt::dialog_system(sm).subtitles.lipsync);
    if (getenv("TOMI_DOF")) ren.set_depth_of_field(true);   // depth of field on (off by default)
    if (getenv("TOMI_LIST_DRAWN")) ren.keep_drawn_ = true;   // list the drawn meshes after the frame
    std::map<std::string, tt::Renderer::WalkClock> walks;
    for (const auto &s : tt::footstep_system(sm).states()) walks[s.first] = {s.second.time, s.second.contribution};
    ren.set_clocks(sm.total_time(), &walks);
    if (copy) {
        copy->bind(ren);
        const int bad = copy->take(sm, ren, snap_check);
        if (snap_check) printf("snapshot check: %d differences\n", bad);
        scene = scene ? draw_world.find_scene(scene->name) : nullptr;
        if (!scene) { fprintf(stderr, "--snap: the scene has no copy\n"); return 1; }
    }
    int fw = 0, fh = 0;
    std::vector<uint8_t> px;
    for (int k = 0; k < 3; k++) {   // a few frames: the window settles, textures load on the first
        plat_video_drawable_size(&fw, &fh);
        if (!scene_name.empty()) {
            ren.draw_scene(*scene, fw, fh);
        } else {   // every shown scene with a camera, by priority (as play does)
            std::vector<tt::Scene *> all;
            for (auto &sc : draw_world.scenes())
                if (sc->drawable()) all.push_back(sc.get());
            std::stable_sort(all.begin(), all.end(), [](tt::Scene *a, tt::Scene *b) { return a->priority < b->priority; });
            bool first = true;
            for (tt::Scene *sc : all) {
                ren.draw_scene(*sc, fw, fh, first);
                first = false;
                if (k == 2) printf("  drew %s (priority %d): %d meshes, %d texts, %d draws, %d palette uploads\n", sc->name.c_str(),
                                   sc->priority, ren.stats().meshes, ren.stats().texts, ren.stats().sets, ren.stats().palette_uploads);
                if (k == 2 && ren.keep_drawn_)
                    for (auto &d : ren.drawn()) printf("    %s\n", d.c_str());
            }
            if (!first) ren.draw_cursor(fw, fh, tt::input_system(sm).cursor_x(), tt::input_system(sm).cursor_y());   // (a held item)
        }
        if (k == 2) {
            px.resize((size_t)fw * fh * 4);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, fw, fh, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        }
        plat_video_present();
    }
    const auto &st = ren.stats();
    printf("drawn: %d agents, %d meshes (%d skinned), %d triangle sets, %d triangles; %d textures missing\n",
           st.agents, st.meshes, st.skinned, st.sets, st.triangles, st.missing_textures);
    for (auto &d : ren.drawn()) printf("  %s\n", d.c_str());
    // TOMI_FACING=1: the drawn facing of the main characters, from their posed skeletons - the
    // horizontal normal of the line between a pair of side bones (shoulders, else hips, else heels),
    // against the direction to each other character (dot: +1 facing it, -1 back to it). The sign is
    // the same for all; characters whose facing is known right show which way is the front.
    if (getenv("TOMI_FACING")) {
        const char *who[] = {"Elaine", "Guybrush", "LeChuckDemon", "LeChuckHuman", "MonkeyA"};
        const char *pairs[][2] = {{"shoulder_L", "shoulder_R"}, {"clavicle_L", "clavicle_R"}, {"upperArm_L", "upperArm_R"},
                                  {"hip_L", "hip_R"}, {"thigh_L", "thigh_R"}, {"knee_L", "knee_R"}, {"heel_L", "heel_R"}};
        struct F { std::string name; tt::Vec3 pos, fwd; const char *pair; };
        std::vector<F> fs;
        for (const char *n : who) {
            tt::Agent *a = world.find_agent(n);
            if (!a) continue;
            for (auto &pr : pairs) {
                tt::Vec3 lp, rp;
                if (!ren.bone_world(a, tt::crc64(pr[0]), lp) || !ren.bone_world(a, tt::crc64(pr[1]), rp)) continue;
                tt::Transform l, r;
                l.trans = lp;
                r.trans = rp;
                tt::Vec3 side = r.trans - l.trans;   // left -> right
                tt::Vec3 f{-side.z, 0, side.x};      // horizontal, perpendicular (up = +y)
                float len = std::sqrt(f.x * f.x + f.z * f.z);
                if (len < 1e-5f) continue;
                f = {f.x / len, 0, f.z / len};
                tt::Vec3 mid{(l.trans.x + r.trans.x) / 2, (l.trans.y + r.trans.y) / 2, (l.trans.z + r.trans.z) / 2};
                fs.push_back({n, mid, f, pr[0]});
                break;
            }
        }
        // a second opinion that does not depend on left / right names: the face is in front of the
        // head (eyes' or jaw's position minus the head's), horizontal
        for (auto &x : fs) {
            tt::Agent *a = world.find_agent(x.name);
            tt::Vec3 head, front;
            const char *fronts[] = {"eye_L", "eyeball_L", "eyeL", "eye_l", "eyelid_L", "eyeLid_L", "eyeBall_L", "brow_L",
                                    "eyebrow_L", "eyeBrow_L", "cheek_L", "jaw", "Jaw", "jaw_1", "chin", "nose", "mouth",
                                    "lip_upper", "lipUpper", "lipCorner_L", "teeth", "tongue", "tongue_1"};
            if (getenv("TOMI_FACING_PROBE") && a) {
                std::string got;
                tt::Vec3 tmp;
                const char *probe[] = {"head", "Head", "head_1", "neck", "Neck", "neck_1", "spine", "spine_1", "chest",
                                       "pelvis", "root", "shoulder_L", "elbow_L", "wrist_L", "hip_L", "knee_L", "heel_L",
                                       "toe_L", "eye_L", "eyeL", "eyelid_L", "brow_L", "eyebrow_L", "jaw", "jaw_1", "chin",
                                       "nose", "mouth", "tongue", "teeth", "lip_upper", "lipCorner_L", "cheek_L", "ear_L"};
                for (const char *pn : probe) if (ren.bone_world(a, tt::crc64(pn), tmp)) { got += " "; got += pn; }
                printf("bones %s:%s\n", x.name.c_str(), got.c_str());
            }
            const char *used = nullptr;
            if (a && (ren.bone_world(a, tt::crc64("head"), head) || ren.bone_world(a, tt::crc64("AG_Head"), head)))
                for (const char *fn : fronts)
                    if (ren.bone_world(a, tt::crc64(fn), front)) { used = fn; break; }
            // else the feet: a toe is in front of its heel
            if (!used && a && ren.bone_world(a, tt::crc64("heel_L"), head) && ren.bone_world(a, tt::crc64("toe_L"), front))
                used = "heel_L -> toe_L";
            if (!used) { printf("face %s: no head / face bones found\n", x.name.c_str()); continue; }
            tt::Vec3 f{front.x - head.x, 0, front.z - head.z};
            float len = std::sqrt(f.x * f.x + f.z * f.z);
            if (len < 1e-5f) continue;
            printf("face %s (head -> %s): (%.2f, %.2f), shoulder normal (%.2f, %.2f): dot %+.2f\n", x.name.c_str(), used,
                   f.x / len, f.z / len, x.fwd.x, x.fwd.z, (f.x * x.fwd.x + f.z * x.fwd.z) / len);
        }
        for (auto &x : fs) {
            printf("facing %s (by %s): (%.2f, %.2f) at (%.2f, %.2f, %.2f);", x.name.c_str(), x.pair, x.fwd.x, x.fwd.z,
                   x.pos.x, x.pos.y, x.pos.z);
            for (auto &y : fs) {
                if (&x == &y) continue;
                tt::Vec3 d = y.pos - x.pos;
                float len = std::sqrt(d.x * d.x + d.z * d.z);
                if (len > 1e-5f) printf(" %s %+.2f", y.name.c_str(), (d.x * x.fwd.x + d.z * x.fwd.z) / len);
            }
            printf("\n");
        }
    }
    // GL rows are bottom to top
    std::vector<uint8_t> flipped(px.size());
    for (int y = 0; y < fh; y++) memcpy(&flipped[(size_t)y * fw * 4], &px[(size_t)(fh - 1 - y) * fw * 4], (size_t)fw * 4);
    for (size_t i = 3; i < flipped.size(); i += 4) flipped[i] = 255;
    bool ok = write_png(out.c_str(), fw, fh, flipped.data());
    printf("%dx%d -> %s%s\n", fw, fh, out.c_str(), ok ? "" : " (write failed)");
    plat_video_shutdown();
    return ok ? 0 : 1;
}
