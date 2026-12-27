// The game program: PC (build/pc/tomi.exe, a window) and PS Vita (build/vita/TOMI.vpk, title
// TOMI00001). It mounts every .ttarch in the data folder (PC: the folder given on the command line,
// default the working folder; Vita: ux0:data/tomi), boots the game's own scripts (_boot.lua ->
// legal screen -> main menu), and each frame: input -> scripts (30 updates a second) -> picture
// (every shown scene by render priority) -> sound (the engine's mixer on the platform's audio).
// Input: the mouse / front touch as the pointer, keys / buttons as keys (src/platform: plat_poll_events);
// positions go through the 4:3 letterbox (tests/play.cpp is the same loop with test options).
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

extern "C" {
#include "gfx_gl.h"
#include "gl_api.h"
}
#include "dialog/dialog_manager.h"
#include "episodes.h"
#include "fps_overlay.h"
#include "script/port_menu.h"
#include "save/save_load.h"
#include "loading_screen.h"
#include "update_worker.h"
#include "anim/pose.h"
#include "anim/read_ahead.h"
#include "anim/mixer.h"
#include "profile.h"
#include "input/input.h"
#include "platform.h"
#include "render/draw_copy.h"
#include "render/renderer.h"
#include "resource.h"
#include "props/property_set.h"
#include "scene/footsteps.h"
#include "scene/world.h"
#include "script/lenc.h"
#include "meta/meta.h"
#include "script/script_manager.h"
#include "script/api_log.h"
#include "sound/sound_system.h"

#ifdef _WIN32
#include <windows.h>
#endif
#ifdef __vita__
#include <psp2/appmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/io/stat.h>
extern "C" {
#include "plat_vita.h"
}
#endif

namespace tt { std::string dialog_item_text(ScriptManager &m, const std::string &dlg, const std::string &item); }

namespace {

void to_viewport(float wx, float wy, int win_w, int win_h, const tt::World &w, float &vx, float &vy) {
    float win_aspect = (float)win_w / (float)win_h, vp_aspect = (float)w.viewport_w / (float)w.viewport_h;
    vx = wx;
    vy = wy;
    if (win_aspect > vp_aspect) {
        float f = vp_aspect / win_aspect;
        vx = (wx - (1 - f) * 0.5f) / f;
    } else {
        float f = win_aspect / vp_aspect;
        vy = (wy - (1 - f) * 0.5f) / f;
    }
}

#ifdef _WIN32
// the PC: a crash's place in the log (the code addresses, for addr2line -f -C -e tomi.exe)
LONG WINAPI crash_report(EXCEPTION_POINTERS *ep) {
    void *frames[48];
    const USHORT n = RtlCaptureStackBackTrace(0, 48, frames, nullptr);
    fprintf(stderr, "[error] crash: code %08lx at %p (image base %p, thread %lu); stack:", ep->ExceptionRecord->ExceptionCode,
            ep->ExceptionRecord->ExceptionAddress, (void *)GetModuleHandleA(nullptr), GetCurrentThreadId());
    for (USHORT i = 0; i < n; i++) fprintf(stderr, " %p", frames[i]);
    fprintf(stderr, "\n");
    fflush(stderr);
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

// a switch file in the data folder
bool data_switch(const char *name) {
    PlatFile *f = plat_file_open(name);
    if (f) plat_file_close(f);
    return f != nullptr;
}

// The loading screen's state, shared by the main thread (GL: the drawing, the ring) and the
// thread that runs the update (it starts the loading mode at its resource loads)
std::thread::id g_main_thread;
thread_local bool tl_update = false;            // this thread runs the game's update
tt::LoadingScreen *g_loading;
tt::World *g_world;
std::atomic<bool> g_loading_armed{false};       // the game has run (30 smooth frames): a loading call now is a load
std::atomic<bool> g_loading_mode{false};        // showing the loading screen instead of the game
std::atomic<bool> g_loading_began{false};       // (the main thread: the smooth time starts again)
std::atomic<bool> g_spin_wanted{false};         // the update's loads ask the main thread to turn the ring
// how many scenes had been opened when loading began (written by the update, read at the sync point): the
// screen waits for a new location scene (not ui_, logic, fx_, inventory) to be drawn
// (by their numbers: a new scene can get a closed one's memory - Flotsam's beach after the ship,
// 2026-12-17: the loading screen never ended)
std::atomic<uint32_t> g_loading_before{0};
std::atomic<uint32_t> g_loading_clock{0};   // tt::g_use_clock as the loading screen came on
std::mutex g_fullscreen_lock;
std::string g_fullscreen_pending;               // RenderFullscreenTexture on the update thread

void sleep_until_us(uint64_t due) {
    uint64_t now = plat_ticks_us();
    if (due <= now) return;
#ifdef __vita__
    sceKernelDelayThread((SceUInt)(due - now));
#else
    std::this_thread::sleep_for(std::chrono::microseconds(due - now));
#endif
}

#ifndef __vita__
// tests: TOMI_FRAME_HASH=n - every n-th frame's picture as one number in the log (two builds playing the
// same autorun.txt with TOMI_FIXED_FPS are compared frame by frame); TOMI_SHOT_EVERY=n - every n-th frame
// saved as TOMI_SHOT_DIR/f<frame>.ppm
void test_frame(long f, int w, int h) {
    static const long hash_every = [] { const char *v = getenv("TOMI_FRAME_HASH"); return v ? atol(v) : 0L; }();
    static const long shot_every = [] { const char *v = getenv("TOMI_SHOT_EVERY"); return v ? atol(v) : 0L; }();
    const bool hash = hash_every > 0 && f % hash_every == 0, shot = shot_every > 0 && f % shot_every == 0;
    if (!hash && !shot) return;
    std::vector<uint8_t> px((size_t)w * h * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    if (hash) {
        uint64_t v = 1469598103934665603ull;
        for (size_t i = 0; i < px.size(); i++) if (i % 4 != 3) { v ^= px[i]; v *= 1099511628211ull; }
        plat_log(PLAT_LOG_INFO, "picture %ld: %016llx", f, (unsigned long long)v);
    }
    if (shot) {
        const char *dir = getenv("TOMI_SHOT_DIR");
        char path[600];
        snprintf(path, sizeof path, "%s/f%06ld.ppm", dir ? dir : ".", f);
        if (FILE *o = fopen(path, "wb")) {
            fprintf(o, "P6\n%d %d\n255\n", w, h);
            for (int y = h - 1; y >= 0; y--)
                for (int x = 0; x < w; x++) fwrite(&px[((size_t)y * w + x) * 4], 1, 3, o);
            fclose(o);
        }
    }
}
#endif

}  // namespace

#ifdef __vita__
// the main thread's stack (newlib's default 256 KB): the loading screen draws from deep inside the
// scripts' loading
extern "C" { unsigned int sceUserMainThreadStackSize = 1024 * 1024; }
#endif

int main(int argc, char **argv) {
#ifdef __vita__
    scePowerSetArmClockFrequency(444);
    scePowerSetGpuClockFrequency(222);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuXbarClockFrequency(166);
    std::vector<tt::Episode> episodes;   // the chapters of the PC release on the card
    {
        SceIoStat st;
        if (sceIoGetstat(PLAT_VITA_DATA_ROOT "/use-ipad.txt", &st) < 0)
            episodes = tt::find_episodes(PLAT_VITA_DATA_ROOT_PC, PLAT_VITA_SAVE_ROOT "_pc");
        plat_set_data_root(episodes.empty() ? PLAT_VITA_DATA_ROOT : episodes[0].data.c_str());
        if (!episodes.empty()) plat_set_save_root(episodes[0].saves.c_str());   // (the data sets' saves apart)
    }
    plat_vita_log_open_as("log");
    // (an earlier port's notes: the GPU memory bus at 166 instead of 111 gave 10-15 % where the GPU is the limit)
    plat_log(PLAT_LOG_INFO, "clocks: ARM %d, GPU %d, bus %d, GPU bus %d MHz", scePowerGetArmClockFrequency(),
             scePowerGetGpuClockFrequency(), scePowerGetBusClockFrequency(), scePowerGetGpuXbarClockFrequency());
    plat_vita_memory_report();
    (void)argc; (void)argv;
#else
    // tomi <data folder>, or tomi --chapters <chapter 1's folder>: the others beside it, as on the Vita (episodes.h)
    std::vector<tt::Episode> episodes;
    if (argc > 2 && !strcmp(argv[1], "--chapters")) {
        episodes = tt::find_episodes(argv[2], getenv("TOMI_SAVES") ? getenv("TOMI_SAVES") : "saves");
        if (episodes.empty()) { plat_log(PLAT_LOG_ERROR, "no chapter in %s", argv[2]); return 1; }
        plat_set_data_root(episodes[0].data.c_str());
        plat_set_save_root(episodes[0].saves.c_str());
    } else {
        plat_set_data_root(argc > 1 ? argv[1] : ".");
    }
#endif
#ifdef _WIN32
    SetUnhandledExceptionFilter(crash_report);
#endif
    plat_log(PLAT_LOG_INFO, "Tales of Monkey Island (tomi-vita), built " __DATE__ " " __TIME__ ", data in %s", plat_data_root());

    tt::ResourceSystem res;
    // the loading screen (the original's skull in a turning ring): not at start-up (it
    // comes after "I am ready to start a new game"), but once the game has run, when the scripts set
    // their loading call again (New Game) - from then until the game runs smoothly again, the ring
    // turns at the resource loads and the game's own frames are not shown (loading_mode below)
    tt::LoadingScreen loading(res);
    bool first_start = false, window = false;
    auto open_window = [&] {
        if (window) return true;
        if (plat_video_init("Tales of Monkey Island", 1024, 768) != 0) { plat_log(PLAT_LOG_ERROR, "no window"); return false; }
        plat_video_interval(1);
        window = true;
        // a first start (the Vita: vitaGL's shader cache folders, then the shaders compiled once): a progress
        // bar - ~1 minute of a black screen looked frozen (2026-12-18)
        for (float p; (p = plat_first_start_step()) >= 0;) { first_start = true; loading.show_progress(p * 0.7f); }
        return true;
    };
    // several chapters: the player chooses, beginning with the one played last. The shaders and the port's settings are the
    // same for all; the log stays in the first one's folder.
    if (episodes.size() > 1) {
        plat_set_shared_roots(episodes[0].data.c_str(), episodes[0].saves.c_str());
        if (!open_window()) return 1;
        int last = 0;
        size_t size = 0;
        if (char *t = (char *)plat_save_read("port-chapter.txt", &size)) {
            for (size_t i = 0; i < episodes.size(); i++) if (size && t[0] == '0' + episodes[i].number) last = (int)i;
            plat_free(t);
        }
        const int c = tt::choose_episode(episodes, last);
        if (c < 0) { plat_video_shutdown(); return 0; }
        const std::string number = std::to_string(episodes[(size_t)c].number) + "\n";
        if (plat_save_write("port-chapter.txt", number.c_str(), number.size()) != 0) plat_log(PLAT_LOG_WARN, "cannot write port-chapter.txt");
        plat_set_data_root(episodes[(size_t)c].data.c_str());
        plat_set_save_root(episodes[(size_t)c].saves.c_str());
        plat_log(PLAT_LOG_INFO, "chapter %d: data in %s, saved games in %s", episodes[(size_t)c].number, plat_data_root(), plat_save_root());
    }

    // the archives: every .ttarch of the data folder, in name order (the iPad's 0_ / 1_ / 2_ order)
    std::vector<std::string> archives;
    plat_data_list([](const char *name, void *u) {
        std::string n = name;
        if (n.size() > 7 && tt::lower(n.substr(n.size() - 7)) == ".ttarch") static_cast<std::vector<std::string> *>(u)->push_back(n);
    }, &archives);
    std::sort(archives.begin(), archives.end());
    for (const auto &a : archives) res.mount(a);
    // Morgan's sword at the end of chapter 1 mirrors a picture that only the later chapters' data have (map_environoceansunset):
    // chapter 2's, where it is installed. TOMI_NO_BORROW=1: no reflection, as before.
    if (episodes.size() > 1 && !getenv("TOMI_NO_BORROW")) {
        const std::string here = plat_data_root();
        if (here == episodes[0].data && episodes[0].number == 1 && episodes[1].number == 2) {
            const std::string arc = tt::picture_archive(episodes[1]);
            const bool got = !arc.empty() && res.borrow(arc, "map_environoceansunset.d3dtx");
            plat_set_data_root(here.c_str());
            plat_log(PLAT_LOG_INFO, "the sword's reflection: %s", got ? "from chapter 2" : "none");
        }
    }
    plat_log(PLAT_LOG_INFO, "%zu archives, %zu files", archives.size(), res.file_count());
    if (archives.empty()) {
        plat_log(PLAT_LOG_ERROR, "no .ttarch files in %s", plat_data_root());
        return 1;
    }

    tt::PropCache props(res);
    tt::World world(res, props);
    tt::ScriptManager sm(res, world);
    tt::InputSystem &input = tt::input_system(sm);

    if (!open_window()) return 1;
    // (scripts run on the update thread: a picture asked for there is shown by this one)
    tt::g_fullscreen_texture = [&loading](const std::string &t) {
        if (std::this_thread::get_id() == g_main_thread) { loading.show(t); return; }
        std::lock_guard<std::mutex> g(g_fullscreen_lock);
        g_fullscreen_pending = t;
    };
    // While the scripts' loading call is set, the ring turns at the resource loads - here, not by
    // running its Lua (System_Loading cycles the same three pictures): r38 crashed on the Vita as
    // the scripts began loading with the Lua run there (loading_call_tick, kept for tests). Only on
    // the main and the update thread: resources also load on the helper threads (posing's clips).
    // The loading mode starts at the update's loads (it reads the scripts' state and the live
    // scenes); the ring is turned by the main thread (GL) - at its own loads, and while it waits for
    // an update running on the other thread (g_spin_wanted).
    g_main_thread = std::this_thread::get_id();
    g_loading = &loading;
    g_world = &world;
    tt::g_resource_load_tick = [] {
        const bool main = std::this_thread::get_id() == g_main_thread;
        if (!main && !tl_update) return;
        if (tl_update && !g_loading_mode && g_loading_armed && tt::loading_call_active()) {
            g_loading_before = g_world->opened;
            g_loading_began = true;
            g_loading_mode = true;
            tt::g_anim_epoch.fetch_add(1);   // (what is parsed from now on stays at the flush: flush_anim_caches)
            g_loading_clock = tt::g_use_clock.fetch_add(1) + 1;   // (... and what is asked for)
            plat_log(PLAT_LOG_INFO, "loading screen: on (the scripts' loading call)");
        }
        if (g_loading_mode) {
            if (main) g_loading->spin();
            else g_spin_wanted = true;
        }
    };
    float smooth_time = 0;   // seconds of frames in a row under 70 ms
    float clock_part = 0;    // of the second that tt::g_use_clock counts next
    int smooth_frames = 0;   // frames in a row under 70 ms
    float calm_time = 0;     // seconds of frames in a row under 250 ms (the loading screen's end)
    bool location_drawn = false;
    float location_wait = 0;   // seconds since the new location was first drawn (under the loading screen)

    // How a frame runs (docs/frame-snapshot.md). By default the update of the next frame runs on a
    // thread of its own while this frame is drawn - from the drawing's copy of the game (DrawCopy,
    // taken after each update while neither runs). Data-folder switches: serial.txt (or TOMI_SERIAL)
    // the old way - one thread, the renderer on the live game, no copy; snap-serial.txt one thread,
    // drawn from the copy (update, copy, draw); snap-check.txt the copy compared with the live game
    // after each sync (differences logged: slow).
    enum Mode { kSerial, kSnapSerial, kOverlap };
    Mode mode = kOverlap;
    if (data_switch("blocks-off.txt")) { plat_blocks_use(0); plat_log(PLAT_LOG_INFO, "small blocks: from the heap (blocks-off.txt)"); }
    if (getenv("TOMI_SERIAL") || data_switch("serial.txt")) mode = kSerial;
    else if (getenv("TOMI_SNAP_SERIAL") || data_switch("snap-serial.txt")) mode = kSnapSerial;
    const bool snap_check = getenv("TOMI_SNAP_CHECK") || data_switch("snap-check.txt");
    std::unique_ptr<tt::DrawCopy> copy;
    if (mode != kSerial) copy = std::make_unique<tt::DrawCopy>(world, res);
    tt::World &draw_world = copy ? copy->world() : world;
    tt::Renderer ren(draw_world);

    int init_ticks = 0;
    if (first_start) ren.init_tick = [&] { loading.show_progress(0.7f + 0.3f * std::min(1.0f, ++init_ticks / 11.0f)); };
    if (!ren.init()) { plat_log(PLAT_LOG_ERROR, "renderer: shaders do not build"); return 1; }
    ren.init_tick = nullptr;
    if (copy) {
        copy->bind(ren);
    } else {
        ren.text_lookup = [&sm](const std::string &d, const std::string &i) { return tt::dialog_item_text(sm, d, i); };
        ren.text_progress = [&sm](const std::string &a) { return tt::dialog_system(sm).subtitles.display_progress(a); };
        ren.set_lipsync(&tt::dialog_system(sm).subtitles.lipsync);
    }
    if (getenv("TOMI_DOF")) ren.set_depth_of_field(true);   // depth of field on (off by default)
    // (tests: with TOMI_FIXED_FPS the sound is mixed on the frames' clock, at the sync point below - what
    // waits for a line's end then waits as many frames in every run)
    const bool sound_by_frame = getenv("TOMI_FIXED_FPS") != nullptr;
    if (sound_by_frame) tt::api_log::use_oracle_time_and_rand();   // (and the scripts' clock and random numbers start the same)
    tt::sound_system(sm);   // (made before the sound's thread runs: each of the two made it at its first look)
    if (!sound_by_frame && plat_audio_open(tt::SoundSystem::kRate, [](int16_t *out, int n, void *u) {
            tt::sound_system(*(tt::ScriptManager *)u).render(out, n);
        }, &sm) != 0)
        plat_log(PLAT_LOG_WARN, "no audio output");

    // tests: autorun.txt in the data folder, lines "frame:lua code" run at that frame (as -x of the test
    // programs), e.g. "300:Game_New()" - the emulator runs New Game without touches
    // (TOMI_AUTORUN=<path from the data folder>: another file, e.g. ../../../../../tmp/x/autorun.txt -
    // a PC test that leaves the shared data folder alone)
    std::vector<std::pair<long, std::string>> autorun;
    const char *autorun_name = getenv("TOMI_AUTORUN") ? getenv("TOMI_AUTORUN") : "autorun.txt";
    if (PlatFile *af = plat_file_open(autorun_name)) {
        std::string text((size_t)plat_file_size(af), '\0');
        text.resize(plat_file_read(af, &text[0], text.size()));
        plat_file_close(af);
        size_t at = 0;
        while (at < text.size()) {
            size_t end = text.find('\n', at);
            if (end == std::string::npos) end = text.size();
            std::string line = text.substr(at, end - at);
            at = end + 1;
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            size_t c = line.find(':');
            if (c != std::string::npos && c > 0 && line[0] >= '0' && line[0] <= '9')
                autorun.push_back({std::atol(line.substr(0, c).c_str()), line.substr(c + 1)});
        }
        plat_log(PLAT_LOG_INFO, "autorun.txt: %zu lines", autorun.size());
    }

    // depth of field (render/dof.h): Settings > Graphics > Depth of Field (port_menu.h), remembered;
    // without a choice on the PC (the composite follows the PC's fx_depthoffield, RECON "Depth of
    // field, made usable"), off on the Vita (GPU time: r53d 48 -> 14 fps; Vita3K draws its composite
    // black). dof-on.txt / dof-off.txt in the data folder: that for this run (the menu can change it)
#ifdef __vita__
    tt::depth_of_field_load(false);
#else
    tt::depth_of_field_load(true);
#endif
    if (data_switch("dof-on.txt")) tt::depth_of_field_choose(true, false);
    if (data_switch("dof-off.txt")) tt::depth_of_field_choose(false, false);
    bool dof_on = tt::depth_of_field_chosen();
    ren.set_depth_of_field(dof_on);
    plat_log(PLAT_LOG_INFO, "depth of field %s", dof_on ? "on" : "off");
    // tests: pvrtc-off.txt in the data folder - the iPad's PVRTC textures decoded on the CPU, not by the GPU
    if (PlatFile *pf = plat_file_open("pvrtc-off.txt")) {
        plat_file_close(pf);
        gfx_gl_pvrtc_off = 1;
        plat_log(PLAT_LOG_INFO, "pvrtc-off.txt: PVRTC textures decoded on the CPU");
    }

    // the PC release's data (version 8 archives): its scripts are .lenc, encrypted with a key read
    // from the player's MonkeyIsland10<chapter>.exe (an encrypted archive has read it already)
    if (tt::meta_pc_layouts()) {
        std::string err;
        if (const int n = tt::lenc::init_from_data(&err)) {
            plat_log(PLAT_LOG_INFO, "PC data: scripts decrypted with the key from MonkeyIsland10%d.exe", n);
            sm.pc_platform = true;
        } else {
            plat_log(PLAT_LOG_ERROR, "PC data, but no MonkeyIsland10<n>.exe in the data folder or above it (%s)", err.c_str());
            return 1;
        }
    }

    sm.initialize();
    tt::load_preferences(sm);   // (the user's settings from the save folder, before the project script)
    sm.run_project_script();
    sm.request_load("_boot.lua");

    // the frame rate: Settings > Graphics > Frame Rate (the port's row, engine/script/port_menu.h):
    // Auto, 30 (the Vita's default) or 60 (the PC's), remembered in the save folder; fps30.txt or fps-auto.txt (or
    // TOMI_FPS_AUTO) in the data folder: that one for this run (the menu can still change it). The
    // game advances by the real time a frame took (clamped to 1/15 s, so a slow frame slows the game
    // rather than jumping it); autorun.txt's frame numbers stay in 1/30 s of game time
#ifdef __vita__
    tt::frame_rate_load(tt::kFrameRate30);   // (the Vita: a steady 30 unless chosen otherwise - 2026-12-22)
#else
    tt::frame_rate_load(tt::kFrameRate60);
#endif
    if (data_switch("fps30.txt")) {
        tt::frame_rate_choose(tt::kFrameRate30, false);
        plat_log(PLAT_LOG_INFO, "fps30.txt: a steady 30 for this run");
    } else if (getenv("TOMI_FPS_AUTO") || data_switch("fps-auto.txt")) {
        tt::frame_rate_choose(tt::kFrameRateAuto, false);
        plat_log(PLAT_LOG_INFO, "fps-auto.txt: 60, or an even 30 while the game cannot keep 45 (this run)");
    }
    int rate_shown = tt::frame_rate_choice();   // (the choice the loop runs; a new one is taken up below)
    int fps = rate_shown == tt::kFrameRate30 ? 30 : 60;
    int interval = 1;   // refreshes a picture stays
    auto set_interval = [&](int n) { interval = n; plat_video_interval(n); };
    set_interval(fps >= 60 ? 1 : 2);
    plat_log(PLAT_LOG_INFO, "frame rate: %s (target %d frames a second)", tt::frame_rate_name(rate_shown), fps);
    FpsOverlay overlay;
    // the frame counter in the corner: Settings > Graphics > FPS Counter (port_menu.h), remembered;
    // fps-hide.txt in the data folder: off for this run (the menu can still turn it on)
    tt::fps_counter_load(true);
    if (data_switch("fps-hide.txt")) tt::fps_counter_choose(false, false);
    double game_time = 0;        // (the update's; shown_time: as of the last sync, for the main thread's logs)
    double shown_time = 0;
    size_t next_auto = 0;
    std::sort(autorun.begin(), autorun.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    uint64_t t0 = plat_ticks_us(), last = t0;
    std::map<std::string, tt::Renderer::WalkClock> walks;
    bool running = true;

    // A frame's input and time, handed to the update (on whichever thread runs it): the events are
    // polled by the main thread (the window's), applied by the update - they call into the scripts.
    struct FrameIn {
        std::vector<PlatEvent> ev;
        int ww = 1, wh = 1;
        float lx = 0, ly = 0;   // the left stick (the Vita)
        float dt = 0;
        uint64_t us = 0;        // out: the update's time
    };
    FrameIn frame_in, work_in;   // (work_in: the one the update thread has)
    auto update_step = [&](FrameIn &fi) {
        for (const PlatEvent &e : fi.ev) {
            float vx = 0, vy = 0;
            to_viewport(e.x, e.y, fi.ww, fi.wh, world, vx, vy);
            switch (e.type) {
            case PLAT_EV_MOVE:
                input.set_cursor(vx, vy);
                input.queue(tt::InputSystem::kMouseMove, tt::InputSystem::kBegin);
                break;
            case PLAT_EV_DOWN:
                // (the right button: CIRCLE on the Vita, which skips a line through subtitle.imap. Logged with the maps
                // that are on, since a press no map takes leaves no other trace: seen on the Vita, 2026-12-24, lines
                // could no longer be skipped)
                if (e.button == 1) {
                    std::string on;
                    for (const auto &n : input.active_names()) on += " " + n;
                    plat_log(PLAT_LOG_DEBUG, "right button (CIRCLE): input maps on:%s", on.c_str());
                }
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
            case PLAT_EV_KEY_DOWN: input.key(e.key, tt::InputSystem::kBegin, sm); break;
            case PLAT_EV_KEY_UP: input.key(e.key, tt::InputSystem::kEnd, sm); break;
            default: break;
            }
        }
        // the left stick: the PC scripts' own stick walking (the Xbox 360 code they share): event 1024
        // (kEventCodeLeftStick) -> Game_OnLeftStick(event) -> DirectControl_SetJoystickDirection(
        // Vector(event.x, event.y, 0)) - each frame while it is pushed (y > 0 up, dead zone applied by
        // plat_poll_pad), and once centred (0, 0) when it is let go. (The menus, inventory and
        // dialogs have their own OnLeftStick handlers in their input maps.)
        // (Vita only: on the PC the platform maps W A S D to the stick, and the game reads those keys)
#ifdef __vita__
        {
            static bool stick_was = false;
            const bool on = fi.lx != 0.0f || fi.ly != 0.0f;
            if (on || stick_was) input.queue(1024, tt::InputSystem::kBegin, on ? fi.lx : 0.0f, on ? fi.ly : 0.0f);
            stick_was = on;
        }
#endif
        while (next_auto < autorun.size() && autorun[next_auto].first <= (long)(game_time * 30 + 0.5)) {
            const auto &x = autorun[next_auto++];
            plat_log(PLAT_LOG_INFO, "autorun, frame %ld (at %.1f s): %s", x.first, game_time, x.second.c_str());
            sm.execute(x.second);
        }
        uint64_t u0 = plat_ticks_us();
        sm.update(fi.dt);
        game_time += fi.dt;
        fi.us = plat_ticks_us() - u0;
    };
    tt::UpdateWorker worker([&] {
        tl_update = true;
        update_step(work_in);
    });
    if (mode == kOverlap && !worker.start()) {
        plat_log(PLAT_LOG_WARN, "update thread: cannot start - the copy, on one thread");
        mode = kSnapSerial;
    }
    if (mode != kOverlap) tl_update = true;   // (this thread runs the update)
    plat_log(PLAT_LOG_INFO, "frames: %s", mode == kSerial ? "serial.txt - one thread, drawn from the live game (the old way)"
                                         : mode == kSnapSerial ? "snap-serial.txt - one thread, drawn from the copy"
                                                               : "the update on its own thread, beside the drawing (from the copy)");
    // a picture the scripts asked for on the update thread (RenderFullscreenTexture)
    auto show_pending = [&] {
        std::string t;
        {
            std::lock_guard<std::mutex> g(g_fullscreen_lock);
            t.swap(g_fullscreen_pending);
        }
        if (!t.empty()) loading.show(t);
    };
    // the loading screen ends once the new location is drawn and runs smoothly: a scene opened since
    // the load began drawn
    auto new_location = [](uint32_t number, const std::string &name) {
        if (number <= g_loading_before) return false;
        const std::string n = tt::lower(name);
        return !(n.rfind("ui_", 0) == 0 || n.rfind("logic", 0) == 0 || n.rfind("fx_", 0) == 0 || n.rfind("inventory", 0) == 0);
    };
    std::vector<std::pair<uint32_t, std::string>> drawn_src;   // the last drawn scenes: their numbers and names
    auto check_location = [&] {
        if (!g_loading_mode || location_drawn) return;
        for (const auto &d : drawn_src) {
            if (!new_location(d.first, d.second)) continue;
            location_drawn = true;
            smooth_time = 0;   // (from its first frames on)
            plat_log(PLAT_LOG_INFO, "loading screen: %s drawn", d.second.c_str());
            break;
        }
    };
    bool log_due = false;   // (the update thread: the frame-rate log waits for the sync point - profile_report)
    for (long f = 0; running; f++) {
        int ww = 1, wh = 1;
        plat_video_drawable_size(&ww, &wh);
        PlatEvent ev[64];
        int n = plat_poll_events(ev, 64);
        frame_in.ev.clear();
        for (int k = 0; k < n; k++) {
            if (ev[k].type == PLAT_EV_QUIT) running = false;
            else frame_in.ev.push_back(ev[k]);
        }
        if (sm.quit_requested) running = false;   // (EngineQuit: Quit -> Yes in the menu)
        frame_in.ww = ww;
        frame_in.wh = wh;
#ifdef __vita__
        {
            PlatPad pad{};
            plat_poll_pad(&pad);
            frame_in.lx = pad.axis[0];
            frame_in.ly = pad.axis[1];
        }
#endif

        uint64_t now = plat_ticks_us();
        float dt = (float)(now - last) / 1e6f;
        if (f > 0 && dt > 0.07f)   // (a long frame: the game clock below loses what passes 1/15 s)
            plat_log(PLAT_LOG_INFO, "long frame: %.0f ms (game time %.1f s)", dt * 1000, shown_time);
        last = now;
        if (dt < 1.0f / 240) dt = 1.0f / 240;
        smooth_frames = dt < 0.07f ? smooth_frames + 1 : 0;
        smooth_time = dt < 0.07f ? smooth_time + dt : 0;
        calm_time = dt < 0.25f ? calm_time + dt : 0;
        location_wait = location_drawn ? location_wait + dt : 0;
        if (smooth_frames >= 30) g_loading_armed = true;
        // (up to 0.5 s a frame: with 1/15 s, a few long frames - LeChuck's line starting at a camera
        // cut, ~0.8 s in three - left the game clock behind the sounds and the mixer jumped them all
        // back: "monkey" twice, r39)
        if (dt > 0.5f) dt = 0.5f;
        // (under the loading screen the clock all but stops, as the original's while it loads: r41
        // ran ~9 s of the opening hidden with the 0.5 s cap)
        if (g_loading_mode && dt > 1.0f / 30) dt = 1.0f / 30;
        if (f == 0) dt = 1.0f / fps;
        // tests: TOMI_FIXED_FPS=30 - every frame counts 1/30 s of game time however long it took (a
        // slow software OpenGL then plays what the Vita plays, frame by frame, and twice the same)
        static const float fixed_dt = [] { const char *v = getenv("TOMI_FIXED_FPS"); return v && atof(v) > 0 ? 1.0f / (float)atof(v) : 0.0f; }();
        if (fixed_dt > 0) dt = fixed_dt;
        // ... and TOMI_MAX_FRAMES=n: the program ends after n frames
        static const long max_frames = [] { const char *v = getenv("TOMI_MAX_FRAMES"); return v ? atol(v) : 0L; }();
        if (max_frames > 0 && f >= max_frames) running = false;
        frame_in.dt = dt;
        if ((clock_part += dt) >= 1) { clock_part = 0; tt::g_use_clock.fetch_add(1); }

        uint64_t u0 = plat_ticks_us(), update_us = 0;
        if (mode == kOverlap) {
            // the update started last frame, beside its drawing: waited for here (the loading screen
            // turned meanwhile when its loads ask for it)
            {
                tt::ProfileScope pw("update wait");
                while (!worker.wait(50000)) {
                    show_pending();
                    if (g_loading_mode && g_spin_wanted.exchange(false)) loading.spin();
                }
            }
            update_us = work_in.us;
        } else {
            update_step(frame_in);
            update_us = frame_in.us;
        }
        // ---- the sync point: no update runs until the next starts below ----
        if (sound_by_frame) {
            static std::vector<int16_t> out;
            const int n = (int)(tt::SoundSystem::kRate * dt + 0.5f);
            out.resize((size_t)n * 2);
            tt::sound_system(sm).render(out.data(), n);
        }
        show_pending();
        g_spin_wanted = false;
        if (g_loading_began.exchange(false)) smooth_time = 0;
        shown_time = game_time;
        {   // a long frame's own breakdown (sync point to sync point): what the one-second averages hide -
            // a Vita log had 530 / 547 ms frames with nothing else said (game time 233.2 s, 401.5 s)
            static uint64_t last_sync = 0;
            const uint64_t t = plat_ticks_us();
            const std::string since = tt::profile_since_last();
            if (last_sync && t - last_sync > 70000)
                plat_log(PLAT_LOG_INFO, "  long frame %.0f ms (sync to sync), timed (ms): %s", (t - last_sync) / 1000.0, since.c_str());
            last_sync = t;
        }
        if (log_due) {   // (the last frame's: the update thread's timers are taken only now)
            log_due = false;
            plat_log(PLAT_LOG_INFO, "fps %d, update %.1f ms, draw %.1f ms (game time %.0f s)", overlay.fps(),
                     overlay.update_ms(), overlay.draw_ms(), shown_time);
            plat_log(PLAT_LOG_INFO, "  per frame (ms): %s", tt::profile_report(overlay.fps()).c_str());
        }
        if (mode == kOverlap) check_location();   // (the scenes the last frame drew)
        // what the interface opens in play - the close look at an item, the map, a question - and the items' pictures are loaded once, in
        // the background while the title menu is up, and stay (Renderer::keep)
        static bool kept = false;
        if (!kept && world.find_scene("ui_menu.scene")) {
            kept = true;
            ren.keep({"ui_examine.scene", "ui_map.scene", "ui_dialogbox.scene", "ui_dialog_base.scene", "ui_joymouse.scene"},
                     res.names("ui_item_", ".d3dtx"));
            tt::read_ahead_interface(res);
        }
        uint64_t u1 = plat_ticks_us();

        if (copy) {
            const int bad = copy->take(sm, ren, snap_check);
            if (bad) {
                static int checks_bad = 0;
                if (checks_bad++ < 20) plat_log(PLAT_LOG_WARN, "snapshot check: %d differences (game time %.1f s)", bad, shown_time);
            }
        } else {
            walks.clear();
            for (const auto &s : tt::footstep_system(sm).states()) walks[s.first] = {s.second.time, s.second.contribution};
            ren.set_clocks(sm.total_time(), &walks);
        }
        std::vector<tt::Scene *> scenes;
        for (auto &s : draw_world.scenes())
            if (s->drawable()) scenes.push_back(s.get());   // (Scene::drawable: a new location's first frames wait)
        std::stable_sort(scenes.begin(), scenes.end(), [](tt::Scene *a, tt::Scene *b) { return a->priority < b->priority; });
        // location changes free what the scenes left behind use (Renderer::release_unused): while the
        // loading screen is up, once the new location's own scene can be drawn (the drawing's copy then has what it
        // shows), and once more when it ends. So what both places use stays - half of a jungle place, coming from another -
        // and is not read again: it all went as soon as the old scenes had closed (free-at-once.txt / TOMI_FREE_AT_ONCE=1: as before)
        static std::vector<uint32_t> released_for, known;   // (the scenes' numbers)
        auto release_if_changed = [&](bool force) {
            std::vector<uint32_t> now;
            std::vector<tt::Scene *> open;
            for (auto &s : draw_world.scenes()) { now.push_back(s->number); open.push_back(s.get()); }
            if (!force && now == released_for) return;
            static const bool at_once = getenv("TOMI_FREE_AT_ONCE") != nullptr || data_switch("free-at-once.txt");
            if (now != known) ren.scenes_changed(open);
            known = now;
            if (!force && !at_once) {
                bool there = false;
                for (tt::Scene *s : scenes) there = there || new_location(s->number, s->name);
                if (!there && plat_video_memory_free() >= ((size_t)32 << 20)) return;
            }
            released_for = now;
            // (vitaGL gives the memory of what was drawn lately back four pictures later: the new location's first pictures, those that
            // are seen, then found the fast video memory still taken and went into the slower main memory)
            if (ren.release_unused(open) && !force && !at_once) {
                plat_video_interval(0);   // (one behind the other)
                for (int k = 0; k < 5; k++) loading.again();
                plat_video_interval(interval);
            }
            char line[256];
            plat_video_memory_line(line, sizeof line);
            plat_log(PLAT_LOG_INFO, "  memory now: %s", line);
            // what else holds the C heap (never freed): parsed clips, skeletons, chores, property sets, Lua
            size_t clips = 0, clip_bytes = 0, skels = 0;
            tt::anim_cache_stats(clips, clip_bytes, skels);
            plat_log(PLAT_LOG_INFO, "  kept: %zu clips (%.1f MB of keys), %zu skeletons, %zu chores, %zu property sets",
                              clips, clip_bytes / 1048576.0, skels, world.chore_data_count(), world.props().size());
        };
        if (g_loading_mode) release_if_changed(false);
        // the loading screen ends once the new location is drawn and runs smoothly (half a second of
        // frames under 70 ms; a whole one before 2026-12-24, TOMI_LOADING_SECOND=1): r40 turned it off
        // on the menu's last smooth frames, and the opening's
        // first frame then took 5 s in plain view. Meanwhile the game draws as usual (its first draws load
        // the scene's meshes and textures, the ring turning at those loads), only not shown.
        // ... or after 4 s of it drawn, smooth or not: Flotsam's beach (its stalls) never gave a smooth
        // second, and the loading screen stayed for good. TOMI_LOADING_WAIT_SMOOTH=1: as before
        // ... or 1.5 s after it was drawn when no frame of the last half second took a quarter of one:
        // the frames under the loading screen run slower than the same frames after it (a Vita
        // play6, the jungle: ~100 ms each until it went off, ~33 ms from the next one on), so a
        // smooth second never came and every load showed the loading screen 4 s longer than needed
        static const bool wait_smooth = getenv("TOMI_LOADING_WAIT_SMOOTH") != nullptr;
        static const float smooth_enough = getenv("TOMI_LOADING_SECOND") || wait_smooth ? 1.0f : 0.5f;
        const bool calm = location_wait >= 1.5f && calm_time >= 0.5f;
        const bool waited = !wait_smooth && (location_wait >= 4.0f || calm);
        // (no new location drawn, and nothing loaded either for 8 s: what this waits for does not come)
        const bool in_vain = g_loading_mode && !location_drawn && smooth_time >= 8.0f;
        if (g_loading_mode && (in_vain || (location_drawn && (smooth_time >= smooth_enough || waited))) && !tt::loading_call_active()) {
            g_loading_mode = false;
            location_drawn = false;
            loading.release();
            if (in_vain) plat_log(PLAT_LOG_WARN, "loading screen: off (no new location drawn, nothing loaded for 8 s)");
            else if (!waited || smooth_time >= smooth_enough) plat_log(PLAT_LOG_INFO, "loading screen: off");
            else if (location_wait < 4.0f) plat_log(PLAT_LOG_INFO, "loading screen: off (%.1f s after the location was drawn, no frame over 250 ms)", location_wait);
            else plat_log(PLAT_LOG_INFO, "loading screen: off (4 s after the location was drawn, not smooth)");
            release_if_changed(true);
            // the animations the places left behind used (the C heap: 71 MB of clips at the dock)
            // - only when the heap is getting short (under 56 MB left): every animation freed is read
            // again when a scene uses it, mid-play (0.3 - 0.4 s frames on the Vita, 2026-12-18)
            static const bool keep_anims = getenv("TOMI_KEEP_ANIMS") != nullptr || data_switch("keep-anims.txt");
            static const bool flush_always = getenv("TOMI_FLUSH_ANIMS") != nullptr || data_switch("flush-anims.txt");
            // ... and then only the ones used longest ago, and as much of them as is missing to 60 MB (a gap between blocks
            // counts half in plat_heap_free: twice that), nothing that was asked for since the loading began; all of them
            // below 32 MB. flush-all.txt / TOMI_FLUSH_ALL=1: all of them under 56 MB, as before
            static const bool flush_all = getenv("TOMI_FLUSH_ALL") != nullptr || data_switch("flush-all.txt");
            const size_t left = plat_heap_free_now();
            const size_t want = flush_always || flush_all || left < ((size_t)32 << 20) ? 0 : 2 * (((size_t)60 << 20) - std::min(left, (size_t)59 << 20));
            if (!keep_anims && !flush_always && left >= ((size_t)56 << 20))
                plat_log(PLAT_LOG_INFO, "location change: the animations kept (%.0f MB of the heap left)", left / 1048576.0);
            else if (!keep_anims) {
                const uint64_t f0 = plat_ticks_us();
                std::set<std::string> roots;
                for (tt::World *wp : {&world, &draw_world}) {
                    for (const auto &c : wp->controllers()) roots.insert(c->chore);
                    for (const auto &kv : wp->idle_controllers) if (kv.second) roots.insert(kv.second->chore);
                    for (const auto &c : wp->retired_idles) if (c) roots.insert(c->chore);
                    for (const auto &s : wp->scenes())
                        for (const auto &a : s->agents) roots.insert(a->idle_chore);
                }
                size_t fc = 0, fl = 0, fb = 0;
                tt::flush_anim_caches(roots, fc, fl, fb, want, g_loading_clock);
                char line[256];
                plat_video_memory_line(line, sizeof line);
                plat_log(PLAT_LOG_INFO, "location change: freed %s%zu chores and %zu clips (%.1f MB of keys) in %.0f ms (%.0f MB of the heap left, now %.0f); %s",
                         want ? "the oldest " : "", fc, fl, fb / 1048576.0, (plat_ticks_us() - f0) / 1000.0, left / 1048576.0,
                         plat_heap_free_now() / 1048576.0, line);
            }
            char blocks[160];
            plat_blocks_line(blocks, sizeof blocks);
            if (blocks[0]) plat_log(PLAT_LOG_INFO, "%s", blocks);
        }
        const bool hide = g_loading_mode;
        // the next update starts now, beside this frame's drawing (the copy is taken) - unless the
        // property sets' structure changed (a shot change, new agents): then both threads rebuild
        // their remembered lookups and lists, and on the Vita two such rebuilds side by side each
        // took ~2.5 x as long (memory: r46p, frames of ~0.8 s where one after the other gave ~0.4);
        // that update starts after this frame is drawn. tandem.txt: always side by side.
        static const bool tandem = data_switch("tandem.txt");
        bool start_late = false;
        if (mode == kOverlap) {
            std::swap(work_in, frame_in);
            // (only when the copy's lookups are all made again: a new set nothing inherits from - the
            // beach's and dock's 20 infected-hand effects, one every other frame - only moves the shape
            // count, and those frames started late too, 0.15 - 0.5 s each for seconds; play5 log)
            start_late = !tandem && copy->mirror().stats().full && copy->mirror().stats().bumped;
            if (!start_late) worker.run();
            else plat_log(PLAT_LOG_DEBUG, "update after the drawing (the property sets' structure changed)");
        }

        // (the Vita: the last frame drawn first) - at the first scene's GPU work, after its lists and
        // preparing (Renderer::gl_begin), or before a texture / mesh upload. early-sync.txt in the data
        // folder: here, before all drawing, as before. (The "stale tiles" that wait was added for, and
        // the split pictures with it moved, were the screenshots: ssh-vita's capture copies a buffer
        // the game draws into meanwhile - watched on the screen, 2026-12-15, no split.)
        static const bool early_sync = [] {
            PlatFile *f = plat_file_open("early-sync.txt");
            if (f) plat_file_close(f);
            if (f) plat_log(PLAT_LOG_INFO, "early-sync.txt: the GPU wait before all drawing, the old order");
            return f != nullptr;
        }();
        if (early_sync) { tt::ProfileScope ps("GPU sync"); plat_video_sync(); }
        else ren.set_gpu_wait([] { tt::ProfileScope ps("GPU sync"); plat_video_sync(); });
        if (g_loading_mode) {   // a new location: everything its scenes need, before their first picture
            std::vector<tt::Scene *> all = scenes;
            for (auto &s : draw_world.scenes()) if (s->hidden) all.push_back(s.get());   // (the inventory, the examine view ...)
            ren.load_ahead(all);
        } else {
            // a scene opened in play, or agents the scripts made: the same (the map's 29 models and their
            // pictures were read one by one at its first picture, 1.7 s on the Vita).
            // The hidden ones (the inventory, the examine view) a little a frame instead: preload_hidden.
            // TOMI_PLAY_LOAD_SINGLE=1 (or TOMI_LOAD_AHEAD_LOADING_ONLY=1): as before
            static const bool single = getenv("TOMI_PLAY_LOAD_SINGLE") != nullptr || getenv("TOMI_LOAD_AHEAD_LOADING_ONLY") != nullptr;
            if (!single) ren.load_ahead(scenes);
        }
        {   // ... and what is hidden now and shown later: in the background, taken over bit by bit (render/later_loads.h)
            std::vector<tt::Scene *> open;
            for (auto &s : draw_world.scenes()) open.push_back(s.get());
            ren.load_later(open, g_loading_mode);
        }
        // hidden scenes read ahead (Renderer::preload_hidden) - before the drawing, with what the shown ones still
        // have to load (Renderer::preload_first)
        std::vector<tt::Scene *> hidden;
        for (auto &s : draw_world.scenes()) if (s->hidden) hidden.push_back(s.get());
        static const bool preload_between = getenv("TOMI_PRELOAD_BETWEEN") != nullptr;
        if (!preload_between) ren.preload_first(scenes, hidden);
        bool first = true;
        int f_sets = 0, f_tris = 0, f_skinned = 0;   // this frame's draws over all scenes (for the log)
        for (tt::Scene *s : scenes) {
            ren.draw_scene(*s, ww, wh, first);
            first = false;
            f_sets += ren.stats().sets;
            f_tris += ren.stats().triangles;
            f_skinned += ren.stats().skinned;
        }
        ren.run_gpu_wait();   // (no scene began GPU work)
        if (preload_between) ren.preload_hidden(hidden);
        if (!first) ren.draw_cursor(ww, wh, input.cursor_x(), input.cursor_y());   // (a held inventory item)
        drawn_src.clear();
        for (tt::Scene *s : scenes) drawn_src.push_back({s->number, s->name});
        if (mode != kOverlap) check_location();
        if (first) { glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT); }
        if (tt::fps_counter_shown()) overlay.draw(ww, wh);
#ifndef __vita__
        test_frame(f, ww, wh);
#endif
        uint64_t p0 = plat_ticks_us();
        if (hide) loading.spin();   // (the game's frame not shown)
        else plat_video_present();
        uint64_t d1 = plat_ticks_us();
        tt::profile_add("present (GPU wait)", d1 - p0);
        // Auto (Settings > Graphics > Frame Rate, or fps-auto.txt): 60 while the game keeps up, an
        // even 30 (every second refresh) while it does not - 30 - 39 fps changes between one and two
        // refreshes a picture and looks uneven (a deck play-through, 2026-12-16: "stuttering").
        // Down when a second ran under 45 fps twice in a row; back up when the frames' own work (the
        // drawing before the present, the update) stayed under 13 ms for a while - 3 s the first
        // time, that while doubling (to 60 s) each time it had to come down again (the graphics
        // chip's share is hidden at 30). 30: every second refresh; 60: every refresh.
        // (Seconds with the loading screen are not judged, and a new location starts afresh: each load had counted as
        // coming down again, and after a handful of them a minute of light frames was asked for)
        static uint64_t auto_work_us = 0, auto_upd_us = 0;
        static int auto_frames = 0, auto_interval = 1, auto_slow = 0, auto_fast = 0, auto_need = 3, auto_downs = 0;
        static bool auto_loading = false;
        auto_loading = auto_loading || hide;
        if (tt::depth_of_field_chosen() != dof_on) {   // (chosen in the menu: from the next frame on)
            dof_on = tt::depth_of_field_chosen();
            ren.set_depth_of_field(dof_on);
            plat_log(PLAT_LOG_INFO, "depth of field %s (game time %.0f s)", dof_on ? "on" : "off", shown_time);
        }
        if (tt::frame_rate_choice() != rate_shown) {   // (chosen in the menu: from the next frame on)
            rate_shown = tt::frame_rate_choice();
            fps = rate_shown == tt::kFrameRate30 ? 30 : 60;
            auto_interval = fps >= 60 ? 1 : 2;
            set_interval(auto_interval);
            auto_work_us = auto_upd_us = 0;
            auto_frames = auto_slow = auto_fast = auto_downs = 0;
            auto_need = 3;
            plat_log(PLAT_LOG_INFO, "frame rate: %s (target %d frames a second; game time %.0f s)",
                     tt::frame_rate_name(rate_shown), fps, shown_time);
        }
        const bool fps_auto = rate_shown == tt::kFrameRateAuto;
        if (fps_auto) {
            auto_work_us += p0 - u1;
            auto_upd_us += update_us;
            auto_frames++;
        }
        if (start_late) worker.run();   // (see above: its update after this drawing)
        // test: gpu-time.txt in the data folder (or TOMI_GPU_TIME): wait for the graphics chip right
        // after the frame is handed over and time it - on the Vita's tile-based chip most of a frame's
        // work starts there, so "GPU frame" is close to its whole cost (frames run one after another
        // then: the fps drops; for measuring which parts cost the chip, not for play)
        static const bool gpu_time = [] {
            if (getenv("TOMI_GPU_TIME")) return true;
            PlatFile *f = plat_file_open("gpu-time.txt");
            if (f) plat_file_close(f);
            if (f) plat_log(PLAT_LOG_INFO, "gpu-time.txt: the graphics chip waited for after each frame (\"GPU frame\")");
            return f != nullptr;
        }();
        if (gpu_time) { tt::ProfileScope pg("GPU frame"); plat_video_sync(); }
        // (update: the update's own time - beside the drawing when it runs on its thread; draw: from
        // the sync point to the present, the copy included)
        (void)u0;
        if (overlay.frame(d1, update_us, d1 - u1))
        {
            if (fps_auto && auto_frames > 0) {
                const float work = (float)auto_work_us / auto_frames / 1000.0f, upd = (float)auto_upd_us / auto_frames / 1000.0f;
                auto_work_us = auto_upd_us = 0;
                auto_frames = 0;
                if (auto_loading) {
                    auto_loading = hide;
                    auto_slow = auto_fast = auto_downs = 0;
                    auto_need = 3;
                } else if (auto_interval == 1) {
                    auto_slow = overlay.fps() < 45 ? auto_slow + 1 : 0;
                    if (auto_slow >= 2) {
                        auto_interval = 2;
                        auto_slow = auto_fast = 0;
                        if (auto_downs++ > 0) auto_need = std::min(auto_need * 2, 60);   // (it came down again)
                        set_interval(2);
                        plat_log(PLAT_LOG_INFO, "fps-auto: 30 (game time %.0f s; back to 60 after %d s of light frames)", shown_time, auto_need);
                    }
                } else {
                    auto_fast = (work < 13.0f && upd < 13.0f) ? auto_fast + 1 : 0;
                    if (auto_fast >= auto_need) {
                        auto_interval = 1;
                        auto_fast = 0;
                        set_interval(1);
                        plat_log(PLAT_LOG_INFO, "fps-auto: 60 (game time %.0f s; work %.1f ms, update %.1f ms)", shown_time, work, upd);
                    }
                }
            }
            if (mode == kOverlap) {
                log_due = true;
            } else {
                plat_log(PLAT_LOG_INFO, "fps %d, update %.1f ms, draw %.1f ms (game time %.0f s)", overlay.fps(),
                         overlay.update_ms(), overlay.draw_ms(), shown_time);
                plat_log(PLAT_LOG_INFO, "  per frame (ms): %s", tt::profile_report(overlay.fps()).c_str());
            }
            plat_log(PLAT_LOG_INFO, "  last frame: %d draws, %d skinned meshes, %d triangles", f_sets, f_skinned, f_tris);
        }

        if (f % 1800 == 0) {   // now and then: how the memory looks (Vita: heap and vitaGL's pools)
            char line[256];
            plat_video_memory_line(line, sizeof line);
            if (line[0]) plat_log(PLAT_LOG_INFO, "frame %ld: %s", f, line);
        }
        // faster than the target (no vsync, e.g. a hidden window): wait for the frame's time
        sleep_until_us(last + 1000000 / fps);
    }
    worker.stop();   // (the last update finished before anything goes)
    plat_log(PLAT_LOG_INFO, "%d script errors", sm.errors());
    plat_save_flush();   // (a save still being written in the background)
    plat_audio_close();
    plat_video_shutdown();
#ifdef __vita__
    const bool again = episodes.size() > 1 && sm.quit_requested;
    if (again) plat_log(PLAT_LOG_INFO, "back to the choice of the chapter: the program starts anew");
    plat_vita_log_close();   // (the last buffered lines to the card)
    // Quit in the menu leaves the chapter, not the program, when there are several (there CIRCLE leaves the program).
    // The system starts the program anew, with nothing left of the chapter in memory; it comes back only when it cannot
    if (again) sceAppMgrLoadExec("app0:eboot.bin", nullptr, nullptr);
#endif
    return 0;
}
