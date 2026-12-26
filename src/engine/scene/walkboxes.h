// Walk boxes: the triangles characters may stand on, and path finding over them
// (iPad GameEngine/WalkBoxes.cpp, WalkPath.cpp, PathMover.cpp).
//
// A .wbox file (class WalkBoxes) holds triangles (three vertex indices, three edges with the
// neighbouring triangle across each, per-corner offsets that pull the corner inward by the walker's
// radius) and vertices. Path finding (WalkBoxes::FindPath 0x314170) is an A* search over triangles:
// it leaves a triangle through an edge at a "gate point" (GetGatePoint 0x313a98: the edge shrunk by
// the radius, the point on it nearest the straight line towards the goal) and ends with straight
// segments start -> gates -> goal. Points off the walk boxes are first moved onto them
// (GetPointOnWalkBoxes).
#pragma once

#include <string>
#include <vector>

#include "math/vec.h"
#include "meta/meta.h"

namespace tt {

class WalkBoxes {
public:
    struct Edge { int dest = -1, dest_edge = -1; float max_radius = 0; };
    struct Tri {
        int v[3] = {0, 0, 0};
        Edge e[3];
        int offset[3] = {0, 0, 0};   // mVertOffsets: index into the normals
        float scale[3] = {0, 0, 0};  // mVertScales
        uint32_t flags = 0;          // 0x20 / 0x40: disabled
    };

    std::string name;
    std::vector<Vec3> verts, normals;
    std::vector<Tri> tris;

    bool load(const MetaValue &v);
    bool enabled(int t) const { return (tris[t].flags & 0x60) == 0; }
    void disable_tri(int t, bool off);
    void enable_all();

    // GetPointOnTri 0x3132a8: is p (moved onto the triangle's plane) inside the triangle shrunk by
    // radius? `out` (optional) gets p on the plane when inside, else the nearest point on the edges
    bool point_on_tri(int t, const Vec3 &p, float radius, Vec3 *out) const;
    int tri_containing(const Vec3 &p) const;                 // GetTriangleContainingPoint, -1 if none
    // GetPointOnWalkBoxes: the nearest point on any enabled triangle; false without triangles
    bool nearest_point(const Vec3 &p, float radius, Vec3 &out) const;
    // FindPath: the corners of the path (start first, goal last); `partial`: when the goal cannot
    // be reached, the path goes to the reachable point nearest to it. Empty when nothing works.
    std::vector<Vec3> find_path(const Vec3 &start, const Vec3 &goal, float radius, bool partial = true);

private:
    Vec3 corner(int t, int i, float radius) const;
    Vec3 gate_point(int t, int edge, float radius, const Vec3 &from, const Vec3 &to) const;
};

}  // namespace tt
