#include <algorithm>
#include <cstdlib>
#include <unordered_set>
#include "property_set.h"

#include "platform.h"
#include "resource.h"

namespace tt {

PropertySet *ParentList::set(size_t i, PropCache &c) const {
    static const bool by_name = getenv("TOMI_PARENTS_BY_NAME") != nullptr;   // (as before)
    static const bool check = getenv("TOMI_PROP_MEMO_CHECK") != nullptr;     // (debug: stale answers)
    if (by_name) return c.get(v_[i]);
    if (at_.size() != v_.size() || at_cache_ != &c || at_members_ != c.members_) {
        at_.assign(v_.size(), nullptr);
        at_cache_ = &c;
        at_members_ = c.members_;
    }
    if (!at_[i]) {
        PropertySet *p = c.get(v_[i]);   // (may load it)
        if (i < at_.size()) at_[i] = p;
        return p;
    }
    if (check && at_[i] != c.get(v_[i])) plat_log(PLAT_LOG_ERROR, "prop memo stale: the parent '%s' is another set now", v_[i].c_str());
    return at_[i];
}

PropertySet::Key *PropertySet::find_local(uint64_t crc) {
    for (auto &k : keys_) if (k.crc == crc) return &k;
    return nullptr;
}
const PropertySet::Key *PropertySet::find_local(uint64_t crc) const {
    for (auto &k : keys_) if (k.crc == crc) return &k;
    return nullptr;
}

const PropertySet::Key *PropertySet::find(uint64_t crc, PropCache &cache, const PropertySet **owner) const {
    static const bool no_memo = getenv("TOMI_NO_PROP_MEMO") != nullptr;   // (comparisons)
    if (no_memo) return find_uncached(crc, cache, owner);
    if (const uint64_t g = cache.memo_generation(); memo_gen_ != g) { memo_.clear(); parent_memo_.clear(); memo_gen_ = g; }
    auto it = memo_.find(crc);
    static const bool check = getenv("TOMI_PROP_MEMO_CHECK") != nullptr;   // (debug: stale answers)
    if (check && it != memo_.end()) {
        const PropertySet *o2 = nullptr;
        const Key *k2 = find_uncached(crc, cache, &o2);
        if (k2 != it->second.first) {
            static int shown = 0;
            if (shown++ < 20)
                plat_log(PLAT_LOG_WARN, "prop memo stale: set '%s' key %016llx: memo %p (%s), now %p (%s)", name.c_str(),
                         (unsigned long long)crc, (const void *)it->second.first,
                         it->second.second ? it->second.second->name.c_str() : "-", (const void *)k2, o2 ? o2->name.c_str() : "-");
        }
    }
    if (it != memo_.end()) {
        if (owner && it->second.first) *owner = it->second.second;
        return it->second.first;
    }
    const PropertySet *own = nullptr;
    const Key *k = find_uncached(crc, cache, &own);
    if (memo_gen_ == cache.memo_generation()) memo_[crc] = {k, own};   // (loading a parent may have bumped it)
    if (owner && k) *owner = own;
    return k;
}

const PropertySet::Key *PropertySet::find_uncached(uint64_t crc, PropCache &cache, const PropertySet **owner) const {
    if (const Key *k = find_local(crc)) {
        if (owner) *owner = this;
        return k;
    }
    for (size_t i = 0; i < parents.size(); i++) {
        const PropertySet *ps = parents.set(i, cache);
        if (!ps || ps == this) continue;
        if (const Key *k = ps->find(crc, cache, owner)) return k;
    }
    return nullptr;
}

bool PropertySet::has_parent(const std::string &parent, PropCache &cache) const {
    // (remembered like find's answers: the triggers ask it for every agent every frame)
    static const bool no_memo = getenv("TOMI_NO_PROP_MEMO") != nullptr;
    if (no_memo) return has_parent_uncached(lower(parent), cache);
    if (const uint64_t g = cache.memo_generation(); memo_gen_ != g) { memo_.clear(); parent_memo_.clear(); memo_gen_ = g; }
    auto it = parent_memo_.find(parent);
    static const bool check = getenv("TOMI_PROP_MEMO_CHECK") != nullptr;
    if (check && it != parent_memo_.end() && it->second != has_parent_uncached(lower(parent), cache)) {
        static int shown = 0;
        if (shown++ < 20) plat_log(PLAT_LOG_WARN, "prop memo stale: set '%s' has_parent %s", name.c_str(), parent.c_str());
    }
    if (it != parent_memo_.end()) return it->second;
    bool r = has_parent_uncached(lower(parent), cache);
    if (memo_gen_ == cache.memo_generation()) parent_memo_[parent] = r;
    return r;
}

bool PropertySet::has_parent_uncached(const std::string &want, PropCache &cache) const {
    for (size_t i = 0; i < parents.size(); i++) {
        if (parents[i] == want) return true;
        const PropertySet *ps = parents.set(i, cache);
        if (ps && ps != this && ps->has_parent(want, cache)) return true;
    }
    return false;
}

// TOMI_STRUCT_LOG=1: every structure change of a set logged (which set, what) - what throws the
// remembered lookups away (at the opening's shot changes: frames of 0.25 - 0.4 s on the Vita)
static void struct_log(const char *what, const std::string &set, uint64_t crc) {
    static const bool on = getenv("TOMI_STRUCT_LOG") != nullptr;
    if (on) plat_log(PLAT_LOG_INFO, "structure: %s %s %016llx", what, set.c_str(), (unsigned long long)crc);
}

// A set no other set inherits from (an agent's run-time set - nearly every key made or removed
// after New Game): only its own remembered answers go; the others' stay (every set's went before:
// the update's trigger / footstep / style lists and the drawing's key caches were then made again
// from scratch at the opening's shot changes - frames of 0.25 - 0.4 s on the Vita). The caches of
// keys found still see the change (generation). TOMI_KEY_FLUSH_ALL=1: every set's, as before.
void PropertySet::key_list_changed() {
    static const bool all = getenv("TOMI_KEY_FLUSH_ALL") != nullptr;
    own_shape_++;
    if (!all && cache_ && !cache_->inherited(name)) {
        memo_.clear();   // (its parents are the same: has_parent's answers stay)
        cache_->bump_shape();
        return;
    }
    structure_changed();
}

bool PropCache::inherited(const std::string &name) const {
    static const bool check = getenv("TOMI_INHERIT_CHECK") != nullptr;   // (debug: the count against every set's parents)
    const bool is = inherit_count_.count(name) != 0;
    if (check) {
        bool real = false;
        for (const auto &kv : sets_)
            for (const auto &p : kv.second->parents) real = real || lower(p) == name;
        if (real != is) plat_log(PLAT_LOG_ERROR, "inherit check: '%s' counted %d, really %d", name.c_str(), is, real);
    }
    return is;
}

void ParentList::count_one(const std::string &p, int d) {
    if (!cache_) return;
    cache_->inherit_moves_++;
    auto &m = cache_->inherit_count_;
    auto it = m.emplace(lower(p), 0).first;
    if ((it->second += d) <= 0) m.erase(it);
}

const std::vector<uint8_t> *PropertySet::written() const {
    const Written *w = written_.get();
    return w && w->good && w->parents == parents.changes() && w->version == version && w->flags == flags && w->origin == origin ? &w->bytes : nullptr;
}

const std::vector<uint8_t> &PropertySet::keep_written(std::vector<uint8_t> bytes) const {
    if (!written_) written_ = std::make_unique<Written>();
    *written_ = {std::move(bytes), true, parents.changes(), version, flags, origin};
    return written_->bytes;
}

void PropertySet::touch() {
    if (written_) written_->good = false;
    if (cache_ && touch_epoch_ != cache_->epoch_) {
        touch_epoch_ = cache_->epoch_;
        cache_->dirty_.push_back(this);
    }
}

PropertySet::Key &PropertySet::create(uint64_t crc, const std::string &type) {
    touch();
    Key *k = find_local(crc);
    if (!k) {
        keys_.push_back({crc, "", default_value(type)});
        k = &keys_.back();
        key_list_changed();
        struct_log("key made", name, crc);
    } else if (k->value.type != type) {
        k->value = default_value(type);
    }
    dirty = true;
    return *k;
}

void PropertySet::set(uint64_t crc, const MetaValue &v) {
    touch();
    if (Key *k = find_local(crc)) k->value = v;
    else { keys_.push_back({crc, "", v}); key_list_changed(); struct_log("key set", name, crc); }
    dirty = true;
    if (cache_) cache_->key_changed(this, crc);   // KeyInfo::SetValue -> MarkKeyModified
}

bool PropertySet::remove(uint64_t crc) {
    for (size_t i = 0; i < keys_.size(); i++)
        if (keys_[i].crc == crc) {
            touch();
            keys_.erase(keys_.begin() + i);
            key_list_changed();
            struct_log("key removed", name, crc);
            dirty = true;
            if (cache_) cache_->key_changed(this, crc);
            return true;
        }
    return false;
}

void PropertySet::clear_keys() {
    structure_changed();
    struct_log("keys cleared", name, 0);
    touch();
    std::vector<Key> old;
    old.swap(keys_);
    dirty = true;
    if (cache_)
        for (const auto &k : old) cache_->key_changed(this, k.crc);
}

void PropertySet::assign(const MetaValue &v, bool notify) {
    if (notify) {
        structure_changed();
        struct_log("assigned", name, 0);
    }
    touch();
    keys_.clear();
    parents.clear();
    if (const MetaValue *ver = v.member("mPropVersion")) version = (int)ver->i;
    if (const MetaValue *fl = v.member("mPropertyFlags"))
        if (const MetaValue *f = fl->member("mFlags")) flags = (uint32_t)f->i;
    if (const MetaValue *pl = v.member("mParentList"))
        for (const auto &h : pl->items) parents.push_back(lower(h.s));
    size_t base = v.nmembers();
    for (size_t k = 0; k < v.keys.size(); k++)
        keys_.push_back({v.keys[k], v.names[base + k], v.items[base + k]});
    dirty = false;
}

MetaValue default_value(const std::string &type) {
    MetaValue v;
    v.type = type;
    if (type == "float" || type == "double") { v.kind = MetaValue::Float; return v; }
    if (type == "bool") { v.kind = MetaValue::Bool; return v; }
    if (type == "String") { v.kind = MetaValue::Str; return v; }
    if (type == "Symbol") { v.kind = MetaValue::Sym; return v; }
    if (type.compare(0, 7, "Handle<") == 0 || type.compare(0, 11, "HandleLock<") == 0) {
        v.kind = MetaValue::Handle;
        return v;
    }
    if (type == "Vector2" || type == "Vector3" || type == "Vector4" || type == "Quaternion") {
        v.kind = MetaValue::List;
        v.items.resize(type == "Vector2" ? 2 : type == "Vector3" ? 3 : 4);
        for (auto &f : v.items) { f.kind = MetaValue::Float; f.type = "float"; }
        if (type == "Quaternion") v.items[3].f = 1;
        return v;
    }
    const MetaTypeDef *td = meta_type(type);
    if (td && td->count > 0) {                       // a class: its members' defaults
        v.kind = MetaValue::Object;
        const MetaMemberDef *m = meta_members(td);
        for (int i = 0; i < td->count; i++) {
            v.names.push_back(m[i].name);
            v.items.push_back(default_value(m[i].type));
        }
        return v;
    }
    v.kind = MetaValue::Int;                         // integers and enums
    return v;
}

// ---- cache -----------------------------------------------------------------------------------

PropertySet *PropCache::get(const std::string &name) {
    std::string key = lower(name);
    auto it = sets_.find(key);
    if (it != sets_.end()) return it->second.get();
    std::vector<uint8_t> buf;
    if (!res_.load(key, buf)) return nullptr;
    MetaReader r;
    MetaValue v;
    if (!r.parse(buf.data(), buf.size(), "PropertySet", v)) {
        plat_log(PLAT_LOG_WARN, "props: cannot read %s: %s", key.c_str(), r.error().c_str());
        return nullptr;
    }
    auto ps = std::make_unique<PropertySet>();
    ps->name = key;
    ps->cache_ = this;
    ps->parents.bind(this);
    if (g_shape_all) members_++;   // (else the drawing's copy finds it among the written ones: assign marks it)
    ps->origin = PropertySet::File;
    // A file loaded for the first time changes no answer found so far - any find that needed it
    // would have loaded it - so the memos stay (every set's went before: at LeChuck's "At last..."
    // the subtitles' first look at the preferences loaded two prefs_*.prop and the update rebuilt
    // its lists from scratch, r51f: a 335 ms frame). Its parents are now inherited from; the caches of
    // keys found are told. TOMI_LOAD_FLUSH_ALL=1: every memo goes, as before.
    ps->assign(v, false);
    PropertySet *raw = ps.get();
    sets_[key] = std::move(ps);
    static const bool flush_all = getenv("TOMI_LOAD_FLUSH_ALL") != nullptr;
    if (flush_all) bump();
    else bump_shape();
    struct_log("set loaded", key, 0);
    return raw;
}

PropertySet *PropCache::create(const std::string &name, bool *made, const std::string &heir) {
    std::string key = lower(name);
    static const bool flush_all = getenv("TOMI_MADE_FLUSH_ALL") != nullptr;
    const bool there = sets_.find(key) != sets_.end();
    bool fresh = !flush_all && !there && !inherited(key);
    if (!fresh && !flush_all && !there && !heir.empty()) {
        const auto h = sets_.find(lower(heir));
        fresh = h != sets_.end() && inherit_count_.at(key) == 1 && !inherited(h->first) &&
                std::find(h->second->parents.begin(), h->second->parents.end(), key) != h->second->parents.end();
    }
    auto &slot = sets_[key];
    if (made) *made = fresh;
    // One that is there already changes nothing by being asked for: who asked says what it changes
    // (parents_given, assign, replace_keys). The dock's 20 infected-hand effects come one after the
    // other on every arrival, and from the second visit on their run-time sets are still there: every
    // set's answers went with each, ~2 s at 4 frames a second on the Vita after arriving.
    // TOMI_AGAIN_FLUSH_ALL=1: every answer goes, as before.
    static const bool again_all = getenv("TOMI_AGAIN_FLUSH_ALL") != nullptr;
    if (fresh) bump_shape();
    else if (!there || flush_all || again_all) bump();
    struct_log(fresh ? "set made (new)" : there ? "set asked for again" : "set made", key, 0);
    if (!slot) {
        slot = std::make_unique<PropertySet>();
        slot->name = key;
        slot->cache_ = this;
        slot->parents.bind(this);
        // (the drawing's copy takes it over with the written ones; every set was compared for each new one)
        if (g_shape_all) members_++;
        slot->touch();
    }
    return slot.get();
}

void PropCache::parents_given(PropertySet *ps, bool made, bool same) {
    static const bool again_all = getenv("TOMI_AGAIN_FLUSH_ALL") != nullptr;
    if (!made && same && !again_all) return;   // (it was there, with these parents: nothing changed)
    if (!made) { bump(); return; }
    ps->memo_.clear();
    ps->parent_memo_.clear();
    ps->own_shape_++;
    bump_shape();
}

// MarkKeyModified (0x142c4): the change reaches a set that has a callback for the key when it is
// that set, or the set inherits the key from `ps` (no set in between has its own value).
void PropCache::key_changed(const PropertySet *ps, uint64_t crc) {
    for (auto &cb : callbacks_) {
        if (cb.crc != crc || cb.pending) continue;
        auto it = sets_.find(cb.set);
        if (it == sets_.end()) continue;
        const PropertySet *s = it->second.get();
        bool reach = s == ps;
        if (!reach && s->has_parent(ps->name, *this)) {
            const PropertySet *owner = nullptr;
            s->find(crc, *this, &owner);
            // after a set: the key comes from ps; after a removal: from ps or above it
            reach = !owner || owner == ps || ps->has_parent(owner->name, *this);
        }
        if (reach) cb.pending = pending_ = true;
    }
}

void PropCache::flush() {
    std::unordered_set<const PropertySet *> gone;   // (marked for the drawing's copy, now gone)
    for (auto it = sets_.begin(); it != sets_.end();) {
        auto o = it->second->origin;
        if (o == PropertySet::File || o == PropertySet::Runtime) {
            gone.insert(it->second.get());
            it = sets_.erase(it);
            bump();
            members_++;
        }
        else ++it;
    }
    if (!gone.empty())
        dirty_.erase(std::remove_if(dirty_.begin(), dirty_.end(), [&](const PropertySet *p) { return gone.count(p) != 0; }), dirty_.end());
}

bool PropCache::exists(const std::string &name) {
    return sets_.count(lower(name)) != 0 || res_.exists(name);
}

}  // namespace tt
