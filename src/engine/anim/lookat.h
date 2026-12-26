// Procedural look-at: a chore resource that turns a character's head towards another agent (the
// part of Procedural_LookAt that the Ch. 1 chores use).
//
// A chore resource embedded as "Procedural_LookAt" (its resource properties have the parent
// module_procedual_look_at.prop) names a target agent ("Target Agent"), a node on it ("Target
// Agent Node": "LookHere", which a character's own "Look-at Target Node Name" / "Position"
// properties place, e.g. 1.5 m above its feet) and an offset in that node's frame ("Target Agent
// Node Offset"). The host bone is "head". It counts while the chore time is inside its blocks, by
// its control animation's contribution keys (fades in and out) times the chore's contribution.
//
// The original (Procedural_LookAt::GetLookAtQuat 0x1f83b8) inserts a private node above the head
// ("Use Private Node") and gives it a rotation from the target's direction in that node's frame:
// left / right and up / down angles, each clamped to the resource's "Constraints" (Ch. 1: 30 deg
// either side, 35 up, 20 down) plus their fixed offsets. As nothing else animates that node,
// mixing it at the resource's weight is the same as turning the head after the skeleton's mix,
// by the weight: that is what apply_lookats does (the head's +z is its forward: the real game's
// Elaine faces LeChuck's LookHere along it while she looks at him).
#pragma once

#include <string>
#include <vector>

#include "anim/keyframed.h"
#include "anim/mixer.h"
#include "anim/pose.h"
#include "math/vec.h"

namespace tt {

class ResourceSystem;

struct LookAtConstraint {
    float min_lr = -30, max_lr = 30, min_up = -20, max_up = 35;   // degrees
    float lr_offset = 0, up_offset = 0;                            // degrees, added after the clamp
};

struct ChoreLookAt {
    std::string agent;         // the agent whose head turns (lower case)
    std::string target;        // "Target Agent" (lower case; empty: none - look-ats off: see LookAtApply::off)
    std::string target_node;   // "Target Agent Node" (e.g. LookHere)
    Vec3 offset{0, 0, 0};      // "Target Agent Node Offset", in the target node's frame
    uint64_t host = 0;         // the host bone (CRC64 of its name: "head")
    int priority = 0;          // the resource's mPriority (of two on one head, the higher wins)
    std::vector<LookAtConstraint> constraints;
    std::vector<std::pair<float, float>> blocks;   // mBlocks (chore seconds)
    FloatKeys contribution;                         // control animation "contribution" keys
    bool pose = false;                              // !mbNoPose: after a block it holds (as a pose resource)
    // "Use Private Node" (the module's default: true): turned on top of what the bone's animations do. false: the look-at is one
    // more animation of the bone itself, so at full weight the bone points at the target whatever they do. The arrow of the
    // merfolk's weather vane in Guybrush's hand is one: his holding it (81 degrees of turn) was added, and it showed the wrong
    // way at every place of the jungle (seen on the Vita, 2026-12-26). 23 of chapter 1's 845 look-ats, with eyes and Winslow's arm.
    // TOMI_LOOKAT_ALWAYS_ON_TOP=1: as before.
    bool on_top = true;
};

// a chore's look-at resources (read once, cached); never null
const std::vector<ChoreLookAt> &load_chore_lookats(ResourceSystem &res, const std::string &chore);

// the weight of a look-at at chore time t (0 outside its blocks)
// (looping: the controller loops - a pose look-at then holds from the loop before, too)
float lookat_weight(const ChoreLookAt &l, float t, bool looping = false);

// Every look-at a chore plays, with those of the chores played inside it: the eyes' come that way
// (nipperkin_eyes_lookatguybrush.chore inside what Nipperkin does at his table, voodoolady_eyes_lookatsoff.chore inside
// her talk), and most of the "look-ats off" that cut-scenes switch an idle's off with. The port took a chore's own
// only, and only for agents the chore has an animation for (so not those of a talk's waiting chore, bg_..._dialogIdle:
// the speakers did not look at each other while the player chose a line), and none of the walk animator's own idles
// (LeChuck on the deck, the Voodoo Lady and Winslow did not look up at Guybrush). TOMI_LOOKATS_OWN_ONLY=1: as before.
struct LookAtPath {
    const ChoreLookAt *look = nullptr;
    std::string agent;                             // whose head or eye turns (lower case); "default": whoever the chore is played on
    std::vector<const ChoreAnims::Res *> way;      // the inner chores it is reached through, from the outermost in
    int priority = 0;                              // its own and theirs
};
const std::vector<LookAtPath> &chore_lookat_paths(ResourceSystem &res, const std::string &chore);   // (made once, cached)
float lookat_path_weight(const LookAtPath &p, float t, bool looping);   // at chore time t (as lookat_weight)
bool lookats_own_only();

// one head turn for a pose: the host bone, the target point in the agent's frame, the weight
struct LookAtApply {
    int bone = -1;
    Vec3 target{0, 0, 0};
    // >= 0: the target is a point on this bone of the same pose (target in the bone's frame) - an
    // agent hanging from this one's skeleton (the opening's monkey on LeChuck's wrist)
    int target_bone = -1;
    float weight = 0;
    long long priority = 0;   // (its controller's height and the resources': mixer.h mix_height)
    // no target ("look-ats off", e.g. the proud style idle's): turns nothing, and the look-ats of
    // lower priority on the same host bone count only by what its weight leaves them
    bool off = false;
    bool on_top = true;       // (ChoreLookAt::on_top)
    LookAtConstraint limits;
};

// turns each host bone (and the bones below it) of a pose - bone transforms in the agent's frame,
// as mix() gives them - towards its target; lower priorities first, so that a higher one aims
// the head last (at full weight it alone decides, as in the original's mixer)
void apply_lookats(const SkeletonData &skel, const std::vector<LookAtApply> &looks, std::vector<Transform> &pose);

}  // namespace tt
