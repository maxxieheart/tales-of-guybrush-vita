#include "anim/keyframed.h"

#include <cmath>
#include <cstdlib>

namespace tt {

namespace {

// Curve<T>::GetPoint for CatmullRomCurve<T> (the standard uniform Catmull-Rom basis)
float catmull(float p0, float p1, float p2, float p3, float u) {
    float u2 = u * u, u3 = u2 * u;
    return 0.5f * (2 * p1 + (-p0 + p2) * u + (2 * p0 - 5 * p1 + 4 * p2 - p3) * u2 + (-p0 + 3 * p1 - 3 * p2 + p3) * u3);
}

// component access for the generic interpolation
float *comps(float &f, int &n) { n = 1; return &f; }
static_assert(sizeof(Transform) == 7 * sizeof(float), "Transform: rot x y z w, trans x y z, contiguous");
float *comps(Transform &t, int &n) { n = 7; return &t.rot.x; }

void finish(float &) {}
void finish(Transform &t) { t.rot = normalized(t.rot); }

// Quaternion::Slerp 0x11daf4 (named NLerp there): from a towards b the shorter way; u may lie outside 0..1
Quat slerp(const Quat &a, Quat b, float u) {
    float d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (d < 0) { d = -d; b = {-b.x, -b.y, -b.z, -b.w}; }
    float ka = 1 - u, kb = u;
    if (1.0 - (double)d > 0.000001) {
        const float w = std::acos(d), s = 1.0f / std::sin(w);
        ka = std::sin(w * (1 - u)) * s;
        kb = std::sin(w * u) * s;
    }
    return {a.x * ka + b.x * kb, a.y * ka + b.y * kb, a.z * ka + b.z * kb, a.w * ka + b.w * kb};
}

// Rotations between two keys as KeyframedValue<Transform>::ComputeValue 0x445fc4 has them: on the sphere, and the shorter way.
// Blended number by number, two keys whose rotations are written with opposite signs turned the long way round: chapter 3's
// camera at the bottom of the sea looked past Guybrush. TOMI_KEY_ROT_OLD=1: as before
bool rot_old() { static const bool v = getenv("TOMI_KEY_ROT_OLD") != nullptr; return v; }
void rot_linear(float &, const float &, const float &, float) {}
void rot_linear(Transform &o, const Transform &a, const Transform &b, float u) { if (!rot_old()) o.rot = slerp(a.rot, b.rot, u); }
void rot_past(float &, const float &, const float &) {}   // (the point before or after the two: twice as far as the other key)
void rot_past(Transform &o, const Transform &from, const Transform &to) { if (!rot_old()) o.rot = slerp(from.rot, to.rot, 2); }
void rot_curve(float &, const float &, const float &, const float &, const float &, float) {}
void rot_curve(Transform &o, const Transform &p0, const Transform &p1, const Transform &p2, const Transform &p3, float u) {   // CatmullRomCurve<Quaternion>::GetPoint 0x11dd04
    if (rot_old()) return;
    const Quat a = slerp(p0.rot, p1.rot, u + 1), b = slerp(p1.rot, p2.rot, u), c = slerp(p2.rot, p3.rot, u - 1);
    o.rot = slerp(slerp(a, b, (u + 1) * 0.5f), slerp(b, c, u * 0.5f), u);
}

template <class T> T sample_t(const std::vector<KeySample<T>> &k, float t, const T &dflt) {
    if (k.empty()) return dflt;
    if (k.size() == 1 || t <= k.front().time) return k.front().value;
    if (t >= k.back().time) return k.back().value;
    size_t hi = k.size() - 1, lo = 0;
    while (hi - lo > 1) {                                // binary search, as the original
        size_t mid = (lo + hi) / 2;
        if (t < k[mid].time) hi = mid;
        else lo = mid;
    }
    const KeySample<T> &L = k[lo], &R = k[hi];
    if (L.tangent == 1 || !L.interpolate) return L.value;
    float span = R.time - L.time;
    float u = span > 0 ? (t - L.time) / span : 0;
    T out = L.value;
    T a = L.value, b = R.value, p0, p3;
    int n;
    float *pa = comps(a, n), *pb = comps(b, n), *po = comps(out, n);
    if (L.tangent == 2 && R.tangent == 2) {
        for (int i = 0; i < n; i++) po[i] = pa[i] + (pb[i] - pa[i]) * u;
        rot_linear(out, a, b, u);
        finish(out);
        return out;
    }
    if (L.tangent == 4) p0 = R.value;
    else if (L.tangent == 3) p0 = lo >= 1 ? k[lo - 1].value : L.value;
    else { p0 = L.value; float *q = comps(p0, n); for (int i = 0; i < n; i++) q[i] = 2 * pa[i] - pb[i]; rot_past(p0, b, a); }
    if (R.tangent == 4) p3 = L.value;
    else if (R.tangent == 3) p3 = hi + 1 < k.size() ? k[hi + 1].value : R.value;
    else { p3 = R.value; float *q = comps(p3, n); for (int i = 0; i < n; i++) q[i] = 2 * pb[i] - pa[i]; rot_past(p3, a, b); }
    float *q0 = comps(p0, n), *q3 = comps(p3, n);
    for (int i = 0; i < n; i++) po[i] = catmull(q0[i], pa[i], pb[i], q3[i], u);
    rot_curve(out, p0, a, b, p3, u);
    finish(out);
    return out;
}

bool read_float(const MetaValue &v, float &f) { f = (float)v.f; return true; }
bool read_transform(const MetaValue &v, Transform &t) {
    const MetaValue *r = v.member("mRot"), *p = v.member("mTrans");
    if (!r || !p || r->items.size() < 4 || p->items.size() < 3) return false;
    t.rot = {(float)r->items[0].f, (float)r->items[1].f, (float)r->items[2].f, (float)r->items[3].f};
    t.trans = {(float)p->items[0].f, (float)p->items[1].f, (float)p->items[2].f};
    return true;
}

template <class T, class F> bool load_t(const MetaValue &v, std::vector<KeySample<T>> &out, F read) {
    out.clear();
    const MetaValue *s = v.member("mSamples");
    if (!s) return false;
    for (const auto &x : s->items) {
        KeySample<T> k{};
        const MetaValue *tm = x.member("mTime"), *tg = x.member("mTangentMode"), *ip = x.member("mbInterpolateToNextKey");
        const MetaValue *val = x.member("mValue");
        if (!tm || !val || !read(*val, k.value)) return false;
        k.time = (float)tm->f;
        k.tangent = tg ? (int)tg->i : 3;
        k.interpolate = !ip || ip->i != 0;
        out.push_back(k);
    }
    return true;
}

}  // namespace

float sample(const FloatKeys &k, float t, float dflt) { return sample_t(k, t, dflt); }
Transform sample(const TransformKeys &k, float t) { return sample_t(k, t, Transform{}); }

bool load_keys(const MetaValue &v, FloatKeys &out) { return load_t(v, out, read_float); }
bool load_keys(const MetaValue &v, TransformKeys &out) { return load_t(v, out, read_transform); }

}  // namespace tt
