# Verification: port vs original

> Written 2026-12-09, while the oracle was built. The method as it is used now, with its later commands and the
> automatic player, is on the wiki: [Checking against the real game](https://github.com/maxxieheart/tales-of-guybrush-vita/wiki/Checking-against-the-real-game). Since
> 2026-12-25 the proxy works with the programs of all five chapters.

Rule (as in the earlier port): a ported piece is "done" only when it gives the same results as
the original on real inputs.

## 1. Data readers: all files, both directions
Every reader runs over every file of the chapter (`tests/*_check`): no failures, every byte
consumed, and where the engine can write the type, write-back equals the input. Done so far:
`ttarch_check` reads all 27,371 files of the iPad and PC chapter 1 archives.

## 2. Script API: the Windows build as oracle (built, 2026-12-09)
The PC game (`pc/Tales of Monkey Island/Tales of Monkey Island 1/MonkeyIsland101.exe`, MSVC,
built 2011-01-21, not packed, image base 0x400000, not ASLR-enabled) imports only
`Direct3DCreate9` from `d3d9.dll`. A **proxy `d3d9.dll`** placed next to the exe is loaded
instead of the system one (d3d9 is not a KnownDLL) and forwards that call (and D3DPERF_*,
Direct3DCreate9Ex) to the system DLL. Source `tests/oracle/d3d9_proxy/` (C, one file), built by
`sh tests/oracle/d3d9_proxy/build.sh` with MSYS2's mingw32 gcc into `tmp/oracle/d3d9.dll`.
Steps for a manual run: docs/oracle-howto.md. Summary of a log: `python -I tools/oracle_log.py <log>`.

In `DllMain` (before the exe's static constructors run) the proxy checks the bytes at three
addresses (else it patches nothing and logs why), then:
1. replaces `LuaFunctionRegObject`'s constructor with a `jmp` to its own: every
   `(collection, fn, name)` registration is linked as before but with `fn` replaced by a
   20-byte thunk (`push L; push idx; call tomi_oracle_call`);
2. the thunk logs name, arguments (Lua stack at entry, read without converting), calling
   script `file:line` (`lua_getstack(L,1)` + `lua_getinfo("Sl")`), frame number (Present
   count), thread (lua_State in order of appearance) and nesting depth; calls the function;
   logs results (or `yield`). A call left by a Lua error has no result line; depth is
   repaired from stack addresses;
3. replaces the CRT's `_time64` with a constant (2010-01-01 12:00 UTC, env `TOMI_ORACLE_TIME`
   overrides): `os.time()`, `os.date()` and `math.randomseed(os.time())` repeat across runs.
   (Its other callers, 0x61a621..0x61a8eb and 0x6a7071 / 0x6a7636 in the engine, also see the
   fixed time: to check what they are if timestamps matter, e.g. save files.)
4. hooks `IDirect3D9::CreateDevice` (vtable 16) to hook `IDirect3DDevice9::Present`
   (vtable 17): frame counter, log flushed every 60 frames.

**Background mode** (runs without anyone at the screen; as in an earlier port:
an environment variable switches it on, a timeout kills a hung run). `tools/run_oracle.cmd
[script] [timeout]` copies the DLL in, starts the exe with `TOMI_ORACLE_AUTO=<script>`
(default `tests/oracle/opening.txt`), waits, removes the DLL and moves the log to `tmp/oracle/`.
In the script, `offscreen`: windowed, window at (-6000,-6000) with WS_EX_NOACTIVATE, vsync off
(an off-screen window has no monitor to wait for: Present blocked after ~360 frames) and a 60
fps cap instead, the window procedure only ever hears "active" (the game stops updating when
inactive), focus handed back at once if D3D activates the window anyway, and the exe's USER32
imports ClipCursor / SetCursorPos / mouse_event / SetForegroundWindow / SetFocus / SetCapture /
GetAsyncKeyState / RegisterRawInputDevices made no-ops: it never touches the desktop, cursor
or keyboard. Lines `<frame> <lua>` run a chunk once (luaL_loadbuffer 0x5afc50 + lua_pcall
0x5aefd0) between frames (in Present) on or after that frame, on the Lua main thread
(`G(L)->mainthread`; `lua_close` 0x668820 is hooked so a closed state is never touched). Not at
the next API call: an idle menu makes none. Engine functions that need a script thread must go
through ThreadStart: `1200 ThreadStart(Game_New)` (a direct `Game_New()` there ended the game),
`20000 ThreadStart(EngineQuit)`. A `tomi_oracle_auto.txt` next to the exe works too. Without either the
DLL only logs (manual play, docs/oracle-howto.md).

Log: `tomi_oracle_<yyyymmdd_hhmmss>.log` next to the exe; format in `tools/oracle_log.py`.

### Addresses in MonkeyIsland101.exe (found without symbols)
| what | address | how |
|---|---|---|
| `LuaFunctionRegObject::LuaFunctionRegObject` | 0x512c50 | every registration is `mov eax,[coll]; push "Name"; push fn; push eax; mov ecx, regobj; call` - **879 calls**, all to this one 26-byte function (`this->name, ->fn, ->next = *coll; *coll = this; ret 0xc`) |
| `lua_gettop` / `settop` / `remove` / `insert` / `replace` / `pushvalue` | 0x5ae240 / 250 / 2a0 / 2e0 / 320 / 3d0 | lapi.c order before `lua_type`; gettop = `(top-base)>>3` (8-byte TValue: float numbers) |
| `lua_type`, `lua_typename` | 0x5ae400, 0x5ae420 | calls in `luaB_type` (0x793910, from the base library's luaL_Reg table at 0x85d1a8) |
| `lua_isnumber`, `lua_tonumber` | 0x5ae470, 0x5ae5d0 | `luaB_tonumber` 0x7933b0 (float returned in st0) |
| `lua_toboolean`, `lua_tolstring` | 0x5ae650, 0x5ae680 | `luaB_tostring` 0x793e60 |
| `lua_pushnumber`, `lua_pushstring` | 0x5ae870, 0x5ae8f0 | `luaB_tonumber`, `luaB_type` |
| `luaL_checkany` | 0x5aff80 | `luaB_type` |
| `luaL_where` | 0x5af5a0 | only user of `"%s:%d: "` (0x847a44) |
| `lua_getstack`, `lua_getinfo` | 0x6673e0, 0x6681d0 | the two calls in `luaL_where` (`"Sl"` at 0x847a4c); lua_Debug is the stock 0x64-byte layout |
| `_time64` | 0x7b1a49 | called by `os_time` 0x7904e0 (os luaL_Reg at 0x85c8f8; "time" entry 0x85c940) and `os_date` 0x790260 |

### Name list PC vs iPad
879 PC registrations vs 896 iPad: the PC has `FileExistsGlobal` and `MouseClick`, not on iPad;
it lacks 19 iPad-only ones (Platform rating / URL / stats / notification, Http*, SyncFs*,
DlgClearRuntimeState, DlgGetNodeName, DlgSetObjUserPropsValue, PhonemeTableAddAnimation,
ResourceGetLoadingCall, TextSetPlaybackController).

### The port side and the comparison
- The port writes the same log: `TOMI_API_LOG=<file> script_run ...` (src/engine/script/api_log.cpp:
  every API function, stubs included, registered through a logging closure; value formatting
  copied from the proxy). Example: `script_run disc/ios-ch1/Pack <all .ttarch> -f 10000
  -x "600:Game_New()"` (30 fps, so frame 600 = the PC's 1200).
- `python -I tools/oracle_diff.py <oracle.log> <port.log> [--after NAME] [--ignore NAME]`: calls
  per function, the n-th call of each function (arguments and results, numbers to 1e-5), and the
  first divergence of the call sequence. Matched by order, not frame (PC 60 fps, port 30).

First comparison, the opening (2026-12-09; PC 92,926 calls, port 820,673):
- **The script sets differ**: the port runs the iPad's scripts, the PC its own `.lenc` ones. The
  port's biggest counts are the iPad touch UI every frame (AgentAtScreenPos 150k,
  SceneGetCamera 131k, SceneGetBottomScene 122k, CameraGetScreenPosFromWorldPos 75k,
  ui_selectiontokens.lua); the PC's are mouse and direct control (AgentIsUnderCursor 11,744,
  AgentSetWorldRot 18,737) and the prologue dialog (DialogIsRunning 3,894: a stub in the port,
  DialogExists false there). Platform checks differ by design (IsEnginePC / IsEngineIPhone).
  For an exact comparison the port should run the PC's scripts (decrypt `.lenc`) with the PC
  platform answers - then the two runs execute the same Lua.
- **Random numbers**: the PC's are reproducible with the fixed clock: MSVC `rand()` (state =
  state * 214013 + 2531011, result (state >> 16) & 0x7fff), seeded by
  `math.randomseed(os.time())` = (int)(float)1262347200 = 1262347264; RandomFloat(a, b) =
  a + (b - a) * rand() / 32767.0 (PC 0x6a7660; iPad luaRandomFloat 0x382778 likewise with its
  RAND_MAX): the first RandomFloat(3, 10) = 4.60414457 is draw 253 of that sequence. The port
  uses the host's rand() and real time: a comparison mode needs the same clock and generator
  (and the same number of earlier draws: math.random and any engine use).
- **Port bug fixed**: PropertyMakeLocal returned nothing; the original returns true unless the
  key is local already (iPad 0x38e68c, PC log: true).
- Seen, not yet looked at: SaveGame returns the file name on PC (stub in the port);
  `ContainerInsertElement` save dates follow the clock (port: real time).

### The port on the PC's own scripts (2026-12-09)
`script_run <PC Pack> <the 4 PC archives> --pc <MonkeyIsland101.exe> --fps 60 -f 20000
-x "1200:Game_New()"` runs the PC's scripts (both sides now execute the same Lua):
- **.lenc** (src/engine/script/lenc.cpp): Blowfish ECB over whole 8-byte blocks; standard key
  schedule and tables, key = the 55 bytes at PC 0x846810 (the Blowfish constructor 0x5ad550 picks
  it unless a flag at 0x92e7ec selects a second, ASCII key built from four 14-byte pieces);
  **decryption uses the subkeys 17 ... 5, 2, 1, 4, 3, 0** (0x5ac6a0) - Telltale's change. Key and
  tables are read from the user's exe at run time, not stored in the project. All 69 PC scripts
  decrypt and disassemble with the iPad's renumbered opcodes: the same Lua VM.
- PC mode: IsEnginePC true / IsEngineIPhone false; `.lenc` tried when `.lua` is missing (as
  ttg_luaL_loadfile); the oracle's clock and MSVC rand (`tomi_time` / `tomi_rand` hooks in the
  vendored Lua, RandomFloat); `os.date("%c")` in MSVC's format.
- Found on the way (both platforms): **the engine DoLoads the preferences' "Project Script"
  (`_project.lua`) once at start-up**, after the system script and before the boot script (PC
  0x51e780 -> ScriptManager::DoLoad 0x514dc0) - the port never ran it; now
  `ScriptManager::run_project_script()`. RenderGetDisplayResolutions / RenderGetQualityLevels
  return empty tables (stubs returned nothing; scripts iterate them).
- Result: 98,374 port calls vs 92,926, **46 functions with exactly the same count, 0 script
  errors** (iPad path unchanged: still only the 2 known store-page errors). Left: unported
  dialogs (DialogRun / DialogIsRunning: 3,894 calls on PC), subtitles, AgentIsUnderCursor,
  ControllerGetLength / SetTime, RenderFullscreenTexture.
- **Start-up order (fixed)**: the PC's WinMain (0x40add0) runs GameEngine::Initialize (system
  script, then SetProjectScript: _project.lua) and then *queues* `_boot.lua` as a LoadScript.
  GameEngine::Loop (iPad 0x3364b8) runs PlaybackControllers, ..., **Scene::UpdateScenes,
  Agent::SetupNewAgents, SaveLoadManager::Update (NewGame), ScriptManager::Update (a queued load:
  Initialize + DoLoad, then the threads)**, ..., Trigger::UpdateTriggers, Render; splash screens
  while the engine state is below 2 (the PC's frames 1-150). So the scenes queued by the system
  script open, and their init functions run, before the boot script restarts Lua. The port did
  it the other way round and ran _boot.lua at once; now `ScriptManager::update` follows the
  Loop's order and script_run queues the boot script. Note: the oracle's "frame" counts Present
  calls - several Loop passes without a Present (the whole chain boot -> Legal at start-up) share
  one frame number.
  After the fix: 65 functions with the same count (was 46), the first 4,000 calls 90.7 % in the
  same order (was 86.5 %), 0 script errors; iPad: unchanged (9,000-frame new game, only the 2
  store-page errors). Next differences: the loading call (System_Loading ->
  RenderFullscreenTexture, PC at frames 151 / 152), button.lua:120 (AgentGetParent).
- **Referenced scenes (ported)**: an agent's data can live in a scene the opened scene references
  (ui_dialog.scene's agents have empty sets; ui_dialog_base.scene holds e.g. "Button - Attach
  Agent"). Scene::Initialize (iPad 0x32769c): the scene agent, then CreateReferencedAgents
  (0x327028: every AgentInfo of each referenced scene, the local one of the same name or a new
  one, created with the referenced set as parent; BuildDeepReferenceAgentParents 0x322f64 chains
  deeper references), then the other local agents. Now in World::open.
- **Shutdown (ported)**: ScriptManager::Shutdown (iPad 0x3b66c0, PC 0x51a2f0) runs
  "InputMapperDeactivateAll()" as a thread before every Lua restart.
- The loading call (System_Loading, `_system.lua:40`) runs as a new thread once per frame drawn
  while the PC loads: its count depends on disk speed; oracle_diff.py leaves those calls out
  (`--keep-timing` keeps them).
- State after these (2026-12-09): 0 script errors; 66 functions with the same count; the first
  650 calls (start-up, legal, menu) agree except RenderGetQualityLevels / RenderSetCurQualityLevel
  (the PC's saved preferences already hold a quality level). Open: the menu chore starts two
  SoundPlay threads during ChorePlayAndWait (chore events running Lua - chore playback); at the
  new game the PC runs the agent-setup callback (game.lua:473) 375 times, the port 360: 15
  agents fewer - which ones needs agent names in the logs (tables are logged as `table`); the
  dialog (DialogRun "cs_demoOpening", handled separately).
- **Agent names in the logs**: both loggers write an agent's table as `agent:<name>` (PC: the
  table's one full userdata -> ScriptObject, +0x34 the type = Agent's description 0x9257ec, +0x30
  the Agent, its name an MSVC string at +0x30; read with lua_next / lua_touserdata only, no
  allocation), and SceneGetAgents' result as the list of its agents' names.
- **Walk animators' shadow and look-at agents (ported)**: the 15 agents only the PC had were
  `<name>_shadow` and `obj_lookAt<name>` of the 8 characters: agents under
  module_walk_animator.prop get a WalkAnimator (OnSetupAgent iPad 0x2754ac), whose SetAgent
  applies "Eye Look-At Properties" (SetEyeLookAt 0x271e54) and "Shadow Properties" (SetShadow
  0x271920): each an agent from that property set, attached to the character.
- **Scene agent order (fixed)**: SceneGetAgents (PC 0x698d10) walks the scene's AgentInfo list -
  the file's order, not creation order. All 5 SceneGetAgents results of the opening are now the
  same agents in the same order as the PC's.
- State (2026-12-09): 0 script errors; 94.6 % of the first 4,000 calls in the same order (47
  differing stretches); everything up to the opening dialog (call ~3,260) agrees but for the
  known: render quality (environment), the menu chore's sounds, one Yield in directcontrol.lua.
  Then the PC runs DialogRun("cs_demoOpening") - dialogs are the next part to port.
- **Random numbers**: same seed on both sides (1262347264), but the PC's first RandomFloat is
  draw 253 of the sequence and the port's draw 5; all 220 PC values are in the sequence, in
  order, 164 consecutive - about 500 other draws happen between them (engine code calling
  rand(); not yet identified: hooking the PC's rand() in the oracle would show the callers).

Tables are logged as `table` only; naming script objects (agent / scene names) would make the
argument comparison much sharper.

## 3. Rendering
The same place and camera from the PC game (the proxy saves the back buffer: `shot N`, `snap`, `trace`) and from the
port (`render_shot`), compared by eye and by mean colours; the wiki page above has the details.
