// Rules: conditions on property values and actions that set them (iPad GameEngine/Rule.cpp,
// LogicGroup.cpp, GameLogic.cpp). Dialog elements carry one when DialogBase::mFlags bit 0 is
// set: its conditions decide whether the element is visible, its actions run when it is done.
//
// A LogicGroup holds LogicItems (a property set of expected values, named after where to look:
// "Game Logic" = the game logic properties, anything else = that agent's properties) or, when it
// has no items, nested groups. Items and groups combine with mOperator / mGroupOperator:
// 1 = all must hold (stops at the first false), 2 = one is enough (stops at the first true).
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "meta/meta.h"

namespace tt {

class PropertySet;
class PropCache;
class World;

struct LogicItem {
    std::string name;                 // "Game Logic" or an agent name
    struct Key {
        uint64_t crc = 0;
        MetaValue value;              // expected (conditions) or to set (actions)
        bool negate = false;          // mKeyNegateList
        int comparison = 0;           // mKeyComparisonList (0: equality - all the Ch. 1 data)
        int action = 0;               // mKeyActionList: 1 add, 2 subtract, else set
    };
    std::vector<Key> keys;
};

struct LogicGroup {
    int op = 1, group_op = 1;         // mOperator (items), mGroupOperator (nested groups)
    std::vector<LogicItem> items;
    std::vector<LogicGroup> groups;
    bool empty() const;               // LogicGroup::IsEmpty 0x330ce0 (no items, no groups)
};

struct Rule {
    std::string name;                 // "demo.dlg:ship_chatter"
    uint32_t flags = 0;               // mFlags; 0x20: inactive after its actions ran once
    LogicGroup conditions, actions, otherwise;   // mConditions, mActions, mElse
};

// From a parsed Rule (meta_dialog.cpp); false if `v` is not one.
bool rule_from_meta(const MetaValue &v, Rule &out);

// The game logic properties (GameLogic, shGameLogicProps): "runtime_game_logic.prop" until a
// script names an agent (GameLogicSetAgent: then that agent's run-time properties).
class GameLogic {
public:
    void set_props(const std::string &props_name) { props_ = props_name; }
    PropertySet *props(PropCache &cache);

    // Rule::TestConditions 0x331f8c: an inactive rule fails; empty conditions hold.
    bool test(const Rule &r, World &w);
    // Rule::PerformActions 0x3323d4 (actions only change keys the target already has)
    void perform(const Rule &r, World &w);
    void reset() { inactive_.clear(); props_.clear(); }
    // rules made inactive (Rule::SetInactive; the original keeps it in the rule's run-time
    // properties): kept by save games
    const std::map<std::string, bool> &inactive_rules() const { return inactive_; }
    void set_inactive_rules(const std::map<std::string, bool> &r) { inactive_ = r; }

private:
    bool test(const LogicGroup &g, World &w);
    bool test(const LogicItem &it, int op, World &w);
    bool perform(const LogicGroup &g, World &w);
    bool perform(const LogicItem &it, World &w);
    PropertySet *target(const std::string &name, World &w);

    std::string props_;
    std::map<std::string, bool> inactive_;   // rules whose "Inactive" key is set (by name)
};

// PerformMeta_Equivalence on two values of one type
bool meta_equal(const MetaValue &a, const MetaValue &b);

}  // namespace tt
