// The meta system: Telltale's reflection, as far as reading data files needs it.
//
// Every data file (.scene, .prop, .chore, ...) is a "meta stream": "ERTM", a table of
// (type CRC64, version CRC32), then the serialized object (docs/formats.md 2). How each type is
// written is decided by its MetaClassDescription in the original (iPad build, GameEngine/Meta*.cpp):
//   - a class without its own Serialize writes its members in order (Meta::MetaOperation_Serialize,
//     0x1e99cc); a member is skipped when its type's or its own flags have bit 0, and is wrapped in
//     a block (u32 size including itself) unless one of them has bit 1;
//   - intrinsics, String, Symbol, Handle, containers and some classes have their own code.
// The type table (kMetaTypes, meta_schema.inc) was dumped from the iPad build
// (tools/ghidra/DumpMetaDescs.java, tools/formats/gen_meta_schema.py).
//
// Reading produces a MetaValue tree; engine classes (Scene, PropertySet, ...) are built from it.
#pragma once

#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace tt {

uint64_t crc64(const char *s);   // CRC-64/ECMA-182 of the lower-cased string (Symbol, type names)
uint64_t crc64(const std::string &s);

// The name of a type or of a member: a pointer to a text that stays for good (the type tables', or one kept
// once per different text), so making, copying and comparing one costs next to nothing. (They were strings:
// a clip's 2,000 values each carried their type's name and four empty lists, and the dock's 2,090
// animations took the Vita 13.7 s to read, play5 log.) Read like a string.
class MetaName {
public:
    MetaName() = default;                                  // ""
    MetaName(const char *s) : p_(keep(s)) {}
    MetaName(const std::string &s) : p_(keep(s.c_str())) {}
    static MetaName of(const char *stays) { MetaName n; n.p_ = stays; return n; }   // (a text that is never freed: not looked up)
    const char *c_str() const { return p_; }
    std::string str() const { return p_; }
    operator std::string() const { return p_; }
    bool empty() const { return !*p_; }
    size_t size() const { return strlen(p_); }
    int compare(size_t at, size_t n, const char *s) const { return str().compare(at, n, s); }
    std::string substr(size_t at, size_t n = std::string::npos) const { return str().substr(at, n); }
    bool operator==(const char *s) const { return p_ == s || strcmp(p_, s) == 0; }
    bool operator==(const MetaName &o) const { return *this == o.p_; }
    bool operator==(const std::string &s) const { return s == p_; }
    template <class T> bool operator!=(const T &o) const { return !(*this == o); }
private:
    static const char *keep(const char *s);
    const char *p_ = "";
};

struct MetaPlan;   // how a type is read (meta.cpp), worked out once
// ... kept with whatever names the type; one for each of the two sets of layouts (meta_use_pc_layouts)
struct MetaPlanSlot {
    mutable std::atomic<const MetaPlan *> plan[2]{};
};

struct MetaMemberDef {
    const char *name, *type;
    uint32_t flags;
    MetaPlanSlot slot{};
};

struct MetaTypeDef {
    const char *name;
    uint32_t flags;          // bit 0: never serialized, bit 1: no block around it
    int custom;              // has its own Serialize in the original
    int first, count;        // into the member table
    int size;                // sizeof in the iPad build (0: unknown)
    const MetaMemberDef *members = nullptr;   // own member list (the PC build's layouts), else kMetaMembers[first]
    MetaPlanSlot slot{};
};

enum : uint32_t { kMetaFlagSkip = 1, kMetaFlagNoBlock = 2 };

const MetaTypeDef *meta_type(const std::string &name);
const MetaTypeDef *meta_type_ipad(const std::string &name);   // the iPad's layout, whatever is mounted
// The PC 2011 build's layouts for the classes that differ (meta_schema_pc.inc): on while PC data
// (version 8 archives) is mounted
void meta_use_pc_layouts(bool on);
bool meta_pc_layouts();
const MetaTypeDef *meta_type_by_crc(uint64_t crc);   // also Telltale's spelling (no "std::")
const MetaMemberDef *meta_members(const MetaTypeDef *t);

// A value read from a meta stream.
struct MetaValue {
    enum Kind : uint8_t { Nil, Int, Float, Bool, Str, Sym, Handle, List, Pairs, Object, Props };
    Kind kind = Nil;
    MetaName type;                  // the type it was read as
    int64_t i = 0;                  // Int; Sym: the CRC64 (bit pattern)
    double f = 0;                   // Float
    std::string s;                  // Str / Handle (file name) / Sym debug string (empty in shipped data)
    std::vector<MetaValue> items;   // List; Pairs (key, value, key, value ...); Object members;
                                    // Props: the PropertySet members, then the key values
    std::vector<MetaName> names;    // Object / Props: member names (Props keys: their debug names, mostly "")
    std::vector<uint64_t> keys;     // Props: key CRC64s, for items[i + nmembers()]

    const MetaValue *member(const char *name) const;   // Object / Props members by name
    size_t nmembers() const { return items.size() - keys.size(); }
    const MetaValue *key(uint64_t crc) const;          // Props value by key CRC64
    uint64_t sym() const { return (uint64_t)i; }
};

class MetaReader {
public:
    // Parses a whole file as type `top`; false + error() on any inconsistency. problems() lists
    // block-size mismatches that were recovered from (should stay empty).
    bool parse(const uint8_t *data, size_t size, const std::string &top, MetaValue &out);
    // Only the members of `top` (what its generic part writes first), e.g. a Chore's header
    // without its resources and agents.
    bool parse_head(const uint8_t *data, size_t size, const std::string &top, MetaValue &out);
    const std::string &error() const { return error_; }
    const std::vector<std::string> &problems() const { return problems_; }

    // An animation's Transform values left as the bytes they are in the file, for a reader that wants the
    // numbers only (anim/pose.cpp load_clip): a constant one as "mValue", Str: 7 floats (rotation x y
    // z w, position x y z); CompressedKeys<Transform>'s "mSamples", Str: per key those 7 and its time (no
    // "mTimes"). As trees they were 9 of every 10 values of the clips (12 a Transform).
    // KeyframedValue<Transform>'s "mSamples": the same, 32 bytes a key. In chapter 1 only the walk and the run are made of those, in chapter 2
    // most animations are: as trees 2.4 GB for all of them, 48 MB for the largest one (Morgan and De Singe), on the Vita's heap of 200.
    bool raw_transforms = false;

    // (type CRC, version CRC) table from the file header
    std::vector<std::pair<uint64_t, uint32_t>> classes;

private:
    friend struct DialogReader;   // meta_dialog.cpp
    bool read(const std::string &type, MetaValue &v);
    bool read(const MetaPlan &p, MetaValue &v);
    bool read_named(const std::string &type, MetaValue &v);   // the classes with a serializer of their own, by name
    bool read_dialog(const std::string &type, MetaValue &v, bool &handled);   // meta_dialog.cpp
    bool generic(const MetaTypeDef *t, MetaValue &v);
    bool raw_samples(const MetaTypeDef *sample, MetaValue &v);
    bool block_begin(size_t &end);
    void block_end(size_t end, const char *what);
    bool fail(const std::string &e) { if (error_.empty()) error_ = e; return false; }
    bool u32(uint32_t &v);
    bool i32(int32_t &v);
    bool string(std::string &s);
    bool symbol(MetaValue &v);
    bool property_set(MetaValue &v);
    bool scene(MetaValue &v);

    // meta_anim.cpp: chores, animations, skeletons and the animation value classes
    bool read_anim(const std::string &type, MetaValue &v, bool &ok);
    bool animation(MetaValue &v);
    bool anim_value(const std::string &type, MetaValue &v);
    bool chore(MetaValue &v);
    bool chore_resource(MetaValue &v);
    bool dependency_loader(MetaValue &v);
    bool skeleton(MetaValue &v);

    // meta_render.cpp: meshes and textures
    bool read_render(const std::string &type, MetaValue &v, bool &ok);
    bool d3dmesh(MetaValue &v);
    bool d3dmesh_pc(MetaValue &v, uint32_t flags);   // the PC 2011 build: separate vertex streams
    bool triangle_set(MetaValue &v);
    bool index_buffer(MetaValue &v);
    bool vertex_buffer(MetaValue &v);
    bool t3texture(MetaValue &v);
    bool u8(uint32_t &v);
    bool u16(uint32_t &v);
    bool bytes(size_t n, MetaValue &v);
    static MetaValue &add(MetaValue &obj, const char *name);

    const uint8_t *d_ = nullptr;
    size_t n_ = 0, p_ = 0;
    bool head_only_ = false;
    std::string error_;
    std::vector<std::string> problems_;
};

}  // namespace tt
