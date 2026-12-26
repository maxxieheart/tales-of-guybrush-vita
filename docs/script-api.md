# The script API: the project's map

> The first survey (2026-12-08, from the iPad scripts). What the port has today, for all five chapters:
> [What is ported](https://github.com/maxxieheart/tales-of-guybrush-vita/wiki/What-is-ported); what each function does: [Script API](https://github.com/maxxieheart/tales-of-guybrush-vita/wiki/Script-API).

The game logic is Lua; the engine is reached through **896 C functions** registered by name.
This list, crossed with what the shipped scripts call, sets the porting order.

## Where the list comes from
Each API function is registered by a static constructor ("global constructors keyed to
gLuaCollection<Name>") that calls
`LuaFunctionRegObject::LuaFunctionRegObject(LuaFunctionCollection&, int (*)(lua_State*), char const*)`
(0x3317c -> 0x33164) once per function, with the function and its script name computed
PC-relative. `tools/survey/lua_reg.py` follows that pattern through all of `__text`:
**896 registrations, 0 unresolved, no duplicate names** - exactly the 896 `lua*(lua_State*)`
functions of the symbol table. The collection (`gLuaCollectionLuaAgent`, ...) comes from r1.
Output: `out/survey/lua_api.tsv` (script name, address, C++ function, collection).

48 collections; largest: LuaMisc 104, LuaAgent 83, LuaDialog 58, LuaDlg 51, LuaXbox 41,
LuaMath 40, LuaPlaybackController 33, LuaScene 30, LuaRender 29, LuaPropertySet 29.

## What chapter 1 uses
`python -I tools/formats/luac51.py usage out/survey/lua_api.tsv out/ios-ch1/lua`
-> `out/survey/lua_api_usage_ch1.tsv` (name, call sites, references, scripts, collection).
Counted statically from the bytecode: a GETGLOBAL of the name (references) and whether its
register is then called (calls).

- **326 of 896** functions are referenced by chapter 1's 100 scripts (3,584 references);
  570 never. Per collection (used): Agent 49, Misc 42, PlaybackController 24, Scene 21,
  Dialog 21, PropertySet 19, Math 15, File 13, Render 12, Cursor 10, Path 9, Subtitle 8,
  Resource 8, Platform 8, Input 7, Container 7, Thread 6, Physics 6, ...
- Most used: AgentHide 218, AgentFind 178, PropertyCreate 169, InputMapperAddEvent 122,
  PropertySet 113, Vector 83, Save 82, ThreadStart 78, Yield 74, PropertyAddGlobal 69,
  AgentGetName 58, ThreadKill 58, AgentCreate 57, AgentSetProperty 52, AgentSetSelectable 51,
  Print 48, PropertyHasGlobal 48, Load 41, PropertyRemove 37, SceneFind 37.
- Called by the scripts but **not registered** in the iPad build (tool-only, behind
  `IsToolBuild()` or dead code): SystemStringDialog, SystemConfirmDialog, SystemOKDialog,
  SceneImport, SceneAgentExists, SceneGetAgentStartQuaternion, ResourceCheckOut, WalkBoxesAddTri,
  FontCreate, TextureCreateColor, ChoreAdd*, FileAddDirectory / FileRemoveDirectory /
  FileDisableDirectory, DialogAddText, ... (`IsPlatformTouch` / `IsPlatformIphone` also: to check).

## Not counted here
Static counting misses Lua reached from data: **dialog nodes (`.dlg`) and chores carry Lua
snippets / callback names**, `.prop` files name script callbacks, and scripts call through
tables (`_G[name]`). Once the meta streams parse, add those and the runtime log from the oracle
(docs/verification.md). The real order then follows run-time call counts.

## Order of work (first cut)
1. Thread / Yield / Sleep (coroutine scheduler - everything runs in script threads).
2. PropertySet family (PropertyCreate/Set/Get/AddGlobal/HasGlobal/Remove: 450+ refs) on the meta
   system's `PropertySet`.
3. Agent / Scene (AgentFind, AgentHide, AgentCreate, SceneFind ...).
4. Resource / File (Load, Save, FileExists), InputMapper, Cursor.
5. Chore / PlaybackController, Dialog / Dlg, Path / WalkBoxes, Render, Subtitle.
