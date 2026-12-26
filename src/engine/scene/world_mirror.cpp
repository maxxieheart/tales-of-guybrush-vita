#include "scene/world_mirror.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "platform.h"
#include "profile.h"
#include "resource.h"
#include "scene/draw_keys.h"

namespace tt {

namespace {

bool same_value(const MetaValue &a, const MetaValue &b) {
    if (a.kind != b.kind || a.type != b.type || a.i != b.i || !(a.f == b.f || (a.f != a.f && b.f != b.f)) || a.s != b.s ||
        a.names != b.names || a.keys != b.keys || a.items.size() != b.items.size())
        return false;
    for (size_t i = 0; i < a.items.size(); i++)
        if (!same_value(a.items[i], b.items[i])) return false;
    return true;
}

// 0: not a key that the drawing's list goes by; 1: one; 2: one for an agent's models and their pictures; 3: a light's
int draw_key(uint64_t crc) {
    static const std::vector<std::pair<uint64_t, int>> keys = [] {
        std::vector<std::pair<uint64_t, int>> v;
        for (const char *n : kDrawKeys) v.push_back({crc64(n), (int)v.size() < kDrawDressKeys ? 1 : 2});
        for (const char *n : kLightKeys) v.push_back({crc64(n), 3});
        std::sort(v.begin(), v.end());
        return v;
    }();
    const auto it = std::lower_bound(keys.begin(), keys.end(), std::make_pair(crc, 0));
    return it != keys.end() && it->first == crc ? it->second : 0;
}

bool same_keys(const std::vector<PropertySetKey> &a, const std::vector<PropertySetKey> &b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); i++)
        if (a[i].crc != b[i].crc) return false;
    return true;
}

bool same_xf(const TexXform &a, const TexXform &b) {
    return a.xlate[0] == b.xlate[0] && a.xlate[1] == b.xlate[1] && a.scale[0] == b.scale[0] && a.scale[1] == b.scale[1] &&
           a.scale_origin[0] == b.scale_origin[0] && a.scale_origin[1] == b.scale_origin[1] && a.shear[0] == b.shear[0] &&
           a.shear[1] == b.shear[1] && a.shear_origin[0] == b.shear_origin[0] && a.shear_origin[1] == b.shear_origin[1] &&
           a.rotate == b.rotate && a.rotate_origin[0] == b.rotate_origin[0] && a.rotate_origin[1] == b.rotate_origin[1] &&
           a.alpha == b.alpha && a.replace == b.replace;
}

}  // namespace

WorldMirror::WorldMirror(World &live, ResourceSystem &res) : live_(live), cache_(res), world_(res, cache_) { cache_.use_own_generation(); }

WorldMirror::~WorldMirror() {
    // (the live objects' links to their copies go with the copies)
    for (const auto &s : live_.scenes_) {
        s->mirror = nullptr;
        for (const auto &a : s->agents) a->mirror = nullptr;
    }
    for (const auto &kv : live_.props().sets_) kv.second->mirror_ = nullptr;
}

// ---- property sets ----------------------------------------------------------------------------

void WorldMirror::copy_whole(const PropertySet &l, PropertySet &m) {
    m.keys_ = l.keys_;
    m.parents = l.parents;
    m.version = l.version;
    m.flags = l.flags;
    m.origin = l.origin;
    m.dont_save = l.dont_save;
    m.memo_.clear();
    m.parent_memo_.clear();
    m.memo_gen_ = 0;
    m.own_shape_++;   // (its keys lie elsewhere now)
    stats_.sets_whole++;
}

// the copy of a live set: by its link, else by name (made, or the copy's own load of that file)
PropertySet *WorldMirror::twin(PropertySet *l, bool &changed, bool &shape) {
    if (l->mirror_) return l->mirror_;
    std::unique_ptr<PropertySet> &slot = cache_.sets_[l->name];
    // a brand-new copy: no answer can hold its keys yet (only the caches of keys found are told,
    // and its parents are inherited from); one the copy had loaded itself: every answer goes
    const bool fresh = !slot;
    if (fresh) {
        slot = std::make_unique<PropertySet>();
        slot->name = l->name;
        slot->cache_ = &cache_;
        slot->parents.bind(&cache_);
        cache_.members_++;
    }
    copy_whole(*l, *slot);
    (fresh ? shape : changed) = true;
    slot->mirror_ = l;   // (on the copy's side: its source; only compared, never followed)
    l->mirror_ = slot.get();
    return slot.get();
}

void WorldMirror::sync_props() {
    PropCache &L = live_.props();
    bool changed = false, shape = false;   // (shape: only key lists of sets nothing inherits from)
    // a set whose key list changed: copied whole; when no set inherits from it, only its own copy's
    // answers go (PropertySet::key_list_changed), else every copy's
    auto recopy = [&](PropertySet &l, PropertySet &m) {
        const bool leaf = m.parents == l.parents && !L.inherited(l.name);
        copy_whole(l, m);
        l.look_ = l.dress_ = l.light_ = tick_;
        (leaf ? shape : changed) = true;
    };
    // (a new set that an older copy already names as its parent - looked for before it was there: every answer goes)
    for (const PropertySet *l : L.dirty_)
        if (!l->mirror_ && cache_.inherited(l->name)) changed = true;
    // (the inheritance count: key lists of run-time sets come and go via the marks below)
    stats_.full = PropertySet::memo_generation() != gen_seen_ || L.members_ != members_seen_;
    if (stats_.full) {
        // the structure changed somewhere (keys made or removed, parents, sets loaded or dropped):
        // every set's parents and key list compared
        for (const auto &kv : L.sets_) {
            PropertySet *l = kv.second.get();
            PropertySet *m = twin(l, changed, shape);
            if (m->parents != l->parents || !same_keys(m->keys_, l->keys_)) recopy(*l, *m);
        }
        // copies whose live set is gone (the copy's own loads of files stay: their source is null)
        for (auto it = cache_.sets_.begin(); it != cache_.sets_.end();) {
            auto ls = L.sets_.find(it->first);
            if (it->second->mirror_ && (ls == L.sets_.end() || ls->second.get() != it->second->mirror_)) {
                it = cache_.sets_.erase(it);
                cache_.members_++;
                changed = true;
            } else {
                ++it;
            }
        }
    }
    // the sets written since the last sync: their values (in place: strings and lists keep their storage)
    all_look_ = false;
    for (PropertySet *l : L.dirty_) {
        PropertySet *m = twin(l, changed, shape);
        if (l->heirs_at_ != L.inherit_moves_) { l->heirs_ = L.inherited(l->name); l->heirs_at_ = L.inherit_moves_; }
        if (!same_keys(m->keys_, l->keys_) || m->parents != l->parents) {
            recopy(*l, *m);
            all_look_ = all_look_ || l->heirs_;
            continue;
        }
        static const bool skip = getenv("TOMI_SNAP_SKIP_VALUES") != nullptr;   // (test: the check must see it)
        if (!skip)
            for (size_t i = 0; i < l->keys_.size(); i++) {
                const MetaValue &from = l->keys_[i].value;
                MetaValue &to = m->keys_[i].value;
                if (const int k = draw_key(l->keys_[i].crc); k && !same_value(to, from)) (k == 3 ? l->light_ : k == 2 ? l->dress_ : l->look_) = tick_;
                to = from;
            }
        all_look_ = all_look_ || (l->heirs_ && (l->look_ == tick_ || l->dress_ == tick_ || l->light_ == tick_));
        stats_.sets_values++;
    }
    L.dirty_.clear();
    if (++L.epoch_ == 0) L.epoch_ = 1;
    // the copy's structure changed: the renderer's key caches and the copies' memos are made again
    if (changed) cache_.bump();
    else if (shape) cache_.bump_shape();
    stats_.bumped = changed;
    all_look_ = all_look_ || changed;
    gen_seen_ = PropertySet::memo_generation();
    members_seen_ = L.members_;
}

// ---- scenes and agents --------------------------------------------------------------------------

// The same scenes with the same agents as last time; `more`: some have new agents after those (the
// scripts made them), whose copies are added by add_agents. (An agent gone and another made in its place
// and memory since then: told apart by the name, looked at only when agents came or went.)
bool WorldMirror::shape_same(bool &more) const {
    const auto &ls = live_.scenes_;
    const bool names = live_.agent_gen_ != world_.agent_gen_;
    more = false;
    if (ls.size() != scene_src_.size()) return false;
    for (size_t k = 0; k < ls.size(); k++) {
        if (ls[k].get() != scene_src_[k]) return false;
        const auto &la = ls[k]->agents;
        const auto &src = agent_src_[k];
        const auto &ma = world_.scenes_[k]->agents;
        if (la.size() < src.size()) return false;
        for (size_t j = 0; j < src.size(); j++)
            if (la[j].get() != src[j] || (names && la[j]->name != ma[j]->name)) return false;
        if (la.size() > src.size()) more = true;
    }
    return true;
}

// The copies of agents made since the last sync (all scenes' lists were made again for each before:
// 6 - 70 ms a frame on the Vita while a location's scripts made theirs, one a frame).
void WorldMirror::add_agents() {
    for (size_t k = 0; k < live_.scenes_.size(); k++) {
        const auto &la = live_.scenes_[k]->agents;
        for (size_t j = agent_src_[k].size(); j < la.size(); j++) {
            auto ma = std::make_unique<Agent>();
            ma->name = la[j]->name;
            la[j]->mirror = ma.get();
            world_.agents_[crc64(ma->name)] = ma.get();
            world_.scenes_[k]->agents.push_back(std::move(ma));
            agent_src_[k].push_back(la[j].get());
        }
    }
}

void WorldMirror::rebuild_scenes() {
    // the copies kept for the live objects still there; made for new ones; the rest go
    std::unordered_map<const Agent *, std::unique_ptr<Agent>> apool;
    std::unordered_map<const Scene *, std::unique_ptr<Scene>> spool;
    for (size_t k = 0; k < world_.scenes_.size() && k < scene_src_.size(); k++) {
        auto &ms = world_.scenes_[k];
        for (size_t j = 0; j < ms->agents.size() && j < agent_src_[k].size(); j++) apool[agent_src_[k][j]] = std::move(ms->agents[j]);
        ms->agents.clear();
        spool[scene_src_[k]] = std::move(ms);
    }
    world_.scenes_.clear();
    world_.agents_.clear();
    scene_src_.clear();
    agent_src_.clear();
    for (const auto &lsp : live_.scenes_) {
        Scene *l = lsp.get();
        std::unique_ptr<Scene> ms;
        auto si = spool.find(l);
        if (si != spool.end() && si->second && si->second->name == l->name) ms = std::move(si->second);
        else ms = std::make_unique<Scene>();
        if (ms->name != l->name) { ms->name = l->name; ms->name_lower_.clear(); }
        ms->number = l->number;
        l->mirror = ms.get();
        scene_src_.push_back(l);
        agent_src_.emplace_back();
        for (const auto &lap : l->agents) {
            Agent *la = lap.get();
            std::unique_ptr<Agent> ma;
            auto ai = apool.find(la);
            if (ai != apool.end() && ai->second && ai->second->name == la->name) ma = std::move(ai->second);
            else ma = std::make_unique<Agent>();
            ma->name = la->name;
            la->mirror = ma.get();
            ms->agents.push_back(std::move(ma));
            agent_src_.back().push_back(la);
        }
        world_.scenes_.push_back(std::move(ms));
    }
    for (const auto &kv : live_.agents_)
        if (kv.second && kv.second->mirror) world_.agents_[kv.first] = kv.second->mirror;
    for (const auto &ms : world_.scenes_) ms->marks_behind = true;   // (its agents may have changed places)
    stats_.rebuilt = true;
}

bool WorldMirror::sync_agent(const Agent &l, Agent &m, Scene::AgentMark &mark) {
    // (a new agent, or its scene was not compared last time, or a set it may inherit from changed; its own set changed)
    bool look = mark.look == 0 || (l.props && l.props->look_ == tick_), dress = mark.look == 0 || (l.props && l.props->dress_ == tick_), place = mark.place == 0;
    auto take = [](auto &to, const auto &from, bool &changed) {
        if (to == from) return;
        to = from;
        changed = true;
    };
    m.scene = l.scene ? l.scene->mirror : nullptr;
    take(m.props, l.props ? l.props->mirror_ : nullptr, dress);
    m.scene_props = l.scene_props ? l.scene_props->mirror_ : nullptr;
    take(m.hidden, l.hidden, look);
    m.selectable = l.selectable;
    m.select_ae = l.select_ae;
    m.made = l.made;
    take(m.hidden_textures, l.hidden_textures, dress);
    if (memcmp(&m.local, &l.local, sizeof m.local) != 0) { m.local = l.local; place = true; }
    take(m.parent, l.parent ? l.parent->mirror : nullptr, place);
    take(m.attach_node, l.attach_node, place);
    if (m.idle_chore != l.idle_chore) m.idle_chore = l.idle_chore;
    m.idle_time = l.idle_time;
    if (m.held_pose != l.held_pose) m.held_pose = l.held_pose;
    take(m.texture_overrides, l.texture_overrides, dress);
    take(m.texture_override_all, l.texture_override_all, dress);
    if (look || dress) mark.look = tick_;
    if (dress) mark.dress = tick_;
    if (dress || (l.props && l.props->light_ == tick_)) mark.light = tick_;
    if (place) {
        mark.place = tick_;
        if (!l.children.empty()) moved_.push_back(&l);
    }
    if (l.camera) {
        if (!m.camera) m.camera = std::make_unique<Camera>();
        m.camera->agent = &m;
        m.camera->fov = l.camera->fov;
        m.camera->near_clip = l.camera->near_clip;
        m.camera->far_clip = l.camera->far_clip;
    } else if (m.camera) {
        m.camera.reset();
    }
    return dress;
}

// what hangs on an agent that moved, at any depth, stands elsewhere too
void WorldMirror::moved_with(const Agent &l) {
    for (const Agent *c : l.children) {
        const Agent *m = c->mirror;
        if (m && m->scene && !m->scene->marks_behind && m->mark_at < m->scene->marks.size()) {
            uint32_t &place = m->scene->marks[m->mark_at].place;
            if (place == tick_) continue;   // (it moved itself, or was reached already: so was what hangs on it)
            place = tick_;
        }
        moved_with(*c);
    }
}

void WorldMirror::sync_scene(const Scene &l, Scene &m) {
    m.priority = l.priority;
    m.hidden = l.hidden;
    m.fresh = l.fresh;
    m.scene_agent = l.scene_agent ? l.scene_agent->mirror : nullptr;
    auto cams = [](const std::vector<Camera *> &from, std::vector<Camera *> &to) {
        to.clear();
        for (Camera *c : from)
            if (c && c->agent && c->agent->mirror && c->agent->mirror->camera) to.push_back(c->agent->mirror->camera.get());
    };
    cams(l.cameras, m.cameras);
    cams(l.chore_cameras, m.chore_cameras);
}

// ---- controllers, texture transforms ------------------------------------------------------------

void WorldMirror::sync_controllers() {
    const auto &lc = live_.controllers_;
    auto &mc = world_.controllers_;
    bool same = lc.size() == ctl_ids_.size() && mc.size() == lc.size();
    for (size_t i = 0; same && i < lc.size(); i++) same = lc[i]->id == ctl_ids_[i];
    if (!same) {   // started or stopped: the copies matched by id, in the live order
        std::unordered_map<int, std::unique_ptr<Controller>> pool;
        for (auto &c : mc) pool[c->id] = std::move(c);
        mc.clear();
        ctl_ids_.clear();
        for (const auto &l : lc) {
            auto it = pool.find(l->id);
            if (it != pool.end() && it->second) mc.push_back(std::move(it->second));
            else mc.push_back(std::make_unique<Controller>());
            ctl_ids_.push_back(l->id);
        }
    }
    for (size_t i = 0; i < lc.size(); i++) {
        const Controller &l = *lc[i];
        Controller &m = *mc[i];
        m.id = l.id;
        if (m.chore != l.chore) {   // (the renderer's parsed chore - its own - made again)
            m.chore = l.chore;
            m.anims = m.looks = nullptr;
            m.anims_tried = false;
        }
        if (m.agent != l.agent) m.agent = l.agent;
        if (m.on != l.on) m.on = l.on;
        m.priority = l.priority;
        m.anim_rank = l.anim_rank;
        m.mix_priority = l.mix_priority;
        m.length = l.length;
        m.time = l.time;
        m.speed = l.speed;
        m.playing = l.playing;
        m.paused = l.paused;
        m.looping = l.looping;
        m.contribution = l.contribution;
        m.sound_flags = l.sound_flags;
    }
}

void WorldMirror::sync_tex_xforms() {
    const auto &L = live_.tex_xforms;
    auto &M = world_.tex_xforms;
    bool same = L.size() == M.size();
    if (same) {   // (usually: the same names, values assigned in place)
        auto mi = M.begin();
        for (auto li = L.begin(); li != L.end(); ++li, ++mi) {
            if (li->first != mi->first) { same = false; break; }
            mi->second = li->second;
        }
    }
    if (same) return;
    world_.tex_xform_names++;
    for (const auto &kv : L) M[kv.first] = kv.second;
    for (auto it = M.begin(); it != M.end();) it = L.count(it->first) ? std::next(it) : M.erase(it);
}

// The one thing that comes back: where the drawing found the bone an agent hangs on (Agent::bone_at)
static void bone_back(Agent &l, const Agent &m) {
    if (!l.attach_node || m.bone_node != l.attach_node || !l.parent || m.bone_parent != l.parent->mirror) return;
    l.bone_at = m.bone_at;
    l.bone_node = l.attach_node;
    l.bone_parent = l.parent;
}

void WorldMirror::sync() {
    const uint64_t t0 = profile_now_us();
    stats_.sets_values = stats_.sets_whole = 0;
    stats_.rebuilt = false;
    if (++tick_ == 0) tick_ = 1;
    moved_.clear();
    sync_props();
    const uint64_t t1 = profile_now_us();
    static const bool rebuild_all = getenv("TOMI_SNAP_REBUILD_ALL") != nullptr;   // (as before: every list again for a new agent)
    bool more = false;
    if (!shape_same(more) || (more && rebuild_all)) rebuild_scenes();
    else if (more) add_agents();
    const uint64_t t2 = profile_now_us();
    // every agent's drawn fields - for the scenes to be drawn this frame (decided on the live
    // scene, so one that comes into view is copied in full that frame); the others' agents keep
    // only their idles up to date (the renderer's controller index reads every scene's: an idle
    // chore can pose agents elsewhere). ~half the agents in the opening are in the hidden menu,
    // inventory, dialog and debug scenes. TOMI_SNAP_ALL_AGENTS=1: every agent in full.
    // (What the others are made of, though: their models and pictures are looked up in the copy, to load them behind the loading
    // screen and to keep them at a change of place. Without it a hidden scene's agents had no model there: the inventory's 11 models
    // and 10 pictures went at every change and were read again when the player opened it, 0.15 - 0.4 s each time on the Vita (play8).
    // TOMI_SNAP_HIDDEN_BARE=1: as before.)
    static const bool all_agents = getenv("TOMI_SNAP_ALL_AGENTS") != nullptr, bare = getenv("TOMI_SNAP_HIDDEN_BARE") != nullptr;
    for (size_t k = 0; k < live_.scenes_.size(); k++) {
        const Scene &l = *live_.scenes_[k];
        Scene &m = *world_.scenes_[k];
        if (all_agents || l.drawable()) {
            if (m.marks_behind) m.marks.assign(l.agents.size(), {});
            m.marks.resize(l.agents.size());   // (new ones: {0, 0})
            if (all_look_) for (Scene::AgentMark &k : m.marks) k.look = 0;
            m.marks_behind = false;
            for (size_t j = 0; j < l.agents.size(); j++) {
                m.agents[j]->mark_at = (uint32_t)j;
                bone_back(*l.agents[j], *m.agents[j]);
                if (sync_agent(*l.agents[j], *m.agents[j], m.marks[j])) m.dressed = tick_;
            }
            continue;
        }
        m.marks_behind = true;
        for (size_t j = 0; j < l.agents.size(); j++) {
            const Agent &la = *l.agents[j];
            Agent &ma = *m.agents[j];
            if (ma.idle_chore != la.idle_chore) ma.idle_chore = la.idle_chore;
            ma.idle_time = la.idle_time;
            if (bare || (ma.props && !stats_.full && !stats_.rebuilt)) continue;
            ma.scene = &m;
            ma.props = la.props ? la.props->mirror_ : nullptr;
            ma.scene_props = la.scene_props ? la.scene_props->mirror_ : nullptr;
            ma.hidden = la.hidden;
            if (ma.texture_overrides != la.texture_overrides) ma.texture_overrides = la.texture_overrides;
            if (ma.texture_override_all != la.texture_override_all) ma.texture_override_all = la.texture_override_all;
        }
    }
    for (const Agent *l : moved_) moved_with(*l);
    for (size_t k = 0; k < live_.scenes_.size(); k++) sync_scene(*live_.scenes_[k], *world_.scenes_[k]);
    const uint64_t t3 = profile_now_us();
    sync_controllers();
    sync_tex_xforms();
    // (its parts, for the log: "snapshot" is the whole)
    profile_add("snap props", t1 - t0);
    profile_add("snap shape", t2 - t1);
    profile_add("snap agents", t3 - t2);
    profile_add("snap rest", profile_now_us() - t3);
    world_.agent_gen_ = live_.agent_gen_;
    world_.viewport_w = live_.viewport_w;
    world_.viewport_h = live_.viewport_h;
    world_.idle_clock = live_.idle_clock;
    world_.select_dim = live_.select_dim;
    if (world_.cursor_tex != live_.cursor_tex) world_.cursor_tex = live_.cursor_tex;
    for (int i = 0; i < 4; i++) world_.cursor_rgba[i] = live_.cursor_rgba[i];
    world_.cursor_off[0] = live_.cursor_off[0];
    world_.cursor_off[1] = live_.cursor_off[1];
    world_.cursor_size = live_.cursor_size;
    world_.cursor_hidden = live_.cursor_hidden;
    stats_.us = profile_now_us() - t0;
    profile_add("snapshot", stats_.us);
}

// ---- the check ----------------------------------------------------------------------------------

int WorldMirror::check(int max_log) {
    int bad = 0;
    auto report = [&](const std::string &what) {
        if (bad++ < max_log) plat_log(PLAT_LOG_WARN, "snapshot check: %s", what.c_str());
    };
    // property sets: every live set has a copy with the same parents, keys and values
    for (const auto &kv : live_.props().sets_) {
        const PropertySet &l = *kv.second;
        auto it = cache_.sets_.find(kv.first);
        if (it == cache_.sets_.end()) { report("set " + kv.first + " has no copy"); continue; }
        const PropertySet &m = *it->second;
        if (l.mirror_ != &m) report("set " + kv.first + ": not linked to its copy");
        if (m.parents != l.parents) report("set " + kv.first + ": parents differ");
        if (!same_keys(m.keys_, l.keys_)) { report("set " + kv.first + ": keys differ"); continue; }
        for (size_t i = 0; i < l.keys_.size(); i++)
            if (!same_value(l.keys_[i].value, m.keys_[i].value)) {
                char crc[24];
                snprintf(crc, sizeof crc, "%016llx", (unsigned long long)l.keys_[i].crc);
                report("set " + kv.first + ": key " + crc + " (" + l.keys_[i].name + ") differs");
            }
    }
    for (const auto &kv : cache_.sets_)
        if (kv.second->mirror_ && !live_.props().sets_.count(kv.first)) report("copy of set " + kv.first + " has no live set");
    // scenes and agents
    if (live_.scenes_.size() != world_.scenes_.size()) report("scene count differs");
    for (size_t k = 0; k < live_.scenes_.size() && k < world_.scenes_.size(); k++) {
        const Scene &l = *live_.scenes_[k], &m = *world_.scenes_[k];
        const std::string sn = l.name;
        if (l.mirror != &m || m.name != l.name) report("scene " + sn + ": not its copy");
        if (m.priority != l.priority || m.hidden != l.hidden || m.fresh != l.fresh || m.drawable() != l.drawable())
            report("scene " + sn + ": priority / hidden / fresh / drawable differ");
        static const bool all_cams = getenv("TOMI_SNAP_ALL_AGENTS") != nullptr;
        if (!all_cams && !l.drawable()) {}   // (not drawn: its camera agents are not copied - sync)
        else if ((m.view_camera() != nullptr) != (l.view_camera() != nullptr) ||
            (m.view_camera() && m.view_camera()->agent != l.view_camera()->agent->mirror))
            report("scene " + sn + ": view camera differs");
        if ((all_cams || l.drawable()) && (m.cameras.size() != l.cameras.size() || m.chore_cameras.size() != l.chore_cameras.size()))
            report("scene " + sn + ": camera lists differ");
        if (l.agents.size() != m.agents.size()) { report("scene " + sn + ": agent count differs"); continue; }
        static const bool all_agents = getenv("TOMI_SNAP_ALL_AGENTS") != nullptr;
        if (!all_agents && !l.drawable()) {   // (not drawn: only the idles are copied - sync)
            for (size_t j = 0; j < l.agents.size(); j++)
                if (m.agents[j]->idle_chore != l.agents[j]->idle_chore || m.agents[j]->idle_time != l.agents[j]->idle_time)
                    report("agent " + sn + "/" + l.agents[j]->name + ": idle differs");
            continue;
        }
        for (size_t j = 0; j < l.agents.size(); j++) {
            const Agent &la = *l.agents[j], &ma = *m.agents[j];
            if (ma.held_pose != la.held_pose) report("agent " + sn + "/" + la.name + ": held pose differs");
            const std::string an = sn + "/" + la.name;
            if (la.mirror != &ma || ma.name != la.name) { report("agent " + an + ": not its copy"); continue; }
            const Transform wl = world_transform(&la), wm = world_transform(&ma);
            if (memcmp(&wl, &wm, sizeof wl) != 0) report("agent " + an + ": world transform differs");
            if (ma.hidden != la.hidden || ma.attach_node != la.attach_node || ma.idle_chore != la.idle_chore ||
                ma.idle_time != la.idle_time || ma.texture_overrides != la.texture_overrides ||
                ma.texture_override_all != la.texture_override_all)
                report("agent " + an + ": fields differ");
            if ((ma.props ? ma.props->name : "") != (la.props ? la.props->name : "")) report("agent " + an + ": property set differs");
            if ((ma.parent ? ma.parent->name : "") != (la.parent ? la.parent->name : "")) report("agent " + an + ": parent differs");
            if ((ma.camera != nullptr) != (la.camera != nullptr) ||
                (la.camera && (ma.camera->fov != la.camera->fov || ma.camera->near_clip != la.camera->near_clip ||
                               ma.camera->far_clip != la.camera->far_clip)))
                report("agent " + an + ": camera differs");
        }
    }
    if (live_.agents_.size() != world_.agents_.size()) report("agent table sizes differ");
    for (const auto &kv : live_.agents_) {
        auto it = world_.agents_.find(kv.first);
        if (it == world_.agents_.end() || it->second != kv.second->mirror) report("agent table: " + kv.second->name);
    }
    // controllers
    if (live_.controllers_.size() != world_.controllers_.size()) report("controller count differs");
    for (size_t i = 0; i < live_.controllers_.size() && i < world_.controllers_.size(); i++) {
        const Controller &l = *live_.controllers_[i], &m = *world_.controllers_[i];
        if (l.id != m.id || l.chore != m.chore || l.agent != m.agent || l.priority != m.priority || l.anim_rank != m.anim_rank || l.mix_priority != m.mix_priority ||
            l.time != m.time || l.contribution != m.contribution || l.playing != m.playing)
            report("controller " + std::to_string(l.id) + " (" + l.chore + ") differs");
    }
    // texture transforms
    if (live_.tex_xforms.size() != world_.tex_xforms.size()) report("texture transform count differs");
    for (const auto &kv : live_.tex_xforms) {
        auto it = world_.tex_xforms.find(kv.first);
        if (it == world_.tex_xforms.end() || !same_xf(it->second, kv.second)) report("texture transform " + kv.first + " differs");
    }
    if (live_.agent_gen_ != world_.agent_gen_ || live_.viewport_w != world_.viewport_w || live_.viewport_h != world_.viewport_h)
        report("agent generation / viewport differ");
    return bad;
}

}  // namespace tt
