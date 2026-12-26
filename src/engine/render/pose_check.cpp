// Debug, TOMI_POSE_CHECK=1: says when a character jumps from one drawn frame to the next.
//
// Every frame each posed character's bones (those its meshes hang on) are put in the world and compared
// with the frames before and after: a bone that moves far in one frame and hardly in the frames around it
// is a jump - a wrong or missing fade, a pose falling back for a moment, a character put somewhere else.
// The line says how far, which bone (its groups), whether the camera cut in that frame or right next to it
// (then nobody sees it), whether he is in the picture, and which chores began or ended there.
//   TOMI_POSE_CHECK_MIN=0.08: the smallest jump reported (metres)
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <deque>

#include "anim/pose.h"
#include "platform.h"
#include "render/renderer.h"
#include "resource.h"
#include "scene/world.h"

namespace tt {

namespace {

struct Frame {
    long n = -1;                            // the drawn frame
    float t = 0;                            // game time
    std::vector<Vec3> at;                   // the used bones in the world
    std::vector<std::string> plays;         // the chores that move him
    Transform place;                        // where he stands
    float walk = 0;                         // how much of the walk is in it
    bool seen = false;
};
struct Person {
    std::vector<int> bones;                 // (skeleton indices)
    std::deque<Frame> last;                 // up to 5
};
std::unordered_map<std::string, Person> g_people;
struct Cam { long n = -1; Transform at; std::string name; };
std::deque<Cam> g_cams;

float dist(const Vec3 &a, const Vec3 &b) {
    const Vec3 d = a - b;
    return std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
}

}  // namespace

bool pose_check_on() {
    static const bool v = getenv("TOMI_POSE_CHECK") != nullptr;
    return v;
}

void Renderer::pose_check(const Camera &cam, const Transform &ct, long frame, float time) {
    static const float kMin = getenv("TOMI_POSE_CHECK_MIN") ? (float)atof(getenv("TOMI_POSE_CHECK_MIN")) : 0.08f;
    g_cams.push_back({frame, ct, cam.agent ? cam.agent->name : std::string()});
    while (g_cams.size() > 8) g_cams.pop_front();
    // the camera cut going into frame n?
    auto cut = [&](long n) {
        for (size_t i = 1; i < g_cams.size(); i++) {
            if (g_cams[i].n != n) continue;
            const Cam &a = g_cams[i - 1], &b = g_cams[i];
            const Vec3 fa = rotate(a.at.rot, Vec3{0, 0, 1}), fb = rotate(b.at.rot, Vec3{0, 0, 1});
            return a.name != b.name || dist(a.at.trans, b.at.trans) > 0.5f || fa.x * fb.x + fa.y * fb.y + fa.z * fb.z < 0.97f;
        }
        return false;
    };
    for (auto &kv : poses_) {
        Agent *a = kv.first.first;
        const SkeletonData *skel = kv.first.second;
        const std::vector<Transform> &now = kv.second;
        if (!a || !skel || now.size() != skel->bones.size()) continue;
        Person &p = g_people[a->name];
        auto ub = pose_check_bones_.find(skel);
        if (ub == pose_check_bones_.end()) continue;
        if (p.bones.size() != ub->second.size()) { p.bones.assign(ub->second.begin(), ub->second.end()); p.last.clear(); }
        const Transform w = placed(a);
        Frame f;
        f.n = frame;
        f.t = time;
        for (int b : p.bones) f.at.push_back(w.trans + rotate(w.rot, now[(size_t)b].trans));
        f.place = w;
        if (walks_)
            if (auto wk = walks_->find(a->name); wk != walks_->end()) f.walk = wk->second.contribution;
        {   // in the picture? (his middle within the camera's cone)
            Vec3 c{0, 0, 0};
            for (const Vec3 &v : f.at) c = c + v * (1.0f / (float)f.at.size());
            const Vec3 d = unrotate(ct.rot, c - ct.trans);
            const float half = std::tan(cam.fov * 0.5f * 0.01745329f) * 1.35f;
            f.seen = d.z > 0.1f && std::fabs(d.x) < d.z * half * 1.9f && std::fabs(d.y) < d.z * half * 1.4f;
        }
        if (auto m = agent_ctl_.find(lower(a->name)); m != agent_ctl_.end())
            for (const auto &e : m->second)
                if (e.first->contribution > 0.001f) f.plays.push_back(e.first->chore);
        if (!p.last.empty() && p.last.back().n != frame - 1) p.last.clear();   // (not drawn in between)
        p.last.push_back(std::move(f));
        while (p.last.size() > 5) p.last.pop_front();
        if (p.last.size() < 5) continue;
        const Frame &f0 = p.last[0], &f1 = p.last[1], &f2 = p.last[2], &f3 = p.last[3];
        // the jump from f1 to f2, against f0 -> f1 and f2 -> f3
        float worst = 0, wb = 0, wa = 0;
        int which = -1, moved = 0;
        for (size_t i = 0; i < p.bones.size(); i++) {
            const float d = dist(f1.at[i], f2.at[i]);
            if (d < kMin) continue;
            const float before = dist(f0.at[i], f1.at[i]), after = dist(f2.at[i], f3.at[i]);
            if (d < 3.0f * std::max(before, after)) continue;
            moved++;
            if (d > worst) { worst = d; wb = before; wa = after; which = p.bones[i]; }
        }
        if (which < 0) continue;
        std::string began, ended, playing;
        for (const auto &x : f2.plays) if (std::find(f1.plays.begin(), f1.plays.end(), x) == f1.plays.end()) began += " " + x;
        for (const auto &x : f1.plays) if (std::find(f2.plays.begin(), f2.plays.end(), x) == f2.plays.end()) ended += " " + x;
        for (const auto &x : f2.plays) playing += " " + x;
        std::string groups;
        for (const auto &g : skel->bones[(size_t)which].groups) groups += (groups.empty() ? "" : ",") + g.first;
        const Vec3 fw1 = rotate(f1.place.rot, Vec3{0, 0, 1}), fw2 = rotate(f2.place.rot, Vec3{0, 0, 1});
        const float turn = std::acos(std::min(1.0f, std::max(-1.0f, fw1.x * fw2.x + fw1.y * fw2.y + fw1.z * fw2.z))) * 57.29578f;
        plat_log(PLAT_LOG_INFO, "jump frame %ld t %.2f %s: %.2f m (before %.2f, after %.2f), %d of %zu bones, most %016llx [%s]; %s%s; began:%s; ended:%s; playing:%s; "
                 "moved %.2f m, turned %.0f deg, walk %.2f -> %.2f",
                 f2.n, f2.t, a->name.c_str(), worst, wb, wa, moved, p.bones.size(), (unsigned long long)skel->bones[(size_t)which].name, groups.c_str(),
                 cut(f2.n) ? "CUT" : cut(f1.n) || cut(f3.n) || cut(f3.n + 1) ? "CUT next to it" : "no cut", f1.seen && f2.seen ? ", in the picture" : "", began.empty() ? " -" : began.c_str(),
                 ended.empty() ? " -" : ended.c_str(), playing.empty() ? " -" : playing.c_str(), dist(f1.place.trans, f2.place.trans), turn, f1.walk, f2.walk);
    }
}

}  // namespace tt
