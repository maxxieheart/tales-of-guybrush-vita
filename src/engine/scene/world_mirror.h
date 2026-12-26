// The drawing's copy of the game (docs/frame-snapshot.md): a second World, built on a second
// PropCache, holding the parts of the game the renderer reads - property sets, scenes, agents,
// controllers, texture transforms. sync() brings it up to date after each update, while neither
// the update nor the drawing runs; then the drawing reads only the copy and the next update can
// run beside it (src/app/game_main.cpp).
//
// Everything in the copy keeps its address from frame to frame (the renderer's caches are keyed
// by agent, controller and property-key pointers); values are assigned in place.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "props/property_set.h"
#include "scene/world.h"

namespace tt {

class WorldMirror {
public:
    WorldMirror(World &live, ResourceSystem &res);
    ~WorldMirror();
    World &world() { return world_; }

    // the live world into the copy
    void sync();
    // every set, agent, scene, controller and texture transform compared with the live one; the
    // differences logged (at most `max_log`); returns how many there were
    int check(int max_log = 20);
    // the live scene a copied scene was made from at the last sync (only compared: it may be gone since)
    const Scene *source(const Scene *copy) const {
        for (size_t k = 0; k < world_.scenes_.size() && k < scene_src_.size(); k++)
            if (world_.scenes_[k].get() == copy) return scene_src_[k];
        return nullptr;
    }

    struct Stats {
        uint64_t us = 0;              // the last sync's time
        int sets_values = 0;          // sets whose values were copied
        int sets_whole = 0;           // sets copied whole (new, or their keys / parents changed)
        bool full = false;            // every set's structure compared
        bool bumped = false;          // the copy's key caches and memos all made again (PropCache::bump)
        bool rebuilt = false;         // scenes and agents made again
    };
    const Stats &stats() const { return stats_; }

private:
    void sync_props();
    PropertySet *twin(PropertySet *l, bool &changed, bool &shape);
    void copy_whole(const PropertySet &l, PropertySet &m);
    bool shape_same(bool &more) const;
    void add_agents();
    void rebuild_scenes();
    bool sync_agent(const Agent &l, Agent &m, Scene::AgentMark &mark);   // (true: its dress changed)
    void moved_with(const Agent &l);
    void sync_scene(const Scene &l, Scene &m);
    void sync_controllers();
    void sync_tex_xforms();

    World &live_;
    PropCache cache_;
    World world_;
    Stats stats_;
    uint64_t gen_seen_ = 0, members_seen_ = ~0ull;
    // for Scene::marks: this sync's number; a set that others inherit from changed (every agent may look different); the agents that
    // moved and have others hanging on them
    uint32_t tick_ = 0;
    bool all_look_ = false;
    std::vector<const Agent *> moved_;
    // the live scenes and their agents as last synced (their copies are at the same places)
    std::vector<const Scene *> scene_src_;
    std::vector<std::vector<const Agent *>> agent_src_;
    std::vector<int> ctl_ids_;        // the live controllers' ids as last synced
};

}  // namespace tt
