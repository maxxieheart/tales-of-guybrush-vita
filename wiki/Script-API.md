# 13. Script API: every function the scripts can call

[Home](Home) · previous: [Switches reference](Switches-reference) · next: [Engine functions](Engine-functions)

> **Spoiler warning:** one entry (`PropertyImportKeyValues`) hints at the story of chapter 5.

The game's logic is written in Lua. Lua reaches the engine through **896 C functions** registered by
name (the list is read from the iPad build's registrations; see [Reverse engineering](Reverse-engineering)
and [`docs/script-api.md`](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/docs/script-api.md)). This page lists all of them, grouped by Telltale's own "collections".

**In numbers:** 896 functions; chapter 1's scripts name 326 of them; the port has 297 (counted on 2026-12-21, see [What is ported](What-is-ported): 279, plus 12
ported on 2026-12-17 after a survey of every call site in the PC scripts, `api_extra.cpp`, plus 5
ported on 2026-12-21 for chapters 2 to 5, `api_later.cpp`; no function has been added since). Of the 72
that chapter 1's iPad scripts still name but the port lacked on 2026-12-17, none is on a path the PC scripts run
(checked call site by call site in the PC scripts and the data's dialogs and chores, 2026-12-17):
they belong to developer tools (`tools.lua`, `assets.lua`), other platforms (Windows registry, Wii,
Xbox, the iPad store), the six `Physics…` functions (defined in `physics.lua` but called by
nothing), or start-up settings with no effect in the port; the Vector maths functions are replaced
by the game's own `vector.lua`.

## How to read the lists

Each entry is written as C, so you can see at a glance what goes in and what comes out:

```c
// What it does, in plain words. [Ch.1: how many calls in chapter 1's scripts] [port: the file that has it]
// (sometimes) a rule worth knowing, or a trap the port fell into.
ReturnType FunctionName(Type argument, Type optionalArgument /*optional*/);
```

- "Not ported" means the port has only a stand-in that does nothing and returns nothing (Lua's
  `nil`); its first use is written to the log.
- `?  Name(/* arguments not studied */);` is a function chapter 1 never calls and the port doesn't
  have. Its description is a guess from the name, marked "(from the name)".
- Call counts are counted in the compiled scripts, so a call on a path that never runs still counts.
- Types: `Agent*`, `Scene*`, `Chore*`, `Controller*`, `PropertySet*` are engine objects. A `Scene*`
  may also be given as the scene's file name or one of its agents; a `PropertySet*` as a `.prop`
  name or an agent. `Vector3` is a Lua table `{x, y, z}` (rotations in degrees). `Value` is any
  Lua value; `Symbol` a name the engine keeps as a number (a hash); `Container` a list or map inside
  a property set; `LuaTable` a Lua table; `LuaFunction` a Lua function (for callbacks).
- Where the arguments come from: for ported functions, the port's `src/engine/script/api_*.cpp`; for
  the others that chapter 1 calls, how the compiled scripts call them (argument count and fixed
  values). They are signatures and descriptions in the project's own words, not the original's code.

| Part | Collections |
|---|---|
| [13.1](#131-agents-scenes-and-property-sets) | Agent, Scene, PropertySet, Container, GameLogic, Rules, Idle, Acting |
| [13.2](#132-chores-controllers-dialogs-and-sound) | PlaybackController, Chore, Animation, Dialog, Dlg, Subtitle, Language, Localization, Audio, Sound |
| [13.3](#133-engine-threads-files-saves-and-platforms) | Misc, Math, Thread, String, Debug, Engine, Dictionary, File, SaveLoad, Resource, Install, SyncFs, Http, SQL, Mail, Xbox, Platform |
| [13.4](#134-drawing-text-cursor-input-and-walking) | Render, Shader, Texture, Mesh, Camera, Text, Cursor, Input, Rollover, Path, WalkBoxes, Physics |

## 13.1 Agents, scenes and property sets

### LuaAgent (83 functions)
Agents are the objects of a scene (characters, props, cameras, lights, menu buttons); these functions find, create, move, hide and query them.

```c
// Makes a new agent from a property set and puts it in a scene (the bottom scene if none given). [Ch.1: 57 calls] [port: api_agent.cpp]
// The 6th argument is the start visibility: the port must also write it into "Scene: Start Visibility", or the new agent shows up visible.
Agent* AgentCreate(const char* name, PropertySet* props, Vector3 position /*optional*/, Vector3 rotation /*optional*/, Scene* scene /*optional*/, bool hidden /*optional*/);
// Makes a copy of an agent (from the name). [not used by ch.1] [not ported]
?  AgentDuplicate(/* arguments not studied */);
// Removes an agent from its scene for good. [Ch.1: 1 call] [not ported]
void AgentDestroy(Agent* agent);
// Returns the agent under the mouse cursor (from the name). [not used by ch.1] [not ported]
?  AgentAtCursorPos(/* arguments not studied */);
// Loads an agent's files ahead of time (from the name). [not used by ch.1] [not ported]
?  AgentPreLoad(/* arguments not studied */);
// True if this agent's selection box is under the cursor (not only the topmost one). [Ch.1: 5 calls] [port: api_input.cpp]
bool AgentIsUnderCursor(Agent* agent);
// Returns the clickable agent at a screen position, or nil. [Ch.1: 4 calls] [port: api_input.cpp]
Agent* AgentAtScreenPos(Vector3 screenPos);
// Hangs one agent on another, so it moves with it. [Ch.1: 17 calls] [port: api_node.cpp]
// Without the third argument the child keeps its place in the world (default true).
void AgentAttach(Agent* child, Agent* parent, bool keepWorldPlace /*optional*/);
// Hangs an agent on one bone (skeleton node) of another agent. [Ch.1: 1 call] [port: api_node.cpp]
void AgentAttachToNode(Agent* child, Agent* parent, const char* nodeName, bool keepWorldPlace /*optional*/);
// Unhooks an agent from whatever it was attached to, keeping its place in the world. [Ch.1: 2 calls] [port: api_node.cpp]
void AgentDetach(Agent* agent);
// True if the boxes of two agents overlap (the same test as the trigger boxes). Called by chapters 2 and 5, not by chapter 1. [port: api_later.cpp]
bool AgentCollide(Agent* a, Agent* b);
// Returns the agent that contains a point or another agent (from the name). [not used by ch.1] [not ported]
?  AgentContaining(/* arguments not studied */);
// Finds an agent by name in any open scene; nil if there is none. [Ch.1: 178 calls] [port: api_agent.cpp]
Agent* AgentFind(const char* name);
// True if an agent of that name exists in an open scene. [Ch.1: 36 calls] [port: api_agent.cpp]
bool AgentExists(const char* name);
// Returns the agent's position relative to the agent it hangs on. [Ch.1: 22 calls] [port: api_node.cpp]
Vector3 AgentGetPos(Agent* agent);
// Sets the agent's position relative to the agent it hangs on; another agent may be given instead (its world position). [Ch.1: 19 calls] [port: api_node.cpp]
void AgentSetPos(Agent* agent, Vector3 position);
// Returns the agent's rotation (degrees) relative to its parent. [Ch.1: 2 calls] [port: api_node.cpp]
// The original also takes a skeleton node name as a last argument; the port ignores it.
Vector3 AgentGetRot(Agent* agent);
// Returns the agent's rotation as a quaternion (from the name). [not used by ch.1] [not ported]
?  AgentGetQuat(/* arguments not studied */);
// Sets the agent's rotation (degrees) relative to its parent. [Ch.1: 7 calls] [port: api_node.cpp]
void AgentSetRot(Agent* agent, Vector3 rotation);
// Sets the agent's rotation from a quaternion (from the name). [not used by ch.1] [not ported]
?  AgentSetRotFromQuat(/* arguments not studied */);
// Turns the agent a bit more around the up axis (from the name). [not used by ch.1] [not ported]
?  AgentIncYRot(/* arguments not studied */);
// Turns the agent a bit more (from the name). [not used by ch.1] [not ported]
?  AgentIncRot(/* arguments not studied */);
// Returns the direction the agent faces, in its parent's frame or (true) in the world; hung on a bone, as that bone stands (since patch 0112). [Ch.1: 9 calls] [port: api_node.cpp]
Vector3 AgentGetForwardVec(Agent* agent, bool world /*optional*/);
// Returns the agent's "right" direction the same way. [Ch.1: 2 calls] [port: api_node.cpp]
// Telltale's "right" is the -x direction, not +x.
Vector3 AgentGetRightVec(Agent* agent, bool world /*optional*/);
// Returns the agent's name. [Ch.1: 58 calls] [port: api_agent.cpp]
const char* AgentGetName(Agent* agent);
// Renames an agent (from the name). [not used by ch.1] [not ported]
?  AgentSetName(/* arguments not studied */);
// True if one agent is somewhere above another in the attachment tree (from the name). [not used by ch.1] [not ported]
?  AgentIsAncestor(/* arguments not studied */);
// Returns the agent this one hangs on, or nil. [Ch.1: 16 calls] [port: api_node.cpp]
Agent* AgentGetParent(Agent* agent);
// Returns the bone of the parent this agent hangs on, or nil. [not used by ch.1] [port: api_node.cpp]
Symbol AgentGetParentNode(Agent* agent);
// True if the agent has a given child (from the name). [not used by ch.1] [not ported]
?  AgentHasChild(/* arguments not studied */);
// Returns one child of the agent (from the name). [not used by ch.1] [not ported]
?  AgentGetChild(/* arguments not studied */);
// Returns a list of the agents attached to this one. [Ch.1: 5 calls] [port: api_node.cpp]
LuaTable AgentGetAttachments(Agent* agent);
// Returns the agent's children (probably a list like AgentGetAttachments). [Ch.1: 2 calls] [not ported]
LuaTable AgentGetChildren(Agent* agent);
// Returns where the agent appears on screen, through its scene's camera. [Ch.1: 5 calls] [port: api_node.cpp]
Vector3 AgentGetScreenPos(Agent* agent);
// Returns where the middle of the agent's clickable box appears on screen. [Ch.1: 3 calls] [port: api_input.cpp]
Vector3 AgentGetSelectionScreenPos(Agent* agent);
// Returns the agent's rotation (degrees) in the world. Hung on a bone, at that bone, as with AgentGetWorldPos. [Ch.1: 2 calls] [port: api_node.cpp]
Vector3 AgentGetWorldRot(Agent* agent);
// Returns the agent's world rotation as a quaternion (from the name). [not used by ch.1] [not ported]
?  AgentGetWorldRotQuat(/* arguments not studied */);
// Sets the agent's rotation (degrees) in the world. [Ch.1: 2 calls] [port: api_node.cpp]
void AgentSetWorldRot(Agent* agent, Vector3 rotation);
// Sets the agent's world rotation from a quaternion (from the name). [not used by ch.1] [not ported]
?  AgentSetWorldRotFromQuat(/* arguments not studied */);
// Returns the agent's position in the world. For an agent hung on a character's bone, the place at that bone, as the last picture had it (this follows the pose priorities, below). [Ch.1: 26 calls] [port: api_node.cpp]
Vector3 AgentGetWorldPos(Agent* agent);
// True if the agent's skeleton has a node of that name (from the name). [not used by ch.1] [not ported]
?  AgentHasNode(/* arguments not studied */);
// Puts the agent at a world position; another agent may be given instead. [Ch.1: 7 calls] [port: api_node.cpp]
void AgentSetWorldPos(Agent* agent, Vector3 position);
// Puts the agent at the world point under a screen position, at a depth in front of the camera. [Ch.1: 5 calls] [port: api_input.cpp]
// Without the depth the port keeps the agent's current distance from the camera.
void AgentSetWorldPosFromScreenPos(Agent* agent, Vector3 screenPos, float depth /*optional*/);
// Returns the world point under a screen position (from the name). [not used by ch.1] [not ported]
?  AgentGetWorldPosFromScreenPos(/* arguments not studied */);
// Puts the agent at the world point under the cursor (from the name). [not used by ch.1] [not ported]
?  AgentSetWorldPosFromCursorPos(/* arguments not studied */);
// Returns the world point under the cursor, for this agent (from the name; the scripts pass one argument). [Ch.1: 1 call] [not ported]
Vector3 AgentGetWorldPosFromCursorPos(Agent* agent);
// Hides or shows an agent, and with the third argument its attached agents too. [Ch.1: 218 calls] [port: api_agent.cpp]
// Hiding a scene's own agent hides the whole scene.
void AgentHide(Agent* agent, bool hide, bool children /*optional*/);
// Puts an agent into a scene (from the name). [not used by ch.1] [not ported]
?  AgentInsert(/* arguments not studied */);
// True if the agent is hidden. [Ch.1: 13 calls] [port: api_agent.cpp]
bool AgentIsHidden(Agent* agent);
// Turns the agent to face a position (from the name). [not used by ch.1] [not ported]
?  AgentFacePos(/* arguments not studied */);
// Returns the agent's own property set (its run-time settings). [Ch.1: 24 calls] [port: api_agent.cpp]
PropertySet* AgentGetProperties(Agent* agent);
// Returns the agent's entry in its scene file (from the name). [Ch.1: 9 calls] [port: api_extra.cpp]
PropertySet* AgentGetSceneProperties(Agent* agent);
// Returns the property set the agent was made from (its "class") (from the name). [Ch.1: 4 calls] [not ported]
PropertySet* AgentGetClassProperties(Agent* agent);
// Reads one property of the agent (also from its parent sets); nil if missing. [Ch.1: 17 calls] [port: api_agent.cpp]
Value AgentGetProperty(Agent* agent, const char* key);
// True if the agent or one of its parent sets has that property. [Ch.1: 2 calls] [port: api_agent.cpp]
bool AgentHasProperty(Agent* agent, const char* key);
// Writes one property of the agent. [Ch.1: 52 calls] [port: api_agent.cpp]
// The value is converted to the type the key already has; a new key takes its type from the value.
void AgentSetProperty(Agent* agent, const char* key, Value value);
// Writes one property into the agent's entry in the scene file (used by the asset tool script). [Ch.1: 1 call] [not ported]
void AgentSetSceneProperty(Agent* agent, const char* key, Value value);
// Removes properties from an agent (from the name). [not used by ch.1] [not ported]
?  AgentRemovePropertyKeyValues(/* arguments not studied */);
// Copies properties into an agent (from the name). [not used by ch.1] [not ported]
?  AgentImportPropertyKeyValues(/* arguments not studied */);
// Copies one agent's properties into another (from the name). [not used by ch.1] [not ported]
?  AgentImportAgentPropertyKeyValues(/* arguments not studied */);
// True if a property set is a parent of the agent's properties (from the name). [not used by ch.1] [not ported]
?  AgentIsParentProperty(/* arguments not studied */);
// Puts the agent back the way the scene file has it. [Ch.1: 6 calls] [port: api_saveload.cpp]
// flags: 1 = place and attachment, 2 = visibility; default: everything.
void AgentRestore(Agent* agent, int flags /*optional*/);
// Lets the player click the agent, or not. It writes the agent's "Game Selectable" property, which is the one flag the original has for this (the map's unlocked places and the jungle's idols depend on it; scripts also read the property back, `TOMI_SELECTABLE_FLAG=1` restores the old second flag). [Ch.1: 51 calls] [port: api_agent.cpp]
void AgentSetSelectable(Agent* agent, bool selectable);
// Returns the camera agent of the agent's scene. [Ch.1: 6 calls] [port: api_node.cpp]
// In the port this is the same code as SceneGetCamera.
Agent* AgentGetCamera(Agent* agent);
// Turns the agent's movement controller on or off (from the name). [not used by ch.1] [not ported]
?  AgentEnableMover(/* arguments not studied */);
// Returns the scene the agent belongs to. [Ch.1: 33 calls] [port: api_agent.cpp]
Scene* AgentGetScene(Agent* agent);
// Returns how big one screen pixel is at the agent's distance from the camera (1 without a camera). [Ch.1: referenced once, never called directly] [port: api_input.cpp]
float AgentGetPixelScale(Agent* agent);
// Returns the distance between two agents (from the name). [not used by ch.1] [not ported]
?  AgentDistanceToAgent(/* arguments not studied */);
// Returns the middle of the agent's clickable box, in its own frame or (true) in the world; nil if it has none. [Ch.1: 4 calls] [port: api_input.cpp]
Vector3 AgentGetSelectionCenter(Agent* agent, bool world /*optional*/);
// Turns a point given in the agent's own frame into a world point; for an agent hung on a bone, from the place at that bone (since patch 0112). [Ch.1: 2 calls] [port: api_input.cpp]
Vector3 AgentLocalToWorld(Agent* agent, Vector3 localPoint);
// Turns a world point into the agent's own frame (from the name). [not used by ch.1] [not ported]
?  AgentWorldToLocal(/* arguments not studied */);
// Turns a direction by the agent's world rotation. [Ch.1: 1 call] [port: api_node.cpp]
Vector3 AgentRotateToWorld(Agent* agent, Vector3 direction);
// Turns a direction back by the agent's world rotation (the opposite of AgentRotateToWorld). [Ch.1: 3 calls] [port: api_node.cpp]
Vector3 AgentRotateToLocal(Agent* agent, Vector3 direction);
// Returns the side-to-side and up-down angles (degrees) from the agent to a target. [Ch.1: 1 call] [port: api_node.cpp]
// Returns two numbers (yaw, then pitch); the target may be a position or an agent.
float AgentGetAnglesTo(Agent* agent, Vector3 target, Vector3 offset /*optional*/);
// True if the agent's box is inside its scene camera's view. [Ch.1: 2 calls] [port: api_node.cpp]
bool AgentIsOnScreen(Agent* agent);
// True if a scene refers to the agent (the dev-tool script passes an agent name) (from the name). [Ch.1: 1 call] [not ported]
bool AgentIsReferenced(const char* agentName);
// True if the agent still exists (from the name). [not used by ch.1] [not ported]
?  AgentIsValid(/* arguments not studied */);
// Turns the agent gradually toward something (from the name). [not used by ch.1] [not ported]
?  AgentTurnTowards(/* arguments not studied */);
// Asks for a function to be called when the agent is destroyed. [Ch.1: 2 calls] [not ported]
void AgentAddOnDestroyCallback(Agent* agent, LuaFunction callback);
// Returns a corner of the agent's box (from the name). [not used by ch.1] [not ported]
?  AgentGetCorner(/* arguments not studied */);
// Resets internal skeleton data of the agent (from the name). [not used by ch.1] [not ported]
?  AgentResetSkeletonHomogenousInfo(/* arguments not studied */);
// Switches lighting on or off for all the agent's textures (from the name). [not used by ch.1] [not ported]
?  AgentSetLightingForAllTextures(/* arguments not studied */);
// True if the agent has a see-through (alpha-blended) texture (from the name). [not used by ch.1] [not ported]
?  AgentHasAlphaBlendedTexture(/* arguments not studied */);
```

### LuaScene (30 functions)
A scene is one loaded `.scene` file with its agents; these functions open, close, hide and search scenes.

```c
// Makes a new scene file (used only by the asset-creation tool script). [Ch.1: 1 call] [not ported]
// The scripts pass a file path, a parent property set name and a true/false; the last one's meaning is not studied.
Scene* SceneCreate(const char* path, const char* parentProps, bool flag);
// Opens a scene in place of the current ones, then runs its start function. [Ch.1: 21 calls] [port: api_agent.cpp]
// Without a function, the function named after the scene is called; the optional argument is passed to it as text.
void SceneOpen(const char* scene, const char* function /*optional*/, const char* argument /*optional*/);
// Opens a scene on top of the ones already open (menus, inventory), then runs the function. [Ch.1: 22 calls] [port: api_agent.cpp]
void SceneAdd(const char* scene, const char* function /*optional*/);
// Closes an open scene. [Ch.1: 10 calls] [port: api_agent.cpp]
void SceneRemove(Scene* scene);
// Closes every open scene (from the name). [not used by ch.1] [not ported]
?  SceneRemoveAll(/* arguments not studied */);
// Gets a scene ready to be drawn (from the name). [not used by ch.1] [not ported]
?  ScenePrepareToRender(/* arguments not studied */);
// Stores an agent's current state into the scene's data (used by the dev-tool script). [Ch.1: 3 calls] [not ported]
// The scripts pass the scene, the agent and the number 1; what the number means is not studied.
void SceneCaptureAgentInfo(Scene* scene, Agent* agent, int what);
// Makes a scene also bring in the agents of another scene file. [Ch.1: 2 calls] [not ported]
void SceneAddReference(Scene* scene, const char* otherSceneFile);
// Adds an agent to a scene (from the name). [not used by ch.1] [not ported]
?  SceneAddAgent(/* arguments not studied */);
// Sets where an agent starts in the scene file (from the name). [not used by ch.1] [not ported]
?  SceneSetAgentStartPosition(/* arguments not studied */);
// Sets the starting rotation of an agent in the scene file, as a quaternion (used by the dev-tool script). [Ch.1: 1 call] [not ported]
void SceneSetAgentStartQuaternion(Scene* scene, const char* agentName, float x, float y, float z, float w);
// Chooses the walk-box file (where characters may walk) for a scene; ".wbox" is added if missing. [Ch.1: 8 calls] [port: api_walk.cpp]
void SceneSetWalkBoxes(Scene* scene, const char* walkBoxes);
// Hides or shows a whole scene. [Ch.1: 34 calls] [port: api_agent.cpp]
// The scene's own agent must be hidden with it: otherwise the inventory never came back on screen in the port.
void SceneHide(Scene* scene, bool hide);
// True if the scene is hidden. [Ch.1: 1 call] [port: api_agent.cpp]
bool SceneIsHidden(Scene* scene);
// Returns the agent of the camera the scene is seen through. [Ch.1: 12 calls] [port: api_node.cpp]
Agent* SceneGetCamera(Scene* scene);
// Returns a scene this one refers to (from the name). [not used by ch.1] [not ported]
?  SceneGetReferencedScene(/* arguments not studied */);
// Returns the scene's own agent (the one that stands for the whole scene). [Ch.1: 26 calls] [port: api_agent.cpp]
Agent* SceneGetSceneAgent(Scene* scene);
// Finds an open scene by name (".scene" added if missing); nil if it is not open. [Ch.1: 37 calls] [port: api_agent.cpp]
Scene* SceneFind(const char* name);
// True if the scene is open. [Ch.1: 8 calls] [port: api_agent.cpp]
bool SceneIsActive(Scene* scene);
// Returns one agent's entry in the scene file, by agent name. [Ch.1: 8 calls] [port: api_extra.cpp]
PropertySet* SceneGetAgentSceneProps(Scene* scene, const char* agentName);
// Returns the names of the agents' entries in the scene file (from the name). [not used by ch.1] [not ported]
?  SceneGetAgentScenePropNames(/* arguments not studied */);
// Returns the first scene that was opened (the one under all others). [Ch.1: 29 calls] [port: api_agent.cpp]
Scene* SceneGetBottomScene(void);
// Returns a list of the names of all open scenes, in the order they were opened. [Ch.1: 4 calls] [port: api_agent.cpp]
LuaTable SceneGetActiveSceneNames(void);
// Sets which scene is drawn in front (from the name). [not used by ch.1] [not ported]
?  SceneSetRenderPriority(/* arguments not studied */);
// Puts every agent of a scene back as the scene file has it (from the name). [not used by ch.1] [not ported]
?  SceneRestoreAllAgents(/* arguments not studied */);
// Returns a list of the names of the scene's agents. [Ch.1: 4 calls] [not ported]
LuaTable SceneGetAgentNames(Scene* scene);
// Returns a list of the scene's agents. [Ch.1: 11 calls] [port: api_agent.cpp]
LuaTable SceneGetAgents(Scene* scene);
// Returns the agents of a scene the player can click (from the name). [not used by ch.1] [not ported]
?  SceneGetSelectableAgents(/* arguments not studied */);
// Returns a list of the clickable, visible agents of a scene that a camera can see. [Ch.1: 1 call] [port: api_node.cpp]
LuaTable SceneGetSelectableAgentsInCamera(Scene* scene, Agent* camera);
// Asks for a global function (by name) to be called with the new camera's name whenever the scene's camera changes. [Ch.1: 2 calls] [port: api_propcb.cpp]
// The port must also call it when a chore switches the camera, or the opening's rain stays on the old camera.
void SceneAddOnCameraChangeCallback(Scene* scene, const char* functionName);
```

### LuaPropertySet (29 functions)
Property sets (`.prop` files and agents' settings) hold named values; a set can have parent sets (called "globals" here) whose values it inherits.

```c
// Returns a list of the set's keys. [Ch.1: 1 call] [not ported]
LuaTable PropertyGetKeys(PropertySet* props);
// Marks a set so that save games leave it out. [Ch.1: 1 call] [port: api_saveload.cpp]
void PropertyDontSaveInSaveGames(PropertySet* props);
// Adds a new key of a given type (such as "bool", "float", "String") to a set, with an optional first value. [Ch.1: 169 calls] [port: api_property.cpp]
void PropertyCreate(PropertySet* props, const char* key, const char* typeName, Value value /*optional*/);
// Removes all keys of the set itself. [Ch.1: 3 calls] [port: api_property.cpp]
void PropertyClearKeys(PropertySet* props);
// Removes all parent sets of a set (from the name). [Ch.1: 2 calls] [not ported]
void PropertyClearGlobals(PropertySet* props);
// Removes one key from the set. [Ch.1: 37 calls] [port: api_property.cpp]
void PropertyRemove(PropertySet* props, const char* key);
// True if the key exists; with false as the third argument, parent sets are not searched. [Ch.1: 14 calls] [port: api_property.cpp]
bool PropertyExists(PropertySet* props, const char* key, bool searchParents /*optional*/);
// Reads one key (also from parent sets); nil if missing. [Ch.1: 32 calls] [port: api_property.cpp]
Value PropertyGet(PropertySet* props, const char* key);
// Returns the type of a key (from the name). [not used by ch.1] [not ported]
?  PropertyGetKeyType(/* arguments not studied */);
// Returns the set that holds a key (from the name). [not used by ch.1] [not ported]
?  PropertyGetKeyPropertySet(/* arguments not studied */);
// Returns the property set a key's value refers to (from the name). [Ch.1: 1 call] [port: api_extra.cpp]
PropertySet* PropertyGetValuePropertySet(PropertySet* props, const char* key);
// Writes one key into the set. [Ch.1: 113 calls] [port: api_property.cpp]
// The value is converted to the type the key has here or in a parent; it is always written into this set itself.
void PropertySet(PropertySet* props, const char* key, Value value);
// Returns how many keys a set has (from the name). [not used by ch.1] [not ported]
?  PropertyNumKeys(/* arguments not studied */);
// Returns a set's keys (from the name). [not used by ch.1] [not ported]
?  PropertyKeys(/* arguments not studied */);
// Gives a set a parent set to inherit values from (no change if it is there already). [Ch.1: 69 calls] [port: api_property.cpp]
void PropertyAddGlobal(PropertySet* props, PropertySet* parent);
// True if the set inherits from that parent; with false as the third argument, only direct parents count. [Ch.1: 48 calls] [port: api_property.cpp]
bool PropertyHasGlobal(PropertySet* props, PropertySet* parent, bool searchDeeper /*optional*/);
// Returns a list of a set's parent sets (from the name). [Ch.1: 2 calls] [not ported]
LuaTable PropertyGetGlobals(PropertySet* props);
// Takes a parent set away from a set. [Ch.1: 5 calls] [port: api_property.cpp]
void PropertyRemoveGlobal(PropertySet* props, PropertySet* parent);
// True if the key is stored in the set itself, not only inherited (from the name). [Ch.1: 2 calls] [port: api_extra.cpp]
bool PropertyIsLocal(PropertySet* props, const char* key);
// Copies an inherited key into the set itself. [Ch.1: 14 calls] [port: api_property.cpp]
// Returns true unless the key was already local (also true for a key found nowhere, as in the real game).
bool PropertyMakeLocal(PropertySet* props, const char* key);
// Copies a set's keys and parents into another set; the parents' keys are copied after the set's own, as in the original (chapter 5 swaps Guybrush's model for the ghost one this way). Not used by chapter 1. [port: api_later.cpp]
void PropertyImportKeyValues(PropertySet* set, PropertySet* from);
// Copies only the local keys from one set into another (from the name). [not used by ch.1] [not ported]
?  PropertyImportLocalKeyValues(/* arguments not studied */);
// Asks for a function to be called whenever a key changes (in this set or a parent it inherits from). [Ch.1: 16 calls] [port: api_propcb.cpp]
// The function may be given by name; it is called later, in its own script thread, with the key and its new value.
void PropertyAddKeyCallback(PropertySet* props, const char* key, LuaFunction callback);
// True if a key has a change callback (from the name). [not used by ch.1] [not ported]
?  PropertyHasKeyCallback(/* arguments not studied */);
// Takes back a callback added with PropertyAddKeyCallback. [not used by ch.1] [port: api_propcb.cpp]
void PropertyRemoveKeyCallback(PropertySet* props, const char* key, LuaFunction callback);
// Removes all change callbacks of a set (from the name). [not used by ch.1] [not ported]
?  PropertyClearKeyCallbacks(/* arguments not studied */);
// Puts the same change callback on every key of a set (keys taken from keysFrom, or from props when it is nil). [Ch.1: 1 call] [port: api_propcb.cpp]
void PropertyAddMultiKeyCallback(PropertySet* props, PropertySet* keysFrom, LuaFunction callback, bool includeParents /*optional*/);
// Takes back the callbacks added with PropertyAddMultiKeyCallback. [Ch.1: 1 call] [port: api_propcb.cpp]
void PropertyRemoveMultiKeyCallback(PropertySet* props, PropertySet* keysFrom, LuaFunction callback, bool includeParents /*optional*/);
// Marks a set as changed (from the name). [not used by ch.1] [not ported]
?  PropertySetModified(/* arguments not studied */);
```

### LuaContainer (7 functions)
A container is a list or a map kept inside a property set; changes made here land in the property itself.

```c
// Returns how many elements the container holds. [Ch.1: 22 calls] [port: api_container.cpp]
int ContainerGetNumElements(Container* c);
// Returns one element, by position or (for a map) by key; nil if missing. [Ch.1: 16 calls] [port: api_container.cpp]
// Positions start at 0, not at 1 as usual in Lua (the scripts' helper file converts).
Value ContainerGetElement(Container* c, Value indexOrKey);
// Returns the name (key) of an element (from the name). [Ch.1: 4 calls] [port: api_extra.cpp]
const char* ContainerGetElementName(Container* c, int index);
// Removes every element. [Ch.1: 4 calls] [port: api_container.cpp]
void ContainerClear(Container* c);
// Adds an element at the end, or at a position; for a map the third argument is the key. [Ch.1: 23 calls] [port: api_container.cpp]
// Note the order: the value comes before the key.
void ContainerInsertElement(Container* c, Value value, Value keyOrPosition /*optional*/);
// Removes one element, by position or key. [Ch.1: 9 calls] [port: api_container.cpp]
void ContainerRemoveElement(Container* c, Value indexOrKey);
// Replaces one element, by position or key. [Ch.1: 12 calls] [port: api_container.cpp]
void ContainerSetElement(Container* c, Value indexOrKey, Value value);
```

### LuaGameLogic (5 functions)
The "game logic" is the property set that dialog and rule conditions are tested against.

```c
// Sets a game-logic value (from the name). [not used by ch.1] [not ported]
?  GameLogicSet(/* arguments not studied */);
// Makes an agent's properties the ones that rules and dialog conditions test. [Ch.1: 1 call] [port: api_dialog.cpp]
void GameLogicSetAgent(Agent* agent);
// Reads a game-logic value (from the name). [not used by ch.1] [not ported]
?  GameLogicGet(/* arguments not studied */);
// Clears the game logic (from the name). [not used by ch.1] [not ported]
?  GameLogicClear(/* arguments not studied */);
// Asks for a function to be called when the game logic changes (from the name). [not used by ch.1] [not ported]
?  GameLogicSetChangedCallback(/* arguments not studied */);
```

### LuaRules (7 functions)
Rules are "if these conditions hold, do these actions" records stored in the game's data; chapter 1's scripts never call these directly.

```c
// Turns a set of rules on or off (from the name). [not used by ch.1] [not ported]
?  RulesSetActive(/* arguments not studied */);
// Runs a set of rules (from the name). [not used by ch.1] [not ported]
?  RulesExecute(/* arguments not studied */);
// Runs one rule (from the name). [not used by ch.1] [not ported]
?  RuleExecute(/* arguments not studied */);
// Tests one rule's conditions without acting (from the name). [not used by ch.1] [not ported]
?  RuleTestCondition(/* arguments not studied */);
// Carries out one rule's actions without testing (from the name). [not used by ch.1] [not ported]
?  RulePerformActions(/* arguments not studied */);
// Opens a rule set for editing, a developer tool (from the name). [not used by ch.1] [not ported]
?  RulesEdit(/* arguments not studied */);
// Limits which agents rules may pick (from the name). [not used by ch.1] [not ported]
?  RulesAddAgentSelectionFilter(/* arguments not studied */);
```

### LuaIdle (5 functions)
Idles are the small "standing around" animations characters play between actions; these set the defaults of an idle slot.

```c
// Returns an idle slot's default settings (from the name). [not used by ch.1] [not ported]
?  IdleGetSlotDefaults(/* arguments not studied */);
// Sets an idle slot's default priority (from the name). [not used by ch.1] [not ported]
?  IdleSetSlotDefaultsBasePriority(/* arguments not studied */);
// Sets an idle slot's display name (from the name). [not used by ch.1] [not ported]
?  IdleSetSlotDefaultsFriendlyName(/* arguments not studied */);
// Sets how an idle slot blends from one idle to the next (from the name). [not used by ch.1] [not ported]
?  IdleSetSlotDefaultsTransitionStyle(/* arguments not studied */);
// Sets how long an idle slot takes to blend (from the name). [not used by ch.1] [not ported]
?  IdleSetSlotDefaultsTransitionTime(/* arguments not studied */);
```

### LuaActing (5 functions)
"Acting" is Telltale's system for a character's moods and body language while talking; chapter 1's scripts do not call these.

```c
// Returns the agent that belongs to an actor (from the name). [not used by ch.1] [not ported]
?  ActorToAgent(/* arguments not studied */);
// Returns the actor that belongs to an agent (from the name). [not used by ch.1] [not ported]
?  AgentToActor(/* arguments not studied */);
// Makes a character keep its idle behaviour across changes (from the name). [not used by ch.1] [not ported]
?  StyleIdleUsePersistentBehavior(/* arguments not studied */);
// Lets scripts control a character's idle by hand (from the name). [not used by ch.1] [not ported]
?  StyleIdleSetManualControl(/* arguments not studied */);
// Sets the idle used for a mood group in a style guide (from the name). [not used by ch.1] [not ported]
?  StyleGuideSetMoodGroupIdle(/* arguments not studied */);
```

## 13.2 Chores, controllers, dialogs and sound

### LuaPlaybackController (33 functions)

A controller is the "play head" of one running chore, animation or sound; these functions start, stop, pause, fade and query it.

```c
// Resumes a paused controller and marks it playing. [Ch.1: 3 calls] [port: api_chore.cpp]
void ControllerPlay(Controller* controller);

// Pauses a controller where it is; ControllerPlay resumes it. [Ch.1: 6 calls] [port: api_chore.cpp]
void ControllerPause(Controller* controller);

// Stops a controller (its chore, animation or sound ends). [Ch.1: 7 calls] [port: api_sound.cpp]
void ControllerStop(Controller* controller);

// Makes the calling script thread sleep until the controller has stopped playing. [Ch.1: 7 calls] [port: api_chore.cpp]
void ControllerWait(Controller* controller);

// Starts the controller and fades its strength (volume) up from 0 over the given seconds. [Ch.1: 1 call] [port: api_sound.cpp]
void ControllerFadeIn(Controller* controller, float seconds);

// Fades the controller's strength down to 0 over the given seconds, then stops it. [Ch.1: 3 calls] [port: api_sound.cpp]
// With no time (or a strength already at 0) it stops at once.
void ControllerFadeOut(Controller* controller, float seconds);

// Fades the controller's strength from where it is now to a new level over the given seconds. [Ch.1: 5 calls] [port: api_chore.cpp]
// Careful: the TIME comes first, then the target level. The optional last flag pauses it when the fade ends.
void ControllerFadeTo(Controller* controller, float seconds, float contribution, bool pauseAtEnd /*optional*/);

// Changes how fast the controller plays (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  ControllerSetTimeScale(/* arguments not studied */);

// Ends a controller immediately. [Ch.1: 18 calls] [port: api_chore.cpp]
void ControllerKill(Controller* controller);

// Returns how long the controller's chore/animation/sound is, in seconds. [Ch.1: 11 calls] [port: api_chore.cpp]
float ControllerGetLength(Controller* controller);

// Overrides how long the controller runs, in seconds. [Ch.1: not used by ch.1] [port: api_chore.cpp]
void ControllerSetLength(Controller* controller, float seconds);

// True while the controller is still playing. [Ch.1: 9 calls] [port: api_chore.cpp]
bool ControllerIsPlaying(Controller* controller);

// Tells whether the controller is paused (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  ControllerIsPaused(/* arguments not studied */);

// Sets the controller's strength; for a sound this is its volume (0 to 1). [Ch.1: not used by ch.1] [port: api_sound.cpp]
void ControllerSetVolume(Controller* controller, float volume);

// Turns looping on or off: a looping controller starts again from the beginning when it reaches the end. [Ch.1: 11 calls] [port: api_chore.cpp]
void ControllerSetLooping(Controller* controller, bool loop);

// Makes the controller hold its last frame when it ends instead of finishing (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  ControllerSetEndPause(/* arguments not studied */);

// Returns how many seconds into its chore/animation/sound the controller is. [Ch.1: 4 calls] [port: api_chore.cpp]
float ControllerGetTime(Controller* controller);

// Jumps the controller to a point in time, in seconds. [Ch.1: 25 calls] [port: api_chore.cpp]
void ControllerSetTime(Controller* controller, float seconds);

// Jumps the controller to a point given as a fraction of its length (0 = start, 1 = end). [Ch.1: 1 call] [port: api_chore.cpp]
void ControllerSetTimePercent(Controller* controller, float fraction);

// Returns the controller's current strength ("contribution", 0 to 1). [Ch.1: 1 call] [port: api_chore.cpp]
float ControllerGetContribution(Controller* controller);

// Sets the controller's strength ("contribution", 0 to 1) at once; ch.1 uses it to scale the ambience by distance. [Ch.1: 1 call] [port: api_extra.cpp]
void ControllerSetContribution(Controller* controller, float contribution);

// Gives the controller its own clock (PlaybackController flag 0x8000): it runs on the unscaled time, and its sound is never moved back to the game's clock. Sound_PlayAndUpdate, the music and the ambience set it. [Ch.1: 2 calls] [port: api_chore.cpp]
void ControllerDisableTimeSync(Controller* controller, bool disable);

// Puts the controller's sound in the voice group (so the voice volume setting applies). [Ch.1: 1 call] [port: api_sound.cpp]
void ControllerSetVoice(Controller* controller, bool on);

// Puts the controller's sound in the music group; in the port a music sound longer than half a second also loops. [Ch.1: 1 call] [port: api_sound.cpp]
void ControllerSetMusic(Controller* controller, bool on);

// Puts the controller's sound in the ambience group; in the port an ambience sound longer than half a second also loops. [Ch.1: 1 call] [port: api_sound.cpp]
void ControllerSetAmbient(Controller* controller, bool on);

// Picks which language's version of a voice the controller plays (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  ControllerSetLanguage(/* arguments not studied */);

// Gives the controller a name so ControllerFind can find it later. [Ch.1: 2 calls] [port: api_chore.cpp]
void ControllerSetName(Controller* controller, const char* name);

// Returns the playing controller with that name (a chore, animation or a name set with ControllerSetName), or nil. [Ch.1: 2 calls] [port: api_chore.cpp]
Controller* ControllerFind(const char* name);

// Lets the controller go on when the location changes (PlaybackController flag 0x40000). A location change makes the Lua state anew, and every other sound a script started ends with it (the real game, tests/oracle/junglesound.txt). Sound_PlayMusic and the ambience set it; the music finds its controller again by name (ControllerFind("Music")). [Ch.1: 2 calls] [port: api_chore.cpp]
void ControllerDrift(Controller* controller, bool drift);

// Sets the controller's priority against other controllers on the same agents (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  ControllerSetPriority(/* arguments not studied */);

// Ties the controller to a scene, so it belongs to (and ends with) that scene; ch.1 uses it on the credits music. [Ch.1: 1 call] [port: api_extra.cpp]
void ControllerSetScene(Controller* controller, Scene* scene);

// Returns the chore a controller is playing (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  ControllerGetChore(/* arguments not studied */);

// Returns the controller this one runs under (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  ControllerGetParent(/* arguments not studied */);
```

### LuaChore (16 functions)

A chore is a prepared little "scene performance" (animations, sounds, camera moves on several agents); these functions play and edit chores.

```c
// Starts a chore and returns its controller (nil if the chore isn't found). A name without ".chore" gets it added. [Ch.1: 33 calls] [port: api_chore.cpp]
// Ch.1 sometimes adds a priority, and a pair of names that plays the chore's "default" agent on another agent. The port uses both (the priority counts as the controller's priority, and for the pose, where the higher one is on top; without one it is 100; a trigger's chore at -999 sits just above the walk animator's idle at -1000: chapter 2.7); pairs other than "default" are only logged.
Controller* ChorePlay(Chore* chore, float priority /*optional*/, const char* agentInChore /*optional*/, const char* replacementAgent /*optional*/);

// Swaps an agent the chore was made for with another agent (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  ChoreSetAgentRemap(/* arguments not studied */);

// Starts a chore and makes the script thread sleep until it has finished. [Ch.1: 33 calls] [port: api_chore.cpp]
// Takes the same optional extras as ChorePlay.
void ChorePlayAndWait(Chore* chore, float priority /*optional*/, const char* agentInChore /*optional*/, const char* replacementAgent /*optional*/);

// Returns a table of the agents a chore moves. [Ch.1: 1 call] [port: api_extra.cpp]
LuaTable ChoreGetAgents(Chore* chore);

// Returns how long a chore is, in seconds. [Ch.1: not used by ch.1] [port: api_chore.cpp]
float ChoreGetLength(Chore* chore);

// Changes how long a chore is, in seconds; ch.1 uses it when it builds a chore for a scrolling list. [Ch.1: 1 call] [port: not ported]
void ChoreSetLength(Chore* chore, float seconds);

// Takes an agent out of a chore (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  ChoreRemoveAgent(/* arguments not studied */);

// Sets which agent a chore attaches something to (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  ChoreSetAttachmentAgent(/* arguments not studied */);

// Sets the position of a chore's attachment (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  ChoreSetAttachmentPosition(/* arguments not studied */);

// Sets the rotation of a chore's attachment (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  ChoreSetAttachmentRotation(/* arguments not studied */);

// Sets the rotation of a chore's attachment as a quaternion (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  ChoreSetAttachmentQuaternion(/* arguments not studied */);

// Makes an attached object keep its place in the world when attached (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  ChoreSetAttachmentPreserveWorldPos(/* arguments not studied */);

// Makes an attached object stay attached after the chore ends (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  ChoreSetAttachmentLeaveAttached(/* arguments not studied */);

// Removes one animated value from a chore's resource (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  ChoreResourceRemoveAnimatedValue(/* arguments not studied */);

// Turns random sound effects on or off for an agent in a chore (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  ChoreAgentEnableRandomSFX(/* arguments not studied */);

// Forces an agent's look-at (head turning) rule on during a chore (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  ChoreForceLookAtConstraint(/* arguments not studied */);
```

### LuaAnimation (7 functions)

Animations are single movement clips for one agent; these functions play them directly, without a chore.

```c
// Creates a new, empty animation (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  AnimationCreate(/* arguments not studied */);

// Returns an animation's name (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  AnimationGetName(/* arguments not studied */);

// Returns an animation's length in seconds (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  AnimationGetLength(/* arguments not studied */);

// Clears an animation's contents (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  AnimationClear(/* arguments not studied */);

// Plays an animation on an agent and waits until it ends (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  PlayAnimationAndWait(/* arguments not studied */);

// Plays an animation clip (".anm" added if missing) on an agent and returns its controller, or nil if the agent or file is missing. [Ch.1: 4 calls] [port: api_chore.cpp]
// Ch.1 always passes a third number (100 or 10000): the priority. The animation with the higher one is on top (it counts for the pose before the clips' own priorities; `TOMI_NO_SCRIPT_PRIORITY=1` switches this off).
Controller* PlayAnimation(Agent* agent, const char* animation, float priority /*optional*/);

// Plays an animation on an agent over and over (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  PlayAnimationLooping(/* arguments not studied */);
```

### LuaDialog (58 functions)

These run the game's conversations and one-off lines ("dialogs" and "solo items" stored in .dlg files) and let the scripts hook into each step.

```c
// Starts a dialog or solo item from a .dlg file and returns its instance number (-1 if not found). It starts on the next frame. [Ch.1: 3 calls] [port: api_dialog.cpp]
int DialogRun(const char* dlgFile, const char* name, const char* branch /*optional*/);

// Runs a dialog and waits until it finishes (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogRunAndWait(/* arguments not studied */);

// Lets a paused dialog go on (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogContinue(/* arguments not studied */);

// Lets a paused dialog go on and waits until it finishes (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogContinueAndWait(/* arguments not studied */);

// Makes the script thread sleep until the given dialog instance has ended. [Ch.1: 3 calls] [port: api_dialog.cpp]
void DialogWait(int dialogID);

// Stops one running dialog instance; true if it was running. [Ch.1: 1 call] [port: api_dialog.cpp]
bool DialogStop(int dialogID);

// Stops every running dialog. [Ch.1: 1 call] [port: api_dialog.cpp]
void DialogStopAll(void);

// True if the .dlg file has a dialog or solo item with that name. [Ch.1: 20 calls] [port: api_dialog.cpp]
// With the third argument true, a solo item only counts if one of its versions is currently allowed (visible).
bool DialogExists(const char* dlgFile, const char* name, bool testVisible /*optional*/);

// Makes a dialog continue in another branch (pass nil as the ID for "the dialog named here"). [Ch.1: not used by ch.1] [port: api_dialog.cpp]
void DialogSetBranch(int dialogID /*or nil*/, const char* dialogName, const char* branchName);

// Makes the running conversation go on in another branch when its current line ends. Called by chapter 5 (3 calls), not by chapter 1. [port: api_later.cpp]
void DialogJumpToBranch(int dialogID /*or nil*/, const char* branchName);

// Returns the writers' notes of a solo item (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogGetSoloItemNotes(/* arguments not studied */);

// Names the script function to call when new choices appear on screen. [Ch.1: 1 call] [port: api_dialog.cpp]
void DialogUISetNewChoiceCallback(const char* functionName);

// Names the script function to call when a dialog begins. [Ch.1: 2 calls] [port: api_dialog.cpp]
void DialogUISetDlgBeginCallback(const char* functionName);

// Names the script function to call when a dialog ends. [Ch.1: 2 calls] [port: api_dialog.cpp]
void DialogUISetDlgEndCallback(const char* functionName);

// Names the script function to call when a dialog branch begins. [Ch.1: not used by ch.1] [port: api_dialog.cpp]
void DialogUISetBranchBeginCallback(const char* functionName);

// Names the script function to call when a dialog branch ends. [Ch.1: not used by ch.1] [port: api_dialog.cpp]
void DialogUISetBranchEndCallback(const char* functionName);

// Names the script function to call when a dialog item begins. [Ch.1: not used by ch.1] [port: api_dialog.cpp]
void DialogUISetItemBeginCallback(const char* functionName);

// Names the script function to call when a dialog item ends. [Ch.1: not used by ch.1] [port: api_dialog.cpp]
void DialogUISetItemEndCallback(const char* functionName);

// Names the script function to call when an exchange (a run of spoken lines) begins. [Ch.1: not used by ch.1] [port: api_dialog.cpp]
void DialogUISetExchangeBeginCallback(const char* functionName);

// Names the script function to call when an exchange ends. [Ch.1: not used by ch.1] [port: api_dialog.cpp]
void DialogUISetExchangeEndCallback(const char* functionName);

// Names a script function used when testing dialogs (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogUISetDlgTestCallback(/* arguments not studied */);

// Picks choice number n (counting from 1) in a running dialog; false if there is no such choice. [Ch.1: 1 call] [port: api_dialog.cpp]
bool DialogSelectChoice(int dialogID, int n);

// Returns how many choices the dialog is offering right now. [Ch.1: 1 call] [port: api_dialog.cpp]
int DialogGetNumChoices(int dialogID);

// Returns the on-screen text of choice n, with director's comments removed unless the preference keeps them. [Ch.1: 1 call] [port: api_dialog.cpp]
const char* DialogGetChoiceDispText(int dialogID, int n);

// Returns the first spoken line behind choice n, with director's comments removed unless the preference keeps them. [Ch.1: 1 call] [port: api_dialog.cpp]
const char* DialogGetChoiceFirstLine(int dialogID, int n);

// Returns the internal name of choice n. [Ch.1: not used by ch.1] [port: api_dialog.cpp]
const char* DialogGetChoiceName(int dialogID, int n);

// Returns the extra data stored with a choice (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogGetChoiceUserdata(/* arguments not studied */);

// Returns the extra data (a symbol) stored with the first currently allowed version of a solo item, or nil. [Ch.1: 2 calls] [port: api_dialog.cpp]
Symbol DialogGetSoloItemUserdata(const char* dlgFile, const char* name);

// Returns a picture to show for a choice (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogGetChoiceTexture(/* arguments not studied */);

// True if that dialog instance is running; with no ID, true if any dialog is running. [Ch.1: 3 calls] [port: api_dialog.cpp]
bool DialogIsRunning(int dialogID /*optional*/);

// Returns the instance number of the dialog running now, or nil if none. [Ch.1: not used by ch.1] [port: api_dialog.cpp]
int DialogGetCurrentID(void);

// Tells whether a dialog line is being spoken right now (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogLineIsRunning(/* arguments not studied */);

// Turns on making chores for lines that only have timed text (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  TimedTextUseCreateChores(/* arguments not studied */);

// Returns the controller of the line the dialog is playing now (no ID: the current dialog's), or nil. [Ch.1: 1 call] [port: api_dialog.cpp]
Controller* DialogGetCurPlaybackController(int dialogID /*optional*/);

// Returns a dialog's controller (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogGetPlaybackController(/* arguments not studied */);

// Returns the name of the dialog a running instance plays (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogGetInstanceActiveDlgName(/* arguments not studied */);

// True while that solo item instance is still running, or about to start (a solo dialog not yet finished counts, as in the original). [Ch.1: 1 call] [port: api_dialog.cpp]
bool DialogIsSoloItemRunning(int dialogID);

// Tells whether a solo item is a cutscene (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogIsSoloItemCutscene(/* arguments not studied */);

// Returns the chore a solo item plays (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogGetSoloItemChore(/* arguments not studied */);

// Returns the text of a named text entry in a .dlg file, in the current language; "" if none. [Ch.1: 17 calls] [port: api_dialog.cpp]
// Director's comments in [brackets] and acting notes in {braces} are removed unless the preference keeps them.
// The port, on the Vita: chapter 1's hints come from ui_text_ipad.dlg and ui_text_ps3.dlg where those have them (touch screen and stick instead of mouse and keys; patch 0114).
const char* DialogGetText(const char* dlgFile, const char* textName);

// Forgets everything dialogs remember (which lines were already said, and so on). [Ch.1: 1 call] [port: api_dialog.cpp]
void DialogClearRuntimeState(void);

// Skips to the next line of the dialog (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogAdvanceCurrentLine(/* arguments not studied */);

// Checks dialog data for mistakes (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogSanityCheck(/* arguments not studied */);

// Swaps an agent in a dialog's chores for another (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogSetChoreAgentRemap(/* arguments not studied */);

// Switches on a backward-compatible rule for running dialog items (a setting bit, no arguments). [Ch.1: not used by ch.1] [port: api_dialog.cpp]
void DialogSetBCItemExecuteBehavior(void);

// Switches on a backward-compatible rule for entering dialog items (a setting bit, no arguments). [Ch.1: not used by ch.1] [port: api_dialog.cpp]
void DialogSetBCEnterItemBehavior(void);

// Switches on the newer handling of background chores in dialogs (a setting bit; the port stores it but doesn't use it yet). [Ch.1: 1 call] [port: api_dialog.cpp]
void DialogSetBGChoreBehaviorVersion2(void);

// Lets an exchange with no spoken lines still show its display text (a setting bit). [Ch.1: 1 call] [port: api_dialog.cpp]
void DialogSetAllowDispTextForEmptyExchangesBehavior(void);

// Names the script function to call when the player picks an exchange that was already heard; "" clears it. [Ch.1: 2 calls] [port: api_dialog.cpp]
void DialogSetExchangeRepeatedCallback(const char* functionName);

// Returns how many exchanges a solo item has (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogGetSoloItemNumExchanges(/* arguments not studied */);

// Returns all the names in a dialog file (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogGetAllNames(/* arguments not studied */);

// Returns how many lines an exchange has (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogExchangeGetNumLines(/* arguments not studied */);

// Returns the chore of an exchange (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogExchangeGetChore(/* arguments not studied */);

// Lists lines whose chores are missing (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogGetMissingChores(/* arguments not studied */);

// Sets the chore that plays in the background of a branch (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogSetBranchBackgroundChore(/* arguments not studied */);

// Sets the chore that plays in the background of a whole dialog (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogSetDialogBackgroundChore(/* arguments not studied */);

// Tells whether a dialog item ends the conversation (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogItemExitsDialog(/* arguments not studied */);

// Tells whether an exchange ends the conversation (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DialogExchangeExitsDialog(/* arguments not studied */);
```

### LuaDlg (51 functions)

The newer "Dlg" conversation system (node-based) that later Telltale games use; Tales of Monkey Island ch.1 never calls any of it.

```c
// Adds a script function to call when choices become available (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgAddCallbackChoicesAvailable(/* arguments not studied */);

// Forgets everything Dlg conversations remember (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgClearRuntimeState(/* arguments not studied */);

// Adds a script function to call when the choices change (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgAddCallbackChoicesChanged(/* arguments not studied */);

// Turns debug tracing of Dlg conversations on or off (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgSetTrace(/* arguments not studied */);

// Adds a script function to call when a Dlg conversation begins (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgAddCallbackDialogBegin(/* arguments not studied */);

// Adds a script function to call when a Dlg conversation ends (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgAddCallbackDialogEnd(/* arguments not studied */);

// Sets the script function to call when a node begins (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgSetCallbackNodeBegin(/* arguments not studied */);

// Sets the script function to call when a node ends (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgSetCallbackNodeEnd(/* arguments not studied */);

// Switches on the "2.0" Dlg system (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgEnable20System(/* arguments not studied */);

// Tells whether the "2.0" Dlg system is on (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgIs20SystemEnabled(/* arguments not studied */);

// Sets whether script nodes block by default (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgSetScriptNodeBlockingDefault(/* arguments not studied */);

// Returns the choices on offer (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgGetChoices(/* arguments not studied */);

// Picks a choice (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgSelectChoice(/* arguments not studied */);

// Returns a node's name (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgGetNodeName(/* arguments not studied */);

// Tells whether a Dlg object is visible (allowed) right now (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgIsObjVisible(/* arguments not studied */);

// Starts a Dlg conversation (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgRun(/* arguments not studied */);

// Returns the controller of what the conversation plays now (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgGetCurPlaybackController(/* arguments not studied */);

// Starts a Dlg conversation and waits until it ends (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgRunAndWait(/* arguments not studied */);

// Waits until a Dlg conversation ends (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgWait(/* arguments not studied */);

// Tells whether a Dlg conversation is running (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgIsRunning(/* arguments not studied */);

// Stops a Dlg conversation (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgStop(/* arguments not studied */);

// Pauses a Dlg conversation (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgPause(/* arguments not studied */);

// Resumes a paused Dlg conversation (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgResume(/* arguments not studied */);

// Stops a Dlg conversation once the current node is done (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgStopAfterNodeCompletes(/* arguments not studied */);

// Reads a user property stored on a Dlg object (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgGetObjUserPropsValue(/* arguments not studied */);

// Tells whether a choice leads to a node not yet played (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgChoiceLeadsToUnplayedNode(/* arguments not studied */);

// Tells whether an object leads to a node not yet played (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgObjectLeadsToUnplayedNode(/* arguments not studied */);

// Works out which node the conversation would reach (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgEvaluateToNode(/* arguments not studied */);

// Returns the text of a text node (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgGetTextNodeText(/* arguments not studied */);

// Returns the speakers of an exchange node (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgGetExchangeNodeSpeakers(/* arguments not studied */);

// Collects all nodes of one type (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgCollectNodesOfType(/* arguments not studied */);

// Returns the speakers' names of an exchange node (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgGetExchangeNodeSpeakerNames(/* arguments not studied */);

// Returns the node that follows a node (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgNodeGetNextNode(/* arguments not studied */);

// Returns the first nodes of each chain (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgGetChainHeadNodes(/* arguments not studied */);

// Swaps an agent in an exchange's chore for another (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgSetExchangeChoreAgentRemap(/* arguments not studied */);

// Removes such an agent swap (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgClearExchangeChoreAgentRemap(/* arguments not studied */);

// Allows language aliases to point to each other without limit (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgSetBehaviorAllowEndlessLangAliasChain(/* arguments not studied */);

// Adds a node to a Dlg (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgAddNode(/* arguments not studied */);

// Sets where a jump node jumps to (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgSetJumpData(/* arguments not studied */);

// Sets the chore of a node (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgSetChore(/* arguments not studied */);

// Makes a node visible only when a true/false value matches (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgNodeSetBoolRuleVisibility(/* arguments not studied */);

// Makes a node visible only when a whole-number value matches (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgNodeSetIntRuleVisibility(/* arguments not studied */);

// Makes a node visible only when a decimal value matches (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgNodeSetFloatRuleVisibility(/* arguments not studied */);

// Renames a node (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgSetNodeName(/* arguments not studied */);

// Sets the script text of a script node (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgSetScriptText(/* arguments not studied */);

// Adds a line of text to an exchange (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgAddExchangeText(/* arguments not studied */);

// Sets a time condition on a node (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgSetTimeCondition(/* arguments not studied */);

// Sets the data of a sequence node (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgSetSequenceNodeData(/* arguments not studied */);

// Inserts a node into a Dlg (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgInsertNode(/* arguments not studied */);

// Sets the text of a text node (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgTextNodeSetText(/* arguments not studied */);

// Writes a user property on a Dlg object (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  DlgSetObjUserPropsValue(/* arguments not studied */);
```

### LuaSubtitle (16 functions)

A subtitle is one spoken line on screen; the engine gives each a number, and these functions let the scripts show, place and read it.

```c
// Names the script function to call when a sequence of subtitles begins. [Ch.1: 1 call] [port: api_dialog.cpp]
void SubtitleSetBeginSequenceCallback(const char* functionName);

// Names the script function to call when a sequence of subtitles ends. [Ch.1: 1 call] [port: api_dialog.cpp]
void SubtitleSetEndSequenceCallback(const char* functionName);

// Names the script function to call when a new subtitle appears (it gets the subtitle's number). [Ch.1: 1 call] [port: api_dialog.cpp]
void SubtitleSetCreateCallback(const char* functionName);

// Names the script function to call when a subtitle goes away. [Ch.1: 1 call] [port: api_dialog.cpp]
void SubtitleSetDestroyCallback(const char* functionName);

// Returns the speaker name as written in the line's data (in capitals). [Ch.1: not used by ch.1] [port: api_dialog.cpp]
const char* SubtitleGetPrefix(int subtitleID);

// Returns the director's comments of a subtitle (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  SubtitleGetTextComments(/* arguments not studied */);

// Returns the subtitle's text, with director's comments removed unless the preference keeps them. [Ch.1: 1 call] [port: api_dialog.cpp]
const char* SubtitleGetText(int subtitleID);

// Says which agent (a text object on screen) shows this subtitle. [Ch.1: 1 call] [port: api_dialog.cpp]
void SubtitleBindDisplayAgent(int subtitleID, Agent* displayAgent);

// Removes that link again. [Ch.1: 1 call] [port: api_dialog.cpp]
void SubtitleUnbindDisplayAgent(int subtitleID);

// Returns the dialog instance that is speaking this line, or -1. [Ch.1: not used by ch.1] [port: api_dialog.cpp]
int SubtitleGetDlgInstanceID(int subtitleID);

// Jumps a subtitle to its end (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  SubtitleAdvanceToEnd(/* arguments not studied */);

// Moves all subtitles on screen on (skips them) (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  AdvanceActiveSubtitles(/* arguments not studied */);

// Returns a subtitle's strength / fade level (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  SubtitleGetContribution(/* arguments not studied */);

// Returns the controller of the chore that plays the line, or nil. [Ch.1: not used by ch.1] [port: api_dialog.cpp]
Controller* SubtitleGetController(int subtitleID);

// Returns how long a subtitle lasts (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  SubtitleGetLength(/* arguments not studied */);

// Returns the name of the agent (character in the scene) who speaks the line. [Ch.1: 1 call] [port: api_dialog.cpp]
const char* SubtitleGetAgentName(int subtitleID);
```

### LuaLanguage (16 functions)

These pick the language of the game's text and voices and read text out of the language files (.langdb).

```c
// Adds a mouth-shape animation to a lip-sync table (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  PhonemeTableAddAnimation(/* arguments not studied */);

// Switches the game to another language file (".langdb" added if missing), if that file exists, and saves the choice in the preferences. [Ch.1: 1 call] [port: api_dialog.cpp]
void LanguageSetDatabase(const char* langdbFile);

// Returns the language file in use (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  LanguageGetDatabase(/* arguments not studied */);

// Returns the current language's name, e.g. "english" (the language file's name without extension); "" if none. [Ch.1: 1 call] [port: api_dialog.cpp]
const char* LanguageGetCurLanguage(void);

// Creates a new language file (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  LanguageCreateDatabase(/* arguments not studied */);

// Adds an entry to a language file (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  LanguageDatabaseAdd(/* arguments not studied */);

// Returns one entry (text and voice) of a language file (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  LanguageGetResource(/* arguments not studied */);

// Tells whether lip-sync recording should ignore the text (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  LanguageGetRecordLipSyncIgnoreText(/* arguments not studied */);

// Returns the text with a given ID number (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  LanguageGetTextFromID(/* arguments not studied */);

// Returns the text that belongs to a voice file (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  LanguageGetTextFromFile(/* arguments not studied */);

// Returns the speaker name that belongs to a voice file (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  LanguageGetPrefixFromFile(/* arguments not studied */);

// Returns the ID number that belongs to a voice file (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  LanguageGetIDFromFile(/* arguments not studied */);

// Sets the animation file for a language entry (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  LanguageSetAnimationFile(/* arguments not studied */);

// Skips the line being spoken (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  LangAdvanceCurrentLine(/* arguments not studied */);

// Returns the current language (another version of LanguageGetCurLanguage) (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  LangGetCurLanguage(/* arguments not studied */);

// Sets the current language (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  LangSetCurLanguage(/* arguments not studied */);
```

### LuaLocalization (4 functions)

Switches for which "localized" versions of the game's data are turned on.

```c
// Returns all localization switches (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  LocalizationGetAll(/* arguments not studied */);

// True if the named localization is switched on. [Ch.1: 12 calls] [port: api_misc.cpp]
// Ch.1 really uses it as a platform check: it asks about names like "iPhone", "Wii" and "Xbox360". The port answers true only for "english", so all those checks say no.
bool LocalizationGetEnabled(const char* name);

// Switches a localization on or off (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  LocalizationSetEnabled(/* arguments not studied */);

// Switches all localizations off (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  LocalizationClearAll(/* arguments not studied */);
```

### LuaAudio (5 functions)

An older set of sound and voice functions; ch.1 uses LuaSound instead.

```c
// Plays a sound (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  AudioPlay(/* arguments not studied */);

// Plays a sound and waits until it ends (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  AudioPlayAndWait(/* arguments not studied */);

// Plays a voice line (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  VoicePlay(/* arguments not studied */);

// Plays a voice line and waits until it ends (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  VoicePlayAndWait(/* arguments not studied */);

// Returns how long a voice line is (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  GetVoiceLength(/* arguments not studied */);
```

### LuaSound (4 functions)

Plays sound files; each playing sound gets a controller, which the LuaPlaybackController functions then fade, stop or put in the music/ambience/voice group.

```c
// Starts a sound file and returns its controller, or nil if there is no such sound. [Ch.1: 11 calls] [port: api_sound.cpp]
// The volume (0 to 1, default 1) is the controller's contribution; a fade-in time other than 0 fades it in from
// silence over that many seconds instead of starting at once (LuaHelperPlaySound 0x3a2dbc; SoundPlayAndWait the same).
Controller* SoundPlay(const char* sound, float volume /*optional*/, float fade_in /*optional*/);

// Plays a sound without returning a controller (from the name). [Ch.1: not used by ch.1] [port: not ported]
?  SoundPlayNoReturn(/* arguments not studied */);

// Starts a sound file and makes the script thread sleep until it has finished. [Ch.1: 2 calls] [port: api_sound.cpp]
void SoundPlayAndWait(const char* sound);

// Changes the pitch (playback speed) of a playing sound: 1 is normal, lower is deeper. [Ch.1: 2 calls] [port: api_sound.cpp]
void SoundSetPitch(Controller* soundController, float pitch);
```

## 13.3 Engine, threads, files, saves and platforms

### LuaMisc (104 functions)

A mixed bag: which machine the game runs on, clocks and random numbers, printing, starting scripts, quitting, and many tool-only or console-only helpers the shipped chapter never touches.

```c
// Sends a usage-tracking report (from the name). [not used by ch.1] [not ported]
?  CSISendTracking(/* arguments not studied */);

// Turns on tracing of the running Lua code (from the name). [not used by ch.1] [not ported]
?  LuaSetTrace(/* arguments not studied */);

// Turns that Lua tracing off again (from the name). [not used by ch.1] [not ported]
?  LuaNotTrace(/* arguments not studied */);

// Gives the current project's name (from the name). [not used by ch.1] [not ported]
?  GetProjectName(/* arguments not studied */);

// Gives the game's preferences property set (volume, subtitles and other settings). [Ch.1: 28 calls] [port: api_property.cpp]
PropertySet* GetPreferences(void);

// Switches the in-house tool's editing mode (from the name). [not used by ch.1] [not ported]
?  ToolModeSet(/* arguments not studied */);

// Gives the size of the memory heap in megabytes (from the name). [not used by ch.1] [not ported]
?  GetHeapSizeMB(/* arguments not studied */);

// Gives the in-house tool's editing mode (from the name). [not used by ch.1] [not ported]
?  ToolModeGet(/* arguments not studied */);

// Says whether this is Telltale's in-house tool build; always false here, which keeps the scripts' tool-only code switched off. [Ch.1: 33 calls] [port: api_misc.cpp]
bool IsToolBuild(void);

// Says whether the engine was started as a command-line tool; always false. [Ch.1: 1 call] [port: api_misc.cpp]
bool IsRunningFromCommandLine(void);

// Says whether the game is the PC version; true when the port runs the PC game data. [Ch.1: 3 calls] [port: api_misc.cpp]
bool IsEnginePC(void);

// Says whether the game runs on a Wii; always false. [Ch.1: 6 calls] [port: api_misc.cpp]
bool IsEngineWii(void);

// Says whether the game runs on an Xbox 360; always false. [Ch.1: 2 calls] [port: api_misc.cpp]
bool IsEngineXbox360(void);

// Says whether the game runs on a PlayStation 3; always false. [Ch.1: 2 calls] [port: api_misc.cpp]
bool IsEnginePS3(void);

// Says whether the game runs on a Mac (from the name). [not used by ch.1] [not ported]
?  IsEngineMac(/* arguments not studied */);

// Says whether the game is the iPhone/iPad version; the port answers the opposite of IsEnginePC. [Ch.1: 5 calls] [port: api_misc.cpp]
bool IsEngineIPhone(void);

// Says whether the game runs on Android (from the name). [not used by ch.1] [not ported]
?  IsEngineAndroid(/* arguments not studied */);

// Says whether the engine runs inside the Maya 3D editor; always false. [Ch.1: 3 calls] [port: api_misc.cpp]
bool IsRunningFromMaya(void);

// Resets the link to the SourceSafe version-control system, for the tools (from the name). [not used by ch.1] [not ported]
?  ResetSourceSafe(/* arguments not studied */);

// Answers "no to all" for SourceSafe questions, for the tools (from the name). [not used by ch.1] [not ported]
?  SetSourceSafeNoToAll(/* arguments not studied */);

// Speeds the game's clock up or slows it down (from the name). [not used by ch.1] [not ported]
?  SetTimeScale(/* arguments not studied */);

// Asks Lua to free memory nothing uses any more. [Ch.1: 1 call] [port: api_extra.cpp]
// Called once by trigger.lua; the port's Lua frees memory by itself.
void GarbageCollect(void);

// Sets how much the developer console prints (from the name). [not used by ch.1] [not ported]
?  ConsoleSetVerbosity(/* arguments not studied */);

// Restarts the random-number sequence from a given seed (from the name). [not used by ch.1] [not ported]
?  RandomSeed(/* arguments not studied */);

// Gives a random whole number from low to high, both included (swapped if given the wrong way round). [Ch.1: 2 calls] [port: api_misc.cpp]
int RandomInt(int low, int high);

// Gives a random number with decimals between low and high. [Ch.1: 4 calls] [port: api_misc.cpp]
float RandomFloat(float low, float high);

// Says whether the developers' secret key is held (debugmenu.lua). [Ch.1: 1 call] [not ported]
// The port's stand-in answers nothing (nil).
bool DeveloperKeyPressed(void);

// Checks that an engine object is still valid, for debugging (from the name). [not used by ch.1] [not ported]
?  ValidateT3Object(/* arguments not studied */);

// Tells the walk animation system to use this game's animation-priority rules (_project.lua at start). [Ch.1: 1 call] [not ported]
// The port's walking already follows the rules chapter 1 needs.
void WalkAnimatorUseCurrentPriorities(void);

// Switches the walk animation system to the second priority rules (from the name). [not used by ch.1] [not ported]
?  WalkAnimatorUsePrioritiesVer2(/* arguments not studied */);

// Gives the folder the game is installed in (from the name). [not used by ch.1] [not ported]
?  GetInstallPath(/* arguments not studied */);

// Says whether a Windows registry key exists (setup.lua, PC settings). [Ch.1: 1 call] [not ported]
// The port's stand-in answers nothing (nil).
bool RegistryKeyExists(const char *key);

// Reads a value from the Windows registry (setup.lua, PC settings such as the screen resolution). [Ch.1: 9 calls] [not ported]
// The port's stand-in answers nothing (nil).
const char *RegistryGetValue(const char *key, const char *name);

// Writes a value to the Windows registry (menusettings.lua, the PC resolution). [Ch.1: 1 call] [not ported]
void RegistrySetValue(const char *key, const char *name, const char *value);

// Adds a category for developers' notes (from the name). [not used by ch.1] [not ported]
?  NoteAddCategory(/* arguments not studied */);

// Gives the game's internal name (from the name). [not used by ch.1] [not ported]
?  GameGetName(/* arguments not studied */);

// Sets the game's internal name (_project.lua: "Monkey Island " plus the episode). [Ch.1: 1 call] [not ported]
void GameSetName(const char *name);

// Gives the game's display name (from the name). [not used by ch.1] [not ported]
?  GameGetFriendlyName(/* arguments not studied */);

// Sets the game's display name (_project.lua). [Ch.1: 1 call] [not ported]
void GameSetFriendlyName(const char *name);

// Sets the name the platform shows for the save data; the port only remembers it (its save folder is fixed). [Ch.1: 1 call] [port: api_saveload.cpp]
void GameSetSaveDataGameName(const char *name);

// Sets the comment the platform shows for the save data (from the name). [not used by ch.1] [not ported]
?  GameSetSaveDataComment(/* arguments not studied */);

// Allows or forbids saving by hand (from the name). [not used by ch.1] [not ported]
?  GameSetPermitsManualSaves(/* arguments not studied */);

// Gives the whole text of a file (credits.lua reads the credits text with it). [Ch.1: 1 call] [port: api_extra.cpp]
// Ported 2026-12-17 (api_extra.cpp).
const char *GetTextFileContents(const char *fileName);

// Gives the name of the script file loaded most recently. [not used by ch.1] [port: api_saveload.cpp]
const char *ScriptManagerGetCurrentScriptName(void);

// Changes that remembered script file name. [not used by ch.1] [port: api_saveload.cpp]
void ScriptManagerSetCurrentScriptName(const char *name);

// Gives how many frames have run so far. [not used by ch.1] [port: api_thread.cpp]
int GetFrameNumber(void);

// Gives how long the last frame took, in seconds. [Ch.1: 11 calls] [port: api_misc.cpp]
float GetFrameTime(void);

// Gives the average frame time in seconds; the port gives the last frame's, as its frames are steady. [Ch.1: 2 calls] [port: api_misc.cpp]
float GetAverageFrameTime(void);

// Gives the seconds since the game started. [Ch.1: 12 calls] [port: api_misc.cpp]
float GetTotalTime(void);

// Stops every running script and starts the named one afresh at the next frame (how _boot.lua moves on to Legal.lua). [Ch.1: 5 calls] [port: api_misc.cpp]
void LoadScript(const char *scriptName);

// Writes its arguments, joined, to the log. [Ch.1: 48 calls] [port: api_misc.cpp]
void Print(/* any values ... */);

// Switches the tool into play mode; does nothing in the shipped game. [Ch.1: 2 calls] [port: api_misc.cpp]
void GameMode(void);

// Switches the tool into editing mode (from the name). [not used by ch.1] [not ported]
?  EditorMode(/* arguments not studied */);

// Switches the window to full screen (from the name). [not used by ch.1] [not ported]
?  FullScreen(/* arguments not studied */);

// Says whether the window is full screen (from the name). [not used by ch.1] [not ported]
?  IsFullScreen(/* arguments not studied */);

// Ends the game; the port stops at the next frame (the Vita goes back to its home screen). [Ch.1: 2 calls] [port: api_misc.cpp]
void EngineQuit(void);

// Runs an outside program or command (from the name). [not used by ch.1] [not ported]
?  Execute(/* arguments not studied */);

// Runs a piece of Lua text, e.g. a menu button's action "Game_New();". [Ch.1: 7 calls] [port: api_misc.cpp]
// The port runs it as a script thread of its own, so code that waits does not stall the caller.
void DoString(const char *luaCode);

// Sets the list of choices of a script enumeration (from the name). [not used by ch.1] [not ported]
?  ScriptEnumSetValues(/* arguments not studied */);

// Says whether this is the full game rather than a demo; always true. [Ch.1: 8 calls] [port: api_misc.cpp]
bool IsRegistered(void);

// Restarts a performance stopwatch (from the name). [not used by ch.1] [not ported]
?  PerfReset(/* arguments not studied */);

// Reads the performance stopwatch (from the name). [not used by ch.1] [not ported]
?  PerfElapsed(/* arguments not studied */);

// Reads and restarts the performance stopwatch (from the name). [not used by ch.1] [not ported]
?  PerfElapsedAndReset(/* arguments not studied */);

// Gives the language the machine is set to (from the name). [not used by ch.1] [not ported]
?  GetUserSystemLanguage(/* arguments not studied */);

// Opens the console's own Home-button menu (_system.lua, for the Wii). [Ch.1: 1 call] [not ported]
void ActivateSystemHUD(void);

// Says whether that Home-button menu may open now (from the name). [not used by ch.1] [not ported]
?  CanActivateSystemHUD(/* arguments not studied */);

// Sets the picture behind that Home-button menu (from the name). [not used by ch.1] [not ported]
?  SystemHUDSetBGTexture(/* arguments not studied */);

// Stops the console from closing the game while a save is being written (menusaveload.lua). [Ch.1: 3 calls] [not ported]
void SuspendSystemExits(bool suspend);

// Restarts the console (from the name). [not used by ch.1] [not ported]
?  ResetSystemHardware(/* arguments not studied */);

// Gives why the console was restarted (from the name). [not used by ch.1] [not ported]
?  GetResetCode(/* arguments not studied */);

// Stores a flag that survives a console restart (from the name). [not used by ch.1] [not ported]
?  SetResetUserBit(/* arguments not studied */);

// Reads that flag back (from the name). [not used by ch.1] [not ported]
?  GetResetUserBit(/* arguments not studied */);

// Switches to a sub-project of the game data (from the name). [not used by ch.1] [not ported]
?  SetSubProject(/* arguments not studied */);

// Says whether a network error has happened (from the name). [not used by ch.1] [not ported]
?  NetworkErrorOccurred(/* arguments not studied */);

// Gives the text of the last network error (from the name). [not used by ch.1] [not ported]
?  NetworkGetLastErrorText(/* arguments not studied */);

// Clears the network error (from the name). [not used by ch.1] [not ported]
?  NetworkResetErrorStatus(/* arguments not studied */);

// Turns the TV screen-burn protection (dimming) on or off (from the name). [not used by ch.1] [not ported]
?  ScreenBurnInProtectionEnable(/* arguments not studied */);

// Allows or blocks system interruptions such as pop-ups (from the name). [not used by ch.1] [not ported]
?  SystemInterruptionEnable(/* arguments not studied */);

// Sets how long a system interruption waits (from the name). [not used by ch.1] [not ported]
?  SetSystemInterruptionDelayTime(/* arguments not studied */);

// Puts that waiting time back to normal (from the name). [not used by ch.1] [not ported]
?  SetSystemInterruptionDelayTimeToDefault(/* arguments not studied */);

// Turns the Wii remote's on-screen pointer on or off (from the name). [not used by ch.1] [not ported]
?  PointerEnable(/* arguments not studied */);

// Gives the Wii's date and time (from the name). [not used by ch.1] [not ported]
?  GetDateTimeWii(/* arguments not studied */);

// Gives the text of an engine name (a "symbol"), or "Symbol<number>" when the text is unknown. [Ch.1: 7 calls] [port: api_misc.cpp]
const char *SymbolToString(Symbol symbol);

// Adds a command to the in-house tool's agent menu ("MakeCharacter", "MakeUseable" ...). [Ch.1: 7 calls] [not ported]
// Tool-only: _project.lua calls it behind IsToolBuild(), which is false here.
void OutlinerAddAgentScriptCommand(const char *functionName);

// Adds a command to the in-house tool's scene menu ("CreateTriggerCamera" ...). [Ch.1: 6 calls] [not ported]
// Tool-only, as above.
void OutlinerAddSceneScriptCommand(const char *functionName);

// Asks for a script call after each frame's update (from the name). [not used by ch.1] [not ported]
?  SetDoPostUpdateScriptCall(/* arguments not studied */);

// Sets the project's number (from the name). [not used by ch.1] [not ported]
?  ProjectSetID(/* arguments not studied */);

// Updates the usage-statistics settings (from the name). [not used by ch.1] [not ported]
?  UpdateUsagePrefs(/* arguments not studied */);

// Sets the position the walk animation thinks the agent came from (from the name). [not used by ch.1] [not ported]
?  AgentSetWalkAnimatorPrevPos(/* arguments not studied */);

// Returns the controller of the character's idle animation. Called by chapters 3 and 5, not by chapter 1. [port: api_later.cpp]
Controller* AgentGetWalkAnimatorIdleController(Agent* agent);

// Says whether the tool is in editing mode; always false. [Ch.1: 2 calls] [port: api_misc.cpp]
bool IsEditorMode(void);

// Gives the region the machine is in (from the name). [not used by ch.1] [not ported]
?  RegionGetGeo(/* arguments not studied */);

// Gives the machine's locale (from the name). [not used by ch.1] [not ported]
?  RegionGetLocale(/* arguments not studied */);

// Gives how fast the agent's walk animation moves forward, in metres per second (directcontrol.lua walks Guybrush by it). [Ch.1: 1 call] [port: api_walk.cpp]
float AgentGetForwardAnimVelocity(Agent *agent);

// Gives the type of a value: "number", "table" ..., or the engine class for engine objects ("Agent", "Handle<Scene>" ...). [Ch.1: 3 calls] [port: api_misc.cpp]
const char *TypeName(/* any value */);

// Sends waiting task notifications (from the name). [not used by ch.1] [not ported]
?  SendQueuedTaskNotifications(/* arguments not studied */);

// Says whether a value is an engine object (an agent, scene, property set ...) rather than plain Lua data. [Ch.1: 35 calls] [port: api_property.cpp]
bool IsScriptObject(/* any value */);

// Gives the point an agent is looking at (from the name). [not used by ch.1] [not ported]
?  AgentGetLookAtPosition(/* arguments not studied */);

// Converts a screen position in device pixels to the game's logical screen (listboxwidget.lua, with the cursor position). [Ch.1: 4 calls] [not ported]
// The port's stand-in answers nothing (nil).
Vector3 DeviceToViewport(Vector3 devicePos);

// Converts a logical screen position to device pixels (from the name). [not used by ch.1] [not ported]
?  ViewportToDevice(/* arguments not studied */);

// Gives the size of the game's logical screen (x = width, y = height). [Ch.1: 2 calls] [port: api_node.cpp]
Vector3 GetViewportDimensions(void);

// Gives the size of the real screen (x = width, y = height); the port gives the logical screen's. [Ch.1: 4 calls] [port: api_node.cpp]
Vector3 GetDeviceDimensions(void);

// Names a function to run when the game closes (from the name). [not used by ch.1] [not ported]
?  RegisterShutdownCallback(/* arguments not studied */);

// Gives the name of the program file (from the name). [not used by ch.1] [not ported]
?  GetExecutable(/* arguments not studied */);
```

### LuaMath (40 functions)

Maths on 3D vectors (x, y, z) and rotations; chapter 1 ships its own Lua copy of the everyday vector functions (vector.lua), so the engine's versions below are mostly replaced before any script calls them.

```c
// Says where a ray hits an agent (from the name). [not used by ch.1] [not ported]
?  MathRayAgentIntersect(/* arguments not studied */);

// Gives the distance from a point to a line (from the name). [not used by ch.1] [not ported]
?  MathPointLineDistance(/* arguments not studied */);

// Gives where a ray meets a flat plane (from the name). [not used by ch.1] [not ported]
?  MathRayPlaneIntersect(/* arguments not studied */);

// Says whether a ray meets a flat plane (from the name). [not used by ch.1] [not ported]
?  MathDoRayAndPlaneIntersect(/* arguments not studied */);

// Turns a vector about an axis by a number of degrees (directcontrol.lua turns Guybrush's walking direction with it). [Ch.1: 1 call] [port: api_misc.cpp]
Vector3 MathRotateAroundAxis(Vector3 v, Vector3 axis, float degrees);

// Gives a rotation as three angles (from the name). [not used by ch.1] [not ported]
?  MathGetEulars(/* arguments not studied */);

// Makes a rotation value (from the name). [not used by ch.1] [not ported]
// Ch.1's utilities.lua defines its own Lua Quaternion, which replaces this one.
?  Quaternion(/* arguments not studied */);

// Gives a rotation as three angles (from the name). [not used by ch.1] [not ported]
?  QuaternionGetEuler(/* arguments not studied */);

// Gives the forward direction of a rotation (from the name). [not used by ch.1] [not ported]
?  QuaternionGetForward(/* arguments not studied */);

// Blends smoothly between two rotations (from the name). [not used by ch.1] [not ported]
?  QuaternionSlerp(/* arguments not studied */);

// Combines two rotations into one (from the name). [not used by ch.1] [not ported]
?  QuaternionComposite(/* arguments not studied */);

// Makes a vector from three numbers. [Ch.1: 81 calls] [not ported]
// Ch.1's own vector.lua replaces this engine function with a Lua one, so the port needs none.
Vector3 Vector(float x, float y, float z);

// Changes a vector's three numbers (from the name). [not used by ch.1] [not ported]
?  VectorSet(/* arguments not studied */);

// Says whether a vector holds only real numbers (from the name). [not used by ch.1] [not ported]
?  VectorIsFinite(/* arguments not studied */);

// Gives the up/down angle between two directions (from the name). [not used by ch.1] [not ported]
?  VectorGetPitchDelta(/* arguments not studied */);

// Gives the left/right angle between two directions (from the name). [not used by ch.1] [not ported]
?  VectorGetYawDelta(/* arguments not studied */);

// Gives the roll angle between two directions (from the name). [not used by ch.1] [not ported]
?  VectorGetRollDelta(/* arguments not studied */);

// Says whether two vectors are equal (module_ui_element.lua, while dragging with the mouse). [Ch.1: 2 calls] [not ported]
// Not in vector.lua; the port's stand-in answers nothing, which the script takes as "not equal".
bool VectorCompare(Vector3 a, Vector3 b);

// Gives the part of vector a that points along vector b (core_math.lua names it). [Ch.1: named 1 time, never called] [port: api_node.cpp]
Vector3 VectorProject(Vector3 a, Vector3 b);

// Gives a minus b. [Ch.1: 14 calls] [not ported]
// Ch.1's own vector.lua replaces this engine function with a Lua one, so the port needs none.
Vector3 VectorSubtract(Vector3 a, Vector3 b);

// Subtracts one vector from another, changing the first (from the name). [not used by ch.1] [not ported]
?  VectorSubtractInPlace(/* arguments not studied */);

// Gives the cross product: a vector at right angles to both. [Ch.1: 1 call] [not ported]
// Ch.1's own vector.lua replaces this engine function with a Lua one, so the port needs none.
Vector3 VectorCross(Vector3 a, Vector3 b);

// The cross product, stored into the first vector (from the name). [not used by ch.1] [not ported]
?  VectorCrossInPlace(/* arguments not studied */);

// Gives the dot product (how much two directions agree). [Ch.1: 14 calls] [not ported]
// Ch.1's own vector.lua replaces this engine function with a Lua one, so the port needs none.
float VectorDot(Vector3 a, Vector3 b);

// Gives the distance between two points. [Ch.1: 23 calls] [not ported]
// Ch.1's own vector.lua replaces this engine function with a Lua one, so the port needs none.
float VectorDistance(Vector3 a, Vector3 b);

// Gives the squared distance between two points (from the name). [not used by ch.1] [not ported]
?  VectorDistanceSq(/* arguments not studied */);

// Gives a vector's length. [Ch.1: 6 calls] [not ported]
// Ch.1's own vector.lua replaces this engine function with a Lua one, so the port needs none.
float VectorLength(Vector3 v);

// Gives a vector's squared length (from the name). [not used by ch.1] [not ported]
?  VectorLengthSq(/* arguments not studied */);

// Gives a plus b. [Ch.1: 20 calls] [not ported]
// Ch.1's own vector.lua replaces this engine function with a Lua one, so the port needs none.
Vector3 VectorAdd(Vector3 a, Vector3 b);

// Adds b to a, changing a. [Ch.1: 3 calls] [not ported]
// Ch.1's own vector.lua replaces this engine function with a Lua one, so the port needs none.
void VectorAddInPlace(Vector3 a, Vector3 b);

// Limits a vector's numbers to a range (from the name). [not used by ch.1] [not ported]
?  VectorClamp(/* arguments not studied */);

// The same, changing the vector itself (from the name). [not used by ch.1] [not ported]
?  VectorClampInPlace(/* arguments not studied */);

// Gives the vector multiplied by a number. [Ch.1: 24 calls] [not ported]
// Ch.1's own vector.lua replaces this engine function with a Lua one, so the port needs none.
Vector3 VectorScale(Vector3 v, float factor);

// Multiplies the vector by a number, changing it. [Ch.1: 4 calls] [not ported]
// Ch.1's own vector.lua replaces this engine function with a Lua one, so the port needs none.
void VectorScaleInPlace(Vector3 v, float factor);

// Gives the vector pointing the opposite way (from the name). [not used by ch.1] [not ported]
?  VectorNegate(/* arguments not studied */);

// Turns the vector to point the opposite way (from the name). [not used by ch.1] [not ported]
?  VectorNegateInPlace(/* arguments not studied */);

// Gives the vector shortened or stretched to length 1 (a pure direction). [Ch.1: 10 calls] [not ported]
// Ch.1's own vector.lua replaces this engine function with a Lua one, so the port needs none.
Vector3 VectorNormalize(Vector3 v);

// Makes the vector length 1, changing it. [Ch.1: 8 calls] [not ported]
// Ch.1's own vector.lua replaces this engine function with a Lua one, so the port needs none.
void VectorNormalizeInPlace(Vector3 v);

// Gives the vector stretched to a chosen length (from the name). [not used by ch.1] [not ported]
?  VectorSetLength(/* arguments not studied */);

// Stretches the vector to a chosen length, changing it (from the name). [not used by ch.1] [not ported]
?  VectorSetLengthInPlace(/* arguments not studied */);
```

### LuaThread (13 functions)

Script threads: many small Lua tasks that run side by side, each taking turns once per frame.

```c
// Starts a function as a new script thread, passing it the extra arguments; gives the thread (nothing if fn is not a function); the handle a script holds is the thread's number, not its address. [Ch.1: 78 calls] [port: api_thread.cpp]
Thread *ThreadStart(LuaFunction fn, /*optional*/ ... args);

// Gives how many script threads are alive. [not used by ch.1] [port: api_thread.cpp]
int GetNumExecutingThreads(void);

// Gives the thread that is running now. [not used by ch.1] [port: api_thread.cpp]
Thread *GetCurrentThread(void);

// Pauses the calling thread until the next frame. [Ch.1: 74 calls] [port: api_thread.cpp]
void Yield(void);

// Pauses the calling thread for a number of seconds. [Ch.1: 31 calls] [port: api_thread.cpp]
void Sleep(float seconds);

// Puts a thread to sleep (from the name). [not used by ch.1] [not ported]
?  ThreadSleep(/* arguments not studied */);

// Wakes a sleeping thread (from the name). [not used by ch.1] [not ported]
?  ThreadWake(/* arguments not studied */);

// Puts every thread to sleep (from the name). [not used by ch.1] [not ported]
?  ThreadSleepAll(/* arguments not studied */);

// Wakes every sleeping thread at once. [Ch.1: 1 call] [port: api_thread.cpp]
void ThreadWakeAll(void);

// Stops a thread for good. [Ch.1: 58 calls] [port: api_thread.cpp]
void ThreadKill(Thread *thread, /*optional*/ bool cleanUpNow);

// Says whether any of the given threads is still alive (running or sleeping). [Ch.1: 23 calls] [port: api_thread.cpp]
bool ThreadIsRunning(Thread *thread, /*optional*/ ... moreThreads);

// Says whether a thread is asleep (from the name). [not used by ch.1] [not ported]
?  ThreadIsSleeping(/* arguments not studied */);

// Allows or forbids a thread to be put to sleep (from the name). [not used by ch.1] [not ported]
?  ThreadAllowSleep(/* arguments not studied */);
```

### LuaString (4 functions)

Small helpers for file paths and engine names (symbols); none are used by chapter 1.

```c
// Gives the folder part of a file path (from the name). [not used by ch.1] [not ported]
?  StringPath(/* arguments not studied */);

// Gives the file-name part of a file path (from the name). [not used by ch.1] [not ported]
?  StringFilename(/* arguments not studied */);

// Compares an engine name with a text (from the name). [not used by ch.1] [not ported]
?  SymbolStringCompare(/* arguments not studied */);

// Compares two engine names (from the name). [not used by ch.1] [not ported]
?  SymbolCompare(/* arguments not studied */);
```

### LuaDebug (5 functions)

Developer debugging aids; none are used by chapter 1.

```c
// Prints a trace message for debugging (from the name). [not used by ch.1] [not ported]
?  Trace(/* arguments not studied */);

// Stops in the programmers' debugger (from the name). [not used by ch.1] [not ported]
?  BreakIntoDebugger(/* arguments not studied */);

// Checks the memory heap for damage (from the name). [not used by ch.1] [not ported]
?  ValidateMemory(/* arguments not studied */);

// Follows an engine object for debugging (from the name). [not used by ch.1] [not ported]
?  TrackT3Object(/* arguments not studied */);

// Turns the on-screen statistics off (from the name). [not used by ch.1] [not ported]
?  DisableStats(/* arguments not studied */);
```

### LuaEngine (3 functions)

Hooks into the engine's own bookkeeping.

```c
// Names a function the engine calls for every new agent as it is set up. [Ch.1: 2 calls] [port: api_agent.cpp]
void EngineAddOnAgentSetupCallback(LuaFunction fn);

// Gives how many frames have run so far (the same as GetFrameNumber). [not used by ch.1] [port: api_thread.cpp]
int EngineGetFrameNumber(void);

// Throws cached files out of memory (menumain.lua, on the main menu). [Ch.1: 1 call] [not ported]
// The port manages its own memory; nothing is needed.
void EngineFlushCache(void);
```

### LuaDictionary (3 functions)

A word list for matching typed text, from Telltale's other games; unused here.

```c
// Loads a word list (from the name). [not used by ch.1] [not ported]
?  DictionaryLoad(/* arguments not studied */);

// Says whether a word is in the list (from the name). [not used by ch.1] [not ported]
?  DictionaryMatch(/* arguments not studied */);

// Says whether part of a text is in the list (from the name). [not used by ch.1] [not ported]
?  DictionaryMatchSubString(/* arguments not studied */);
```

### LuaFile (18 functions)

File names and the folders the game reads and writes (save games, the user's property files).

```c
// Gives the full path of a file, for opening it directly (help.lua and the tool-only tools.lua). [Ch.1: 3 calls] [not ported]
// The port's stand-in answers nothing (nil).
const char *FileCompleteName(const char *fileName);

// Starts a search for files matching a mask such as "*.save" and gives the first (nil when none). [Ch.1: 3 calls] [port: api_saveload.cpp]
// The port searches only the save folder (folder "").
const char *FileFindFirst(const char *mask, const char *folder);

// Gives the next file of that search (nil at the end). [Ch.1: 3 calls] [port: api_saveload.cpp]
const char *FileFindNext(const char *mask);

// Says whether a game file or a file of the save folder exists. [Ch.1: 30 calls] [port: api_misc.cpp]
// Port choice: it says the iPad store front-end (cms_ui_main.lua) is missing, so the game boots the way the other versions do.
bool FileExists(const char *fileName);

// Deletes a file of the save folder (an old save game). [Ch.1: 7 calls] [port: api_saveload.cpp]
bool FileDelete(const char *fileName);

// Says whether the last file error was a damaged save game (from the name). [not used by ch.1] [not ported]
?  FileIsLastErrorCorruptSaveFile(/* arguments not studied */);

// Clears that error (from the name). [not used by ch.1] [not ported]
?  FileClearLastErrorCorruptSaveFile(/* arguments not studied */);

// Gives the folder for the player's own property files; "" in the port (the save folder). [Ch.1: 18 calls] [port: api_misc.cpp]
const char *FileGetHomeDirectory(void);

// Gives the game data's folder (the tool-only tools.lua). [Ch.1: 1 call] [not ported]
const char *FileGetProjectDirectory(void);

// Gives the save-game folder; "" in the port, meaning the platform's save folder. [Ch.1: 2 calls] [port: api_saveload.cpp]
const char *FileGetUserDirectory(void);

// Gives the current working folder (from the name). [not used by ch.1] [not ported]
?  FileGetWorkingDirectory(/* arguments not studied */);

// Gives the file name without its folders. [not used by ch.1] [port: api_misc.cpp]
const char *FileGetFileName(const char *path);

// Gives the name with its ending changed, e.g. to ".dlg" ("Extention" is Telltale's spelling). [Ch.1: 5 calls] [port: api_misc.cpp]
const char *FileSetExtention(const char *fileName, const char *extension);

// Gives the name without its ending. [Ch.1: 3 calls] [port: api_misc.cpp]
const char *FileStripExtention(const char *fileName);

// Copies a file (the tool-only tools.lua). [Ch.1: 1 call] [not ported]
void FileCopy(const char *from, const char *to);

// Makes a file writable before saving it; does nothing in the port. [Ch.1: 8 calls] [port: api_saveload.cpp]
void FileMakeWriteable(const char *fileName);

// Makes a file read-only after saving it; does nothing in the port. [Ch.1: 8 calls] [port: api_saveload.cpp]
void FileMakeReadOnly(const char *fileName);

// Changes the current working folder (from the name). [not used by ch.1] [not ported]
?  FileSetCWD(/* arguments not studied */);
```

### LuaSaveLoad (15 functions)

Saving and loading the game.

```c
// Gets ready before a save is written (from the name). [not used by ch.1] [not ported]
?  SaveLoadPreSave(/* arguments not studied */);

// Tidies up after a save is written (from the name). [not used by ch.1] [not ported]
?  SaveLoadPostSave(/* arguments not studied */);

// Deletes the player's files (from the name). [not used by ch.1] [not ported]
?  SaveLoadRemoveUserFiles(/* arguments not studied */);

// Says whether there is room for a save (from the name). [not used by ch.1] [not ported]
?  SaveLoadHasAvailableSpace(/* arguments not studied */);

// Makes the console's save-data banner picture (from the name). [not used by ch.1] [not ported]
?  SaveLoadCreateBanner(/* arguments not studied */);

// Saves the game under that name (with the ending ".save"); gives the file written, or nil. [Ch.1: 3 calls] [port: api_saveload.cpp]
const char *SaveGame(const char *name, /*optional*/ bool flag);

// Saves only what changed since the last save (from the name). [not used by ch.1] [not ported]
?  SaveGameIncremental(/* arguments not studied */);

// Loads a save game; it happens at the next frame. [Ch.1: 3 calls] [port: api_saveload.cpp]
void LoadGame(const char *name);

// Starts over: throws away the game state and runs the named script (or loads a save game) at the next frame. [Ch.1: 5 calls] [port: api_saveload.cpp]
void NewGame(const char *name);

// Keeps a screenshot for the next save game (from the name). [not used by ch.1] [not ported]
?  CacheSaveGameImage(/* arguments not studied */);

// Gives a save game's screenshot (from the name). [not used by ch.1] [not ported]
?  GetSaveGameImage(/* arguments not studied */);

// Clears the properties kept only while the game runs (from the name). [not used by ch.1] [not ported]
?  SaveLoadClearRuntimeProperties(/* arguments not studied */);

// Gives those run-time properties (from the name). [not used by ch.1] [not ported]
?  SaveLoadGetRuntimeProperties(/* arguments not studied */);

// Sets the name shown for a save (from the name). [not used by ch.1] [not ported]
?  SaveLoadSetSaveDisplayName(/* arguments not studied */);

// Gives the "saving, do not switch off" message (from the name). [not used by ch.1] [not ported]
?  SaveLoadGetSystemWriteOpUnderwayMessage(/* arguments not studied */);
```

### LuaResource (19 functions)

Loading, creating and saving the game's files ("resources"), above all property sets.

```c
// Makes a new, empty property set with that file name (the player's own settings files). [Ch.1: 15 calls] [port: api_property.cpp]
PropertySet *Create(const char *path);

// Says whether a resource exists (from the name). [not used by ch.1] [not ported]
?  ResourceExists(/* arguments not studied */);

// Loads a game file and gives it (a property set for ".prop" files); nil if there is none. [Ch.1: 41 calls] [port: api_property.cpp]
Resource *Load(const char *fileName);

// Loads a file early so it is ready later (prologue.lua, textures and shaders). [Ch.1: 15 calls] [port: api_property.cpp]
// The port treats it as Load: files are read when first used.
void PreLoad(const char *fileName);

// Drops every loaded resource (from the name). [not used by ch.1] [not ported]
?  UnloadAll(/* arguments not studied */);

// Drops one loaded resource (from the name). [not used by ch.1] [not ported]
?  Unload(/* arguments not studied */);

// Keeps a resource from ever being dropped (from the name). [not used by ch.1] [not ported]
?  ResourceSetNonPurgable(/* arguments not studied */);

// Throws away unsaved changes to a property set and reads it again from its file (assets.lua, listboxwidget.lua ...). [Ch.1: 5 calls] [not ported]
// The port's stand-in answers nothing (nil).
void Revert(PropertySet *props);

// Writes a property set to its file. [Ch.1: 82 calls] [port: api_property.cpp]
// The port writes only the preferences; other sets stay in memory for the run.
bool Save(PropertySet *props);

// Writes the preferences to disk. [Ch.1: 2 calls] [not ported]
// Only the iPad's store front-end (cms_ui_main.lua) calls it, and the port skips that front-end.
void SavePrefs(void);

// Sets Lua code to run over and over while files load, e.g. "System_Loading()" for the loading screen; "" ends it. [Ch.1: 2 calls] [port: api_misc.cpp]
void ResourceSetLoadingCall(const char *luaCode);

// Gives that loading code (from the name). [not used by ch.1] [not ported]
?  ResourceGetLoadingCall(/* arguments not studied */);

// Deletes a resource's file (from the name). [not used by ch.1] [not ported]
?  ResourceDelete(/* arguments not studied */);

// Gives the file name of a loaded resource. [Ch.1: 6 calls] [port: api_misc.cpp]
const char *ResourceGetName(Resource *resource);

// Writes the list of loaded resources (from the name). [not used by ch.1] [not ported]
?  ResourceSaveManifest(/* arguments not studied */);

// Reads such a list back and loads it (from the name). [not used by ch.1] [not ported]
?  ResourceLoadManifest(/* arguments not studied */);

// Drops resources nothing uses (from the name). [not used by ch.1] [not ported]
?  ResourcePurge(/* arguments not studied */);

// Drops engine objects nothing refers to (from the name). [not used by ch.1] [not ported]
?  ResourcePurgeUnreferencedObjects(/* arguments not studied */);

// Drops resources until memory use is under a limit (from the name). [not used by ch.1] [not ported]
?  ResourcePurgeToCeiling(/* arguments not studied */);
```

### LuaInstall (6 functions)

Questions about the PC installation (folders, language, manual); not used by chapter 1.

```c
// Gives the installation folder (from the name). [not used by ch.1] [not ported]
?  InstallGetPath(/* arguments not studied */);

// Gives the language chosen at installation (from the name). [not used by ch.1] [not ported]
?  InstallGetLanguage(/* arguments not studied */);

// Gives the manual's file (from the name). [not used by ch.1] [not ported]
?  InstallGetManual(/* arguments not studied */);

// Gives the read-me file (from the name). [not used by ch.1] [not ported]
?  InstallGetReadme(/* arguments not studied */);

// Gives the registration details (from the name). [not used by ch.1] [not ported]
?  InstallGetRegistration(/* arguments not studied */);

// Gives the uninstaller program (from the name). [not used by ch.1] [not ported]
?  InstallGetUninstaller(/* arguments not studied */);
```

### LuaSyncFs (2 functions)

A synchronised file system for one console platform; not used by chapter 1.

```c
// Re-reads the synchronised file system (from the name). [not used by ch.1] [not ported]
?  SyncFsRefresh(/* arguments not studied */);

// Erases the synchronised file system (from the name). [not used by ch.1] [not ported]
?  SyncFsErase(/* arguments not studied */);
```

### LuaHttp (2 functions)

Fetching a web page and reading JSON, for the iPad's online episode store.

```c
// Fetches a web page and waits for it; the port is offline and answers nil. [Ch.1: 1 call] [port: api_misc.cpp]
// Only the iPad's store front-end (cms_ui_main.lua) calls it, and the port skips that front-end.
const char *HttpGetAndWait(const char *url, float timeoutSeconds);

// Turns JSON text into a Lua table; the port answers nil. [Ch.1: 1 call] [port: api_misc.cpp]
// Only the iPad's store front-end (cms_ui_main.lua) calls it, and the port skips that front-end.
LuaTable HttpParseJson(const char *json);
```

### LuaSQL (4 functions)

A connection to Telltale's in-house database, for the development tools only.

```c
// Connects to the database (from the name). [not used by ch.1] [not ported]
?  SQLConnect(/* arguments not studied */);

// Disconnects from the database (from the name). [not used by ch.1] [not ported]
?  SQLDisconnect(/* arguments not studied */);

// Tells the database which project this is. [Ch.1: 1 call] [not ported]
// Tool-only: _project.lua calls it behind IsToolBuild(), which is false here.
void SQLSetProjectName(const char *projectName);

// Tells the database which language is used (from the name). [not used by ch.1] [not ported]
?  SQLSetLanguage(/* arguments not studied */);
```

### LuaMail (22 functions)

Writing and reading e-mail from inside the game, from another Telltale project; not used by chapter 1.

```c
// Starts the mail system (from the name). [not used by ch.1] [not ported]
?  MailInit(/* arguments not studied */);

// Opens a mail session (from the name). [not used by ch.1] [not ported]
?  MailBeginSession(/* arguments not studied */);

// Closes the mail session (from the name). [not used by ch.1] [not ported]
?  MailEndSession(/* arguments not studied */);

// Lists the address book's contacts (from the name). [not used by ch.1] [not ported]
?  MailGetAllContactIDs(/* arguments not studied */);

// Gives a contact's name (from the name). [not used by ch.1] [not ported]
?  MailGetContactName(/* arguments not studied */);

// Gives a contact's details (from the name). [not used by ch.1] [not ported]
?  MailGetContactProps(/* arguments not studied */);

// Gives a contact's address kind (from the name). [not used by ch.1] [not ported]
?  MailGetContactAddressType(/* arguments not studied */);

// Starts a new e-mail (from the name). [not used by ch.1] [not ported]
?  MailCreateEmail(/* arguments not studied */);

// Sets an e-mail's subject (from the name). [not used by ch.1] [not ported]
?  MailSetEmailSubject(/* arguments not studied */);

// Sets an e-mail's text (from the name). [not used by ch.1] [not ported]
?  MailSetEmailText(/* arguments not studied */);

// Adds a recipient (from the name). [not used by ch.1] [not ported]
?  MailAddEmailRecipient(/* arguments not studied */);

// Attaches a file (from the name). [not used by ch.1] [not ported]
?  MailAddEmailFileAttachment(/* arguments not studied */);

// Says whether mail can be sent now (from the name). [not used by ch.1] [not ported]
?  MailCanBeSent(/* arguments not studied */);

// Sends the e-mails written (from the name). [not used by ch.1] [not ported]
?  MailSendAllEmails(/* arguments not studied */);

// Checks the mailbox for new mail (from the name). [not used by ch.1] [not ported]
?  MailCheckMailboxEmail(/* arguments not studied */);

// Gives how many e-mails are in the mailbox (from the name). [not used by ch.1] [not ported]
?  MailGetNumMailboxEmails(/* arguments not studied */);

// Lists the mailbox's e-mails (from the name). [not used by ch.1] [not ported]
?  MailGetMailboxEmailIDs(/* arguments not studied */);

// Gives a received e-mail's subject (from the name). [not used by ch.1] [not ported]
?  MailGetMailboxEmailSubject(/* arguments not studied */);

// Gives a received e-mail's text (from the name). [not used by ch.1] [not ported]
?  MailGetMailboxEmailText(/* arguments not studied */);

// Gives how many files a received e-mail carries (from the name). [not used by ch.1] [not ported]
?  MailGetMailboxEmailNumAttachments(/* arguments not studied */);

// Saves a received attachment to a file (from the name). [not used by ch.1] [not ported]
?  MailSaveMailboxEmailAttachmentAs(/* arguments not studied */);

// Deletes a received e-mail (from the name). [not used by ch.1] [not ported]
?  MailDeleteMailboxEmail(/* arguments not studied */);
```

### LuaXbox (41 functions)

Xbox 360 services (sign-in, storage devices, achievements, friends); almost all unused here.

```c
// Tells the Xbox that play has started (from the name). [not used by ch.1] [not ported]
?  StartPlayingGame(/* arguments not studied */);

// Tells the Xbox that play has stopped (from the name). [not used by ch.1] [not ported]
?  StopPlayingGame(/* arguments not studied */);

// Sets the messages shown while loading (from the name). [not used by ch.1] [not ported]
?  SetMessagesWhileLoading(/* arguments not studied */);

// Says whether a storage device is chosen (from the name). [not used by ch.1] [not ported]
?  IsStorageSelected(/* arguments not studied */);

// Says whether a player is signed in (from the name). [not used by ch.1] [not ported]
?  IsUserSignedIn(/* arguments not studied */);

// Says whether the player is online (from the name). [not used by ch.1] [not ported]
?  IsUserOnline(/* arguments not studied */);

// Gives the network connection's state (from the name). [not used by ch.1] [not ported]
?  GetConnectionStatus(/* arguments not studied */);

// Sets the save content's name (from the name). [not used by ch.1] [not ported]
?  SetContentName(/* arguments not studied */);

// Sets the save content's size (from the name). [not used by ch.1] [not ported]
?  SetContentSize(/* arguments not studied */);

// Gives the player's Xbox account number (from the name). [not used by ch.1] [not ported]
?  GetCurrentUserXUID(/* arguments not studied */);

// Handles a storage device pulled out (from the name). [not used by ch.1] [not ported]
?  StorageDeviceErrorOnRemoval(/* arguments not studied */);

// Says whether the save is damaged (from the name). [not used by ch.1] [not ported]
?  IsSaveGameCorrupt(/* arguments not studied */);

// Says whether the Xbox's own menu is open (from the name). [not used by ch.1] [not ported]
?  IsSystemUIShowing(/* arguments not studied */);

// Says whether the settings have been loaded (from the name). [not used by ch.1] [not ported]
?  GetPrefsLoaded(/* arguments not studied */);

// Opens the storage device chooser (from the name). [not used by ch.1] [not ported]
?  ShowStorageDeviceSelectionUI(/* arguments not studied */);

// Opens the achievements screen (from the name). [not used by ch.1] [not ported]
?  ShowAchievementsUI(/* arguments not studied */);

// Opens the online shop (from the name). [not used by ch.1] [not ported]
?  ShowMarketplaceUI(/* arguments not studied */);

// Opens a player's profile card (from the name). [not used by ch.1] [not ported]
?  ShowGamerCardUI(/* arguments not studied */);

// Opens the sign-in screen (from the name). [not used by ch.1] [not ported]
?  ShowSignInUI(/* arguments not studied */);

// Says whether the game was restarted from the shop (from the name). [not used by ch.1] [not ported]
?  GameRelaunched(/* arguments not studied */);

// Sets the "now playing" text friends see (from the name). [not used by ch.1] [not ported]
?  SetRichPresenceGameState(/* arguments not studied */);

// Sets where Xbox pop-ups appear (from the name). [not used by ch.1] [not ported]
?  SetNotifyPositionUI(/* arguments not studied */);

// Awards an achievement (from the name). [not used by ch.1] [not ported]
?  WriteAchievement(/* arguments not studied */);

// Awards a gamer picture (from the name). [not used by ch.1] [not ported]
?  WriteGamerPicture(/* arguments not studied */);

// Turns the controller's stick on or off (from the name). [not used by ch.1] [not ported]
?  InputEnableJoystick(/* arguments not studied */);

// Says whether controller-stick play is switched on (core_platform.lua). [Ch.1: 1 call] [not ported]
// The port's stand-in answers nothing (nil). The script reads that as "off".
bool InputIsJoystickEnabled(void);

// Sets how far the stick must move before it counts (from the name). [not used by ch.1] [not ported]
?  InputSetJoystickDeadzone(/* arguments not studied */);

// Sets where the stick-driven cursor may go (from the name). [not used by ch.1] [not ported]
?  InputSetCursorLimits(/* arguments not studied */);

// Fetches the statistics and waits (from the name). [not used by ch.1] [not ported]
?  UpdateStatsAndWait(/* arguments not studied */);

// Gives the statistics (from the name). [not used by ch.1] [not ported]
?  GetStats(/* arguments not studied */);

// Gives the statistics' descriptions (from the name). [not used by ch.1] [not ported]
?  GetStatsMeta(/* arguments not studied */);

// Changes one statistic (from the name). [not used by ch.1] [not ported]
?  UpdateStatInt64(/* arguments not studied */);

// Fetches the achievements and waits (from the name). [not used by ch.1] [not ported]
?  UpdateAchievementsAndWait(/* arguments not studied */);

// Gives the achievements (from the name). [not used by ch.1] [not ported]
?  GetAchievements(/* arguments not studied */);

// Fetches the player's profile and waits (from the name). [not used by ch.1] [not ported]
?  UpdateProfileAndWait(/* arguments not studied */);

// Gives the player's profile (from the name). [not used by ch.1] [not ported]
?  GetProfile(/* arguments not studied */);

// Fetches the friends list and waits (from the name). [not used by ch.1] [not ported]
?  UpdateFriendsAndWait(/* arguments not studied */);

// Gives the friends list (from the name). [not used by ch.1] [not ported]
?  GetFriends(/* arguments not studied */);

// Shows an Xbox system message (from the name). [not used by ch.1] [not ported]
?  ShowSystemMessageUI(/* arguments not studied */);

// Says whether the game runs as a demo (from the name). [not used by ch.1] [not ported]
?  GetDemoMode(/* arguments not studied */);

// Gives the demo's time limit (from the name). [not used by ch.1] [not ported]
?  GetDemoTimeout(/* arguments not studied */);
```

### LuaPlatform (22 functions)

Store-platform services (achievements, links, the iPad's rating prompt and episode notifications).

```c
// Stores a value for the store platform (from the name). [not used by ch.1] [not ported]
?  PlatformGlobalData_Set(/* arguments not studied */);

// Starts the store platform's services (from the name). [not used by ch.1] [not ported]
?  StartExternalPlatforms(/* arguments not studied */);

// Wipes statistics and achievements (from the name). [not used by ch.1] [not ported]
?  PlatformResetStatsAndAchievements(/* arguments not studied */);

// Reads a value stored for the store platform (from the name). [not used by ch.1] [not ported]
?  PlatformGlobalData_Get(/* arguments not studied */);

// Sets which player is signed in (from the name). [not used by ch.1] [not ported]
?  PlatformSetUserContext(/* arguments not studied */);

// Awards an achievement (from the name). [not used by ch.1] [not ported]
?  PlatformUnlockAchievement(/* arguments not studied */);

// Sets a statistic (from the name). [not used by ch.1] [not ported]
?  PlatformSetStat(/* arguments not studied */);

// Gives the achievements (from the name). [not used by ch.1] [not ported]
?  PlatformGetAchievements(/* arguments not studied */);

// Opens the achievements screen (from the name). [not used by ch.1] [not ported]
?  PlatformOpenAchievementUI(/* arguments not studied */);

// The same, under a misspelt name (from the name). [not used by ch.1] [not ported]
?  PlatformOpenAchivementUI(/* arguments not studied */);

// Opens the online store (from the name). [not used by ch.1] [not ported]
?  PlatformOpenStore(/* arguments not studied */);

// Says whether the game data comes from packed archive files (modules.lua). [Ch.1: 1 call] [not ported]
// The port's stand-in answers nothing (nil).
bool IsRunningFromPack(void);

// Asks the player to sign in (from the name). [not used by ch.1] [not ported]
?  PlatformRequestSignIn(/* arguments not studied */);

// Says whether there is room for the player's data (from the name). [not used by ch.1] [not ported]
?  PlatformIsUserSpaceAvailable(/* arguments not studied */);

// Gives the trial version's time limit (from the name). [not used by ch.1] [not ported]
?  PlatformGetTrialTimeout(/* arguments not studied */);

// Opens a web link or another app. [Ch.1: 4 calls] [not ported]
// Only the iPad's store front-end (cms_ui_main.lua) calls it, and the port skips that front-end.
void PlatformOpenURL(const char *url);

// Says whether a link can be opened (the store checks which episodes are installed). [Ch.1: 5 calls] [not ported]
// Only the iPad's store front-end (cms_ui_main.lua) calls it, and the port skips that front-end.
bool PlatformCanOpenURL(const char *url);

// Gives the link the app was opened with; "" in the port. [Ch.1: 1 call] [port: api_misc.cpp]
const char *PlatformGetLaunchURL(void);

// Sets the five texts of the iPad's "please rate this app" prompt. [Ch.1: 1 call] [not ported]
// Only the iPad's store front-end (cms_ui_main.lua) calls it, and the port skips that front-end.
void PlatformRatingSetStrings(const char *t1, const char *t2, const char *t3, const char *t4, const char *t5);

// Sets when that rating prompt may appear. [Ch.1: 1 call] [not ported]
// Only the iPad's store front-end (cms_ui_main.lua) calls it, and the port skips that front-end.
void PlatformRatingSetParameters(/* four settings, not studied */);

// Counts an event toward showing the rating prompt (menusaveload.lua, on the iPad only). [Ch.1: 1 call] [not ported]
void PlatformRatingEventNotify(void);

// Schedules an iPad notification for when a later episode comes out. [Ch.1: 5 calls] [not ported]
// Only the iPad's store front-end (cms_ui_main.lua) calls it, and the port skips that front-end.
void PlatformUpdateNotification(const char *episodeId, /* release date and text: 5 more values */);
```

## 13.4 Drawing, text, cursor, input and walking

### LuaRender (29 functions)

Switches for the renderer as a whole: quality levels, screen size and shape, and the hotspot highlight.

```c
// Draws a frame right away (from the name). [not used by ch.1] [not ported]
?  Render(/* arguments not studied */);

// Resets the renderer (from the name). [not used by ch.1] [not ported]
?  RenderReset(/* arguments not studied */);

// Sets the picture shown while the game restarts (from the name). [not used by ch.1] [not ported]
?  RenderSetRebootTexture(/* arguments not studied */);

// Shows a picture over the whole screen at once (the loading picture at start-up). [Ch.1: 1 call] [port: api_misc.cpp]
void RenderFullscreenTexture(const char* texture, bool show);

// Turns drawing on or off (from the name). [not used by ch.1] [not ported]
?  RenderEnable(/* arguments not studied */);

// Holds back drawing for a few frames, so a scene that is still being set up is not seen half-built. [Ch.1: 10 calls] [port: api_misc.cpp]
// The port does nothing here (it accepts the call and returns).
void RenderDelay(int frames);

// Tells whether the game is currently drawing (from the name). [not used by ch.1] [not ported]
?  RenderIsRendering(/* arguments not studied */);

// Builds the pre-baked lighting pictures of a scene (from the name). [not used by ch.1] [not ported]
?  RenderLightmaps(/* arguments not studied */);

// Reads a graphics quality setting (from the name). [not used by ch.1] [not ported]
?  RenderGetQualityLevel(/* arguments not studied */);

// Changes a graphics quality setting (from the name). [not used by ch.1] [not ported]
?  RenderSetQualityLevel(/* arguments not studied */);

// Saves a screenshot (from the name). [not used by ch.1] [not ported]
?  ScreenShot(/* arguments not studied */);

// Changes the window's resolution (PC settings menu and setup). [Ch.1: 2 calls] [not ported]
void RenderSetScreenSize(int width, int height);

// Checks whether a screen resolution can be used (from the name). [not used by ch.1] [not ported]
?  TestResolution(/* arguments not studied */);

// Lists the screen resolutions the display offers (PC settings menu). [Ch.1: 1 call] [port: api_misc.cpp]
// The port has no list of modes yet and returns an empty table.
LuaTable RenderGetDisplayResolutions(void);

// Lists the graphics quality levels (PC settings menu, and the first start before a level is saved). [Ch.1: 3 calls] [port: api_misc.cpp]
// The port returns an empty table.
LuaTable RenderGetQualityLevels(void);

// Reads which graphics quality level is in use (from the name). [not used by ch.1] [not ported]
?  RenderGetCurQualityLevel(/* arguments not studied */);

// Makes the renderer judge how far a light reaches by the light's own radius. [Ch.1: 1 call] [not ported]
void RenderUseLightsRadiusForDistances(bool on);

// Picks the graphics quality level. [Ch.1: 5 calls] [not ported]
void RenderSetCurQualityLevel(int level);

// Makes a PC build draw the way the iPhone version does (for testing) (from the name). [not used by ch.1] [not ported]
?  RenderSetIphoneEmulation(/* arguments not studied */);

// Undoes shader emulation settings (from the name). [not used by ch.1] [not ported]
?  ResetShaderEmulation(/* arguments not studied */);

// Marks an object to stay bright while the hotspot highlight darkens the rest of the picture. [Ch.1: 2 calls] [port: api_misc.cpp]
void RenderSetAgentSelectableAE(Agent* agent, bool selectable);

// Sets how dark the picture goes around clickable objects while the hotspot key is held (F4 on PC, L on the Vita). [Ch.1: 3 calls] [port: api_misc.cpp]
void RenderSetSelectDimAmountAE(float amount);

// Switches the picture to widescreen 16:9 inside the screen, with black bars (true) or back to 4:3 (false). [Ch.1: 1 call] [port: api_misc.cpp]
// The PC scripts call it with true: the picture becomes 1024 x 576 between black bars.
void RenderForce_16_by_9_AspectRatio(bool on /*optional, default true*/);

// Reads the current screen resolution (from the name). [not used by ch.1] [not ported]
?  RenderGetScreenResolution(/* arguments not studied */);

// Reads the picture's width-to-height ratio. [Ch.1: 4 calls] [not ported]
float RenderGetAspectRatio(void);

// Sets the picture's width-to-height ratio (the scripts pass 4:3). [Ch.1: 2 calls] [not ported]
void RenderSetAspectRatio(float ratio);

// Sets the quality of the cartoon outline effect (from the name). [not used by ch.1] [not ported]
?  RenderSetFXToonRenderingQuality(/* arguments not studied */);

// Sets the quality of shadows (from the name). [not used by ch.1] [not ported]
?  RenderSetFXShadowsRenderingQuality(/* arguments not studied */);

// Turns the after-effects (full-screen effects drawn last) on or off (from the name). [not used by ch.1] [not ported]
?  RenderAfterEffectsOnOff(/* arguments not studied */);
```

### LuaShader (23 functions)

Change how an object's surfaces are drawn: swap its textures, move them, or put it in a light group.

```c
// Adds a light to a light group (from the name). [not used by ch.1] [not ported]
?  LightAddGroup(/* arguments not studied */);

// Removes a light from a light group (from the name). [not used by ch.1] [not ported]
?  LightRemoveGroup(/* arguments not studied */);

// Puts an object into a named light group, so it is lit only by that group's lights. [Ch.1: 2 calls] [port: api_extra.cpp]
void ShaderSetLightGroup(Agent* agent, const char* lightGroup);

// Scrolls an object's texture sideways (from the name). [not used by ch.1] [not ported]
?  ShaderSetMoveU(/* arguments not studied */);

// Scrolls an object's texture up or down (from the name). [not used by ch.1] [not ported]
?  ShaderSetMoveV(/* arguments not studied */);

// Stretches an object's texture sideways (from the name). [not used by ch.1] [not ported]
?  ShaderSetScaleU(/* arguments not studied */);

// Stretches an object's texture up or down (from the name). [not used by ch.1] [not ported]
?  ShaderSetScaleV(/* arguments not studied */);

// Turns an object's texture (from the name). [not used by ch.1] [not ported]
?  ShaderSetRotate(/* arguments not studied */);

// Hides, or shows again, the parts of a model that use one texture. Called by chapters 4 and 5, not by chapter 1. [port: api_later.cpp]
void ShaderHideTexture(Agent* agent, const char* texture, bool hide);

// Swaps one texture of an object for another (from the name). [not used by ch.1] [not ported]
?  ShaderSwapTexture(/* arguments not studied */);

// Makes an object draw a different picture wherever it used a given texture. [Ch.1: 13 calls] [port: api_node.cpp]
// Texture names may leave out the ".d3dtx" ending; the agent may be given by name.
void ShaderOverrideTexture(Agent* agent, const char* texture, const char* newTexture);

// Replaces an object's pre-baked lighting pictures (from the name). [not used by ch.1] [not ported]
?  ShaderOverrideLightMapTextures(/* arguments not studied */);

// Replaces the pre-baked lighting pictures of a whole scene (from the name). [not used by ch.1] [not ported]
?  ShaderOverrideLightMapTexturesInScene(/* arguments not studied */);

// Replaces one pre-baked lighting picture (from the name). [not used by ch.1] [not ported]
?  ShaderOverrideLightMapTexture(/* arguments not studied */);

// Sets an object's see-through buffer (from the name). [not used by ch.1] [not ported]
?  ShaderSetAlphaBuffer(/* arguments not studied */);

// Reads the average see-through value of a buffer (from the name). [not used by ch.1] [not ported]
?  ShaderGetAverageAlphaBuffer(/* arguments not studied */);

// Changes the values of a see-through buffer (from the name). [not used by ch.1] [not ported]
?  ShaderAdjustAlphaBuffer(/* arguments not studied */);

// Sets the size an object is drawn at (from the name). [not used by ch.1] [not ported]
?  ShaderSetRenderScale(/* arguments not studied */);

// Sets the colour of an object's cartoon outline (from the name). [not used by ch.1] [not ported]
?  ShaderSetToonOutlineColor(/* arguments not studied */);

// Changes the colour of every cartoon outline at once (from the name). [not used by ch.1] [not ported]
?  ShaderOverrideAllToonOutlineColors(/* arguments not studied */);

// Puts back the outline colours saved by the call above (from the name). [not used by ch.1] [not ported]
?  ShaderRestoreAllToonOutlineColorsFromTable(/* arguments not studied */);

// Makes every part of an object draw one picture (the inventory uses it for its icons). [Ch.1: 8 calls] [port: api_node.cpp]
// Returns the old texture names so they can be restored; the port returns an empty table.
LuaTable ShaderOverrideAllTextures(Agent* agent, const char* newTexture);

// Puts back the textures saved by ShaderOverrideAllTextures (from the name). [not used by ch.1] [not ported]
?  ShaderRestoreAllTexturesFromTable(/* arguments not studied */);
```

### LuaTexture (12 functions)

Work with single pictures (textures) and in-game photos; chapter 1 uses none of them.

```c
// Tells whether a photo slot holds a photo (from the name). [not used by ch.1] [not ported]
?  Photo_IsSlotUsed(/* arguments not studied */);

// Takes an in-game photo (from the name). [not used by ch.1] [not ported]
?  Photo_CapturePhoto(/* arguments not studied */);

// Tells whether a photo being taken is finished (from the name). [not used by ch.1] [not ported]
?  Photo_IsPhotoReady(/* arguments not studied */);

// Saves the in-game photos (from the name). [not used by ch.1] [not ported]
?  Photo_SavePhotos(/* arguments not studied */);

// Loads the in-game photos (from the name). [not used by ch.1] [not ported]
?  Photo_LoadPhotos(/* arguments not studied */);

// Gives the picture of a photo slot (from the name). [not used by ch.1] [not ported]
?  Photo_GetPhotoTexture(/* arguments not studied */);

// Tells whether a texture uses smaller pre-shrunk copies for distance (from the name). [not used by ch.1] [not ported]
?  TextureGetMipMapping(/* arguments not studied */);

// Turns those pre-shrunk copies on or off for a texture (from the name). [not used by ch.1] [not ported]
?  TextureSetMipMapping(/* arguments not studied */);

// Sets how a texture is smoothed when drawn (from the name). [not used by ch.1] [not ported]
?  TextureSetFiltering(/* arguments not studied */);

// Reads the colour of one pixel of a texture (from the name). [not used by ch.1] [not ported]
?  TextureGetPixel(/* arguments not studied */);

// Tests whether a point falls on a solid part of a texture (from the name). [not used by ch.1] [not ported]
?  TextureTestCollision(/* arguments not studied */);

// A second version of the texture hit test (from the name). [not used by ch.1] [not ported]
?  TextureTestCollision2(/* arguments not studied */);
```

### LuaMesh (5 functions)

Read or change an object's 3D model directly.

```c
// Counts the corner points of an object's 3D model (from the name). [not used by ch.1] [not ported]
?  MeshGetVertCount(/* arguments not studied */);

// Reads how an object's model is drawn see-through (from the name). [not used by ch.1] [not ported]
?  MeshGetAlphaMode(/* arguments not studied */);

// Sets how an object's model is drawn see-through (from the name). [not used by ch.1] [not ported]
?  MeshSetAlphaMode(/* arguments not studied */);

// Sets the main colour picture of an object's model (from the name). [not used by ch.1] [not ported]
?  MeshSetDiffuseTexture(/* arguments not studied */);

// Gives the name of the main colour picture of an object's model (used to swap it with ShaderOverrideTexture). [Ch.1: 1 call] [port: api_extra.cpp]
const char* MeshGetDiffuseTexture(Agent* agent);
```

### LuaCamera (14 functions)

Choose which camera a scene is seen through and convert between the 3D world and the screen.

```c
// Makes a camera the one the scene is seen through. [Ch.1: 8 calls] [port: api_node.cpp]
// The camera may be given by name, e.g. "cam_nav".
void CameraActivate(Agent* camera);

// Turns a point in the 3D world into a position on the screen, as seen by a camera. [Ch.1: 4 calls] [port: api_node.cpp]
Vector3 CameraGetScreenPosFromWorldPos(Agent* camera, Vector3 worldPos);

// Puts a camera on top of its scene's camera list, so it is used (close-ups). [Ch.1: 6 calls] [port: api_node.cpp]
void CameraPush(Agent* camera);

// Takes a camera off its scene's list again, so the one below is used. [Ch.1: 3 calls] [port: api_node.cpp]
void CameraPop(Agent* camera);

// Lets a moving camera come to rest at once. [Ch.1: 1 call] [port: api_misc.cpp]
// The port does nothing here.
void CameraSettle(Agent* camera);

// Reads a camera's field of view (how wide it sees, in degrees). [not used by ch.1] [port: api_node.cpp]
float CameraGetFOV(Agent* camera);

// Sets a camera's field of view. [not used by ch.1] [port: api_node.cpp]
void CameraSetFOV(Agent* camera, float fov);

// Sets what a navigating camera follows (from the name). [not used by ch.1] [not ported]
?  CameraSetNavTarget(/* arguments not studied */);

// Sets how far from its target a navigating camera keeps (from the name). [not used by ch.1] [not ported]
?  CameraSetNavTargetOffset(/* arguments not studied */);

// Sets a navigating camera's home position (from the name). [not used by ch.1] [not ported]
?  CameraSetNavHome(/* arguments not studied */);

// Sets how a navigating camera moves (from the name). [not used by ch.1] [not ported]
?  CameraSetNavMode(/* arguments not studied */);

// Makes a navigating camera return home when it is switched to (from the name). [not used by ch.1] [not ported]
?  CameraSetNavResetOnActivate(/* arguments not studied */);

// Sets the animation a navigating camera moves along (from the name). [not used by ch.1] [not ported]
?  CameraSetNavChore(/* arguments not studied */);

// Tells whether a camera has come to rest (from the name). [not used by ch.1] [not ported]
?  CameraGetSettled(/* arguments not studied */);
```

### LuaText (25 functions)

Control the text objects that show subtitles, menus and labels.

```c
// Makes text drawing also draw letters that have no visible shape. [Ch.1: 2 calls] [not ported]
void TextRenderEmptyChars(bool on);

// Reads the text of a text object (from the name). [not used by ch.1] [not ported]
?  TextGet(/* arguments not studied */);

// Sets the text of a text object (from the name). [not used by ch.1] [not ported]
?  TextSet(/* arguments not studied */);

// Turns a box behind a text on or off (from the name). [not used by ch.1] [not ported]
?  TextEnableBackground(/* arguments not studied */);

// Reads the colour of the box behind a text (from the name). [not used by ch.1] [not ported]
?  TextGetBackgroundColor(/* arguments not studied */);

// Sets the colour of the box behind a text (from the name). [not used by ch.1] [not ported]
?  TextSetBackgroundColor(/* arguments not studied */);

// Sets a text's colour (from the name). [not used by ch.1] [not ported]
?  TextSetColor(/* arguments not studied */);

// Sets a text's font (from the name). [not used by ch.1] [not ported]
?  TextSetFont(/* arguments not studied */);

// Sets the spacing between letters (from the name). [not used by ch.1] [not ported]
?  TextSetKerning(/* arguments not studied */);

// Reads a text's smallest width (from the name). [not used by ch.1] [not ported]
?  TextGetMinWidth(/* arguments not studied */);

// Sets a text's smallest width (from the name). [not used by ch.1] [not ported]
?  TextSetMinWidth(/* arguments not studied */);

// Sets a text's size (from the name). [not used by ch.1] [not ported]
?  TextSetScale(/* arguments not studied */);

// Sets how wide a text may get before it wraps (from the name). [not used by ch.1] [not ported]
?  TextSetWidth(/* arguments not studied */);

// Counts the pages a long text is split into (from the name). [not used by ch.1] [not ported]
?  TextGetNumPages(/* arguments not studied */);

// Reads which page of a long text is shown (from the name). [not used by ch.1] [not ported]
?  TextGetCurPage(/* arguments not studied */);

// Shows a given page of a long text (from the name). [not used by ch.1] [not ported]
?  TextSetCurPage(/* arguments not studied */);

// Jumps a subtitle on to its next page, or to its end on the last page (skipping a spoken line). [Ch.1: 1 call] [port: api_text.cpp]
// Returns true when it moved the text on. The right mouse button (Circle on the Vita) uses it.
bool TextAdvancePage(Agent* textAgent);

// Reads a text's height (from the name). [not used by ch.1] [not ported]
?  TextGetHeight(/* arguments not studied */);

// Reads a text's width (from the name). [not used by ch.1] [not ported]
?  TextGetWidth(/* arguments not studied */);

// Ties a text's typing-out to a playback timer (from the name). [not used by ch.1] [not ported]
?  TextSetPlaybackController(/* arguments not studied */);

// Makes a playback timer for a text (from the name). [not used by ch.1] [not ported]
?  TextCreatePlaybackController(/* arguments not studied */);

// Gives a text split into its lines (from the name). [not used by ch.1] [not ported]
?  TextGetLines(/* arguments not studied */);

// Counts the lines a text object's words take up as drawn. [Ch.1: 2 calls] [port: api_text.cpp]
// 0 when the object has no font or no text.
int TextGetNumLines(Agent* textAgent);

// Gives the height of one line of a text object's font. [Ch.1: 1 call] [port: api_text.cpp]
float TextGetLineHeight(Agent* textAgent);

// Redraws every text, e.g. after the language was changed. [Ch.1: 1 call] [not ported]
void TextRefreshRenderedText(void);
```

### LuaCursor (22 functions)

Read, move, hide and restyle the mouse pointer, and find what is under it.

```c
// Allows more than one cursor (from the name). [not used by ch.1] [not ported]
?  CursorEnableMultiple(/* arguments not studied */);

// Sets the cursor's look (picture, colour, offset, size) from a property set; also how a held inventory item is shown. [Ch.1: 2 calls] [port: api_misc.cpp]
void CursorSet(const char* /*or PropertySet*/ cursorProps);

// Puts the cursor's look back to normal (from the name). [not used by ch.1] [not ported]
?  CursorReset(/* arguments not studied */);

// Keeps the cursor inside the window (from the name). [not used by ch.1] [not ported]
?  CursorConfine(/* arguments not studied */);

// Gives the cursor's position on the screen. [Ch.1: 24 calls] [port: api_input.cpp]
// Positions are fractions of the screen: 0 to 1 across and down.
Vector3 CursorGetPos(int cursor /*optional*/);

// Gives the cursor's position in real screen pixels (from the name). [not used by ch.1] [not ported]
?  CursorGetDevicePos(/* arguments not studied */);

// Moves the cursor to the middle of the screen. [Ch.1: 1 call] [port: api_input.cpp]
void CursorSetAtScreenCenter(void);

// Moves the cursor to a screen position. [Ch.1: 2 calls] [port: api_input.cpp]
void CursorSetPos(Vector2 pos, int cursor /*optional*/);

// Hides (true) or shows (false) the cursor. [Ch.1: 34 calls] [port: api_misc.cpp]
void CursorHide(bool hide);

// Tells whether the cursor is hidden. [Ch.1: 7 calls] [port: api_misc.cpp]
bool CursorHidden(void);

// Turns the cursor on or off (from the name). [not used by ch.1] [not ported]
?  CursorEnable(/* arguments not studied */);

// Tells whether the cursor is on. [Ch.1: 1 call] [port: api_input.cpp]
// The port always answers true.
bool CursorIsEnabled(void);

// Sets the cursor's picture (from the name). [not used by ch.1] [not ported]
?  CursorSetTexture(/* arguments not studied */);

// Sets where in the cursor picture the pointing spot is (from the name). [not used by ch.1] [not ported]
?  CursorSetOffset(/* arguments not studied */);

// Reads the cursor's picture (from the name). [not used by ch.1] [not ported]
?  CursorGetTexture(/* arguments not studied */);

// Sets the cursor's size (from the name). [not used by ch.1] [not ported]
?  CursorSetSize(/* arguments not studied */);

// Sets the cursor's colour (from the name). [not used by ch.1] [not ported]
?  CursorSetColor(/* arguments not studied */);

// Turns a screen position into a direction pointing into a scene's 3D world. [Ch.1: 1 call] [not ported]
Vector3 ScreenPosToWorldDir(Vector3 screenPos, Scene* scene);

// Gives the 3D point the cursor's pointing line starts from in a scene. [Ch.1: 1 call] [not ported]
Vector3 CursorGet3DOrigin(Scene* scene);

// Gives the 3D direction the cursor points into a scene (from the name). [not used by ch.1] [not ported]
?  CursorGet3DDirection(/* arguments not studied */);

// Gives the object under the cursor, or nil. [Ch.1: 4 calls] [port: api_input.cpp]
Agent* CursorGetAgent(void);

// Gives the exact point of an object the cursor is over (from the name). [not used by ch.1] [not ported]
?  CursorGetPointOnAgent(/* arguments not studied */);
```

### LuaInput (21 functions)

Input maps: lists that tie keys, buttons and touches to script functions.

```c
// Gives the name of a key or button code (from the name). [not used by ch.1] [not ported]
?  InputGetInputCodeName(/* arguments not studied */);

// Tells whether the connected game pad is an Xbox one (from the name). [not used by ch.1] [not ported]
?  IsJoystickXbox(/* arguments not studied */);

// Tells whether an input map (a list of keys and what they do) is switched on. [Ch.1: 1 call] [port: api_input.cpp]
bool InputMapperIsActive(const char* inputMap);

// Lists the names of the input maps that are switched on. [not used by ch.1] [port: api_input.cpp]
LuaTable InputMapperGetActiveMapperNames(void);

// Switches an input map on (or off, with false). [Ch.1: 20 calls] [port: api_input.cpp]
void InputMapperActivate(const char* inputMap, bool on /*optional, default true*/);

// Switches an input map off. [Ch.1: 15 calls] [port: api_input.cpp]
void InputMapperDeactivate(const char* inputMap);

// Switches every input map off. [not used by ch.1] [port: api_input.cpp]
void InputMapperDeactivateAll(void);

// Adds a table of script functions that an input map reports its keys to. [not used by ch.1] [port: api_input.cpp]
void InputMapperAddHandler(const char* inputMap, LuaTable handler);

// Removes such a table again. [not used by ch.1] [port: api_input.cpp]
void InputMapperRemoveHandler(const char* inputMap, LuaTable handler);

// Empties an input map of all its key entries. [Ch.1: 5 calls] [port: api_input.cpp]
void InputMapperClear(const char* inputMap);

// Adds an entry to an input map: when this key or button does this (press, release...), call this script function. [Ch.1: 122 calls] [port: api_input.cpp]
void InputMapperAddEvent(const char* inputMap, int inputCode, int eventType, const char* functionName, int controller /*optional*/);

// Removes one entry from an input map, by its position (counting from 0). [not used by ch.1] [port: api_input.cpp]
void InputMapperDeleteEvent(const char* inputMap, int index);

// Changes the key of an input map entry (from the name). [not used by ch.1] [not ported]
?  InputMapperSetInput(/* arguments not studied */);

// Changes the event of an input map entry (from the name). [not used by ch.1] [not ported]
?  InputMapperSetEvent(/* arguments not studied */);

// Changes the script function of an input map entry (from the name). [not used by ch.1] [not ported]
?  InputMapperSetCallback(/* arguments not studied */);

// Ties an input map entry to one game pad (from the name). [not used by ch.1] [not ported]
?  InputMapperSetControllerOverride(/* arguments not studied */);

// Pretends a key or button event happened, at the cursor. [not used by ch.1] [port: api_input.cpp]
void InputMapperQueueEvent(int inputCode, int eventType, Agent* agent /*optional*/, int controller /*optional*/);

// Tells whether a PC key or mouse button is held down. [Ch.1: 4 calls] [port: api_input.cpp]
// Windows codes 1, 2 and 4 mean the left, right and middle mouse buttons.
bool InputPCIsVKeyPressed(int windowsKeyCode);

// Tells whether Windows has swapped the left and right mouse buttons. [Ch.1: 3 calls] [port: api_input.cpp]
// The port always answers false.
bool InputPCMouseButtonsAreSwapped(void);

// Turns on the Wii Nunchuk controller (from the name). [not used by ch.1] [not ported]
?  InputEnableNunchuk(/* arguments not studied */);

// Makes a game pad vibrate (from the name). [not used by ch.1] [not ported]
?  InputSetVibration(/* arguments not studied */);
```

### LuaRollover (7 functions)

The hover state: what happens when the pointer moves onto or off an object.

```c
// Forgets which object the cursor was over, so the hover state starts fresh. [Ch.1: 14 calls] [port: api_misc.cpp]
// The port does nothing here.
void RolloverResetStatus(void);

// Sets the script function called when the cursor moves onto an object (from the name). [not used by ch.1] [not ported]
?  RolloverSetRolledOnCallback(/* arguments not studied */);

// Sets the script function called when the cursor leaves an object (from the name). [not used by ch.1] [not ported]
?  RolloverSetRolledOffCallback(/* arguments not studied */);

// Gives the hover text of the object under the cursor (from the name). [not used by ch.1] [not ported]
?  RolloverGetText(/* arguments not studied */);

// Turns coloured hover text on or off (from the name). [not used by ch.1] [not ported]
?  RolloverEnableTextColor(/* arguments not studied */);

// Turns a box behind the hover text on or off (from the name). [not used by ch.1] [not ported]
?  RolloverEnableTextBackgroundColor(/* arguments not studied */);

// Turns the highlight model shown on hover on or off (from the name). [not used by ch.1] [not ported]
?  RolloverEnableRolloverMesh(/* arguments not studied */);
```

### LuaPath (17 functions)

Make characters walk somewhere along the walk boxes and turn to face things.

```c
// Makes a character walk to a position (or to another object) along the walk boxes. [Ch.1: 3 calls] [port: api_walk.cpp]
// Returns the walk's controller, or nil when no path was found.
Controller* PathAgentTo(Agent* agent, Vector3 /*or Agent*/ target);

// The same, and the script waits until the character arrives. [Ch.1: 3 calls] [port: api_walk.cpp]
void PathAgentToAndWait(Agent* agent, Vector3 /*or Agent*/ target);

// Waits until a walking character arrives (from the name). [not used by ch.1] [not ported]
?  PathAgentWait(/* arguments not studied */);

// Turns a character to face a position (or an object). [Ch.1: 3 calls] [port: api_walk.cpp]
void PathAgentFacePos(Agent* agent, Vector3 /*or Agent*/ target);

// Turns a character to face another object. [not used by ch.1] [port: api_walk.cpp]
// The port uses the same code as PathAgentFacePos.
void PathAgentFaceAgent(Agent* agent, Agent* target);

// Turns a character the same way as another object (from the name). [not used by ch.1] [not ported]
?  PathAgentMatchAgent(/* arguments not studied */);

// Turns a character towards the camera (from the name). [not used by ch.1] [not ported]
?  PathAgentFaceCamera(/* arguments not studied */);

// Tells whether a character is still walking somewhere. [Ch.1: 6 calls] [port: api_walk.cpp]
bool PathAgentIsPathing(Agent* agent);

// Stops a character's walk. [Ch.1: 2 calls] [port: api_walk.cpp]
void PathAgentStop(Agent* agent);

// Reads how much faster or slower than normal a character walks. [Ch.1: 1 call] [port: api_walk.cpp]
float PathAgentGetSpeedScale(Agent* agent);

// Sets how much faster or slower than normal a character walks (walking or running). [Ch.1: 2 calls] [port: api_walk.cpp]
void PathAgentSetSpeedScale(Agent* agent, float scale);

// Gives the spot where a character should stand to use an object. [Ch.1: 1 call] [port: api_walk.cpp]
// In front of the object, at both their walk radii added together, along the object's "Use Direction". An object that hangs on a bone: from the place at that bone (since patch 0112).
Vector3 PathAgentGetUsePosition(Agent* agent, Agent* target);

// Limits how long a walk may be (from the name). [not used by ch.1] [not ported]
?  PathAgentSetMaxPathLength(/* arguments not studied */);

// Gives the walk boxes (the floor map of where characters may walk) a character uses. [Ch.1: 5 calls] [port: api_walk.cpp]
WalkBoxes* PathAgentGetWalkBoxes(Agent* agent);

// Tells whether a walk can get all the way to its goal (from the name). [not used by ch.1] [not ported]
?  PathAgentDoesPathReachDestination(/* arguments not studied */);

// Tells whether a character's walk is blocked (from the name). [not used by ch.1] [not ported]
?  PathAgentIsBlocked(/* arguments not studied */);

// Gives how far a character still has to walk. [not used by ch.1] [port: api_walk.cpp]
float PathAgentGetPathDistanceRemaining(Agent* agent);
```

### LuaWalkBoxes (8 functions)

Read and change the walk boxes, the invisible floor map of where characters may walk.

```c
// Gives the point on the walk boxes where the player last clicked. [Ch.1: 1 call] [not ported]
Vector3 WalkBoxesGetClickPos(void);

// Gives the nearest point on the walk boxes to a position. [Ch.1: 4 calls] [port: api_walk.cpp]
// Without walk boxes given, the current scene's are used.
Vector3 WalkBoxesPosOnWalkBoxes(Vector3 pos, float radius, WalkBoxes* walkBoxes /*optional*/);

// Makes every part of the walk boxes walkable again. [Ch.1: 3 calls] [port: api_walk.cpp]
void WalkBoxesEnableAll(WalkBoxes* walkBoxes);

// Closes (or reopens, with false) one triangle of the walk boxes. [Ch.1: 1 call] [port: api_walk.cpp]
void WalkBoxesDisableTri(WalkBoxes* walkBoxes, int triangle, bool disable /*optional, default true*/);

// Closes the part of the walk boxes under an object, so nobody walks through it. [Ch.1: 4 calls] [port: api_walk.cpp]
// As the original does: the agent's selection box, grown by the size (a number or a vector, default 0), against each walk triangle in the agent's frame. (Before: triangles with a corner within 0.5 m; TOMI_WALK_AREA_RADIUS=1.)
void WalkBoxesDisableAreaAroundAgent(WalkBoxes* walkBoxes, Agent* agent, float size /*optional*/);

// Reopens the part of the walk boxes under an object. [not used by ch.1] [port: api_walk.cpp]
// Same box test as the Disable function.
void WalkBoxesEnableAreaAroundAgent(WalkBoxes* walkBoxes, Agent* agent, float size /*optional*/);

// Checks whether a position lies on the walk boxes (from the name). [not used by ch.1] [not ported]
?  WalkBoxesValidatePosition(/* arguments not studied */);

// Moves one corner point of the walk boxes (from the name). [not used by ch.1] [not ported]
?  WalkBoxesSetVertexPos(/* arguments not studied */);
```

### LuaPhysics (9 functions)

Simple physics moves: push or throw an object along a path, with gravity and bounces.

```c
// Names the script function to call when an object pushed by the physics functions stops moving. [Ch.1: 1 call] [not ported]
void PhysicsSetDoneMovingCallback(const char* functionName);

// Moves an object to a point in a given time, optionally falling under gravity. [Ch.1: 1 call] [not ported]
void PhysicsMoveAgentToByTime(Agent* agent, Vector3 destination, float duration, bool updatePos, bool useGravity);

// Moves an object to a point at a given speed, optionally falling under gravity. [Ch.1: 1 call] [not ported]
void PhysicsMoveAgentToBySpeed(Agent* agent, Vector3 destination, float speed, bool updatePos, bool useGravity);

// Throws an object through a point in a given time and lets it fly on until a stop condition, optionally bouncing on the ground. [Ch.1: 1 call] [not ported]
void PhysicsMoveAgentThroughByTime(Agent* agent, Vector3 destination, float duration, bool updatePos, bool useGravity, int stopCondition, float stopParam, bool reboundGround, float reboundAbsorb);

// The same, at a given speed. [Ch.1: 1 call] [not ported]
void PhysicsMoveAgentThroughBySpeed(Agent* agent, Vector3 destination, float speed, bool updatePos, bool useGravity, int stopCondition, float stopParam, bool reboundGround, float reboundAbsorb);

// Sets an object moving with a speed and acceleration until a stop condition, optionally bouncing on the ground. [Ch.1: 1 call] [not ported]
void PhysicsMoveAgent(Agent* agent, Vector3 velocity, Vector3 acceleration, bool updatePos, int stopCondition, float stopParam, bool reboundGround, float reboundAbsorb);

// Stops an object the physics functions are moving (from the name). [not used by ch.1] [not ported]
?  PhysicsStopMovingAgent(/* arguments not studied */);

// Stops every object the physics functions are moving (from the name). [not used by ch.1] [not ported]
?  PhysicsStopAllMovingAgents(/* arguments not studied */);

// Gives the position of an object the physics functions are moving (from the name). [not used by ch.1] [not ported]
?  PhysicsGetMovingAgentPos(/* arguments not studied */);
```

---

Next: [Engine functions](Engine-functions)
