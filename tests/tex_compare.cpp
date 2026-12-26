// tex_compare: the same texture in two builds' archives (the iPad's PVR pictures and the PC's DDS
// ones), both decoded (render/texture.cpp) and shrunk to 32 x 32; prints the mean difference per
// channel (0..255; colour times opacity) - a check of the decoders by numbers, no pictures written.
//
// usage (from the project folder; the folders relative to it):
//   tex_compare <ipad pack dir> <pc pack dir> [max textures] [a texture to show the mean colours of]
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "meta/meta.h"
#include "platform.h"
#include "render/texture.h"
#include "ttarch.h"

namespace {

std::vector<std::string> archives(const std::string &dir) {
    std::vector<std::string> out;
    std::string cmd = "ls \"" + dir + "\"/*.ttarch";
    FILE *f = popen(cmd.c_str(), "r");
    char line[1024];
    while (f && fgets(line, sizeof line, f)) {
        std::string s = line;
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        out.push_back(s);
    }
    if (f) pclose(f);
    return out;
}

// every .d3dtx: name -> (archive index, entry)
struct Tex { tt::TTArchive *ar; const tt::TTArchive::Entry *e; };
void index(std::vector<std::unique_ptr<tt::TTArchive>> &ars, std::map<std::string, Tex> &out) {
    for (auto &a : ars)
        for (const auto &e : a->entries())
            if (e.name.size() > 6 && e.name.compare(e.name.size() - 6, 6, ".d3dtx") == 0) out[e.name] = Tex{a.get(), &e};
}

bool small(const Tex &t, std::vector<float> &px) {
    std::vector<uint8_t> buf;
    if (!t.ar->read(*t.e, buf)) return false;
    tt::MetaReader r;
    tt::MetaValue v;
    if (!r.parse(buf.data(), buf.size(), "T3Texture", v)) return false;
    tt::TextureImage img;
    if (!tt::decode_texture(v, t.e->name, img, false) || img.levels.empty()) return false;
    const int S = 32;
    px.assign(S * S * 4, 0);
    std::vector<int> n(S * S, 0);
    const auto &l = img.levels[0];
    for (int y = 0; y < img.height; y++)
        for (int x = 0; x < img.width; x++) {
            int c = (y * S / img.height) * S + x * S / img.width;
            for (int k = 0; k < 4; k++) px[c * 4 + k] += l[((size_t)y * img.width + x) * 4 + k];
            n[c]++;
        }
    for (int c = 0; c < S * S; c++) {
        if (!n[c]) {   // a picture smaller than 32 x 32: the nearest pixel
            int x = (c % S) * img.width / S, y = (c / S) * img.height / S;
            for (int k = 0; k < 4; k++) px[c * 4 + k] = l[((size_t)y * img.width + x) * 4 + k];
            continue;
        }
        for (int k = 0; k < 4; k++) px[c * 4 + k] /= n[c];
    }
    return true;
}

}  // namespace

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: tex_compare <ipad pack dir> <pc pack dir> [max]\n"); return 2; }
    int max = argc > 3 ? atoi(argv[3]) : 200;
    plat_set_data_root(".");
    std::vector<std::unique_ptr<tt::TTArchive>> a, b;
    for (auto &p : archives(argv[1])) { a.emplace_back(new tt::TTArchive); if (!a.back()->open(p.c_str())) a.pop_back(); }
    for (auto &p : archives(argv[2])) { b.emplace_back(new tt::TTArchive); if (!b.back()->open(p.c_str())) b.pop_back(); }
    std::map<std::string, Tex> ia, ib;
    index(a, ia);
    tt::meta_use_pc_layouts(true);
    index(b, ib);
    int done = 0, close = 0;
    double sum[4] = {0};
    for (auto &kv : ib) {
        auto it = ia.find(kv.first);
        if (it == ia.end() || done >= max) continue;
        std::vector<float> pa, pb;
        tt::meta_use_pc_layouts(false);
        bool oka = small(it->second, pa);
        tt::meta_use_pc_layouts(true);
        bool okb = small(kv.second, pb);
        if (!oka || !okb) continue;
        double d[4] = {0};
        // the colour as seen: times its opacity (what is under fully clear pixels never shows)
        for (size_t i = 0; i < pa.size(); i++) {
            size_t a0 = i - i % 4 + 3;
            float ka = i % 4 == 3 ? 1 : pa[a0] / 255, kb = i % 4 == 3 ? 1 : pb[a0] / 255;
            d[i % 4] += std::fabs(pa[i] * ka - pb[i] * kb);
        }
        for (int k = 0; k < 4; k++) { d[k] /= pa.size() / 4; sum[k] += d[k]; }
        if (argc > 4 && kv.first == argv[4]) {   // a 4th argument: that texture's mean colour in each
            double ma[4] = {0}, mb[4] = {0};
            for (size_t i = 0; i < pa.size(); i++) { ma[i % 4] += pa[i]; mb[i % 4] += pb[i]; }
            for (int k = 0; k < 4; k++) { ma[k] /= pa.size() / 4; mb[k] /= pb.size() / 4; }
            printf("  %s mean RGBA: first %.0f %.0f %.0f %.0f, second %.0f %.0f %.0f %.0f\n", argv[4],
                   ma[0], ma[1], ma[2], ma[3], mb[0], mb[1], mb[2], mb[3]);
        }
        double rgb = (d[0] + d[1] + d[2]) / 3;
        if (rgb < 12) close++;
        else printf("  %-50s differs: R %.1f G %.1f B %.1f A %.1f\n", kv.first.c_str(), d[0], d[1], d[2], d[3]);
        done++;
    }
    if (!done) { printf("no texture in both\n"); return 1; }
    printf("%d textures in both: %d close (mean RGB difference under 12 of 255); mean R %.1f G %.1f B %.1f A %.1f\n",
           done, close, sum[0] / done, sum[1] / done, sum[2] / done, sum[3] / done);
    return 0;
}
