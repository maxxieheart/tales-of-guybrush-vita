// render/load_many.h against the plain loading: every picture and every model of the archives, read both
// ways, must come out the same; and what load_many does with files that are not there. With TOMI_JOBS=3
// the helper threads take part, as on the Vita (under a thread checker: -fsanitize=thread).
//   load_many_check <data folder> <archive> ...
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "platform.h"
#include "render/load_many.h"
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
    uint64_t h = 1469598103934665603ull;
    const int head[6] = {t.format, t.width, t.height, t.exact_alpha_mode, t.alpha_mode, t.sampler_state};
    h = mix(h, head, sizeof head);
    for (const auto &l : t.levels) h = mix(h, l);
    return h;
}
static uint64_t sum(const tt::MeshData &m) {
    uint64_t h = 1469598103934665603ull;
    h = mix(mix(mix(mix(mix(mix(h, m.pos), m.normal), m.uv), m.uv2), m.alpha), m.tangent);
    h = mix(mix(mix(mix(h, m.indices), m.bones), m.vbones), m.vweights);
    for (const auto &s : m.sets) {
        const int v[4] = {s.start, s.count, s.alpha_mode, (s.double_sided ? 1 : 0) | (s.vertex_alpha ? 2 : 0) | (s.self_lit ? 4 : 0)};
        h = mix(h, v, sizeof v);
        for (const std::string *n : {&s.diffuse, &s.lightmap, &s.bump, &s.env, &s.spec_map}) h = mix(h, n->data(), n->size());
    }
    return h;
}

int main(int argc, char **argv) {
    if (argc < 3) { puts("load_many_check <data folder> <archive> ..."); return 2; }
    plat_set_data_root(argv[1]);
    tt::ResourceSystem res;
    for (int i = 2; i < argc; i++) res.mount(argv[i]);
    int bad = 0;
    for (int kind = 0; kind < 2; kind++) {
        std::vector<std::string> names = res.names("", kind ? ".d3dmesh" : ".d3dtx");
        // (an order of its own, not the archive's, with some that do not exist)
        for (size_t i = 0; i + 7 < names.size(); i += 5) std::swap(names[i], names[i + 7]);
        names.insert(names.begin() + (long)names.size() / 2, "there_is_no_such_file.d3dtx");
        names.push_back("nor_this_one.d3dmesh");
        std::vector<uint64_t> plain(names.size(), 0), many(names.size(), 0);
        uint64_t t0 = plat_ticks_us();
        for (size_t i = 0; i < names.size(); i++) {
            if (!res.exists(names[i])) continue;
            tt::TextureImage t;
            tt::MeshData m;
            if (kind ? tt::load_mesh(res, names[i], m) : tt::load_texture(res, names[i], t, true)) plain[i] = kind ? sum(m) : sum(t);
        }
        const double plain_ms = (plat_ticks_us() - t0) / 1000.0;
        for (size_t at_once : {(size_t)1, (size_t)700 << 10, (size_t)8 << 20}) {
            std::fill(many.begin(), many.end(), 0);
            std::vector<int> taken(names.size(), 0);
            std::vector<std::unique_ptr<tt::TextureImage>> t(names.size());
            std::vector<std::unique_ptr<tt::MeshData>> m(names.size());
            t0 = plat_ticks_us();
            tt::load_many(res, names, [&](size_t i, tt::FileBytes &b) {
                if (!b.data) return;
                if (kind) {
                    auto d = std::make_unique<tt::MeshData>();
                    if (tt::mesh_from_bytes(b.data.get(), b.size, names[i], *d)) m[i] = std::move(d);
                } else {
                    auto d = std::make_unique<tt::TextureImage>();
                    if (tt::texture_from_bytes(b.data, b.size, names[i], *d, true)) t[i] = std::move(d);
                }
            }, [&](size_t i) {
                taken[i]++;
                many[i] = m[i] ? sum(*m[i]) : t[i] ? sum(*t[i]) : 0;
                m[i].reset();
                t[i].reset();
            }, at_once);
            const double many_ms = (plat_ticks_us() - t0) / 1000.0;
            int diff = 0, count = 0;
            for (size_t i = 0; i < names.size(); i++) { diff += plain[i] != many[i]; count += taken[i] != 1; }
            printf("%s: %zu files, %zu KB at once: %d different, %d not handed over once; plain %.0f ms, this way %.0f ms\n",
                   kind ? "models" : "pictures", names.size(), at_once >> 10, diff, count, plain_ms, many_ms);
            bad += diff + count;
        }
    }
    puts(bad ? "DIFFERENT" : "the same");
    return bad != 0;
}
