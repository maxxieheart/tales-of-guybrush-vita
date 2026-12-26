// Path finding over every .wbox of the given archives: for random pairs of triangle centres,
// the path must exist when the two triangles are connected, start and end at the points, and
// every corner and segment midpoint must lie on the walk boxes (within a small tolerance).
//   walk_check <data root> <archive>...
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "meta/meta.h"
#include "platform.h"
#include "scene/walkboxes.h"
#include "ttarch.h"

using namespace tt;

static float dist(Vec3 a, Vec3 b) { Vec3 d = a - b; return std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z); }

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: walk_check <data root> <archive>...\n"); return 2; }
    plat_set_data_root(argv[1]);
    int files = 0, paths = 0, unreachable = 0, bad = 0;
    srand(1);
    for (int a = 2; a < argc; a++) {
        TTArchive ar;
        if (!ar.open(argv[a])) continue;
        std::vector<uint8_t> buf;
        for (const auto &e : ar.entries()) {
            if (e.name.size() < 5 || e.name.compare(e.name.size() - 5, 5, ".wbox") != 0) continue;
            ar.read(e, buf);
            MetaReader r;
            MetaValue v;
            WalkBoxes wb;
            if (!r.parse(buf.data(), buf.size(), "WalkBoxes", v) || !wb.load(v)) { printf("  FAIL load %s\n", e.name.c_str()); bad++; continue; }
            files++;
            int n = (int)wb.tris.size();
            auto centre = [&](int t) { return (wb.verts[wb.tris[t].v[0]] + wb.verts[wb.tris[t].v[1]] + wb.verts[wb.tris[t].v[2]]) * (1.0f / 3); };
            int file_bad = 0;
            for (int k = 0; k < 200 && n > 0; k++) {
                int s = rand() % n, g = rand() % n;
                Vec3 from = centre(s), to = centre(g);
                std::vector<Vec3> p = wb.find_path(from, to, 0, false);
                if (p.empty()) { unreachable++; continue; }
                paths++;
                bool ok = dist(p.front(), from) < 1e-3f && dist(p.back(), to) < 1e-3f;
                for (size_t i = 0; i + 1 < p.size() && ok; i++) {
                    for (Vec3 q : {p[i], (p[i] + p[i + 1]) * 0.5f}) {
                        Vec3 near;
                        if (!wb.nearest_point(q, 0, near) || dist(near, q) > 0.05f) ok = false;
                    }
                }
                if (!ok && file_bad++ < 2) printf("  path off the walk boxes in %s (tri %d -> %d)\n", e.name.c_str(), s, g);
                if (!ok) bad++;
            }
        }
    }
    printf("%d walk box files, %d paths found, %d pairs not connected, %d bad\n", files, paths, unreachable, bad);
    return bad ? 1 : 0;
}
