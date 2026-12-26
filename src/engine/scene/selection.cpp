// Picking agents on screen (iPad Selectable::FindSelectableObject 0x264960,
// Selectable::IsBeneathDevicePos 0x264db4, Camera::ViewportPosToDirVector).
//
// For every selectable agent (module_selectable.prop) that is shown, in a shown scene, and is not
// its scene's camera: a ray from the scene's view camera through the viewport point is taken into
// the agent's frame and tested against its box ("Extents Min / Max"); a camera inside the box does
// not pick it. The hit of the highest scene priority wins, then the nearest one.
#include <cmath>
#include <cstdlib>

#include "props/property_set.h"
#include "scene/world.h"

namespace tt {

bool agent_box(World &w, Agent *a, Vec3 &mn, Vec3 &mx);   // api_node.cpp

// the world direction through viewport point (vx, vy) (0..1, y down): the inverse of
// world_to_viewport (node.cpp)
Vec3 viewport_to_dir(const Camera &c, float vx, float vy, int w, int h) {
    // world_to_viewport: x = (w/2 - f X/Z) / w, y = (h/2 - f Y/Z) / h, f = (h/2) / tan(vfov/2)
    // -> at Z = 1: X = (w/2 - x w) / f, Y = (h/2 - y h) / f
    float vfov = c.fov / 1.3333333730697632f * kDegToRad;
    float f = 0.5f * h / std::tan(vfov * 0.5f);
    Vec3 local{(0.5f * w - vx * w) / f, (0.5f * h - vy * h) / f, 1};
    return rotate(world_transform(c.agent).rot, local);
}

// Whether the player can click an agent is one thing in the original: the Selectable's flag (+0x28), which
// is its property "Game Selectable". AgentSetSelectable writes that property: the jungle's script switches
// an idol and its wheels with AgentSetSelectable(a, not a.mProps["Game Selectable"]), and the map's places
// are not "Game Selectable" in the scene file until map.lua calls AgentSetSelectable for them. The port kept
// a flag of its own and wanted both: the unlocked places on the map and the idols could never be clicked, so
// chapter 1 could not be finished. TOMI_SELECTABLE_FLAG=1: as before.
static bool selectable_flag_old() {
    static const bool old = getenv("TOMI_SELECTABLE_FLAG") != nullptr;
    return old;
}

bool game_selectable(World &w, Agent *a) {
    if (selectable_flag_old() && !a->selectable) return false;
    static const uint64_t kGame = crc64("Game Selectable");
    const PropertySet::Key *gs = a->props->find(kGame, w.props());
    return !(gs && gs->value.kind == MetaValue::Bool && !gs->value.i);
}

void set_game_selectable(Agent *a, bool on) {
    if (selectable_flag_old()) { a->selectable = on; return; }
    MetaValue v;
    v.kind = MetaValue::Bool;
    v.type = "bool";
    v.i = on;
    const uint64_t crc = crc64("Game Selectable");
    a->props->set(crc, v);
    if (PropertySet::Key *k = a->props->find_local(crc)) if (k->name.empty()) k->name = "Game Selectable";
}

namespace {

// BoundingBox::CollideWithLine: the segment o + t d (t in 0..1) against an axis-aligned box;
// the entry t when it hits
bool segment_box(const Vec3 &o, const Vec3 &d, const Vec3 &mn, const Vec3 &mx, float &t_hit) {
    float t0 = 0, t1 = 1;
    const float os[3] = {o.x, o.y, o.z}, ds[3] = {d.x, d.y, d.z};
    const float lo[3] = {std::fmin(mn.x, mx.x), std::fmin(mn.y, mx.y), std::fmin(mn.z, mx.z)};
    const float hi[3] = {std::fmax(mn.x, mx.x), std::fmax(mn.y, mx.y), std::fmax(mn.z, mx.z)};
    for (int i = 0; i < 3; i++) {
        if (std::fabs(ds[i]) < 1e-12f) {
            if (os[i] < lo[i] || os[i] > hi[i]) return false;
            continue;
        }
        float a = (lo[i] - os[i]) / ds[i], b = (hi[i] - os[i]) / ds[i];
        if (a > b) std::swap(a, b);
        if (a > t0) t0 = a;
        if (b < t1) t1 = b;
        if (t0 > t1) return false;
    }
    t_hit = t0;
    return true;
}

bool inside(const Vec3 &p, const Vec3 &mn, const Vec3 &mx) {
    return p.x >= std::fmin(mn.x, mx.x) && p.x <= std::fmax(mn.x, mx.x) && p.y >= std::fmin(mn.y, mx.y) &&
           p.y <= std::fmax(mn.y, mx.y) && p.z >= std::fmin(mn.z, mx.z) && p.z <= std::fmax(mn.z, mx.z);
}

// the ray of a viewport point against one agent; distance along the ray (in units of the far
// distance) when it hits
bool ray_hits(World &w, Agent *a, const Camera &cam, float vx, float vy, float &t) {
    Vec3 mn, mx;
    if (!agent_box(w, a, mn, mx)) return false;
    Transform cam_t = world_transform(cam.agent), at = pick_transform(a);
    Vec3 dir = viewport_to_dir(cam, vx, vy, w.viewport_w, w.viewport_h);
    float far = cam.far_clip > 0 ? cam.far_clip : 1000.0f;
    Vec3 o = to_local(at, cam_t.trans);                                 // operator/(Vector3, Transform)
    Vec3 d = unrotate(at.rot, dir * far);
    if (inside(o, mn, mx)) return false;                               // PointInBox: not picked
    return segment_box(o, d, mn, mx, t);
}

}  // namespace

// Selectable::FindSelectableObject(x, y, game only)
Agent *agent_at_viewport(World &w, float vx, float vy, bool game_only) {
    Agent *best = nullptr;
    int best_pri = -0x7fffffff;
    float best_t = 9999999.0f;
    for (const auto &s : w.scenes()) {
        if (s->hidden) continue;
        Camera *cam = s->view_camera();
        if (!cam) continue;
        if (s->priority < best_pri) continue;
        for (auto &up : s->agents) {
            Agent *a = up.get();
            if (a->hidden || a == cam->agent) continue;
            if (!a->props->has_parent("module_selectable.prop", w.props())) continue;
            if (game_only && !game_selectable(w, a)) continue;
            float t;
            if (!ray_hits(w, a, *cam, vx, vy, t)) continue;
            if (s->priority > best_pri || t < best_t) {
                best = a;
                best_t = t;
                best_pri = s->priority;
            }
        }
    }
    return best;
}

// Selectable::IsBeneathDevicePos
bool agent_beneath_viewport(World &w, Agent *a, float vx, float vy) {
    if (!a || !a->scene) return false;
    Camera *cam = a->scene->view_camera();
    float t;
    return cam && ray_hits(w, a, *cam, vx, vy, t);
}

}  // namespace tt
