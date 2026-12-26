// Runs the game's scripts headless: mounts the archives, starts a script (default _boot.lua) and
// updates the script threads for some frames at 30 fps. Prints the console output, script errors
// and, at the end, the API functions the scripts called that are not ported yet (by calls).
//   script_run <data root> <archive>... [-s script.lua] [-f frames] [-x frame:lua code]...
//              [--fps n] [--pc MonkeyIsland101.exe]
// -x runs a piece of Lua as a script thread at that frame (e.g. -x 200:Game_New()).
// --every n:code runs it every n frames.
// --play tests/port/player.lua: an automatic player goes through the whole of chapter 1 with clicks (see there).
// TOMI_API_LOG=<file> writes every script-API call in the oracle's format (script/api_log.h).
// --pc: PC data (comparisons with the PC oracle): .lenc scripts decrypted with the key read from
// the given exe (script/lenc.h), and the scripts are told they run on PC. --fps: updates a second
// (default 30; the PC oracle runs at 60).
// -a out.wav records the sound mix (44.1 kHz stereo) from frame 0 to the end; -a - mixes it and keeps nothing: the log
// says where it was cut off at full scale (a whole chapter's sound).
// -p plays it through the speakers instead, running at real time (--fps frames a second).
// -i frame:code:type:x:y moves the cursor to (x, y) (0..1) and queues an input event there, e.g.
//    -i 4500:768:0:0.5:0.6 -i 4502:768:1:0.5:0.6 (a left click; codes in input/input.h).
// --decrypt <dir>: with --pc, writes every .lenc script decrypted (Lua 5.1 bytecode, for
//    tools/formats/luac51.py dis) as <dir>/<name>.lua, then stops. For reading only (tmp/, not git).
// --saves <folder>: the save-game folder (default "saves" in the working folder).
// --mem <frames>: the C heap in use and its area every that many frames (leaks: the growth while nothing
//    changes; a 32-bit build counts as the Vita does).
// --dump frame:file writes the world's state after that frame (scenes, agents' places and flags,
// the Lua globals holding numbers, strings and booleans, the game mode, dialog item state and
// the run-time property sets): two dumps compared show what a save + load changed.
// Save / load round trip (docs/script-system.md): -x "4500:SaveGame('rt')" --dump 4501:a.txt in one
// run, -x "300:LoadGame('rt')" --dump <frame>:b.txt in another, then compare a.txt and b.txt.
#include <algorithm>
#include <map>
#include <chrono>
#include <thread>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#if defined(__GLIBC__)
#include <malloc.h>
#endif

#include "platform.h"
#include "props/property_set.h"
#include "resource.h"
#include "scene/world.h"
#include "anim/pose.h"
#include "script/api_log.h"
#include "input/input.h"
#include "script/lenc.h"
#include "script/script_manager.h"
#include "sound/sound_system.h"
#include "dialog/dialog_manager.h"
#include "meta/meta.h"

extern "C" {
#include "lua.h"
}

namespace {

std::string value_text(const tt::MetaValue &v) {
    char b[64];
    switch (v.kind) {
    case tt::MetaValue::Int: case tt::MetaValue::Bool: snprintf(b, sizeof b, "%lld", (long long)v.i); return b;
    case tt::MetaValue::Sym: snprintf(b, sizeof b, "sym:%016llx", (unsigned long long)v.i); return b;
    case tt::MetaValue::Float: snprintf(b, sizeof b, "%.4f", v.f); return b;
    case tt::MetaValue::Str: case tt::MetaValue::Handle: return "\"" + v.s + "\"";
    default: {
        std::string s = "[";
        for (size_t i = 0; i < v.items.size(); i++) s += (i ? " " : "") + value_text(v.items[i]);
        return s + "]";
    }
    }
}

void dump_state(tt::ScriptManager &sm, tt::World &world, const std::string &path) {
    FILE *f = fopen(path.c_str(), "w");
    if (!f) { fprintf(stderr, "--dump: cannot write %s\n", path.c_str()); return; }
    for (auto &sc : world.scenes()) {
        fprintf(f, "scene %s hidden %d agents %zu\n", sc->name.c_str(), sc->hidden, sc->agents.size());
        for (auto &a : sc->agents) {
            tt::Transform t = tt::world_transform(a.get());
            fprintf(f, "agent %s pos %.3f %.3f %.3f rot %.3f %.3f %.3f %.3f hidden %d selectable %d parent %s\n",
                    a->name.c_str(), t.trans.x, t.trans.y, t.trans.z, t.rot.x, t.rot.y, t.rot.z, t.rot.w, a->hidden,
                    a->selectable, a->parent ? a->parent->name.c_str() : "-");
        }
    }
    if (lua_State *L = sm.state()) {
        std::map<std::string, std::string> g;
        lua_pushnil(L);
        while (lua_next(L, LUA_GLOBALSINDEX)) {
            if (lua_type(L, -2) == LUA_TSTRING) {
                std::string k = lua_tostring(L, -2), v;
                int t = lua_type(L, -1);
                if (t == LUA_TNUMBER) { char b[64]; snprintf(b, sizeof b, "%.6g", lua_tonumber(L, -1)); v = b; }
                else if (t == LUA_TSTRING) v = "\"" + std::string(lua_tostring(L, -1)) + "\"";
                else if (t == LUA_TBOOLEAN) v = lua_toboolean(L, -1) ? "true" : "false";
                if (!v.empty()) g[k] = v;
            }
            lua_pop(L, 1);
        }
        for (auto &kv : g) fprintf(f, "global %s = %s\n", kv.first.c_str(), kv.second.c_str());
        lua_getglobal(L, "Game_GetMode");
        if (lua_isfunction(L, -1) && lua_pcall(L, 0, 1, 0) == 0) fprintf(f, "Game_GetMode() = %s\n", lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_settop(L, 0);
    }
    tt::DialogSystem &dlg = tt::dialog_system(sm);
    for (auto &it : dlg.saved_items()) {
        fprintf(f, "dialog item %s current %d visible %d played", it.key.c_str(), it.current, it.visible);
        for (int x : it.played) fprintf(f, " %d", x);
        fprintf(f, " used");
        for (uint32_t x : it.used) fprintf(f, " %u", x);
        fprintf(f, "\n");
    }
    for (auto &kv : dlg.logic.inactive_rules()) fprintf(f, "inactive rule %s\n", kv.first.c_str());
    for (auto &kv : world.tex_xforms) {   // (what chores have shifted, scaled, faded or put in place of others)
        const tt::TexXform &x = kv.second, none;
        if (x.xlate[0] != none.xlate[0] || x.xlate[1] != none.xlate[1] || x.scale[0] != none.scale[0] || x.scale[1] != none.scale[1] || x.rotate != none.rotate ||
            x.alpha != none.alpha || !x.replace.empty())
            fprintf(f, "picture %s: moved %.3f %.3f scaled %.3f %.3f turned %.1f alpha %.3f instead '%s'\n", kv.first.c_str(), x.xlate[0], x.xlate[1], x.scale[0], x.scale[1],
                    x.rotate, x.alpha, x.replace.c_str());
    }
    for (auto &sc : world.scenes())
        for (auto &a : sc->agents) {
            for (auto &kv : a->texture_overrides) fprintf(f, "picture of %s: %s -> '%s'\n", a->name.c_str(), kv.first.c_str(), kv.second.c_str());
            if (!a->texture_override_all.empty()) fprintf(f, "every picture of %s: %s\n", a->name.c_str(), a->texture_override_all.c_str());
        }
    for (auto &sc : world.scenes()) {   // (the floor one walks on, and its pieces that scripts have switched off)
        if (sc->walkboxes.empty()) continue;
        std::string n = tt::lower(sc->walkboxes), off;
        auto it = world.floors().find(n);
        if (it != world.floors().end() && it->second)
            for (size_t i = 0; i < it->second->tris.size(); i++) if (!it->second->enabled((int)i)) off += " " + std::to_string(i);
        fprintf(f, "floor of %s: %s, off:%s\n", sc->name.c_str(), n.c_str(), off.c_str());
    }
    for (auto &kv : world.props().sets()) {
        const tt::PropertySet &ps = *kv.second;
        if (!((ps.origin == tt::PropertySet::Runtime && !ps.keys().empty()) || (ps.origin == tt::PropertySet::File && ps.dirty)))
            continue;
        fprintf(f, "props %s (%s)\n", ps.name.c_str(), ps.origin == tt::PropertySet::File ? "file" : "runtime");
        std::vector<std::string> lines;
        for (auto &k : ps.keys()) {
            char b[32];
            snprintf(b, sizeof b, "%016llx", (unsigned long long)k.crc);
            lines.push_back("  " + (k.name.empty() ? std::string(b) : k.name) + " = " + value_text(k.value));
        }
        std::sort(lines.begin(), lines.end());
        for (auto &l : lines) fprintf(f, "%s\n", l.c_str());
    }
    fclose(f);
    printf("state written to %s\n", path.c_str());
}

void print_heap(int frame, float t) {
#if defined(__GLIBC__)
    struct mallinfo2 mi = mallinfo2();
    printf("heap: frame %d (%.0f s): %.2f MB used, area %.2f MB, %zu free pieces\n", frame, t,
           (double)(mi.uordblks + mi.hblkhd) / 1048576.0, (double)(mi.arena + mi.hblkhd) / 1048576.0, (size_t)mi.ordblks);
#else
    (void)frame; (void)t;
#endif
}

}  // namespace

// For scripts given with -x, --every or --play (tests/port/player.lua): TestInput(code, type, x, y) - what a player's click
// or key does (code 768: the left button, type 0 down / 1 up; x, y in the picture, 0 .. 1), as -i, but from
// inside the game; TestPick(x, y) - the name of what a click there would hit ("" nothing);
// TestKeep(name [, text]) - a text kept outside the scripts (a location change can make their state new);
// TestEnd() - the run ends here, not after all its updates.
static bool g_end = false;
static int test_end(lua_State *) { g_end = true; return 0; }
static tt::ScriptManager *g_sm;
// Nothing is drawn here, so nobody finds the bones that things hang on (Renderer::note_bones). For things posed by one
// bare animation and nothing else - the locket of chapter 3 - it is done here.
static void note_simple_bones(tt::World &w) {
    static const uint64_t kIdle = tt::crc64("Walk Animation - Idle"), kSkel = tt::crc64("Skeleton File");
    std::vector<tt::Transform> now;
    for (const auto &s : w.scenes()) for (const auto &up : s->agents) {
        tt::Agent *a = up.get(), *p = a->parent;
        if (!a->attach_node || !p) continue;
        const auto *idle = p->props->find(kIdle, w.props()), *sk = p->props->find(kSkel, w.props());
        const tt::MetaValue *anim = idle ? idle->value.member("mhAnim") : nullptr;
        if (!anim || anim->s.empty() || !sk || sk->value.s.empty()) continue;
        const tt::SkeletonData *skel = tt::load_skeleton(w.resources(), sk->value.s);
        const tt::AnimClip *clip = tt::load_clip(w.resources(), anim->s);
        const int b = skel && clip ? skel->index(a->attach_node) : -1;
        if (b < 0) continue;
        tt::pose(*skel, *clip, 0, now);
        a->bone_at = now[(size_t)b];
        a->bone_node = a->attach_node;
        a->bone_parent = p;
    }
}

static int test_input(lua_State *L) {
    const int code = (int)lua_tointeger(L, 1), type = (int)lua_tointeger(L, 2);
    const float x = (float)lua_tonumber(L, 3), y = (float)lua_tonumber(L, 4);
    note_simple_bones(g_sm->world());
    tt::InputSystem &in = tt::input_system(*g_sm);
    if (code >= 768 && code <= 772) in.pointer(code, type, x, y, *g_sm);
    else { in.set_cursor(x, y); in.key(code, type, *g_sm); }
    return 0;
}
static int test_selectable(lua_State *L) {   // TestSelectable(agent's name): shown and clickable, wherever the camera looks
    tt::Agent *a = g_sm->world().find_agent(lua_tostring(L, 1) ? lua_tostring(L, 1) : "");
    lua_pushboolean(L, a && !a->hidden && a->props->has_parent("module_selectable.prop", g_sm->world().props()) && tt::game_selectable(g_sm->world(), a));
    return 1;
}
static int test_controllers(lua_State *L) {   // TestControllers([part of a name]): the playing chores, as text
    const std::string part = lua_tostring(L, 1) ? lua_tostring(L, 1) : "";
    std::string out;
    char line[300];
    for (const auto &c : g_sm->world().controllers()) {
        if (!part.empty() && c->chore.find(part) == std::string::npos) continue;
        snprintf(line, sizeof line, "%d %s%s%s t=%.2f/%.2f pri=%d rank=%d contr=%.2f%s%s%s\n", c->id, c->chore.c_str(), c->agent.empty() ? "" : " on ",
                 c->agent.c_str(), c->time, c->length, c->priority, c->anim_rank, c->contribution, c->playing ? "" : " STOPPED",
                 c->paused ? " paused" : "", c->looping ? " loop" : "");
        out += line;
    }
    lua_pushstring(L, out.c_str());
    return 1;
}
static int test_pick(lua_State *L) {
    note_simple_bones(g_sm->world());
    tt::Agent *a = tt::agent_at_viewport(g_sm->world(), (float)lua_tonumber(L, 1), (float)lua_tonumber(L, 2), true);
    lua_pushstring(L, a ? a->name.c_str() : "");
    return 1;
}

static int test_logic(lua_State *L) {   // TestLogic(): the story's switches, "name=value" a line (a name nobody said yet: #<crc>)
    std::string out;
    tt::Agent *a = g_sm->world().find_agent("logic_game");
    if (a) for (const auto &k : a->props->keys()) {
        const std::string *n = k.name.empty() ? g_sm->symbol_name(k.crc) : &k.name;
        char line[80], v[64];
        if (n) snprintf(line, sizeof line, "%s", n->c_str());
        else snprintf(line, sizeof line, "#%016llx", (unsigned long long)k.crc);
        if (k.value.type == "bool") snprintf(v, sizeof v, "%s", k.value.i ? "true" : "false");
        else if (k.value.kind == tt::MetaValue::Float) snprintf(v, sizeof v, "%g", k.value.f);
        else if (k.value.kind == tt::MetaValue::Int) snprintf(v, sizeof v, "%lld", (long long)k.value.i);
        else if (k.value.kind == tt::MetaValue::Str) snprintf(v, sizeof v, "%s", k.value.s.c_str());
        else continue;
        out += std::string(line) + "=" + v + "\n";
    }
    lua_pushstring(L, out.c_str());
    return 1;
}
static int test_keep(lua_State *L) {
    static std::map<std::string, std::string> kept;
    const std::string k = lua_tostring(L, 1) ? lua_tostring(L, 1) : "";
    if (lua_gettop(L) > 1) { kept[k] = lua_tostring(L, 2) ? lua_tostring(L, 2) : ""; return 0; }
    auto it = kept.find(k);
    if (it == kept.end()) lua_pushnil(L);
    else lua_pushstring(L, it->second.c_str());
    return 1;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: script_run <data root> <archive>... [-s script] [-f frames]\n"); return 2; }
    plat_set_data_root(argv[1]);
    std::string start = "_boot.lua";
    int frames = 300, fps = 30;
    const char *pc_exe = nullptr;
    std::vector<std::pair<int, std::string>> inject;
    std::string play;
    int plays = 0;
    struct Click { int frame, code, type; float x, y; };
    std::vector<Click> clicks;
    std::vector<std::pair<int, std::string>> dumps;
    std::string wav;
    bool live = false;
    const char *decrypt_dir = nullptr;
    int mem_every = 0;
    tt::ResourceSystem res;
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "-s") && i + 1 < argc) start = argv[++i];
        else if (!strcmp(argv[i], "-f") && i + 1 < argc) frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--fps") && i + 1 < argc) fps = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--pc") && i + 1 < argc) pc_exe = argv[++i];
        else if (!strcmp(argv[i], "--decrypt") && i + 1 < argc) decrypt_dir = argv[++i];
        else if (!strcmp(argv[i], "-a") && i + 1 < argc) wav = argv[++i];
        else if (!strcmp(argv[i], "-p")) live = true;
        else if (!strcmp(argv[i], "--mem") && i + 1 < argc) mem_every = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-i") && i + 1 < argc) {
            Click c{};
            if (sscanf(argv[++i], "%d:%d:%d:%f:%f", &c.frame, &c.code, &c.type, &c.x, &c.y) == 5) clicks.push_back(c);
        }
        else if (!strcmp(argv[i], "--saves") && i + 1 < argc) plat_set_save_root(argv[++i]);
        else if (!strcmp(argv[i], "--dump") && i + 1 < argc) {
            std::string x = argv[++i];
            size_t c = x.find(':');
            dumps.push_back({atoi(x.substr(0, c).c_str()), x.substr(c + 1)});
        }
        else if (!strcmp(argv[i], "--every") && i + 1 < argc) {   // n:code - run every n frames
            const std::string x = argv[++i];
            const size_t c = x.find(':');
            const int n = atoi(x.c_str());
            if (c != std::string::npos && n > 0) inject.push_back({-n, x.substr(c + 1)});
        }
        else if (!strcmp(argv[i], "--play") && i + 1 < argc) {   // an automatic player (tests/port/player.lua): looked after every 30 frames
            std::string text;
            if (FILE *f = fopen(argv[++i], "rb")) {
                char buf[4096];
                for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) text.append(buf, n);
                fclose(f);
            } else {
                fprintf(stderr, "--play: %s not found\n", argv[i]);
                return 2;
            }
            play += (play.empty() ? "" : "\n") + text;   // (more of them: one text, a later one's functions count)
            plays++;
        }
        else if (!strcmp(argv[i], "-x") && i + 1 < argc) {
            std::string x = argv[++i];
            size_t c = x.find(':');
            inject.push_back({atoi(x.substr(0, c).c_str()), x.substr(c + 1)});
        }
        else res.mount(argv[i]);
    }
    if (!play.empty())
        inject.push_back({-30, "if Game_GetScene and Game_GetScene() and Game_GetPlayer() and InputMapperActivate then if not BotStart then " +
                               (plays > 1 ? "BotMore = true " + play + "\nBotStart()" : play) + "\nend BotKeepAlive() end"});
    printf("%zu files mounted\n", res.file_count());
    tt::PropCache props(res);
    tt::World world(res, props);
    tt::ScriptManager sm(res, world);
    if (pc_exe) {
        std::string err;
        if (!tt::lenc::init_from_exe(pc_exe, &err)) { fprintf(stderr, "--pc: %s\n", err.c_str()); return 2; }
        if (decrypt_dir) {
            int n = 0;
            for (const std::string &name : res.names("", ".lenc")) {
                std::vector<uint8_t> buf;
                if (!res.load(name, buf)) continue;
                tt::lenc::decrypt(buf.data(), buf.size());
                std::string out = std::string(decrypt_dir) + "/" + name.substr(0, name.size() - 5) + ".lua";
                if (FILE *f = fopen(out.c_str(), "wb")) { fwrite(buf.data(), 1, buf.size(), f); fclose(f); n++; }
            }
            printf("%d scripts decrypted into %s\n", n, decrypt_dir);
            return 0;
        }
        sm.pc_platform = true;
        tt::api_log::use_oracle_time_and_rand();
    }
    if (fps <= 0) fps = 30;
    sm.initialize();
    sm.run_project_script();
    // WinMain (PC 0x40add0): GameEngine::Initialize (system and project scripts), then the boot
    // script as a LoadScript - run by the first update, after the scenes requested so far open
    sm.request_load(start);
    std::vector<int16_t> mix;
    double owed = 0;
    int loudest = 0, cut = 0, cut_all = 0;   // (-a -)
    if (live) {
        live = plat_audio_open(tt::SoundSystem::kRate, [](int16_t *out, int n, void *u) {
            tt::sound_system(*(tt::ScriptManager *)u).render(out, n);
        }, &sm) == 0;
        if (!live) printf("no audio output\n");
    }
    uint64_t t0 = plat_ticks_us();
    for (int f = 0; f < frames; f++) {
        if (g_end) { frames = f; break; }
        for (auto &x : inject)
            if (x.first == f || (x.first < 0 && f > 0 && f % -x.first == 0)) {
                if (x.first >= 0) printf("-- frame %d: %s\n", f, x.second.c_str());
                lua_register(sm.state(), "TestInput", test_input);
                lua_register(sm.state(), "TestPick", test_pick);
                lua_register(sm.state(), "TestKeep", test_keep);
                lua_register(sm.state(), "TestLogic", test_logic);
                lua_register(sm.state(), "TestEnd", test_end);
                lua_register(sm.state(), "TestSelectable", test_selectable);
                lua_register(sm.state(), "TestControllers", test_controllers);
                g_sm = &sm;
                sm.execute(x.second);
            }
        for (auto &c : clicks)
            if (c.frame == f) {
                printf("-- frame %d: input %d type %d at (%.3f, %.3f)\n", f, c.code, c.type, c.x, c.y);
                if (c.code >= 768 && c.code <= 772) tt::input_system(sm).pointer(c.code, c.type, c.x, c.y, sm);
                else { tt::input_system(sm).set_cursor(c.x, c.y); tt::input_system(sm).key(c.code, c.type, sm); }
            }
        sm.update(1.0f / fps);
        if (mem_every > 0 && f % mem_every == 0) print_heap(f, (float)f / (float)fps);
        for (auto &d : dumps)
            if (d.first == f) dump_state(sm, world, d.second);
        if (live) {   // real time: frame f ends at f / fps s
            uint64_t due = t0 + (uint64_t)(f + 1) * 1000000 / fps;
            while (plat_ticks_us() < due) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if (!wav.empty() && !live) {   // the sound of this frame: 44100 / fps stereo frames
            owed += tt::SoundSystem::kRate / (double)fps;
            int n = (int)owed;
            owed -= n;
            size_t at = mix.size();
            mix.resize(at + (size_t)n * 2);
            tt::sound_system(sm).render(mix.data() + at, n);
            if (wav == "-") {
                for (int16_t s : mix) { const int v = std::abs((int)s); loudest = std::max(loudest, v); if (v >= 32767) cut++; }
                mix.clear();
                if ((f + 1) % fps == 0 && cut) { printf("sound: %d samples cut off at full scale up to frame %d\n", cut, f); cut_all += cut; cut = 0; }
            }
        }
    }
    if (wav == "-") {
        printf("sound: peak %d, %d samples cut off\n", loudest, cut_all + cut);
    } else if (!wav.empty()) {
        FILE *fw = fopen(wav.c_str(), "wb");
        if (fw) {
            auto u32 = [&](uint32_t v) { fwrite(&v, 4, 1, fw); };
            auto u16 = [&](uint16_t v) { fwrite(&v, 2, 1, fw); };
            uint32_t data = (uint32_t)(mix.size() * 2);
            fwrite("RIFF", 1, 4, fw); u32(36 + data); fwrite("WAVEfmt ", 1, 8, fw);
            u32(16); u16(1); u16(2); u32(tt::SoundSystem::kRate); u32(tt::SoundSystem::kRate * 4); u16(4); u16(16);
            fwrite("data", 1, 4, fw); u32(data);
            fwrite(mix.data(), 2, mix.size(), fw);
            fclose(fw);
            int peak = 0;
            for (int16_t s : mix) peak = std::max(peak, std::abs((int)s));
            printf("sound: %.1f s written to %s (peak %d)\n", mix.size() / 2.0 / tt::SoundSystem::kRate, wav.c_str(), peak);
        }
    }
    if (live) plat_audio_close();
    for (auto &sc : world.scenes()) printf("scene %s: %zu agents\n", sc->name.c_str(), sc->agents.size());
    printf("after %d frames: %zu live threads, %d script errors\n", frames, sm.live_threads(), sm.errors());
    for (auto &l : sm.describe_threads()) printf("  %s\n", l.c_str());
    std::vector<std::pair<int, std::string>> calls;
    for (auto &kv : sm.stub_calls()) calls.push_back({kv.second, kv.first});
    std::sort(calls.rbegin(), calls.rend());
    printf("API functions called but not ported (%zu):\n", calls.size());
    for (auto &c : calls) printf("  %6d %s\n", c.first, c.second.c_str());
    tt::api_log::close();
    return 0;
}
