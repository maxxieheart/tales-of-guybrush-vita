#include "dialog/logic.h"

#include "props/property_set.h"
#include "resource.h"
#include "scene/world.h"

namespace tt {

namespace {

int int_of(const MetaValue *v) {
    if (!v) return 0;
    if (v->kind == MetaValue::Object) {          // Flags / enums: their one int member
        const MetaValue *m = v->member("mFlags");
        if (!m) m = v->member("mVal");
        return m ? (int)m->i : 0;
    }
    return (int)v->i;
}

// Map<Symbol, T> as (crc -> int value)
std::map<uint64_t, int> symbol_map(const MetaValue *m) {
    std::map<uint64_t, int> out;
    if (!m) return out;
    for (size_t k = 0; k + 1 < m->items.size(); k += 2) out[m->items[k].sym()] = (int)m->items[k + 1].i;
    return out;
}

bool item_from_meta(const std::string &name, const MetaValue &v, LogicItem &it) {
    it.name = name;
    if (const MetaValue *n = v.member("mName")) it.name = n->s;
    const MetaValue *ps = v.member("Baseclass_PropertySet");
    if (!ps || ps->kind != MetaValue::Props) return false;
    auto negate = symbol_map(v.member("mKeyNegateList"));
    auto cmp = symbol_map(v.member("mKeyComparisonList"));
    auto act = symbol_map(v.member("mKeyActionList"));
    for (size_t k = 0; k < ps->keys.size(); k++) {
        LogicItem::Key key;
        key.crc = ps->keys[k];
        key.value = ps->items[ps->nmembers() + k];
        key.negate = negate.count(key.crc) && negate[key.crc];
        key.comparison = cmp.count(key.crc) ? cmp[key.crc] : 0;
        key.action = act.count(key.crc) ? act[key.crc] : 0;
        it.keys.push_back(std::move(key));
    }
    return true;
}

bool group_from_meta(const MetaValue *v, LogicGroup &g) {
    if (!v) return false;
    g.op = int_of(v->member("mOperator"));
    g.group_op = int_of(v->member("mGroupOperator"));
    if (const MetaValue *items = v->member("mItems")) {   // Map<String, LogicItem>
        for (size_t k = 0; k + 1 < items->items.size(); k += 2) {
            LogicItem it;
            if (item_from_meta(items->items[k].s, items->items[k + 1], it)) g.items.push_back(std::move(it));
        }
    }
    if (const MetaValue *groups = v->member("mLogicGroups")) {
        for (const MetaValue &sub : groups->items) {
            g.groups.emplace_back();
            group_from_meta(&sub, g.groups.back());
        }
    }
    return true;
}

// "Inactive" in the rule's run-time properties (sInactiveKey; Rule::IsActive 0x331f10)
std::string key_of(const Rule &r) { return lower(r.name); }

}  // namespace

bool LogicGroup::empty() const { return items.empty() && groups.empty(); }

bool rule_from_meta(const MetaValue &v, Rule &out) {
    if (v.kind != MetaValue::Object) return false;
    if (const MetaValue *n = v.member("mName")) out.name = n->s;
    out.flags = (uint32_t)int_of(v.member("mFlags"));
    return group_from_meta(v.member("mConditions"), out.conditions) &&
           group_from_meta(v.member("mActions"), out.actions) &&
           group_from_meta(v.member("mElse"), out.otherwise);
}

bool meta_equal(const MetaValue &a, const MetaValue &b) {
    if (a.kind != b.kind) {
        // numbers of different widths compare by value
        bool an = a.kind == MetaValue::Int || a.kind == MetaValue::Bool || a.kind == MetaValue::Float;
        bool bn = b.kind == MetaValue::Int || b.kind == MetaValue::Bool || b.kind == MetaValue::Float;
        if (!an || !bn) return false;
        double x = a.kind == MetaValue::Float ? a.f : (double)a.i, y = b.kind == MetaValue::Float ? b.f : (double)b.i;
        return x == y;
    }
    switch (a.kind) {
    case MetaValue::Nil: return true;
    case MetaValue::Int: case MetaValue::Bool: case MetaValue::Sym: return a.i == b.i;
    case MetaValue::Float: return a.f == b.f;
    case MetaValue::Str: return a.s == b.s;
    case MetaValue::Handle: return lower(a.s) == lower(b.s);   // the same resource
    default:
        if (a.items.size() != b.items.size()) return false;
        for (size_t k = 0; k < a.items.size(); k++)
            if (!meta_equal(a.items[k], b.items[k])) return false;
        return true;
    }
}

PropertySet *GameLogic::props(PropCache &cache) {
    // GameLogic::Initialize 0x330b38: SaveLoadManager's run-time set "runtime_game_logic.prop"
    // (its parent, the preference "Default Game Logic Properties", is empty in Ch. 1)
    if (props_.empty()) props_ = "runtime_game_logic.prop";
    if (PropertySet *p = cache.get(props_)) return p;
    return cache.create(props_);
}

// LogicItem::Test / Perform: "Game Logic" (LogicGroup::msGameLogicName) is the game logic
// properties, any other name an agent's (Agent::FindAgent) run-time properties.
PropertySet *GameLogic::target(const std::string &name, World &w) {
    if (name == "Game Logic") return props(w.props());
    Agent *a = w.find_agent(name);
    return a ? a->props : nullptr;
}

bool GameLogic::test(const Rule &r, World &w) {
    if (inactive_.count(key_of(r))) return false;
    if (r.conditions.empty()) return true;           // LogicGroup::TestConditions 0x3319c4
    return test(r.conditions, w);
}

// LogicGroup::Test 0x33178c: the items (or, without items, the nested groups); op 1 stops at the
// first false, op 2 at the first true; the last result counts
bool GameLogic::test(const LogicGroup &g, World &w) {
    bool res = true;
    if (g.items.empty()) {
        for (const auto &sub : g.groups) {
            res = test(sub, w);
            if (res ? g.group_op == 2 : g.group_op == 1) break;
        }
    } else {
        for (const auto &it : g.items) {
            res = test(it, g.op, w);
            if (res ? g.op == 2 : g.op == 1) break;
        }
    }
    return res;
}

// LogicItem::Test 0x331350: each key of the item against the target's value (a key the target
// does not have fails; a missing target is skipped); mKeyNegateList inverts the result
bool GameLogic::test(const LogicItem &it, int op, World &w) {
    bool res = true;
    PropertySet *t = target(it.name, w);
    if (!t) return res;
    for (const auto &k : it.keys) {
        const PropertySetKey *have = t->find(k.crc, w.props());
        if (!have) {
            res = false;
        } else {
            res = meta_equal(k.value, have->value);   // comparisons (k.comparison != 0) are not in the Ch. 1 data
            if (k.negate) res = !res;
        }
        if (res ? op == 2 : op == 1) break;
    }
    return res;
}

void GameLogic::perform(const Rule &r, World &w) {
    if (inactive_.count(key_of(r))) return;
    bool done = perform(r.actions, w);
    if (done && (r.flags & 0x20)) inactive_[key_of(r)] = true;   // Rule::SetInactive
}

// LogicGroup::PerformActions 0x33117c
bool GameLogic::perform(const LogicGroup &g, World &w) {
    bool done = false;
    if (g.items.empty()) {
        for (const auto &sub : g.groups) done = perform(sub, w) || done;
    } else {
        for (const auto &it : g.items) done = perform(it, w) || done;
    }
    return done;
}

// LogicItem::Perform 0x330d3c: a key the target has gets the item's value (mKeyActionList 1 / 2:
// added to / subtracted from it); only a different value is written
bool GameLogic::perform(const LogicItem &it, World &w) {
    PropertySet *t = target(it.name, w);
    if (!t) return false;
    bool done = false;
    for (const auto &k : it.keys) {
        const PropertySetKey *have = t->find(k.crc, w.props());
        if (!have) continue;
        MetaValue v = k.value;
        if (k.action == 1 || k.action == 2) {
            double s = k.action == 1 ? 1 : -1;
            if (v.kind == MetaValue::Float) v.f = have->value.f + s * k.value.f;
            else v.i = have->value.i + (int64_t)s * k.value.i;
        }
        if (!meta_equal(v, have->value)) {
            t->set(k.crc, v);
            done = true;
        }
    }
    return done;
}

}  // namespace tt
