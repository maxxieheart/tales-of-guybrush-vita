// Headless check of the meta-stream reader: parses every file of the given extensions in the
// given archives and reports files that fail or leave bytes / blocks unaccounted for.
//   meta_check <data root> <archive>... [-e .scene,.prop,.chore,.anm,.skl] [-head] [-keys] [-keys]
// Meshes and textures: -e .d3dmesh,.d3dtx.
// -head: only the top class's own members (MetaReader::parse_head), to compare timings.
// -keys: also decode every compressed key value (transform, Vector3, phoneme) of the .anm files
//        and check it (all bits used, times rising and ending at mLength); prints checksums to
//        compare with tools/formats/animkeys.py.
// Compare with: python -I tools/formats/metaread.py check <archives>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "anim/compressed_keys.h"
#include "meta/meta.h"
#include "render/texture.h"
#include "platform.h"
#include "ttarch.h"

static const char *top_type(const std::string &ext) {
    if (ext == ".scene") return "Scene";
    if (ext == ".prop") return "PropertySet";
    if (ext == ".dlg") return "DialogResource";      // in this build .dlg = DialogResource
    if (ext == ".dlog") return "Dlg";                //                .dlog = Dlg
    if (ext == ".landb") return "LanguageDB";
    if (ext == ".langdb") return "LanguageDatabase";
    if (ext == ".vox") return "VoiceData";
    if (ext == ".chore") return "Chore";
    if (ext == ".imap") return "InputMapper";
    if (ext == ".font") return "Font";
    if (ext == ".style") return "StyleGuide";
    if (ext == ".anm") return "Animation";
    if (ext == ".skl") return "Skeleton";
    if (ext == ".d3dmesh") return "D3DMesh";
    if (ext == ".d3dtx") return "T3Texture";
    return nullptr;
}

// Decodes the compressed key values of one animation (transform, Vector3, phoneme) and checks
// them: every bit used (only the last byte's padding left), times rising (lossy time coding
// allows ~5 ms back), the last key at mLength (tracks of several keys).
struct KeyStats {
    long values[3] = {0, 0, 0}, keys[3] = {0, 0, 0}, bad = 0;
    double checksum[3] = {0, 0, 0};
};

static void check_keys(const std::string &name, const tt::MetaValue &anim, KeyStats &st, int &shown) {
    const tt::MetaValue *vals = anim.member("mValues"), *len = anim.member("mLength");
    if (!vals) return;
    std::vector<float> times;
    for (const auto &v : vals->items) {
        int kind = v.type == "CompressedTransformKeys" ? 0 : v.type == "CompressedVector3Keys2" ? 1
                 : v.type == "CompressedPhonemeKeys" ? 2 : -1;
        if (kind < 0) continue;
        const tt::MetaValue *k = v.member("mKeys"), *t = v.member("mTimeKeys");
        if (!k || !t) { st.bad++; continue; }
        size_t used[2];
        bool ok;
        double &cs = st.checksum[kind];
        times.clear();
        if (kind == 0) {
            std::vector<tt::TransformKey> ks;
            ok = tt::decode_transform_keys(k->s, t->s, ks, used);
            for (const auto &x : ks) {
                times.push_back(x.time);
                for (float c : x.rot) cs += c;
                for (float c : x.pos) cs += c;
            }
        } else if (kind == 1) {
            std::vector<tt::Vector3Key> ks;
            ok = tt::decode_vector3_keys(k->s, t->s, ks, used);
            for (const auto &x : ks) {
                times.push_back(x.time);
                for (float c : x.v) cs += c;
            }
        } else {
            std::vector<tt::PhonemeKeyValue> ks;
            ok = tt::decode_phoneme_keys(k->s, t->s, ks, used);
            for (const auto &x : ks) {
                times.push_back(x.time);
                cs += x.fade_in + x.hold + x.fade_out + x.contribution;
            }
        }
        ok = ok && k->s.size() * 8 - used[0] < 8 && t->s.size() * 8 - used[1] < 8;
        for (size_t i = 0; i < times.size(); i++) {
            cs += times[i];
            if (i && times[i] < times[i - 1] - 0.01f) ok = false;
        }
        if (times.size() > 1 && len && std::fabs(times.back() - len->f) > 0.02) ok = false;
        st.values[kind]++;
        st.keys[kind] += (long)times.size();
        if (!ok) {
            st.bad++;
            if (shown++ < 10) printf("  BAD KEYS %s (%s)\n", name.c_str(), v.type.c_str());
        }
    }
}

// -dump <file>: the parsed tree's shape (member names, types, list sizes), to see where a
// reader stops
static void dump_shape(const tt::MetaValue &v, const std::string &name, int depth) {
    if (depth > (getenv("TOMI_DUMP_ALL") ? 12 : 7)) return;
    printf("%*s%s <%s> kind %d", depth * 2, "", name.c_str(), v.type.c_str(), (int)v.kind);
    if (v.kind == tt::MetaValue::Int) printf(" = %lld", (long long)v.i);
    if (v.kind == tt::MetaValue::Float) printf(" = %g", v.f);
    if (v.kind == tt::MetaValue::Sym) printf(" = %016llx", (unsigned long long)v.sym());
    if (v.kind == tt::MetaValue::Bool) printf(" = %d", (int)v.i);
    if (v.kind == tt::MetaValue::Str || v.kind == tt::MetaValue::Handle) printf(" = '%s'", v.s.c_str());
    if (!v.items.empty()) printf(" [%zu]", v.items.size());
    printf("\n");
    static const bool all = getenv("TOMI_DUMP_ALL") != nullptr;   // (whole lists)
    const size_t cap = v.names.empty() && !all ? 12 : v.items.size();   // lists: the first 12; objects: every member
    for (size_t i = 0; i < v.items.size() && i < cap; i++)
    {
        // (a PropertySet's key values: named by their key CRC64, as "key:<crc>")
        const size_t nm = v.nmembers();
        std::string nmv = i < v.names.size() ? v.names[i].str() : "#" + std::to_string(i);
        if (v.kind == tt::MetaValue::Props && i >= nm && i - nm < v.keys.size() && nmv.empty()) {
            char kb[40];
            snprintf(kb, sizeof kb, "key:%016llx", (unsigned long long)v.keys[i - nm]);
            nmv = kb;
        }
        dump_shape(v.items[i], nmv, depth + 1);
    }
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: meta_check <data root> <archive>... [-e .scene,.prop,.chore,.anm,.skl] [-head] [-keys]\n"); return 2; }
    plat_set_data_root(argv[1]);
    std::string exts = ".scene,.prop";
    std::vector<const char *> archives;
    bool head = false, keys = false;
    std::string dump;
    bool list = false, bumps = false, sets_list = false;
    KeyStats ks;
    bool anmprops = false;
    std::map<std::string, std::pair<int, std::string>> anm_props;   // "type name-hash" -> files, an example
    bool tex = false;   // -tex: decode every texture's picture (texture.cpp) and count the formats
    std::map<std::string, int> tex_kinds;
    int tex_ok = 0, tex_bad = 0;
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "-e") && i + 1 < argc) exts = argv[++i];
        else if (!strcmp(argv[i], "-head")) head = true;
        else if (!strcmp(argv[i], "-list")) list = true;   // print each file's name
        else if (!strcmp(argv[i], "-bumps")) bumps = true;
        else if (!strcmp(argv[i], "-sets")) sets_list = true;
        else if (!strcmp(argv[i], "-keys")) keys = true;
        else if (!strcmp(argv[i], "-dump") && i + 1 < argc) dump = argv[++i];
        else if (!strcmp(argv[i], "-tex")) tex = true;
        else if (!strcmp(argv[i], "-anmprops")) anmprops = true;   // the .anm values that are not bone tracks: type, name, files
        else archives.push_back(argv[i]);
    }
    std::map<std::string, int> ok, bad, warn;
    int shown = 0;
    for (const char *a : archives) {
        tt::TTArchive ar;
        if (!ar.open(a)) { printf("%s: %s\n", a, ar.error().c_str()); return 1; }
        std::vector<uint8_t> buf;
        for (const auto &e : ar.entries()) {
            size_t dot = e.name.rfind('.');
            std::string ext = dot == std::string::npos ? "" : e.name.substr(dot);
            if (exts.find(ext) == std::string::npos || !top_type(ext)) continue;
            if (!ar.read(e, buf)) { printf("read failed: %s\n", e.name.c_str()); bad[ext]++; continue; }
            tt::MetaReader r;
            tt::MetaValue v;
            bool parsed = head ? r.parse_head(buf.data(), buf.size(), top_type(ext), v)
                               : r.parse(buf.data(), buf.size(), top_type(ext), v);
            if (parsed && anmprops && ext == ".anm")
                if (const tt::MetaValue *vals = v.member("mValues"))
                    for (const auto &val : vals->items) {
                        if (val.type == "CompressedTransformKeys" || val.type == "CompressedKeys<Transform>") continue;
                        const tt::MetaValue *n = val.member("mName");
                        char key[160];
                        snprintf(key, sizeof key, "%-34s %016llx", val.type.c_str(), n ? (unsigned long long)n->i : 0ull);
                        auto &x = anm_props[key];
                        if (x.first++ == 0) x.second = e.name;
                    }
            if (!parsed) {
                bad[ext]++;
                if (shown++ < 10) printf("  FAIL %s: %s\n", e.name.c_str(), r.error().c_str());
            } else if (!r.problems().empty()) {
                warn[ext]++;
                if (shown++ < 10) printf("  WARN %s: %s\n", e.name.c_str(), r.problems()[0].c_str());
            } else {
                ok[ext]++;
            }
            if (keys && ext == ".anm") check_keys(e.name, v, ks, shown);
            if (tex && parsed && ext == ".d3dtx") {
                tt::TextureImage img;
                if (tt::decode_texture(v, e.name, img, false)) {
                    tex_ok++;
                    std::string kind = "?";
                    std::function<const tt::MetaValue *(const tt::MetaValue &)> pic = [&](const tt::MetaValue &t) -> const tt::MetaValue * {
                        if (const tt::MetaValue *d = t.member("mDDS")) return d;
                        if (const tt::MetaValue *d = t.member("mImage")) return d;
                        for (const char *sub : {"mSub20", "mSub8"}) if (const tt::MetaValue *s = t.member(sub)) if (auto *d = pic(*s)) return d;
                        return nullptr;
                    };
                    if (const tt::MetaValue *d = pic(v)) {
                        const std::string &b = d->s;
                        if (b.size() >= 128 && !b.compare(0, 4, "DDS ")) {
                            uint32_t pf = (uint8_t)b[80] | (uint8_t)b[81] << 8 | (uint8_t)b[82] << 16;
                            kind = (pf & 4) ? "DDS " + b.substr(84, 4) : "DDS " + std::to_string((uint8_t)b[88]) + " bits flags " + std::to_string(pf);
                        } else {
                            kind = "PVR";
                        }
                    }
                    const tt::MetaValue *am = v.member("mAlphaMode");
                    tex_kinds[kind + " alpha mode " + std::to_string(am ? (int)am->i : -1)]++;
                } else {
                    tex_bad++;
                }
            }
            if (!dump.empty() && e.name == dump) dump_shape(v, e.name, 0);
            if (list) printf("FILE %s\n", e.name.c_str());
            if (sets_list) {   // -sets: every mesh part (primitives, vertex range, diffuse texture)
                if (const tt::MetaValue *ts = v.member("mTriangleSets"))
                    for (size_t i = 0; i < ts->items.size(); i++) {
                        const tt::MetaValue &t = ts->items[i];
                        const tt::MetaValue *np = t.member("mNumPrimitives"), *lo = t.member("mMinVertIndex"), *hi = t.member("mMaxVertIndex"), *tx = t.member("mhDiffuseMap"), *gl = t.member("mGlowIntensity");
                        printf("SET %s %zu prims %lld verts %lld glow %g map %s\n", e.name.c_str(), i, np ? (long long)np->i : -1LL,
                               lo && hi ? (long long)(hi->i - lo->i + 1) : -1LL, gl ? gl->f : -1.0, tx ? tx->s.c_str() : "");
                    }
            }
            if (bumps) {   // -bumps: mesh parts with a bump map (primitive count, bump height, map)
                if (const tt::MetaValue *ts = v.member("mTriangleSets"))
                    for (size_t i = 0; i < ts->items.size(); i++) {
                        const tt::MetaValue &t = ts->items[i];
                        const tt::MetaValue *bm = t.member("mhBumpMap"), *np = t.member("mNumPrimitives"), *bh = t.member("mfBumpHeight");
                        if (bm && !bm->s.empty())
                            printf("BUMP %s set %zu prims %lld height %g map %s\n", e.name.c_str(), i, np ? (long long)np->i : -1LL, bh ? bh->f : -1.0, bm->s.c_str());
                    }
            }
        }
    }
    if (keys) {
        const char *kn[3] = {"CompressedTransformKeys", "CompressedVector3Keys2", "CompressedPhonemeKeys"};
        for (int k = 0; k < 3; k++)
            printf("%s: %ld values, %ld keys, checksum %.6f\n", kn[k], ks.values[k], ks.keys[k], ks.checksum[k]);
        printf("compressed key values that fail the checks: %ld\n", ks.bad);
    }
    if (tex) {
        for (auto &kv : tex_kinds) printf("  picture %s: %d\n", kv.first.c_str(), kv.second);
        printf("pictures: %d decoded, %d not\n", tex_ok, tex_bad);
    }
    int fails = (int)ks.bad + (tex ? tex_bad : 0);
    for (auto &kv : ok) printf("%s: %d ok, %d with problems, %d failed\n", kv.first.c_str(), kv.second, warn[kv.first], bad[kv.first]);
    for (auto &kv : bad) fails += kv.second;
    for (auto &kv : warn) fails += kv.second;
    if (anmprops)
        for (const auto &kv : anm_props) printf("%s  %5d files  e.g. %s\n", kv.first.c_str(), kv.second.first, kv.second.second.c_str());
    return fails ? 1 : 0;
}
