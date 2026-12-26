// Footsteps (iPad GameEngine/FootSteps.cpp, module_footsteps.prop) and the part of the walk
// animator (WalkAnimator.cpp) they depend on: the forward walk animation's clock and contribution.
//
// WalkAnimator::Update 0x270d5c: while the agent moves (its displacement over the frame, in its
// own frame, > 1e-4 per second) the forward animation's contribution rises by dt / "Walk
// Animation - Fade In Time" (at once without "Blend Animations") and its time advances by
// dt x (forward speed / the animation's "relativeNode" speed), at least "Forward Scale Min Clamp"
// when "Use Forward Scale Min Clamp"; standing, it falls by dt / "Fade Out Time" and the clock
// returns to 0 once it is out.
// FootSteps: one FootStepMonitor per "Footsteps - Foot Nodes" (character.prop: heel_L, heel_R).
// FootStepMonitor::Update 0x9edec: with "Footsteps - Use Walk Animator" only while the forward
// walk's contribution is >= 0.9; the node's height in the agent's frame - below "Min Height"
// (0.05) a step (once), above "Max Height" (0.075) ready again. PeriodicCall 0x9fea8: any step
// this frame plays one sound. PlayFootStepSound 0x9fa30: the next of "Footsteps - Sound files" in
// order (Shuffle 0x9ed74 refills the order 0..n-1 - no randomness in this build), a controller of
// its length, sound flag 0x8000, contribution "Footsteps - Volume Adjust" (character.prop 0.5),
// in the agent's scene.
//
// The port poses the skeleton ("Skeleton File") with the forward walk animation alone
// (anim/pose.h): the idle blend under the fade, chores animating the feet, and agents without a
// walk animator are not followed - such agents make no footsteps.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "math/vec.h"

namespace tt {

class ScriptManager;
struct Controller;

class FootstepSystem {
public:
    void update(ScriptManager &sm, float dt);   // after the controllers and walkers moved
    void reset() { agents_.clear(); }

    struct State {
        float time = 0, contribution = 0;   // the forward walk's clock and contribution
        Vec3 last;
        bool has_last = false;
        std::vector<bool> down;             // per foot node: below Min Height (the step was played)
        size_t next = 0;                    // the next sound in order
        int steps = 0;                      // played (for checks)
        std::shared_ptr<Controller> keys;   // a walk chore's keyed properties, while he walks (footsteps.cpp)
    };
    const std::map<std::string, State> &states() const { return agents_; }

private:
    std::map<std::string, State> agents_;   // by agent name
};

FootstepSystem &footstep_system(ScriptManager &sm);

}  // namespace tt
