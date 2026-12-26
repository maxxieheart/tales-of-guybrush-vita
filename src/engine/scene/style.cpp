#include "scene/style.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <unordered_map>
#include <cstdlib>
#include <vector>

#include "anim/mixer.h"
#include "anim/read_ahead.h"
#include "dialog/dialog.h"
#include "dialog/lipsync.h"
#include "meta/meta.h"
#include "platform.h"
#include "props/property_set.h"
#include "resource.h"
#include "scene/agent_pick.h"
#include "scene/world.h"
#include "script/script_manager.h"

namespace tt {

namespace {

const float kFade = 0.5f;   // seconds the old idle fades out / the new one in (prefs_auto_acting.prop "Style Idle Transition Time")

std::string prop_string(Agent &a, World &w, const char *name) {
    if (!a.props) return {};
    const PropertySet::Key *k = a.props->find(crc64(name), w.props());
    return k && (k->value.kind == MetaValue::Str || k->value.kind == MetaValue::Handle) ? k->value.s : std::string();
}

bool prop_bool(Agent &a, World &w, const char *name, bool d) {
    if (!a.props) return d;
    const PropertySet::Key *k = a.props->find(crc64(name), w.props());
    return k && (k->value.kind == MetaValue::Bool || k->value.kind == MetaValue::Int) ? k->value.i != 0 : d;
}

// the AnimOrChore's file: the chore, else the animation
std::string anim_or_chore(const MetaValue *aoc) {
    if (!aoc) return {};
    if (const MetaValue *c = aoc->member("mhChore"); c && !c->s.empty()) return c->s;
    if (const MetaValue *a = aoc->member("mhAnim"); a && !a->s.empty()) return a->s;
    return {};
}

// StyleGuide::FindPaletteClass(String): by mName or one of mAlternateNames, case ignored
const MetaValue *find_class(const MetaValue &guide, const std::string &name) {
    const MetaValue *classes = guide.member("mPaletteClassPtrs");
    if (!classes) return nullptr;
    std::string want = lower(name);
    for (const auto &c : classes->items) {
        if (const MetaValue *n = c.member("mName"); n && lower(n->s) == want) return &c;
        if (const MetaValue *alt = c.member("mAlternateNames"))
            for (const auto &x : alt->items) if (lower(x.s) == want) return &c;
    }
    return nullptr;
}

// ActingPaletteClass::GetDefaultActingPaletteGroup: the group named "Default", else the first
const MetaValue *default_group(const MetaValue &cls) {
    const MetaValue *groups = cls.member("mPaletteGroupPtrs");
    if (!groups || groups->items.empty()) return nullptr;
    for (const auto &g : groups->items)
        if (const MetaValue *n = g.member("mName"); n && lower(n->s) == "default") return &g;
    return &groups->items.front();
}

// "Style Idle" names a mood of the guide, or an animation to stand in itself ("bg_demo_elaineKeepAlive.chore"), or
// "User Idle 1" - "User Idle 5": then the agent's own property of that name says which. While the player chooses a
// line, a talk's waiting chore (bg_..._dialogIdle) asks both speakers for their keep-alive this way - the scenes give
// Nipperkin bg_flotsamTownBeach_nipperkinGazetteKeepAlive.chore (standing by the table), D'Oro, McGee, Winslow,
// Crimpdigit and DeSinge theirs, sk20_guybrush.prop Guybrush his. The port knew moods only: with no mood of that name
// the speakers fell back to what they do when nobody talks to them - Nipperkin sat down at his table at every choice
// and stood at every line. TOMI_NO_USER_IDLES=1: as before.
bool is_file(const std::string &lower_name) {
    const size_t dot = lower_name.rfind('.');
    return dot != std::string::npos && (lower_name.compare(dot, std::string::npos, ".chore") == 0 || lower_name.compare(dot, std::string::npos, ".anm") == 0);
}

void stop(World &w, int &id) {
    if (id)
        if (Controller *c = w.find_controller(id)) c->playing = false;
    id = 0;
}

void fade_out(World &w, int &id) {
    Controller *c = id ? w.find_controller(id) : nullptr;
    if (c && c->playing) {
        c->fade_to(kFade, c->contribution, 0, false, 0);
        c->fade.stop = true;
    }
    id = 0;
}

// Whether one of the chores that ended just now left the agent in a pose of its own, the whole body: Nipperkin's
// goodbye sits him down at his table (sk15_pirateb_tonipperkinnotepadtable.anm, at full weight to the end). The mood
// under it was not to be seen any more; coming back or fading out now it would show him standing up and sinking down.
bool left_in_a_pose(World &w, const std::vector<const Controller *> &ended, const std::string &agent) {
    static const uint64_t kRoot = crc64("root");
    std::vector<AnimLayer> layers;
    for (const Controller *c : ended) {
        const ChoreAnims *ca = load_chore_anims(w.resources(), c->chore);
        if (!ca) continue;
        layers.clear();
        chore_layers(w.resources(), *ca, agent, c->length, 1, 0, layers);
        for (const auto &l : layers) {
            bool body = !l.include;
            if (l.include) for (const auto &g : *l.include) if (g.first == "ag_root" && g.second > 0) body = true;
            if (l.clip && body && l.weight > 0.9f && l.clip->track(kRoot)) return true;
        }
    }
    return false;
}

}  // namespace

namespace {

// a parsed .style file (nullptr: cannot be read), from any thread
const MetaValue *style_guide(ResourceSystem &res, const std::string &name) {
    static std::map<std::string, std::unique_ptr<MetaValue>> &cache = *new std::map<std::string, std::unique_ptr<MetaValue>>;
    std::string key = lower(name);
    if (key.size() < 6 || key.compare(key.size() - 6, 6, ".style") != 0) key += ".style";
    return shared_cached(cache, key, [&] {
        std::vector<uint8_t> buf;
        MetaReader r;
        auto v = std::make_unique<MetaValue>();
        if (!res.load(key, buf) || !r.parse(buf.data(), buf.size(), "StyleGuide", *v)) {
            plat_log(PLAT_LOG_WARN, "style guide %s: cannot read", key.c_str());
            v = nullptr;
        }
        return v;
    });
}

// What the people here do is read ahead in the background when the place opens: the idles of all their moods, and of a talk with
// them what its first words play. Each was read and taken apart in the frame that needed it: at the first word with Winslow the Vita
// stood still for 0.37 s ("idle apply 259 ms": the mood "Proud"), then went on in steps of 70 - 160 ms for half a second,
// beside the background thread, which read the rest of the talk (play7, 116.3 s). It is little: a person's moods 13 - 16
// idles with as many animations and 0.4 MB, the first words 4 - 8 chores with 20 - 90 animations.
// TOMI_NO_PEOPLE_AHEAD=1, or no-preload.txt / TOMI_NO_PRELOAD (no read-ahead at all): as before.
bool people_ahead() {
    static const bool v = [] {
        if (getenv("TOMI_NO_PEOPLE_AHEAD") || getenv("TOMI_NO_PRELOAD") || read_ahead_inline()) return false;
        PlatFile *f = plat_file_open("no-preload.txt");
        if (f) plat_file_close(f);
        return f == nullptr;
    }();
    return v;
}

// (the background thread) every mood's idle and the way into it
void add_moods(ResourceSystem &res, const std::string &guide, std::vector<std::string> &files) {
    const MetaValue *sg = style_guide(res, guide), *classes = sg ? sg->member("mPaletteClassPtrs") : nullptr;
    if (!classes) return;
    for (const MetaValue &c : classes->items)
        if (const MetaValue *grp = default_group(c))
            for (const char *m : {"mIdle", "mTransitionIn"}) {
                const std::string f = lower(anim_or_chore(grp->member(m)));
                if (is_file(f) && std::find(files.begin(), files.end(), f) == files.end()) files.push_back(f);
            }
}

// (the background thread) these files, before the talks' waiting there
void read_first(ResourceSystem &res, const std::vector<std::string> &files) {
    std::vector<std::string> chores;
    for (const std::string &f : files) {
        if (f.compare(f.size() - 4, 4, ".anm") == 0) load_clip(res, f);
        else chores.push_back(f);
    }
    read_ahead_queue(res, "the people here", std::move(chores), true);
}

void read_talks_ahead(ResourceSystem &res, const std::string &scene, bool exact = false) {
    ResourceSystem *r = &res;
    read_ahead_job(res, [r, scene, exact] {
        for (const FirstWords &t : first_words(*r, scene, exact)) {
            std::vector<std::string> files = t.chores;
            // (some get their "Style Guide" only from the talk's own chores: Crimpdigit at the docks)
            if (r->exists(t.person + ".style")) add_moods(*r, t.person + ".style", files);
            plat_log(PLAT_LOG_DEBUG, "read ahead: the first words with %s, %zu chores, and %zu moods", t.person.c_str(), t.chores.size(), files.size() - t.chores.size());
            read_first(*r, files);
        }
    });
}

// What a place's own scripts start and what the place itself names, no dialog: the quarrel in the merfolk's hall in chapter 2
// (161 s long, 80 animations: 0.1 s on the PC in the frame that began it, 2 s on the Vita), the raft and the bait shop as the
// player comes near, Tetra at her book, the light as he steps into the hut. Their names are words in the text of the
// scripts and of the place (anim/read_ahead.h names_in_text). Few: chapter 2's city 22 and 39, chapter 1's Voodoo Lady
// 1 with 114 animations; most places one or two.
// And the idles that everybody and everything here has of its own, shown or not yet (the face of someone who comes later,
// the water around a buoy, the coals): `own_idles`.
void read_named_ahead(ResourceSystem &res, std::vector<ScriptManager::ScriptText> scripts, const std::string &scene, std::vector<std::string> own_idles) {
    if (!read_ahead_named()) return;
    ResourceSystem *r = &res;
    read_ahead_job(res, [r, scripts = std::move(scripts), scene, own_idles = std::move(own_idles)] {
        static std::map<std::string, std::vector<std::string>> named;   // by file (this thread's own: a script is read again with every place)
        std::vector<std::string> chores;
        auto take = [&](const std::string &file, const std::vector<uint8_t> *text) {
            auto it = named.find(file);
            if (it == named.end()) {
                it = named.emplace(file, std::vector<std::string>()).first;
                std::vector<uint8_t> own;
                if (!text && r->load(file, own)) text = &own;
                if (text) names_in_text(*r, *text, ".chore", it->second);
                if (text) names_in_text(*r, *text, ".dlg", it->second);
            }
            for (const std::string &n : it->second) {
                // (the place's own dialog, taken apart: the first click on something had to, 8 - 16 ms on the PC)
                if (n.compare(n.size() - 4, 4, ".dlg") == 0) load_dialog(*r, n);
                else if (std::find(chores.begin(), chores.end(), n) == chores.end()) chores.push_back(n);
            }
        };
        for (const auto &s : scripts) take(s.name, s.text);
        const std::string place = lower(scene);
        take(place, nullptr);
        if (place.size() > 6) take(place.substr(0, place.size() - 6) + ".prop", nullptr);   // (it names the place's own dialog)
        for (const std::string &n : own_idles) if (std::find(chores.begin(), chores.end(), n) == chores.end()) chores.push_back(n);
        if (chores.empty()) return;
        plat_log(PLAT_LOG_DEBUG, "read ahead: %zu scenes that %s and its scripts name", chores.size(), scene.c_str());
        read_ahead_queue(*r, "what the place names", std::move(chores), true);
    });
}

std::vector<std::string> own_idles(Scene &scene, World &w) {
    static const uint64_t kIdles[] = {crc64("Walk Animation - Idle"), crc64("Walk Animation - Idle Face"), crc64("Walk Animation - Eyes")};
    std::set<std::string> names;
    if (read_ahead_named())
        for (const auto &a : scene.agents)
            for (const uint64_t k : kIdles)
                if (const PropertySet::Key *v = a->props ? a->props->find(k, w.props()) : nullptr)
                    if (const std::string f = lower(anim_or_chore(&v->value)); f.size() > 6 && f.compare(f.size() - 6, 6, ".chore") == 0) names.insert(f);
    return std::vector<std::string>(names.begin(), names.end());
}

void read_moods_ahead(ResourceSystem &res, const std::string &guide, const std::string &mouths) {
    ResourceSystem *r = &res;
    read_ahead_job(res, [r, guide, mouths] {
        std::vector<std::string> files;
        add_moods(*r, guide, files);
        read_first(*r, files);
        warm_phoneme_table(*r, mouths);
    });
}

}  // namespace

void read_talks_of(ResourceSystem &res, const std::string &place) {
    if (people_ahead()) read_talks_ahead(res, place, true);
}

void style_files(ResourceSystem &res, const std::string &guide, const std::set<std::string> &moods, std::vector<std::string> &files) {
    const MetaValue *sg = style_guide(res, guide);
    if (!sg) return;
    for (const std::string &mood : moods)
        if (const MetaValue *cls = find_class(*sg, mood))
            if (const MetaValue *grp = default_group(*cls))
                for (const char *m : {"mIdle", "mTransitionIn"}) {
                    const std::string f = lower(anim_or_chore(grp->member(m)));
                    if (is_file(f) && std::find(files.begin(), files.end(), f) == files.end()) files.push_back(f);
                }
}

void StyleSystem::update(ScriptManager &sm, float dt) {
    World &w = sm.world();
    static const bool moods_only = getenv("TOMI_NO_USER_IDLES") != nullptr;
    const uint32_t now = people_ahead() ? g_anim_epoch.load(std::memory_order_relaxed) : 0;   // (0: nothing ahead)
    std::vector<const Controller *> ended;   // the chores that ended in this frame
    if (!moods_only)
        for (const auto &c : w.controllers())
            if (!c->playing && c->data && c->anim_rank == 0 && c->done_for <= dt && c->length > 0 && c->time >= c->length) ended.push_back(c.get());
    // Style::AddAnimatedValue / RemoveAnimation (0x26b35c / 0x26bde0) switch the agent's style idles
    // on while a playing animation carries style values for it (a chore keying its "Style Guide" /
    // "Style Idle"), besides the agent's own "Style Idles On"
    static const uint64_t kGuide = crc64("Style Guide"), kIdle = crc64("Style Idle");
    std::map<std::string, bool> animated;
    for (const auto &c : w.controllers())
        if (c->playing && c->data)
            for (const auto &t : c->data->props)
                if (t.key == kGuide || t.key == kIdle) animated[lower(t.agent)] = true;
    // the agents that have a "Style Guide" key at all, per scene - kept while no agent or scene came
    // or went, no property set's parents changed and each agent keeps its property set (whether a
    // set has a key is its structure; a value changes in place and is read below each frame). Every
    // agent's key looked up by name each frame before. TOMI_STYLE_EVERY_FRAME=1: as before.
    static std::unordered_map<const Scene *, AgentPick> having;
    static const bool every = getenv("TOMI_STYLE_EVERY_FRAME") != nullptr;
    for (const auto &scene : w.scenes()) {
        if (scene->hidden) continue;   // (the interface scenes' hundreds of agents: no styles)
        if (now)
            if (uint32_t &at = talks_ahead_[scene->name]; at != now) {
                at = now;
                read_named_ahead(sm.resources(), sm.scripts_read(), scene->name, own_idles(*scene, w));
                read_talks_ahead(sm.resources(), scene->name);   // (these come before them)
            }
        AgentPick &hv = having[scene.get()];
        hv.update(w, w.props(), *scene, every, [&](Agent *a) { return a->props->find(kGuide, w.props()) ? 1 : 0; });
        for (Agent *ap : hv.of[1]) {
            Agent &a = *ap;
            std::string g = prop_string(a, w, "Style Guide");
            if (g.empty()) continue;
            std::string agent = lower(a.name);
            State &st = agents_[agent];
            if (now && (st.ahead != now || st.ahead_guide != g)) {
                st.ahead = now;
                st.ahead_guide = g;
                read_moods_ahead(sm.resources(), g, prop_string(a, w, "Phoneme Table"));
            }
            std::string idle = prop_string(a, w, "Style Idle");
            bool on = prop_bool(a, w, "Style Idles On", false) || animated.count(agent);
            if (!on) idle.clear();
            if (!moods_only && lower(idle).compare(0, 10, "user idle ") == 0) idle = prop_string(a, w, idle.c_str());
            if (!ended.empty() && st.controller && left_in_a_pose(w, ended, agent)) {
                stop(w, st.controller);
                stop(w, st.transition);
                st.idle.clear();
                st.quiet = 0.15f;   // (a few frames: whether the talk goes on is known by then)
            }
            if (st.quiet > 0 && (st.quiet -= dt) > 0) continue;
            if (lower(g) == lower(st.guide) && lower(idle) == lower(st.idle)) continue;

            const MetaValue *sg = style_guide(sm.resources(), g);
            const MetaValue *cls = sg && !idle.empty() ? find_class(*sg, idle) : nullptr;
            const MetaValue *grp = cls ? default_group(*cls) : nullptr;
            std::string file = grp ? anim_or_chore(grp->member("mIdle")) : std::string();
            if (!cls && !moods_only && is_file(lower(idle))) file = idle;
            if (!idle.empty() && file.empty())
                plat_log(PLAT_LOG_DEBUG, "style %s: no idle for \"%s\" in %s", a.name.c_str(), idle.c_str(), g.c_str());
            st.guide = g;
            st.idle = idle;

            // the old idle out (and a transition that may still run), the new one in
            stop(w, st.fading);
            stop(w, st.transition);
            st.fading = st.controller;
            Controller *leaving = st.fading ? w.find_controller(st.fading) : nullptr;
            // The keep-alive comes in whole, under the mood that fades out over it: the two fading through each other
            // count half as much half-way (a group of equal rank counts as its strongest value), and what is under
            // them showed through - with the line's background chore gone, Nipperkin sitting at his table.
            const bool under = !moods_only && !cls && !file.empty() && leaving && leaving->playing;
            if (under) leaving->anim_rank = -4;
            fade_out(w, st.fading);
            st.fading = 0;
            st.controller = 0;
            if (file.empty()) continue;
            std::string tin = grp ? anim_or_chore(grp->member("mTransitionIn")) : std::string();
            if (!tin.empty()) {
                Controller *t = lower(tin).find(".anm") != std::string::npos ? w.play_animation(tin) : w.play_chore(tin);
                if (t) { t->agent = agent; if (!default_lost()) t->play_on(&a); st.transition = t->id; }
            }
            Controller *c = lower(file).find(".anm") != std::string::npos ? w.play_animation(file) : w.play_chore(file);
            if (!c) continue;
            c->agent = agent;
            if (!default_lost()) c->play_on(&a);   // (the pirates' moods are for "default": anim/mixer.h)
            c->looping = true;
            c->priority = 1000;   // its keyed properties (the mood's Phoneme Table) win over other chores'
            c->anim_rank = -1;    // its animation: under the chores the agent is in, over dialog background chores
            c->fade_to(under ? 0 : kFade, under ? 1 : 0, 1, false, 0);
            st.controller = c->id;
            plat_log(PLAT_LOG_DEBUG, "style %s: %s -> %s", a.name.c_str(), idle.c_str(), file.c_str());
        }
    }
}

StyleSystem &style_system(ScriptManager &sm) {
    static std::map<ScriptManager *, StyleSystem> systems;
    return systems[&sm];
}

}  // namespace tt
