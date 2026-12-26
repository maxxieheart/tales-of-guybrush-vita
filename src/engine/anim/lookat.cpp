#include "anim/lookat.h"

#include <cstring>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <mutex>

#include "anim/mixer.h"
#include "meta/meta.h"
#include "platform.h"
#include "resource.h"

namespace tt {

namespace {

// the property keys (CRC64 of their names; the host bone's key name is not in the program's
// strings, its value in module_procedual_look_at.prop is "head")
// (made on first use: crc64's table is itself built at start-up, in another file)
struct Keys {
    uint64_t target = crc64("Target Agent"), node = crc64("Target Agent Node"),
             offset = crc64("Target Agent Node Offset"), constraints = crc64("Constraints"), on_top = crc64("Use Private Node"),
             host = 0x3d3dfe9d72e94239ull;
};
const Keys &keys() {
    static const Keys k;
    return k;
}
#define kTargetAgent keys().target
#define kTargetNode keys().node
#define kTargetOffset keys().offset
#define kConstraints keys().constraints
#define kHostNode keys().host

Vec3 vec3_of(const MetaValue *v) {
    if (!v || v->items.size() < 3) return {0, 0, 0};
    return {(float)v->items[0].f, (float)v->items[1].f, (float)v->items[2].f};
}

std::vector<LookAtConstraint> constraints_of(const MetaValue *v) {
    std::vector<LookAtConstraint> out;
    if (!v) return out;
    for (const auto &c : v->items) {
        LookAtConstraint k;
        if (const MetaValue *m = c.member("mMinLeftRight")) k.min_lr = (float)m->f;
        if (const MetaValue *m = c.member("mMaxLeftRight")) k.max_lr = (float)m->f;
        if (const MetaValue *m = c.member("mMinUp")) k.min_up = (float)m->f;
        if (const MetaValue *m = c.member("mMaxUp")) k.max_up = (float)m->f;
        if (const MetaValue *m = c.member("mLeftRightFixedOffsset")) k.lr_offset = (float)m->f;
        if (const MetaValue *m = c.member("mUpDownFixedOffsset")) k.up_offset = (float)m->f;
        out.push_back(k);
    }
    return out;
}

// the module's defaults (module_procedual_look_at.prop), read once
struct Defaults {
    std::string target, target_node = "lookhere", host = "head";
    Vec3 offset{0, 0, 0};
    std::vector<LookAtConstraint> constraints;
};
const Defaults &defaults(ResourceSystem &res) {
    static Defaults d;
    static bool done = false;
    std::lock_guard<std::recursive_mutex> g(shared_cache_lock());   // (once; both threads may ask)
    if (done) return d;
    done = true;
    std::vector<uint8_t> buf;
    MetaReader r;
    MetaValue v;
    if (res.load("module_procedual_look_at.prop", buf) && r.parse(buf.data(), buf.size(), "PropertySet", v)) {
        if (const MetaValue *k = v.key(kTargetAgent)) d.target = lower(k->s);
        if (const MetaValue *k = v.key(kTargetNode)) d.target_node = lower(k->s);
        if (const MetaValue *k = v.key(kHostNode)) d.host = lower(k->s);
        if (const MetaValue *k = v.key(kTargetOffset)) d.offset = vec3_of(k);
        d.constraints = constraints_of(v.key(kConstraints));
    }
    if (d.constraints.empty()) d.constraints.push_back(LookAtConstraint{});
    if (getenv("TOMI_LOOKAT_LOG"))   // debug
        for (const auto &c : d.constraints)
            plat_log(PLAT_LOG_INFO, "lookat defaults: target '%s' node '%s' host '%s' lr %.1f..%.1f up %.1f..%.1f offsets %.1f %.1f", d.target.c_str(),
                     d.target_node.c_str(), d.host.c_str(), c.min_lr, c.max_lr, c.min_up, c.max_up, c.lr_offset, c.up_offset);
    return d;
}

}  // namespace

static std::map<std::string, std::unique_ptr<std::vector<ChoreLookAt>>> g_lookats;
static std::map<std::string, std::unique_ptr<std::vector<LookAtPath>>> g_paths;

// (flush_anim_caches, under shared_cache_lock) the look-ats of the chores that `go` says go
void flush_lookats(const std::function<bool(const std::string &)> &go) {
    for (auto it = g_paths.begin(); it != g_paths.end();) it = go(it->first) ? g_paths.erase(it) : std::next(it);
    for (auto it = g_lookats.begin(); it != g_lookats.end();) it = go(it->first) ? g_lookats.erase(it) : std::next(it);
}

bool lookats_own_only() {
    static const bool v = getenv("TOMI_LOOKATS_OWN_ONLY") != nullptr;
    return v;
}

namespace {
bool a_chore(const std::string &n) { return n.size() > 6 && n.compare(n.size() - 6, 6, ".chore") == 0; }

// `on`: whom the chore's "default" stands for (lower case; empty: not known here); `of`: whom it counts for
void collect_paths(ResourceSystem &res, const std::string &chore, const std::string &on, const InnerFor &of, std::vector<const ChoreAnims::Res *> &way,
                   int priority, std::vector<LookAtPath> &out) {
    for (const ChoreLookAt &l : load_chore_lookats(res, chore)) {
        if (!of.has(l.agent)) continue;
        LookAtPath p;
        p.look = &l;
        p.agent = l.agent == "default" && !on.empty() ? on : l.agent;
        p.way = way;
        p.priority = priority + l.priority;
        out.push_back(std::move(p));
    }
    if (way.size() >= 4 || lookats_own_only()) return;
    const ChoreAnims *ca = load_chore_anims(res, chore);
    if (!ca) return;
    std::set<int> done;   // (one entry per agent that lists the inner chore: once each)
    for (const ChoreAnims::Res &r : ca->res) {
        if (!a_chore(r.anm) || r.anm == chore || !done.insert(r.index).second) continue;
        const ChoreAnims *inner = load_chore_anims(res, r.anm);
        if (!inner) continue;
        std::string who = on;   // (listed for this chore's own "default")
        for (const ChoreAnims::Res &q : ca->res)
            if (q.index == r.index && plays_default(q, *inner)) { who = q.agent; break; }
        way.push_back(&r);
        collect_paths(res, r.anm, who, inner_for(*ca, r.index, inner, of, on), way, priority + r.priority, out);
        way.pop_back();
    }
}
}  // namespace

const std::vector<LookAtPath> &chore_lookat_paths(ResourceSystem &res, const std::string &chore) {
    const std::string key = lower(chore);
    return *shared_cached(g_paths, key, [&] {
        auto out = std::make_unique<std::vector<LookAtPath>>();
        std::vector<const ChoreAnims::Res *> way;
        if (a_chore(key)) collect_paths(res, key, std::string(), InnerFor(), way, 0, *out);
        return out;
    });
}

const std::vector<ChoreLookAt> &load_chore_lookats(ResourceSystem &res, const std::string &chore) {
    auto &cache = g_lookats;
    const std::string key = lower(chore);
    return *shared_cached(cache, key, [&] {
    auto out = std::make_unique<std::vector<ChoreLookAt>>();
    const uint64_t t0 = plat_ticks_us();
    const std::shared_ptr<const MetaValue> pv =
        key.size() > 6 && key.compare(key.size() - 6, 6, ".chore") == 0 ? parsed_chore(res, key) : nullptr;
    if (pv) {
        const MetaValue &v = *pv;
        const Defaults &d = defaults(res);
        const MetaValue *rs = v.member("mResources"), *ags = v.member("mAgents");
        if (rs && ags)
            for (const auto &ag : ags->items) {
                const MetaValue *nm = ag.member("mAgentName"), *idx = ag.member("mResources");
                if (!nm || !idx) continue;
                for (const auto &i : idx->items) {
                    if (i.i < 0 || i.i >= (int64_t)rs->items.size()) continue;
                    const MetaValue &cr = rs->items[(size_t)i.i];
                    const MetaValue *as = cr.member("mEmbeddedAs");
                    if (!as || as->s != "Procedural_LookAt") continue;
                    if (const MetaValue *en = cr.member("mbEnabled"); en && !en->i) continue;
                    ChoreLookAt l;
                    l.agent = lower(nm->s);
                    l.target = d.target;
                    l.target_node = d.target_node;
                    l.offset = d.offset;
                    std::string host = d.host;
                    l.constraints = d.constraints;
                    if (const MetaValue *rp = cr.member("mResourceProperties")) {
                        if (const MetaValue *k = rp->key(kTargetAgent)) l.target = lower(k->s);
                        if (const MetaValue *k = rp->key(kTargetNode)) l.target_node = lower(k->s);
                        if (const MetaValue *k = rp->key(kHostNode)) host = lower(k->s);
                        if (const MetaValue *k = rp->key(kTargetOffset)) l.offset = vec3_of(k);
                        static const bool always = getenv("TOMI_LOOKAT_ALWAYS_ON_TOP") != nullptr;
                        if (const MetaValue *k = rp->key(keys().on_top); k && !always) l.on_top = k->i != 0;
                        if (const MetaValue *k = rp->key(kConstraints)) {
                            auto c = constraints_of(k);
                            if (!c.empty()) l.constraints = c;
                        }
                    }
                    l.host = crc64(host);
                    if (const MetaValue *np = cr.member("mbNoPose")) l.pose = np->i == 0;
                    if (const MetaValue *p = cr.member("mPriority")) l.priority = (int)p->i;
                    if (const MetaValue *bl = cr.member("mBlocks"))
                        for (const auto &b : bl->items) {
                            const MetaValue *s0 = b.member("mStartTime"), *s1 = b.member("mEndTime");
                            if (s0 && s1) l.blocks.push_back({(float)s0->f, (float)s1->f});
                        }
                    if (const MetaValue *ca = cr.member("mControlAnimation"))
                        if (const MetaValue *vals = ca->member("mValues"))
                            for (const auto &cv : vals->items) {
                                if (cv.type != "KeyframedValue<float>") continue;
                                const MetaValue *fl = cv.member("mFlags");
                                // the contribution value (flag 0x2000000, ChoreResource::kValueContribution)
                                if (fl && (((uint32_t)fl->i >> 24) & 0xff) == 0x02) load_keys(cv, l.contribution);
                            }
                    if (getenv("TOMI_LOOKAT_LOG")) {   // debug
                        const MetaValue *rp = cr.member("mResourceProperties");
                        plat_log(PLAT_LOG_INFO, "lookat load %s: %s -> '%s' node '%s' offset %.2f %.2f %.2f, props kind %d keys %zu",
                                 key.c_str(), l.agent.c_str(), l.target.c_str(), l.target_node.c_str(), l.offset.x, l.offset.y,
                                 l.offset.z, rp ? (int)rp->kind : -1, rp ? rp->keys.size() : 0);
                    }
                    if (getenv("TOMI_LOOKAT_LOG")) {   // debug: its blocks and contribution
                        std::string bl;
                        for (const auto &b : l.blocks) bl += " " + std::to_string(b.first).substr(0, 6) + "-" + std::to_string(b.second).substr(0, 6);
                        std::string ck;
                        for (const auto &k : l.contribution) ck += " " + std::to_string(k.time).substr(0, 6) + ":" + std::to_string(k.value).substr(0, 4);
                        plat_log(PLAT_LOG_INFO, "lookat blocks %s -> '%s' prio %d:%s contribution%s", l.agent.c_str(), l.target.c_str(), l.priority, bl.c_str(), ck.c_str());
                    }
                    out->push_back(std::move(l));   // (an empty target too: look-ats off)
                }
            }
    }
    if (!out->empty())
        plat_log(PLAT_LOG_INFO, "look-ats of %s: %zu, read in %.1f ms", key.c_str(), out->size(), (plat_ticks_us() - t0) / 1000.0);
    return out;
    });
}

float lookat_weight(const ChoreLookAt &l, float t, bool looping) {
    // By its contribution keys at every moment, as the animations are (resource_weight, anim/mixer.cpp): the talks' own look-ats
    // have a block of 1 - 5 s in chores of 5 - 45 s that go round (bg_flotsamtownbeach_mcgeedialogidle.chore: Guybrush at McGee and
    // McGee at Guybrush, contribution 1 to the end), so those two looked at each other for the first 5 s of every 40.
    // 145 look-ats go on after their block, 23 count before it.
    if (!keys_by_blocks() && l.pose && !l.contribution.empty()) {
        const float w = sample(l.contribution, t, 1.0f);
        return w < 0 ? 0 : w > 1 ? 1 : w;
    }
    bool inside = l.blocks.empty();
    for (const auto &b : l.blocks)
        if (t >= b.first && t <= b.second) inside = true;
    float at = t;
    if (!inside) {
        // a pose look-at holds at the end of its last block before t (looping: of the loop before).
        // TOMI_LOOKAT_HOLD: off (default) only the look-ats off hold; all every pose look-at; none none
        static const char *hm = getenv("TOMI_LOOKAT_HOLD");
        static const int hold = !hm ? 1 : !strcmp(hm, "all") ? 2 : !strcmp(hm, "none") ? 0 : 1;
        if (!l.pose || hold == 0 || (hold == 1 && !l.target.empty())) return 0;
        bool found = false;
        for (const auto &b : l.blocks)
            if (b.second < t && (!found || b.second > at)) { at = b.second; found = true; }
        if (!found && looping)
            for (const auto &b : l.blocks)
                if (!found || b.second > at) { at = b.second; found = true; }
        if (!found) return 0;
    }
    float w = l.contribution.empty() ? 1.0f : sample(l.contribution, at, 1.0f);
    return w < 0 ? 0 : w > 1 ? 1 : w;
}

float lookat_path_weight(const LookAtPath &p, float t, bool looping) {
    // the way in: each inner chore's time and weight, as chore_layers has them (anim/mixer.cpp)
    float w = 1;
    bool held = false;
    for (const ChoreAnims::Res *r : p.way) {
        if (!keys_by_blocks()) {
            const float c = resource_weight(*r, t);
            w *= c * (nest_linear() ? 1.0f : c > 1 ? 1.0f : c);
            if (w <= 0.001f) return 0;
            if (!r->time.empty()) t = sample(r->time, t, 0.0f) * r->length;
            continue;
        }
        bool inside = r->blocks.empty(), before = true;
        float last = -1e30f;
        bool later = false;
        for (const auto &b : r->blocks) {
            if (t >= b.first && t <= b.second) inside = true;
            if (b.first <= t) before = false;
            if (b.second < t && b.second > last) last = b.second;
            if (b.first > t) later = true;
        }
        if (!inside && before && !r->contribution.empty() && t >= r->contribution.front().time) inside = true;
        float at = t;
        if (!inside) {   // over, or not begun in this round of an idle: it holds where it ended
            if (!r->pose) return 0;
            if (last > -1e29f) { if (later) return 0; at = last; }
            else if (looping && r == p.way.front()) { for (const auto &b : r->blocks) if (b.second > at) at = b.second; }
            else return 0;
            held = true;
        }
        w *= r->contribution.empty() ? 1.0f : sample(r->contribution, t, 1.0f);
        if (w <= 0.001f) return 0;
        t = r->time.empty() ? at : sample(r->time, at, 0.0f) * r->length;
    }
    if (held && !p.look->target.empty()) return 0;   // (of what is over only the "look-ats off" holds: lookat_weight)
    return w * lookat_weight(*p.look, t, looping && p.way.empty());
}

void apply_lookats(const SkeletonData &skel, const std::vector<LookAtApply> &looks, std::vector<Transform> &pose) {
    static const bool off = getenv("TOMI_NO_LOOKAT") != nullptr;   // (tests: no head turns)
    if (off) return;
    const size_t nb = skel.bones.size();
    if (pose.size() < nb) return;
    std::vector<char> below(nb);
    std::vector<const LookAtApply *> order;
    // look-ats off (no target) take their weight from the lower ones on their bone
    // (TOMI_LOOKAT_OFF_IGNORED=1: they do nothing)
    static const bool off_ignored = getenv("TOMI_LOOKAT_OFF_IGNORED") != nullptr;
    std::vector<float> wts(looks.size());
    for (size_t i = 0; i < looks.size(); i++) wts[i] = looks[i].weight;
    if (!off_ignored)
        for (const LookAtApply &o : looks)
            if (o.off)
                for (size_t i = 0; i < looks.size(); i++)
                    if (!looks[i].off && looks[i].bone == o.bone && looks[i].priority < o.priority) wts[i] *= 1 - o.weight;
    // ... and so does any other: the private node over the head is one mix, the higher look-at's weight is what
    // the lower ones do not have (Guybrush looking at Winslow for a line, over his looking at him all the talk);
    // two of one priority share. Added up, two at once turned the head twice.
    if (!lookats_own_only())
        for (size_t i = 0; i < looks.size(); i++) {
            if (looks[i].off) continue;
            float same = 0;
            for (size_t k = 0; k < looks.size(); k++) {
                if (looks[k].off || looks[k].bone != looks[i].bone) continue;
                if (looks[k].priority > looks[i].priority) wts[i] *= 1 - looks[k].weight;
                else if (looks[k].priority == looks[i].priority) same += looks[k].weight;
            }
            if (same > 1) wts[i] /= same;
        }
    for (const LookAtApply &l : looks)
        if (!l.off) order.push_back(&l);
    std::stable_sort(order.begin(), order.end(), [](const LookAtApply *a, const LookAtApply *b) { return a->priority < b->priority; });
    // (a head before the eyes in it: these aim from where it is turned to)
    // (and what sets a bone before what turns it on top of that)
    if (!lookats_own_only())
        std::stable_sort(order.begin(), order.end(), [](const LookAtApply *a, const LookAtApply *b) {
            return a->bone != b->bone ? a->bone < b->bone : a->on_top < b->on_top;
        });
    for (const LookAtApply *lp : order) {
        const LookAtApply &l0 = *lp;
        LookAtApply l = l0;
        l.weight = wts[(size_t)(lp - looks.data())];
        if (l.bone < 0 || (size_t)l.bone >= nb || l.weight <= 0.001f) continue;
        const Transform head = pose[(size_t)l.bone];
        Vec3 target = l.target;
        if (l.target_bone >= 0 && (size_t)l.target_bone < nb)
            target = pose[(size_t)l.target_bone].trans + rotate(pose[(size_t)l.target_bone].rot, l.target);
        if (!l.on_top) {
            // one of the bone's own animations: its rotation under its parent, mixed in by its weight (lower priorities
            // came before; of them it leaves what it does not count)
            const int parent = skel.bones[(size_t)l.bone].parent;
            const Quat under = parent >= 0 && (size_t)parent < nb ? pose[(size_t)parent].rot : Quat{0, 0, 0, 1};
            const Vec3 d = unrotate(under, target - head.trans);
            const float horiz = std::sqrt(d.x * d.x + d.z * d.z);
            if (horiz < 1e-5f && std::fabs(d.y) < 1e-5f) continue;
            const float deg = 57.29578f;
            const float lr = (std::clamp(std::atan2(d.x, d.z) * deg, l.limits.min_lr, std::max(l.limits.min_lr, l.limits.max_lr)) + l.limits.lr_offset) / deg;
            const float up = (std::clamp(std::atan2(d.y, horiz) * deg, l.limits.min_up, std::max(l.limits.min_up, l.limits.max_up)) + l.limits.up_offset) / deg;
            float w = l0.weight;
            for (const LookAtApply &o : looks) if (o.off && !off_ignored && o.bone == l.bone && l.priority < o.priority) w *= 1 - o.weight;
            const Quat ry{0, std::sin(lr * 0.5f), 0, std::cos(lr * 0.5f)}, rx{std::sin(-up * 0.5f), 0, 0, std::cos(-up * 0.5f)};
            Quat to = under * (ry * rx);
            const Quat &is = head.rot;
            if (is.x * to.x + is.y * to.y + is.z * to.z + is.w * to.w < 0) to = {-to.x, -to.y, -to.z, -to.w};
            const Quat now = normalized({is.x + (to.x - is.x) * w, is.y + (to.y - is.y) * w, is.z + (to.z - is.z) * w, is.w + (to.w - is.w) * w});
            const Quat turn = normalized(now * conj(is));
            for (size_t i = 0; i < nb; i++) {
                const int p = skel.bones[i].parent;
                below[i] = (int)i == l.bone || (p >= 0 && (size_t)p < i && below[(size_t)p]);
                if (!below[i]) continue;
                pose[i].rot = normalized(turn * pose[i].rot);
                pose[i].trans = head.trans + rotate(turn, pose[i].trans - head.trans);
            }
            continue;
        }
        // the frame the angles are measured in and the point the head turns about: the original's
        // private node (Procedural_LookAt::SetupLookAtNode 0x1f7c88) is a new node put between the
        // head and its parent, attached to the parent with no offset and the identity as its base
        // rotation - so it sits at the PARENT's origin (the neck), in the parent's frame, and the
        // head keeps its own offset below it. Measured from the head instead, LeChuck looking at
        // the monkey in his hand tipped ~14 deg too far down (41-51 s, oracle lechuckheadaxes.txt);
        // from the neck the monkey is nearly level. TOMI_LOOKAT_FROM_HEAD=1: about the head, in its
        // rest frame under the parent, as before; TOMI_LOOKAT_ANIMFRAME=1: the animated head.
        static const bool anim_frame = getenv("TOMI_LOOKAT_ANIMFRAME") != nullptr;
        static const bool from_head = getenv("TOMI_LOOKAT_FROM_HEAD") != nullptr || anim_frame;
        const int parent = skel.bones[(size_t)l.bone].parent;
        const bool has_parent = parent >= 0 && (size_t)parent < nb;
        Quat frame = head.rot;
        Vec3 origin = head.trans;
        if (!from_head && has_parent) {
            frame = pose[(size_t)parent].rot;
            origin = pose[(size_t)parent].trans;
        } else if (!anim_frame && has_parent) {
            frame = normalized(pose[(size_t)parent].rot * skel.bones[(size_t)l.bone].local_rot);
        }
        // the target in that frame; +z forward, +y up
        const Vec3 d = unrotate(frame, target - origin);
        const float horiz = std::sqrt(d.x * d.x + d.z * d.z);
        if (horiz < 1e-5f && std::fabs(d.y) < 1e-5f) continue;
        const float deg = 57.29578f;
        float lr = std::atan2(d.x, d.z) * deg;   // left / right: towards +x positive
        float up = std::atan2(d.y, horiz) * deg;
        if (getenv("TOMI_LOOKAT_LOG"))   // debug
            plat_log(PLAT_LOG_INFO, "lookat turn bone %d: from %.2f %.2f %.2f target %.2f %.2f %.2f (agent frame), lr %.1f up %.1f deg, weight %.2f",
                     l.bone, origin.x, origin.y, origin.z, target.x, target.y, target.z, lr, up, l.weight);
        lr = lr < l.limits.min_lr ? l.limits.min_lr : lr > l.limits.max_lr ? l.limits.max_lr : lr;
        up = up < l.limits.min_up ? l.limits.min_up : up > l.limits.max_up ? l.limits.max_up : up;
        lr = (lr + l.limits.lr_offset) * l.weight / deg;
        up = (up + l.limits.up_offset) * l.weight / deg;
        // turn about the head's own y (left / right), then tip about its x (looking up is a
        // negative turn about +x, which takes +z towards +y)
        const Quat ry{0, std::sin(lr * 0.5f), 0, std::cos(lr * 0.5f)};
        const Quat rx{std::sin(-up * 0.5f), 0, 0, std::cos(-up * 0.5f)};
        const Quat local = ry * rx;
        // in the agent's frame, about the private node (the neck's origin): the head and every bone below it
        const Quat turn = normalized(frame * local * conj(frame));
        for (size_t i = 0; i < nb; i++) {
            const int p = skel.bones[i].parent;
            below[i] = (int)i == l.bone || (p >= 0 && (size_t)p < i && below[(size_t)p]);
            if (!below[i]) continue;
            pose[i].rot = normalized(turn * pose[i].rot);
            pose[i].trans = origin + rotate(turn, pose[i].trans - origin);
        }
    }
}

}  // namespace tt
