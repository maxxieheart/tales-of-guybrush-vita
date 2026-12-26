// Agent nodes and cameras (iPad Node.cpp, Camera.cpp). See world.h.
#include <cstdlib>
#include "platform.h"
#include <algorithm>
#include <cmath>

#include "props/property_set.h"
#include "scene/world.h"

namespace tt {

Transform world_transform(const Agent *a) {
    if (!a->parent) return a->local;
    return a->local * world_transform(a->parent);   // CalcGlobalPosAndQuat: local * parent.global
}

// ... with what hangs on a character's bone at that bone (world_transform leaves it at the character's feet). fxcontainer.lua
// asks for it to lay the glow around Guybrush's poxed hand, a new wisp every 0 - 0.2 s from the beach to the end: without it
// they rose from the ground between his boots. TOMI_NO_BONE_PLACES=1: as before.
Transform world_transform_on_bone(const Agent *a) {
    if (!a->parent) return a->local;
    static const bool off = getenv("TOMI_NO_BONE_PLACES") != nullptr;
    const Transform p = world_transform_on_bone(a->parent);
    if (off || !a->attach_node || a->bone_node != a->attach_node || a->bone_parent != a->parent) return a->local * p;
    return (a->local * a->bone_at) * p;
}

// Where an agent is for a click, and on the screen. In chapter 3 the Voodoo Lady's locket opens by its bones, and its
// button and the square picture are boxes hanging on them: left at the locket's own place they lay on the round
// picture, the square one could not be clicked at all and the chapter not be finished. TOMI_NO_BONE_PICK=1: as before.
Transform pick_transform(const Agent *a) {
    static const bool off = getenv("TOMI_NO_BONE_PICK") != nullptr;
    return off ? world_transform(a) : world_transform_on_bone(a);
}

// world = rotate(P.rot, local.trans) + P.trans  ->  local.trans = P.rot^-1 (world - P.trans)
void set_world_position(Agent *a, const Vec3 &p) {
    if (!a->parent) { a->local.trans = p; return; }
    Transform pt = world_transform(a->parent);
    a->local.trans = unrotate(pt.rot, p - pt.trans);
}

// world.rot = P.rot * local.rot  ->  local.rot = P.rot^-1 * world.rot
void set_world_rotation(Agent *a, const Quat &q) {
    if (!a->parent) { a->local.rot = q; return; }
    a->local.rot = normalized(conj(world_transform(a->parent).rot) * q);
}

void attach(Agent *child, Agent *parent, bool keep_world) {
    Transform w = world_transform(child);
    if (child->parent) {                             // UnAttach
        auto &c = child->parent->children;
        c.erase(std::remove(c.begin(), c.end(), child), c.end());
        child->parent = nullptr;
        if (keep_world) child->local = w;
        if (const char *tr = getenv("TOMI_POS_TRACE"); tr && child->name == tr)   // debug
            plat_log(PLAT_LOG_INFO, "detach %s at %.3f %.3f %.3f", child->name.c_str(), w.trans.x, w.trans.y, w.trans.z);
    }
    if (!parent || parent == child) return;
    for (Agent *p = parent; p; p = p->parent) if (p == child) return;   // no cycles
    child->parent = parent;
    parent->children.push_back(child);
    if (keep_world) {
        set_world_position(child, w.trans);
        set_world_rotation(child, w.rot);
    }
}

namespace {
// GetAdjustedFOV 0x89dc4: vertical = fov / (4/3) in radians; horizontal = vertical * w / h
void fovs(const Camera &c, int w, int h, float &hfov, float &vfov) {
    vfov = c.fov / 1.3333333730697632f * kDegToRad;
    hfov = vfov * ((float)w / (float)h);
}
}  // namespace

Vec3 world_to_viewport(const Camera &c, const Vec3 &p, int w, int h) {
    Vec3 v = to_local(world_transform(c.agent), p);  // operator/(Vector3, Transform)
    float z = v.z == 0 ? -9.999999974752427e-07f : v.z;
    float hw = w * 0.5f, hh = h * 0.5f, hfov, vfov;
    fovs(c, w, h, hfov, vfov);
    float f = hh / std::tan(vfov * 0.5f);
    return {(hw - f * v.x / z) / (float)w, (hh - f * v.y / z) / (float)h, z};
}

// A conservative frustum test: the box is out when all its corners are beyond one of the six
// planes (near, far, left, right, top, bottom) in the camera's frame (z forward).
void frustum_tangents(const Camera &c, int w, int h, float &th, float &tv) {
    float hfov, vfov;
    fovs(c, w, h, hfov, vfov);
    th = std::tan(hfov * 0.5f);
    tv = std::tan(vfov * 0.5f);
}

bool box_visible(const Camera &c, const Vec3 &mn, const Vec3 &mx, const Transform &t, int w, int h) {
    Transform cam = world_transform(c.agent);
    float hfov, vfov;
    fovs(c, w, h, hfov, vfov);
    float th = std::tan(hfov * 0.5f), tv = std::tan(vfov * 0.5f);
    Vec3 corners[8];
    for (int i = 0; i < 8; i++) {
        Vec3 l{(i & 1) ? mx.x : mn.x, (i & 2) ? mx.y : mn.y, (i & 4) ? mx.z : mn.z};
        Vec3 wpos = rotate(t.rot, l) + t.trans;
        corners[i] = to_local(cam, wpos);
    }
    auto all_out = [&](auto test) {
        for (const Vec3 &v : corners) if (!test(v)) return false;
        return true;
    };
    if (all_out([&](const Vec3 &v) { return v.z < c.near_clip; })) return false;
    if (all_out([&](const Vec3 &v) { return v.z > c.far_clip; })) return false;
    if (all_out([&](const Vec3 &v) { return v.x > th * v.z; })) return false;
    if (all_out([&](const Vec3 &v) { return v.x < -th * v.z; })) return false;
    if (all_out([&](const Vec3 &v) { return v.y > tv * v.z; })) return false;
    if (all_out([&](const Vec3 &v) { return v.y < -tv * v.z; })) return false;
    return true;
}

// Agent::SetHidden / SetVisibile 0x31c078: the flag, the run-time "Runtime: Visible" key (which
// the renderer and scripts read), and for the scene's own agent the scene's visibility.
void set_agent_hidden(Agent *a, bool hide) {
    if (const char *tr = getenv("TOMI_HIDE_TRACE"); tr && a->name == tr)   // debug
        plat_log(PLAT_LOG_INFO, "hide %s -> %d (parent %s)", a->name.c_str(), hide, a->parent ? a->parent->name.c_str() : "-");
    a->hidden = hide;
    if (a->props) {
        MetaValue b;
        b.kind = MetaValue::Bool;
        b.type = "bool";
        b.i = !hide;
        a->props->set(crc64("Runtime: Visible"), b);
    }
    if (a->scene && a->scene->scene_agent == a) {
        if (a->scene->hidden != hide && getenv("TOMI_SCENE_HIDE_LOG")) plat_log(PLAT_LOG_INFO, "scene %s hidden %d by its agent", a->scene->name.c_str(), (int)hide);   // debug
        a->scene->hidden = hide;
    }
    // WalkAnimator::SetHidden 0x27152c: the character's shadow agent ("<name>_shadow", attached to
    // it by WalkAnimator::SetShadow) is hidden and shown with it
    const std::string shadow = a->name + "_shadow";
    for (Agent *c : a->children)
        if (c->name == shadow && c->hidden != hide) set_agent_hidden(c, hide);
}

}  // namespace tt
