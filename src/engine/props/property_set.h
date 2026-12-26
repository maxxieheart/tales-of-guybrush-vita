// PropertySet at run time: typed keys (by Symbol CRC64) and parent property sets.
// iPad GameEngine/PropertySet.cpp. A key lookup (GetKeyInfo) searches the set itself, then its
// parents in list order, depth first. Values are MetaValues of the key's type (meta.h).
//
// PropCache holds every PropertySet by resource name: .prop files are read from the archives
// on first use (ObjCacheMgr::RetrieveObject in the original); sets made at run time (Create,
// the agents' own sets) live here too.
#pragma once

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <unordered_map>
#include <utility>
#include <vector>

#include "meta/meta.h"

namespace tt {

class ResourceSystem;
class PropCache;
class PropertySet;

struct PropertySetKey {
    uint64_t crc;
    std::string name;   // when known (created from a script / debug string); "" otherwise
    MetaValue value;    // value.type = the key's type ("int", "String", "Handle<Chore>" ...)
};

// A set's parents (resource names, in order): a list of strings that also keeps its cache's count of
// who is inherited from (PropCache::inherited). That was a set made again from every parent of every
// set each time the structure had changed - once for every agent a scene makes: the first opening of
// the ship took 11 s on the Vita instead of 1.6, the dock's 8 instead of 1 (2,800 sets gone through
// for each of 300 agents; builds since 040cb00, found with callgrind 2026-12-22).
class ParentList {
public:
    using List = std::vector<std::string>;
    ParentList() = default;
    ~ParentList() { count(-1); }
    ParentList(const ParentList &) = delete;
    ParentList &operator=(const ParentList &o) { if (this != &o) assign(o.v_); return *this; }
    ParentList &operator=(const List &l) { assign(l); return *this; }
    ParentList &operator=(std::initializer_list<std::string> l) { assign(List(l)); return *this; }
    operator const List &() const { return v_; }
    void push_back(const std::string &p) { v_.push_back(p); count_one(p, 1); at_.clear(); changes_++; }
    void erase(size_t i) { count_one(v_[i], -1); v_.erase(v_.begin() + (long)i); at_.clear(); changes_++; }
    void clear() { count(-1); v_.clear(); at_.clear(); changes_++; }
    unsigned changes() const { return changes_; }   // how often the list was written to
    size_t size() const { return v_.size(); }
    bool empty() const { return v_.empty(); }
    const std::string &operator[](size_t i) const { return v_[i]; }
    List::const_iterator begin() const { return v_.begin(); }
    List::const_iterator end() const { return v_.end(); }
    bool operator==(const ParentList &o) const { return v_ == o.v_; }
    bool operator!=(const ParentList &o) const { return v_ != o.v_; }
    // the set of parent i in `c`, or null. Looked up by its name once, then remembered until sets are dropped: the names were a
    // quarter of what a scene's opening costs
    PropertySet *set(size_t i, PropCache &c) const;

private:
    friend class PropCache;
    friend class WorldMirror;
    void bind(PropCache *c) { count(-1); cache_ = c; count(1); }   // (its set joined this cache)
    void assign(const List &l) { if (&l == &v_) return; count(-1); v_ = l; count(1); at_.clear(); changes_++; }
    void count(int d) { if (cache_) for (const auto &p : v_) count_one(p, d); }
    void count_one(const std::string &p, int d);
    List v_;
    unsigned changes_ = 0;
    PropCache *cache_ = nullptr;
    mutable std::vector<PropertySet *> at_;   // set()'s answers (null: not there when asked), of this cache ...
    mutable const PropCache *at_cache_ = nullptr;
    mutable uint64_t at_members_ = 0;         // ... while it has dropped no sets since (PropCache::members_)
};

class PropertySet {
public:
    using Key = PropertySetKey;

    std::string name;                  // resource name ("module_renderable.prop"), lower case
    ParentList parents;                // parent resource names, in order
    int version = 1;                   // mPropVersion
    uint32_t flags = 0;                // mPropertyFlags
    // changed since it was read from its file (or made): what a save game keeps of a .prop
    bool dirty = false;
    // Where the set comes from, for new games and save games (SaveLoadManager, save/save_load.h):
    //  File     a .prop of the archives: dropped by flush() (read again, unchanged, when next
    //           used, as ObjCacheMgr::FlushAll does); saved when dirty
    //  Runtime  made at run time (agents' "Runtime Properties", the game logic set ...): dropped
    //           by flush(), saved when it has keys
    //  Kept     the preferences and the user's own files (Create): stay, never in a save game
    //  Scene    an AgentInfo's set from a scene file: stays (static data), never saved
    enum Origin : uint8_t { File, Runtime, Kept, Scene } origin = Runtime;
    // PropertyDontSaveInSaveGames (flag 0x200 in the original's PropertySet +0xc)
    bool dont_save = false;

    Key *find_local(uint64_t crc);
    const Key *find_local(uint64_t crc) const;
    // GetKeyInfo: the key here or in a parent (depth first); `owner` gets the set that has it.
    // Answers ("not there" too) are remembered per set until any set's structure changes (a key
    // added / removed, parents changed, sets loaded or dropped: structure_changed()); changing a
    // value keeps them (the key stays where it is).
    const Key *find(uint64_t crc, PropCache &cache, const PropertySet **owner = nullptr) const;
    // Call after changing any set's `parents` (or anything else find's answers depend on).
    // (atomic: the drawing's copy reads it while the update runs - scene/world_mirror.h)
    static void structure_changed() {
        generation_.fetch_add(1, std::memory_order_relaxed);
        shape_.fetch_add(1, std::memory_order_relaxed);
    }
    // the structure's count: while it stays the same, keys found keep their place (their values may
    // change) - for the caches of keys found (renderer, triggers, idles...). It also moves when a key
    // comes or goes in a set no other set inherits from (an agent's run-time set): that throws away
    // only that set's remembered answers, not every set's (memo_generation: the rest).
    static uint64_t generation() { return shape_.load(std::memory_order_relaxed); }
    static uint64_t memo_generation() { return generation_.load(std::memory_order_relaxed); }
    // what the keys found through this set hang on: the inheritance (memo_generation) and this set's own
    // list of keys; never 0. For whoever keeps a key found through one set (KeyMark, AgentPick):
    // `generation` moves with every run-time set's keys, so each agent a script made had the keys of
    // the hundreds of others looked up again.
    uint64_t stamp(const PropCache &cache) const;
    bool has_parent(const std::string &parent, PropCache &cache) const;   // anywhere up the tree

    Key &create(uint64_t crc, const std::string &type);   // CreateKey: default value of the type
    // a key came or went here (create / set / remove)
    void key_list_changed();
    void set(uint64_t crc, const MetaValue &v);            // local key, created if missing
    bool remove(uint64_t crc);
    void clear_keys();
    const std::vector<Key> &keys() const { return keys_; }
    void replace_keys(std::vector<Key> keys) { keys_ = std::move(keys); dirty = true; structure_changed(); touch(); }
    // a key's value is about to change (or a container in it): the drawing's copy takes the set's
    // values at the next sync (scene/world_mirror.h). set / create / remove / clear_keys / assign /
    // replace_keys do it themselves; code that writes a Key it got from find_local calls it.
    void touch();

    // This set as a saved game holds it (save/save_load.cpp), kept while nothing of it changes: null when it has to be written anew.
    // (touch() ends it, and so does a change of its parents)
    const std::vector<uint8_t> *written() const;
    const std::vector<uint8_t> &keep_written(std::vector<uint8_t> bytes) const;

    // from a parsed .prop (MetaValue of kind Props)
    // `notify` false: a set nobody has found yet (PropCache::get's fresh load) - no structure change
    void assign(const MetaValue &v, bool notify = true);

private:
    friend class PropCache;
    friend class WorldMirror;
    std::vector<Key> keys_;
    struct Written { std::vector<uint8_t> bytes; bool good = false; unsigned parents = 0; int version = 0; uint32_t flags = 0; Origin origin = Runtime; };
    mutable std::unique_ptr<Written> written_;
    PropertySet *mirror_ = nullptr;   // the drawing's copy of this set (WorldMirror)
    uint32_t touch_epoch_ = 0;        // the sync it was last marked for (PropCache::dirty_)
    uint32_t heirs_at_ = 0;           // whether a set inherits from it, as of PropCache::inherit_moves_ (WorldMirror)
    bool heirs_ = false;
    // the last sync that brought another value of a key the drawing's list goes by; of one of those for its models; of a light's (scene/draw_keys.h)
    uint32_t look_ = 0, dress_ = 0, light_ = 0;
    uint32_t own_shape_ = 0;          // moves when a key comes or goes here (stamp)
    PropCache *cache_ = nullptr;   // to report key changes (key callbacks)
    const Key *find_uncached(uint64_t crc, PropCache &cache, const PropertySet **owner) const;
    inline static std::atomic<uint64_t> generation_{1};   // memos (inheritance)
    inline static std::atomic<uint64_t> shape_{1};        // any key list or inheritance
    mutable uint64_t memo_gen_ = 0;
    mutable std::unordered_map<uint64_t, std::pair<const Key *, const PropertySet *>> memo_;
    mutable std::unordered_map<std::string, bool> parent_memo_;   // has_parent's answers (same lifetime)
    bool has_parent_uncached(const std::string &want, PropCache &cache) const;
};

// A script's key callback (LUAPropertyKeyCallback): a Lua function (registry ref, or a global
// function's name) called with (key, value) after the key changed in `set` or in a parent it
// inherits the key from.
struct PropKeyCallback {
    std::string set;
    uint64_t crc = 0;
    int ref = -1;          // LUA_NOREF when fn is used
    std::string fn;
    bool pending = false;
};

class PropCache {
public:
    explicit PropCache(ResourceSystem &res) : res_(res) {}
    // The set of this resource name: loaded on first use; nullptr if there is no such file.
    PropertySet *get(const std::string &name);
    // A set that exists only at run time (Create, agent properties); replaces nothing that exists.
    // `made`: whether it is new (no set inherits from it: only the caches of keys found are told -
    // every set's remembered answers went before, and a script making agents one a frame, as the
    // dock's 20 infected-hand effects, had them all looked up again each frame: ~0.2 s frames on
    // the Vita for seconds after arriving). TOMI_MADE_FLUSH_ALL=1: every answer goes, as before.
    // `heir`: a set that may name this one as a parent already (a saved game's run-time set of an agent whose scene was not
    // open yet). When it is the only one, and nobody inherits from it, the new set counts as new: only the heir's answers change
    // (parents_given of the heir, once this one is filled).
    PropertySet *create(const std::string &name, bool *made = nullptr, const std::string &heir = std::string());
    bool exists(const std::string &name);
    size_t size() const { return sets_.size(); }
    // A new game or a loaded game (SaveLoadManager::Update: ClearRuntimeProperties, then
    // ObjCacheMgr::FlushAll): File and Runtime sets go; Kept and Scene sets stay.
    void flush();
    // every set, by name
    const std::map<std::string, std::unique_ptr<PropertySet>> &sets() const { return sets_; }
    // the structure count its sets' memos (and the renderer's key caches) go by: the game's sets use
    // PropertySet::generation; the drawing's copy (WorldMirror) has its own - the update's changes
    // then do not throw away the drawing's lookups mid-frame, nor the copy's the update's (r45)
    uint64_t generation() const { return shape_->load(std::memory_order_relaxed); }
    uint64_t memo_generation() const { return gen_->load(std::memory_order_relaxed); }
    void bump() { gen_->fetch_add(1, std::memory_order_relaxed); shape_->fetch_add(1, std::memory_order_relaxed); }
    void bump_shape() { shape_->fetch_add(1, std::memory_order_relaxed); }
    void use_own_generation() {
        own_gen_.store(gen_->load() + 1);
        own_shape_.store(shape_->load() + 1);
        gen_ = &own_gen_;
        shape_ = &own_shape_;
    }
    // whether some set has this one (lower case) as a parent (counted as parents come and go: ParentList)
    bool inherited(const std::string &name) const;
    // a set create() just made (`made`) was given its parents: they are inherited from now; no
    // other set's remembered answer changes (nothing inherits from the new set). Otherwise (a set
    // that was there already): every answer goes, as PropertySet::structure_changed - unless it had
    // the `same` parents before.
    void parents_given(PropertySet *ps, bool made, bool same = false);

    // Key callbacks (PropertySet::AddCallback / MarkKeyModified / ProcessModifications): a change
    // of a key marks the callbacks of that key on this set and on sets that inherit it from here.
    std::vector<PropKeyCallback> &callbacks() { return callbacks_; }
    void key_changed(const PropertySet *ps, uint64_t crc);
    bool pending() const { return pending_; }
    void clear_pending_flag() { pending_ = false; }

private:
    friend class PropertySet;
    friend class WorldMirror;
    friend class ParentList;
    ResourceSystem &res_;
    // set (lower case) -> how many sets have it as a parent. (Before sets_: the sets count down as they go)
    std::unordered_map<std::string, int> inherit_count_;
    uint32_t inherit_moves_ = 1;      // (moves with it)
    std::map<std::string, std::unique_ptr<PropertySet>> sets_;
    // the sets written (and made) since the last sync of the drawing's copy (PropertySet::touch), and
    // that sync's number; `members_` counts sets dropped
    std::vector<PropertySet *> dirty_;
    uint32_t epoch_ = 1;
    uint64_t members_ = 0;
    std::atomic<uint64_t> own_gen_{1}, own_shape_{1};
    std::atomic<uint64_t> *gen_ = &PropertySet::generation_;
    std::atomic<uint64_t> *shape_ = &PropertySet::shape_;
    std::vector<PropKeyCallback> callbacks_;
    bool pending_ = false;
};

// TOMI_SHAPE_ALL=1: a key found is looked up again when any set's keys changed, as before
inline const bool g_shape_all = getenv("TOMI_SHAPE_ALL") != nullptr;

inline uint64_t PropertySet::stamp(const PropCache &c) const {
    if (g_shape_all) return c.generation();
    return (c.memo_generation() << 24) + (own_shape_ & 0xffffffu);
}

// For a key kept from one frame to the next, found through a set: whether it is still the one.
struct KeyMark {
    uint64_t gen = 0, stamp = 0;
    const PropertySet *set = nullptr;
    // false: look it up again through `s` (the mark is up to date from here on)
    bool same(const PropertySet *s, const PropCache &c) {
        const uint64_t g = c.generation();
        if (gen == g && set == s) return true;   // (no set's keys changed anywhere)
        const uint64_t st = s ? s->stamp(c) : 0;
        const bool ok = gen != 0 && set == s && stamp == st;
        gen = g;
        stamp = st;
        set = s;
        return ok;
    }
};

// A default value of a meta type (zero, "", empty handle, zero vector ...).
MetaValue default_value(const std::string &type);

}  // namespace tt
