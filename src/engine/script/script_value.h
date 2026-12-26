// Lua <-> engine value conversion and argument helpers for the API functions.
// ScriptManager::PushObject (0x3b15f4), SetPropertyValue (0x3b2d50), PopSymbol (0x3b1228),
// GetResourceHandle<PropertySet>, GetScriptObject (0x3b03a0).
#pragma once

#include <cstdint>
#include <string>

#include "math/vec.h"
#include "meta/meta.h"

struct lua_State;

namespace tt {

class ScriptManager;
class PropertySet;
struct Agent;
struct PropertySetKey;

// Pushes a property value the way PushObject does: integers and floats as numbers, bool,
// String as string, Symbol as a Symbol object, Vector2/3 {x,y(,z)}, Color {r,g,b,a}, handles as
// resource objects (property sets with their metatable). Anything else: nil (counted).
void push_value(lua_State *L, const MetaValue &v);

// A key of a property set: containers (DCArray, List, Set, Map ...) as container objects that
// refer to (owner, key); everything else as push_value.
void push_key(lua_State *L, PropertySet *owner, const PropertySetKey &k);

// Converts the Lua value at idx into `v`, whose type (v.type) is the key's type. false if the
// value does not fit the type (the original then leaves the key alone).
bool to_value(lua_State *L, int idx, MetaValue &v);

// A key type for a value that has none yet (__newindex on a new key): number -> float,
// string -> String, boolean -> bool, {x,y,z} -> Vector3. "" if none fits.
std::string infer_type(lua_State *L, int idx);

// PushVector3 / PopVector3: tables {x, y, z} (missing fields read as 0)
void push_vec3(lua_State *L, Vec3 v);
bool pop_vec3(lua_State *L, int idx, Vec3 &v);

// PopSymbol: a string (its CRC64; the name is remembered) or a Symbol object. false otherwise.
bool symbol_arg(lua_State *L, int idx, uint64_t &crc, std::string *name = nullptr);

// GetResourceHandle<PropertySet>: a file name (loaded on first use) or a property-set object;
// an agent object gives the agent's properties.
PropertySet *props_arg(lua_State *L, int idx);

// GetAgentObject: an agent object or an agent name.
Agent *agent_arg(lua_State *L, int idx);

}  // namespace tt
