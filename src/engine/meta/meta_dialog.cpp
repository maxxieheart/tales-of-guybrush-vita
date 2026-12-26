// Dialog and language data in meta streams: .dlg (DialogResource), .dlog (Dlg), .landb
// (LanguageDB), .langdb (LanguageDatabase). Python twin: tools/formats/metaread_dialog.py;
// docs/formats.md 2.
//
// In this build .dlg files are DialogResource (the dialog system the game's dialogs use) and
// .dlog files are Dlg (the newer node-based system; only two menu files).
//
// The classes here have their own Serialize; many are "generic + bookkeeping" and take the
// generic path in MetaReader::read (DialogBranch 0x280f54, DialogExchange 0x28d460, DialogItem
// 0x298944, DialogLine 0x2a16b0, Rule 0x3326b4, StyleGuideRef 0x25ecdc, LanguageDB 0x3c558c,
// LanguageDatabase 0x3bf3b4, LanguageResource 0x3c0320, LanguageResourceProxy 0x3c5178,
// TaskOwner 0x417cd0, DlgNode 0x2ffa38, DlgNodeChore 0x3035bc, DlgObjectPropsOwner 0x2d300c).
// The ones below read more than their members.
#include "meta.h"

namespace tt {

namespace {

const char *const kDialogElems[6] = {"DialogDialog", "DialogBranch", "DialogItem",
                                     "DialogExchange", "DialogLine", "DialogText"};

// A Flags member (an object with one int, mFlags) or a plain int
int64_t flags_of(const MetaValue &v, const char *name = "mFlags") {
    const MetaValue *f = v.member(name);
    if (!f) return 0;
    if (f->kind == MetaValue::Object) {
        const MetaValue *i = f->member("mFlags");
        return i ? i->i : 0;
    }
    return f->i;
}

void add(MetaValue &v, const char *name, MetaValue &&x) {
    v.names.push_back(MetaName::of(name));   // (always a text of the program)
    v.items.push_back(std::move(x));
}

}  // namespace

// Access to MetaReader's primitives for the readers below (declared a friend in meta.h).
struct DialogReader {
    MetaReader &r;

    bool count(int32_t &n, const char *what) {
        if (!r.i32(n)) return false;
        if (n < 0 || n > 100000) return r.fail(std::string("bad ") + what + " count");
        return true;
    }
    bool generic(const char *type, MetaValue &v) {
        const MetaTypeDef *td = meta_type(type);
        if (!td) return r.fail(std::string("unknown type ") + type);
        return r.generic(td, v);
    }
    // n x T after an int count, as a List named `name`
    bool list(MetaValue &v, const char *name, const char *type) {
        int32_t n;
        if (!count(n, name)) return false;
        MetaValue l;
        l.kind = MetaValue::List;
        l.items.resize(n);
        for (auto &e : l.items) if (!r.read(type, e)) return false;
        add(v, name, std::move(l));
        return true;
    }
    // ReadHeapObjPtrToBase<T> (0x2b7680): Symbol of the concrete class name, then the object
    bool heap_obj(MetaValue &o) {
        MetaValue cls;
        if (!r.symbol(cls)) return false;
        const MetaTypeDef *td = meta_type_by_crc(cls.sym());
        if (!td) return r.fail("unknown class in heap object " + std::to_string(cls.sym()));
        return r.read(td->name, o);
    }
    bool heap_list(MetaValue &v, const char *name) {
        int32_t n;
        if (!count(n, name)) return false;
        MetaValue l;
        l.kind = MetaValue::List;
        l.items.resize(n);
        for (auto &e : l.items) if (!heap_obj(e)) return false;
        add(v, name, std::move(l));
        return true;
    }
    // One member written the generic way (for types the schema dump has no member list for)
    bool member(MetaValue &v, const char *name, const char *type) {
        const MetaTypeDef *mt = meta_type(type);
        MetaValue x;
        if (mt && (mt->flags & kMetaFlagNoBlock)) {
            if (!r.read(type, x)) return false;
        } else {
            size_t end;
            if (!r.block_begin(end) || !r.read(type, x)) return false;
            r.block_end(end, name);
        }
        add(v, name, std::move(x));
        return true;
    }

    bool read(const std::string &t, MetaValue &v, bool &handled);
};

bool DialogReader::read(const std::string &t, MetaValue &v, bool &handled) {
    handled = true;
    v.kind = MetaValue::Object;
    v.type = t;
    // Types whose description is built inline in MetaClassDescription_Typed<T>::GetMetaClassDescription
    // (not in the dumped schema): UID::Generator 0x10fcf8 (int at +4), DlgObjID 0x16f90c (one member
    // at +0, a Symbol in the data), LocalizeInfo 0x16fb54 (Flags at +0).
    if (t == "UID::Generator") return member(v, "miNextUniqueID", "int");
    if (t == "DlgObjID") return member(v, "mID", "Symbol");
    if (t == "LocalizeInfo") return member(v, "mFlags", "Flags");

    if (t == "DialogResource") {
        // DialogResource::MetaOperation_Serialize 0x2a9ef0: members; six counts (dialogs, branches,
        // items, exchanges, lines, texts); per kind (ReadDialogElems<T> 0x2ae378) count x int id,
        // then count x T. Each kind becomes a Pairs member (id, element) named after the class.
        if (!generic("DialogResource", v)) return false;
        int32_t n[6];
        for (auto &c : n) if (!count(c, "dialog element")) return false;
        for (int k = 0; k < 6; k++) {
            MetaValue m;
            m.kind = MetaValue::Pairs;
            m.items.resize(2 * (size_t)n[k]);
            for (int32_t i = 0; i < n[k]; i++) {
                m.items[2 * i].kind = MetaValue::Int;
                m.items[2 * i].type = "int";
                int32_t id;
                if (!r.i32(id)) return false;
                m.items[2 * i].i = id;
            }
            for (int32_t i = 0; i < n[k]; i++)
                if (!r.read(kDialogElems[k], m.items[2 * i + 1])) return false;
            add(v, kDialogElems[k], std::move(m));
        }
        return true;
    }
    if (t == "DialogBase") {
        // DialogBase::MetaOperation_Serialize 0x27ec28: members; a Rule when mFlags bit 0; a
        // DCArray<StyleGuideRef> when mbHasStyleGuides
        if (!generic("DialogBase", v)) return false;
        if (flags_of(v) & 1) {
            MetaValue rule;
            if (!r.read("Rule", rule)) return false;
            add(v, "rule", std::move(rule));
        }
        const MetaValue *sg = v.member("mbHasStyleGuides");
        if (sg && sg->i) {
            MetaValue l;
            if (!r.read("DCArray<StyleGuideRef>", l)) return false;
            add(v, "styleGuides", std::move(l));
        }
        return true;
    }
    if (t == "VoiceData") {
        // VoiceData::MetaOperation_Serialize 0x279598: the members, then mAllPacketsSize bytes of
        // Speex packets (read lazily by the original); kept as the member "packets" (Str)
        if (!generic("VoiceData", v)) return false;
        const MetaValue *n = v.member("mAllPacketsSize");
        int64_t size = n ? n->i : -1;
        if (size < 0 || (size_t)size > r.n_ - r.p_) return r.fail("bad VoiceData packet size");
        MetaValue p;
        p.kind = MetaValue::Str;
        p.type = "packets";
        p.s.assign((const char *)r.d_ + r.p_, (size_t)size);
        r.p_ += (size_t)size;
        add(v, "packets", std::move(p));
        return true;
    }
    if (t == "NoteCollection")   // 0x41aeb8: members, int n, n x Note
        return generic("NoteCollection", v) && list(v, "notes", "Note");
    if (t == "Note")             // 0x418110: members, int n, n x Note::Entry
        return generic("Note", v) && list(v, "entries", "Note::Entry");
    if (t == "Dlg")              // 0x2b54b4: members, int n, n x DlgFolder, int m, m x heap DlgNode
        return generic("Dlg", v) && list(v, "folders", "DlgFolder") && heap_list(v, "nodes");
    if (t == "DlgChildSet")      // 0x2bee98, no generic part: int n, n x heap DlgChild
        return heap_list(v, "children");
    if (t == "DlgConditionSet")  // 0x2bfcac, no generic part: int n, n x heap DlgCondition
        return heap_list(v, "conditions");
    if (t == "DlgObjectProps") {
        // 0x2d2bdc: members, then a PropertySet for each of mFlags 1, 2, 4 (Serialize 0x2d2808)
        if (!generic("DlgObjectProps", v)) return false;
        int64_t f = flags_of(v);
        static const char *const names[3] = {"props1", "props2", "props4"};
        for (int b = 0; b < 3; b++) {
            if (!(f & (1 << b))) continue;
            MetaValue p;
            if (!r.read("PropertySet", p)) return false;
            add(v, names[b], std::move(p));
        }
        return true;
    }
    if (t == "DlgVisibilityConditions") {
        // 0x2d6d44: members, then a Rule when mFlags bit 0 (HasVisRule)
        if (!generic("DlgVisibilityConditions", v)) return false;
        if (flags_of(v) & 1) {
            MetaValue rule;
            if (!r.read("Rule", rule)) return false;
            add(v, "rule", std::move(rule));
        }
        return true;
    }
    if (t == "DlgNodeExchange") {
        // 0x3056cc: members, then by DlgNode::mFlags: bit 0 a NoteCollection, bit 1 a DlgLineCollection
        if (!generic("DlgNodeExchange", v)) return false;
        const MetaValue *base = v.member("Baseclass_DlgNode");
        int64_t f = base ? flags_of(*base) : 0;
        if (f & 1) {
            MetaValue x;
            if (!r.read("NoteCollection", x)) return false;
            add(v, "notes", std::move(x));
        }
        if (f & 2) {
            MetaValue x;
            if (!r.read("DlgLineCollection", x)) return false;
            add(v, "lines", std::move(x));
        }
        return true;
    }
    handled = false;
    return true;
}

bool MetaReader::read_dialog(const std::string &t, MetaValue &v, bool &handled) {
    DialogReader d{*this};
    return d.read(t, v, handled);
}

}  // namespace tt
