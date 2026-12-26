// Chores (.chore), animations (.anm), skeletons (.skl) and the animation value classes they
// hold: the class-specific serializers of the iPad build (docs/formats.md 2.1), on top of the
// generic meta-stream reader in meta.cpp. MetaReader::read() hands these types here first.
//
// Values are kept as read: compressed key buffers (bit-packed, not decoded yet) as raw bytes in
// MetaValue::s, everything else as MetaValue trees.
#include <cstring>

#include "meta.h"

namespace tt {

namespace {

bool starts_with(const std::string &s, const char *p) { return s.compare(0, strlen(p), p) == 0; }

// Classes whose SerializeIn reads "u8 size (0xff: u16 size follows), bytes" for the keys, then
// CompressedTimeKeys the same way (0x1fdb08, 0x1fc394, 0x1feecc, 0x1fb92c; time keys 0x1fd590).
const char *const kPackedKeys[] = {"CompressedTransformKeys", "CompressedQuaternionKeys2",
                                   "CompressedVector3Keys2", "CompressedPhonemeKeys"};

}  // namespace

bool MetaReader::u8(uint32_t &v) {
    if (n_ - p_ < 1) return fail("read past end");
    v = d_[p_++];
    return true;
}
bool MetaReader::u16(uint32_t &v) {
    if (n_ - p_ < 2) return fail("read past end");
    v = d_[p_] | d_[p_ + 1] << 8;
    p_ += 2;
    return true;
}
bool MetaReader::bytes(size_t n, MetaValue &v) {
    if (n > n_ - p_) return fail("read past end");
    v.kind = MetaValue::Str;
    v.type = MetaName::of("bytes");
    v.s.assign((const char *)d_ + p_, n);
    p_ += n;
    return true;
}

// Appends a member. Callers reserve() the object first (reserve_object) so that references to
// earlier members stay valid.
MetaValue &MetaReader::add(MetaValue &obj, const char *name) {
    obj.names.push_back(MetaName::of(name));   // (always a text of the program)
    obj.items.emplace_back();
    return obj.items.back();
}

static void reserve_object(MetaValue &v, size_t n = 32) {
    v.items.reserve(n);
    v.names.reserve(n);
}

// Returns true when `t` is one of the types of this file; `ok` is then the result of reading it.
bool MetaReader::read_anim(const std::string &t, MetaValue &v, bool &ok) {
    if (t == "Animation" || t == "Procedural_LookAt") {   // Procedural_LookAt 0x1f7880: Animation's
        ok = animation(v);
        v.type = t;
        return true;
    }
    if (t == "Chore") { ok = chore(v); return true; }
    if (t == "ChoreResource") { ok = chore_resource(v); return true; }
    if (t == "Skeleton") { ok = skeleton(v); return true; }
    if (t == "Procedural_LookAt_Value") {                 // 0x1f780c: writes nothing
        v.kind = MetaValue::Object;
        ok = true;
        return true;
    }
    if (t == "HandleBase") {                              // HandleBase::MetaOperation_Serialize 0x202a84
        v.kind = MetaValue::Handle;
        ok = string(v.s);
        return true;
    }
    if (t == "SingleVector3Value") {                      // 0x2014f4: u32; 0xffffffff -> Vector3, else packed
        uint32_t x;
        if (!(ok = u32(x))) return true;
        if (x == 0xffffffffu) ok = read("Vector3", v);
        else { v.kind = MetaValue::Int; v.i = x; }
        v.type = t;
        return true;
    }
    if (starts_with(t, "DependencyLoader<")) {            // DependencyLoader<true> 0xbe5e0
        ok = dependency_loader(v);
        v.type = t;
        return true;
    }
    return false;
}

// Animation::MetaOperation_Serialize (0x1f139c): the members (mValues is skipped), then a block:
//   int nvalues;
//   mVersion < 4:  int ntypes; per type its class (String if mVersion 0, else Symbol), int n and
//                  n values;
//   mVersion >= 4: int buffer size, int ntypes; per type (Symbol class, u16 n, u16 flags); then
//                  the values of each type in that order;
//   mVersion > 2:  per value an int (its mFlags);
//   mVersion > 1:  u16 nbytes; 0 -> per value a Symbol (its mName), else nbytes of bit-packed
//                  symbols (SymbolTable::ReadSymbol; kept as raw bytes).
// Each value is read by its class's SerializeIn (anim_value).
bool MetaReader::animation(MetaValue &v) {
    reserve_object(v);
    if (!generic(meta_type("Animation"), v)) return false;
    const MetaValue *mv = v.member("mVersion");
    int64_t version = mv ? mv->i : 0;
    size_t end;
    int32_t nvalues;
    if (!block_begin(end) || !i32(nvalues) || nvalues < 0 || (size_t)nvalues > n_ - p_)
        return fail("bad animation value count");
    MetaValue &values = add(v, "mValues");
    values.kind = MetaValue::List;
    values.type = "DCArray<Ptr<AnimationValueInterfaceBase>>";
    values.items.reserve(nvalues);
    if (version < 4) {
        int32_t ntypes;
        if (!i32(ntypes) || ntypes < 0) return fail("bad animation type count");
        for (int32_t k = 0; k < ntypes; k++) {
            std::string cls;
            if (version == 0) {
                if (!string(cls)) return false;
            } else {
                MetaValue s;
                if (!symbol(s)) return false;
                const MetaTypeDef *td = meta_type_by_crc(s.sym());
                if (!td) return fail("unknown animation value class");
                cls = td->name;
            }
            int32_t n;
            if (!i32(n) || n < 0 || (size_t)n > n_ - p_) return fail("bad animation value count");
            for (int32_t j = 0; j < n; j++) {
                values.items.emplace_back();
                if (!anim_value(cls, values.items.back())) return false;
            }
        }
    } else {
        int32_t bufsize, ntypes;
        if (!i32(bufsize) || !i32(ntypes) || ntypes < 0 || (size_t)ntypes > n_ - p_)
            return fail("bad animation type count");
        struct T { std::string cls; uint32_t n, flags; };
        std::vector<T> types(ntypes);
        for (auto &ty : types) {
            MetaValue s;
            if (!symbol(s) || !u16(ty.n) || !u16(ty.flags)) return false;
            const MetaTypeDef *td = meta_type_by_crc(s.sym());
            if (!td) return fail("unknown animation value class");
            ty.cls = td->name;
        }
        for (const auto &ty : types)
            for (uint32_t j = 0; j < ty.n; j++) {
                values.items.emplace_back();
                if (!anim_value(ty.cls, values.items.back())) return false;
            }
    }
    if (values.items.size() != (size_t)nvalues)
        problems_.push_back("animation: " + std::to_string(values.items.size()) + " values, header says " +
                            std::to_string(nvalues));
    if (version > 1) {
        for (auto &val : values.items) {   // a value's mFlags / mName: appended to its object
            if (val.kind != MetaValue::Object) {   // a plain value (SingleValue<T>): wrap it
                MetaValue o;
                o.kind = MetaValue::Object;
                o.type = val.type;
                o.names.push_back(MetaName::of("mValue"));
                o.items.push_back(std::move(val));
                val = std::move(o);
            }
        }
        if (version != 2)
            for (auto &val : values.items) {
                int32_t f;
                if (!i32(f)) return false;
                MetaValue &m = add(val, "mFlags");
                m.kind = MetaValue::Int;
                m.type = MetaName::of("int");
                m.i = f;
            }
        uint32_t nb;
        if (!u16(nb)) return false;
        if (nb == 0) {
            for (auto &val : values.items)
                if (!symbol(add(val, "mName"))) return false;
        } else if (!bytes(nb, add(v, "mValueNamesPacked"))) {
            return false;
        }
    }
    block_end(end, "Animation values");
    return true;
}

// AnimationValueInterfaceBase::SerializeIn (virtual; the base, 0xc7dbc, runs the class's
// Serialize). The compressed classes have their own:
//   packed keys (kPackedKeys): u8/u16 size + bytes, then CompressedTimeKeys likewise;
//   CompressedVertexPositionKeys / NormalKeys (0x200630, 0x1ffc2c): u16 size + bytes, u16, u16,
//     then CompressedTimeKeys;
//   CompressedKeys<T> (0x42f630 ...): u16 n; n x (T, float time); (n + 3) / 4 bytes of 2-bit
//     interpolation modes. T = bool is a raw byte 0/1 there (PerformMetaSerialize<unsigned char>).
bool MetaReader::anim_value(const std::string &t, MetaValue &v) {
    v.type = t;
    if (raw_transforms && (t == "Transform" || t == "SingleValue<Transform>")) {   // (its two members have no blocks)
        const bool ok = bytes(28, v);
        v.type = MetaName::of("Transform");
        return ok;
    }
    reserve_object(v, 6);   // (at most four of its own, then mFlags and mName)
    auto sized8 = [&](MetaValue &out) {
        uint32_t n;
        if (!u8(n)) return false;
        if (n == 0xff && !u16(n)) return false;
        return bytes(n, out);
    };
    for (const char *pk : kPackedKeys)
        if (t == pk) {
            v.kind = MetaValue::Object;
            return sized8(add(v, "mKeys")) && sized8(add(v, "mTimeKeys"));
        }
    if (t == "CompressedVertexPositionKeys" || t == "CompressedVertexNormalKeys") {
        v.kind = MetaValue::Object;
        uint32_t n, a, b;
        if (!u16(n) || !bytes(n, add(v, "mKeys")) || !u16(a) || !u16(b)) return false;
        MetaValue &ma = add(v, "mA"), &mb = add(v, "mB");   // two u16 (+0x50, +0x52; meaning not known yet)
        ma.kind = mb.kind = MetaValue::Int;
        ma.i = a;
        mb.i = b;
        return sized8(add(v, "mTimeKeys"));
    }
    if (starts_with(t, "CompressedKeys<")) {
        std::string vt = t.substr(15, t.size() - 16);
        if (vt == "bool") vt = "unsigned_char";
        uint32_t n;
        if (!u16(n)) return false;
        v.kind = MetaValue::Object;
        if (raw_transforms && vt == "Transform")
            return bytes((size_t)n * 32, add(v, "mSamples")) && bytes((n + 3) / 4, add(v, "mInterpolation"));
        MetaValue &vals = add(v, "mSamples");
        MetaValue &times = add(v, "mTimes");
        vals.kind = times.kind = MetaValue::List;
        vals.items.resize(n);
        times.items.resize(n);
        for (uint32_t k = 0; k < n; k++)
            if (!read(vt, vals.items[k]) || !read("float", times.items[k])) return false;
        return bytes((n + 3) / 4, add(v, "mInterpolation"));
    }
    // KeyframedValue<T> (KeyFramedValueSerializer 0x1f7248: its fast path reads the generic
    // layout), SingleValue<T> (the T), SingleVector3Value, ...: the class's Serialize
    return read(t, v);
}

// Chore::MetaOperation_Serialize (0x205788): the members, then mNumResources ChoreResource and
// mNumAgents ChoreAgent (generic), each by its own serializer with no block around it.
bool MetaReader::chore(MetaValue &v) {
    reserve_object(v);
    if (!generic(meta_type("Chore"), v)) return false;
    const MetaValue *nr = v.member("mNumResources"), *na = v.member("mNumAgents");
    int64_t nres = nr ? nr->i : 0, nag = na ? na->i : 0;
    if (nres < 0 || nag < 0 || (size_t)(nres + nag) > n_ - p_) return fail("bad chore counts");
    MetaValue &res = add(v, "mResources");
    res.kind = MetaValue::List;
    res.type = "DCArray<Ptr<ChoreResource>>";
    res.items.resize((size_t)nres);
    for (auto &r : res.items)
        if (!read("ChoreResource", r)) return false;
    MetaValue &ag = add(v, "mAgents");
    ag.kind = MetaValue::List;
    ag.type = "DCArray<Ptr<ChoreAgent>>";
    ag.items.resize((size_t)nag);
    for (auto &a : ag.items)
        if (!read("ChoreAgent", a)) return false;
    return true;
}

// ChoreResource::MetaOperation_Serialize (0x2113e0): the members; when mbEmbedded the object
// follows: its class and the class it is used as (each a String if mVersion is 0, else a
// Symbol), then the object by its class's Serialize. Ch. 1: Procedural_LookAt only.
bool MetaReader::chore_resource(MetaValue &v) {
    reserve_object(v);
    if (!generic(meta_type("ChoreResource"), v)) return false;
    const MetaValue *emb = v.member("mbEmbedded");
    if (!emb || !emb->i) return true;
    const MetaValue *mv = v.member("mVersion");
    std::string cls[2];
    for (auto &c : cls) {
        if (mv && mv->i == 0) {
            if (!string(c)) return false;
        } else {
            MetaValue s;
            if (!symbol(s)) return false;
            const MetaTypeDef *td = meta_type_by_crc(s.sym());
            if (!td) return fail("unknown embedded resource class");
            c = td->name;
        }
    }
    MetaValue &o = add(v, "mEmbedded");
    if (!read(cls[0], o)) return false;
    MetaValue &b = add(v, "mEmbeddedAs");
    b.kind = MetaValue::Str;
    b.type = "String";
    b.s = cls[1];
    return true;
}

// DependencyLoader<true>::MetaOperation_Serialize (0xbe5e0): bool ('0'/'1'); when true
// ReadHeapObjPtrToBase<DCArray<String>> (0xb7744): the object's class (Symbol), then the object.
// (No Ch. 1 chore has one.)
bool MetaReader::dependency_loader(MetaValue &v) {
    uint32_t b;
    if (!u8(b)) return false;
    v.kind = MetaValue::List;
    if (b != '1') return true;
    MetaValue s;
    if (!symbol(s)) return false;
    const MetaTypeDef *td = meta_type_by_crc(s.sym());
    if (!td) return fail("unknown dependency list class");
    MetaValue list;
    if (!read(td->name, list)) return false;
    v.items = std::move(list.items);
    return true;
}

// Skeleton: no own Serialize; its one member (offset 4, a DCArray<Skeleton::Entry>) is set up
// inline in MetaClassDescription_Typed<Skeleton>::GetMetaClassDescription (0x64bf0), which the
// schema dump did not run - so it is spelled out here: a block with the entries.
bool MetaReader::skeleton(MetaValue &v) {
    reserve_object(v);
    v.kind = MetaValue::Object;
    v.type = "Skeleton";
    size_t end;
    if (!block_begin(end) || !read("DCArray<Skeleton::Entry>", add(v, "mEntries"))) return false;
    block_end(end, "mEntries");
    return true;
}

}  // namespace tt
