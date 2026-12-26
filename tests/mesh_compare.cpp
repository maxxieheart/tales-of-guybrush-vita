// mesh_compare: the same mesh in two builds' archives (the iPad's interleaved buffers and the PC's
// separate streams), both read by render/mesh.cpp; compares them by numbers: vertex / index /
// triangle set counts, bounds, and - with the same vertex count - positions, normals, texture
// coordinates and each vertex's strongest bone.
//
// usage (from the project folder; the folders relative to it):
//   mesh_compare <ipad pack dir> <pc pack dir> [mesh to describe in detail]
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "meta/meta.h"
#include "platform.h"
#include "render/mesh.h"
#include "resource.h"

namespace {

std::vector<std::string> archive_names(const std::string &dir) {
    std::vector<std::string> out;
    std::string cmd = "ls \"" + dir + "\" | grep '\\.ttarch$'";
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

// the bone a vertex follows most
uint64_t main_bone(const tt::MeshData &m, int v) {
    int best = -1;
    float w = -1;
    for (int j = 0; j < 3; j++)
        if (m.vbones[(size_t)v * 3 + j] >= 0 && m.vweights[(size_t)v * 3 + j] > w) {
            w = m.vweights[(size_t)v * 3 + j];
            best = m.vbones[(size_t)v * 3 + j];
        }
    return best >= 0 ? m.bones[(size_t)best] : 0;
}

}  // namespace

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: mesh_compare <ipad pack dir> <pc pack dir> [mesh]\n"); return 2; }
    plat_set_data_root(".");
    tt::ResourceSystem ra, rb;
    ra.mount_folder(argv[1], archive_names(argv[1]));
    rb.mount_folder(argv[2], archive_names(argv[2]));
    const std::string detail = argc > 3 ? argv[3] : "";
    int both = 0, same_count = 0, close = 0, failed = 0;
    double sum_pos = 0, sum_nrm = 0, sum_uv = 0, sum_uvflip = 0, sum_bone = 0;
    int nbone = 0;
    int nn_meshes = 0;            // skinned or differently counted: matched by nearest vertex
    double nn_far = 0, nn_bone = 0;
    for (const std::string &name : rb.names("", ".d3dmesh")) {
        if (!ra.exists(name)) continue;
        tt::MeshData a, b;
        tt::meta_use_pc_layouts(false);
        bool oka = tt::load_mesh(ra, name, a);
        tt::meta_use_pc_layouts(true);
        bool okb = tt::load_mesh(rb, name, b);
        if (!oka || !okb) { failed++; printf("  %s: read iPad %d PC %d\n", name.c_str(), oka, okb); continue; }
        both++;
        if (name == detail && (b.nverts <= 16 || getenv("TOMI_ALL_VERTS")))   // a small mesh in detail (TOMI_ALL_VERTS: any): its vertices (PC)
            for (int i = 0; i < b.nverts; i++)
                printf("  vertex %d: pos (%.3f, %.3f, %.3f) uv (%.3f, %.3f) | iPad uv (%.3f, %.3f)\n", i, b.pos[(size_t)i * 3],
                       b.pos[(size_t)i * 3 + 1], b.pos[(size_t)i * 3 + 2], b.uv[(size_t)i * 2], b.uv[(size_t)i * 2 + 1],
                       i < a.nverts ? a.uv[(size_t)i * 2] : 0.f, i < a.nverts ? a.uv[(size_t)i * 2 + 1] : 0.f);
        if (a.skinned || b.skinned || a.nverts != b.nverts) {
            // the builds may order (or split) vertices differently: each PC vertex against the
            // nearest iPad one by position
            double dd = 0, dn = 0, du = 0;
            int bones_same = 0, far = 0;
            tt::Vec3 ext = a.box_max - a.box_min;
            float size = std::max(std::fabs(ext.x), std::max(std::fabs(ext.y), std::fabs(ext.z)));
            for (int i = 0; i < b.nverts; i++) {
                const float *p = &b.pos[(size_t)i * 3];
                int best = 0;
                float bd = 1e30f;
                for (int j = 0; j < a.nverts; j++) {
                    const float *q = &a.pos[(size_t)j * 3];
                    float d = (p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) + (p[2] - q[2]) * (p[2] - q[2]);
                    if (d < bd) { bd = d; best = j; }
                }
                bd = std::sqrt(bd);
                dd += bd;
                if (bd > 0.01f * std::max(size, 0.01f)) far++;
                for (int k = 0; k < 3; k++) dn += std::fabs(a.normal[(size_t)best * 3 + k] - b.normal[(size_t)i * 3 + k]) / 3;
                du += (std::fabs(a.uv[(size_t)best * 2] - b.uv[(size_t)i * 2]) + std::fabs(a.uv[(size_t)best * 2 + 1] - b.uv[(size_t)i * 2 + 1])) / 2;
                if (a.skinned && b.skinned && main_bone(a, best) == main_bone(b, i)) bones_same++;
            }
            int n = std::max(b.nverts, 1);
            nn_meshes++;
            nn_far += (double)far / n;
            nn_bone += a.skinned && b.skinned ? (double)bones_same / n : 1;
            if (far * 20 > n || (a.skinned && bones_same * 10 < n * 9) || name == detail)
                printf("  %s (nearest vertex): %d / %d vertices, %.1f%% farther than 1%% of size %.2f, normal %.3f, uv %.4f%s\n",
                       name.c_str(), a.nverts, b.nverts, 100.0 * far / n, size, dn / n, du / n,
                       a.skinned && b.skinned ? (", same main bone " + std::to_string(100 * bones_same / n) + "%").c_str() : "");
            continue;
        }
        if (a.indices.size() != b.indices.size()) {
            if (name == detail || both < 0)
                printf("  %s: vertices %d / %d, indices %zu / %zu\n", name.c_str(), a.nverts, b.nverts, a.indices.size(), b.indices.size());
            continue;
        }
        same_count++;
        double dp = 0, dn = 0, du = 0, duf = 0;
        int bones_same = 0;
        for (int i = 0; i < a.nverts; i++) {
            for (int k = 0; k < 3; k++) {
                dp += std::fabs(a.pos[(size_t)i * 3 + k] - b.pos[(size_t)i * 3 + k]);
                dn += std::fabs(a.normal[(size_t)i * 3 + k] - b.normal[(size_t)i * 3 + k]);
            }
            du += std::fabs(a.uv[(size_t)i * 2] - b.uv[(size_t)i * 2]) + std::fabs(a.uv[(size_t)i * 2 + 1] - b.uv[(size_t)i * 2 + 1]);
            duf += std::fabs(a.uv[(size_t)i * 2] - b.uv[(size_t)i * 2]) + std::fabs(a.uv[(size_t)i * 2 + 1] - (1 - b.uv[(size_t)i * 2 + 1]));
            if (a.skinned && b.skinned && main_bone(a, i) == main_bone(b, i)) bones_same++;
        }
        int n = std::max(a.nverts, 1);
        dp /= 3 * n; dn /= 3 * n; du /= 2 * n; duf /= 2 * n;
        float size = 0;
        tt::Vec3 ext = a.box_max - a.box_min;
        size = std::max(std::fabs(ext.x), std::max(std::fabs(ext.y), std::fabs(ext.z)));
        bool ok = dp <= 0.01 * std::max(size, 0.01f) && dn < 0.05 && du < 0.01;
        if (ok) close++;
        sum_pos += dp; sum_nrm += dn; sum_uv += du; sum_uvflip += duf;
        if (a.skinned && b.skinned) { sum_bone += (double)bones_same / n; nbone++; }
        if (!ok || name == detail)
            printf("  %s: %d vertices, position %.4f (size %.2f), normal %.3f, uv %.4f (v flipped %.4f)%s\n", name.c_str(), n, dp, size,
                   dn, du, duf, a.skinned && b.skinned ? (", same main bone " + std::to_string(100 * bones_same / n) + "%").c_str() : "");
    }
    printf("%d meshes in both (%d not read): %d with the same counts, %d of them close; mean position %.5f normal %.4f uv %.4f "
           "(v flipped %.4f); skinned: same main bone for %.1f%% of vertices (%d meshes)\n",
           both, failed, same_count, close, same_count ? sum_pos / same_count : 0, same_count ? sum_nrm / same_count : 0,
           same_count ? sum_uv / same_count : 0, same_count ? sum_uvflip / same_count : 0, nbone ? 100 * sum_bone / nbone : 0, nbone);
    // vertex alpha (meshes with it in both, the same vertex count): mean difference
    {
        int n = 0; double sum = 0;
        for (const std::string &name : rb.names("", ".d3dmesh")) {
            if (!ra.exists(name)) continue;
            tt::MeshData a2, b2;
            tt::meta_use_pc_layouts(false);
            bool oka = tt::load_mesh(ra, name, a2);
            tt::meta_use_pc_layouts(true);
            bool okb = tt::load_mesh(rb, name, b2);
            if (!oka || !okb || a2.alpha.empty() || b2.alpha.empty() || a2.nverts != b2.nverts) continue;
            // (by the means: the builds may order vertices differently)
            double ma = 0, mb = 0;
            for (int i = 0; i < a2.nverts; i++) { ma += a2.alpha[(size_t)i]; mb += b2.alpha[(size_t)i]; }
            ma /= a2.nverts; mb /= a2.nverts;
            double d = std::fabs(ma - mb);
            if (getenv("TOMI_ALPHA_LIST")) printf("  %s: iPad mean %.3f, PC mean %.3f\n", name.c_str(), ma, mb);
            if (d > 0.05) printf("  %s: vertex alpha differs by %.3f\n", name.c_str(), d);
            sum += d; n++;
        }
        printf("vertex alpha: %d meshes, mean difference %.4f\n", n, n ? sum / n : 0.0);
    }
    printf("matched by nearest vertex: %d meshes, on average %.2f%% of vertices without a close twin, same main bone %.1f%%\n",
           nn_meshes, nn_meshes ? 100 * nn_far / nn_meshes : 0, nn_meshes ? 100 * nn_bone / nn_meshes : 0);
    return 0;
}
