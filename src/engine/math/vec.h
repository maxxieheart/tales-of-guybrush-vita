// Vector / quaternion / transform maths with the original's conventions (iPad build):
//   Quaternion::operator* 0x8d4b0     Hamilton product a * b, quaternions stored (x, y, z, w)
//   operator*(Vector3, Quaternion) 0x11d79c   v rotated by q (the standard q v q* matrix)
//   operator/(Vector3, Quaternion) 0x8e1d8    the inverse rotation
//   Transform::operator* 0x8e14c      a * b with a the PARENT: .rot = a.rot * b.rot,
//                                     .trans = a.rot(b.trans) + a.trans (checked 2026-12-09 from the
//                                     registers: r1 = a, r2 = b; Quaternion::operator* 0x8d4b0 is the
//                                     Hamilton product a * b)
//   Node::CalcGlobalPosAndQuat 0x8e870  global = parent.global * local
// The port writes the product child-first: operator*(local, parent) below is the original's
// parent * local - rotation parent.rot * local.rot, translation parent.rot(local.trans) +
// parent.trans. (Until 2026-12-09 the rotation was local.rot * parent.rot: wrong whenever both
// rotate - skeleton arms stayed near the rest pose.)
//   Quaternion::SetEuler 0x11da78 / GetEuler 0x11db60   radians, x / y / z as below
//   Polar::Polar(Vector3) 0x11d358
#pragma once

#include <cmath>

namespace tt {

struct Vec3 { float x = 0, y = 0, z = 0; };
struct Quat { float x = 0, y = 0, z = 0, w = 1; };
struct Transform { Quat rot; Vec3 trans; };

inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }

inline Quat operator*(const Quat &a, const Quat &b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y + a.y * b.w + a.z * b.x - a.x * b.z,
            a.w * b.z + a.z * b.w + a.x * b.y - a.y * b.x,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline Quat conj(const Quat &q) { return {-q.x, -q.y, -q.z, q.w}; }

// operator*(Vector3, Quaternion): the rotation matrix of q applied to v
inline Vec3 rotate(const Quat &q, const Vec3 &v) {
    float x2 = q.x + q.x, y2 = q.y + q.y, z2 = q.z + q.z;
    float wx = q.w * x2, wy = q.w * y2, wz = q.w * z2;
    float xx = q.x * x2, xy = q.x * y2, xz = q.x * z2;
    float yy = q.y * y2, yz = q.y * z2, zz = q.z * z2;
    return {v.x * (1 - yy - zz) + v.y * (xy - wz) + v.z * (xz + wy),
            v.x * (xy + wz) + v.y * (1 - xx - zz) + v.z * (yz - wx),
            v.x * (xz - wy) + v.y * (yz + wx) + v.z * (1 - xx - yy)};
}
inline Vec3 unrotate(const Quat &q, const Vec3 &v) { return rotate(conj(q), v); }

// Transform::operator*
inline Transform operator*(const Transform &a, const Transform &b) {   // a: local, b: parent
    return {b.rot * a.rot, rotate(b.rot, a.trans) + b.trans};
}
// operator/(Vector3, Transform): the point in the transform's frame
inline Vec3 to_local(const Transform &t, const Vec3 &v) { return unrotate(t.rot, v - t.trans); }

inline Quat normalized(Quat q) {
    float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (n > 0) { q.x /= n; q.y /= n; q.z /= n; q.w /= n; }
    return q;
}

// Quaternion::SetEuler(x, y, z), radians
inline Quat from_euler(float x, float y, float z) {
    float sx = std::sin(x * 0.5f), cx = std::cos(x * 0.5f);
    float sy = std::sin(y * 0.5f), cy = std::cos(y * 0.5f);
    float sz = std::sin(z * 0.5f), cz = std::cos(z * 0.5f);
    Quat q;
    q.w = cx * (cy * cz) + sx * (sy * sz);
    q.x = sx * (cy * cz) - cx * (sy * sz);
    q.y = cz * (cx * sy) + sz * (sx * cy);
    q.z = sz * (cx * cy) - cz * (sx * sy);
    return normalized(q);
}

// Quaternion::GetEuler -> x, y, z radians (singular at |x*y + z*w| > 0.499)
inline Vec3 to_euler(const Quat &q) {
    float t = q.x * q.y + q.z * q.w;
    if (t > 0.499f) return {0, (float)(2.0 * std::atan2((double)q.x, (double)q.w)), 1.5707963705062866f};
    if (t < -0.499f) return {0, (float)(-2.0 * std::atan2((double)q.x, (double)q.w)), -1.5707963705062866f};
    float y = (float)std::atan2((double)(2 * q.y * q.w - 2 * q.x * q.z), (double)(1 - 2 * q.y * q.y - 2 * q.z * q.z));
    float z = std::asin(2 * t);
    float x = (float)std::atan2((double)(2 * q.x * q.w - 2 * q.y * q.z), (double)(1 - 2 * q.x * q.x - 2 * q.z * q.z));
    return {x, y, z};
}

// Polar::Polar(Vector3): r = length, theta = atan2(x, z), phi = -asin(y / r)
struct Polar { float r, theta, phi; };
inline Polar to_polar(Vec3 v) {
    float r = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (r > 0) { v.x /= r; v.y /= r; v.z /= r; }
    return {r, (float)std::atan2((double)v.x, (double)v.z), -std::asin(v.y)};
}

const float kRadToDeg = 57.29578f;              // 0x34fc60, 0x3431b0
const float kDegToRad = 0.01745329238474369f;   // 0x3457f0, 0x89ea4

}  // namespace tt
