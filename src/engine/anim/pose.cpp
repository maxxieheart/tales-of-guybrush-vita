#include "anim/pose.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "meta/meta.h"
#include "platform.h"
#include "resource.h"

namespace tt {

namespace {

Vec3 vec3(const MetaValue *v) {
    if (!v || v->items.size() < 3) return {};
    return {(float)v->items[0].f, (float)v->items[1].f, (float)v->items[2].f};
}
Quat quat(const MetaValue *v) {
    if (!v || v->items.size() < 4) return {};
    return {(float)v->items[0].f, (float)v->items[1].f, (float)v->items[2].f, (float)v->items[3].f};
}
float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
Vec3 unit(Vec3 v) {
    float l = std::sqrt(dot(v, v));
    return l > 0 ? v * (1 / l) : v;
}
// the rotation that turns direction a into direction b (Quaternion(axis, angle))
Quat between(Vec3 a, Vec3 b) {
    float d = dot(a, b);
    if (d >= 1.0f) return {};
    Vec3 axis = unit(cross(a, b));
    float ang = std::acos(d < -1 ? -1 : d), s = std::sin(ang / 2);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(ang / 2)};
}

std::map<std::string, std::unique_ptr<SkeletonData>> g_skels;
std::map<std::string, std::unique_ptr<AnimClip>> g_clips;

}  // namespace

int SkeletonData::index(uint64_t name) const {
    for (size_t i = 0; i < bones.size(); i++) if (bones[i].name == name) return (int)i;
    return -1;
}

const SkeletonData *load_skeleton(ResourceSystem &res, const std::string &name) {
    const std::string key = lower(name);
    return shared_cached(g_skels, key, [&] {
    std::unique_ptr<SkeletonData> s;
    std::vector<uint8_t> buf;
    MetaReader r;
    MetaValue v;
    const MetaValue *e;
    if (res.load(key, buf) && r.parse(buf.data(), buf.size(), "Skeleton", v) && (e = v.member("mEntries"))) {
        s.reset(new SkeletonData);
        for (const MetaValue &b : e->items) {
            SkeletonData::Bone bone;
            if (const MetaValue *n = b.member("mJointName")) bone.name = n->sym();
            if (const MetaValue *p = b.member("mParentIndex")) bone.parent = (int)p->i;
            bone.local_pos = vec3(b.member("mLocalPos"));
            bone.local_rot = quat(b.member("mLocalQuat"));
            if (const MetaValue *sc = b.member("mAnimTranslationScale")) bone.anim_scale = vec3(sc);
            if (const MetaValue *gm = b.member("mResourceGroupMembership"))
                for (size_t i = 0; i + 1 < gm->items.size(); i += 2)
                    bone.groups.push_back({lower(gm->items[i].s), (float)gm->items[i + 1].f});
            // Skeleton::ComputeRestTransforms: the length, and the rotation between the unscaled
            // direction (what the keys store) and mLocalPos's
            bone.length = std::sqrt(dot(bone.local_pos, bone.local_pos));
            if (bone.length > 0 && bone.anim_scale.x != 0 && bone.anim_scale.y != 0 && bone.anim_scale.z != 0) {
                Vec3 v0 = unit(bone.local_pos);
                Vec3 w0 = unit({bone.local_pos.x / bone.anim_scale.x, bone.local_pos.y / bone.anim_scale.y,
                                bone.local_pos.z / bone.anim_scale.z});
                bone.unscale = between(w0, v0);
            }
            s->bones.push_back(bone);
        }
    } else {
        plat_log(PLAT_LOG_WARN, "skeleton %s: cannot read", key.c_str());
    }
    return s;
    });
}

// 7 floats of a file (rotation x y z w, position x y z: MetaReader::raw_transforms)
static void raw_transform(const char *p, float rot[4], float pos[3]) {
    memcpy(rot, p, 16);
    memcpy(pos, p + 16, 12);
}

// ... and keys of those and their times, 32 bytes each
static void raw_keys(const std::string &s, std::vector<TransformKey> &out) {
    out.resize(s.size() / 32);
    for (size_t i = 0; i < out.size(); i++) {
        raw_transform(&s[i * 32], out[i].rot, out[i].pos);
        memcpy(&out[i].time, &s[i * 32 + 28], 4);
        out[i].mode = 1;
    }
}

static bool keys_exact() {
    static const bool v = getenv("TOMI_KEYS_EXACT") != nullptr;
    return v;
}

namespace {
// A clip's keys on their way into its block: the pieces of all tracks behind one another, where each begins
struct KeyPacker {
    std::vector<float> f;       // the times, positions (and the whole rotations)
    std::vector<int16_t> r;     // the rotations
    struct At { size_t time = 0, rot = 0, pos = 0; bool has_rot = false, has_pos = false; };

    void begin() { f.clear(); r.clear(); }
    // the keys (all of them) into t; `at`: where they went
    void put(const std::vector<TransformKey> &keys, AnimClip::Track &t, At &at) {
        const bool exact = keys_exact();
        const TransformKey *const k = keys.data();
        const size_t n = keys.size();
        auto differ = [](const float *a, const float *b, int count) {
            uint32_t x[4], y[4], d = 0;
            memcpy(x, a, (size_t)count * 4);
            memcpy(y, b, (size_t)count * 4);
            for (int c = 0; c < count; c++) d |= x[c] ^ y[c];
            return d != 0;
        };
        t.constant.rot = {k[0].rot[0], k[0].rot[1], k[0].rot[2], k[0].rot[3]};
        t.constant.trans = {k[0].pos[0], k[0].pos[1], k[0].pos[2]};
        t.sorted = true;
        at.has_rot = at.has_pos = exact;
        use_.clear();   // (which keys: not those that are like both their neighbours)
        bool like_before = false;
        for (size_t i = 0; i < n; i++) {
            bool like_next = false;
            if (i + 1 < n) {
                const bool rot = differ(k[i].rot, k[i + 1].rot, 4), pos = differ(k[i].pos, k[i + 1].pos, 3);
                at.has_rot = at.has_rot || rot;
                at.has_pos = at.has_pos || pos;
                like_next = !rot && !pos;
                t.sorted = t.sorted && k[i].time <= k[i + 1].time;
            }
            if (exact || !like_before || !like_next) use_.push_back((uint32_t)i);
            like_before = like_next;
        }
        t.n = 0;
        if (!at.has_rot && !at.has_pos) return;   // (nothing moves: `constant`)
        if (!t.sorted && use_.size() != n) { use_.resize(n); for (size_t i = 0; i < n; i++) use_[i] = (uint32_t)i; }
        t.n = (uint32_t)use_.size();
        at.time = f.size();
        at.pos = at.time + t.n;
        f.resize(at.pos + (at.has_pos ? 3 * use_.size() : 0));
        float *tm = &f[at.time], *ps = at.has_pos ? &f[at.pos] : nullptr;
        for (uint32_t i : use_) {
            *tm++ = k[i].time;
            if (ps) { memcpy(ps, k[i].pos, sizeof k[i].pos); ps += 3; }
        }
        if (at.has_rot && exact) {
            at.rot = f.size();
            for (uint32_t i : use_) f.insert(f.end(), k[i].rot, k[i].rot + 4);
        } else if (at.has_rot) {
            at.rot = r.size();
            r.resize(at.rot + 4 * use_.size());
            int16_t *o = &r[at.rot];
            for (uint32_t i : use_)
                for (float v : k[i].rot) *o++ = (int16_t)(int)(std::clamp(v, -1.0f, 1.0f) * 32767.0f + (v < 0 ? -0.5f : 0.5f));
        }
    }
    // the block, and the tracks' places in it
    void finish(AnimClip &c, std::vector<At> &at, const At &node) {
        c.block_size = f.size() * sizeof(float) + r.size() * sizeof(int16_t);
        if (!c.block_size) return;
        c.block.reset(new uint8_t[c.block_size]);
        float *bf = reinterpret_cast<float *>(c.block.get());
        int16_t *br = reinterpret_cast<int16_t *>(bf + f.size());
        std::copy(f.begin(), f.end(), bf);
        std::copy(r.begin(), r.end(), br);
        auto place = [&](AnimClip::Track &t, const At &a) {
            if (!t.n) return;
            t.time = bf + a.time;
            if (a.has_pos) t.pos = bf + a.pos;
            if (a.has_rot && keys_exact()) t.rot_exact = bf + a.rot;
            else if (a.has_rot) t.rot = br + a.rot;
        };
        for (size_t i = 0; i < c.tracks.size(); i++) place(c.tracks[i], at[i]);
        place(c.node, node);
    }

private:
    std::vector<uint32_t> use_;
};
}  // namespace

void anim_cache_stats(size_t &clips, size_t &clip_bytes, size_t &skels) {
    std::lock_guard<std::recursive_mutex> g(shared_cache_lock());
    clips = g_clips.size(); skels = g_skels.size(); clip_bytes = 0;
    each_clip([&](const std::string &, const AnimClip *, size_t n) { clip_bytes += n; });
}

static size_t clip_size(const AnimClip &c) {
    return sizeof(AnimClip) + c.block_size + c.tracks.capacity() * sizeof(AnimClip::Track);
}

void each_clip(const std::function<void(const std::string &, const AnimClip *, size_t)> &f) {
    for (const auto &kv : g_clips) f(kv.first, kv.second.get(), kv.second ? clip_size(*kv.second) : 0);   // (null: a clip that is not there)
}

void flush_clips(const std::function<bool(const std::string &, const AnimClip *)> &go, size_t &freed, size_t &bytes, std::set<const void *> &gone) {
    for (auto it = g_clips.begin(); it != g_clips.end();) {
        const AnimClip *c = it->second.get();
        if (!go(it->first, c)) { ++it; continue; }
        if (c) { bytes += clip_size(*c); gone.insert(c); }
        it = g_clips.erase(it);
        freed++;
    }
}

bool clip_there(const std::string &name, const AnimClip *&clip) { return shared_there(g_clips, lower(name), clip); }

static const AnimClip *read_clip(ResourceSystem &res, const std::string &key);
const AnimClip *load_clip(ResourceSystem &res, const std::string &name) {
    const AnimClip *c = read_clip(res, lower(name));
    if (c) c->used.now();
    return c;
}
static const AnimClip *read_clip(ResourceSystem &res, const std::string &key) {
    return shared_cached(g_clips, key, [&] {
    std::unique_ptr<AnimClip> c;
    std::vector<uint8_t> buf;
    MetaReader r;
    MetaValue v;
    const MetaValue *vals;
    r.raw_transforms = true;
    static thread_local KeyPacker packer;                 // (the pieces are used again from clip to clip)
    static thread_local std::vector<TransformKey> keys;
    std::vector<KeyPacker::At> at;                        // per track
    KeyPacker::At node_at;
    packer.begin();
    if (res.load(key, buf) && r.parse(buf.data(), buf.size(), "Animation", v) && (vals = v.member("mValues"))) {
        c.reset(new AnimClip);
        c->tracks.reserve(vals->items.size());
        c->name = key;
        c->born = g_anim_epoch.load(std::memory_order_relaxed);
        if (const MetaValue *l = v.member("mLength")) c->length = (float)l->f;
        for (const MetaValue &val : vals->items) {
            const MetaValue *n = val.member("mName"), *fl = val.member("mFlags");
            if (!n) continue;   // packed names: not in Ch. 1 animations
            uint32_t flags = fl ? (uint32_t)fl->i : 0;
            if (val.type == "CompressedKeys<float>" || val.type == "float") {   // a keyed float property (AnimClip::floats)
                AnimClip::FloatTrack ft;
                ft.name = (uint64_t)n->i;
                if (val.type == "float") {
                    if (const MetaValue *mv = val.member("mValue")) { ft.times.push_back(0); ft.values.push_back((float)mv->f); }
                } else if (const MetaValue *sm = val.member("mSamples"), *tm = val.member("mTimes"); sm && tm && sm->items.size() == tm->items.size()) {
                    for (size_t k = 0; k < sm->items.size(); k++) {
                        ft.times.push_back((float)tm->items[k].f);
                        ft.values.push_back((float)sm->items[k].f);
                    }
                }
                if (!ft.values.empty()) c->floats.push_back(std::move(ft));
                continue;
            }
            if (val.type == "CompressedKeys<bool>" || val.type == "bool") {   // a keyed (or constant) true / false value (AnimClip::bools)
                AnimClip::BoolTrack b;
                b.name = (uint64_t)n->i;
                b.flags = flags;
                if (val.type == "bool") {
                    if (const MetaValue *mv = val.member("mValue")) { b.times.push_back(0); b.values.push_back(mv->i ? 1 : 0); }
                } else if (const MetaValue *sm = val.member("mSamples"), *tm = val.member("mTimes"); sm && tm && sm->items.size() == tm->items.size()) {
                    for (size_t k = 0; k < sm->items.size(); k++) {
                        b.times.push_back((float)tm->items[k].f);
                        b.values.push_back(sm->items[k].i ? 1 : 0);
                    }
                }
                if (getenv("TOMI_BOOL_LOG"))
                    plat_log(PLAT_LOG_INFO, "bool track %s: %016llx flags %08x, %zu keys", key.c_str(), (unsigned long long)b.name, flags, b.values.size());
                if (!b.values.empty()) c->bools.push_back(std::move(b));
                continue;
            }
            if (val.type == "CompressedKeys<Vector3>" || val.type == "CompressedVector3Keys2" || val.type == "SingleVector3Value" ||
                val.type == "Vector3") {   // a keyed Vector3 property (AnimClip::vecs)
                AnimClip::VecTrack vt;
                vt.name = (uint64_t)n->i;
                if (val.type == "CompressedVector3Keys2") {
                    const MetaValue *k = val.member("mKeys"), *tk = val.member("mTimeKeys");
                    std::vector<Vector3Key> ks;
                    if (k && tk && decode_vector3_keys(k->s, tk->s, ks))
                        for (const auto &x : ks) { vt.times.push_back(x.time); vt.values.push_back({x.v[0], x.v[1], x.v[2]}); }
                } else if (val.type == "CompressedKeys<Vector3>") {
                    if (const MetaValue *sm = val.member("mSamples"), *tm = val.member("mTimes"); sm && tm && sm->items.size() == tm->items.size())
                        for (size_t k = 0; k < sm->items.size(); k++) { vt.times.push_back((float)tm->items[k].f); vt.values.push_back(vec3(&sm->items[k])); }
                } else if (const MetaValue *mv = val.member("mValue")) {
                    vt.times.push_back(0);
                    if (mv->items.size() >= 3) vt.values.push_back(vec3(mv));
                    else {   // packed: ten bits each, of 1 (0x3fffffff: 1 1 1)
                        const uint32_t u = (uint32_t)mv->i;
                        vt.values.push_back({(float)(u & 1023) / 1023.0f, (float)((u >> 10) & 1023) / 1023.0f, (float)((u >> 20) & 1023) / 1023.0f});
                    }
                }
                if (!vt.values.empty()) c->vecs.push_back(std::move(vt));
                continue;
            }
            AnimClip::Track t;
            KeyPacker::At ta;
            t.bone = n->sym();
            t.directional = (flags & 0x200) != 0;
            keys.clear();
            if (val.type == "CompressedTransformKeys") {
                const MetaValue *k = val.member("mKeys"), *tk = val.member("mTimeKeys");
                if (!k || !tk || !decode_transform_keys(k->s, tk->s, keys) || keys.empty()) continue;
            } else if (val.type == "CompressedKeys<Transform>") {
                // plain samples with their times (obj_shipPirate_waterMovement.anm: 397 over 13.3 s)
                // (raw_transforms: 32 bytes a key)
                const MetaValue *sm = val.member("mSamples");
                if (!sm || sm->s.size() < 32) continue;
                raw_keys(sm->s, keys);
            } else if (val.type == "KeyframedValue<Transform>") {
                // keys with their own times (mSamples: mTime, mValue): Guybrush's run,
                // sk20_move_guybrushrun.anm, is made of these alone - unread, he glided when running
                // (on the Vita). Its relativeNode (flag 0x4000000) holds (0, 0, 3.2) throughout:
                // a constant stride, as the walk's single value.
                // (raw_transforms: 32 bytes a key)
                const MetaValue *sm = val.member("mSamples");
                if (!sm || sm->s.size() < 32) continue;
                raw_keys(sm->s, keys);
                if (flags & 0x4000000) {
                    bool same = true;
                    for (const auto &k : keys)
                        for (int i = 0; i < 3; i++) if (std::fabs(k.pos[i] - keys[0].pos[i]) > 1e-5f) same = false;
                    if (same) {   // one value over time: the stride, as a constant node value
                        Transform x;
                        x.rot = {keys[0].rot[0], keys[0].rot[1], keys[0].rot[2], keys[0].rot[3]};
                        x.trans = {keys[0].pos[0], keys[0].pos[1], keys[0].pos[2]};
                        c->stride = x.trans; c->has_stride = true;
                        c->node_const = x; c->has_node_const = true;
                        continue;
                    }
                }
            } else if (val.type == "Transform" || val.type == "SingleValue<Transform>") {   // SingleValue: read as its T
                const MetaValue *x = val.member("mValue");   // (raw_transforms)
                float rot[4] = {0, 0, 0, 1}, pos[3] = {0, 0, 0};
                if (x && x->s.size() == 28) raw_transform(x->s.data(), rot, pos);
                t.constant.rot = {rot[0], rot[1], rot[2], rot[3]};
                t.constant.trans = {pos[0], pos[1], pos[2]};
                if (flags & 0x4000000) {
                    c->stride = t.constant.trans; c->has_stride = true;
                    c->node_const = t.constant; c->has_node_const = true;
                    continue;
                }
            } else {
                continue;
            }
            if (keys.empty()) {
            } else if (flags & 0x4000000) {   // the node, keyed
                // (a keyed node that never leaves the identity moves nothing: the agent stays where its
                // chores' blocking puts it (the opening's sk39_monkey_sk14_action_lechuckputjacquesonrailing:
                // identity keys over 14.3 s; as a node value it put Jacques at the ship's origin at 93.8-94.8 s,
                // the real game has him on the railing, oracle bonesweep.txt)
                c->has_node = false;
                for (const auto &k : keys)
                    if (std::fabs(k.pos[0]) + std::fabs(k.pos[1]) + std::fabs(k.pos[2]) > 1e-4f ||
                        std::fabs(k.rot[0]) + std::fabs(k.rot[1]) + std::fabs(k.rot[2]) > 1e-4f) { c->has_node = true; break; }
                packer.put(keys, t, ta);
                c->node = std::move(t);
                node_at = ta;
                continue;
            } else {
                packer.put(keys, t, ta);
            }
            c->tracks.push_back(std::move(t));
            at.push_back(ta);
        }
        // by their bones; of two for the same bone the later one
        std::vector<uint32_t> order(c->tracks.size());
        for (size_t i = 0; i < order.size(); i++) order[i] = (uint32_t)i;
        std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return c->tracks[a].bone < c->tracks[b].bone; });
        std::vector<AnimClip::Track> tracks;
        std::vector<KeyPacker::At> places;
        tracks.reserve(order.size());
        places.reserve(order.size());
        for (size_t i = 0; i < order.size(); i++) {
            if (i + 1 < order.size() && c->tracks[order[i + 1]].bone == c->tracks[order[i]].bone) continue;
            tracks.push_back(std::move(c->tracks[order[i]]));
            places.push_back(at[order[i]]);
        }
        c->tracks = std::move(tracks);
        packer.finish(*c, places, node_at);
    }
    return c;
    });
}

// a track at time t: the keys around it, positions linear, rotations by normalised blending
static Transform sample(const AnimClip::Track &tr, float t);
Transform sample_track(const AnimClip::Track &tr, float t) { return sample(tr, t); }
static inline Quat key_rot(const AnimClip::Track &tr, size_t i) {
    if (tr.rot) {
        const int16_t *r = tr.rot + 4 * i;
        return {(float)r[0], (float)r[1], (float)r[2], (float)r[3]};   // (times 32767: made one long at the end)
    }
    if (!tr.rot_exact) return tr.constant.rot;
    const float *r = tr.rot_exact + 4 * i;
    return {r[0], r[1], r[2], r[3]};
}
static inline Vec3 key_pos(const AnimClip::Track &tr, size_t i) {
    if (!tr.pos) return tr.constant.trans;
    const float *p = tr.pos + 3 * i;
    return {p[0], p[1], p[2]};
}
static Transform sample(const AnimClip::Track &tr, float t) {
    const size_t n = tr.n;
    if (!n) return tr.constant;
    const float *const time = tr.time;
    auto get = [&](size_t i) {
        Transform r;
        r.rot = tr.rot ? normalized(key_rot(tr, i)) : key_rot(tr, i);
        r.trans = key_pos(tr, i);
        return r;
    };
    if (t <= time[0]) return get(0);
    // the first key after t found by halving (keys in time order): the opening's clips run for
    // minutes, and the search from the first key read hundreds of keys per bone and layer each
    // frame late in a clip - the same key as the search from the start.
    // TOMI_KEY_SCAN=1: from the start, as before
    // First the keys the last sample used and the next pair (k[i] <= t < k[i + 1]: the same pair).
    // TOMI_KEY_NO_HINT=1: halving only
    static const bool scan = getenv("TOMI_KEY_SCAN") != nullptr;
    static const bool no_hint = getenv("TOMI_KEY_NO_HINT") != nullptr;
    size_t from = 0;
    if (!scan && tr.sorted && n > 8) {
        bool found = false;
        if (!no_hint) {
            const size_t h = tr.hint.at.load(std::memory_order_relaxed);
            for (size_t i = h; i < h + 2 && i + 1 < n; i++)
                if (time[i] <= t && t < time[i + 1]) { from = i; found = true; break; }
        }
        if (!found) {
            const float *const up = std::upper_bound(time + 1, time + n, t);
            if (up == time + n) return get(n - 1);
            from = (size_t)(up - time) - 1;
        }
        if (!no_hint) tr.hint.at.store((uint32_t)from, std::memory_order_relaxed);
    }
    for (size_t i = from; i + 1 < n; i++) {
        if (t < time[i + 1]) {
            const float u = time[i + 1] > time[i] ? (t - time[i]) / (time[i + 1] - time[i]) : 0;
            Transform r;
            if (tr.rot || tr.rot_exact) {
                const Quat a = key_rot(tr, i), b = key_rot(tr, i + 1);
                const float s = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0 ? -1.f : 1.f;
                r.rot = normalized({a.x + (s * b.x - a.x) * u, a.y + (s * b.y - a.y) * u, a.z + (s * b.z - a.z) * u, a.w + (s * b.w - a.w) * u});
            } else {
                r.rot = tr.constant.rot;
            }
            if (tr.pos) {
                const Vec3 a = key_pos(tr, i), b = key_pos(tr, i + 1);
                r.trans = a + (b - a) * u;
            } else {
                r.trans = tr.constant.trans;
            }
            return r;
        }
    }
    return get(n - 1);
}

bool end_wraps() {
    static const bool v = getenv("TOMI_END_WRAPS") != nullptr;
    return v;
}

// A clip's time goes round only past its length; at it, it is the clip's last frame. (The remainder of t = length is 0:
// the first frame. 256 animations of chapter 1 rest on their last frame inside their blocks, 283 s of play - the
// merfolk idols that have risen, the machine's fingers put down, the opened stone door, De Singe's hands on his hips -
// and there the port showed their first one.)
static float clip_time(const AnimClip &clip, float t) {
    if (clip.length > 0 && (t < 0 || t > clip.length || end_wraps())) t = std::fmod(t, clip.length);
    if (t < 0) t += clip.length;
    return t;
}

void pose_local(const SkeletonData &skel, const AnimClip &clip, float t, const std::vector<char> &tracked, Transform *out) {
    t = clip_time(clip, t);
    for (size_t i = 0; i < skel.bones.size() && i < tracked.size(); i++) {
        if (!tracked[i]) continue;
        const SkeletonData::Bone &b = skel.bones[i];
        const AnimClip::Track *tr = clip.track(b.name);
        if (!tr) continue;
        Transform local = sample(*tr, t);
        if (tr->directional) {   // SklNodeData::Update, node flag 8
            local.trans = b.length > 0 ? rotate(b.unscale, local.trans * b.length) : local.trans;
        } else {                         // node flag 4
            local.trans = {local.trans.x * b.anim_scale.x, local.trans.y * b.anim_scale.y, local.trans.z * b.anim_scale.z};
        }
        out[i] = local;
    }
}

void pose_local(const SkeletonData &skel, const AnimClip &clip, float t, const AnimClip::Track *const *tracks, Transform *out) {
    t = clip_time(clip, t);
    for (size_t i = 0; i < skel.bones.size(); i++) {
        const AnimClip::Track *tr = tracks[i];
        if (!tr) continue;
        const SkeletonData::Bone &b = skel.bones[i];
        Transform local = sample(*tr, t);
        if (tr->directional) {   // SklNodeData::Update, node flag 8
            local.trans = b.length > 0 ? rotate(b.unscale, local.trans * b.length) : local.trans;
        } else {                 // node flag 4
            local.trans = {local.trans.x * b.anim_scale.x, local.trans.y * b.anim_scale.y, local.trans.z * b.anim_scale.z};
        }
        out[i] = local;
    }
}

void pose(const SkeletonData &skel, const AnimClip &clip, float t, std::vector<Transform> &out) {
    t = clip_time(clip, t);
    out.assign(skel.bones.size(), Transform{});
    for (size_t i = 0; i < skel.bones.size(); i++) {
        const SkeletonData::Bone &b = skel.bones[i];
        Transform local;
        const AnimClip::Track *tr = clip.track(b.name);
        if (!tr) {
            local.rot = b.local_rot;
            local.trans = b.local_pos;
        } else {
            local = sample(*tr, t);
            if (tr->directional) {   // SklNodeData::Update, node flag 8
                local.trans = b.length > 0 ? rotate(b.unscale, local.trans * b.length) : local.trans;
            } else {                         // node flag 4
                local.trans = {local.trans.x * b.anim_scale.x, local.trans.y * b.anim_scale.y,
                               local.trans.z * b.anim_scale.z};
            }
        }
        // Node::CalcGlobalPosAndQuat: global = local * parent's global
        out[i] = (b.parent >= 0 && b.parent < (int)i) ? bone_chain(local, out[b.parent]) : local;
    }
}

}  // namespace tt
