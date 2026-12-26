// Every file of the archives through the meta-stream reader, one number per file over the whole tree it
// makes (kinds, types, names, keys, values, texts): two builds' lists must be the same.
//   meta_tree <data folder> <archive> ... > list
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "meta/meta.h"
#include "platform.h"
#include "ttarch.h"

static uint64_t H;
static void mix(const void *p, size_t n) { const uint8_t *b = (const uint8_t *)p; for (size_t i = 0; i < n; i++) { H ^= b[i]; H *= 1099511628211ull; } }
static void text(const std::string &s) { uint32_t n = (uint32_t)s.size(); mix(&n, 4); mix(s.data(), n); }
static size_t g_values;
static void tree(const tt::MetaValue &v) {
    g_values++;
    const int k = v.kind;
    mix(&k, 4); text(v.type); mix(&v.i, 8); mix(&v.f, 8); text(v.s);
    uint32_t n = (uint32_t)v.names.size();
    mix(&n, 4);
    for (const auto &m : v.names) text(m);
    n = (uint32_t)v.keys.size();
    mix(&n, 4);
    for (uint64_t c : v.keys) mix(&c, 8);
    n = (uint32_t)v.items.size();
    mix(&n, 4);
    for (const auto &i : v.items) tree(i);
}

int main(int argc, char **argv) {
    static const std::map<std::string, const char *> tops = {{".scene", "Scene"}, {".prop", "PropertySet"}, {".dlg", "DialogResource"},
        {".dlog", "Dlg"}, {".landb", "LanguageDB"}, {".langdb", "LanguageDatabase"}, {".vox", "VoiceData"}, {".chore", "Chore"},
        {".imap", "InputMapper"}, {".font", "Font"}, {".style", "StyleGuide"}, {".anm", "Animation"}, {".skl", "Skeleton"},
        {".d3dmesh", "D3DMesh"}, {".d3dtx", "T3Texture"}, {".wbox", "WalkBoxes"}};
    if (argc < 3) return 2;
    plat_set_data_root(argv[1]);
    std::map<std::string, size_t> count, values;
    std::map<std::string, double> ms;
    for (int a = 2; a < argc; a++) {
        tt::TTArchive ar;
        if (!ar.open(argv[a])) { fprintf(stderr, "cannot open %s\n", argv[a]); return 1; }
        std::vector<uint8_t> buf;
        for (const auto &e : ar.entries()) {
            const size_t dot = e.name.rfind('.');
            const std::string ext = dot == std::string::npos ? "" : e.name.substr(dot);
            auto t = tops.find(ext);
            if (t == tops.end() || !ar.read(e, buf)) continue;
            for (int head = 0; head < (ext == ".chore" ? 2 : 1); head++) {
                H = 1469598103934665603ull;
                g_values = 0;
                const uint64_t t0 = plat_ticks_us();
                bool ok;
                std::string err;
                size_t problems;
                {
                    tt::MetaReader r;
                    tt::MetaValue v;
                    ok = head ? r.parse_head(buf.data(), buf.size(), t->second, v) : r.parse(buf.data(), buf.size(), t->second, v);
                    err = r.error();
                    problems = r.problems().size();
                    const uint64_t t1 = plat_ticks_us();
                    tree(v);
                    for (const auto &p : r.problems()) text(p);
                    ms[ext] -= (plat_ticks_us() - t1) / 1000.0;   // (the reader's time alone)
                }
                ms[ext] += (plat_ticks_us() - t0) / 1000.0;
                count[ext]++;
                values[ext] += g_values;
                printf("%s%s %016llx %zu values%s%s%s\n", e.name.c_str(), head ? " (head)" : "", (unsigned long long)H, g_values, ok ? "" : " FAILED: ",
                       ok ? "" : err.c_str(), problems ? " (problems)" : "");
            }
        }
    }
    for (const auto &c : count) fprintf(stderr, "%-9s %5zu files %8zu values %7.0f ms\n", c.first.c_str(), c.second, values[c.first], ms[c.first]);
    return 0;
}
