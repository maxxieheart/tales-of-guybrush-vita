#include <algorithm>
#include <set>
#include <cstdlib>
#include "world.h"

#include "platform.h"
#include "profile.h"
#include "resource.h"
#include "script/script_manager.h"
#include "dialog/dialog_manager.h"

namespace tt {

namespace {
// Scene::kSceneTransientKey ("Scene: Transient"; tools/survey/symbol_globals.py)
const uint64_t kTransientKey = crc64("Scene: Transient");

bool key_bool(const PropertySet *ps, uint64_t crc, PropCache &cache) {
    if (!ps) return false;
    const PropertySet::Key *k = ps->find(crc, cache);
    return k && k->value.kind == MetaValue::Bool && k->value.i != 0;
}
}  // namespace

PropertySet *World::preferences() {
    if (!prefs_) {
        prefs_ = props_.create("prefs.prop");
        prefs_->origin = PropertySet::Kept;
        for (const auto &n : res_.names("prefs_", ".prop")) prefs_->parents.push_back(n);
    PropertySet::structure_changed();
    }
    return prefs_;
}

float World::chore_length(const std::string &chore) {
    std::string key = lower(chore);
    auto it = chore_lengths_.find(key);
    if (it != chore_lengths_.end()) return it->second;
    float len = 0;
    std::vector<uint8_t> buf;
    if (res_.load(key, buf)) {
        // Only the header (mLength): the full parse (resources, agents, their animations; see
        // meta_anim.cpp) costs ~0.5 ms per chore on the PC against ~0.01 ms for the header, and
        // nothing uses the rest yet.
        MetaReader r;
        MetaValue v;
        if (r.parse_head(buf.data(), buf.size(), "Chore", v)) {
            if (const MetaValue *l = v.member("mLength")) len = (float)l->f;
        } else {
            plat_log(PLAT_LOG_WARN, "chore %s: %s", key.c_str(), r.error().c_str());
        }
    } else {
        plat_log(PLAT_LOG_WARN, "chore %s not found", key.c_str());
    }
    chore_lengths_[key] = len;
    return len;
}

bool World::chore_shows(const std::string &agent_lower) {
    // the playing chores' (rebuilt when the set of playing controllers changes)
    size_t sig = 0;
    for (const auto &c : controllers_) if (c->playing && c->data) sig = sig * 31 + (size_t)c->id + 1;
    if (chore_shown_from_ != sig) {
        static const uint64_t kVisible = crc64("Runtime: Visible");
        chore_shown_.clear();
        chore_swaps_.clear();
        for (const auto &c : controllers_)
            if (c->playing && c->data) {
                for (const auto &t : c->data->props)
                    if (t.key == kVisible) chore_shown_.insert(t.agent_lower.empty() ? lower(t.agent) : t.agent_lower);
                for (const auto &t : c->data->tex)
                    for (const auto &n : t.names) if (!n.second.empty()) chore_swaps_.insert(n.second);
            }
        chore_shown_from_ = sig;
    }
    return chore_shown_.count(agent_lower) != 0;
}

Controller *World::play_chore(const std::string &chore) {
    auto c = std::make_unique<Controller>();
    c->id = next_controller_++;
    c->chore = lower(chore);
    c->data = chore_data(chore);
    c->length = c->data ? c->data->length : chore_length(chore);
    if (c->data && c->data->tracks.empty() && c->data->attachments.empty() && c->data->props.empty()) c->data = nullptr;
    if (getenv("TOMI_CHORE_LOG")) {
        std::string ags;
        if (c->data)
            for (const auto &t : c->data->tracks) ags += " " + t.agent;
        plat_log(PLAT_LOG_INFO, "chore %s (%.2f s) blocking:%s", c->chore.c_str(), c->length, ags.c_str());
    }
    controllers_.push_back(std::move(c));
    controller_moves++;
    return controllers_.back().get();
}

// The priority a script gives with ChorePlay(chore, p) or PlayAnimation(agent, animation, p). It counts for the pose
// too, before the resources' own (mixer.h rank_base); the port used it for keyed properties only, PlayAnimation's not at all:
//  - the table in DeSinge's lab (lab.lua: turned 100, turning 101, tilted 102, tilting 103) stood half tilted - the
//    turned animation has it level, and the two were averaged - and jumped 0.33 m, Guybrush with it, after each tilt;
//  - the hair and the feathers in the wind (episode.lua: 10000) lay still in every talk and cutscene, whose own
//    animations have them too;
//  - Guybrush slid past D'Oro: a trigger's chore (trigger.lua: -999), here his surprise, covered his walk.
// The scripts' -999 and the glances' -597 (look.lua) stand between the engine's own numbers, which are not known here:
// -999 looks like one above the walk animator's idle, so it goes there, under the walk; -597 over the walk, under the
// chores. TOMI_NO_SCRIPT_PRIORITY=1: as before.
void Controller::script_priority(int p) {
    static const bool off = getenv("TOMI_NO_SCRIPT_PRIORITY") != nullptr;
    priority = p;
    if (off) return;
    const bool low = p <= -600;
    if (low) anim_rank = -6;
    mix_priority = low ? p + 999 : p;
}

Controller *World::play_idle(const std::string &file, Agent *a) {
    const std::string key = lower(file);
    const bool anm = key.size() > 4 && key.compare(key.size() - 4, 4, ".anm") == 0;
    Controller *c = anm ? play_animation(key) : play_chore(key);
    if (!c) return nullptr;
    if (!anm) c->data = chore_data(key);   // (play_chore keeps none that only animates textures)
    c->looping = true;
    c->play_on(a);
    if (anm) c->agent = lower(a->name);
    auto it = std::find_if(controllers_.begin(), controllers_.end(), [&](const std::unique_ptr<Controller> &x) { return x.get() == c; });
    std::rotate(controllers_.begin(), it, it + 1);
    controller_moves++;
    return c;
}

std::vector<const void *> World::drop_finished(float dt) {
    std::vector<const void *> gone;
    static const bool keep = getenv("TOMI_KEEP_CONTROLLERS") != nullptr;
    if (keep) return gone;
    bool any = false;
    for (auto &c : controllers_) {
        if (c->playing || c->activated) { c->done_for = 0; continue; }
        c->done_for += dt;
        if (c->looked != Controller::kOver) c->done_for = std::min(c->done_for, 2.0f);   // (one very long frame: hold_ended has to see it first)
        any = any || c->done_for > 2.0f;
    }
    if (!any) return gone;
    std::lock_guard<std::mutex> lk(ctl_index_lock_);
    size_t w = 0;
    for (size_t i = 0; i < controllers_.size(); i++) {
        if (!controllers_[i]->playing && !controllers_[i]->activated && controllers_[i]->done_for > 2.0f) {
            gone.push_back(controllers_[i].get());
            controllers_[i].reset();
            continue;
        }
        if (w != i) controllers_[w] = std::move(controllers_[i]);
        w++;
    }
    controllers_.resize(w);
    controller_moves++;
    ctl_index_.clear();   // (places changed: found again as asked)
    return gone;
}

Controller *World::find_controller(int id) {
    static const bool search = getenv("TOMI_CTL_SEARCH") != nullptr;
    if (search) {
        for (auto &c : controllers_) if (c->id == id) return c.get();
        return nullptr;
    }
    std::lock_guard<std::mutex> lk(ctl_index_lock_);
    auto it = ctl_index_.find(id);
    if (it != ctl_index_.end() && it->second < controllers_.size() && controllers_[it->second]->id == id)
        return controllers_[it->second].get();
    for (size_t i = 0; i < controllers_.size(); i++)   // (new, or moved: found once, then kept)
        if (controllers_[i]->id == id) { ctl_index_[id] = i; return controllers_[i].get(); }
    return nullptr;
}

Controller *World::find_controller(const std::string &name) {
    std::string n = lower(name);
    Controller *best = nullptr;
    for (auto &c : controllers_) {
        std::string base = c->chore.substr(0, c->chore.rfind('.'));
        if ((c->chore == n || base == n) && c->playing) best = c.get();
    }
    // agents' idle chores play as controllers too (the real game finds them by name)
    if (!best)
        for (auto &kv : idle_controllers) {
            Controller *c = kv.second.get();
            if (!c || !c->playing) continue;
            std::string base = c->chore.substr(0, c->chore.rfind('.'));
            if (c->chore == n || base == n) return c;
        }
    return best;
}

Controller *World::play_silent(const std::string &name) {
    auto c = std::make_unique<Controller>();
    c->id = next_controller_++;
    c->chore = lower(name);
    c->length = 0;
    c->playing = false;            // no audio yet: done at once (approximate)
    controllers_.push_back(std::move(c));
    controller_moves++;
    return controllers_.back().get();
}

Controller *World::play_sound(const std::string &name, float length) {
    auto c = std::make_unique<Controller>();
    c->id = next_controller_++;
    c->chore = lower(name);
    c->length = length;
    controllers_.push_back(std::move(c));
    controller_moves++;
    return controllers_.back().get();
}

void Controller::play_on(Agent *a) {
    owner = a;
    on = a ? lower(a->name) : std::string();
}

// PlaybackController::FadeTo 0x336d04: with a time and a change, a fade from `from`; otherwise
// the contribution is set at once (and the controller paused if asked)
void Controller::fade_to(float t, float from, float to, bool pause_at_end, int style) {
    if (from != to && t > 0) {
        fade.on = true;
        fade.from = from;
        fade.to = to;
        fade.time = t;
        fade.elapsed = 0;
        fade.style = style;
        fade.pause = pause_at_end;
        contribution = from;
        return;
    }
    contribution = to;
    fade.on = false;
    if (pause_at_end) paused = true;
}

void advance_walkers(World &w, const std::vector<std::unique_ptr<Scene>> &scenes, float dt);
void apply_idles(World &w, float dt);

void apply_chore(World &w, const Controller &c);
void set_size(World &w, Agent *a, const Vec3 &size);
void chore_activation(World &w, Controller &c, bool on);
void update_navcams(World &w, const std::vector<std::unique_ptr<Scene>> &scenes, float dt);

void World::advance(float dt) {
    updates++;
    blocked_poses.clear();
    script_moved.clear();
    { ProfileScope p("walkers"); advance_walkers(*this, scenes_, dt); }
    for (auto &s : scenes_) {
        if (s->fresh > 0) s->fresh--;
        s->chore_cameras.clear();   // the playing chores name them again
        // "Scene Render Priority" (module_scene.prop 0; ui_inventory 20, ui_menu 70): the scene's
        // priority (Scene::GetPriority +0x100) - draw order and picking (higher wins)
        static const uint64_t kPriority = crc64("Scene Render Priority");
        if (s->scene_agent && s->scene_agent->props)
            if (const PropertySet::Key *k = s->scene_agent->props->find(kPriority, props_))
                s->priority = (int)k->value.i;
    }
    // agents' idle chores' keyed properties first: the playing chores (and the chores nested in
    // them, e.g. the opening's fx_lightning_flash) write over them
    idle_clock += dt;
    // the cameras back to their own view: a chore's keyed "Field of View" holds only while it plays
    // (env_shipguybrushdeck_enter_1_e1_35 keys the finale's cam_cutsceneChore 38 deg at 6.8 s of
    // 19.8; the real game shows its own 30 deg afterwards, the port had kept 38 - a wider shot).
    // TOMI_CAMERA_KEEP_KEYED=1: the keyed values stay, as before.
    static const bool keep_keyed = getenv("TOMI_CAMERA_KEEP_KEYED") != nullptr;
    if (!keep_keyed)
        for (auto &s : scenes_)
            for (auto &ap : s->agents)
                if (Camera *cam = ap->camera.get()) {
                    cam->fov = cam->base_fov;
                    cam->near_clip = cam->base_near;
                    cam->far_clip = cam->base_far;
                }
    { ProfileScope p("idles"); apply_idles(*this, dt); }
    for (auto &c : controllers_) {
        if (!c->playing || c->paused) continue;
        if (c->data && !c->activated) chore_activation(*this, *c, true);
        if (c->fade.on) {   // PlaybackController::Advance 0x3376b4
            Controller::Fade &f = c->fade;
            f.elapsed += dt;
            float u = f.time > 0 ? f.elapsed / f.time : 1;
            if (u > 1) u = 1;
            if (f.style == 1) u = 0.5f * (u + 3 * u * u - 2 * u * u * u);   // CatmullRomCurve (0,0,1,1)
            float v = f.from + (f.to - f.from) * u;
            c->contribution = v < 0 ? 0 : v > 1 ? 1 : v;
            if (f.elapsed >= f.time) {
                c->contribution = f.to < 0 ? 0 : f.to > 1 ? 1 : f.to;
                f.on = false;
                if (f.stop) { c->playing = false; continue; }   // FadeOut: then stopped
                if (f.pause) c->paused = true;
            }
        }
        c->time += dt * c->speed;
        if (c->time >= c->length) {
            if (c->looping && c->length > 0) c->time -= c->length * (int)(c->time / c->length);
            else { c->time = c->length; c->playing = false; }
        }
        { ProfileScope p("chore apply"); apply_chore(*this, *c); }   // also on the frame it ends: the final pose stays
    }
    // stopped or ended (after the final pose): PlaybackActivated with the active flag clear
    for (auto &c : controllers_)
        if (c->activated && !c->playing) chore_activation(*this, *c, false);
    // ended chores' held node values (Agent::node_held), over what scripts set meanwhile
    for (auto &s : scenes_)
        for (auto &ap : s->agents)
            if (ap->node_held) ap->local = ap->node_held_local;
    // "Runtime: Visible" is hooked to Agent::SetVisibile (Agent::SetupAgent 0x31cdcc): whatever
    // writes the key shows or hides the agent. Some of the port's writes do not go through
    // set_agent_hidden (the real game: MonkeyA, hidden by the opening at 93.42 s, is shown again
    // when it ends; the port had the key back at true but the agent still hidden).
    // TOMI_NO_VIS_SYNC=1: off.
    static const bool no_vis_sync = getenv("TOMI_NO_VIS_SYNC") != nullptr;
    if (!no_vis_sync) {
        static const uint64_t kRuntimeVisible = crc64("Runtime: Visible");
        for (auto &s : scenes_)
            for (auto &ap : s->agents) {
                Agent *a = ap.get();
                if (!a->props || a == s->scene_agent) continue;
                if (!a->vis_mark.same(a->props, props_)) a->vis_key = a->props->find(kRuntimeVisible, props_);
                const PropertySet::Key *rv = a->vis_key;
                if (!rv || (rv->value.kind != MetaValue::Bool && rv->value.kind != MetaValue::Int)) continue;
                bool hide = rv->value.i == 0;
                if (hide != a->hidden) set_agent_hidden(a, hide);
            }
    }
    // a thing put away (hidden) gets its own size back: shrunk to nothing by the animation that put it into
    // Guybrush's coat (chore_play.cpp, Agent::sized), it may next be shown by one that says nothing of its size
    for (auto &s : scenes_)
        for (auto &ap : s->agents)
            if (ap->sized && ap->hidden && ap->sized_at != updates) {
                ap->sized = false;
                set_size(*this, ap.get(), ap->own_size);
            }
    { ProfileScope p("navcams"); update_navcams(*this, scenes_, dt); }
}

Agent *World::create_agent(Scene *s, const std::string &name, PropertySet *props) {
    if (!s || find_agent(name)) return nullptr;
    auto a = std::make_unique<Agent>();
    a->name = name;
    a->scene = s;
    a->made = ++agents_made_;
    bool made = false;
    a->props = props_.create("\"" + s->name + ":" + name + "\" Runtime Properties", &made);
    const std::vector<std::string> had = a->props->parents;
    a->props->parents.clear();
    if (props) a->props->parents.push_back(props->name);
    // (a new set, or one of an earlier visit with the same parents: no other set's answers change)
    props_.parents_given(a->props, made, had == static_cast<const std::vector<std::string> &>(a->props->parents));
    Agent *raw = a.get();
    agents_[crc64(name)] = raw;
    new_agents_.push_back(raw);
    ++agent_gen_;   // (prepared chore plans name agents: made again)
    s->agents.push_back(std::move(a));
    return raw;
}

Scene *World::bottom_scene() { return scenes_.empty() ? nullptr : scenes_.front().get(); }

Controller *World::play_animation(const std::string &anm) {
    std::string key = lower(anm);
    auto it = chore_lengths_.find(key);
    float len = 0;
    if (it != chore_lengths_.end()) {
        len = it->second;
    } else {
        // The whole animation (meta_anim.cpp; ~0.04 ms on the PC): mLength from its members,
        // the values (keys) for the animation system to come. The header alone if that fails.
        std::vector<uint8_t> buf;
        if (res_.load(key, buf)) {
            MetaReader r;
            MetaValue v;
            if (!r.parse(buf.data(), buf.size(), "Animation", v)) {
                plat_log(PLAT_LOG_WARN, "animation %s: %s", key.c_str(), r.error().c_str());
                v = MetaValue();
                r.parse_head(buf.data(), buf.size(), "Animation", v);
            }
            if (const MetaValue *l = v.member("mLength")) len = (float)l->f;
        } else {
            plat_log(PLAT_LOG_WARN, "animation %s not found", key.c_str());
        }
        chore_lengths_[key] = len;
    }
    auto c = std::make_unique<Controller>();
    c->id = next_controller_++;
    c->chore = key;
    c->length = len;
    controllers_.push_back(std::move(c));
    controller_moves++;
    return controllers_.back().get();
}

// TOMI_PICTURES_STAY=1: what a chore did to an agent's pictures stays when the agent goes, as before
static bool pictures_stay() {
    static const bool v = getenv("TOMI_PICTURES_STAY") != nullptr;
    return v;
}

void World::reset() {
    while (!scenes_.empty()) close(scenes_.back().get());
    if (!pictures_stay()) for (auto &kv : tex_xforms) kv.second = TexXform();
    // The floors are read again, as the original does (it flushes everything it has read): the scripts switch pieces of them off
    // around what lies or stands there, and count on them being on in a game that starts or is loaded. Around the merfolk
    // display of chapter 2's jungle, broken in one game, Guybrush could not walk in an earlier game loaded after it.
    // TOMI_FLOOR_PIECES_STAY=1: as before
    static const bool floors_stay = getenv("TOMI_FLOOR_PIECES_STAY") != nullptr;
    if (!floors_stay) walkboxes_.clear();
    controllers_.clear();
    controller_moves++;
    idle_controllers.clear();
    retired_idles.clear();
    ended_idles.clear();
    held_agents.clear();
    new_agents_.clear();
    open_scene_.clear();
    open_script_.clear();
    add_.clear();
    remove_.clear();
}

void World::request_open(const std::string &scene, const std::string &script) {
    open_scene_ = scene;
    open_script_ = script;
}

// Scene::AddScene 0x324df4: once per scene name
void World::request_add(const std::string &scene, const std::string &script) {
    for (auto &a : add_) if (lower(a.first) == lower(scene)) return;
    add_.push_back({scene, script});
}

void World::request_remove(const std::string &scene) { remove_.push_back(scene); }

Scene *World::find_scene(const std::string &name) {
    std::string n = lower(name);
    for (auto &s : scenes_) if (s->name == n) return s.get();
    return nullptr;
}

const std::string &Scene::name_lower() const {
    if (name_lower_.empty()) name_lower_ = lower(name);
    return name_lower_;
}

Agent *World::find_agent(uint64_t crc) {
    auto it = agents_.find(crc);
    return it == agents_.end() ? nullptr : it->second;
}
Agent *World::find_agent(const std::string &name) { return find_agent(crc64(name)); }

Agent *World::create_agent(Scene *s, const MetaValue &info) {
    const MetaValue *nm = info.member("mAgentName");
    if (!nm) return nullptr;
    return create_agent_info(s, nm->s, info.member("mAgentSceneProps"), "");
}

// A scene file, parsed. The agents by name: they were looked for one by one through the whole list, each name made lower case for
// each comparison - three quarters of the dock's opening on arrival (90 of 122 million instructions).
std::shared_ptr<const World::SceneFile> World::scene_file(const std::string &file, bool keep) {
    std::string name = lower(file);
    auto it = scene_files_.find(name);
    if (it != scene_files_.end()) return it->second;
    std::vector<uint8_t> buf;
    MetaReader r;
    auto f = std::make_shared<SceneFile>();
    if (!res_.load(name, buf)) {
        plat_log(PLAT_LOG_WARN, "Scene \"%s\" not found", name.c_str());
        f = nullptr;
    } else if (!r.parse(buf.data(), buf.size(), "Scene", f->v)) {
        plat_log(PLAT_LOG_ERROR, "Scene \"%s\": %s", name.c_str(), r.error().c_str());
        f = nullptr;
    }
    if (f && (f->agents = f->v.member("mAgentList")))
        for (const auto &info : f->agents->items)
            if (const MetaValue *nm = info.member("mAgentName")) {
                const std::string n = lower(nm->s);
                f->first.emplace(n, &info);
                f->last[n] = &info;
            }
    if (keep) scene_files_[name] = f;
    return f;
}

// An agent's new property sets change no answer remembered so far: no set inherits from them. Nor do those still there from the
// scene's last visit. Every remembered answer of every set went, though, three times for each agent, and the frame after a scene's
// opening looked everything up again: 20 of the 30 million instructions with which the map opened (0.3 s on the Vita).
// TOMI_OPEN_FLUSH_ALL=1: as before.
static bool open_flush_all() {
    static const bool v = getenv("TOMI_OPEN_FLUSH_ALL") != nullptr;
    return v;
}

// The property set of the AgentInfo `agent` in the referenced scene `scene` (named as an open
// scene's would be), with the same agent of that scene's own references as its parent:
// Scene::AgentInfo::DeepReferenceFixUp (iPad 0x322d78) records, for each referenced scene in
// order, the scene the agent is found in (the last one wins), and BuildDeepReferenceAgentParents
// (0x322f64) adds those sets as parents down the chain. "" when the scene has no such agent.
std::string World::ref_agent_props(const std::string &scene, const std::string &agent) {
    const std::shared_ptr<const SceneFile> d = scene_file(scene, true);
    if (!d) return "";
    auto it = d->last.find(lower(agent));
    if (it == d->last.end()) return "";
    const MetaValue *info = it->second;
    std::string key = lower(scene) + "/" + agent + ".sceneprops";
    if (ref_props_built_[lower(key)]) return key;
    ref_props_built_[lower(key)] = true;              // before going deeper: no loops
    bool made = false;
    PropertySet *ps = props_.create(key, &made);
    if (open_flush_all()) made = false;
    ps->origin = PropertySet::Scene;
    if (const MetaValue *sp = info->member("mAgentSceneProps")) ps->assign(*sp, !made);
    std::string deeper;
    if (const MetaValue *refs = d->v.member("mReferencedScenes"))
        for (const auto &r : refs->items) {
            std::string p = ref_agent_props(r.s, agent);
            if (!p.empty()) deeper = p;
        }
    if (!deeper.empty()) ps->parents.push_back(deeper);
    if (made) props_.parents_given(ps, true);
    else PropertySet::structure_changed();
    return key;
}

Agent *World::create_agent_info(Scene *s, const std::string &agent_name, const MetaValue *sp,
                                const std::string &ref_parent) {
    if (Agent *old = find_agent(agent_name)) {
        plat_log(PLAT_LOG_WARN, "WARNING! Agent '%s' was created in Scene '%s' already", agent_name.c_str(),
                 old->scene ? old->scene->name.c_str() : "?");
        return old;
    }
    auto a = std::make_unique<Agent>();
    a->name = agent_name;
    a->scene = s;
    a->made = ++agents_made_;
    // the AgentInfo's own set (embedded in the scene file), then the run-time set on top of it
    // Scene::GetRuntimePropertiesName (0x322528): "\"<scene>:<agent>\" Runtime Properties"
    const std::string own = "\"" + s->name + ":" + a->name + "\" Runtime Properties";
    bool made = false;
    a->scene_props = props_.create(s->name + "/" + a->name + ".sceneprops", &made, open_flush_all() ? std::string() : own);
    // (there from the last visit, as the file gave it: the parents compared, nobody wrote to it since)
    std::vector<std::string> parents;
    if (const MetaValue *pl = sp ? sp->member("mParentList") : nullptr)
        for (const auto &h : pl->items) parents.push_back(lower(h.s));
    if (!ref_parent.empty()) parents.push_back(ref_parent);
    const bool kept = !made && !open_flush_all() && a->scene_props->origin == PropertySet::Scene && !a->scene_props->dirty &&
                      parents == static_cast<const std::vector<std::string> &>(a->scene_props->parents);
    if (open_flush_all()) made = false;
    if (!kept) {
        a->scene_props->origin = PropertySet::Scene;
        if (sp) a->scene_props->assign(*sp, !made);
        // the same agent in a referenced scene: its set after the AgentInfo's own parents
        // (BuildDeepReferenceAgentParents: PropertySet::AddParent)
        if (!ref_parent.empty()) a->scene_props->parents.push_back(ref_parent);
        if (made) props_.parents_given(a->scene_props, true);
        else PropertySet::structure_changed();
    }
    bool made_own = false;
    a->props = props_.create(own, &made_own);
    const std::vector<std::string> had = a->props->parents;
    a->props->parents = {a->scene_props->name};
    if (open_flush_all()) PropertySet::structure_changed();
    else if (made && !made_own && props_.inherited(a->props->name)) props_.bump();   // (its parent is new, and it has heirs of its own)
    else props_.parents_given(a->props, made || made_own, had == static_cast<const std::vector<std::string> &>(a->props->parents));
    Agent *raw = a.get();
    init_transform(raw);
    agents_[crc64(raw->name)] = raw;
    new_agents_.push_back(raw);
    ++agent_gen_;   // (prepared chore plans name agents: made again)
    s->agents.push_back(std::move(a));
    return raw;
}

// The engine's part of Agent::SetupNewAgents: attachments from the scene ("Scene: Attached",
// "Scene: Attach Agent"; the start transform is relative to that parent) and the module objects
// (Camera::OnSetupAgent: agents under module_camera.prop get a camera; "Camera Push" puts it on
// top of its scene's camera list).
static bool scene_start_visible_old() {
    static const bool old = getenv("TOMI_SCENE_START_VISIBLE") != nullptr;
    return old;
}

void World::setup_agents(const std::vector<Agent *> &agents) {
    // Agent::InitializeRuntimeProperties (iPad 0x31c384): when no "Runtime: Visible" exists, the
    // agent's run-time set gets one from "Scene: Start Visibility" (default true); Agent::SetupAgent
    // (0x31cdcc) hooks that key to Agent::SetVisibile (0x31c078) and calls the hook once, so the
    // agent starts hidden when it is false.
    for (Agent *a : agents) {
        if (!a->props) continue;
        const uint64_t runtime = crc64("Runtime: Visible");
        const PropertySet::Key *rv = a->props->find(runtime, props_);
        bool visible = true;
        if (rv) {
            visible = rv->value.i != 0;
        } else {
            if (const PropertySet::Key *sv = a->props->find(crc64("Scene: Start Visibility"), props_)) visible = sv->value.i != 0;
            MetaValue b;
            b.kind = MetaValue::Bool;
            b.type = "bool";
            b.i = visible;
            a->props->set(runtime, b);
        }
        if (!a->scene || a != a->scene->scene_agent) {
            a->hidden = !visible;
        } else if (!visible && !scene_start_visible_old()) {
            // a scene agent that starts invisible hides its scene (Agent::SetVisibile on the scene's
            // agent, as SceneHide): ui_chapterscreen.scene, added at the beach's start, stays hidden
            // until the Nipperkin dialog shows it - the port drew the chapter card over the whole
            // welcome cut-scene. TOMI_SCENE_START_VISIBLE=1: as before
            a->hidden = true;
            a->scene->hidden = true;
        }
    }
    // WalkAnimator::OnSetupAgent (iPad 0x2754ac): agents under module_walk_animator.prop get a walk
    // animator, whose SetAgent (0x274a40) applies "Shadow Properties" (SetShadow 0x271920: agent
    // "<name>_shadow" from that set, at its "Shadow Offset", attached to the agent) and "Eye Look-At
    // Properties" (SetEyeLookAt 0x271e54: "obj_lookAt<name>" at the agent's "Eye Look-At
    // Position", attached to it), each made only when no agent of that name exists. The PC oracle
    // lists them in the scene's agents (SceneGetAgents). Not yet: the rest of the walk animator,
    // and the bool SetShadow copies from the agent's run-time set to the shadow's.
    for (Agent *a : agents) {
        if (!a->scene || !a->props->has_parent("module_walk_animator.prop", props_)) continue;
        auto vec = [&](PropertySet *ps, const char *key) {
            Vec3 v{0, 0, 0};
            if (const PropertySet::Key *k = ps ? ps->find(crc64(key), props_) : nullptr)
                if (k->value.items.size() >= 3)
                    v = {(float)k->value.items[0].f, (float)k->value.items[1].f, (float)k->value.items[2].f};
            return v;
        };
        auto child = [&](const char *key, const std::string &name, bool offset_from_set) {
            const PropertySet::Key *k = a->props->find(crc64(key), props_);
            if (!k || k->value.kind != MetaValue::Handle || k->value.s.empty() || find_agent(name)) return;
            PropertySet *set = props_.get(k->value.s);
            if (!set) return;
            Vec3 pos = offset_from_set ? vec(set, "Shadow Offset") : vec(a->props, "Eye Look-At Position");
            if (Agent *c = create_agent(a->scene, name, set)) {
                c->local.trans = pos;
                attach(c, a, false);
                // the shadow follows its character's visibility (WalkAnimator::SetHidden): a
                // character that starts hidden (GuybrushCredits, LeChuck on the deck) hides it
                if (offset_from_set && a->hidden) set_agent_hidden(c, true);
            }
        };
        // in SetAgent's order: the eye look-at first, then the shadow
        child("Eye Look-At Properties", "obj_lookAt" + a->name, false);
        child("Shadow Properties", a->name + "_shadow", true);
    }
    for (Agent *a : agents) {
        const PropertySet::Key *att = a->props->find(crc64("Scene: Attached"), props_);
        const PropertySet::Key *to = a->props->find(crc64("Scene: Attach Agent"), props_);
        if (att && att->value.i && to && !to->value.s.empty())
            if (Agent *p = find_agent(to->value.s)) {
                attach(a, p, false);
                const PropertySet::Key *node = a->props->find(crc64("Scene: Attach Node"), props_);
                if (node && node->value.kind == MetaValue::Sym) a->attach_node = (uint64_t)node->value.i;
            }
    }
    for (Agent *a : agents) {
        if (!a->props->has_parent("module_camera.prop", props_)) continue;
        a->camera = std::make_unique<Camera>();
        a->camera->agent = a;
        auto num = [&](const char *key, float &out) {
            if (const PropertySet::Key *k = a->props->find(crc64(key), props_))
                if (k->value.kind == MetaValue::Float) out = (float)k->value.f;
        };
        num("Field of View", a->camera->fov);
        num("Clip Plane - Near", a->camera->near_clip);
        num("Clip Plane - Far", a->camera->far_clip);
        a->camera->base_fov = a->camera->fov;
        a->camera->base_near = a->camera->near_clip;
        a->camera->base_far = a->camera->far_clip;
        const PropertySet::Key *push = a->props->find(crc64("Camera Push"), props_);
        if (push && push->value.i && a->scene) a->scene->cameras.insert(a->scene->cameras.begin(), a->camera.get());
        setup_navcam(a);
    }
}

void World::init_transform(Agent *a) {
    if (const PropertySet::Key *k = a->props->find(crc64("Scene: Start Position"), props_))
        if (k->value.items.size() >= 3)
            a->local.trans = {(float)k->value.items[0].f, (float)k->value.items[1].f, (float)k->value.items[2].f};
    if (const PropertySet::Key *k = a->props->find(crc64("Scene: Start Quaterion"), props_))
        if (k->value.items.size() >= 4)
            a->local.rot = {(float)k->value.items[0].f, (float)k->value.items[1].f, (float)k->value.items[2].f,
                            (float)k->value.items[3].f};
}

Scene *World::open(const std::string &file) {
    std::string name = lower(file);
    if (Scene *s = find_scene(name)) return s;
    const std::shared_ptr<const SceneFile> data = scene_file(name, name.compare(0, 3, "ui_") == 0);
    if (!data) return nullptr;
    auto sc = std::make_unique<Scene>();
    sc->name = name;
    const MetaValue *own = data->v.member("mName");
    sc->own_name = own ? own->s : name;
    Scene *s = sc.get();
    scenes_.push_back(std::move(sc));
    ++agent_gen_;
    s->number = ++opened;
    // Scene::Initialize (iPad 0x32769c): the scene's own agent first; then CreateReferencedAgents
    // (0x327028): every AgentInfo of each referenced scene, in that scene's order - this scene's
    // AgentInfo of the same name if there is one, else a new empty one - created with the
    // referenced set as parent (no transient test there); then the scene's other agents that are
    // not transient and not taken by a reference.
    const MetaValue *list = data->agents;
    auto local_info = [&](const std::string &agent) -> const MetaValue * {
        auto it = data->first.find(lower(agent));
        return it == data->first.end() ? nullptr : it->second;
    };
    if (const MetaValue *info = local_info(name)) s->scene_agent = create_agent(s, *info);
    std::map<std::string, bool> by_ref;
    if (const MetaValue *refs = data->v.member("mReferencedScenes"))
        for (const auto &r : refs->items) {
            const std::shared_ptr<const SceneFile> rd = scene_file(r.s, true);
            const MetaValue *rl = rd ? rd->agents : nullptr;
            if (!rl) continue;
            for (const auto &ri : rl->items) {
                const MetaValue *rn = ri.member("mAgentName");
                if (!rn) continue;
                const MetaValue *mine = local_info(rn->s);
                by_ref[lower(rn->s)] = true;
                create_agent_info(s, mine ? mine->member("mAgentName")->s : rn->s,
                                  mine ? mine->member("mAgentSceneProps") : nullptr, ref_agent_props(r.s, rn->s));
            }
        }
    if (list)
        for (const auto &info : list->items) {
            const MetaValue *nm = info.member("mAgentName");
            if (!nm || lower(nm->s) == name || by_ref.count(lower(nm->s))) continue;
            PropertySet tmp;
            if (const MetaValue *sp = info.member("mAgentSceneProps")) tmp.assign(*sp, open_flush_all());   // (only looked at here)
            if (key_bool(&tmp, kTransientKey, props_)) continue;
            create_agent(s, info);
        }
    // The scene keeps its agents in the order of its AgentInfo list - the file's order, AgentInfos
    // made for referenced agents after them (SceneGetAgents 0x698d10 on PC walks that list; the
    // oracle shows the file's order) - not in the order they were created above.
    if (list) {
        std::map<std::string, size_t> pos;
        for (const auto &info : list->items)
            if (const MetaValue *nm = info.member("mAgentName")) pos.emplace(lower(nm->s), pos.size());
        std::vector<std::pair<size_t, std::unique_ptr<Agent>>> placed;
        for (auto &a : s->agents) {
            auto it = pos.find(lower(a->name));
            placed.push_back({it == pos.end() ? pos.size() : it->second, std::move(a)});
        }
        std::stable_sort(placed.begin(), placed.end(), [](const auto &x, const auto &y) { return x.first < y.first; });
        for (size_t i = 0; i < placed.size(); i++) s->agents[i] = std::move(placed[i].second);
    }
    if (s->scene_agent)
        if (const PropertySet::Key *k = s->scene_agent->props->find(crc64("Walk Boxes"), props_))
            if (k->value.kind == MetaValue::Handle) s->walkboxes = k->value.s;
    plat_log(PLAT_LOG_INFO, "scene %s opened: %zu agents", name.c_str(), s->agents.size());
    return s;
}

void World::close(Scene *s) {
    // nodes of other scenes attached to these agents come loose; cameras leave every stack
    for (auto &a : s->agents) {
        while (!a->children.empty()) attach(a->children.back(), nullptr, true);
        if (a->parent) attach(a.get(), nullptr, false);
        if (a->camera)
            for (auto &other : scenes_) {
                auto &c = other->cameras;
                c.erase(std::remove(c.begin(), c.end(), a->camera.get()), c.end());
            }
    }
    for (auto &a : s->agents) agents_.erase(crc64(a->name));
    // What chores have moved, faded or put in place of others on their pictures goes with them: by the end of chapter 2 the
    // ship has its night pictures, and it had them on every other deck from then on - in a new game, in an older one loaded.
    // (The entries stay, as they are when nothing was changed: plans point to them.)
    if (!pictures_stay())
        for (auto &a : s->agents) {
            const std::string of = lower(a->name) + "|";
            for (auto it = tex_xforms.lower_bound(of); it != tex_xforms.end() && it->first.compare(0, of.size(), of) == 0; ++it) it->second = TexXform();
        }
    // controllers that stand for these agents ("default" -> owner) lose them, and their idle
    // controllers retire (scripts may still hold them): the beach's stayed pointed at its deleted
    // agents, and an idle's texture keys read a gone agent's name - the Vita and its emulator
    // crashed at the dock (2026-12-17, std::length_error in apply_chore_props)
    {
        std::set<const Agent *> gone;
        for (auto &a : s->agents) {
            gone.insert(a.get());
            // (made in this very update and not set up yet - chapter 2's sea map, leaving by ship: the list was gone through
            // after the location had changed, and the game crashed)
            new_agents_.erase(std::remove(new_agents_.begin(), new_agents_.end(), a.get()), new_agents_.end());
            for (const auto &i : a->side) if (Controller *c = i.controller ? find_controller(i.controller) : nullptr) c->playing = false;
        }
        for (auto &c : controllers_) if (c->owner && gone.count(c->owner)) c->play_on(nullptr);
        for (auto &c : retired_idles) if (c->owner && gone.count(c->owner)) c->owner = nullptr;
        for (auto it = idle_controllers.begin(); it != idle_controllers.end();) {
            if (!gone.count(it->first)) { ++it; continue; }
            if (it->second) { it->second->owner = nullptr; it->second->playing = false; retired_idles.push_back(std::move(it->second)); }
            it = idle_controllers.erase(it);
        }
    }
    ++agent_gen_;
    for (size_t i = 0; i < scenes_.size(); i++)
        if (scenes_[i].get() == s) { scenes_.erase(scenes_.begin() + i); break; }
}

// Every agent is gone (a new location opens): what animated them ends too. A chore's agents are looked up by name
// here, so one that went on took hold of the new location's Guybrush: after De Singe's talk on the dock's balcony
// its looping background chore put him at the dock's place, far outside the jungle, and he could not walk any more
// (chapter 1 could not be finished). The hair in the wind (PlayAnimation, looping) piled up as well, one more for
// each location. In the original the agents a chore plays on are gone with their scene (PlaybackController::SetScene:
// a controller stops when its scene closes). Sounds go on. TOMI_KEEP_OLD_CHORES=1: as before.
void World::stop_old_chores() {
    static const bool keep = getenv("TOMI_KEEP_OLD_CHORES") != nullptr;
    if (keep) return;
    auto ends = [](const std::string &s, const char *e) {
        const size_t n = strlen(e);
        return s.size() >= n && s.compare(s.size() - n, n, e) == 0;
    };
    int n = 0;
    for (auto &c : controllers_) {
        if (!c->data && c->agent.empty() && !ends(c->chore, ".chore") && !ends(c->chore, ".anm")) continue;
        if (c->playing) n++;
        c->playing = false;
        c->looked = Controller::kOver;   // (it leaves nothing on the new location's agents: hold_ended)
        c->activated = false;      // (its attachments went with the agents)
        c->nested_on.clear();
        c->nested_prev.clear();
        c->play_on(nullptr);
    }
    if (n) plat_log(PLAT_LOG_INFO, "location change: %d chores and animations of the old location ended", n);
}

// A location change makes the Lua state anew (ScriptManager::Load: Shutdown, DeleteAllScriptObjectsAndThreads,
// PlaybackController::GarbageCollect), and in the original the sounds the scripts started go with it unless they
// drift (ControllerDrift, flag 0x40000: Sound_PlayMusic and the ambience set it, the music finds its controller
// again by name, ControllerFind("Music")). The real game, tests/oracle/junglesound.txt: looping copies of a sound
// with time sync off, music, ambience or nothing were gone one location later, those with ControllerDrift still
// played two later. Here they went on: each jungle screen's direction sounds (FlotsamJungleDay_JungleSFX:
// monkeys, boar, bees, bats; looping, at the volume of the moment Guybrush left) piled up, one more of each per
// screen, and still played at the dock (2026-12-23: endless monkey noises). TOMI_KEEP_OLD_SOUNDS=1: as before.
void World::end_script_sounds() {
    static const bool keep = getenv("TOMI_KEEP_OLD_SOUNDS") != nullptr;
    if (keep) return;
    int ended = 0, drift = 0;
    for (auto &c : controllers_) {
        if (!c->script_sound || !c->playing) continue;
        if (c->sound_flags & 0x40000) { drift++; continue; }
        c->playing = false;
        ended++;
    }
    if (ended || drift)
        plat_log(PLAT_LOG_INFO, "location change: %d sounds the scripts started ended, %d drift on", ended, drift);
}

void World::update(ScriptManager &sm) {
    if (!open_scene_.empty()) {
        std::string scene = open_scene_, script = open_script_;
        open_scene_.clear();
        open_script_.clear();
        // Scene::ShutdownAll (iPad 0x327c24): DialogManager::DeleteAll first - a dialog running
        // when the location changes ends (oracle endscenemid.txt: DialogIsRunning false 5 s after
        // Game_EndScene('Dock') mid-opening; the port kept its lines over the dock)
        dialog_system(sm).delete_all(sm);
        while (!scenes_.empty()) {
            sm.forget_scene(scenes_.back().get());
            close(scenes_.back().get());
        }
        stop_old_chores();
        if (Scene *s = open(scene)) {
            s->fresh = 6;   // (Scene::fresh)
            std::vector<Agent *> fresh = take_new_agents();
            setup_agents(fresh);
            sm.setup_new_agents(fresh);
            sm.process_property_callbacks();   // Agent::SetupNewAgents ends with UpdatePropertyChanges
            if (!script.empty()) sm.execute(script);
            sm.call_if_exists("EngineOnSceneOpenFinished", s);
        }
    }
    auto adds = std::move(add_);
    add_.clear();
    for (auto &a : adds) {
        if (Scene *s = open(a.first)) {
            std::vector<Agent *> fresh = take_new_agents();
            setup_agents(fresh);
            sm.setup_new_agents(fresh);
            sm.process_property_callbacks();   // Agent::SetupNewAgents ends with UpdatePropertyChanges
            if (!a.second.empty()) sm.execute(a.second);
            sm.call_if_exists("EngineOnSceneAddFinished", s);
        }
    }
    auto rem = std::move(remove_);
    remove_.clear();
    for (auto &n : rem)
        if (Scene *s = find_scene(n)) { sm.forget_scene(s); close(s); }
}

}  // namespace tt
