#include "save_load.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>

#include "dialog/dialog_manager.h"
#include "platform.h"
#include "resource.h"
#include "scene/footsteps.h"
#include "scene/style.h"
#include "scene/world.h"
#include "script/script_manager.h"
#include "sound/sound_system.h"

namespace tt {

SaveLoadManager &save_load(ScriptManager &sm) {
    static std::map<ScriptManager *, SaveLoadManager> systems;
    return systems[&sm];
}

// ---- the file --------------------------------------------------------------------------------
// Little-endian: "TOMISAVE", u32 version, then the parts in SaveGameData's order. Strings are a
// u32 length and the bytes; a MetaValue is written whole (kind, type, i, f, s, items, names, keys),
// so any key type round-trips.
// What came later stands in parts of its own at the end (u32 name, u32 length, the content), so that saves go both ways:
// older builds stop reading before them, a save without them is one of theirs, and a part not known is skipped.
//   "NODE"  the bone each attached agent hangs on: u32 count, then for each its name and u64

namespace {

const char kMagic[8] = {'T', 'O', 'M', 'I', 'S', 'A', 'V', 'E'};
const uint32_t kVersion = 1;
const uint32_t kNodePart = 0x45444f4e;   // "NODE"

struct Writer {
    std::vector<uint8_t> out;   // (longer than what is in it, until done())
    size_t used = 0;
    // (pieces of 1 to 8 bytes, a hundred thousand of them: vector::insert took half of a save's time)
    uint8_t *room(size_t n) {
        if (out.size() - used < n) out.resize(std::max(out.size() * 2, used + n + 256));
        uint8_t *p = out.data() + used;
        used += n;
        return p;
    }
    std::vector<uint8_t> &done() { out.resize(used); return out; }
    void bytes(const void *p, size_t n) { if (n) memcpy(room(n), p, n); }
    void u8(uint8_t v) { *room(1) = v; }
    // (the PC and the Vita are little-endian both)
    void u32(uint32_t v) { memcpy(room(4), &v, 4); }
    void u64(uint64_t v) { memcpy(room(8), &v, 8); }
    void f32(float f) { uint32_t v; memcpy(&v, &f, 4); u32(v); }
    void f64(double f) { uint64_t v; memcpy(&v, &f, 8); u64(v); }
    void str(const std::string &s) { u32((uint32_t)s.size()); bytes(s.data(), s.size()); }
    void value(const MetaValue &v) {
        u8((uint8_t)v.kind);
        str(v.type);
        u64((uint64_t)v.i);
        f64(v.f);
        str(v.s);
        u32((uint32_t)v.items.size());
        for (const auto &it : v.items) value(it);
        u32((uint32_t)v.names.size());
        for (const auto &n : v.names) str(n);
        u32((uint32_t)v.keys.size());
        for (uint64_t k : v.keys) u64(k);
    }
};

struct Reader {
    const uint8_t *p, *end;
    bool ok = true;
    bool need(size_t n) { if ((size_t)(end - p) < n) ok = false; return ok; }
    uint8_t u8() { if (!need(1)) return 0; return *p++; }
    uint32_t u32() {
        if (!need(4)) return 0;
        uint32_t v = 0;
        for (int i = 0; i < 4; i++) v |= (uint32_t)p[i] << (8 * i);
        p += 4;
        return v;
    }
    uint64_t u64() { uint64_t lo = u32(); return lo | ((uint64_t)u32() << 32); }
    float f32() { uint32_t v = u32(); float f; memcpy(&f, &v, 4); return f; }
    double f64() { uint64_t v = u64(); double f; memcpy(&f, &v, 8); return f; }
    std::string str() {
        uint32_t n = u32();
        if (!need(n)) return "";
        std::string s((const char *)p, n);
        p += n;
        return s;
    }
    // a count of things each at least `min_size` bytes long: refused when the file is too short
    uint32_t count(size_t min_size) {
        uint32_t n = u32();
        if (ok && (size_t)(end - p) / min_size < n) ok = false;
        return ok ? n : 0;
    }
    bool value(MetaValue &v, int depth = 0) {
        if (depth > 64) return ok = false;
        uint8_t k = u8();
        if (k > MetaValue::Props) return ok = false;
        v.kind = (MetaValue::Kind)k;
        v.type = str();
        v.i = (int64_t)u64();
        v.f = f64();
        v.s = str();
        v.items.resize(count(1));
        for (auto &it : v.items) if (!value(it, depth + 1)) return false;
        v.names.resize(count(4));
        for (auto &n : v.names) n = str();
        v.keys.resize(count(8));
        for (auto &key : v.keys) key = u64();
        return ok;
    }
};

// a property set as it stands in the file
void write_set(Writer &w, const std::string &name, PropertySet::Origin origin, int version, uint32_t flags,
               const std::vector<std::string> &parents, const std::vector<PropertySetKey> &keys) {
    w.str(name);
    w.u8((uint8_t)origin);
    w.u32((uint32_t)version);
    w.u32(flags);
    w.u32((uint32_t)parents.size());
    for (const auto &p : parents) w.str(p);
    w.u32((uint32_t)keys.size());
    for (const auto &k : keys) {
        w.u64(k.crc);
        w.str(k.name);
        w.value(k.value);
    }
}

// a set that a saved game holds: changed at run time
bool is_saved(const PropertySet &ps) {
    return !ps.dont_save && ((ps.origin == PropertySet::Runtime && !ps.keys().empty()) || (ps.origin == PropertySet::File && ps.dirty));
}

const std::vector<uint8_t> &set_bytes(const PropertySet &ps) {
    static const bool check = getenv("TOMI_SAVE_CHECK") != nullptr;   // (debug: what was kept against the set as it is)
    const std::vector<uint8_t> *kept = ps.written();
    if (kept && !check) return *kept;
    static Writer w;   // (its room is kept; the update's thread only)
    w.used = 0;
    write_set(w, ps.name, ps.origin, ps.version, ps.flags, ps.parents, ps.keys());
    std::vector<uint8_t> now(w.out.data(), w.out.data() + w.used);
    if (kept && *kept != now) plat_log(PLAT_LOG_ERROR, "save check: '%s' changed unseen", ps.name.c_str());
    return ps.keep_written(std::move(now));
}

}  // namespace

std::vector<uint8_t> SaveGameData::write(const std::vector<const std::vector<uint8_t> *> *sets) const {
    Writer w;
    w.bytes(kMagic, sizeof kMagic);
    w.u32(kVersion);
    w.str(script);
    w.u32((uint32_t)agents.size());
    for (const auto &a : agents) {
        w.str(a.name);
        w.f32(a.pos.x); w.f32(a.pos.y); w.f32(a.pos.z);
        w.f32(a.rot.x); w.f32(a.rot.y); w.f32(a.rot.z); w.f32(a.rot.w);
        w.u8(a.attached);
        w.str(a.parent);
        w.u8(a.hidden);
        w.u8(a.selectable);
    }
    w.u32((uint32_t)(sets ? sets->size() : props.size()));
    const size_t before_sets = w.used;   // (those written already go in between at the end: up to a megabyte)
    if (!sets) for (const auto &ps : props) write_set(w, ps.name, ps.origin, ps.version, ps.flags, ps.parents, ps.keys);
    w.u32((uint32_t)dialog_items.size());
    for (const auto &it : dialog_items) {
        w.str(it.key);
        w.u32((uint32_t)it.current);
        w.u8(it.visible);
        w.u32((uint32_t)it.played.size());
        for (int x : it.played) w.u32((uint32_t)x);
        w.u32((uint32_t)it.used.size());
        for (uint32_t x : it.used) w.u32(x);
    }
    w.u32((uint32_t)inactive_rules.size());
    for (const auto &kv : inactive_rules) { w.str(kv.first); w.u8(kv.second); }
    Writer nodes;
    uint32_t n = 0;
    for (const auto &a : agents)
        if (a.attached && a.has_node) { nodes.str(a.name); nodes.u64(a.node); n++; }
    if (n) {
        w.u32(kNodePart);
        w.u32((uint32_t)nodes.used + 4);
        w.u32(n);
        w.bytes(nodes.out.data(), nodes.used);
    }
    if (!sets) return std::move(w.done());
    size_t n_sets = 0;
    for (const auto *b : *sets) n_sets += b->size();
    std::vector<uint8_t> all;
    all.reserve(w.used + n_sets);
    all.insert(all.end(), w.out.data(), w.out.data() + before_sets);
    for (const auto *b : *sets) all.insert(all.end(), b->begin(), b->end());
    all.insert(all.end(), w.out.data() + before_sets, w.out.data() + w.used);
    return all;
}

bool SaveGameData::read(const uint8_t *data, size_t size, std::string *error) {
    auto fail = [&](const char *e) { if (error) *error = e; return false; };
    if (size < sizeof kMagic + 4 || memcmp(data, kMagic, sizeof kMagic) != 0) return fail("not a save game of this port");
    Reader r{data + sizeof kMagic, data + size};
    if (r.u32() != kVersion) return fail("save game of another version");
    *this = SaveGameData();
    script = r.str();
    agents.resize(r.count(4 + 28 + 1 + 4 + 2));
    for (auto &a : agents) {
        a.name = r.str();
        a.pos.x = r.f32(); a.pos.y = r.f32(); a.pos.z = r.f32();
        a.rot.x = r.f32(); a.rot.y = r.f32(); a.rot.z = r.f32(); a.rot.w = r.f32();
        a.attached = r.u8() != 0;
        a.parent = r.str();
        a.hidden = r.u8() != 0;
        a.selectable = r.u8() != 0;
    }
    props.resize(r.count(4 + 1 + 12 + 4));
    for (auto &ps : props) {
        const uint8_t *const from = r.p;
        ps.name = r.str();
        uint8_t o = r.u8();
        ps.origin = o == PropertySet::File ? PropertySet::File : PropertySet::Runtime;
        ps.version = (int)r.u32();
        ps.flags = r.u32();
        ps.parents.resize(r.count(4));
        for (auto &p : ps.parents) p = r.str();
        ps.keys.resize(r.count(8 + 4 + 1));
        for (auto &k : ps.keys) {
            k.crc = r.u64();
            k.name = r.str();
            if (!r.value(k.value)) break;
        }
        if (r.ok) ps.bytes.assign(from, r.p);
    }
    dialog_items.resize(r.count(4 + 4 + 1 + 8));
    for (auto &it : dialog_items) {
        it.key = r.str();
        it.current = (int)r.u32();
        it.visible = r.u8() != 0;
        it.played.resize(r.count(4));
        for (auto &x : it.played) x = (int)r.u32();
        it.used.resize(r.count(4));
        for (auto &x : it.used) x = r.u32();
    }
    uint32_t n = r.count(5);
    for (uint32_t i = 0; i < n && r.ok; i++) {
        std::string k = r.str();
        inactive_rules[k] = r.u8() != 0;
    }
    if (!r.ok) return fail("save game cut short or damaged");
    if (script.empty()) return fail("save game without a script");
    // (the parts at the end: the game is whole without them - damage there loses the part, not the game)
    while (r.end - r.p >= 8) {
        const uint32_t name = r.u32(), len = r.u32();
        if (!r.need(len)) break;
        Reader q{r.p, r.p + len};
        r.p += len;
        if (name != kNodePart) continue;
        std::map<std::string, uint64_t> nodes;
        for (uint32_t i = 0, k = q.count(4 + 8); i < k; i++) { const std::string s = q.str(); nodes[s] = q.u64(); }
        if (!q.ok) break;
        for (auto &a : agents)
            if (const auto it = nodes.find(a.name); it != nodes.end()) { a.node = it->second; a.has_node = true; }
    }
    return true;
}

// ---- SaveGame ------------------------------------------------------------------------------------

std::string SaveLoadManager::save_file_name(const std::string &name) {
    // String::FileName, then SetExtention(".save")
    size_t slash = name.find_last_of("/\\:");
    std::string f = slash == std::string::npos ? name : name.substr(slash + 1);
    size_t dot = f.rfind('.');
    if (dot != std::string::npos) f = f.substr(0, dot);
    return f.empty() ? f : f + ".save";
}

bool SaveLoadManager::save(ScriptManager &sm, const std::string &file) {
    World &w = sm.world();
    SaveGameData d;
    d.script = sm.most_recent_file();
    // the agents a scene file describes (Scene::FindAgentInfo) - the port makes no "Scene:
    // Transient" agents, and agents made by AgentCreate have no AgentInfo
    for (const auto &s : w.scenes())
        for (const auto &a : s->agents) {
            if (!a->scene_props) continue;
            SaveGameData::AgentInfo ai;
            ai.name = a->name;
            ai.pos = a->local.trans;
            ai.rot = a->local.rot;
            ai.attached = a->parent != nullptr;
            if (a->parent) { ai.parent = a->parent->name; ai.node = a->attach_node; ai.has_node = true; }
            ai.hidden = a->hidden;
            ai.selectable = a->selectable;
            d.agents.push_back(std::move(ai));
        }
    // the property sets changed at run time
    static const bool anew = getenv("TOMI_SAVE_ANEW") != nullptr;
    std::vector<const std::vector<uint8_t> *> sets;
    size_t now = 0;
    for (const auto &kv : w.props().sets()) {
        const PropertySet &ps = *kv.second;
        if (!is_saved(ps)) continue;
        if (!anew) { now += !ps.written(); sets.push_back(&set_bytes(ps)); continue; }
        SaveGameData::Props p;
        p.name = ps.name;
        p.origin = ps.origin;
        p.version = ps.version;
        p.flags = ps.flags;
        p.parents = ps.parents;
        p.keys = ps.keys();
        d.props.push_back(std::move(p));
    }
    DialogSystem &dlg = dialog_system(sm);
    d.dialog_items = dlg.saved_items();
    d.inactive_rules = dlg.logic.inactive_rules();
    std::vector<uint8_t> bytes = d.write(anew ? nullptr : &sets);
    // written on a thread of its own: the autosave at the opening's end held the frame ~1.1 s on
    // the Vita (140 ms on the PC); gathering and serializing here take ~2 ms.
    // TOMI_SAVE_SYNC=1: on the frame, as before.
    static const bool sync = getenv("TOMI_SAVE_SYNC") != nullptr;
    const int wr = sync ? plat_save_write(file.c_str(), bytes.data(), bytes.size())
                        : plat_save_write_async(file.c_str(), bytes.data(), bytes.size());
    if (wr != 0) {
        plat_log(PLAT_LOG_ERROR, "SaveGame: cannot write %s to %s", file.c_str(), plat_save_root());
        return false;
    }
    plat_log(PLAT_LOG_INFO, "SaveGame: %s (%s, %zu agents, %zu property sets, %zu dialog items, %zu bytes)",
             file.c_str(), d.script.c_str(), d.agents.size(), d.props.size() + sets.size(), d.dialog_items.size(), bytes.size());
    if (!anew) plat_log(PLAT_LOG_DEBUG, "SaveGame: %zu of the property sets written now, the others kept since they changed last", now);
    return true;
}

// ---- the preferences ---------------------------------------------------------------------------

namespace {
const char kPrefsFile[] = "prefs.prop";
const char kPrefsMark[] = "<preferences>";   // (in the script field: what the file holds)
}

bool save_preferences(ScriptManager &sm) {
    const PropertySet *prefs = sm.world().preferences();
    if (!prefs) return false;
    SaveGameData d;
    d.script = kPrefsMark;
    SaveGameData::Props p;
    p.name = prefs->name;
    p.keys = prefs->keys();
    d.props.push_back(std::move(p));
    std::vector<uint8_t> bytes = d.write();
    if (plat_save_write_async(kPrefsFile, bytes.data(), bytes.size()) != 0) {
        plat_log(PLAT_LOG_ERROR, "preferences: cannot write %s to %s", kPrefsFile, plat_save_root());
        return false;
    }
    plat_log(PLAT_LOG_INFO, "preferences: %zu keys saved (%s)", d.props[0].keys.size(), kPrefsFile);
    return true;
}

void load_preferences(ScriptManager &sm) {
    size_t size = 0;
    void *data = plat_save_read(kPrefsFile, &size);
    if (!data) return;
    SaveGameData d;
    std::string err;
    const bool ok = d.read((const uint8_t *)data, size, &err);
    plat_free(data);
    if (!ok || d.script != kPrefsMark || d.props.size() != 1) {
        plat_log(PLAT_LOG_WARN, "preferences: %s not read (%s)", kPrefsFile, ok ? "not the preferences" : err.c_str());
        return;
    }
    PropertySet *prefs = sm.world().preferences();
    if (!prefs) return;
    for (const auto &k : d.props[0].keys) {
        prefs->set(k.crc, k.value);
        if (PropertySet::Key *lk = prefs->find_local(k.crc)) if (lk->name.empty()) lk->name = k.name;
    }
    plat_log(PLAT_LOG_INFO, "preferences: %zu keys read (%s)", d.props[0].keys.size(), kPrefsFile);
}

// ---- NewGame / LoadGame ------------------------------------------------------------------------

void SaveLoadManager::tear_down(ScriptManager &sm) {
    // SaveLoadManager::Update: DialogManager::DeleteAll, Scene::ShutdownAll, ScriptManager::Shutdown,
    // ClearRuntimeProperties, PlaybackController::TerminateAll, ObjCacheMgr::FlushAll
    sm.shutdown();
    sm.world().reset();
    dialog_system(sm).reset();      // the dialog instances and their state
    sound_system(sm).reset();
    footstep_system(sm).reset();
    style_system(sm).reset();
    sm.world().props().flush();
}

void SaveLoadManager::prepare(ScriptManager &sm) {
    static const bool anew = getenv("TOMI_SAVE_ANEW") != nullptr;
    if (anew) return;
    if (const uint32_t n = sm.world().opened; n != prepared_for_) { prepared_for_ = n; hurry_ = 90; }
    const int most = hurry_ > 0 ? 32 : 3;
    if (hurry_ > 0) hurry_--;
    const auto &sets = sm.world().props().sets();
    auto it = sets.upper_bound(prepared_);
    int written = 0;
    for (int looked = 0; looked < most * 6 && written < most; looked++, ++it) {
        if (it == sets.end()) { prepared_.clear(); return; }
        const PropertySet &ps = *it->second;
        prepared_ = it->first;
        if (is_saved(ps) && !ps.written()) { set_bytes(ps); written++; }
    }
}

void SaveLoadManager::update(ScriptManager &sm) {
    if (pending_.empty()) { prepare(sm); return; }
    std::string name = pending_;
    pending_.clear();
    size_t dot = name.rfind('.');
    if (dot != std::string::npos && lower(name.substr(dot)) == ".lua") {
        // a new game: ScriptManager::Load(name, false)
        tear_down(sm);
        agents_.clear();
        sm.request_load(name, false);
        return;
    }
    std::string file = save_file_name(name);
    size_t size = 0;
    void *data = file.empty() ? nullptr : plat_save_read(file.c_str(), &size);
    SaveGameData d;
    std::string err = "not found";
    bool ok = data && d.read((const uint8_t *)data, size, &err);
    if (data) plat_free(data);
    if (!ok) {
        plat_log(PLAT_LOG_ERROR, "LoadGame: %s: %s", file.c_str(), err.c_str());
        return;
    }
    tear_down(sm);
    PropCache &cache = sm.world().props();
    for (auto &p : d.props) {
        // File sets: read again from the archive, then the saved keys and parents on top
        // (ImportKeysValuesAndParents); run-time sets: made anew (GetRuntimeProperties)
        PropertySet *ps = p.origin == PropertySet::File ? cache.get(p.name) : nullptr;
        if (!ps) {
            ps = cache.create(p.name);
            ps->origin = PropertySet::Runtime;
        }
        ps->version = p.version;
        ps->flags = p.flags;
        ps->parents = p.parents;
    PropertySet::structure_changed();
        ps->replace_keys(std::move(p.keys));
        if (ps->origin == p.origin && !p.bytes.empty()) ps->keep_written(std::move(p.bytes));   // (saved again: the same, until it changes)
    }
    DialogSystem &dlg = dialog_system(sm);
    dlg.restore_items(d.dialog_items);
    dlg.logic.set_inactive_rules(d.inactive_rules);
    agents_ = std::move(d.agents);
    plat_log(PLAT_LOG_INFO, "LoadGame: %s (%s, %zu agents, %zu property sets)", file.c_str(), d.script.c_str(),
             agents_.size(), d.props.size());
    sm.request_load(d.script, true);
}

void SaveLoadManager::restore_agents(ScriptManager &sm) {
    World &w = sm.world();
    // the bone a thing hangs on (the original's SaveGame::AgentInfo holds it too, mAttachedToNode). Without it what a
    // character holds hung on the character's own place after loading, not in the hand: 224 things in 100 saves over the
    // chapter, most of them hidden, not all (the bottle Crimpdigit holds, the bomb on the clothesline). And a thing
    // attached in its scene's file but loose when the game was saved is taken off its parent: its place was saved as
    // one in the world. TOMI_SAVE_NO_BONES=1: neither, as before.
    static const bool bones = !getenv("TOMI_SAVE_NO_BONES");
    for (auto &ai : agents_) {
        if (ai.restored) continue;
        Agent *a = w.find_agent(ai.name);
        if (!a) continue;
        a->local.trans = ai.pos;
        a->local.rot = ai.rot;
        if (ai.attached) {
            if (Agent *parent = w.find_agent(ai.parent)) {
                attach(a, parent, false);   // UnAttach + AttachTo
                if (ai.has_node && bones) a->attach_node = ai.node;
            }
        } else if (a->parent && bones) {
            attach(a, nullptr, false);
            a->attach_node = 0;
        }
        a->hidden = ai.hidden;
        a->selectable = ai.selectable;
        // (a save made before 2026-12-22: AgentSetSelectable(agent, false) was kept here, not in the property)
        if (!ai.selectable) set_game_selectable(a, false);
        ai.restored = true;
    }
}

// ---- AgentRestore ----------------------------------------------------------------------------------

void SaveLoadManager::restore_to_initial(ScriptManager &sm, Agent *a, uint32_t flags) {
    if (!a || !a->scene_props) return;   // Scene::FindAgentInfo: only agents of the scene file
    World &w = sm.world();
    PropCache &cache = w.props();
    const PropertySet *ps = a->scene_props;   // the AgentInfo's own set
    auto key = [&](const char *k) { return ps->find(crc64(k), cache); };
    if (flags & 1) {
        Vec3 pos;
        Quat rot;
        if (const PropertySet::Key *k = key("Scene: Start Position"))
            if (k->value.items.size() >= 3)
                pos = {(float)k->value.items[0].f, (float)k->value.items[1].f, (float)k->value.items[2].f};
        if (const PropertySet::Key *k = key("Scene: Start Quaterion"))
            if (k->value.items.size() >= 4)
                rot = {(float)k->value.items[0].f, (float)k->value.items[1].f, (float)k->value.items[2].f,
                       (float)k->value.items[3].f};
        a->local.trans = pos;
        a->local.rot = rot;
        const PropertySet::Key *att = key("Scene: Attached");
        static const bool bones = !getenv("TOMI_SAVE_NO_BONES");
        if (!att || att->value.i == 0) {
            attach(a, nullptr, false);       // Node::UnAttach(false)
            if (bones) a->attach_node = 0;
        } else if (const PropertySet::Key *to = key("Scene: Attach Agent")) {
            if (Agent *parent = w.find_agent(to->value.s)) {
                attach(a, parent, false);
                const PropertySet::Key *node = key("Scene: Attach Node");   // (as World::setup: the bone)
                if (bones) a->attach_node = node && node->value.kind == MetaValue::Sym ? (uint64_t)node->value.i : 0;
            }
        }
    }
    if (flags & 2) {
        const PropertySet::Key *vis = key("Scene: Start Visibility");
        a->hidden = vis ? vis->value.i == 0 : false;
    }
}

}  // namespace tt
