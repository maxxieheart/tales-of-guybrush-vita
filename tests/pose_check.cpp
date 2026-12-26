// Poses a skeleton with an animation (anim/pose.h) and prints bones over the cycle - the check
// for the walk animator's stride and the footsteps' heel heights.
//   pose_check <data root> <archive>... -s <skel.skl> -a <anim.anm> [-b bone]... [-n steps]
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "anim/pose.h"
#include "meta/meta.h"
#include "platform.h"
#include "resource.h"

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: pose_check <data root> <archive>... -s skl -a anm [-b bone]... [-n steps]\n"); return 2; }
    plat_set_data_root(argv[1]);
    tt::ResourceSystem res;
    std::string skl, anm;
    std::vector<std::string> bones;
    int steps = 20;
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "-s") && i + 1 < argc) skl = argv[++i];
        else if (!strcmp(argv[i], "-a") && i + 1 < argc) anm = argv[++i];
        else if (!strcmp(argv[i], "-b") && i + 1 < argc) bones.push_back(argv[++i]);
        else if (!strcmp(argv[i], "-n") && i + 1 < argc) steps = atoi(argv[++i]);
        else res.mount(argv[i]);
    }
    if (bones.empty()) bones = {"root", "pelvis", "heel_L", "heel_R"};
    const tt::SkeletonData *s = tt::load_skeleton(res, skl);
    const tt::AnimClip *c = tt::load_clip(res, anm);
    if (!s || !c) { printf("cannot read %s / %s\n", skl.c_str(), anm.c_str()); return 1; }
    printf("%zu bones, %zu tracks, length %.3f, stride %s(%.3f %.3f %.3f)\n", s->bones.size(), c->tracks.size(),
           c->length, c->has_stride ? "" : "none ", c->stride.x, c->stride.y, c->stride.z);
    // the bones the animation has no track for (they keep the skeleton's rest pose), with their depth
    {
        int missing = 0;
        std::string line;
        for (size_t i = 0; i < s->bones.size(); i++) {
            if (c->track(s->bones[i].name)) continue;
            int depth = 0;
            for (int p = s->bones[i].parent; p >= 0; p = s->bones[(size_t)p].parent) depth++;
            char b[64];
            snprintf(b, sizeof b, " %zu(d%d,parent %d)", i, depth, s->bones[i].parent);
            line += b;
            missing++;
        }
        printf("untracked bones: %d:%s\n", missing, line.c_str());
    }
    // the agent's own node (flag 0x4000000): keyed over time, or one constant
    if (c->has_node)
        for (int k = 0; k <= steps; k++) {
            float t = c->length * k / steps;
            tt::Transform n = tt::sample_track(c->node, t);
            printf("node t=%.3f (%.3f %.3f %.3f) rot (%.3f %.3f %.3f %.3f)\n", t, n.trans.x, n.trans.y, n.trans.z, n.rot.x, n.rot.y, n.rot.z, n.rot.w);
        }
    if (c->has_node_const)
        printf("node const (%.3f %.3f %.3f) rot (%.3f %.3f %.3f %.3f)\n", c->node_const.trans.x, c->node_const.trans.y, c->node_const.trans.z,
               c->node_const.rot.x, c->node_const.rot.y, c->node_const.rot.z, c->node_const.rot.w);
    // the rest pose straight from the skeleton, for comparison
    tt::AnimClip rest;
    std::vector<tt::Transform> p, r;
    tt::pose(*s, rest, 0, r);
    for (int k = 0; k <= steps; k++) {
        float t = c->length * k / steps;
        tt::pose(*s, *c, t, p);
        printf("t=%.3f", t);
        if (bones.size() == 1 && bones[0] == "all") {   // -b all: every bone, by index
            for (size_t i = 0; i < p.size(); i++)
                printf("  %zu:%016llx (%.3f %.3f %.3f | %.2f %.2f %.2f %.2f)", i, (unsigned long long)s->bones[i].name, p[i].trans.x, p[i].trans.y, p[i].trans.z,
                       p[i].rot.x, p[i].rot.y, p[i].rot.z, p[i].rot.w);
            printf("\n");
            continue;
        }
        for (const auto &b : bones) {
            int i = s->index(tt::crc64(b));
            if (i < 0) { printf("  %s ?", b.c_str()); continue; }
            printf("  %s (%.3f %.3f %.3f)", b.c_str(), p[i].trans.x, p[i].trans.y, p[i].trans.z);
        }
        printf("\n");
    }
    printf("rest");
    for (const auto &b : bones) {
        int i = s->index(tt::crc64(b));
        if (i >= 0) printf("  %s (%.3f %.3f %.3f)", b.c_str(), r[i].trans.x, r[i].trans.y, r[i].trans.z);
    }
    printf("\n");
    return 0;
}
