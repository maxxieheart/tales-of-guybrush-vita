// Mixing the animations of chores onto a skeleton (the part of iPad Chore / ChoreResource /
// AnimationMixer that poses characters).
//
// A chore's resource that is an animation (.anm) plays for the agents that list it, steered by its
// control animation (ChoreResource::mControlAnimation): "Time" (KeyframedValue<float>, flag
// 0x1000000) gives the animation's position as a fraction 0..1 of its length at each chore time
// (seconds), "Contribution" (flag 0x2000000, ChoreResource::kValueContribution) how much it counts
// (0..1); "Additive" (0x6000000) is empty in the Ch. 1 chores looked at. No Time keys: the chore
// time itself; no Contribution keys: 1. A resource that is a chore adds that chore's layers at its
// Time (fraction of its length) and weight (priority: the resource's, then the inner one). Example: adv_everywhere_guybrushkeepalive.chore (110 s)
// - the body idle sk20_idle_guybrush.anm at priority 1, gestures at 20, head turns at 40, eyes at
// 79-80, blinks at 90, each switched on and off by its Contribution keys.
//
// Resources with mBlocks play inside their blocks only. A pose resource (mbNoPose false) leaves its
// pose behind: between blocks, the pose resource whose block ended last (per agent) holds the frame
// at that block's end, under everything else (the agent's resting pose in the chore). Example:
// Elaine in demo_cs_demoopening_e1_25 - sk03_elainetiedup_toworried plays 71.4-72.5 s, then holds.
//
// Layers are applied in order (lower priority first within a group): per bone that the layer's
// animation has a track for, the bone's parent-relative transform moves towards the layer's by
// its weight (translation linear, rotation normalised lerp); other bones keep what lower layers
// gave them. Approximate: the original's AnimationMixer also ramps, masks by resource groups and
// adds additive layers.
#pragma once

#include <memory>
#include <atomic>
#include <map>
#include <string>
#include <set>
#include <vector>

#include "anim/keyframed.h"
#include "anim/pose.h"

namespace tt {

class ResourceSystem;

struct ChoreAnims;
struct ChoreAnims {
    float length = 0;
    uint32_t born = 0;   // g_anim_epoch when parsed (flush_anim_caches keeps the newer)
    UsedMark used;       // ... and when last asked for (load_chore_anims)
    struct Res {
        std::string agent;   // lower case
        std::string anm;     // lower case
        int index = -1;      // its place among the chore's resources (one entry per agent that lists it)
        int priority = 0;
        float length = 0;                               // mResLength: what a time key of 1 is, in seconds
        FloatKeys time, contribution;
        bool pose = false;                              // !mbNoPose: its last frame stays after a block
        // mFlags bit 0: the agent stays where it is, the animation's place for it (absoluteNode) does not count. Set where a scene
        // borrows an animation that was made for another place: 13 animations and 3 inner chores of chapter 1, 30 of chapter 2
        bool stay = false;
        std::vector<std::pair<float, float>> blocks;   // mBlocks: (mStartTime, mEndTime)
        // mResourceGroupInclude: per animation group (lower case) how much the resource counts on
        // the bones in it (+10 / -10 in the Ch. 1 chores: head gestures on AG_Neck, not AG_Face);
        // empty: every bone
        std::vector<std::pair<std::string, float>> include;
        // the animation or nested chore, looked up on first use (then kept)
        mutable const AnimClip *clip = nullptr;
        mutable const ChoreAnims *sub = nullptr;
        // (set once, by whichever of the update and the drawing gets there first: under
        // shared_cache_lock, then published)
        struct Flag {
            mutable std::atomic<bool> v{false};
            Flag() = default;
            Flag(const Flag &o) : v(o.v.load()) {}
            Flag &operator=(const Flag &o) { v.store(o.v.load()); return *this; }
        } resolved;
    };
    std::vector<Res> res;
    std::map<std::string, std::vector<size_t>> by_agent;   // agent (lower case) -> its entries in res, in order
    std::vector<std::string> agents;                       // every agent the chore names (lower case, sorted)
    bool names(const std::string &agent_lower) const;
    // apply_chore: per agent (lower case), whether any of its clips (nested chores' included) can
    // move its own node - 0 no (the layers are not built for it), 1 yes; filled on first use
    mutable std::map<std::string, signed char> node_may;
};

// The agent called "default" in a chore stands for whoever it is played on: an idle's or a mood's agent, the one a
// script gives ChorePlay (Controller::play_on), and in a chore played inside another the agent that lists it there
// (ChoreInst::GetRemappedAgentName). The port knew that for placement and keyed properties, but its bone animations
// went to nobody: the seven pirate characters share their moods' poses, faces and mouths this way (nipperkin.style's
// "Suspicious" is sk15_idle_piratebsuspicious.chore, for "default"), and the finger snaps, McGee's cough, the pyrite
// parrot's talking, the fluttering papers' curl, the merfolk totems' wheels and the machine's fingers are written for
// it as well. plays_default: whether `r`'s agent is who a chore played in it means - not one it names itself.
// TOMI_DEFAULT_LOST=1: as before.
bool default_lost();
bool plays_default(const ChoreAnims::Res &r, const ChoreAnims &inner);

// Whom a chore counts for that is played inside another: the agents that list it there, nobody else - its animations, and
// so its attachments, places, keyed values, look-ats and lines. The makers took out of that list whom they did not want: the
// nose dipped into the barrel has both of Pierre's figurines and each scene lists the one it is about; at the arrival on Spoon
// Isle sk20_idle_guybrushRaftTiller.chore, listed by nobody who is there, hung Guybrush on the raft all the same, and
// he floated before the trees, out of his own shots. A chore that no agent lists counts for all (the opening's lightning).
// TOMI_INNER_FOR_ALL=1: for everybody it names, as before.
struct InnerFor {
    bool all = true;
    std::vector<std::string> who;   // lower case, as the inner chore names them ("default" too)
    bool has(const std::string &agent_lower) const;
};
// ... for resource `index` of `outer`; of: whom that one counts for itself; on: whom its "default" stands for (lower case)
InnerFor inner_for(const ChoreAnims &outer, int index, const ChoreAnims *inner, const InnerFor &of, const std::string &on);
bool inner_for_all();   // (the switch)

// How much a resource counts at its chore's time t: its contribution keys' value (the first one's before it, the last
// one's after it), whatever its blocks are (chore_layers, in mixer.cpp, says why). TOMI_BY_BLOCKS=1: inside its blocks
// only, as before (keys_by_blocks).
bool keys_by_blocks();
bool nest_linear();   // (TOMI_NEST_LINEAR=1: an inner chore's contribution counts once, not twice, as before)
float resource_weight(const ChoreAnims::Res &r, float t);

// a chore's animation resources (read once); nullptr if the chore cannot be read
const ChoreAnims *load_chore_anims(ResourceSystem &res, const std::string &chore);

// a chore file read and parsed (key: its lower-case name); the last one is kept, and up to five more of 64 KB of file together (a parsed
// one takes forty times its file), so that its readers - World::chore_data, load_chore_lookats, load_chore_anims, the sounds and
// the lines, each going over all the chores that start in a frame - parse it once. nullptr if it cannot be read.
std::shared_ptr<const struct MetaValue> parsed_chore(ResourceSystem &res, const std::string &key);

// At a location change, where only the calling thread runs (the update waits, no drawing): the parsed
// chores, clips and look-ats that none of `roots` (chore / .anm names: the playing controllers', the
// agents' idles) reaches and that were parsed before the loading screen began (g_anim_epoch) go, with
// the memos keyed by them; every thread then looks up afresh (g_cache_gen). The C heap kept every
// clip of the game so far - 71 MB of keys at the dock, the Vita's heap ran out (2026-12-17).
//
// want > 0: not all of them but so many bytes, those used longest ago first (UsedMark), and none asked for since `since` (g_use_clock
// as the loading began). All at once had to be read again in the frames right after the loading screen - a freeze of 1 - 2.3 s and
// some seconds at 10 pictures a second, 42 times in an hour once the Vita's heap was in pieces (a play-through, 2026-12-24).
void flush_anim_caches(const std::set<std::string> &roots, size_t &freed_chores, size_t &freed_clips, size_t &freed_bytes, size_t want = 0,
                       uint32_t since = 0);

struct AnimLayer {
    const AnimClip *clip = nullptr;
    float time = 0;      // seconds into the clip
    float weight = 1;
    int group = 0;       // applied in group order, then by priority
    int priority = 0;
    bool stay = false;   // (Res::stay, its own or an outer chore's)
    const std::vector<std::pair<std::string, float>> *include = nullptr;   // the resource's groups (null: all bones)
    // where it sits in the mix tree (mix(): the original mixes each controller on its own, and in
    // it a nested chore on its own): per level from the chore down, the resource's priority and
    // an id telling resources apart; levels 0: a layer straight under its controller
    static constexpr int kMaxNest = 4;
    int nest = 0;
    int nest_prio[kMaxNest] = {};
    const void *nest_id[kMaxNest] = {};
    // the controller's rank among the agent's controllers (higher on top; equal ranks by group)
    int rank = 0;
    int base = 0;   // ... and the priority a script gave it (Controller::mix_priority)
};

// Of an agent's animations the one with the higher controller is over the other; within one height their resources'
// priorities decide. lab.lua's 100 turned, 101 turning, 102 tilted, 103 tilting only work that way: the turning's
// resources have priorities 1 and 2.
// where each rank's controllers stand
inline int rank_base(int rank) {
    switch (rank) {
    case -1: return -10000;   // moods
    case -2: return -20000;   // a dialog's background chores
    case -3: return -30000;   // the walk animator's idle and walk chore
    case -4: return -9000;    // a mood on its way out
    case -5: return -900;     // the walk animator's "Eyes"
    case -6: return -29000;   // the triggers' chores (ChorePlay with -999)
    default: return 0;        // chores
    }
}
inline long long mix_height(int rank, int base) { return ((long long)rank_base(rank) + base) * 1000000; }   // (over any resource's priority)

// the agent's layers of a chore at chore time t (seconds), weights scaled by `scale`; looping: the
// chore loops (an idle) - a pose resource not yet begun in this loop holds from the loop before
void chore_layers(ResourceSystem &res, const ChoreAnims &c, const std::string &agent_lower, float t, float scale,
                  int group, std::vector<AnimLayer> &out, bool looping = false);

// What ended animations left on an agent's bones. In the original a bone's place is worked out only while some animation
// has a value for it; when the last one is gone the bone stays where it is. The scripts count on that: the turn of an
// idol's wheel in the jungle is a chore of 0.4 s, the only thing in the game that moves that bone, and when Guybrush comes
// back to the place each wheel's last turn is started, put at its end, paused, and killed once he stands there
// (flotsamjungleday.lua). The port put such a bone back to its rest: a wheel showed its next face while it turned and then
// the first one again, whatever the player did (seen on the Vita, 2026-12-26). TOMI_POSE_NOT_KEPT=1: as before.
struct HeldPose {
    const SkeletonData *skel = nullptr;
    std::vector<Transform> local;   // parent-relative, one for each bone
    std::vector<char> on;           // which of them count (the others are at their rest)
};
bool poses_kept();   // (the switch)
// The bones that an agent's animations in a chore are for, its inner chores' too, however little they count at the
// moment: while the chore plays these bones are the mixer's, and one on which nothing counts just then is at its rest.
// Kept per skeleton, chore and agent. An animation that has not been read yet is left out (it has not counted so far), and
// *whole becomes false.
typedef std::shared_ptr<const std::vector<char>> BoneSet;
BoneSet chore_bones(const SkeletonData &skel, const ChoreAnims &c, const std::string &agent_lower, bool *whole = nullptr);
BoneSet clip_bones(const SkeletonData &skel, const AnimClip &clip);
// `was` (null: nothing held) with what animations that have just ended leave behind: `bones` are those they were for,
// `layers` they themselves at their last moment. null: everything at its rest.
std::shared_ptr<const HeldPose> hold_pose(const SkeletonData &skel, const HeldPose *was, const std::vector<char> &bones,
                                          const std::vector<AnimLayer> &layers);

// every bone's transform in the agent's frame (as pose()) with the layers mixed over the rest pose; held (null: none):
// the bones marked in `held_at` start from there instead (no layer has a value for them: they stay so)
void mix(const SkeletonData &skel, std::vector<AnimLayer> layers, std::vector<Transform> &out, const HeldPose *held = nullptr,
         const std::vector<char> *held_at = nullptr);

// mix() in steps, so one big pose can be spread over several threads (the drawing's posing
// helpers - LeChuck's alone took ~4 ms on the Vita): prepare; then the layers' keys read in any
// split of [0, layers) (mix_split_sample); then, once all are read, the bones mixed in any split of
// [0, bones) (mix_split_bones); then mix_split_finish. The same arithmetic as mix().
struct MixSplit {
    MixSplit();
    ~MixSplit();
    MixSplit(const MixSplit &) = delete;
    MixSplit &operator=(const MixSplit &) = delete;
    const SkeletonData *skel = nullptr;
    std::vector<AnimLayer> layers;
    std::vector<Transform> local;   // parent-relative: the rest pose, then mixed
    struct State;
    std::unique_ptr<State> st;
};
void mix_split_prepare(MixSplit &m, const SkeletonData &skel, std::vector<AnimLayer> layers, const HeldPose *held = nullptr,
                       const std::vector<char> *held_at = nullptr);
void mix_split_sample(MixSplit &m, size_t l0, size_t l1);
void mix_split_bones(MixSplit &m, size_t b0, size_t b1);
void mix_split_finish(MixSplit &m, std::vector<Transform> &out);   // the bones chained (as mix()'s out)

}  // namespace tt
