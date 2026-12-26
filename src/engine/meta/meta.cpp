#include "meta.h"

#include <cstring>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace tt {

#include "meta_schema.inc"

// ---- CRC64 ---------------------------------------------------------------------------------

namespace {
struct Crc64Table {
    uint64_t t[256];
    Crc64Table() {
        const uint64_t poly = 0x42F0E1EBA9EA3693ull;
        for (int i = 0; i < 256; i++) {
            uint64_t c = (uint64_t)i << 56;
            for (int k = 0; k < 8; k++) c = (c & (1ull << 63)) ? (c << 1) ^ poly : c << 1;
            t[i] = c;
        }
    }
};
const Crc64Table kCrc;
}  // namespace

uint64_t crc64(const char *s) {
    uint64_t c = 0;
    for (; *s; s++) {
        unsigned char b = (unsigned char)*s;
        if (b >= 'A' && b <= 'Z') b += 32;
        c = kCrc.t[((c >> 56) ^ b) & 255] ^ (c << 8);
    }
    return c;
}
uint64_t crc64(const std::string &s) { return crc64(s.c_str()); }

// ---- type table ------------------------------------------------------------------------------

namespace {
struct Index {
    std::unordered_map<std::string, const MetaTypeDef *> by_name;
    std::unordered_map<uint64_t, const MetaTypeDef *> by_crc;
    Index() {
        for (const auto &t : kMetaTypes) {
            by_name[t.name] = &t;
            std::string n = t.name;
            by_crc[crc64(n)] = &t;
            // Telltale writes container types without "std::" (Map<String,String,less<String>>)
            std::string m;
            for (size_t i = 0; i < n.size(); i++) {
                if (n.compare(i, 5, "std::") == 0) { i += 4; continue; }
                m += n[i];
            }
            by_crc.emplace(crc64(m), &t);
            // intrinsics are spelled with spaces (unsigned_int -> "unsigned int")
            std::string sp = n;
            for (auto &ch : sp) if (ch == '_') ch = ' ';
            by_crc.emplace(crc64(sp), &t);
        }
    }
};
const Index &index() { static Index i; return i; }
}  // namespace

#include "meta/meta_schema_pc.inc"

namespace {
bool g_pc_layouts = false;
const MetaTypeDef kPcTypes[] = {
    TOMI_PC_TYPES
};
const MetaTypeDef *pc_type(const std::string &name) {
    if (!g_pc_layouts) return nullptr;
    for (const auto &t : kPcTypes) if (name == t.name) return &t;
    return nullptr;
}
}  // namespace

void meta_use_pc_layouts(bool on) { g_pc_layouts = on; }
bool meta_pc_layouts() { return g_pc_layouts; }

const MetaTypeDef *meta_type_ipad(const std::string &name) {
    auto it = index().by_name.find(name);
    return it == index().by_name.end() ? nullptr : it->second;
}
const MetaTypeDef *meta_type(const std::string &name) {
    if (const MetaTypeDef *p = pc_type(name)) return p;
    auto it = index().by_name.find(name);
    return it == index().by_name.end() ? nullptr : it->second;
}
const MetaTypeDef *meta_type_by_crc(uint64_t crc) {
    auto it = index().by_crc.find(crc);
    if (it != index().by_crc.end())
        if (const MetaTypeDef *p = pc_type(it->second->name)) return p;
    return it == index().by_crc.end() ? nullptr : it->second;
}
const MetaMemberDef *meta_members(const MetaTypeDef *t) { return t->members ? t->members : &kMetaMembers[t->first]; }

const MetaValue *MetaValue::member(const char *name) const {
    for (size_t i = 0; i < names.size() && i < nmembers(); i++)
        if (names[i] == name) return &items[i];
    return nullptr;
}

const MetaValue *MetaValue::key(uint64_t crc) const {
    for (size_t k = 0; k < keys.size(); k++)
        if (keys[k] == crc) return &items[nmembers() + k];
    return nullptr;
}

// ---- reader ----------------------------------------------------------------------------------

namespace {

// Intrinsics (Meta::MetaSerialize_InitializeIntrinsics 0x1e9480) and enums stored as int.
struct Prim { const char *name; int size; char kind; };   // kind: i signed, u unsigned, f float, b bool
const Prim kPrims[] = {
    {"int", 4, 'i'}, {"long", 4, 'i'}, {"unsigned_int", 4, 'u'}, {"unsigned_long", 4, 'u'},
    {"float", 4, 'f'}, {"double", 8, 'f'}, {"bool", 1, 'b'}, {"char", 1, 'i'},
    {"unsigned_char", 1, 'u'}, {"short", 2, 'i'}, {"unsigned_short", 2, 'u'},
    {"unsigned_long_long", 8, 'u'}, {"long_long", 8, 'i'}, {"__int64", 8, 'i'},
    {"unsigned___int64", 8, 'u'},
    {"SoundReverbPreset", 4, 'i'},   // enum, no members and no class code: a 4-byte int (checked on the data)
};

const Prim *prim(const std::string &t) {
    for (const auto &p : kPrims) if (t == p.name) return &p;
    return nullptr;
}

template <int N> uint64_t little(const uint8_t *d) {
    uint64_t x = 0;
    for (int k = 0; k < N; k++) x |= (uint64_t)d[k] << (8 * k);
    return x;
}

// "Map<A,B<C,D>,E>" -> prefix "Map", args {"A", "B<C,D>", "E"}
bool split_template(const std::string &t, std::string &prefix, std::vector<std::string> &args) {
    size_t lt = t.find('<');
    if (lt == std::string::npos || t.back() != '>') return false;
    prefix = t.substr(0, lt);
    args.clear();
    int depth = 0;
    std::string cur;
    for (size_t i = lt + 1; i + 1 < t.size(); i++) {
        char c = t[i];
        if (c == '<') depth++;
        if (c == '>') depth--;
        if (c == ',' && depth == 0) { args.push_back(cur); cur.clear(); continue; }
        if (c == ' ' && cur.empty()) continue;
        cur += c;
    }
    args.push_back(cur);
    return true;
}

}  // namespace

// ---- how each type is read ---------------------------------------------------------------------
//
// A type's name decides how it is read, and that was found out again for every value: up to 60 names
// compared, the template's arguments cut apart, the type looked up - 90 % of the time of reading an
// animation. Now once per name; the names in the type tables remember it (MetaPlanSlot).
struct MetaPlan {
    enum Op : uint8_t { Primitive, Text, Symbol, Floats, Same, HandleOf, ListOf, PairsOf, ArrayOf, Members, Named };
    Op op = Named;
    MetaName name;
    const Prim *prim = nullptr;
    const MetaTypeDef *def = nullptr;   // Members: the class
    const MetaPlan *a = nullptr, *b = nullptr;   // the template's arguments
    int count = 0;                      // Floats, ArrayOf: how many; Members: how many a value has
    bool transform_samples = false;     // ListOf: the keys of a KeyframedValue<Transform> (MetaReader::raw_transforms)
    uint32_t flags = 0;                 // the type table's (0: not in it)
};

namespace {

std::recursive_mutex &plan_lock() { static std::recursive_mutex &m = *new std::recursive_mutex; return m; }

const MetaPlan *make_plan(const std::string &t);

const MetaPlan *plan_by_name(const std::string &t) {
    // (never freed: read by threads that are still running when the program ends)
    static std::unordered_map<std::string, const MetaPlan *> (&plans)[2] = *new std::unordered_map<std::string, const MetaPlan *>[1][2];
    std::lock_guard<std::recursive_mutex> g(plan_lock());
    auto &m = plans[g_pc_layouts ? 1 : 0];
    auto it = m.find(t);
    if (it != m.end()) return it->second;
    const MetaPlan *p = make_plan(t);
    return m[t] = p;
}

const MetaPlan &plan_of(const MetaPlanSlot &slot, const char *type) {
    std::atomic<const MetaPlan *> &s = slot.plan[g_pc_layouts ? 1 : 0];
    const MetaPlan *p = s.load(std::memory_order_acquire);
    if (!p) {
        p = plan_by_name(type);
        s.store(p, std::memory_order_release);
    }
    return *p;
}
const MetaPlan &plan_of(const MetaMemberDef &m) { return plan_of(m.slot, m.type); }
const MetaPlan &plan_of(const MetaTypeDef &t) { return plan_of(t.slot, t.name); }

// the classes that MetaReader::read_named knows by name, before and after the templates
bool named_first(const std::string &t) {
    static const char *const names[] = {
        "Animation", "Procedural_LookAt", "Chore", "ChoreResource", "Skeleton", "Procedural_LookAt_Value", "HandleBase",
        "SingleVector3Value", "D3DMesh", "D3DMesh::TriangleSet", "T3Texture", "ToolProps", "T3SamplerStateBlock", "PropertySet",
        "Scene", "StyleGuide", "ActingPaletteClass", "ActingPalette", "ActingOverridablePropOwner"};
    for (const char *n : names) if (t == n) return true;
    return t.compare(0, 17, "DependencyLoader<") == 0;
}
bool named_last(const std::string &t) {   // (meta_dialog.cpp)
    static const char *const names[] = {"UID::Generator", "DlgObjID", "LocalizeInfo", "DialogResource", "DialogBase", "VoiceData",
        "NoteCollection", "Note", "Dlg", "DlgChildSet", "DlgConditionSet", "DlgObjectProps", "DlgVisibilityConditions", "DlgNodeExchange"};
    for (const char *n : names) if (t == n) return true;
    return false;
}

// (in the order in which MetaReader::read asked: a name could answer to more than one)
const MetaPlan *make_plan(const std::string &t) {
    MetaPlan *p = new MetaPlan;
    p->name = MetaName(t);
    const MetaTypeDef *td = meta_type(t);
    p->flags = td ? td->flags : 0;
    std::string pre;
    std::vector<std::string> args;
    if ((p->prim = prim(t))) p->op = MetaPlan::Primitive;
    else if (t == "String") p->op = MetaPlan::Text;
    else if (t == "Symbol") p->op = MetaPlan::Symbol;
    else if (named_first(t)) p->op = MetaPlan::Named;
    else if (t == "Vector2" || t == "Vector3" || t == "Vector4" || t == "Quaternion") {
        // Vector3::MetaOperation_Serialize 0x11e6e8, Quaternion 0x11d870: the floats, no blocks
        p->op = MetaPlan::Floats;
        p->count = t == "Vector2" ? 2 : t == "Vector3" ? 3 : 4;
    } else if (split_template(t, pre, args) && ((pre == "Ptr" && args.size() == 1) || pre == "SingleValue")) {
        // Ptr<T> (PtrBase's serializer, as in DCArray<Ptr<ActingPaletteClass>> 0x18b310): the
        // pointed-to object itself, a new T when reading. SingleValue<T>: the value only
        p->op = MetaPlan::Same;
        p->a = plan_by_name(args[0]);
    } else if (pre == "Handle" || pre == "HandleLock") {   // HandleBase::MetaOperation_Serialize 0x202a84
        p->op = MetaPlan::HandleOf;
    } else if (pre == "DCArray" || pre == "DArray" || pre == "List" || pre == "Set" || pre == "Deque") {
        p->op = MetaPlan::ListOf;                           // DCArray<T>::MetaOperation_Serialize: int, elements
        p->a = plan_by_name(args[0]);
        p->transform_samples = args[0] == "KeyframedValue<Transform>::Sample" && p->a->op == MetaPlan::Members;
    } else if (pre == "Map" && args.size() >= 2) {          // Map<K,V>: int, (key, value) pairs
        p->op = MetaPlan::PairsOf;
        p->a = plan_by_name(args[0]);
        p->b = plan_by_name(args[1]);
    } else if (pre == "SArray" && args.size() == 2) {       // SArray<T,N>: N elements
        p->op = MetaPlan::ArrayOf;
        p->a = plan_by_name(args[0]);
        p->count = atoi(args[1].c_str());
    } else if (!named_last(t) && td) {
        // Classes with their own Serialize that is "generic + bookkeeping" (checked one by one in
        // the iPad build) take the generic path too.
        p->op = MetaPlan::Members;
        p->def = td;
    }
    return p;
}

}  // namespace

const char *MetaName::keep(const char *s) {
    if (!*s) return "";
    static std::unordered_set<std::string> &kept = *new std::unordered_set<std::string>;
    static std::mutex &m = *new std::mutex;
    std::lock_guard<std::mutex> g(m);
    return kept.insert(s).first->c_str();   // (a set's strings stay where they are)
}

bool MetaReader::u32(uint32_t &v) {
    if (n_ - p_ < 4) return fail("read past end");
    v = d_[p_] | d_[p_ + 1] << 8 | d_[p_ + 2] << 16 | (uint32_t)d_[p_ + 3] << 24;
    p_ += 4;
    return true;
}
bool MetaReader::i32(int32_t &v) {
    uint32_t u;
    if (!u32(u)) return false;
    v = (int32_t)u;
    return true;
}
bool MetaReader::string(std::string &s) {
    uint32_t len;
    if (!u32(len)) return false;
    if (len > n_ - p_) return fail("bad string length");
    s.assign((const char *)d_ + p_, len);
    p_ += len;
    return true;
}

// Symbol::MetaOperation_Serialize (0x10e250): u64 CRC64, then a DebugString (u32 length +
// chars; empty in the shipped files).
bool MetaReader::symbol(MetaValue &v) {
    uint32_t lo, hi;
    if (!u32(lo) || !u32(hi)) return false;
    v.kind = MetaValue::Sym;
    v.i = (int64_t)((uint64_t)hi << 32 | lo);
    return string(v.s);
}

// MetaStream::BeginBlock / EndBlock (0x1ec628 / 0x1ebfe8): u32 size counting itself.
bool MetaReader::block_begin(size_t &end) {
    size_t start = p_;
    uint32_t size;
    if (!u32(size)) return false;
    if (size < 4 || size > n_ - start) return fail("bad block size");
    end = start + size;
    return true;
}
void MetaReader::block_end(size_t end, const char *what) {
    if (p_ != end) {
        problems_.push_back(std::string(what) + ": block size " + std::to_string(end) + " != read " + std::to_string(p_));
        p_ = end;   // as the original does (EndBlock seeks to the block's end)
    }
}

bool MetaReader::parse_head(const uint8_t *data, size_t size, const std::string &top, MetaValue &out) {
    head_only_ = true;
    bool ok = parse(data, size, top, out);
    head_only_ = false;
    return ok;
}

bool MetaReader::parse(const uint8_t *data, size_t size, const std::string &top, MetaValue &out) {
    d_ = data; n_ = size; p_ = 0;
    error_.clear(); problems_.clear(); classes.clear();
    if (size < 8 || memcmp(data, "ERTM", 4) != 0) return fail("not an ERTM meta stream");
    p_ = 4;
    uint32_t nc;
    if (!u32(nc) || nc > 1000) return fail("bad class count");   // MetaStream::Open: at most 1000
    for (uint32_t i = 0; i < nc; i++) {
        uint32_t lo, hi, ver;
        if (!u32(lo) || !u32(hi) || !u32(ver)) return false;
        classes.push_back({(uint64_t)hi << 32 | lo, ver});
    }
    if (head_only_) {                     // the class's own members only, the rest is not read
        const MetaTypeDef *td = meta_type(top);
        if (!td) return fail("unknown type " + top);
        out.type = top;
        return generic(td, out);
    }
    if (!read(top, out)) return false;
    if (p_ != n_) problems_.push_back(std::to_string(n_ - p_) + " bytes left over");
    return true;
}

bool MetaReader::read(const std::string &t, MetaValue &v) { return read(*plan_by_name(t), v); }

bool MetaReader::read(const MetaPlan &p, MetaValue &v) {
    v.type = p.name;
    switch (p.op) {
    case MetaPlan::Primitive: {
        const Prim *pr = p.prim;
        if (n_ - p_ < (size_t)pr->size) return fail("read past end");
        const uint8_t *d = d_ + p_;
        const uint64_t x = pr->size == 4 ? little<4>(d) : pr->size == 1 ? d[0] : pr->size == 2 ? little<2>(d) : little<8>(d);
        p_ += pr->size;
        switch (pr->kind) {
        case 'f': {
            v.kind = MetaValue::Float;
            if (pr->size == 4) { uint32_t u = (uint32_t)x; float fl; memcpy(&fl, &u, 4); v.f = fl; }
            else { double db; memcpy(&db, &x, 8); v.f = db; }
            break;
        }
        case 'b': v.kind = MetaValue::Bool; v.i = x == '1'; break;   // MetaStream::serialize_bool: '0' / '1'
        case 'i':   // sign-extend
            v.kind = MetaValue::Int;
            v.i = pr->size == 8 ? (int64_t)x : (int64_t)(x << (64 - 8 * pr->size)) >> (64 - 8 * pr->size);
            break;
        default: v.kind = MetaValue::Int; v.i = (int64_t)x; break;
        }
        return true;
    }
    case MetaPlan::Text: v.kind = MetaValue::Str; return string(v.s);
    case MetaPlan::Symbol: return symbol(v);
    case MetaPlan::Floats:
        v.kind = MetaValue::List;
        v.items.resize((size_t)p.count);
        for (auto &e : v.items) {
            uint32_t u;
            float fl;
            e.type = MetaName::of("float");
            if (!u32(u)) return false;
            memcpy(&fl, &u, 4);
            e.kind = MetaValue::Float;
            e.f = fl;
        }
        return true;
    case MetaPlan::Same: return read(*p.a, v);
    case MetaPlan::HandleOf: v.kind = MetaValue::Handle; return string(v.s);
    case MetaPlan::ListOf: {
        int32_t cnt;
        if (!i32(cnt)) return false;
        if (cnt < 0 || (size_t)cnt > n_ - p_) return fail("bad element count for " + p.name.str());
        if (raw_transforms && p.transform_samples) {
            v.s.resize((size_t)cnt * 32);
            return raw_samples(p.a->def, v);
        }
        v.kind = MetaValue::List;
        v.items.resize((size_t)cnt);
        for (auto &e : v.items) if (!read(*p.a, e)) return false;
        return true;
    }
    case MetaPlan::PairsOf: {
        int32_t cnt;
        if (!i32(cnt)) return false;
        if (cnt < 0 || (size_t)cnt > n_ - p_) return fail("bad map count for " + p.name.str());
        v.kind = MetaValue::Pairs;
        v.items.resize(2 * (size_t)cnt);
        for (int32_t k = 0; k < cnt; k++)
            if (!read(*p.a, v.items[2 * (size_t)k]) || !read(*p.b, v.items[2 * (size_t)k + 1])) return false;
        return true;
    }
    case MetaPlan::ArrayOf:
        v.kind = MetaValue::List;
        v.items.resize((size_t)p.count);
        for (auto &e : v.items) if (!read(*p.a, e)) return false;
        return true;
    case MetaPlan::Members: return generic(p.def, v);
    case MetaPlan::Named: break;
    }
    return read_named(p.name, v);
}

// The classes whose serializer does more than write the members, each by its name (named_first,
// named_last: the lists above say which names come here).
bool MetaReader::read_named(const std::string &t, MetaValue &v) {
    bool ok;
    if (read_anim(t, v, ok)) return ok;              // chores, animations, skeletons (meta_anim.cpp)
    if (read_render(t, v, ok)) return ok;            // meshes, textures (meta_render.cpp)
    if (t == "PropertySet") return property_set(v);
    if (t == "Scene") return scene(v);
    // The acting classes' own serializers: the members, then counted lists of their parts -
    // StyleGuide (0x26010c, when its mFlags has bit 1): its palette classes; ActingPaletteClass
    // (0x2587ac): its palettes, then its palette groups; ActingPalette (0x253140): its resources.
    // The lists are kept as members named after the in-memory Ptr arrays.
    if (t == "StyleGuide" || t == "ActingPaletteClass" || t == "ActingPalette") {
        if (!generic(meta_type(t), v)) return false;
        auto list = [&](const char *name, const char *elem) {
            int32_t cnt;
            if (!i32(cnt)) return false;
            if (cnt < 0 || (size_t)cnt > n_ - p_) return fail(std::string("bad count for ") + name);
            MetaValue l;
            l.kind = MetaValue::List;
            l.items.resize((size_t)cnt);
            for (auto &e : l.items) if (!read(elem, e)) return false;
            v.names.push_back(MetaName::of(name));
            v.items.push_back(std::move(l));
            return true;
        };
        if (t == "StyleGuide") {
            const MetaValue *fl = v.member("mFlags");
            const MetaValue *f = fl ? fl->member("mFlags") : nullptr;
            return !(f && (f->i & 1)) || list("mPaletteClassPtrs", "ActingPaletteClass");
        }
        if (t == "ActingPaletteClass")
            return list("mPalettePtrs", "ActingPalette") && list("mPaletteGroupPtrs", "ActingPaletteGroup");
        return list("mResourcePtrs", "ActingResource");
    }
    if (t == "ActingOverridablePropOwner") {
        // its own serializer (0x24fe94): an optional marker 0xBEEFF00D followed by the members
        // (mSerializationFlags); then, unless flag 1 is set (no overridden values), the
        // "overridable values" PropertySet (fades, delays, priority, ranges of the acting resource)
        v.kind = MetaValue::Object;
        size_t at = p_;
        uint32_t marker = 0, flags = 0;
        if (!u32(marker)) return false;
        if (marker == 0xBEEFF00Du) {
            if (!u32(flags)) return false;
        } else {
            p_ = at;   // older stream: no marker, no members
        }
        MetaValue fl;
        fl.kind = MetaValue::Int;
        fl.i = flags;
        v.names.push_back("mSerializationFlags");
        v.items.push_back(fl);
        if (marker != 0xBEEFF00Du || !(flags & 1)) {
            MetaValue ps;
            if (!property_set(ps)) return false;
            v.names.push_back("mOverridableValues");
            v.items.push_back(std::move(ps));
        }
        return true;
    }
    bool handled;                         // dialog / language classes (meta_dialog.cpp)
    if (!read_dialog(t, v, handled)) return false;
    return handled ? true : fail("unknown type " + t);
}

bool MetaReader::generic(const MetaTypeDef *t, MetaValue &v) {
    v.kind = MetaValue::Object;
    v.type = MetaName::of(t->name);
    const MetaMemberDef *m = meta_members(t);
    if (v.items.capacity() == 0) { v.items.reserve((size_t)t->count); v.names.reserve((size_t)t->count); }
    for (int k = 0; k < t->count; k++) {
        const MetaPlan &p = plan_of(m[k]);
        const uint32_t f = m[k].flags | p.flags;
        if (f & kMetaFlagSkip) continue;
        v.names.push_back(MetaName::of(m[k].name));
        v.items.emplace_back();
        if (f & kMetaFlagNoBlock) {
            if (!read(p, v.items.back())) return false;
        } else {
            size_t end;
            if (!block_begin(end) || !read(p, v.items.back())) return false;
            block_end(end, m[k].name);
        }
    }
    return true;
}

// The keys of a KeyframedValue<Transform>, each into 32 of v.s's bytes: its value's 7 floats and its time (raw_transforms). The other members
// - how it goes on to the next key - are gone over: nobody asks for them.
bool MetaReader::raw_samples(const MetaTypeDef *sample, MetaValue &v) {
    v.kind = MetaValue::Str;
    const MetaMemberDef *m = meta_members(sample);
    for (size_t at = 0; at < v.s.size(); at += 32) {
        uint32_t found = 0;
        for (int k = 0; k < sample->count; k++) {
            const MetaPlan &p = plan_of(m[k]);
            const uint32_t f = m[k].flags | p.flags;
            if (f & kMetaFlagSkip) continue;
            size_t end = 0;
            if (!(f & kMetaFlagNoBlock) && !block_begin(end)) return false;
            // (Transform: its rotation and its position, no blocks around either)
            const bool time = strcmp(m[k].name, "mTime") == 0, value = strcmp(m[k].name, "mValue") == 0;
            const size_t n = time ? 4 : value ? 28 : p.op == MetaPlan::Primitive ? (size_t)p.prim->size : 0;
            if (n) {
                if (n_ - p_ < n) return fail("read past end");
                if (time || value) { memcpy(&v.s[at + (time ? 28 : 0)], d_ + p_, n); found |= time ? 1 : 2; }
                p_ += n;
            } else {
                MetaValue other;
                if (!read(p, other)) return false;
            }
            if (!(f & kMetaFlagNoBlock)) block_end(end, m[k].name);
        }
        if (found != 3) return fail("a key without its time or its value");
    }
    return true;
}

// PropertySet::MetaOperation_Serialize (0x1396a0): the members (mPropVersion, mPropertyFlags,
// mParentList), then a block: int groups; per group the value type (Symbol; a String when
// mPropVersion is 0) and int count; per entry the key Symbol and the value.
bool MetaReader::property_set(MetaValue &v) {
    if (!generic(meta_type("PropertySet"), v)) return false;
    const MetaValue *ver = v.member("mPropVersion");
    int64_t version = ver ? ver->i : 0;
    v.kind = MetaValue::Props;          // members first, then the keys (MetaValue::nmembers)
    size_t end;
    if (!block_begin(end)) return false;
    int32_t groups;
    if (!i32(groups) || groups < 0 || groups > 10000) return fail("bad property group count");
    for (int32_t g = 0; g < groups; g++) {
        const MetaPlan *plan;
        if (version != 0) {
            MetaValue ts;
            if (!symbol(ts)) return false;
            const MetaTypeDef *td = meta_type_by_crc(ts.sym());
            if (!td) return fail("unknown property value type " + std::to_string(ts.sym()));
            plan = &plan_of(*td);
        } else {
            std::string tname;
            if (!string(tname)) return false;
            plan = plan_by_name(tname);
        }
        int32_t cnt;
        if (!i32(cnt) || cnt < 0 || cnt > 100000) return fail("bad property count");
        for (int32_t k = 0; k < cnt; k++) {
            MetaValue key;
            if (!symbol(key)) return false;
            v.keys.push_back(key.sym());
            v.names.push_back(key.s);
            v.items.emplace_back();
            if (!read(*plan, v.items.back())) return false;
        }
    }
    // a set whose flags have 0x400 carries a second PropertySet here, read and thrown away
    // (0x1396a0; Ch. 1 chores' resource properties)
    const MetaValue *fl = v.member("mPropertyFlags");
    const MetaValue *flv = fl ? fl->member("mFlags") : nullptr;
    if (flv && (flv->i & 0x400)) {
        MetaValue extra;
        if (!property_set(extra)) return false;
    }
    block_end(end, "PropertySet keys");
    return true;
}

// Scene::MetaOperation_Serialize (0x32908c): the members, then
// LinkedList<Scene::AgentInfo>::OwnerSerialize (0x32fa5c): block { int n, n x AgentInfo }.
// AgentInfo's own Serialize is generic + bookkeeping (0x326f28).
bool MetaReader::scene(MetaValue &v) {
    if (!generic(meta_type("Scene"), v)) return false;
    size_t end;
    int32_t cnt;
    if (!block_begin(end) || !i32(cnt) || cnt < 0 || cnt > 100000) return fail("bad scene agent list");
    MetaValue agents;
    agents.kind = MetaValue::List;
    agents.type = "LinkedList<Scene::AgentInfo,0>";
    agents.items.resize(cnt);
    for (auto &a : agents.items) {
        a.type = "Scene::AgentInfo";
        if (!generic(meta_type("Scene::AgentInfo"), a)) return false;
    }
    block_end(end, "Scene agents");
    v.names.push_back("mAgentList");
    v.items.push_back(std::move(agents));
    return true;
}

}  // namespace tt
