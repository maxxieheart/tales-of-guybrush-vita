# Script system: engine <-> scripts

Status (2026-12-08): VM exact (docs/lua-vm.md); script host, threads and the first API
functions ported (`src/engine/script/`); the boot script runs headless (`tests/script_run`).

## ScriptManager (`src/engine/script/script_manager.cpp`; iPad GameEngine/ScriptManager.cpp)

| original | port | what |
|---|---|---|
| Initialize 0x3b6c50 | `initialize()` | new state, std libs, `error`/`_ALERT` = alert (no throw), `print` = console, API, helper globals |
| ttg_luaL_loadfile 0x3b5bac | `load_hook` | scripts from the archives (`.lenc`: PC only, not handled) |
| DoLoad 0x3b5348 | `do_load()` | load + run a file, then `ttSetErrorOnGlobalCreation()` |
| Load 0x3ae788 (LoadScript) | `request_load()` | next `update()` restarts the state and runs the file |
| CreateThread 0x33be0 | `create_thread()` | new coroutine, runs at once until it yields |
| Update 0x3b7d0c, RunThread 0x3b2a80, WakeThread 0x3b63dc | `update()`, `run_thread()` | resume ready threads, wake sleepers (timer / wait handler) |

Thread states (ScriptObject +0x1c): 2 sleeping, 3 ready, 4 dead. A thread handle in Lua is a
light userdata for now (the original pushes the ScriptObject's table; to change when script
objects are ported - scripts compare handles with `==`).

API registration: all 896 names (`api_names.inc`, from `tools/survey/lua_reg.py`); the ported
ones come from `kApiThread`, `kApiMisc` ...; the others are stubs that count their calls, so a
headless run lists exactly what to port next.

## Boot and scene flow
1. `_boot.lua`: `require("cms_ui_main.lua")` (the iPad menu) if it exists.
2. `cms_ui_main.lua` loads preferences, sets up callbacks and input, then
   `SceneOpen(<menu scene>, "CMS_Enter")`.
3. `SceneOpen` (0x3995cc) only records (scene file, script string). `Scene::UpdateScenes`
   (0x327ca4, every frame): shut all scenes down, load the scene, `Scene::Initialize`
   (0x32769c: agents from the scene's AgentInfo list), execute the script string as a thread,
   call `EngineOnSceneOpenFinished(scene)`, preload. Scenes added with `SceneAdd` go through a
   second list (`EngineOnSceneAddFinished`).

## Objects, properties, scenes (ported)
- Script objects: `src/engine/script/script_object.cpp` (agents, scenes, property sets, Symbols,
  resources, controllers, containers); conversion rules `script_value.cpp`.
- Run-time property sets and the property cache: `src/engine/props/property_set.cpp`.
- Scenes, agents, controllers: `src/engine/scene/world.cpp` (SceneOpen/Add/Remove are deferred
  to the next update, as in Scene::UpdateScenes).
- API ported so far: threads; Load/Create/Save; Property*; Agent* (find, name, properties, hide,
  selectable, scene, parent, positions [approximate]); Scene* (open, add, remove, find, scene
  agent, agents, hide, active); Chore/Controller clocks; Container*; NewGame; platform constants,
  cursor, random, language, preferences. Dialog and language data (`src/engine/dialog/`,
  `api_dialog.cpp`): DialogExists, DialogGetText, LanguageGetCurLanguage, LanguageSetDatabase;
  running solo items (`dialog_manager.cpp`: DialogRun, Wait, Stop, the UI callbacks) with rules
  tested against the game logic properties (`logic.cpp`, GameLogicSetAgent), and dialogs with
  branches and choices (DialogGetNumChoices / SelectChoice / GetChoiceDispText, the new-choice
  callback); subtitles (`subtitle.cpp`: lines of playing chores -> Subtitle_OnCreate / OnDestroy,
  SubtitleGetText / GetAgentName), voice lines (`src/engine/sound/voice.cpp`, Speex) and lip sync
  (`lipsync.cpp`), sound output (`src/engine/sound/sound_system.cpp`: SoundPlay, chore sounds,
  voices, controller fades, scene levels, the reverb of the place; `script_run -a` / `-p`). `tests/script_run` lists what scripts call that is not
  ported, by number of calls.
- Callbacks (`api_propcb.cpp`): PropertyAdd/RemoveKeyCallback and the MultiKey pair. A change of
  a key (PropertySet::set / remove / clear_keys) marks the callbacks of that key on that set and on
  sets that inherit the key from it (`PropCache::key_changed`, as MarkKeyModified). The marked
  ones run as f(key Symbol, value) in new script threads at the frame's UpdatePropertyChanges
  points (after scenes open / agents are set up, after the scripts and triggers), up to 10 passes.
  SceneAddOnCameraChangeCallback: the named global functions get the view camera's agent name on
  every CameraPush / Pop / Activate, called directly (no thread).
- Input (`src/engine/input/`, `api_input.cpp`, picking in `scene/selection.cpp`): .imap input
  maps (InputMapperActivate / Deactivate / AddEvent / AddHandler / QueueEvent ...), a queue of raw
  events processed once a frame before the scripts (InputMapper::ProcessEvents): every active map
  in activation order calls f(event) or handler:f(event) in a new thread, event = {code, type, x,
  y, controller, agent, agentName}; roll-on / roll-off (code 800) when the game-selectable agent
  under the cursor changes; mouse buttons carry the agent under the pointer (InputSystem::pointer).
  Picking (AgentAtScreenPos, CursorGetAgent): a ray from the view camera through the point against
  the selectable agents' boxes, highest scene priority then nearest. Cursor, AgentLocalToWorld,
  AgentGetSelectionScreenPos / SelectionCenter / PixelScale, AgentGetRightVec / ForwardVec (local
  or world), VectorProject, AgentHasProperty, Get(Viewport|Device)Dimensions as {x, y, z}.
  `script_run -i frame:code:type:x:y` injects input. Not yet: the platforms' real mouse / touch /
  pad feeding InputSystem (needs the renderer's window), the touch-stick drag that walks Guybrush.

## Save games, new games, loading (ported; `src/engine/save/`, `api_saveload.cpp`)
iPad GameEngine/SaveLoadManager.cpp. Script side: `core_saveload.lua` (SaveLoad_Save / Load),
`menusaveload.lua` (the menu's slots; `MenuSaveLoad_AutoSave` after the opening dialog writes
`101_auto.save` and adds it to the "Saved Games" container; `MenuSaveLoad_AutoLoad`), `game.lua`
(Game_New -> `NewGame(Game_GetFirstScript() .. ".lua")`).

| original | port | what |
|---|---|---|
| luaSaveGame 0x3982d0 -> SaveLoadManager::Save 0x33a6b0 | `SaveLoadManager::save` | name -> file part + ".save"; returns the name or nil |
| luaLoadGame 0x398198, luaNewGame 0x39867c -> Load / NewGame (only record the name) | `SaveLoadManager::request` | done by the next update |
| SaveLoadManager::Update 0x339d1c (GameEngine::Loop, before ScriptManager::Update) | `SaveLoadManager::update` | tear down, put the saved state back, run the script again |
| SaveLoadManager::RestoreAgents 0x338ed0 (end of Agent::SetupNewAgents) | `restore_agents` (end of `ScriptManager::setup_new_agents`) | saved agents get their place, once each |
| luaAgentRestore 0x348ec8 -> Scene::RestoreAgentToInitial 0x323e54 | `restore_to_initial` | flag 1 start place + attachment, 2 start visibility |
| luaPropertyDontSaveInSaveGames 0x38dbe8 | `PropertySet::dont_save` | flag 0x200 |
| ScriptManager::sMostRecentFile (set by DoLoad 0x3b5348) | `ScriptManager::most_recent_file` | the script a save game runs again |
| smLoadFileFromLoadGame -> Lua global `loaded` (Initialize) | `request_load(name, true)` | true in the state a load starts |

What a save game holds (the original's SaveGame class; the port writes its own little-endian
format "TOMISAVE" v1, save_load.cpp): the script to run again; per agent its scene file describes
(AgentInfo): name, local position and rotation, the agent it is attached to and which bone of it
(+ hidden / selectable: the original's "Runtime: Visible" key); every property set changed at run time -
run-time sets with keys (agents' "Runtime Properties", the game logic) and .prop files changed
since read (`dirty`), whole MetaValues - except DontSave ones; the dialog items' state and the
rules made inactive (the original keeps both in property sets). **No Lua state**: the game keeps
its progress in properties, and the chapter script reads them when it runs again (e.g.
`Prologue()` checks `Game_GetLastScript()`, an agent property, and skips the opening).

The bones ("NODE") stand in a part of their own at the file's end (patch 0030): older builds stop
reading before it, saves without it load as before, and damage there loses the part, not the game.
What a script keeps in a variable of its own is lost by saving, in the original too: a place's
script then takes another way after loading (the last script = itself) and must set it again. The
four idols of the jungle do not (`FlotsamJungleDay_SetIdolSelectables`): `kIdolHook` in
script/port_menu.cpp makes up for it (patch 0031).

Teardown (new game and load alike): ScriptManager::Shutdown, scenes, dialogs, sounds,
footsteps, then `PropCache::flush()` - .prop files and run-time sets go (read again / made anew
when used), the preferences, the user's own files (Create) and scene AgentInfo sets stay
(`PropertySet::Origin`). The flush is ClearRuntimeProperties + ObjCacheMgr::FlushAll; checked
against the PC oracle: after NewGame, hints.lua's `PropertyMakeLocal(.., "Hints - Puzzle Stack")`
is true again in both (before the flush the port said false). A load whose file is missing or
damaged changes nothing (the original has torn everything down already).

Files: the scripts name the save folder with `FileGetUserDirectory()` = "" (and their own files
with `FileGetHomeDirectory()` = ""): a save game is a plain name in the platform's save folder
(`plat_save_*`; `script_run --saves <folder>`). FileFindFirst / FileFindNext list it
(`plat_save_list`, masks with `*` / `?`), FileDelete, FileExists (archives, then the save folder).
Not yet: SaveGameIncremental, save-game images, SaveLoad* runtime-property functions (unused in
Ch. 1), the user's own .prop files on disk (Save keeps them in memory).

Round trip (2026-12-09): new game, `SaveGame('roundtrip')` at frame 4500 (after the opening
dialog, during the ship chatter), then a fresh boot and `LoadGame('roundtrip')` at frame 300:
the same 13 scenes, all 900 agents in the same places (843 restored from the save, the rest made again by the scripts) (Guybrush (-1.25, -0.03, -1.39); a new
game starts him at (-0.01, 1.19, 7.01)), every number / string / boolean Lua global, the game
mode, dialog item state and run-time property sets equal 100 frames after the load - except
`loaded` (true) and obj_lookAtGuybrush (made by the walk animator, not saved by the original
either). `script_run --dump frame:file` writes such a state; compare two with any diff tool.

## Next (Phase 1)
Object model and its API, in the order the menu and Ch. 1 need it: PropertySet at run time
(keys, parents, Lua conversion; PropertyGet/Set/Create/Exists/Remove/HasGlobal/AddGlobal, Load,
Save), Scene + Agent (SceneOpen/Add/Remove, AgentFind/GetName/Hide/SetProperty/SetSelectable ...),
script objects (the table per object, `__ScriptObject` key), then chores/controllers, input,
dialog. Each from the iPad functions named in `out/survey/lua_api.tsv`.
