// Which of a scene's agents are of a kind (have a key, are under some .prop), remembered from frame to
// frame and asked again only for the agents whose answer may have changed: new ones, and those whose
// property set, or what it inherits, changed. The lists (triggers, footsteps, styles, lights, texts) were
// made again from every agent whenever any agent came or any set got a key: on the Vita 0.1 - 0.2 s a
// frame for as long as a location's scripts made theirs, one a frame.
#pragma once

#include <cstdint>
#include <vector>

#include "props/property_set.h"
#include "scene/world.h"

namespace tt {

struct AgentPick {
    std::vector<Agent *> of[3];   // [1], [2]: the agents of that kind, in the scene's order

    // `kind`(agent) -> 0 (none), 1 or 2; only asked for agents with a property set. `every`: all asked
    // again (comparisons). Returns whether the lists were made again.
    template <class F>
    bool update(const World &w, const PropCache &pc, const Scene &s, bool every, F kind) {
        const size_t n = s.agents.size();
        bool same = !every && agen_ == w.agent_gen() && shape_ == pc.generation() && rec_.size() == n;
        const bool marked = !s.marks_behind && s.marks.size() == n;   // (the drawing's copy: it knows whether an agent got another set)
        if (same && marked && dressed_ == s.dressed && dressed_ != 0) return false;
        for (size_t i = 0; same && i < n; i++) same = rec_[i].p == s.agents[i]->props;
        dressed_ = marked ? s.dressed : 0;
        if (same) return false;
        agen_ = w.agent_gen();
        shape_ = pc.generation();
        of[1].clear();
        of[2].clear();
        rec_.resize(n);
        for (size_t i = 0; i < n; i++) {
            Agent *a = s.agents[i].get();
            Rec &r = rec_[i];
            const uint64_t stamp = a->props ? a->props->stamp(pc) : 0;
            if (every || r.a != a || r.p != a->props || r.stamp != stamp) {
                r.a = a;
                r.p = a->props;
                r.stamp = stamp;
                r.kind = a->props ? (uint8_t)kind(a) : 0;
            }
            if (r.kind) of[r.kind].push_back(a);
        }
        return true;
    }

private:
    struct Rec {
        const Agent *a = nullptr;
        const PropertySet *p = nullptr;
        uint64_t stamp = 0;
        uint8_t kind = 0;
    };
    uint64_t agen_ = 0, shape_ = 0;
    uint32_t dressed_ = 0;   // Scene::dressed the sets were compared at
    std::vector<Rec> rec_;
};

}  // namespace tt
