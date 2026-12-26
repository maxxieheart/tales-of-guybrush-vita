#include <cstdlib>
#include "scene/walkboxes.h"
#include "platform.h"

#include <cmath>
#include <queue>

namespace tt {

namespace {

Vec3 cross(const Vec3 &a, const Vec3 &b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float dot(const Vec3 &a, const Vec3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float dist(const Vec3 &a, const Vec3 &b) { Vec3 d = a - b; return std::sqrt(dot(d, d)); }
Vec3 normalize(Vec3 v) { float l = std::sqrt(dot(v, v)); return l > 0 ? v * (1 / l) : v; }

// SegPointNearestPoint: the point of segment [a, b] nearest p
Vec3 seg_point(const Vec3 &a, const Vec3 &b, const Vec3 &p) {
    Vec3 ab = b - a;
    float l2 = dot(ab, ab);
    float t = l2 > 0 ? dot(p - a, ab) / l2 : 0;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return a + ab * t;
}

// SegSegNearestPoints: the point of [a, b] nearest to segment [c, d]
Vec3 seg_seg(const Vec3 &a, const Vec3 &b, const Vec3 &c, const Vec3 &d) {
    Vec3 u = b - a, v = d - c, w = a - c;
    float A = dot(u, u), B = dot(u, v), C = dot(v, v), D = dot(u, w), E = dot(v, w);
    float den = A * C - B * B, s, t;
    if (A <= 0) return a;
    if (den < 1e-12f) { s = 0; t = C > 0 ? E / C : 0; }
    else { s = (B * E - C * D) / den; t = (A * E - B * D) / den; }
    if (s < 0) s = 0; else if (s > 1) s = 1;
    // re-clamp t, then s again for the clamped t
    t = C > 0 ? (B * s + E) / C : 0;
    if (t < 0) { t = 0; s = -D / A; } else if (t > 1) { t = 1; s = (B - D) / A; }
    if (s < 0) s = 0; else if (s > 1) s = 1;
    return a + u * s;
}

const float kEps = -9.999999747378752e-06f;

}  // namespace

bool WalkBoxes::load(const MetaValue &v) {
    verts.clear(); normals.clear(); tris.clear();
    if (const MetaValue *n = v.member("mName")) name = n->s;
    auto vec3 = [](const MetaValue &m) {
        Vec3 r;
        if (m.items.size() >= 3) r = {(float)m.items[0].f, (float)m.items[1].f, (float)m.items[2].f};
        return r;
    };
    if (const MetaValue *vs = v.member("mVerts"))
        for (const auto &x : vs->items) if (const MetaValue *p = x.member("mPos")) verts.push_back(vec3(*p));
    if (const MetaValue *ns = v.member("mNormals"))
        for (const auto &x : ns->items) normals.push_back(vec3(x));
    const MetaValue *ts = v.member("mTris");
    if (!ts) return false;
    for (const auto &x : ts->items) {
        Tri t;
        if (const MetaValue *f = x.member("mFlags")) if (const MetaValue *ff = f->member("mFlags")) t.flags = (uint32_t)ff->i;
        const MetaValue *vi = x.member("mVerts"), *ei = x.member("mEdgeInfo");
        const MetaValue *vo = x.member("mVertOffsets"), *vsc = x.member("mVertScales");
        for (int i = 0; i < 3; i++) {
            if (vi && i < (int)vi->items.size()) t.v[i] = (int)vi->items[i].i;
            if (vo && i < (int)vo->items.size()) t.offset[i] = (int)vo->items[i].i;
            if (vsc && i < (int)vsc->items.size()) t.scale[i] = (float)vsc->items[i].f;
            if (ei && i < (int)ei->items.size()) {
                const MetaValue &e = ei->items[i];
                if (const MetaValue *d = e.member("mEdgeDest")) t.e[i].dest = (int)d->i;
                if (const MetaValue *d = e.member("mEdgeDestEdge")) t.e[i].dest_edge = (int)d->i;
                if (const MetaValue *d = e.member("mMaxRadius")) t.e[i].max_radius = (float)d->f;
            }
        }
        tris.push_back(t);
    }
    for (const Tri &t : tris)
        for (int i = 0; i < 3; i++)
            if (t.v[i] < 0 || t.v[i] >= (int)verts.size()) return false;
    return true;
}

void WalkBoxes::disable_tri(int t, bool off) {
    if (t < 0 || t >= (int)tris.size()) return;
    if (off) tris[t].flags |= 0x20;
    else tris[t].flags &= ~0x20u;
}

void WalkBoxes::enable_all() { for (Tri &t : tris) t.flags &= ~0x60u; }

// a corner pulled inward: v + normal[offset] * scale * radius
Vec3 WalkBoxes::corner(int t, int i, float radius) const {
    const Tri &tr = tris[t];
    Vec3 p = verts[tr.v[i]];
    if (radius != 0 && tr.offset[i] >= 0 && tr.offset[i] < (int)normals.size())
        p = p + normals[tr.offset[i]] * (tr.scale[i] * radius);
    return p;
}

bool WalkBoxes::point_on_tri(int t, const Vec3 &p, float radius, Vec3 *out) const {
    if (tris[t].flags & 0x40) return false;
    Vec3 c[3] = {corner(t, 0, radius), corner(t, 1, radius), corner(t, 2, radius)};
    Vec3 n = normalize(cross(c[1] - c[0], c[2] - c[0]));
    Vec3 q = p - n * dot(p - c[0], n);                   // Plane::Snap
    bool inside = true;
    Vec3 best = q;
    float bestd = 1e30f;
    for (int i = 0; i < 3; i++) {
        const Vec3 &a = c[i], &b = c[(i + 1) % 3];
        if (dot(cross(b - a, q - a), n) < kEps) {
            inside = false;
            Vec3 e = seg_point(a, b, q);
            float d = dist(e, q);
            if (d < bestd) { bestd = d; best = e; }
        }
    }
    if (out) *out = best;
    return inside;
}

int WalkBoxes::tri_containing(const Vec3 &p) const {
    for (int t = 0; t < (int)tris.size(); t++)
        if (point_on_tri(t, p, 0, nullptr)) return t;
    return -1;
}

bool WalkBoxes::nearest_point(const Vec3 &p_in, float radius, Vec3 &out) const {
    // (a copy: find_path passes the same point as p and out - with the reference, each better
    // candidate moved the point being measured from, and the goal 3 m off the deck's side was
    // snapped to the first triangle's nearest point and then to its neighbours')
    const Vec3 p = p_in;
    float bestd = 1e30f;
    bool any = false;
    for (int t = 0; t < (int)tris.size(); t++) {
        if (!enabled(t)) continue;
        Vec3 q;
        point_on_tri(t, p, radius, &q);
        float d = dist(q, p);
        if (static const bool nl = getenv("TOMI_NEAREST_LOG") != nullptr; nl)   // debug
            plat_log(PLAT_LOG_INFO, "nearest to (%.3f %.3f %.3f) tri %d flags %x: %.3f %.3f %.3f d %.3f", p.x, p.y, p.z, t, tris[t].flags, q.x, q.y, q.z, d);
        if (d < bestd) { bestd = d; out = q; any = true; }
    }
    return any;
}

Vec3 WalkBoxes::gate_point(int t, int e, float radius, const Vec3 &from, const Vec3 &to) const {
    Vec3 a = verts[tris[t].v[e]], b = verts[tris[t].v[(e + 1) % 3]];
    Vec3 d = normalize(b - a) * radius;
    if (dist(a, b) > 2 * radius) { a = a + d; b = b - d; }
    else { a = b = (a + b) * 0.5f; }
    return seg_seg(a, b, from, to);
}

std::vector<Vec3> WalkBoxes::find_path(const Vec3 &start_in, const Vec3 &goal_in, float radius, bool partial) {
    std::vector<Vec3> path;
    if (tris.empty()) return path;
    Vec3 start = start_in, goal = goal_in;
    int st = tri_containing(start);
    if (st < 0 && nearest_point(start, radius, start)) st = tri_containing(start);
    int gt = tri_containing(goal);
    if (gt < 0 && nearest_point(goal, radius, goal)) gt = tri_containing(goal);
    if (static const bool nl = getenv("TOMI_NEAREST_LOG") != nullptr; nl)   // debug
        plat_log(PLAT_LOG_INFO, "find_path goal (%.3f %.3f %.3f) -> (%.3f %.3f %.3f) tri %d, start tri %d", goal_in.x, goal_in.y, goal_in.z,
                 goal.x, goal.y, goal.z, gt, st);
    if (st < 0 || gt < 0) return path;
    if (st == gt) return {start, goal};

    struct Node { int tri; Vec3 gate; float g, h; int parent; };
    std::vector<Node> nodes;
    std::vector<char> closed(tris.size(), 0);
    auto cmp = [&](int a, int b) { return nodes[a].g + nodes[a].h > nodes[b].g + nodes[b].h; };
    std::priority_queue<int, std::vector<int>, decltype(cmp)> open(cmp);
    closed[st] = 1;
    // (`from` by value: given as nodes[i].gate it pointed into the vector that push_back moves - from the second
    // edge on the way was measured from freed memory, and he could take a wrong path or none)
    auto expand = [&](int from_tri, const Vec3 from, float g, int parent) {
        for (int e = 0; e < 3; e++) {
            const Edge &ed = tris[from_tri].e[e];
            if (ed.dest < 0 || ed.dest >= (int)tris.size() || closed[ed.dest] || !enabled(ed.dest)) continue;
            Vec3 gp = gate_point(from_tri, e, radius, from, goal);
            nodes.push_back({ed.dest, gp, g + dist(from, gp), dist(gp, goal), parent});
            open.push((int)nodes.size() - 1);
        }
    };
    expand(st, start, 0, -1);
    int best = -1, found = -1;
    while (!open.empty()) {
        int i = open.top();
        open.pop();
        int t = nodes[i].tri;
        if (closed[t]) continue;
        closed[t] = 1;
        if (best < 0 || nodes[i].h < nodes[best].h) best = i;
        if (t == gt) { found = i; break; }
        expand(t, nodes[i].gate, nodes[i].g, i);
    }
    if (found < 0) {
        if (!partial || best < 0) return path;
        Vec3 q;                                         // the reachable point nearest the goal
        point_on_tri(nodes[best].tri, goal, radius, &q);
        return find_path(start_in, q, radius, false);
    }
    std::vector<Vec3> rev = {goal};
    for (int i = found; i >= 0; i = nodes[i].parent) rev.push_back(nodes[i].gate);
    rev.push_back(start);
    path.assign(rev.rbegin(), rev.rend());
    return path;
}

}  // namespace tt
