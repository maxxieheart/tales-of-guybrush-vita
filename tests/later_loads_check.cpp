// render/later_loads.h against the plain loading: every model and picture of the archives asked for from the background thread must come
// once and be the same as when it is read plainly, while another thread reads other files (the game's update); what is dropped at a
// location change must not come any more, what is kept must come all the same. To be run under a thread checker, too
// (-fsanitize=thread).
//   later_loads_check <data folder> <archive> ...
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "platform.h"
#include "render/later_loads.h"
#include "render/mesh.h"
#include "render/texture.h"
#include "resource.h"

static uint64_t mix(uint64_t h, const void *p, size_t n) {
    const uint8_t *b = (const uint8_t *)p;
    for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ull; }
    return h;
}
template <class T> static uint64_t mix(uint64_t h, const std::vector<T> &v) { return v.empty() ? h + 1 : mix(h, v.data(), v.size() * sizeof(T)); }
static uint64_t sum(const tt::TextureImage &t) {
    const int head[6] = {t.format, t.width, t.height, t.exact_alpha_mode, t.alpha_mode, t.sampler_state};
    uint64_t h = mix(1469598103934665603ull, head, sizeof head);
    for (const auto &l : t.levels) h = mix(h, l);
    return h;
}
static uint64_t sum(const tt::MeshData &m) {
    uint64_t h = 1469598103934665603ull;
    h = mix(mix(mix(mix(mix(mix(h, m.pos), m.normal), m.uv), m.uv2), m.alpha), m.tangent);
    h = mix(mix(mix(mix(h, m.indices), m.bones), m.vbones), m.vweights);
    for (const auto &s : m.sets)
        for (const std::string *n : {&s.diffuse, &s.lightmap, &s.bump, &s.env, &s.spec_map}) h = mix(h, n->data(), n->size());
    return h;
}

int main(int argc, char **argv) {
    if (argc < 3) { puts("later_loads_check <data folder> <archive> ..."); return 2; }
    plat_set_data_root(argv[1]);
    int bad = 0;
    {
        tt::ResourceSystem res;
        for (int i = 2; i < argc; i++) res.mount(argv[i]);
        std::vector<std::string> models = res.names("", ".d3dmesh"), pictures = res.names("", ".d3dtx");
        const std::vector<std::string> others = res.names("", ".prop");
        if (const char *v = getenv("TOMI_CHECK_EVERY"))   // (a slow checker: only every n-th of them)
            for (auto *l : {&models, &pictures}) {
                std::vector<std::string> some;
                for (size_t i = 0; i < l->size(); i += (size_t)std::max(1, atoi(v))) some.push_back((*l)[i]);
                l->swap(some);
            }
        std::map<std::string, uint64_t> plain;
        for (const auto &n : models) { tt::MeshData m; if (tt::load_mesh(res, n, m)) plain[n] = sum(m); }
        for (const auto &n : pictures) { tt::TextureImage t; if (tt::load_texture(res, n, t, true)) plain[n] = sum(t); }
        std::atomic<bool> done{false};
        std::thread reader([&] {
            std::vector<uint8_t> b;
            // (in runs, as the game reads: the background thread steps back for them)
            for (size_t i = 0; !done; i++) { res.load(others[i % others.size()], b); if (i % 8 == 7) std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
        });
        for (int pass = 0; pass < 2; pass++) {   // 0: everything asked for; 1: with location changes in between
            tt::LaterLoads later(res, true, [](tt::MeshData &) {});
            std::map<std::string, int> came;
            std::set<std::string> kept, gone;
            size_t different = 0, late = 0, n = 0;
            auto take = [&](bool wait) {
                tt::LaterLoads::Loaded l;
                do {
                    while (later.take(l)) {
                        came[l.name]++;
                        if (gone.count(l.name) && !l.kept) late++;
                        const uint64_t h = l.model ? sum(*l.model) : l.picture ? sum(*l.picture) : 0;
                        if (h != plain[l.name]) different++;
                    }
                    if (wait) std::this_thread::sleep_for(std::chrono::microseconds(100));
                } while (wait && later.waiting());
            };
            for (int kind = 0; kind < 2; kind++)
                for (const auto &name : kind ? pictures : models) {
                    const bool keep = n % 7 == 3;
                    if (keep) kept.insert(name);
                    later.ask(name, kind == 0, keep);
                    later.ask(name, kind == 0, keep);   // (asked for twice: read once)
                    if (++n % 5 == 0) take(false);
                    if (pass == 1 && n % 97 == 0) {
                        for (const auto &a : models) if (!kept.count(a) && a <= name) gone.insert(a);
                        later.drop();
                    }
                }
            later.ask("there_is_no_such_file.d3dtx", false, false);
            later.look_at({"ui_map.scene", "there_is_no_such_file.scene"});
            take(true);
            std::set<std::string> m, p;
            for (int i = 0; i < 100000 && !later.named(m, p); i++) std::this_thread::sleep_for(std::chrono::microseconds(100));
            printf("the map's scene names %zu models and %zu pictures\n", m.size(), p.size());
            bad += m.empty();
            size_t missing = 0, twice = 0, kept_missing = 0;
            for (const auto &p : plain) {
                const int c = came.count(p.first) ? came[p.first] : 0;
                missing += c == 0;
                twice += c > 1;
                kept_missing += c == 0 && kept.count(p.first);
            }
            printf("%s: %zu models and pictures asked for, %zu came, %zu different, %zu twice, %zu missing (%zu kept ones), %zu after they were dropped\n",
                   pass ? "with location changes" : "all", models.size() + pictures.size(), came.size(), different, twice, missing, kept_missing, late);
            bad += (int)(different + twice + kept_missing + late) + (pass == 0 ? (int)missing : 0);
        }
        done = true;
        reader.join();
    }   // (the archives close while the background thread waits)
    puts(bad ? "DIFFERENT" : "the same");
    return bad != 0;
}
