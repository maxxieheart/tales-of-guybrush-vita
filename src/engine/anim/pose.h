// A skeleton posed by one animation (iPad GameEngine/Skeleton.cpp, SkeletonInstance.cpp,
// SklNodeData): enough of the animation system to know where a bone is - the walk animator's
// cycle and the footsteps' heels use it.
//
// Skeleton (.skl): bones in order (a parent before its children), each with mLocalPos /
// mLocalQuat (the rest pose relative to the parent), mAnimTranslationScale. At load
// (Skeleton::ComputeRestTransforms 0x267a90) a bone gets mBoneLength = |mLocalPos| and a
// correction rotation between mLocalPos and mLocalPos / mAnimTranslationScale.
// Animation (.anm): a value per bone named by the bone's Symbol - CompressedTransformKeys or
// SingleValue<Transform>. A value with flag 0x200 (every Ch. 1 bone) stores its translation as a
// direction in the unscaled space; SklNodeData::Update 0x265f48 scales it by the bone length and
// turns it back with the correction (the rest pose then gives mLocalPos exactly - checked on
// sk20_guybrush). Without 0x200: the translation times mAnimTranslationScale
// (SkeletonInstance::AddAnimatedValue 0x26631c sets the node flag 4 or 8). Rotations are the
// bone's local rotation. The value with flag 0x4000000 (named like the root's parent) is the
// cycle's displacement of the agent: the walk animator's stride.
//
// Not the original's sampling: keys are interpolated linearly (positions) and by normalised
// linear blending (rotations); the original's Catmull-Rom with per-key modes, blending of
// several animations, additive values and IK are not here.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "anim/compressed_keys.h"
#include "math/vec.h"
#include "resource.h"

namespace tt {

class ResourceSystem;

struct SkeletonData {
    struct Bone {
        uint64_t name = 0;
        int parent = -1;
        Vec3 local_pos;
        Quat local_rot;
        float length = 0;              // mBoneLength
        Vec3 anim_scale{1, 1, 1};      // mAnimTranslationScale
        Quat unscale;                  // turns a key direction (unscaled space) into mLocalPos's
        // mResourceGroupMembership: the animation groups the bone is in (lower case) and how much
        // (AG_Root, AG_BodyUpper, AG_Neck, AG_Face...); chore resources include or exclude groups
        std::vector<std::pair<std::string, float>> groups;
    };
    std::vector<Bone> bones;
    int index(uint64_t name) const;
};

struct AnimClip {
    std::string name;                     // the .anm (lower case)
    uint32_t born = 0;                    // g_anim_epoch when parsed (flush_anim_caches keeps the newer)
    UsedMark used;                        // ... and when last asked for (load_clip)
    float length = 0;
    // A bone's keys, in the clip's one block (`block`): the times; the rotations, each of their four numbers in 16 bits (1/32767, finer
    // than the file's own steps); the positions. A rotation or position that never changes is there once, in `constant`, and a key like
    // both its neighbours is left out. (36 bytes a key before, whatever changed, and an allocation of its own for each bone: all of chapter
    // 1's animations took 137 MB in 220,000 pieces, now 52 in 14,000. TOMI_KEYS_EXACT=1: whole numbers and every key, for comparisons)
    struct Track {
        uint64_t bone = 0;
        uint32_t n = 0;                   // how many keys; 0: `constant`
        const float *time = nullptr;      // n
        const int16_t *rot = nullptr;     // 4 n; null: constant.rot (or rot_exact)
        const float *rot_exact = nullptr;
        const float *pos = nullptr;       // 3 n; null: constant.trans
        Transform constant;
        bool directional = true;          // value flag 0x200
        bool sorted = true;               // keys in time order (then found by halving: sample)
        // where the last sample found its keys (a hint, checked before use: a clip moves on about a
        // key a frame, and halving cost the Vita a memory fetch a step); shared by the threads
        struct Hint {
            mutable std::atomic<uint32_t> at{0};
            Hint() = default;
            Hint(const Hint &o) : at(o.at.load(std::memory_order_relaxed)) {}
            Hint &operator=(const Hint &o) { at.store(o.at.load(std::memory_order_relaxed), std::memory_order_relaxed); return *this; }
        } hint;
    };
    std::vector<Track> tracks;            // in the order of their bones' names (hashes)
    std::unique_ptr<uint8_t[]> block;     // their keys, and the node's
    size_t block_size = 0;
    const Track *track(uint64_t bone) const {   // null: none for that bone
        const auto it = std::lower_bound(tracks.begin(), tracks.end(), bone, [](const Track &t, uint64_t b) { return t.bone < b; });
        return it != tracks.end() && it->bone == bone ? &*it : nullptr;
    }
    Vec3 stride;                          // the flag 0x4000000 value's translation (per cycle)
    bool has_stride = false;
    // a KEYED flag-0x4000000 value: the agent's own node transform over time (no bone) - e.g.
    // obj_shipPirate_waterMovement.anm rocks the ship (and all attached to it) on the waves
    Track node;
    bool has_node = false;
    // a CONSTANT flag-0x4000000 value as a whole transform (stride keeps only its translation): in
    // chores it places the agent when its blocking is faded out (LeChuck in the opening: blocking
    // contribution 0 from 9.5 to 94.9 s; sk14_idle_holdmonkey's (1.627, 1.351, -7.251) is his place)
    Transform node_const;
    bool has_node_const = false;
    // keyed true / false properties of the agent (CompressedKeys<bool>, by the property's name
    // hash): the sword's obj_swordEnchanted_sk20_guybrushHoldSword_reveal.anm keys "Runtime: Visible"
    // off at 0 s, on from 0.33 s - the real sword appears that way (oracle swordgrog.txt)
    // flags: the value's mFlags (>> 24: its kind - 0x17 a texture's visibility, named by the texture)
    struct BoolTrack { uint64_t name = 0; uint32_t flags = 0; std::vector<float> times; std::vector<uint8_t> values; };
    std::vector<BoolTrack> bools;
    // keyed float properties (CompressedKeys<float>, or one value): the cameras' "Field of View" -
    // cam_cutscene_sk20_action_desingeinjectpoxhandgrog.anm holds 35.49 deg where the camera's own is 49.13
    struct FloatTrack { uint64_t name = 0; std::vector<float> times, values; };
    std::vector<FloatTrack> floats;
    // the value at `time` (linear between keys); false: no track
    bool float_at(uint64_t name, float time, float &out) const {
        for (const auto &f : floats) {
            if (f.name != name || f.values.empty()) continue;
            if (f.times.size() < 2 || time <= f.times.front()) { out = f.values.front(); return true; }
            size_t k = 0;
            while (k + 1 < f.times.size() && f.times[k + 1] <= time) k++;
            if (k + 1 >= f.times.size()) { out = f.values.back(); return true; }
            const float span = f.times[k + 1] - f.times[k];
            const float u = span > 0 ? (time - f.times[k]) / span : 0;
            out = f.values[k] + (f.values[k + 1] - f.values[k]) * u;
            return true;
        }
        return false;
    }
    // keyed Vector3 properties (or one value): "Render Axis Scale" (40 of Ch. 1's clips, all for things)
    struct VecTrack { uint64_t name = 0; std::vector<float> times; std::vector<Vec3> values; };
    std::vector<VecTrack> vecs;
    bool vec_at(uint64_t name, float time, Vec3 &out) const {
        for (const auto &f : vecs) {
            if (f.name != name || f.values.empty()) continue;
            size_t k = 0;
            while (k + 1 < f.times.size() && f.times[k + 1] <= time) k++;
            out = f.values[k];
            if (k + 1 < f.times.size() && time > f.times[k] && f.times[k + 1] > f.times[k])
                out = out + (f.values[k + 1] - out) * ((time - f.times[k]) / (f.times[k + 1] - f.times[k]));
            return true;
        }
        return false;
    }
    // the value at `time` (stepped: the last key at or before it, the first before them); -1: no track
    int bool_at(uint64_t name, float time) const {
        for (const auto &b : bools) {
            if (b.name != name || b.times.empty()) continue;
            size_t k = 0;
            while (k + 1 < b.times.size() && b.times[k + 1] <= time) k++;
            return b.values[k] ? 1 : 0;
        }
        return -1;
    }
};

// A bone's transform in its parent's frame -> in the agent's frame: the bone's rotation then the
// parent's (parent.rot x local.rot in the Hamilton product of math/vec.h), the bone's position
// turned by the parent's rotation plus the parent's position - the same as local * parent of
// math/vec.h (Node::CalcGlobalPosAndQuat). bone_local is the inverse.
inline Transform bone_chain(const Transform &local, const Transform &parent) {
    return {parent.rot * local.rot, rotate(parent.rot, local.trans) + parent.trans};
}
inline Transform bone_local(const Transform &global, const Transform &parent) {
    return {conj(parent.rot) * global.rot, unrotate(parent.rot, global.trans - parent.trans)};
}

// .skl / .anm by name, kept once read (nullptr if missing or unreadable)
const SkeletonData *load_skeleton(ResourceSystem &res, const std::string &name);
const AnimClip *load_clip(ResourceSystem &res, const std::string &name);
bool clip_there(const std::string &name, const AnimClip *&clip);   // (no reading: false when it has not been read yet)
// the loaded clips and skeletons: counts and the clips' key bytes (the memory report at location changes)
void anim_cache_stats(size_t &clips, size_t &clip_bytes, size_t &skels);
// (flush_anim_caches, under shared_cache_lock) each clip read: its name, itself (null: not there) and its size in memory
void each_clip(const std::function<void(const std::string &, const AnimClip *, size_t)> &f);
// ... and those that `go` says go; `gone`: where they were
void flush_clips(const std::function<bool(const std::string &, const AnimClip *)> &go, size_t &freed, size_t &bytes, std::set<const void *> &gone);
// a track's value at time t (keys: positions linear, rotations blended; else its constant)
Transform sample_track(const AnimClip::Track &tr, float t);

// Every bone's transform in the agent's frame (the skeleton's root node sits on the agent) at
// time t of the clip (wrapped into its length); bones without a track keep their rest pose.
void pose(const SkeletonData &skel, const AnimClip &clip, float t, std::vector<Transform> &out);
// TOMI_END_WRAPS=1: an animation at its very end shows its first frame, as before (clip_time, pose.cpp)
bool end_wraps();
// The same clip's parent-relative transforms of the bones it has tracks for (tracked[i] != 0),
// straight from the keys - what the mixer wants: pose() then bone_local() went to the agent's frame
// through every bone and back for each layer (the opening's Elaine: 13 layers x 101 bones, mixed on
// the main core because her rope hangs on her root). out[i] for untracked bones is left as it was.
void pose_local(const SkeletonData &skel, const AnimClip &clip, float t, const std::vector<char> &tracked, Transform *out);
// the same with each bone's track given (null: not tracked) - found once per clip and skeleton
// instead of looked up by name in the clip's tree for every bone each frame
void pose_local(const SkeletonData &skel, const AnimClip &clip, float t, const AnimClip::Track *const *tracks, Transform *out);

}  // namespace tt
