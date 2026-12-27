# Tales of Monkey Island (Telltale, 2009) - reverse-engineering log

## Phase 0, day 1 (2026-12-08)

### Setup
- Read the documentation of an earlier port (`README`, `PROMPT`, `RECON`, `docs/plan`, `port-architecture`, `lua-vm`,
  `script-system`, `verification`, `vita-testing`) and the prompt file of a second earlier port.
- Layout as in the earlier ports: `src/engine` (C++17 here: the original is C++ and the
  reflection / handle system maps far better onto C++), `src/platform/{pc,vita}`,
  `tools/{formats,survey,ghidra,vita}`, `docs`, `tests`. Not in git: `disc/`, `exe/`, `pc/`,
  `ghidra/`, `out/`, `tmp/`, `third_party/`, build output, every game file type.
- Copied from an earlier port (its cleaned-up copy of that port's platform layer):
  `src/platform/` (platform.h, gfx_gl, gl_api, jobs, sound_mix, sound_echo, screen2d_gl,
  label/blur/glow/haze GL helpers, lang, `pc/`, `vita/`), renamed the earlier switch prefix -> `TOMI_*`, data
  root `ux0:data/tomi`, save folder `TOMI00001`. `sound_mix` still reads the Xbox XACT banks:
  its front end is replaced in Phase 3, the mixer itself stays. Tools: `un7z.py`, `video.py`,
  `demangle.py`, Ghidra dump scripts, Vita3K scripts, LiveArea / trophy tools.
- Tools checked: git 2.56, Python 3.12.10, OpenJDK 21.0.13, Ghidra 11.4.2, VitaSDK (zlib,
  vitaGL with PVRTC), MSYS2 UCRT64 gcc/cmake/ninja. No 7-Zip, no `strings` (not needed).
- Build: `CMakeLists.txt` (engine library + `ttarch_check`), builds on the PC (MSYS2) and the
  engine library cross-compiles with VitaSDK.

### Ghidra project (`ghidra/tomi_ios`, 224 MB)
- `tools/ghidra/import_ios.sh`: headless import of `exe/ios-ch1-1.1/MonkeyIsland101` as
  ARM:LE:32:v7, full analysis (11 min), then `ApplySymbols.java`: the Mach-O loader already
  names everything from the symbol table; the script created 722 functions analysis had
  missed (27,884 were there; all 28,606 function symbols now are functions) and tagged
  26,398 functions with their source file (565 files) - filter by tag in the Functions window.
- Decompiler warnings for NEON (`Qm0` varnodes) in ~30 maths functions: harmless for now.

### Archives (`tools/formats/ttarch.py`, `src/engine/ttarch.cpp`)
- The `.ipa` files and the chapter 4 / 5 iPhone "`.7z`" files are all **zip** archives.
  `disc/ios-ch1/Pack/` = `Payload/MonkeyIsland101.app/Pack/` (10 archives incl. German);
  `disc/ios-ch4/Pack/` (iPhone chapter 4, 14 archives).
- Format v8/v9 worked out from the files (docs/formats.md 1). Key points: file tables are in
  clear (info_mode 0); "compressed" archives (files_mode 2) deflate both the table and the
  data in 64/128 KB chunks (raw deflate). No Blowfish needed for chapter 1, iPad or PC.
  Exception: PC chapter 4's archives have info_mode 1 (encrypted table).
- `ttarch_check` (C++) reads all files of all chapter 1 archives of both builds: iPad 15,199
  files (7 English archives + the German data archive), PC 12,172; 0 failures.

### File types (chapter 1)
iPad: `.anm` 4,733, `.chore` 1,908, `.vox` 1,646, `.d3dtx` 1,259, `.d3dmesh` 746, `.prop` 744,
`.aud` 261, `.lua` 100, `.ptable` 74, `.skl` 64, `.t3fxb` 55, `.scene` 52, `.dlg` 28, `.wbox` 26,
`.style` 21, `.imap` 14, `.font` 4, `.langdb` 3, `.dlog` 2, `.landb` 2 (+ .log, .aam, .txt).
PC: same families; `.lenc` 69 (encrypted scripts) instead of `.lua`; more `.aud` (1,501: voices
are `.aud` there, `.vox` 410), 1,124 `.t3fxb` (D3D shader variants), 357 `.d3dmesh`.
Everything except scripts is a meta stream (`ERTM`).

### Meta streams (`tools/formats/metastream.py`)
- Header: `ERTM`, class count, `(u64 CRC64 of lower-case type name, u32 version CRC)` each.
  CRC-64/ECMA-182 of the plain C++ name (`scene`, `scene::agentinfo`) - confirmed on a scene:
  all 7 classes resolved from names harvested out of the iPad symbol table.
- `tools/survey/meta_compare.py`, iPad Ch. 1 vs PC Ch. 1: 117 types same version, 10
  different (mesh / vertex / index buffers, T3Texture, shader binaries, ActingPalette*),
  28 iPad-only (`.dlog`/`.landb` dialog + language databases, bone / skinning entries, GL
  shader data), 2 PC-only. => core game data formats are shared; render and dialog-db differ.
- iPad Ch. 1 vs **iPhone Ch. 4**: `Animation`, `Chore`, `ChoreResource` (and render types)
  have different versions -> chapter 4's data needs the iPhone branch's serializers.

### Scripts and the Lua VM
- iPad scripts are plain Lua 5.1 bytecode (`\x1bLuaQ`), not encrypted, **lua_Number = 4-byte
  float**. First disassembly was nonsense: **opcodes are renumbered** - `luaP_opmodes`
  (0x5482b0) has 45 entries = the stock 38 in stock order + 7 dummies (TT 0, 8, 13, 15, 26, 35,
  41); `luaV_execute`'s switch (`op-1 <= 43`) sends all dummies to the default case.
  `tools/formats/luac51.py` disassembles all 100 scripts cleanly (48,825 instructions, no dummy
  used).
- VM: all 28 Lua 5.1 source files with stock names (570 functions). Only non-stock function:
  `luaV_equalval` (0x11e08) wraps `orig_luaV_equalval`: different types + first operand a
  table with `__eq` -> calls `__eq`. => stock Lua 5.1.4 + float numbers + renumbered opcodes
  + this change (docs/lua-vm.md).

### Script API registration (`tools/survey/lua_reg.py`)
- No data table: each API function is registered by a static initialiser calling
  `LuaFunctionRegObject(collection, fn, "Name")` (0x3317c). Following the PC-relative
  `ldr/add pc` pattern (and `ldr rX,[pc,rY]` for the collection's GOT entry) over all of
  `__text`: **896 registrations, 0 unresolved, 48 collections** (first pass that only read the
  code right after each constructor stub found 709: some initialisers are elsewhere).
- Crossed with chapter 1's bytecode (`luac51.py usage`): **326 functions referenced**, 3,584
  references; top: AgentHide 218, AgentFind 178, PropertyCreate 169, InputMapperAddEvent 122,
  PropertySet 113. ~25 names the scripts reference are not registered (tool-only).
  docs/script-api.md.

### Textures
- iPad `.d3dtx` embed PVR v2 images: 1,129 PVRTC 2 bpp, 130 PVRTC 4 bpp, 4 RGBA4444 in
  chapter 1. vitaGL defines `GL_COMPRESSED_RGBA_PVRTC_{2,4}BPPV1_IMG`: upload as is.

### Code size (`tools/survey/modules.py`)
~5 MB of ARM code; by area see docs/port-architecture.md. The reflection/meta area alone is
1.15 MB of template instances.

### PC executable (oracle)
`MonkeyIsland101.exe`: MSVC, built 2011-01-21, image base 0x400000, relocations, not packed.
Imports `Direct3DCreate9` (d3d9.dll), D3DX9_41, 46 FMOD Ex C++ methods (fmodex.dll),
DirectInput8. Oracle route: proxy `d3d9.dll` (docs/verification.md).

### Decisions
- Data: **iPad data** for chapters 1, 2, 3, 5 (docs/plan.md). Chapter 4: decide in Phase 4.
- Lua: link stock 5.1.4 with renumbered `lopcodes`, float `luaconf`, the equality change.

## Phase 1, day 1 (2026-12-08, continued)

### Lua 5.1.4 downloaded
`third_party/lua-5.1.4.tar.gz` from lua.org, 216,679 bytes, SHA-256 b038e225...af3a (the
published checksum). Vendored into `src/lua/` (MIT) with the game's changes, all marked `TOMI:`.

### Meta-stream bodies: the class schema by emulation
- Decompiled `MetaStream::Open/ReadData/BeginBlock/EndBlock/serialize_String`,
  `Meta::MetaOperation_Serialize` (generic), `PropertySet`, `Scene`, `Symbol`, `HandleBase`,
  `DCArray`, `Map`, `List`, `SArray`, `DebugString`, `Vector3`, `Quaternion` serializers
  (`tools/ghidra/decomp.sh` -> `out/decomp/*.c`). Rules in docs/formats.md section 2.
- Member lists are built at run time by straight-line code (`T::InternalGetMetaClassDescription`
  fills static `MetaMemberDescription`s), so `tools/ghidra/DumpMetaDescs.java` **runs each builder
  in Ghidra's p-code emulator** with calls stubbed and reads the result: 543 classes, 1,670
  members (name, type, flags), the class-specific operations; a second pass runs all 631
  `MetaClassDescription_Typed<T>::GetMetaClassDescription()` for the type flags (`int` 6,
  `String` 4, `Ptr<T>` 1 via `PtrBase_GetMetaClassDescription`). 0 failures.
  Emulator pitfalls (Ghidra 11.4.2): ISA-switching `bx`/`blx`/`pop {pc}` throw "emulator is not
  STOPPED" -> handled by hand; conditional returns (`popne`) need the condition evaluated.
- Of the ~45 classes with their own Serialize that Ch. 1 data uses, most are "generic +
  bookkeeping" (ChoreAgent, DialogItem, Font, T3IndexBuffer, DlgNode, LanguageDB ...); only
  the math types (raw floats), containers, PropertySet and Scene read differently so far.
- Facts found on the data: every Symbol is followed by a DebugString (u32 length, 0);
  PropertySet value types are named by CRC64 of Telltale's spelling *without* `std::`
  (`Map<String,String,less<String>>`); `SoundReverbPreset` is a 4-byte enum.
- Result: `tools/formats/metaread.py` and `src/engine/meta/meta.cpp` parse **all 52 scenes and
  744 property sets of Ch. 1 with every byte accounted for** (`meta_check`, 0.3 s).

### Lua VM
- `luaV_tostring` prints `"%.14g"` of the float promoted to double (so 0.1 -> "0.10000000149012");
  `luaO_str2d` uses strtod then float: exactly stock Lua with `LUA_NUMBER float`.
- `equalobj` calls `luaV_equalval` without a type test (OP_EQ at 0x12fa0 calls it directly).
- The PC test build is 64-bit: string lengths in compiled chunks are read as 32-bit there.
- `lua_check`: **all 100 scripts load and `lua_dump` gives back the original bytes**.

### Script host (ScriptManager, iPad GameEngine/ScriptManager.cpp)
- `Initialize` 0x3b6c50: `luaL_openlibs`; `_ALERT` and **`error` = LuaAlert (error() reports and
  goes on, it does not throw)**, `print` = LuaOutput; the 48 API collections; a few one-line Lua
  helpers (ttCreateCoroutine = coroutine.create etc.); metatables for PropertySet (__index /
  __newindex), Symbol (__eq), garbage-collected script objects; globals `loaded`,
  `sceneOpenedFromTool`.
- `luaL_loadfile` is replaced (`ttg_luaL_loadfile` 0x3b5bac): file from the resource system, or
  `<name>.lenc` decrypted with Blowfish; `require` has only preload and `loader_TT` (file name =
  module name). `LoadScript(name)` sets a pending name; the next `Update` re-initialises the
  whole Lua state and runs it (`DoLoad` 0x3b5348).
- Threads: Lua coroutines; ScriptObject state +0x1c: 2 sleeping, 3 ready, 4 dead. `ThreadStart`
  runs the new thread at once until its first yield (`CreateThreadPart2`); `Update` resumes
  ready threads and sleeping ones whose timer ran out or whose wait handler says so.
- Scenes: `SceneOpen(name [, func [, arg]])` 0x3995cc only records the request (scene file,
  script string `func()` / `func("arg")` / `<scene>()`); `Scene::UpdateScenes` 0x327ca4 then shuts
  all scenes down, loads the scene, `Scene::Initialize`, executes the script string, calls
  `EngineOnSceneOpenFinished(scene)`, preloads. `SceneAdd` goes through a second list.
- `tests/script_run`: `_boot.lua` -> `require("cms_ui_main.lua")` runs; first unported calls:
  Load, EngineAddOnAgentSetupCallback, InputMapperActivate, PlatformGetLaunchURL, **SceneOpen**.

## Phase 1, day 2 (2026-12-08, continued): scenes, agents, properties

- **Script objects** (ScriptObject::AllocTable 0x34f1c / PushTable 0x350a0): one Lua table per
  engine object, `table.__ScriptObject` = userdata -> the object; agents' tables also hold
  `mProps` (their property set object, with the PropertySet metatable: `__index` / `__newindex`
  read and write keys, ScriptManager::PropertySetIndex 0x3b3cf8). Symbols are objects with an
  `__eq` that also takes strings - which is why Telltale changed `luaV_equalval`.
- **PushObject** (0x3b15f4): int/float -> number, bool, String -> string, Symbol -> object,
  Vector2/3 / Color / Polar / TRange -> tables, handles -> resource objects, containers (class
  flag 0x100) -> container objects. **SetPropertyValue** (0x3b2d50) converts to the type of the
  existing key (found here or in a parent).
- **Agents** (Scene::Initialize 0x32769c, CreateAgentFromAgentInfo): a run-time property set whose
  parent is the AgentInfo's set from the scene file (whose parents are the .prop files); agents
  marked "Scene: Transient" are skipped. Agent names are global. Property keys like that are
  global Symbols built from strings at start-up: `tools/survey/symbol_globals.py` recovers 274.
- **Preferences**: `prefs.prop` over every `prefs_*.prop` (CreatePreferences 0xd6d78). Its
  "LUA System File" (`_system.lua`, in prefs_general.prop) runs after every Lua restart
  (SetSystemScript 0x3aea84) and loads all shared scripts.
- **Booleans in meta streams are the characters '0' / '1'** (MetaStream::serialize_bool 0xb72a0);
  the first reader read every stored false as true. Fixed; every bool in Ch. 1 data is '0'/'1'.
- **Chores**: the header (name, flags, mLength, counts, editor props, scene file, dependencies)
  reads; resources/agents (ChoreResource has its own 2 KB serializer) not yet. Controllers are
  clocks over mLength for now, so ChorePlayAndWait waits the right time.
- **NewGame(script.lua)** (SaveLoadManager::Update 0x339d1c): closes all scenes and controllers,
  restarts Lua, runs the script. `Game_New()` -> `NewGame(Game_GetFirstScript()..".lua")`.
- Headless run (`script_run ... -f 3000 -x "300:Game_New()"`): boot -> CMS -> legal screen ->
  Episode_Boot (logic + UI scenes) -> menu; then a new game opens **adv_ocean_demo.scene (347
  agents)** and 12 UI scenes, and its intro scripts run (fades, animations, agent creation).
  Errors left come from functions not ported yet; the next list: ControllerFadeTo, PreLoad,
  AgentCreate, PlayAnimation, cameras, text, HTTP (the iPad store page: to stub as offline).

Approximations in place (marked in the code, to replace with the real systems):
AgentGetWorldPos returns the scene start position; AgentGetScreenPos the screen centre; the
cursor sits in the middle; RandomInt/Float use rand(); Save keeps sets in memory; dialog,
subtitle and property-key callbacks are stored but not called; referenced scenes' agents are
not merged yet.

## Phase 1, day 3 (2026-12-09): the opening runs without script errors

- More API: ControllerFadeTo / Find / SetName and flags, PlayAnimation (controller over the .anm's
  mLength), AgentCreate (Scene::CreateAgent; bottom scene by default), PreLoad, TypeName (engine
  class names for objects: `toScene` relies on "Handle<Scene>"), file-name helpers,
  ResourceGetName, AgentAttach (parent name only), SceneGetActiveSceneNames / BottomScene,
  AgentGetAnglesTo, AgentGetForwardVec, offline HTTP (nil), IsRegistered (true).
- **Property-set names**: a string argument gets the extension .prop
  (GetResourceHandle<PropertySet> 0x3503c4): `PropertyGet("ui_item_breathMints", ...)` reads
  ui_item_breathmints.prop. Agents' run-time sets are named `"<scene>:<agent>" Runtime Properties`
  (Scene::GetRuntimePropertiesName 0x322528).
- **Agent transforms**: position / rotation from "Scene: Start Position" / "Scene: Start Quaterion";
  AgentGetAnglesTo (0x34f9f4) = Polar of the target in the agent's frame (Polar::Polar 0x11d358:
  theta = atan2(x, z), phi = -asin(y)), in degrees (57.29578 at 0x34fc60). `src/engine/math/vec.h`.
- Thread errors now carry a short call stack; `script_run` lists live threads and where they wait.
- Headless new game (`script_run ... -f 9000 -x "300:Game_New()"`, 5 minutes): the prologue runs
  through Game_StartScene into the gameplay loop (direct control, look-at, hints, selection screen)
  with **no script errors** except the iPad store page (offline, expected). What it calls that is
  missing is now the camera system (SceneGetCamera, SceneGetSelectableAgentsInCamera: every
  frame) and the dialog system - both Phase 2 work.

More approximations (marked in the code): SoundPlay is silent and finishes at once;
DialogExists is false, DialogGetText ""; TextGetLineHeight 0.04; AgentAttach keeps world positions.

## Phase 1, day 3 (2026-12-09, continued): chores, animations, skeletons parse completely

- Decompiled (iPad): Animation::MetaOperation_Serialize 0x1f139c, the values' SerializeIn
  (CompressedTransformKeys 0x1fdb08, CompressedQuaternionKeys2 0x1fc394, CompressedVector3Keys2
  0x1feecc, CompressedPhonemeKeys 0x1fb92c, CompressedVertexPosition/NormalKeys 0x200630 / 0x1ffc2c,
  CompressedTimeKeys 0x1fd590, CompressedKeys<T> 0x42f52c ... 0x444f7c), KeyFramedValueSerializer
  0x1f7248, SingleValue<T>, SingleVector3Value 0x2014f4, ChoreResource 0x2113e0, ChoreAgent
  0x20b714, DependencyLoader<true> 0xbe5e0 + ReadHeapObjPtrToBase<DCArray<String>> 0xb7744,
  Procedural_LookAt 0x1f7880 (= Animation's serializer), MetaClassDescription_Typed<Skeleton> 0x64bf0.
  Layouts in docs/formats.md 2.1.
- Findings: every Ch. 1 `.anm` is Animation version 4 (values grouped by class with a u16 count and
  u16 flags per class, then per-value flags and names); ~95% of values are CompressedTransformKeys
  and SingleValue<Transform> (bit-packed key buffers, not decoded yet). Chores' control animations
  use KeyframedValue<T> (generic layout). 844 chore resources embed a Procedural_LookAt. No Ch. 1
  chore has a dependency list. **CompressedKeys<bool> stores raw bytes 0/1** (not '0'/'1').
  **PropertySet flag 0x400**: a second, discarded PropertySet follows the keys inside the block
  (this was the last unread data in chores). Skeleton's one member (DCArray<Skeleton::Entry>) is
  set up inline in its description getter, so the schema dump has no members for it.
- Result: `metaread.py check ... --ext .chore,.anm,.skl` and `meta_check ... -e .chore,.anm,.skl`:
  **all 1,908 chores, 4,733 animations and 64 skeletons parse with every byte accounted for**
  (scenes / props unchanged). C++ in `src/engine/meta/meta_anim.cpp` behind one hook in
  `MetaReader::read`.
- Cost (PC, release, data archive, best of 5): full parse of all chores ~1.0 s (~0.5 ms each,
  largest file 200 KB), header only ~0.01 ms each; all animations ~0.18 s (~0.04 ms each).
  So `World::play_animation` now parses the whole .anm, `World::chore_length` keeps the header
  (`parse_head`) until something uses the resources. Most of the chore time is MetaValue tree
  building (a std::string type name per value): worth a leaner structure before the Vita.
- Checks: lua_check 100/100; headless new game (`script_run ... -f 9000 -x "300:Game_New()"`)
  output identical to before.
- Tools: `TOMI_ROOT=<repo>` lets `metastream.py` / `metaread.py` run from a git worktree
  (which has none of the git-ignored `out/`, `disc/`). `meta_check -head` times the header-only path.

## Phase 1, day 3 (2026-12-09, continued): compressed transform keys decoded

- Disassembled (the decompiler garbles the VFP maths) CompressedTransformKeys::ReadBlock 0x1fd870,
  Initialize 0x1fda08, ComputeValue 0x1fdd88, DecompressSample 0x1fd7c0 (-> CompressedQuaternionKeys2
  0x1fc1bc / CompressedVector3Keys2 0x1fed48 DecompressSample), CompressedTimeKeys Initialize /
  Advance / DecompressSample, DecompressBounds 0x1f71d0, Transform::operator+= 0x1fe500. Constants
  read from the binary: kMaxBounds tables (0x54acf4, 0x54ad10), start values Transform::kIdentity /
  kZero, times start at -1/30 with step 1/30. Format in docs/formats.md 2.2.
- The scheme: per-block quantised deltas (optionally second-order: the samples change the step),
  added to the previous key, quaternion renormalised each key; time keys the same in 1-D.
- `tools/formats/animkeys.py` (Python) and `src/engine/anim/compressed_keys.cpp` (C++) decode all
  78,004 CompressedTransformKeys values of Ch. 1 (3.5 M keys): every bit of every buffer used,
  times monotonic, last key within 0.01 s of mLength; C++ and Python checksums agree to 4e-9.
  Decoding everything takes ~0.3 s on the PC (`meta_check ... -e .anm -keys`).
- Observations: position keys are mostly constant per bone with lengths near 1 (e.g. the root at
  y 0.98) - how they relate to the skeleton's mLocalPos / translation scales is not checked yet;
  164 of ~680k sampled keys have a pre-normalisation quaternion length far from 1 (coarse 1-bit
  samples overshoot; the direction is what the game keeps, and so do we). Interpolation mode 1 on
  all but 6 values.
- Not done yet: CompressedQuaternionKeys2 (none in Ch. 1 .anm) and the sampling between keys
  (Catmull-Rom with the 2-bit modes, AnimBlend) - for the animation system.

## Phase 1, day 3 (2026-12-09, continued): phoneme and Vector3 keys decoded

- Disassembled CompressedPhonemeKeys (Initialize / ReadBlock / ComputeValue / DecompressSample) and
  CompressedVector3Keys2 (Initialize / ReadBlock / ComputeValue); the phoneme name table comes from
  the static initialiser 0x1b2dc (13 Symbols: AA EE I O U MM FV TH LL NN SH Default Neutral).
- Vector3 keys are the transform scheme with 3 components (start Vector3::Zero, own kMaxBounds);
  Ch. 1 uses them as scale tracks. Phoneme keys are absolute per key (phoneme index, fade in,
  hold, fade out, contribution), with a raw float bound per block; ComputeValue takes the key
  whose time is current. Fade times come out in whole 1/30 s steps; hold is 0 in what we looked at.
- `animkeys.py` and `compressed_keys.cpp` (the transform and Vector3 decoders now share one
  delta-key routine) decode all 27 Vector3 values (285 keys) and 1,629 phoneme values (36,064 keys):
  every bit used, every phoneme index valid, C++ and Python checksums equal. Phoneme counts:
  NN 6,652, AA 5,722, I 4,719, Default 4,375, MM 3,609, EE 2,862, ... Neutral 9.
- Lossy time coding: 51 phoneme tracks step back by up to 5 ms at their start; `meta_check -keys`
  allows 10 ms. 9 `*_face_default.anm` are single-key poses at time 0.

## Phase 2 start (2026-12-09): nodes and cameras

- **Maths** (`src/engine/math/vec.h`), all decompiled: Hamilton quaternion product (0x8d4b0);
  vector rotation = the standard q v q* matrix (0x11d79c), inverse for operator/; Transform a*b =
  (a.rot*b.rot, b.rot(a.trans)+b.trans) (0x8e14c); node global = local * parent.global
  (Node::CalcGlobalPosAndQuat 0x8e870); Euler <-> quaternion (SetEuler 0x11da78 / GetEuler
  0x11db60, singular at |xy+zw| > 0.499); Polar (0x11d358).
- **Nodes** (`src/engine/scene/node.cpp`): agents have a local transform and a parent; attach with
  or without keeping the world transform (Node::AttachTo 0x320f10), set world position / rotation.
  Scene agents attach as "Scene: Attached" / "Scene: Attach Agent" say, at setup.
- **Cameras**: agents under module_camera.prop get a camera (Camera::OnSetupAgent 0x8d2a8) with
  "Field of View" (degrees for a 4:3 picture: vertical = fov / 1.3333, GetAdjustedFOV 0x89dc4),
  "Clip Plane - Near/Far"; "Camera Push" puts it on its scene's camera list; the view camera is the
  front of that list (Scene::GetViewCamera 0x3247dc); CameraPush / Pop / Activate.
- **Projection** (Camera::WorldPosToViewportPos 0x8a900): p in the camera's frame (z forward);
  f = (h/2) / tan(vfov/2); screen x = (w/2 - f x/z) / w, y = (h/2 - f y/z) / h, z = depth.
  Logical viewport 1024 x 768 (the iPad's) until the renderer has its own.
- **Selectables** (luaSceneGetSelectableAgentsInCamera 0x39cb44): agents under
  module_selectable.prop with "Game Selectable", box "Extents Min/Max", not hidden, box inside the
  camera's frustum (a conservative 6-plane test in place of Camera::Visible's planes).
- API (`src/engine/script/api_node.cpp`): Agent Get/Set Pos, WorldPos, Rot, WorldRot, Forward/Up
  vectors, AnglesTo, Attach/Detach/GetParent/GetAttachments; SceneGetCamera, AgentGetCamera,
  CameraPush/Pop/Activate/GetFOV/SetFOV/GetScreenPosFromWorldPos, AgentGetScreenPos,
  AgentIsOnScreen, SceneGetSelectableAgentsInCamera, GetViewportDimensions.
- Check: a camera with an authored placement (cam_nav_GuybrushShipMidLeft) sees Guybrush at screen
  (0.47, 0.54), 21 m ahead, 1 degree off axis - conventions confirmed on real data.
- **Found**: most cameras of the opening are navigation cameras (cam_nav.prop) placed by a chore
  (a key holding AnimOrChore "cam_nav_<...>.chore"; NavCam.cpp), their stored start transform is a
  placeholder. Exact camera placement therefore needs chore playback (the chore/animation reader
  work was done in a parallel branch) and NavCam.
- Headless run: no API function left unported except SaveGame; the remaining marked
  approximations are dialog, sound and text metrics.
- Ghidra allows one user per project: parallel runs use copies
  (`TOMI_GHIDRA_PROJECT=<copy> tools/ghidra/decomp.sh ...`; one such copy:
  `ghidra/tomi_ios_cam`, 224 MB).
- Open: Vector3::Forward / Up are set at start-up (bss); taken as (0,0,1) / (0,1,0) - consistent
  with Polar and the projection check. AgentAttach's default for "keep world transform" (false
  here), CameraActivate's exact effect on the list, skeleton-node arguments of the rotation calls.

## Phase 2 (2026-12-09): walking

- **.wbox** (WalkBoxes): parses generically (mName, mTris: verts, 3 edges {mV1, mV2, mEdgeDest,
  mEdgeDestEdge, mEdgeDir, mMaxRadius}, mVertOffsets / mVertScales into mNormals, mVerts, mNormals).
  In memory each edge also has a flags word (bit 1: has a neighbour; computed at load); triangle
  flags 0x20/0x40 = disabled, 0x10 = visited during a search.
- **Algorithms** (`src/engine/scene/walkboxes.cpp`): GetPointOnTri 0x3132a8 (corners pulled inward
  by normal[offset] * scale * radius; point snapped onto the plane; inside unless
  cross(edge, p - a) . n < -1e-5 for an edge; nearest edge point otherwise),
  GetTriangleContainingPoint, GetPointOnWalkBoxes, GetGatePoint 0x313a98 (edge shrunk by the radius,
  the point nearest the start-goal segment, SegSegNearestPoints), FindPath 0x314170 (A* over
  triangles through gate points, g = distance so far, h = distance to the goal; fallback to the
  reachable triangle nearest the goal). The search order (SearchElement::Compare) is taken as g+h.
- **Walking** (`src/engine/scene/walking.cpp`): the scene's walk boxes from its scene agent's
  "Walk Boxes" (SceneSetWalkBoxes changes them), an agent's own "Walk Animator - Walk Boxes" first;
  PathAgentTo makes a path and a "<agent> - path mover controller" that stops on arrival; the
  agent moves along the path and faces along it (yaw). Speed: the original uses the walk
  animation's motion (PathMover::PeriodicCall 0xc4aa8, WalkAnimator) - here 1.2 m/s times the speed
  scale until animation exists; the walker radius 0.25 m stands in for the PathTo object's.
- API (`src/engine/script/api_walk.cpp`): SceneSetWalkBoxes, PathAgentTo / ToAndWait / IsPathing /
  Stop / Get/SetSpeedScale / GetPathDistanceRemaining / GetWalkBoxes / FacePos / FaceAgent /
  GetUsePosition, WalkBoxesPosOnWalkBoxes / EnableAll / DisableTri / Disable/EnableAreaAroundAgent.
- Checks: `tests/walk_check` - 200 random paths in each of the 26 Ch. 1 walk-box files (5,200):
  all found, all corners and segment midpoints on the walk boxes. In the opening scene Guybrush
  walks 2.9 m to a point snapped onto obj_shippirateb.wbox, faces along +x, and the waiting script
  resumes on arrival.
- Approximate (marked): walk speed and radius, use position distance, the area-around-agent test
  (corners within a radius instead of the agent's box), facing yaw only, no path smoothing beyond
  the gate points (the original may refine in PathMover).
## Phase 1, day 3 (2026-12-09, continued): dialog and language data

- **Extensions are the other way round from what the tools assumed**: in this build `.dlg` files
  are **DialogResource** (the dialog system the game's 26 dialogs use; scripts pass names like
  `"ui_text.dlg"`) and `.dlog` files are **Dlg** (the newer node system; only `cms.dlog` and
  `bttf.dlog`). Read from the class table of every file. `.landb` = LanguageDB (with the two
  .dlog), `.langdb` = LanguageDatabase (english / german / russian).
- Decompiled the Serialize of DialogResource, DialogBase, the Dialog* elements, Dlg,
  DlgChildSet, DlgConditionSet, DlgObjectProps(Owner), DlgVisibilityConditions, DlgNode,
  DlgNodeExchange, DlgNodeChore, Rule, Rules, NoteCollection, Note, LanguageDB,
  LanguageDatabase, LanguageResource, LanguageResourceProxy, TaskOwner, StyleGuideRef, plus
  ReadDialogElems / ReadHeapObjPtrToBase / DlgObjectProps::Serialize. What reads more than the
  members is in docs/formats.md 2; the rest is generic + bookkeeping.
- Three types have no member list in the schema dump (their description is built inline in
  `MetaClassDescription_Typed<T>::GetMetaClassDescription`): UID::Generator (int), DlgObjID
  (Symbol), LocalizeInfo (Flags). Added by hand.
- Readers: `tools/formats/metaread_dialog.py` and `src/engine/meta/meta_dialog.cpp` (one hook in
  `MetaReader::read`). **All 28 .dlg, 2 .dlog, 2 .landb, 3 .langdb of chapter 1 parse with every
  byte accounted for**, in Python and in `meta_check`. 490 elements carry a Rule; notes
  (editor comments with author and date) are stored in the shipped files; no style guides.
  2,322 of the 2,324 text ids the .dlg files use are in english.langdb.
- Text: DialogText / DialogItem hold a LanguageResourceProxy (mLangID); the text comes from the
  **game language database** (LanguageDatabase::shLangDb; preference "Game Language Database" =
  english.langdb in prefs_language.prop), refreshed on each read (RefreshFromDB). DialogGetText
  then strips `[director's comments]` and `{acting commands}` (DialogUtils::RemoveAllComments,
  unless the preference "Strip director's comments" is false); 1,360 of the English lines have
  one. Global strings found with a String::String(char const*) variant of
  `tools/survey/symbol_globals.py`.
- Runtime: `src/engine/dialog/` (store: resource -> dialogs, solo items, texts by name;
  language databases by id) and `src/engine/script/api_dialog.cpp`: DialogExists, DialogGetText,
  LanguageGetCurLanguage, LanguageSetDatabase from the iPad functions. Their approximations are
  gone, except: **DialogExists(res, name, true) counts a solo item as visible** - the real test
  (DialogItemInstance::IsVisible 0x29e08c: instance property "dlg visible", current exchange,
  dependent branch, the item's Rule against the game logic) needs the dialog runtime.
- Headless new game (`script_run ... -f 9000 -x "300:Game_New()"`): no new script errors (the 2
  left are the offline store page). Since DialogExists now finds the items, the scripts go on to
  **DialogRun (35 calls) and DialogWait** - the dialog runtime is next; also
  PlatformRatingSetStrings / Parameters (after DialogGetText returns text).

## Phase 1, day 3 (2026-12-09, continued): running dialogs (solo items), rules

- **DialogManager** (0x2a3268 RunDialog, 0x2a41f8 PeriodicCall, 0x2a2974 ExecutePeriodic):
  DialogRun only queues an instance and returns its id; once a frame PeriodicCall updates the
  running instances, retires finished ones (dialog end callback when the item is "spoken") and
  starts the queued ones (begin callback; the dialog, then the solo items). Only one *dialog*
  (with branches) at a time; any number of solo items. DialogWait sleeps the thread until the
  instance exits (ScriptObject::SetDialogWaitingOn).
- **A solo item runs one exchange per run** (DialogItemInstance::Run 0x29e8bc): visible? ->
  item begin callback, background chore, enter script, the current exchange (begin callback,
  "used exchange" bookkeeping, enter script, its chore as a PlaybackController). The chore's
  end completes it (exchange end callback); the next PeriodicUpdate exits it (Exit 0x29d944:
  exchange rule actions + exit script, AdvanceToNextExchange, item rule actions + exit script,
  item end callback). An exchange without a chore shows its text (DisplayTempSpokenText).
- **AdvanceToNextExchange** (0x29cae0) by mPlaybackMode: 0 next visible, wrapping; 1 next visible,
  stop at the end; 2 as 1 then hide the item; 3 shuffle (start over when all played); 4 shuffle
  all but the last, then the last; 5 shuffle once then hide. Ch. 1 items: 711 mode 0, 87 mode
  1, 9 mode 2, 9 mode 3.
- **Which GetSoloItem**: the bool argument was lost by the decompiler; read from the call sites'
  ARM code: RunSoloItem passes true (first *visible* item of the name), DialogManager::RunDialog
  and ExecutePeriodic pass false (first by name). It matters: `demo.dlg` has four items named
  `ship_chatter`, told apart by their rules.
- **Rules** (Rule::TestConditions 0x331f8c, LogicGroup::Test 0x33178c, LogicItem::Test 0x331350,
  PerformActions / Perform 0x3323d4 / 0x330d3c): a LogicItem is a property set of expected values
  for "Game Logic" (the game logic properties) or an agent's run-time properties; a key the
  target lacks fails, mKeyNegateList inverts; operator 1 = all, 2 = any; a group without items
  tests its nested groups. Actions set keys the target already has. Ch. 1 rules use only
  equality (no comparisons, no add/subtract actions).
- **Game logic properties** (GameLogic.cpp): "runtime_game_logic.prop" until `logic.lua` calls
  `GameLogicSetAgent(AgentFind("logic_game"))` - then the logic_game agent's properties (parents
  logic_game_demo.prop, logic_game_hints.prop ...). GameLogicSetAgent was a no-op; ported.
- Port: `src/engine/dialog/dialog_manager.cpp` (DialogSystem), `logic.cpp`; API in
  `api_dialog.cpp` (DialogRun, Wait, IsRunning, IsSoloItemRunning, Stop, StopAll,
  GetCurPlaybackController, DialogUISet*Callback, DialogSetExchangeRepeatedCallback,
  GameLogicSetAgent). DialogExists now tests visibility for real.
- Headless new game: the opening cutscene (`cs_demoOpening`) and 14 `ship_chatter` runs play
  their chores; ship_chatter resolves to the item whose rule holds and its shuffle visits a new
  exchange each time. No new script errors.
- Not yet: dialogs with branches and choices (they end at once, noted as a stub), text display
  for exchanges without a chore (done at once, noted), subtitles, background-chore hand-over
  between items, saving dialog state; the item state's initial exchange index is assumed 0
  (DialogItem's default properties are made in code, not read).

## Phase 1, day 3 (2026-12-09, continued): dialogs with branches and choices

- **DialogDialogInstance** (Run 0x28aaf0, PeriodicUpdate 0x28b0f4, PopAndContinue 0x28abcc): a
  stack of branch instances; it starts with the branch DialogRun names, else the one named
  "start" (DialogDialog::GetStartBranch 0x289034). After the top branch's update: exit mode 2
  ends the dialog, another exit mode or a finished branch pops (the one below resumes), a
  branch link pushes the named branch (unknown name: pop).
- **DialogBranchInstance** (Run 0x286084, Exit 0x285d78, PeriodicUpdate 0x286bb8): first time
  through, items with mbResetCurExchangeOnBranchReEntry get their exchange state reset, then
  the branch begin callback and enter script; the first visible enter item runs once; after it
  the visible non-fallback items become the choices and the new-choice callback runs
  (DialogInstance::CallInputCallback -> DialogUI::DisplayDialogOptions). No choice: Exit - the
  exit item once, then exit script, branch end callback, left with the item's exit trigger.
  When an item ends: exit trigger -> leave; branch link (the exchange's, else the item's) ->
  jump; after the exit item -> leave; otherwise the branch runs again (new choices).
- Choice texts (GetItemInGameDisplayText 0x29f354): the current exchange's display text if it
  has lines (or with DialogSetAllowDispTextForEmptyExchangesBehavior) and is not empty, else the
  item's; the first line = the current exchange's first DialogLine (mElems of type 1).
- DialogSet*Behavior functions set bits of the manager's flags, read from their `orr`
  instructions: 1 enter item regardless of visibility, 2 items count as run even when hidden,
  4 background chores v2, 8 display text for exchanges without lines.
- DialogGetSoloItemUserdata uses GetSoloItem(name, true) (from the call site's instructions).
- Checked headless: `DialogRun("flotsambeach_guybrush_mcgee.dlg", "McGee")` plays the enter
  item, offers 4 choices with their English texts; after "What happened to your legs?!" the
  rules open "The Marquis De Singe cut off your legs?" and "You don't look so good."; "So
  long." plays the exit chore and ends the dialog. The plain new-game run is unchanged.
- Not yet: fallback items (none in Ch. 1), DialogContinue / DialogJumpToBranch (unused by Ch. 1
  scripts), choice names (items have no mName; the original may use the editor name),
  PrepForJump's details.

## Phase 2 (2026-12-09): subtitles

- Merged `main` (chore / animation readers, nodes, walking) into the dialog branch: subtitles need
  the chores' resources.
- **Where lines come from**: an exchange chore holds a ChoreResource whose object is
  `"<id>.langres"` (a Handle<LanguageResource>: line `<id>` of the game language database), with
  its time block(s), flags (0x100 / 0x200: begin / end a subtitle sequence) and a contribution
  curve (1 over the block).
- **LanguageResource::MetaOperation_AddToChoreInst** (0x3c09c8): at Chore::CreateInstance each
  such resource gets a Subtitle bound to the resource's playback controller, tagged with the
  dialog instance that is starting the chore (DialogManager +0x68, set by DialogItemInstance::Run
  just before), plus the lip-sync animation and voice (later).
- **Subtitle::PeriodicCall** (0x33d8d8): when the controller's contribution rises above 0 -
  begin-sequence callback (flag 1, only for the first active chore: msActiveSequenceDescriptions)
  and, when the line has text left without comments, the create callback with the subtitle id;
  when it falls to 0 - destroy callback, end-sequence callback (flag 2, when the last active
  chore ends). PlaybackComplete -> EndCurrentPlayback does the same at the chore's end.
- **Hidden** (GetSubtitlesHidden 0x33ce6c): LanguageResource mFlags 4 or 0x10, or the dialog
  instance does not show subtitles (its item is not mbSpoken) - so `ship_chatter` (not spoken,
  flags 12) shows nothing. The callbacks also skip hidden lines.
- **Speaker** (luaSubtitleGetAgentName -> ActorAgentMapper::GameActorToAgent 0x27bfc8): the line's
  prefix ("ELAINE") looked up as a Symbol in the ActorAgentMapper named by the preference "Actor
  to Agent Map" (`_actors.aam`: mActorAgentMap, a PropertySet of 66 actors -> agent names); ""
  when missing.
- Port: `src/engine/dialog/subtitle.cpp` (SubtitleSystem, inside DialogSystem); the port's chores
  are clocks, so a line "contributes" while its chore's time is inside one of its blocks.
  `subtitle.lua`'s Subtitle_OnCreate now gets every line of the opening cutscene and of McGee's
  dialog with the right agent and text, in order. No new script errors.
- Not yet: text display on the bound agent (renderer), Subtitle::AdvanceToEnd / lip sync / voice,
  SubtitleGetLength / Contribution / TextComments (unused by Ch. 1 scripts), the dialog id for
  chores started outside dialogs (the original's +0x68 may linger; the port tags exchange chores
  only).

## Phase 2 (2026-12-09): voice lines and lip sync

- **Speex**: the iPad links libspeex statically (`_speex_decoder_init`, `_speex_decode_int`). The tarball
  speex-1.2.1.tar.gz was downloaded from downloads.xiph.org (SHA-256
  4b44d4f2...feea, matches the published list) and its decoder sources vendored into
  `src/speex/` (BSD; README there). It builds for the PC and the Vita.
- **VoiceData** (`.vox`, VoiceData.cpp): members (mbEncrypted, mLength, mAllPacketsSize,
  mPacketSamples 640, mSampleRate 32000, mMode 2 = ultra-wideband, mPacketPositions), then the
  packets, read lazily (Serialize 0x279598 records the stream position). Initialize 0x279710:
  decoder of mode table [nb, wb, uwb][mMode], SPEEX_SET_ENH = 1 (from the instructions),
  frame size / rate. GetPCMPacket 0x279a08: one packet -> 640 samples (Blowfish on every 64th
  packet of an encrypted file: none in Ch. 1). GetPCMData 0x279f80 maps time straight to the
  sample index (decoder reset when packets are not consecutive).
- `tests/vox_check`: **all 1,646 Ch. 1 lines decode** (5,791 s of speech); the decoded audio is
  up to 0.072 s longer than mLength (codec padding) - a line is its first mLength seconds.
  `-w <dir>` writes WAVs (tmp/voice for listening; game data, not committed).
- **Which files**: LanguageResource::RetrieveVoiceData 0x3c0714 asks for "<id>.wav" (the iPad has
  `<id>.vox` in the voice archive), RetrieveAnimation 0x3c0534 for "<id>.anm" (unless mbNoAnim).
  AddToChoreInst adds both to the chore agent that owns the language resource (ChoreAgent
  mResources): voice unless line flag 0x10, animation also not with resource flags 2 / 0x400.
- **Lip sync** (LipSync.cpp): the line animation has one value, "Phoneme" (CompressedPhonemeKeys:
  AA EE I O U MM FV TH LL NN SH Default Neutral, each with fade-in / hold / fade-out / target);
  it sets the agent's Phoneme property. Agents with module_lipsync.prop up their property tree
  get a LipSync (OnSetupAgent 0xb4138) watching Phoneme, Phoneme Override, Phoneme Table and
  Phoneme Enable. SetPhonemeKey 0xb2778 starts the phoneme's entry from the agent's .ptable
  (phoneme Symbol -> mouth animation, e.g. elaine_phoneme_aa.anm) with the key's timings and a
  priority 100 above the last (11100 when none plays); UpdatePhonemes 0xb1048 moves each entry
  along a Catmull-Rom curve (0,0,T,T) over the fade-in, (0,T,T,0) over the hold, (T,T,0,0) over
  the fade-out, then stops it.
- Port: SubtitleSystem (per language resource) now also tracks the voice (voices(): line, agent,
  position - for the sound mixer) and feeds the keys to `src/engine/dialog/lipsync.cpp`, which
  keeps each agent's active mouth animations, contributions and priorities.
- Headless: the opening plays 34 voice lines (with the not-spoken ship chatter, whose subtitles
  stay hidden); every key of a present speaker reaches its phoneme table (LeChuckDemon 231 keys
  over 3 lines, Elaine 52, Guybrush 27); McGee's agent is not in the ocean scene, so his keys
  go nowhere, as in the original.
- Not yet: sound output (the mixer; voices() is ready for it), applying the mouth animations
  (animation runtime), Phoneme Override / Phoneme Base Animation, PhonemeTable's own Serialize
  (parses generically with every byte used; not decompiled).

## Phase 2 (2026-12-09): sound output

- **Files**: `.aud` (261 in Ch. 1, the "ms" archive) = AudioData (mFilename "", mLength), a WAVE
  format block (mono or stereo, 16-bit, 44.1 kHz; two at 48 kHz), then an **Ogg Vorbis** stream
  at offset 56. Chores and scripts name sounds `x.wav` / `x.mid`: SoundData::Open 0xe73b0 picks
  the Vox impl for .vox, else the Aud impl - the file is `x.aud`. SoundDataAudImpl::Open
  0xe61f8 hands the Ogg to FMOD, looping when longer than 0.5 s (the controller ends it).
  libvorbis / libogg are already installed in MSYS2 and VitaSDK: no download needed.
- **Sound** (Sound.cpp): bound to a PlaybackController (SetController 0xe3d6c); Parameterize
  0xe4824: volume = controller contribution x channel-group volume, the group from the
  controller's flags (0x2000 voice, 0x10000 music, 0x80000 ambient, else sfx - set by
  ControllerSetVoice / SetMusic / SetAmbient, and 0x2000 by a line's language resource), the
  position moved to the controller's time past 0.65 s of drift, paused with it, pitch from
  SoundSetPitch x the "pitch" curve. Sound ends with the controller (PlaybackComplete).
- **Chore sounds** (SoundData::MetaOperation_AddToChoreInst 0xe7920): each sound resource gets a
  controller; its control animation carries "time" (position as a fraction of the sound, a
  sawtooth for looped ambience), "contribution" (volume envelope, e.g. 0.53 for rowing),
  "pan" and "pitch" (SoundData::sPan / sPitch). Resource flag 4 is on the score's cues only
  (opening, main-theme, town-*, interlude ...): treated as music (inferred from the data).
- **Group volumes** (SoundSystem::Update 0x278840): channel group volume = product of factors;
  `_project.lua` writes "Audio Mix Master/Music/Sound/Voice/Ambient" into prefs_audio (iPad:
  1, 0.15, 0.6, 1, 0.5; Wii: 1, 0.9, 0.5, 1, 0.5) next to the menu's "Volume X" settings.
  Without the mix the opening clipped badly; with it, less than 0.1 % of samples clip (two
  loud voice lines at once).
- **Controller fades** (PlaybackController::FadeTo 0x336d04, Advance 0x3376b4, FadeIn / FadeOut /
  Stop): contribution from -> to over a time, linear or a Catmull-Rom ease (style 1); FadeOut
  stops at 0, FadeIn plays. ControllerFadeTo used to set the value at once.
- Port: `src/engine/sound/sound_system.cpp` (mixer, 44.1 kHz stereo, linear resampling,
  per-block volume ramps), `api_sound.cpp`; platform `plat_audio_open` / `close`
  (`pc/plat_audio_sdl.c`, `vita/plat_audio_vita.c` - an sceAudioOut BGM port fed by a thread
  on core 2; compiled, not yet run on a Vita). `script_run -a out.wav` records the mix,
  `-p` plays it through the speakers at real time.
- Headless new game, 2 minutes recorded: rain and sea ambience, the opening score, rowing,
  thunder, spell effects and the voice lines, with the scripts' music fades.
- Not yet: 3D / reverb (Scene Audio Reverb), the "Volume Master < 0.9" rule in Parameterize
  (not understood), keyframe tangent modes (curves are linear / stepped), footsteps, the
  ambient group's scene scales beyond what the scripts set.

## Phase 2 (2026-12-09): reverb, scene sound levels, no 3D

- **No 3D sound in the iPad build**: scanning every call site, nothing outside FMOD calls
  Channel::set3DAttributes, set3DMinMaxDistance or System::set3DListenerAttributes; sounds are
  placed only by the chores' "pan" curves (ported with the mixer).
- **Reverb**: SoundSystem::Update copies SoundReverbPreset::msPresets[GameEngine::mSceneReverb]
  (+4 bytes: an FMOD_REVERB_PROPERTIES) into FMOD's system reverb. The table is built at run time
  by a 30 KB static initialiser (0x3a34c) Ghidra cannot decompile; `tools/survey/reverb_presets.py`
  follows its instructions (registers, stack slots, VFP stores) and recovers all 27 entries =
  FMOD Ex's preset list (OFF, GENERIC, PADDEDCELL, ROOM, BATHROOM, LIVINGROOM, STONEROOM,
  AUDITORIUM, CONCERTHALL, CAVE, ARENA, HANGAR, CARPETTEDHALLWAY, HALLWAY, STONECORRIDOR, ALLEY,
  FOREST, CITY, MOUNTAINS, QUARRY, PLAIN, PARKINGLOT, SEWERPIPE, UNDERWATER, DRUGGED, DIZZY,
  PSYCHOTIC). Scene::SetSceneReverb 0x32177c (from the scene agent's "Scene Audio Reverb")
  ignores negatives; the global starts at 0 = OFF. Ch. 1: module_scene.prop has -1, only
  adv_voodooladyinterior.prop sets 0 - **chapter 1 never reverberates**.
- Sends (Sound::ConfigureChannel 0xe3814): effects and voices at Room = (1 - "Scene Audio Reverb
  Scale") x -10000 mB (scale 1: full), music and ambience none.
- **Scene levels**: SceneInstData::SceneInstData 0x329274 hooks the scene agent's "Scene Audio:
  Master / Voice / SFX / Music / Ambient" to Scene::SetSceneGroup_* (negatives ignored) -> the third
  factor of each channel group's volume (GameEngine::mSceneMaster ...). The opening's scene sets
  SFX 0.65, Music 1.5, Ambient 0.6.
- Port: `src/engine/sound/reverb.cpp` - an I3DL2-style reverberator (early taps, two all-passes,
  eight feedback lines) set from the preset, adapted from the earlier port's sound_echo.h; not
  FMOD's waveform. Checked by forcing preset 7 (Auditorium) on the opening's scene: effects and
  voices get a tail of ~15 % of the dry level, music stays dry.
- Not yet: FMOD's reverb waveform, the per-agent reverb of ConfigureChannel (the channel's own
  scene; the port takes the scenes' last values), modulation / echo / air absorption fields.

## Phase 2 (2026-12-09): chore playback, nav cameras, triggers, walk speed
- Keyframes (`anim/keyframed.*`, from KeyframedValue<float/Transform>::ComputeValue): tangent
  mode 1 holds, 2+2 linear, else Catmull-Rom with neighbour points (3 smooth: the next key; 4 flat:
  the other end; else mirrored). Transforms: all 7 components, then the rotation renormalised.
- Chores (`scene/chore_play.cpp`): a playing chore sets each of its agents' node local transform
  from the KeyframedValue<Transform> of its resources' control animations ("blocking"), every frame
  and on the frame it ends. Skeleton animation not yet.
- Nav cameras (module_nav_cam.prop; NavCam::Update / GetTrackTime 0x41189c / 0x411594): modes 4-6
  pick the chore time where the target ("NavCam - Target Agent" + offset) is nearest the view axis,
  preferring times when it is in the frustum (0.1 steps, then 10x finer to 1e-4). Mode 4/5 easing
  by "NavCam - Dampen" is approximate (the original moves on screen-edge triggers).
- Triggers (`scene/triggers.cpp`; Trigger::Update / ProcessAgent / OnEnterExit 0x26e7e0 / 0x26e5cc
  / 0x26e128): oriented-box overlap of selectable agents with trigger boxes; enter / exit call
  "Trigger Entered / Exited Callback" as f(agent, trigger). Camera triggers (trigger_camera.prop ->
  Trigger_OnEnterCamera) now switch the ocean-demo camera as Guybrush walks: start
  cam_nav_wobbleAnimation, Guybrush at (0.21, 0.34) on screen; after walking
  cam_nav_GuybrushShipMidLeft_wobbleAnim, (0.53, 0.22). Other triggers are skipped as entering
  agents (the original tests an unconfirmed Agent+0x3c flag). Unchecked against the PC oracle.
- Walk speed (WalkAnimator::GetCurrentWalkVelocity 0x270c64, SetForwardAnimation 0x274228): the
  forward walk animation's "relativeNode" value, a SingleValue<Transform> (0, 0, 1.6) = 1.6 m/s, times
  "Walk Speed Scale"; a walk chore (sk20_move_guybrushwalkdeterminedship.chore on the ship) is followed
  to its first animation with one. Measured 1.54 m/s over a 3.2 m walk (last frame partial).
  Walk radius from "Walk Radius" (character.prop 0.75); use position = both agents' radii.
- Checks: ttarch, lua 100/100, walk 5200 paths, meta (scene/prop/chore/anm/skl) all ok; headless
  Ch. 1 run: only the 2 known offline-store errors.

## Phase 1, day 3 (2026-12-09): the oracle (proxy d3d9.dll for the PC build)

- **Toolchain**: MSYS2's mingw32 (`mingw32/bin/i686-w64-mingw32-gcc`, gcc 16.2) was
  already installed: nothing new. `tests/oracle/d3d9_proxy/build.sh` -> `tmp/oracle/d3d9.dll`
  (static libgcc; imports only KERNEL32 and msvcrt).
- **PC registration**: the same scheme as the iPad, as MSVC code: `mov eax,[collection];
  push "Name"; push fn; push eax; mov ecx, regobj; call 0x512c50` - **879 registrations**, all
  through one 26-byte `__thiscall` constructor. 877 names shared with the iPad's 896; PC-only
  `FileExistsGlobal`, `MouseClick`; 19 iPad-only (store, ratings, URLs, Http, SyncFs, 3 Dlg*,
  PhonemeTableAddAnimation, ResourceGetLoadingCall, TextSetPlaybackController).
- **Lua core found without symbols** from the luaL_Reg tables (base lib 0x85d1a8, os 0x85c8f8)
  and `luaL_where` (`"%s:%d: "`): lua_gettop 0x5ae240, lua_type 0x5ae400, lua_tonumber 0x5ae5d0,
  lua_toboolean 0x5ae650, lua_tolstring 0x5ae680, lua_getstack 0x6673e0, lua_getinfo 0x6681d0,
  CRT `_time64` 0x7b1a49 (table: docs/verification.md section 2). TValue is 8 bytes (float
  lua_Number), lua_Debug the stock layout: same VM build as the iPad.
- **The proxy** (in DllMain, before the exe's static constructors): jmp-patches the
  constructor so every API function is replaced by a logging thunk, and `_time64` to a
  constant; frame counter via IDirect3DDevice9::Present. Refuses to patch an exe whose bytes
  differ. Checked outside the game: loads, forwards `Direct3DCreate9` to the system DLL, logs
  "not the expected exe" in a foreign process.
- **Run in the game** (it never takes over the PC, so there is no screen control):
  - First run fullscreen, by hand: 879 functions wrapped, 720 calls up to the menu's Quit,
    3,670 frames, clean exit. The boot runs `_system.lua` (IsRunningFromMaya, ResourceSetLoadingCall,
    platform checks), SceneAdd logic/ui/dialog/subtitle, `LoadScript("Legal.lua")`, the menu
    (`SceneAdd("ui_menu")`) at frame ~854.
  - **Background mode** (`tools/run_oracle.cmd`, as in an earlier port: env var + timeout): window
    off-screen and never active, cursor / keyboard grabs off. Three traps found: the game stops
    updating when its window is inactive (window procedure told "active"); Present blocks for
    good after ~360 frames when the window is on no monitor (vsync off, 60 fps cap); an idle
    menu makes no API calls at all (scripted chunks run between frames on the main Lua thread,
    `lua_close` 0x668820 hooked), and `Game_New()` run there ended the game while
    `ThreadStart(Game_New)` works.
  - **Unattended opening** (`tests/oracle/opening.txt`: new game at frame 1200, quit at 20000,
    ~6 min): **92,926 calls of 142 functions, 112 script threads, 53,547 yields, 0 Lua errors**,
    10.7 MB (`tmp/oracle/tomi_oracle_20261209_042817.log`). Most called: Yield 53,222,
    AgentSetWorldRot 18,737, AgentIsUnderCursor 11,744, DialogIsRunning 3,894,
    PropertyHasGlobal 2,652, AgentFind 334, Sleep 321, RandomFloat 220, ControllerFadeTo 154.
    One activation message reached the window at frame 153 (Lua restart); the focus check never
    found the game in front.
- `tools/oracle_log.py`: counts per function, calls left by errors, first N calls (indented by
  nesting). Guide: docs/oracle-howto.md.
- Ghidra: full import of the PC exe in `ghidra/tomi_pc` (no names applied) for
  later look-ups.
- **The port logs too, and the two logs are compared** (same day): `TOMI_API_LOG` in the port
  (src/engine/script/api_log.cpp, all 896 names incl. stubs) and `tools/oracle_diff.py`. Opening,
  PC 92,926 calls vs port 820,673: the main difference is the script sets (iPad touch UI every
  frame vs the PC's mouse UI; the PC reached the prologue dialog). PC random numbers are MSVC
  rand() seeded with (int)(float)os.time() - reproducible, so a port comparison mode can match
  them. Fixed: PropertyMakeLocal now returns its boolean. Details: docs/verification.md s. 2.
- **The port runs the PC's own scripts** (same day): .lenc = Blowfish with Telltale's changed
  decryption order (subkeys 17..5, 2, 1, 4, 3, 0; key at PC 0x846810, read from the user's exe),
  all 69 PC scripts decrypt; same Lua VM as the iPad. `script_run --pc <exe> --fps 60` against
  the oracle: 46 functions with the same call count, 0 script errors. Found: the engine runs the
  preferences' "Project Script" (_project.lua) at start-up - the port did not (fixed, both
  platforms); the original opens the start-up scenes before the boot script (frame 152/153), the
  port runs the boot script first (to do). docs/verification.md section 2.
- **Start-up order fixed** (same day): the original queues `_boot.lua` as a LoadScript after
  GameEngine::Initialize (PC WinMain 0x40add0), and GameEngine::Loop (iPad 0x3364b8) opens queued
  scenes before ScriptManager::Update handles a queued load. The port's update now follows the
  Loop's order (controllers, scenes, NewGame, queued load, threads, triggers). Against the PC
  oracle: 65 functions with the same call count (was 46), 90.7 % of the first 4,000 calls in the
  same order; 0 script errors; iPad unchanged.
- **Referenced scenes, Shutdown** (same day): agents now take their data from referenced scenes
  (Scene::Initialize -> CreateReferencedAgents / BuildDeepReferenceAgentParents; e.g. the dialog
  buttons' "Button - Attach Agent" lives in ui_dialog_base.scene); ScriptManager::Shutdown runs
  InputMapperDeactivateAll() before each restart. Against the PC oracle the first 650 calls agree
  (environment-only differences); next: 15 agents fewer at the new game, chore-started sounds,
  the dialog.
- **Agents named in both logs; walk animators' agents; scene agent order** (same day): both
  loggers write `agent:<name>` (the DLL reads the PC's ScriptObject -> Agent -> name without
  allocating). The 15 agents the port lacked were the characters' shadows and look-at targets
  that WalkAnimator::SetAgent creates ("Shadow Properties", "Eye Look-At Properties"); ported.
  SceneGetAgents follows the scene file's AgentInfo order. Against the PC oracle: 94.6 % of the
  first 4,000 calls in order; everything up to the opening dialog agrees (environment, chore
  sounds and one Yield apart).

## Phase 2 (2026-12-09): skeleton pose, walk animation clock, footsteps
- Skeleton pose (`anim/pose.*`): bones posed by one animation in the agent's frame; key
  translations are directions scaled by the computed bone length and turned by the
  anim-translation-scale correction (docs/formats.md 2.2). Checked: the rest pose reproduces
  mLocalPos; in sk20_move_guybrushwalk the heels drop to 0.01-0.04 m when planted and lift to
  0.24 m, and a planted heel slides back at 1.6 m/s = the "relativeNode" velocity. Interpolation
  is linear / normalised blend, not the original Catmull-Rom; one animation, no blending or IK.
- Walk animator clock (`scene/footsteps.cpp`, WalkAnimator::Update 0x270d5c): moving (> 1e-4 m/s
  in the agent's frame) fades the forward walk in by dt / "Walk Animation - Fade In Time"
  (Guybrush 0.15) and advances its time by dt x forward speed / relativeNode speed (min clamp if
  "Use Forward Scale Min Clamp"); standing fades it out by "Fade Out Time" and resets the time
  at 0. A walk chore is followed to its first animation with a relativeNode (the ship's
  sk20_move_guybrushwalkdeterminedship.chore). Only the clock and contribution are kept: the
  characters are not drawn yet.
- Footsteps (FootSteps.cpp: FootStepMonitor::Update 0x9edec, PeriodicCall 0x9fea8,
  PlayFootStepSound 0x9fa30, Shuffle 0x9ed74): per "Footsteps - Foot Nodes" (heel_L, heel_R) a
  monitor, active (with "Use Walk Animator", default true) while the forward walk's contribution
  is >= 0.9; the node's height in the agent's frame below "Min Height" 0.05 = a step (once),
  above "Max Height" 0.075 = ready. Any step in a frame plays the next of "Footsteps - Sound
  files" **in order** (Shuffle only refills 0..n-1; no random in this build), a controller of
  the sound's length, flag 0x8000, contribution "Footsteps - Volume Adjust" (disassembly at
  0x9fd78: FootSteps+0x18, set by SetFootStepVolumeAdjust 0xa069c; character.prop 0.5).
- Headless new game: in the opening Guybrush's scripted walk on the ship plays fs_wood_01 (heel_L
  down at t 0.82) and fs_wood_02 (heel_R at 0.99); `TOMI_FOOTSTEPS_LOG=1` logs steps.
- Not here: the idle animation blended under the fades, chores animating feet (footsteps
  outside the walk animator), agents without a walk animation, the monitor's first test
  (an agent value at +0x44 must be >= 1e-6; not identified).
- Checks: lua_check 100/100; PC and Vita builds; headless 9000-frame new game: only the 2 known
  offline-store errors.

## 2026-12-09: oracle and dialog/sound branches merged into main
- Merged the PC-oracle branch (PC oracle, API logs, start-up / frame order) and
  the dialog / sound branch (dialogs, subtitles, voice, sound, skeleton pose, footsteps).
  Conflicts: ScriptManager::update keeps the oracle's frame order (controllers and scenes before a
  pending load, triggers after the scripts) with the dialog / sound / footstep updates before the
  scripts; script_run has both option sets (--fps also drives -a / -p timing).
- Checks after the merge: ttarch, lua 100/100, walk 5200, meta (anm 4733, chore 1908, prop 744,
  scene 52, skl 64), vox 1646 decoded; headless run: only the 2 known offline-store errors;
  footsteps fs_wood_* play while walking.
- The opening dialog now really plays (about 100 s, mode 4). After it, a walk measures 1.5 m/s.
- "Walk Radius" (0.75) as the walk-box offset radius made every path fail from where the dialog
  leaves Guybrush (0.5 and below work): reverted to 0.25, how the original applies it is open.
- Open, for an oracle comparison: after the dialog Guybrush stands at (-1.25, -0.03, -1.39), off
  the 0.25-shrunk walk area, so the next path starts with a ~3.5 m jump to (-0.23, -4.75); at the
  end of that walk the camera triggers chose cam_nav_GuybrushShipFrontLeft_WobbleAnim, which shows
  him off-screen (x 17.6).

## Phase 2 (2026-12-09): property key callbacks and camera-change callbacks
- iPad: luaPropertyAddKeyCallback 0x390988 / AddMultiKeyCallback 0x38fa2c / Remove 0x3914a8,
  0x390e04; LUAPropertyKeyCallback::Call 0x373828 (pushes the key Symbol and PushPropertyValue,
  then ScriptManager::Execute = a new thread); KeyInfo::SetValue 0x144f8 -> MarkKeyModified
  0x142c4 (the set and, recursively, child sets that still get the key from the changed set);
  ProcessModifications 0x139364 (callbacks of marked keys, up to 10 passes); UpdatePropertyChanges
  0x139528 from 6 points of GameEngine::Loop and Agent::SetupNewAgents.
- MultiKey(props, key source or nil, fn, include parents = true): one callback per key of
  GetKeys(source). fn may be a global function's name (string).
- Camera change: Scene keeps the function names (luaSceneAddOnCameraChangeCallback 0x39b9fc);
  Scene::DoCameraChangeCallback 0x324954, called from CameraLayer Push / Pop / Set and layer
  create / destroy, runs each with the view camera agent's name via ExecuteNoThread.
- Port: `src/engine/script/api_propcb.cpp`, registry in PropCache (`props/property_set.*`).
  Probes: a callback on Guybrush's props fires once with the agent's own value; a parent change
  reaches it only without a local override; removed callbacks stay quiet.
- Ch. 1 opening (9000 frames): 65 key callbacks registered (prefs, logic_sound, logic_subtitle,
  inventory icons), none fire (no such key changes in the opening); Camera_OnChange runs twice.
  Headless run still only the 2 known store errors.
- Found: `tmp/all.dis` is a Lua listing, not ARM code; call-site searches use `tmp/arm_calls.txt`
  (all bl/blx of the iPad text, objdump -D) with `tmp/syms_sorted.tsv`.

## Phase 2 (2026-12-09): input maps, picking, cursor
- .imap (InputMapper: mName, mMappedEvents {mInputCode, mEvent, mScriptFunction,
  mControllerIndexOverride}) reads generically; 14 in Ch. 1. Codes: Windows VK, 768/769/770 mouse
  L/R/M, 772 double, 784 move, 800 roll (0 on, 1 off), 801/802 wheel, 512+ pad, 1024 stick,
  1304 two-finger; type 0 begin, 1 end.
- InputMapper::ProcessEvents 0x215000 (GameEngine::Loop): newly activated maps get a roll-on of
  the hovered agent; roll-off / roll-on when GameWindow::GetAgentAtScreenPos changes; then each
  queued RawEvent to every active map (ProcessEvent 0x214198): matching (code, type) -> the Lua
  function ("<AGENT>" replaced by the event agent's name, spaces -> underscores) via
  PushInputEvent 0x3b44d4 + Execute (new thread), or handler[fn](handler, event) for each handler
  table (PushInputEventToHandler 0x3b3f04). Event table keys (strings next to "agentName" in the
  binary): code, type, x, y, controller, agent, agentName.
- SetActive 0x21484c: activation appends to a pending list (then active at the next
  ProcessEvents); deactivation unreferences the functions and drops the handler tables.
- GameWindow_PlayMode::OnMouseDown / Up 0x334f30 / 0x334d84: the event carries the agent at the
  pointer (game-selectable only).
- Selectable::FindSelectableObject 0x264960: per selectable agent (shown, scene shown, not the
  camera's agent), the view camera's ray (Camera::ViewportPosToDirVector) in the agent's frame
  against its box (BoundingBox::CollideWithLine), a camera inside the box does not pick; highest
  scene priority, then nearest.
- Vector3 constants (static initializer 0x3b6a0..): Up (0,1,0), Down (0,-1,0), Right (-1,0,0),
  Left (1,0,0), Forward (0,0,1), Backward (0,0,-1). luaAgentGetRightVec / ForwardVec(agent,
  world=false) use the local rotation unless the 2nd argument is true (the port used world).
- Camera::GetPixelScale 0x8c5ec: tan(hfov/2) * camera-space z * 0.2; GetAdjustedFOV 0x89dc4 gives
  (hfov, vfov) with hfov = vfov * aspect.
- table.contains: a Telltale addition to ltablib (luaB_tcontains 0x136f08), now in the VM.
- luaGetViewportDimensions / GetDeviceDimensions return a Vector3 {w, h, 0} (the port returned two
  numbers; core_input.lua GetUIScale reads .y).
- Each port unlocked more UI script: selection tokens (GetAlignedOBB needs AgentGetRightVec,
  VectorProject, AgentGetPixelScale), selection screen (table.contains), direct control
  (AgentGetSelectionCenter), touch stick (GetDeviceDimensions). Headless 9000 frames: back to only
  the 2 known store errors.
- Test (`script_run -i`): after the opening dialog, maps hints, ui, game are active; the wheel
  (obj_shipPirateBWheel) is the only selectable in view (at (0.909, -0.05) - top edge); hovering
  it gives UI_OnRollOn / Game_OnRollOn, a click there reaches UI_OnMouseL, Game_OnMouseL,
  Game_OnMouseLUp with the wheel and Guybrush starts walking to it. On the iPad a press elsewhere
  starts the touch-stick drag (TouchStick_StartDrag) - walking by dragging, not yet tried.
- New tool: tools/ghidra/XRefs.java (references to addresses from Ghidra's analysis).

## Phase 2 (2026-12-09): meshes, textures and the first picture of the ship scene
- **Readers** (`meta/meta_render.cpp`, `tools/formats/metaread_render.py`; docs/formats.md 2.3):
  D3DMesh (0x2475bc), TriangleSet (0x246750), T3IndexBuffer (Serialize / Decompress 0x24469c /
  0x24443c: delta-coded bit runs, all Ch. 1 index buffers), T3VertexBuffer, T3Texture (0xe8108:
  PVR v2 inside, nested textures), ToolProps, T3SamplerStateBlock. Ch. 1 meshes use only the
  interleaved buffers (0x200000, skinned ones also 0x400000); the separate compressed streams
  (PositionDecompress ...) are not read. All 746 meshes and 1,259 textures parse with every byte
  used, in C++ (`meta_check -e .d3dmesh,.d3dtx`) and Python (`metaread.py check`).
- **Textures**: PVRTC 1 decoder for the PC (`render/texture.cpp`; block order Morton with y in the
  low bit, checked on sk20_guybrush.d3dtx: a clean texture atlas); the Vita gets PVRTC as it is
  (`gfx_gl_texture_pvrtc`, vitaGL's GL_COMPRESSED_RGBA_PVRTC_*_IMG; compiled, not run yet).
- **Vertex layout** (VTypeToGLenum 0x24bed4, AddVertexComponent): slots 0 position, 1 UV, 2 normal,
  3 weights, 5 colour (one float: vertex alpha), 7 tangent, 9 lightmap UV; UV shorts x
  mDiffuseScale (lightmap: mLightMapScale). Skinned: bones by `mSkinningData` runs into `mBoneData`
  (joint name Symbols), two stored weights, the third 1 - both.
- **Blend modes** (T3RenderStateBlock::SetBlendMode 0x3f221c) and RenderTriangleSetFX's rule that
  modes 1-3 fall back to opaque without vertex / texture alpha (docs/formats.md 2.3).
- **Visibility found on the way**: Agent::InitializeRuntimeProperties (0x31c384) sets "Runtime:
  Visible" from "Scene: Start Visibility" and SetupAgent hooks it to Agent::SetVisibile (0x31c078);
  the port never hid agents at start, so title cards, credits agents and other places' meshes stood
  in the ocean scene. Now done at setup (and AgentHide writes the key). Headless new game: still only
  the 2 known cms_ui_main.lua errors.
- **Renderer** (`src/engine/render/renderer.cpp`, on `gfx_gl` / `gl_api` GLSL): agents with "D3D Mesh"
  / "D3D Mesh List", not hidden, at their node's world transform x "Render Axis Scale" / "Render
  Global Scale"; diffuse x lightmap x 2 (or a fixed light), vertex alpha, blend modes, blended sets
  back to front; skinned meshes posed on the CPU by the newest playing chore animation for the
  agent, else "Walk Animation - Idle" at its start; the camera = world_to_viewport's projection.
  The window part (`pc/plat_sdl.c`) lost the sound code copied from an earlier port.
- **`render_shot`** (from disc/ios-ch1/Pack): `render_shot . <archives> -f 4000 -x "300:Game_New()"`
  -> `tmp/render_shot.png` (TOMI_HIDDEN_WINDOW=1 keeps the window off the screen): after the
  opening dialog the ship's deck and hull, the sea, and Guybrush in his idle pose at the top left;
  his feet are where world_to_viewport puts them (0.08, 0.25). 97 agents, 106,167 triangles.
  `--texture name.d3dtx` saves one decoded texture.
- Not right yet: during the opening dialog (e.g. frame 1200) the port still looks through
  cam_nav_wobbleAnimation (the dialog's cut-scene cameras are not followed), which shows another
  part of the set; the scene's own lights, toon outlines, real shadows, glow, texture overrides,
  render layers and animation blending are not drawn; culling is off (double-sided everywhere).
- Checks: ttarch (0 failed), lua 100/100, walk 5200, meta (anm, chore, prop, scene, skl, dlg, dlog,
  landb, langdb, d3dmesh, d3dtx: all ok), headless 9000-frame new game: only the 2 known errors;
  PC and Vita build (Vita: libtomi_render compiled).

## Phase 3 (2026-12-09): save games, new games and loading
- Ch. 1 scripts: SaveGame / LoadGame (core_saveload.lua, menusaveload.lua: AutoSave after the
  opening dialog -> "101_auto.save", AutoLoad, the menu's slots), NewGame (game.lua, beach,
  credits, treasuremap), AgentRestore (prologue, camera, scroll, subtitle, menusaveload),
  PropertyDontSaveInSaveGames, GameSetSaveDataGameName (_project.lua); for the save folder
  FileGetUserDirectory, FileFindFirst / Next ("*.save"), FileDelete, FileExists, FileMake*.
- Decompiled (iPad): SaveLoadManager::Save 0x33a6b0, Update 0x339d1c, RestoreAgents 0x338ed0,
  GetRuntimeProperties 0x33938c, ClearRuntimeProperties 0x339878, luaSaveGame 0x3982d0, luaLoadGame
  0x398198, luaNewGame 0x39867c, luaAgentRestore 0x348ec8 -> Scene::RestoreAgentToInitial 0x323e54,
  luaPropertyDontSaveInSaveGames 0x38dbe8, ScriptManager::Load 0x3ae788 (smLoadFile,
  smLoadFileFromLoadGame -> the Lua global `loaded` in Initialize), DoLoad (sets
  sMostRecentFile). Globals resolved from the PC-relative literal pools (tmp script over macho.py):
  sMostRecentFile 0x5f5a58, Agent::msAgentList 0x5f599c, sLoadGame 0x5f5ddc, sLoadFileName 0x5f5e28.
- A save holds no Lua: the script DoLoad ran last (e.g. Prologue.lua), the agents of the scene
  files (place, rotation, attachment; not "Scene: Transient", not scene flag 1), and every
  property set with flag 0x10 and keys (not 0x200 = DontSave). Load (next frame, before
  ScriptManager::Update): DeleteAll dialogs, Scene::ShutdownAll, ScriptManager::Shutdown,
  ClearRuntimeProperties, controllers, ObjCacheMgr::FlushAll; run-time sets made anew and
  filled, loaded .prop files get the saved keys (ImportKeysValuesAndParents); then
  ScriptManager::Load(script, true): `loaded` = true. Agent::SetupNewAgents ends with
  RestoreAgents. Prologue() sees Game_GetLastScript() (an agent property) = "Prologue" and goes
  straight to Game_StartScene.
- Port: `src/engine/save/save_load.*`, `script/api_saveload.cpp`, `plat_save_list` (PC, Vita);
  own file format (docs/script-system.md). PropertySet::Origin (File / Runtime / Kept / Scene)
  decides what a new game flushes and what a save keeps; `Save()` no longer clears `dirty`.
  The new-game flush changed one call against the old port and matches the PC oracle:
  PropertyMakeLocal(hints set, "Hints - Puzzle Stack") after NewGame is true (oracle frame
  1273). AgentRestore now really moves obj_shipPirateB back after the opening (it was a no-op);
  with the flush this changes the shuffle order of the ship chatter after the autosave.
- Round trip: save at frame 4500, fresh boot, load at frame 300: scenes, agents
  (Guybrush at the saved (-1.25, -0.03, -1.39)), Lua globals, game mode, dialog item state,
  run-time property sets equal 100 frames later (900 agents, 843 from the save), except `loaded` and the walk animator's
  obj_lookAtGuybrush. 10 frames after the load the UI is still sliding / fading in.
- Checks: ttarch, lua 100/100, walk 5200, meta all ok; script_run 9000 frames: only the 2 known
  cms_ui_main.lua errors; SaveGame / GameSetSaveDataGameName no longer unported; Vita build ok.

## 2026-12-09: renderer and save/load branches merged into main
- Merged the renderer branch (mesh / texture readers, Start Visibility, GL scene renderer,
  render_shot) and the save / load branch (SaveGame / LoadGame / NewGame through
  SaveLoadManager, property set origins and flush, dialog state in saves, script_run --saves /
  --dump). Conflicts: RECON.md (both kept); PropertySet::cache_ + origin both set on load;
  PropCache::key_changed and flush both kept; NewGame now lives in api_saveload.cpp and the old
  remember_callback stub is gone (api_propcb.cpp); API tables kApiPropCallback, kApiInput and
  kApiSaveLoad all registered; script_run has -i, --saves and --dump.
- Checks after the merge: ttarch, lua 100/100, walk 5200, meta (anm 4733, chore 1908, d3dmesh 746,
  d3dtx 1259, imap 14, prop 744, scene 52, skl 64), vox 1646; headless 9000 frames: only the 2
  known store errors; render_shot at frame 4600 draws the ship, sea and Guybrush (top-left corner:
  the camera framing is being compared with the PC); the wheel click still walks Guybrush.
- Save round trip (save at 4500, load at 300 of a fresh run, dumps compared): as reported by the
  save branch (`loaded`, obj_lookAtGuybrush) plus the four ui_selection_token_ghost* agents, which
  the selection-token script creates and attaches at run time (now that picking works) and places
  again after a load - not save data.

## 2026-12-09: the ship deck after the opening dialog, against the PC oracle
Probe: `tmp/deck/deck_oracle*.txt` for `tools/run_oracle.cmd` (Lua run between frames that
`Print`s Guybrush's position, the view camera's pose and Guybrush's screen position; the
`Print` arguments land in the oracle log), and the same chunks through `script_run --pc ...
--fps 60 -x` on the port. Walks: after the dialog to (1.3, 0, -1.88), then (2.9, 0, 0.25), then up
the stairs to (1, 1.37, -9). The proxy cuts a command line at 511 characters: define helper
functions once after the Lua restart (frame 1400), then call them.
- **Where the dialog leaves Guybrush (fixed)**: PC (0.0351, -0.038, -4.0217), facing 36.53 deg;
  the port had (-1.25, -0.03, -1.39) with the same facing. The opening's cutscene chore
  demo_cs_demoopening_e1_25.chore gives Guybrush a **ChoreAgent::Attachment** (mbDoAttach, mAttachTo
  obj_shipPirateB, mbAttachPreserveWorldPos, not mbLeaveAttachedWhenComplete):
  ChoreAgentInst::PlaybackActivated (iPad 0x20beac) attaches the agent when the chore's
  controller becomes active (Node::AttachTo, keeping the world position, or at mAttachPos /
  mAttachQuat without it; unless mAttachTo is "nothing"; mAttachToNode = a skeleton bone of the
  target) and, when it stops, Node::UnAttach(true) (0x320dc4: keeps the world position) unless
  mbLeaveAttachedWhenComplete. His blocking track is therefore relative to the ship. Port
  (`chore_play.cpp` chore_activation): (0.0351, -0.014, -4.0215); during the dialog too (frame
  2000: PC (-18.283, 1.279, -128.279), port (-18.285, 1.208, -128.267)). The remaining y
  difference (2 cm) is the ship's bobbing. Bones as attach nodes are not ported.
- **"Walk Radius" (fixed)**: not a path-finding radius. PathMover::PathToPos (0xc4dd0), behind
  PathAgentTo / PathAgentToAndWait, calls WalkBoxes::FindPath(start, goal, **0**, path, true)
  (`mov r3,#0` at 0xc5050; ARM softfp, the float is in r3). "Walk Radius" is PathTo object data:
  agents under module_path_to.prop (PathTo::OnSetupAgent 0xe1de0) get a PathTo whose property
  callbacks (PathTo::SetAgent 0xe1c74) fill "Enable Pathing" (+4; PathToPos makes no path when
  off), "Distance Traveled" (+8), "Max Path Length" (+0xc), "Walk Radius" (+0x10, SetRadius
  0xe1fc4), "Use Direction" (+0x14). Only luaPathAgentGetUsePosition (0x387fb0) reads the radius:
  target position + direction scaled (Vector3::Normalized(len) 0x8e27c) to the agent's radius +
  the target's; the direction is the target's Use Direction turned by its world rotation (node
  +0x38) when it has PathTo data, else its forward vector (Node::Forward); without PathTo data a
  radius counts 0 (constant at 0x388324). Ported (walking.cpp, api_walk.cpp). Path lengths
  (PathAgentGetPathDistanceRemaining 2 frames after the start) against the PC: stairs walk 11.403
  m at (2.890, 0.198) vs PC 11.402 m at (2.895, 0.223); radius 0.25 gave 11.383 m. The port's
  path corners (gate points) are not the PC's exactly: the second walk's first heading differs
  (port 67 deg, PC 49 deg, both turning), its length 2.69 m vs PC 2.65 m. Max Path Length and
  Distance Traveled are read by the original but not used by the port yet.
- **Camera triggers**: on the three walks the port pushes the same cameras as the PC, in the same
  order (MidLeft, FrontLeft, MidLeft, BackLeft) and fires the same other trigger
  (trigger_command_tutorialSelect -> Prologue_TutorialSelect()). The camera triggers inherit
  trigger.prop, whose "Trigger Target Name" is "Guybrush": they test only him, so trigger boxes
  never test each other there. **Agent+0x3c is the hidden flag** (Agent::SetVisibile 0x31c078
  stores !visible there; SetHidden 0x31c1e0 calls it): Trigger::ProcessAgent (0x26e5cc) treats a
  hidden agent as outside, as the port does. Without a target name the original tests every
  Selectable of the trigger's scene except the trigger itself (Trigger::Update 0x26e7e0, the global
  Selectable list) - other triggers included (module_trigger.prop's parent is
  module_selectable.prop); the port still skips triggers there (marked in triggers.cpp).
- **Camera-change callbacks (fixed)**: SceneAddOnCameraChangeCallback (0x39b9fc) keeps the
  function name in the scene (+0x10); Scene::DoCameraChangeCallback (0x324954, from
  CameraLayer::PushCamera / PopCamera / SetCamera and Create / DestroyCameraLayer) calls each with
  the view camera's agent name, not as a thread. The port only recorded the registration; now
  camera.lua's Camera_OnChange runs after each trigger's CameraPush, as on the PC.
- **Nav cams that are not the view camera (fixed: the off-screen FrontLeft camera)**: the ship's
  view cameras are cam_nav_<place>_WobbleAnim (module_camera.prop, a wobble chore) attached
  through obj_dummy_<camera> to cam_nav_<place>_WobblePosition, the nav cam (cam_nav.prop) that
  follows Guybrush along its chore. NavCam::UpdateNavCams (0x413068) runs NavCam::PeriodicCall
  (0x412bd4) on every nav cam: it updates when its agent is its scene's view camera **or when
  NavCam+0xa4 is set** - "NavCam - Always Active" (NavCam::SetAlwaysActive 0x4154c0; the
  WobblePosition agents set it); otherwise it stops its controller and, with "Reset On Activate"
  (+0xa5), restarts afresh next time. The port updated only nav cams that were the view camera,
  so FrontLeft's and BackLeft's WobblePosition stayed at (0, 0, 0) and Guybrush was off-screen
  (x 17.6 / -20). Now (`chore_play.cpp` update_navcams), against the PC:

  | frame | camera | PC camera pos, yaw | port | Guybrush on screen PC / port |
  |---|---|---|---|---|
  | 8800 (after dialog) | cam_nav_wobbleAnimation | (7.81, 1.81, -0.42), -114.5 | (7.55, 1.80, 0.34), -116.6 | (0.51, 0.82) / (0.61, 0.83) |
  | 9200 (at 1.3, -1.88) | ..._MidLeft_wobbleAnim | (4.39, 1.87, 2.99), -152.0 | (4.39, 1.86, 2.99), -152.0 | (0.39, 0.93) / (0.36, 0.93) |
  | 10200 (at 2.9, 0.25) | ..._FrontLeft_WobbleAnim | (16.86, 2.92, -1.02), -84.1 | (16.87, 2.64, -1.01), -84.1 | (0.52, 0.90) / (0.52, 0.86) |
  | 11800 (at 1, 1.37, -9) | ..._BackLeft_wobbleAnim | (6.87, 3.22, -11.82), -66.4 | (6.68, 3.32, -11.69), -63.0 | (0.44, 0.95) / (0.56, 1.03) |

  (Screen positions are Guybrush's feet, CameraGetScreenPosFromWorldPos: 0..1, y down.) Before
  the fix FrontLeft gave x -20 and BackLeft x 0.95, y 1.16. Left: the PC camera bobs (its y
  varies 1.5 - 3.1 m between probes: the WobbleAnim cameras' wobble chore, which the port does not
  play), and modes 4 / 5 still ease by "NavCam - Dampen" instead of the screen-edge triggers
  ("Trigger Horizontal / Vertical Percentage"): right after the FrontLeft switch the PC camera is
  at z -1.83 and drifts to -1.02 over ~2 s, the port's at -0.49 then -1.01. NavCam::Update 0x41189c
  is the place to read for both.
- Seen on the way: during the dialog the PC switches to the cutscene cameras (cam_cutsceneChore,
  cam_cutscene_shipPirateA / B, cam_cutscene: camera.lua's callback and prologue.lua:179 log
  them); the port keeps cam_nav_wobbleAnimation. Chores that contain cameras make camera layers
  (Scene::CreateCameraLayer 0x324d58, DestroyCameraLayer 0x32561c from
  ChoreAgentInst::PlaybackCompleted 0x20d150): not ported. Walk speed by frame cannot be compared
  (the PC's frames are uneven while it streams; use the log's ms column).
- Checks: ttarch, lua 100/100, walk 5200, meta (anm 4733, chore 1908, prop 744, scene 52, skl
  64); headless iPad 9000-frame new game: only the 2 known cms_ui_main.lua errors; PC-script run
  to frame 12000: 0 script errors.

## 2026-12-09: deck comparison branch merged into main
- Merged the deck-comparison branch (chores attach their agents, Walk Radius as PathTo data,
  always-active nav cams, Agent+0x3c in triggers = hidden). It had its own camera-change
  callbacks (62b08cb) - the same design as api_propcb.cpp; kept one copy (api_propcb.cpp,
  ScriptManager::camera_changed) and dropped the branch's SceneAddOnCameraChangeCallback,
  camera_changed helper and call_no_thread. RECON.md: both sides kept.
- Checks: ttarch, lua 100/100, walk 5200, meta (all types incl. d3dmesh / d3dtx / imap) ok,
  headless 9000 frames only the 2 known store errors; after the dialog Guybrush walks 3.16 m in
  60 frames from (0.04, -0.01, -4.02) with no start jump, on screen from (0.61, 0.83) to
  (0.74, 0.98) as the camera goes cam_nav_wobbleAnimation -> cam_nav_GuybrushShipMidLeft_wobbleAnim;
  render_shot at 4600 frames Guybrush mid-deck with LeChuck and the monkey on the upper deck;
  clickables in view: Jacques, LeChuckDemon (a click reaches Game_OnMouseL / LUp), the recipe;
  save round trip: only run-time movers differ (camera dummy, look-at, selection tokens).

## Phase 2 (2026-12-09): the game in a window with the mouse (PC)
- Platform: `plat_poll_events` (platform.h): raw quit / pointer move / button down-up (with SDL's
  click count) / wheel / key down-up (SDL key -> Windows virtual-key code); positions relative to
  the window. Vita: a stub returning nothing yet (front touch as the mouse comes later).
- `tests/play.cpp` (`play`): scripts at 30 updates a second, every shown scene with a view camera
  drawn each frame by priority (the first clears), the game's sound (SDL), and the input: window
  position -> viewport through the renderer's 4:3 letterbox; move -> 784 begin; buttons ->
  768/769/770 begin / end through InputSystem::pointer (agent under the pointer); the end of a
  double click also 772 end; wheel -> 801 / 802 begin + end; keys -> VK begin / end. F12:
  screenshot. Test options -i (viewport) / -I (window coordinates), --shot, --quit.
- Test (hidden window, real time): after the opening dialog, hover + click on LeChuck at viewport
  (0.509, 0.19) -> UI_OnRollOn, Game_OnRollOn, UI_OnMouseL, Game_OnMouseL, Game_OnMouseLUp, and the
  game runs demo.dlg use_leChuck: the picture switches to the over-the-shoulder close-up of
  LeChuck at the wheel. In a 1280x720 window, window x 0.507 maps to viewport 0.509 and the same
  click works; a point in the side bar maps outside (-0.1).
- tests/png_write.h: the PNG writer shared by render_shot and play.

## Phase 2 (2026-12-09): walking by dragging (the touch stick)
- iPad movement: Game_OnMouseL -> TouchStick_StartDrag (module_touchstick.lua): a drag thread
  waits while Input_IsLeftMousePressed() (core_input.lua: InputPCIsVKeyPressed(1), buttons not
  swapped) and the pointer moves past a threshold (GetDeviceDimensions pixels), then
  TouchStick_Activate; DirectControl_UpdateJoystick (directcontrol.lua) turns the stick into a
  move direction (AgentGetRightVec / ForwardVec of the camera, AgentRotateToLocal / ToWorld,
  GetFrameTime) and moves Guybrush along the walk boxes (WalkBoxesPosOnWalkBoxes).
- luaInputPCIsVKeyPressed 0x376a2c -> WinVKeyToInputCode 0x41b4f8 (VK 1/2/4 -> 768/769/770, keys
  keep their code) -> the device's key state: InputSystem now keeps the held buttons / keys from
  the begin / end events. InputPCMouseButtonsAreSwapped: false.
- Also ported: ControllerWait, ControllerGetContribution, ControllerSetTimePercent (0x38c958, =
  SetTime as 0..1), AgentRotateToLocal (0x34e870: by the inverse world rotation),
  AgentRotateToWorld (0x34f634), AnimOrChore to / from Lua (PushObject 0x3b15f4: the chore handle if
  set, else the animation; SetPropertyValue 0x3b2d50: SetAnimation / SetChore by the resource).
- Test (script_run -i, after the opening dialog): press at (0.5, 0.6) and drag 0.08 right, left or
  down: Guybrush walks continuously that way while the button is held - right (0.04, -4.02) ->
  (2.48, -5.23), left -> (-0.50, 1.01), down -> (3.29, -2.39) where the walk boxes end; release
  stops the stick. Headless 9000 frames: only the 2 known store errors.

## Phase 2 (2026-12-09): character animation - chore mixing, and the transform order fixed
- Characters stood in the rest pose (arms out) unless a chore had exactly one animation for them.
  Now `anim/mixer.*`: a chore's .anm resources per agent with their control animation's
  "time" (KeyframedValue<float>, flag 0x1000000: the position as a fraction 0..1 of the clip,
  keyed in chore seconds) and "contribution" (0x2000000, ChoreResource::kValueContribution);
  "additive" (0x6000000) empty in the chores looked at. Layers by group then mPriority, each
  bone's parent-relative transform lerped towards the layer's where the clip has a track.
- The renderer's layers: 0 the walk animator's idle ("Walk Animation - Idle":
  adv_everywhere_guybrushkeepalive.chore, 110 s, 37 animations: body idle sk20_idle_guybrush at
  priority 1, gestures 20, head 40, eyes 79-80, blinks 90) looping on the game clock; 1 the
  forward walk ("Walk Animation - Forward", e.g. sk20_move_guybrushwalkdeterminedship.chore) at
  the walk clock, weighted by the walk's contribution (scene/footsteps); 2.. every playing chore
  with the agent, at its controller's time and contribution. Renderer::set_clocks gets the game
  time and the walk clocks (play, render_shot).
- With the idle mixed in, the arms still stayed out: the transform product was wrong.
  Transform::operator* 0x8e14c (registers: r1 = a, r2 = b): rot = a.rot * b.rot, trans =
  a.rot(b.trans) + a.trans - a is the PARENT; Quaternion::operator* 0x8d4b0 is Hamilton a * b.
  The port's operator*(local, parent) had the right translation but rot = local * parent. Fixed in
  math/vec.h (rot = parent.rot * local.rot) and set_world_rotation (local = parent^-1 * world);
  anim/pose.h bone_chain / bone_local for the skeleton chain. Guybrush now stands in his idle with
  his arms down and swings his arms while walking.
- Effect elsewhere (deck probe after the dialog, walk 3 m): same path and cameras; the rocking
  camera cam_nav_wobbleAnimation, attached to a rotating dummy, moves ~0.1 m (y 1.796 -> 1.700)
  and tilts; Guybrush's screen y 0.830 -> 0.803. Headless 9000 frames: only the 2 known store
  errors; footsteps still play (47 in the opening + 3 for a 1.9 s walk).

## Phase 2 (2026-12-09): text on screen (subtitles, hover names, hints)
- Text agents: "Text String" + "Text Font" (Handle<Font>); module_text.prop keys named from the
  binary's strings (tmp/crcnames.py): Text Scale / Kerning (+0x4f0, advance multiplier) / Leading
  (+0x4f4, line multiplier) / Width (SetWidth 0x231cf4 stores x100, wraps above 10; GetWidth
  0x2321a0 / mFontScale) / Alignment Horizontal (bits 0-2: 1 left, 2 centre, else right) /
  Alignment Vertical (bits 3-5: 8 top, 0x20 bottom, else centre) / Reference Screen Size (default
  800 x 600, UI 1920 x 1080) / Max Lines To Display / Shadow Height + Color / Offset /
  Non-Proportional Text Scale; also Extrude, Skew, Confine, Background, Min Width / Height, World
  Space Z, Render Layer, Percent To Display, Playback Speed, Dialog File / Dialog 2.0 File / Node
  Name / Text Resource (not used here).
- RenderObject_Text::RenderFX 0x2352d4: a 2D overlay - the agent's position through its scene
  camera (WorldPosToViewportPos), y flipped, into an orthographic space of the reference height
  and the viewport's aspect (MatrixOrthographicOffCenterLH). Layout in font pixels.
- Font (.font): mHeight, mFontScale, mGlyphInfo (per character code: page, TRect<float> on the
  page, mWidth, mHeight; GetGlyphInfo 0x21a6b0 falls back to glyph 0 for an empty rectangle),
  mTexturePages (T3Texture in the file). weathered_sf_30: height 50, scale 1, 256 glyphs, 1 page.
  render/font.*, render/texture.* decode_texture for embedded textures.
- render/text.cpp: per shown text agent, words wrapped, lines aligned, shadow then text, one quad
  per glyph; Renderer::draw_scene draws its scene's texts after the meshes. render_shot now draws
  every shown scene by priority (as play).
- AgentSetWorldPosFromScreenPos (0x34b11c -> LuaHelperFunc_GetWorldPosFromScreenPos 0x341e00 ->
  Camera::ScreenPosToViewportPos 0x8b338) was a no-op: ui.lua pins interface elements to screen
  positions with it. Ported (the inverse projection at the agent's depth, or the given depth).
- Results: subtitle during the opening dialog (ui_subtitle at (-3.38, -2.44, 0), cam z 45.77,
  fov 10, left-aligned, width 12 = 1200 ref px, 2 lines, shadow 3.2): LeChuck's line in
  weathered_sf_30, 2 lines, the rest paged by the script. After the dialog with the cursor on
  LeChuck: the hover name "LeChuck" at the bottom; the tutorial hint top left ("To walk around,
  hold and drag in the direction you want to go. ...") with its gear icon - on screen only since
  AgentSetWorldPosFromScreenPos works (its anchor was at x -4.91, off the 4:3 view).

## Phase 2 (2026-12-09): cut-scene cameras and keyed agent properties in chores
- The opening dialog showed open sea: the view stayed on the deck's nav camera. A chore that
  animates the scene agent gets its own camera layer (ChoreAgentInst::SetAgent 0x20bcec ->
  Scene::CreateCameraLayer 0x324d58, named after the chore); the scene agent's keyed property
  "Active Camera" (KeyframedValue<String>, "<chore>:<camera>") puts a camera on it. In
  demo_cs_demoopening_e1_25: cam_cutsceneChore at 36.66 s, cam_cutscene_shipPirateA 40.44,
  ..._shipPirateB 76.33, ... cam_cutscene 80.86, cam_cutsceneChore 99.84.
- Agent resources (ChoreResource mbIsAgentResource, named after the agent) carry keyed property
  values (KeyframedValue<T> named by the key, flags 0x5000020). Names in the opening (from the
  binary's strings): Active Camera, Field of View, Clip Plane - Near / Far, Depth Of Field
  Enabled / Near / Far / Fall Off - Near / Far, Runtime: Visible, Walk Animation - Idle /
  Forward, Style Idle, Style Guide, Render Axis Scale, Render Global Scale, Render Constant Alpha,
  Light Intensity, Light Color, Phoneme Enable, contribution. Port (scene/chore_play.cpp): from
  each track's first key the value at the chore time (floats interpolated, others held) - Active
  Camera -> Scene::chore_cameras (rebuilt every frame; view_camera() prefers the newest),
  Field of View / clip planes -> the camera, Runtime: Visible -> hidden, other keys set on the
  agent's properties when they change (objects compared member by member).
- Animation mixer: a chore resource that is itself a chore adds its layers (Elaine's
  sk03_elainetiedup_*.chore); resources with mBlocks play only inside them, and a pose resource
  (mbNoPose false) keeps the frame at its last finished block under everything else (the
  agent's resting pose in the chore).
- Result: the opening cuts between the cut-scene cameras (sky establishing shot, over LeChuck's
  shoulder with the monkey raised, Elaine close-up with her expressions); after the dialog the
  deck camera returns. Open: Elaine's arms stay out (tied behind her in the game - not found in
  the cut-scene's animations yet); depth of field, lights and styles are set as properties but
  not drawn; camera-change callbacks are not called for chore camera layers.

## Phase 2 (2026-12-09): dialog choices on screen and by mouse
- Nothing new was needed for the choice screen itself: the dialog runtime's new-choice callback
  (the dialog code) runs dialog.lua, which fills ui_dialog.scene's text agents
  (ui_dialog_choice1..4) and shows its frame and marker; text rendering and screen pinning now
  draw them. Test (`DialogRun('flotsambeach_guybrush_mcgee.dlg', 'McGee')` on the ship after the
  opening, render_shot at frame 5600): the four choices in the box, the marker beside the hovered
  one (Dialog_OnMouseMove / OnRollOn); a click on "What happened to your legs?!" (0.35, 0.807)
  -> Dialog_OnMouseL with the choice agent -> item 2, flotsambeach_guybrush_mcgee_legs_e1_3.chore.
- Keys: GameWindow_PlayMode::OnKeyDown queues the key with the agent under the cursor
  (GetAgentAtScreenPos, as for mouse buttons): InputSystem::key. Dialog_OnMouseL (also mapped to
  Enter) acts only on event.agent; the arrow keys (Dialog_OnUp / OnDown -> Buttons_OnDown) move
  the highlight but no script moves the cursor, so Enter picks what is under the cursor - the
  original's behaviour (the iPad and the Vita use touch).
- Regression found and fixed before committing: script_run / play `-i` inputs other than
  buttons stopped moving the cursor (drag tests failed); bisected by building the last four
  commits in a scratch worktree (tmp/bisect, removed) - all fine, the uncommitted change was the
  cause.

## Phase 2 (2026-12-09): the menus (start-up and pause)
- The iPad boots into Telltale's store front-end (_boot.lua: `if FileExists("cms_ui_main.lua")
  then require it`), which needs downloaded store data (mShipDataParsed: the 2 errors every run
  had) and never reaches the game's menu. Port choice: FileExists reports cms_ui_main.lua as
  absent (TOMI_STORE=1 keeps it), so _boot.lua takes the other builds' path: Legal.lua ->
  Episode_Boot -> Menu_Load / the episode menu (ui_menu.scene, mode 9, menu.imap). The 9000-frame
  run (Game_New at 300) now has 0 script errors.
- Menu labels are text agents with "Text Dialog File" + "Text Dialog Text Resource" (constants.lua
  kTextDialogItem; e.g. TextNewGame, ButtonNewGameYes in ui_text.dlg): RenderObject_Text::CreateText
  takes the text from the dialog resource (DialogResource::GetText). Renderer::text_lookup ->
  dialog_item_text (api_dialog.cpp), connected by play / render_shot.
- luaAgentHide(agent, hide, children) 0x34e118: with the third argument Agent::HideChildren
  0x31c1ec (every node below, recursively) - the menu pages show / hide their parents this way
  (MenuNewGame Enter: AgentHide(ui_menu_newgame_parent, false, true)). Ported; Agent::SetVisibile
  0x31c078 also hides the scene of a scene agent. One function for it now (node.cpp
  set_agent_hidden: flag, "Runtime: Visible", scene) - used by AgentHide and by chores' keyed
  "Runtime: Visible" (which had set only the flag: ui_menu_background stayed undrawn with
  Runtime: Visible false while not hidden).
- Results: start-up menu (Save & Load, New Game, Settings, Resume Game, the Chapter 1 board);
  New Game -> "Ready to start a new game?" -> "Yes, I am!" -> Game_New, the ship scene opens;
  Settings -> Gameplay Settings (Hint Frequency, Pop-Up Text, Subtitles, Back); in the game Esc ->
  UI_OnButtonMenu -> the same menu over the paused game; Resume Game -> mode 1 with hints / ui /
  game maps. Open: some settings-board areas draw white (a texture effect not handled).
- render_shot prints what each scene drew (meshes, texts).

## Phase 2 (2026-12-09): the inventory, render layers, scene priority, texture overrides
- I / Tab / middle mouse -> UI_OnButtonInventory -> mode 7, inventory.imap, ui_inventory.scene.
  Items show as ui_icon.d3dmesh quads whose texture color_000.d3dtx the script swaps for the item
  picture: ShaderOverrideTexture(agent, texture, new) / ShaderOverrideAllTextures(agent, new)
  (luaShaderOverride* - RenderObject_Mesh texture slots +0xd4; were no-ops). Ported as per-agent
  overrides applied where the renderer picks a texture (ShaderOverrideAllTextures returns an
  empty table: the meshes' texture names live in the renderer). In the opening: breath mints and
  the enchanted sword.
- The icons still did not show: "Render Layer" (Renderable::kPropKeyRenderLayer; icons 25,
  parchment 10, scroll edge 50) orders drawing, "Render Depth Test" false (icons) / "Render Depth
  Write" switch the depth buffer. The renderer now sorts by layer, then opaque before blended.
- Picking chose LeChuck behind the inventory's examine button: every scene had priority 0. The
  priority is the scene agent's "Scene Render Priority" (module_scene.prop 0; ui_inventory 20,
  ui_main 40, ui_subtitle 50, ui_overlay 60, ui_menu 70, fx_overlay 10, ui_titlecards 11,
  ui_clickcircle 999999999); Scene::GetPriority 0x32164c reads +0x100. Read every frame now:
  draw order and picking (higher wins) follow it.
- "Render Texture Overrides" (Renderable::kPropKeyTextureOverrides, Map<String, String>: mesh
  texture -> texture; "" = not drawn): the menu's language flags, the sunset sky domes of
  adv_ocean_demo (env_flottownbg* -> env_flottownsunsetbg*), LeChuck's ship (red wood, sails,
  windows), door, paper, flags, buttons, selection tokens. The deck is now a sunset with a
  red-trimmed ship, as the data says.
- "Render Constant Alpha" (kRenderAlpha; < 0 = opaque) multiplies the agent's alpha (the unselected
  language flag at 0.25).
- Tested (script_run -i): open with I; click the mints -> "clicked an item", "Activating the item";
  the examine button -> guybrush.dlg examine_breathMints ("Fizzy Phil's Breath Mints - Give Your
  Mouth the Gift of Fizz."); Close -> mode 1 with the game maps. Using a selected item on the
  scene (probably by dragging it out of the scroll) not tried.

## Phase 2 (2026-12-09): the Vita app (TOMI.vpk), touch, the game program
- src/app/game_main.cpp: the game program for both platforms (PC build/pc/tomi.exe <folder>; Vita
  build/vita/TOMI.vpk, title TOMI00001, data in ux0:data/tomi). It mounts every .ttarch of the data
  folder in name order (plat_data_list, new in platform.h), boots _boot.lua, 30 updates a second,
  draws every shown scene by priority, sound through the engine's mixer. Test switches in the data
  folder: autorun.txt ("frame:lua" lines, as -x) and pvrtc-off.txt.
- Vita input (plat_vita_gl.c plat_poll_events): the front panel (1920 x 1088) is the mouse - every
  buffered sample since the last frame, oldest first, so a tap between two frames still clicks;
  START / CIRCLE = Esc, SELECT / TRIANGLE = I, CROSS = Enter, d-pad = arrows.
- Vita3K (tools/vita/run_vita3k.ps1, rewritten for this game; the earlier port's copy was never
  adapted): boots to the menu (log in vita3k.log; log.txt through the junction stays empty there).
  Tapping New Game / "Yes, I am!" with the mouse starts the opening. C heap about 25 MB after the
  opening.
- Crash in SoundSystem::render (a decoder's vtable read as 0) right after sounds started: libstdc++
  references pthread_mutex_lock only weakly, and the VitaSDK's libpthread was not linked in whole,
  so every std::mutex lock was a no-op on the Vita and the mixer thread raced the game thread.
  Fixed: -Wl,--whole-archive -lpthread. (The audio thread's stack also went from 64 KB to 512 KB:
  Vorbis decoding.) vita-elf-create then crashed (0xc0000374): tools/vita/text_gap.ld from an earlier port.
- Vita3K draws some PVRTC textures wrong through the GPU path (the cutscene vignette quads as flat
  translucent bands); decoded on the CPU (pvrtc-off.txt) the picture matches the PC. The GPU path
  stays the default for the real Vita (an eighth of the memory); the emulator script turns it off.
  Not yet seen on hardware.

## Phase 2 (2026-12-10): Elaine's tied-up pose - looping background chores, PlayAnimation layers
- Elaine's body had no animation layer at all in the opening, only face ones (eyes, brows,
  blinks), so her arms stayed in the skeleton's rest pose. Her tied-up idle
  (sk03_idle_elainetiedup.chore -> .anm, every one of the 101 bones tracked) comes from dialog
  background chores (DialogBase::mhBackgroundChore): the opening item cs_demoOpening has
  bg_demo_advcancel_shipb.chore (Elaine, Guybrush, LeChuck idles, the wheel spinning, ...), the
  other demo.dlg items bg_demo_elaine*.chore. These chores are 1 - 3 s long and the port ended them
  after one pass; RunBackgroundChore keeps them until the item / branch / dialog stops them.
  Now they loop (dialog_manager.cpp, the three places they start).
- PlayAnimation(agent, anm) controllers (the hair / feather blowing: sk03_idle_elainehairblowing,
  sk14_idle_lechuckdemonfeatherblowing, ...) were never drawn: the renderer took only .chore
  controllers and the controller did not know its agent. Controller::agent now; the renderer adds
  the clip as a layer of its own (looping) for that agent.
- A "Walk Animation - Idle" given as a single .anm (LeChuck's) ran on the game clock without
  wrapping: frozen on its last frame. Wraps now, as the chore form did.
- Debug: TOMI_LAYERS=<agent> prints the playing chores and the agent's layers (clip, time, weight,
  group, priority) per drawn frame; pose_check prints the bones an animation leaves untracked.

## Phase 2 (2026-12-10): lip sync drawn
- The lip-sync state (dialog/lipsync.cpp: per agent the active phoneme entries with their
  contribution and priority, fed by the voice lines' Phoneme keys) now reaches the renderer
  (Renderer::set_lipsync; the game, play and render_shot pass dialog_system(sm).subtitles.lipsync).
- The mouth animations (<agent>_phoneme_<shape>.anm from the agent's .ptable) are one-frame
  poses (0.033 s) of 15 face bones (Elaine: 15 of 101). Each active entry is a layer at time 0,
  weight = its contribution, in a group above every chore, ordered by its priority (+100 per
  key): the newest shape wins as it fades in, the older ones fade out under it.
- Entries are keyed by the agent's lower-case name (the renderer's lookup).
- Check (TOMI_LAYERS=Elaine around frame 3500 of the opening): the shapes change frame by frame
  (I / LL / TH / MM over the neutral "Default" at 0.2 - 0.7); LeChuck has his while he speaks,
  Guybrush none while silent. Not yet: Phoneme Override, Phoneme Base Animation, the expression
  tables (sk03_elaine_angry.ptable ...) switched by the dialog's styles.

## Phase 2 (2026-12-10): mood mouth shapes - findings
- A mood's mouth shapes are a second phoneme table per character (sk03_elaine_angry.ptable,
  _surprised, _worried; 74 tables in Ch. 1). They are set on the agent's "Phoneme Table"
  (crc 0x1641e320e6ab658d) by KeyframedValue<Handle<PhonemeTable>> tracks in chores. The chore
  property reader skipped every Handle<> track; Handle<PhonemeTable> is now read and applied like
  the other property tracks, and LipSync picks the table up at the next key.
- In the opening only one such track plays (LeChuck back to sk14_lechuckdemon.ptable at 96 s);
  Elaine's mood changes there are body transitions only (sk03_elainetiedup_toangry.chore etc.,
  animations without a table).
- The mood idles that carry the tables (sk03_idle_elainetiedupangry.chore, sk14_idle_
  lechuckdemonangry.chore, ...) are referenced only from the 21 .style files: Telltale's acting
  system (StyleGuide -> ActingPaletteClass -> ActingPalette -> ActingResource) chooses them.
  Not ported; the .style files do not parse yet (ActingOverridablePropOwner's block: "block 256,
  read 8", 1633 bytes left in elaine_tiedup.style).

## Phase 2 (2026-12-10): style idles (moods) and their mouth tables
- **.style files load** (21 in Ch. 1, every byte used). Three custom serializers:
  ActingOverridablePropOwner (0x24fe94): optional marker 0xBEEFF00D + mSerializationFlags, then
  unless flag 1 the "overridable values" PropertySet. StyleGuide (0x26010c; found through its
  class description's operation 0x14): the members, then when mFlags bit 1 a count + palette
  classes. ActingPaletteClass (0x2587ac): members, count + palettes, count + palette groups.
  ActingPalette (0x253140): members, count + resources. Ptr<T> reads as the T itself (the
  DCArray<Ptr<...>> members in the schema have flag 1, "not serialized" by the generic path).
  meta_check: -dump <file> prints a parsed file's shape.
- **What a guide holds**: palette classes = moods (Default, Angry, Stern, Worried, Surprised,
  Devilish, Confused, Cocky, ...), each with palette groups ("Default") whose mIdle is the mood's
  idle chore (sk03_idle_elainetiedupangry.chore), plus talking idle / mumble mouth / transitions
  (empty in the opening's guides).
- **What drives it**: chores key the agents' "Style Guide" (guide name) and "Style Idle" (mood
  name) properties (the opening: Elaine, LeChuck, Guybrush, Jacques). Style::StyleIdleChanged ->
  ProcessIdleVal -> StyleGuide::FindPaletteClass -> ActingPaletteClass::AgentTransitionPaletteClass.
  The mood is processed only while a bool property is true; module_style.prop's "Style Idles On"
  is false and no script sets it: Style::AddAnimatedValue / RemoveAnimation (0x26b35c / 0x26bde0)
  call SetAgentStyleIdlesOn while an animation carries style values for the agent.
- **Port** (scene/style.cpp, StyleSystem, after the footsteps each frame): idles on = "Style
  Idles On" or a playing chore keys the agent's style; on a change the mood's default group idle
  plays looping (fade 0.5 s, transition-in if any), the old one fades out and stops. Opening
  (0 script errors): Elaine Default -> Angry -> Stern -> Worried -> Surprised -> ... -> Default,
  LeChuck Default / Devilish / Surprised / Angry, Guybrush Stern / Confused / Cocky, Jacques.
- **Mouth tables follow**: the mood idles key "Phoneme Table" (sk03_elaine_angry.ptable ...).
  Keyed properties are now resolved by controller priority (a stand-in for AnimationMixer's
  priority on keyed values): a property keyed by a higher-priority playing controller is left
  to it; style idles have 1000, so the dialog background chore (its nested tied-up idle keys the
  normal table) no longer overwrites the mood's. A controller fading out to stop keys nothing.
  lipsync logs each agent's table change (debug).
- Not yet: talking idles, mumble mouths, transition-out, palette (fidget) idles with their
  timings and overridable values, StyleGuideRef, the exact fade curves.

## Phase 2 (2026-12-10): depth of field (the port's own, after the PC release's shaders)
- The iPad build has the code (T3AfterEffectManager::PrepareActiveEffectsList activates effect
  0x1e with the camera's DOF on, behind a global switch) but ships no blur / depth-of-field
  shaders: the iPad never draws it. The cameras still key "Depth Of Field Enabled", "Depth Of
  Field - Near" / "- Far" and "Depth Of Field Fall Off - Near" / "- Far" (opening, menu).
- The PC release (pc/, MonkeyIsland101 data) has the shaders as D3D9 bytecode in .t3fxb files
  (scenedepthoffield, fx_gaussianblurx1..x4, fx_depthoffield); read with the system's
  d3dcompiler_47 D3DDisassemble (tmp/d3ddis.py; nothing of it in git). Their math:
  scenedepthoffield writes the blur amount as alpha 0.5 +- 0.5: a linear ramp from 0 at
  near / far to 1 one fall-off before near / after far (eye distance). Gaussian passes: 5-tap
  (1 4 6 4 1) / 16, into a square buffer of a quarter of the long side rounded up to 128 / 256 /
  512 (T3AfterEffectBufferManager::GetGaussBufferSize), twice (GaussX1, GaussX2). Composite: the
  amount is the largest of the pixel and four taps 1.25 % of the screen away; the blurred colour
  is GaussX2 softened by the same taps (centre 1, taps 0.05 each, / 1.2); a linear mix.
- Port (render/dof.cpp): the same math on GL - the 3D scene (the first drawn) into an
  off-screen colour + depth texture, the amount from the depth buffer (linearised with the
  camera's clip planes) instead of a separate pass. PC check (on vs off, render_shot): cut-scene
  shots change in ~23 % of the pixels (the background's edge energy about halved), the rest
  identical; the menu's camera has it on but nothing of the menu lies outside its sharp range.
- Vita (Vita3K): render target and depth texture are accepted and the scene renders into the
  target (debug: the target alone shows the picture), but the composite comes out black - not
  solved (the depth or blur textures read as nothing there?). Off by default on the Vita
  (dof-on.txt in the data folder turns it on; dof-off.txt off everywhere; TOMI_NO_DOF for the
  test programs).

## Phase 2 (2026-12-10): frame-rate counter, 60 fps target, first measurements
- The game program (src/app/game_main.cpp) now targets 60 frames a second (vsync interval 1;
  fps30.txt in the data folder: 30) and advances the game by each frame's real time (clamped to
  1/240 .. 1/15 s). autorun.txt's frame numbers are now 1/30 s of game time.
- On-screen counter (src/app/fps_overlay.*; fps-hide.txt hides it): three lines in the top-left
  corner - frames per second (green), update ms (yellow), draw + present ms (cyan), averaged
  over a second, drawn with its own 3 x 5 pixel digits. The same goes to the log once a second
  with a breakdown from named timers (src/engine/profile.*: chores, scenes, input, dialog, sound,
  footsteps, style, scripts, draw scenes, skinning, anim mix).
- Vita3K, ms per frame: main menu 57 fps (update 6-8, draw 4). Opening
  cut-scene 6-10 fps: draw scenes 40-85 (CPU skinning 11-25 of it), scripts 26-55, style ~14,
  footsteps ~14, input ~8, chores 6-10, sound 1-4. The emulator varies by up to 2x between runs.
- Hover picking (a ray against every selectable agent) now runs only when the cursor moved,
  events wait, or every 6th frame: input 8 -> ~2.5 ms in Vita3K. Footsteps and style skip
  hidden scenes; footsteps tests for its property before copying it (small gains).
- PC (tomi.exe, same cut-scene): draw scenes ~10, skinning ~4.5, scripts ~3.5, footsteps ~1.7,
  style ~1.3 - the same order. 60 fps in Vita3K needs much more: skinning on the GPU, fewer /
  cheaper draw calls, and the per-frame property lookups and script costs reduced.

## Phase 2 (2026-12-10): skinning on the GPU
- Skinned meshes (mesh bones <= 100) get two more vertex arrays: three mesh-bone indices and
  weights per vertex (no bone: index 0, weight 0). Per drawn mesh a bone palette - per mesh bone
  the rest -> now rotation q = now.rot * conj(rest.rot) and translation t = now.trans - q(rest.trans),
  t.w = 1 when the skeleton has the bone - goes to the vertex shader as two vec4 uniform arrays;
  the shader does the CPU's linear blend (sum of w (q p + t), divided by the summed weights of the
  bones the skeleton has; normals q n). More bones, or TOMI_CPU_SKIN=1: the CPU path as before.
- Palettes are per drawn item, so two agents sharing a mesh no longer overwrite each other's
  skinned vertices (the CPU path wrote into the shared mesh's buffer).
- Check: render_shot of three opening frames, GPU vs CPU skinning: largest pixel difference
  2 / 255 (rounding). PC (tomi.exe, same cut-scene): skinning 4.5 -> 1.0 ms (mixing and
  palettes left), draw scenes 10 -> 3 ms. Vita3K: the cut-scene 9 -> 14-16 fps (draw scenes
  40 -> 25-28 ms; the emulator varies between runs), picture fine.

## Phase 2 (2026-12-10): property lookups remembered
- PropertySet::find (GetKeyInfo) scanned the set's keys one by one, then each parent - found
  by name in the cache's map - recursively, on every call; agents inherit several module sets
  with many keys, and the renderer, footsteps, style and scripts ask every frame.
- Now each set remembers its answers (key and owner, "not there" too) until any set's structure
  changes: a global version bumped by key add / remove / clear / replace, assign, the cache
  loading / creating / flushing sets, and every place that edits `parents` (world.cpp scene and
  agent setup, api_property.cpp PropertyAddParent / RemoveParent, save_load.cpp). Value changes
  keep the answers (keys stay where they are). TOMI_NO_PROP_MEMO=1 bypasses it;
  TOMI_PROP_MEMO_CHECK=1 recomputes every remembered answer and logs mismatches: none over the
  whole opening with McGee's dialog.
- Note: the opening is not deterministic run to run even without the memo (two plain runs:
  54 differing log lines, from the random ship chatter on) - the Lua random generator's seeding;
  to look at separately.
- PC (same cut-scene): footsteps 0.9 -> 0.1 ms, style 0.6 -> 0.1, draw scenes 3 -> 2.
  Vita3K: 15 -> 27-29 fps; draw scenes 27 -> 11 ms, footsteps / style ~5 -> <1. Left per frame:
  scripts ~18 ms, chores ~4.6, skinning ~4.5 (mixing + palettes), anim mix ~1.7.

## Phase 2 (2026-12-10): the "scripts" cost was the triggers
- TOMI_SCRIPT_PROFILE=1 times every script thread ("lua:<file>:<line>" of its function) and every
  engine function the scripts call ("api:<name>"), into the per-second breakdown. In the opening
  cut-scene they add up to almost nothing; the section's time went to update_triggers (now timed
  on its own, with the threads' wait conditions, thread cleanup and property callbacks).
- update_triggers asked PropertySet::has_parent ("module_trigger.prop", "module_selectable.prop")
  for every agent of every scene, and again for every agent per trigger: a walk up the parents by
  name with lower-cased copies, uncached. has_parent now remembers its answers with find's
  (same structure version; TOMI_NO_PROP_MEMO bypasses, TOMI_PROP_MEMO_CHECK checks - no stale
  answer over the opening with McGee's dialog).
- PC (same cut-scene): triggers 1.9 -> 0.3 ms, the scripts section 2.0 -> 0.3. Vita3K: 28 ->
  39-53 fps; scripts ~18 -> ~2 ms. Left per frame: draw scenes ~11 (skinning ~4.5 of it: mixing
  and palettes), chores ~4.5, triggers ~2, anim mix ~1.7.

## Phase 2 (2026-12-10): chores, triggers and posing made cheaper
- Breakdown inside World::advance (walkers, chore apply, chore props, navcams): applying keyed
  properties compared each track's agent with every scene's name, both lower-cased anew, and the
  priority check looped over every other controller's tracks the same way. Now each prop track
  keeps its lower-case agent (made when the chore is read), scenes keep their lower-case name,
  and the priority check only runs when a higher-priority controller plays.
- update_triggers finds each scene's triggers and (non-trigger) selectables once per frame
  instead of testing every agent again for every trigger (same pairs tested as before).
- Posing for skinning: the skeleton's rest pose is made once per skeleton; the mixed pose once
  per agent and skeleton per drawn scene (shared by an agent's meshes); each controller keeps its
  parsed chore (no name lookup per agent per frame), and parsed chores index their resources by
  agent, so chore_layers no longer scans every resource.
- Checks: renders of opening frames 2400 / 3500 pixel-identical to before; 0 script errors over
  9000 frames; the memo check finds no stale answers.
- Vita3K, opening cut-scene average over ~110 one-second samples: 47 -> 53 fps (29 - 57; the
  menu 57). Per frame: draw scenes ~12.7 (posing 5.0 of it, mixing 1.7), chores 1.5, scripts 1.0,
  triggers 1.0, navcams 0.9.

## Phase 2 (2026-12-10): draw loop and posing pass (no measurable gain in Vita3K)
- Property names' hashes are kept per literal (key() in the renderer); each mesh part keeps its
  textures as resolved without overrides; opaque items of a layer are grouped by mesh; the draw
  loop sends only GL state that changed (vertex buffers when the mesh repeats, bound textures,
  blend / depth state, the alpha-test / alpha / lightmap uniforms). Chore resources keep their
  clip / nested chore once looked up; TOMI_LAYERS is read once.
- Checks: opening frames 2400 / 3500, the menu (1100) and the inventory over the deck (4700)
  pixel-identical to the earlier references; 0 script errors.
- Vita3K, opening cut-scene: average 51 fps over ~110 samples (53 before: within the emulator's
  noise). The new split: building the draw list ~8.5 ms per frame (posing 5.4 of it, mixing 2.0),
  the draw calls ~3 ms. What is left is mostly the posing (gathering every playing chore's layers
  per skinned agent per frame, the mix, the palettes) and the emulator's own variation; a run on
  the real Vita is the better measure now.

## Phase 2 (2026-12-10): posing - Guybrush and LeChuck were still skinned on the CPU
- The renderer now indexes the playing controllers by the agents they animate once per drawn
  scene (PlayAnimation controllers and chores via ChoreAnims::by_agent, in controller order), so
  each skinned agent visits only its own; same layers, same order (pixel-identical).
- Timers inside skinning (pose skeleton, pose layers, anim mix, pose palette) left ~2.4 ms per
  frame unexplained in Vita3K: the CPU fallback. sk14_lechuckdemon.d3dmesh has 148 mesh bones and
  sk20_guybrush.d3dmesh 104, over the GPU palette's 100 - both were skinned and re-uploaded on the
  CPU every frame. The palette now holds 160 bones (320 vec4 uniforms); the Vita's shader compiler
  (Vita3K) takes it. Meshes still over the limit are logged ("skinned on the CPU: ...").
- Checks: 0 script errors; renders differ from the CPU-skinned references only at a few edge
  pixels of the two characters (0.001 % beyond 8/255: float rounding).
- Vita3K: skinning ~5.2 -> 3.1 ms per frame, draw items ~8.1 -> 6.5; the cut-scene average
  52.5 fps (the emulator's noise hides the gain in the average). Per frame now: draw scenes ~10.8
  (draw calls 3.4, mixing 2.0), chores ~1.8, scripts / triggers / sound / navcams ~1 each.

## Phase 2 (2026-12-10): missing textures / no sound reported - diagnostics
- Reported (most likely on the real Vita): many textures missing and no sound.
- New log lines: "texture missing: <name>" once per texture that does not load or upload; on the
  Vita "PVRTC upload WxH b bpp level m: GL error 0x.." for a failed compressed upload; "audio:
  port N open, R Hz stereo" and every ~5 s "audio: peak P" (the mixer's loudest sample).
- Vita3K with the GPU's PVRTC path (as on the console: run_vita3k.ps1 -GpuPvrtc): no texture
  missing, no upload error; audio port open, peaks up to 31538 during the opening. PC tomi.exe:
  no texture missing, audio open. So not reproduced off the console - the console's log.txt is
  needed (ux0:data/tomi/log.txt). Test switch there: pvrtc-off.txt (textures decoded on the CPU).
- PC follow-up (reported on the PC: white on the title, the camera wrong at the start, green
  lines on the clouds, no sound). PC audio now logs its device and the peak every ~5 s: play.exe
  here opens the default audio device via WASAPI at 44100 Hz, peaks ~3000-13000 during the
  opening - the mix is not silent. TOMI_UNTEXTURED=1 logs every mesh part drawn without a texture
  (white): none on the title menu (frame 1100), which has no near-white pixels either. Waiting
  for screenshots (F12 in play.exe) and how the game is started.
- Reference screenshots (the original game): the opening's first shot is a night storm
  (dark blue, stars, rain, title card text); Elaine sits inside a thick coil of rope (obj_ropeElaine).
  Fixed: the first camera (chore camera tracks hold their first key: cam_cutsceneChore from the
  start). Found: the port's first shot is mostly one colour (no night lighting, sky, rain, stars;
  ui_titlecards draws nothing). The rope is drawn, attached to Elaine (scene props: parent agent
  Elaine, parent node = her root joint), at her position, its 5 mesh bones all in
  obj_ropeelaine.skl - so its pose is the suspect (bone scale keys are not applied by the port's
  posing). TOMI_LAYERS=<agent> now also logs the agent's skeleton, bone mapping, parent, position.
- Elaine's rope fixed: "Scene: Attach Node" (Symbol: a joint of the parent's skeleton; the rope's
  is Elaine's root joint) was ignored, so obj_ropeElaine (a coil 0.35 m tall around its origin)
  sat at Elaine's agent origin, at deck level, hidden under her. Agents now keep attach_node; the
  renderer draws them at local . (parent's posed joint) . parent's world (Renderer::bone_pose,
  posing the parent if not posed yet this draw). Elaine's root joint is at 0.97 m: the coil now
  spans ~0.94 - 1.32 m, round her torso. Frame 3500 (her close-up): 11.8 % of the pixels change,
  all in the block round her middle; 0 script errors. TOMI_LAYERS also logs bind / posed bounds.

## Phase 2 (2026-12-10): scene lights - groundwork (off by default)
- module_light.prop key names (recovered from the program's strings, tmp/crcnames.py): Light Type
  (LightType mLightType: 0 directional, 1 point, 2 ambient by the scene's use), Light Color, Light
  Intensity, Light Dimmer, Light Turned On, Light Min / Max Distance, Light Wrap Around, Light
  Groups (Set<String>), Light Key Light, Dynamic on LightMap, Light Bump *, Light Spot *. Agents:
  "Render Lighting Groups" (Map<Symbol,Symbol>: mesh lighting group -> light group); mesh parts:
  mLightingGroup (now MeshData::Set::lighting_group). adv_ocean_demo has 75 lights in groups
  (ShipA / ShipB / island / clouds / stars / ocean / Guybrush / LeChuckDemon / logo_* / fog ...).
- The iPad shaders (.t3fxb) are GLSL text (read in tmp only, not copied): per-vertex lighting =
  base colour + an ambient term built from spherical-harmonic-like coefficients + up to three
  lights, each with attenuation (1 - max(d - min, 0) * k) squared and N.L scaled and biased
  (wrap-around).
- Port (render/renderer.cpp, TOMI_LIGHTS=1): lights gathered per drawn scene; per mesh part its
  lights by group (ambient summed, four strongest point / directional), shaded per vertex; parts
  with a lightmap and unmatched parts keep the old fixed light. First result: far too bright
  (intensities of 100 - 500; the opening shot saturates) - the iPad scales / normalises the light
  values before the shader (and builds the ambient term from several lights): to be decompiled
  (the code that fills the shader's light constants). Off by default: the picture is unchanged
  (one pixel of rounding).
- Decompiled (tmp/light.c, tmp/setlights.c, tmp/findlights.c; not in git):
  - LightInstance::GetFinalLinearColor 0xa87ec: Light Color (gamma -> linear when a global switch
    is on) x Light Intensity (+0x38); the dimmer applied unless asked not to; alpha from +0x3c.
    No normalisation: intensities of 100 - 500 are used as they are (their lights fade out by
    distance or belong to groups few parts use).
  - LightInstance::GetDirection 0xa9100: the light agent's Node::Forward (its rotation), not its
    position.
  - T3EffectLightsInterface::SetLights 0x3f5738 (per drawn object, its LightGroupInstance): clears a
    spherical-harmonics ambient (_SHClear 0x3f4970); every directional light of the group is
    projected into it (_SHProjectDirectionalLight 0x3f52f8: direction into the object's frame,
    the final linear colour, a wrap-style weighting with 0.5 / 1 constants) - directional lights
    light softly through the ambient term, not with a hard N.L; up to four point-light slots,
    those with a partial weight (< 1) also projected into the ambient, the others lit per vertex
    with the squared (1 - (d - min) / (max - min)) fall-off.
  - LightGroup::FindLights 0x31f5f4 sorts a group's lights for an object (by position / radius);
    FindLightLocalAmbient 0x31f3dc picks an ambient light near the object.
- So the first attempt's errors: directional lights lit with a hard N.L from their position (should
  be soft, from their rotation), point lights chosen without the iPad's sorting, colours not made
  linear. Next: implement this model (SH ambient from directional + ambient lights, four point
  lights), then compare with the reference shot.
- Implemented the iPad model (TOMI_LIGHTS=1, still off by default): a soft term (constant +
  linear in the normal, standing in for the SH) from ambient lights and from directional lights by
  their forward axis (half constant, half along the direction), point lights ranked by faded
  strength (three lit per vertex, the rest folded into the soft term). TOMI_LIGHT_LINEAR=1 also
  makes light colours linear (x^2.2). Opening shot (frame 800) mean RGB: reference (27, 52, 74);
  unlit (25, 71, 88); first attempt (55, 193, 255, 97 % saturated); this model (38, 146, 220,
  none saturated); with linear colours (19, 90, 201). Still too blue / bright: next, log which
  lights reach the ocean and sky in that shot with the values the chore keys at that time, and
  check the remaining factors (the gamma switch's state, the shader's output scale).
- Traced (TOMI_LIGHT_TRACE=1: per agent and group its lights, the soft term, the agent's
  "Render Lighting Groups"): every mesh part's mLightingGroup is "default" (0x4da51cb93be70ba1),
  so everything got the default rig plus a lightning light (intensity 7). The mapping's keys are
  the CRC64 of the part's DIFFUSE TEXTURE name (all 10 checked keys: env_skydomewaterstars.d3dtx
  -> stars, env_flottownbg*.d3dtx -> clouds, tile_oceanmonkey*.d3dtx -> ocean, ...); values are
  light group names. Parts now look up their texture (Set::diffuse_crc), else keep "default".
- Opening shot (frame 800) mean RGB: reference (27, 52, 74); lights (0, 29, 47) - now dark night
  blue (a little too dark, no red); with linear colours (0, 9, 21), so that switch stays off.
  Elaine's close-up (95, 96, 82) unlit -> (69, 80, 73). Menu / deck / inventory change too
  (menu 89 % of pixels, brighter) - no reference for those yet, so TOMI_LIGHTS=1 stays optional.
- Depth of field off by default everywhere (with it on, the picture looked covered as if with vaseline;
  screenshot: the whole frame soft, the speaking character too). Measured: the deck kept 42 % of
  its edge detail (the navigation camera asks for blur nearer than 5.5 units - Guybrush and the
  deck are that near), cut-scenes ~71 %. The near / far reading or its units must differ from
  the PC release's; to revisit. TOMI_DOF=1 (test programs) / dof-on.txt (game) turn it on.
- Also in that screenshot (lights on): small white / dark specks on the face and hands - to look
  at with the lighting work.
- LeChuck and the monkey (in the reference he holds the monkey): sk14_action_raisemonkey.chore,
  a resource nested inside the opening's chore, attaches MonkeyA to LeChuckDemon's bone wrist_L
  (and LeChuck to obj_shipPirateA's node obj_shipPirate). The port read attachments only from a
  chore's own agents and ignored mAttachToNode. Now nested chores' attachments are kept with the
  resource's block window (Attach::t0 / t1) and made / undone as the controller's time enters /
  leaves it (apply_chore; the previous parent and node are put back), and mAttachToNode sets
  Agent::attach_node (the renderer places the agent at that bone's current pose). Log
  (TOMI_CHORE_LOG): MonkeyA -> LeChuckDemon node wrist_L on at 31.17 s and 39.00 s of the opening.
  0 script errors.
- LeChuck's facing (AgentGetForwardVec, checked against the others): at frame 2200 Elaine faces
  LeChuck (dot +0.85), Guybrush faces LeChuck (+0.98), LeChuck faces Guybrush (+0.82) - he looks
  at Guybrush there, not at Elaine; the reference frame may be another moment. Left as is for now.

## Phase 2 (2026-12-10): scan of the opening (render_shot --scan)
- render_shot --scan N draws all shown scenes every N frames and prints one line of numbers
  (camera, meshes, texts, missing textures, script errors so far, mean brightness, contrast, share
  of near-black pixels); no pictures written. Opening from New Game, every 5 s to 155 s: 0 missing
  textures, 0 script errors, cameras as keyed (cam_cutsceneChore, cam_cutscene_shipPirateA / B,
  cam_cutscene, then the deck's cam_nav_wobbleAnimation from ~130 s).
- Flagged: 0 - 5 s (logo screens) 84 - 96 % near-black (the original: dark blue with a bright
  card); 15 - 25 s (the first wide shot) contrast 2 - nearly one flat colour (no night sky / stars /
  rain); 45 - 50 s bright but contrast 7 - 9: the title shot (camera at (281, 15, -79), by the
  scene's logo lights). There only the additive glow layers (ui_titlecard_logoGlow /
  logotypeGlow, always visible) and the map card draw; ui_titlecard_logo is keyed visible only
  37.15 - 39.97 s of the chore. With the scene lights off the glow layers add at full strength - a
  flat white field: the "white title". Their brightness should come from the logo lights
  (light_logos_glow / _text / _parchment): lighting work.

## Phase 2 (2026-12-10): the PC release's look is the target - can the port read the PC data?
- The references are PC-release video stills; the port follows the iPad data (simplified:
  no depth-of-field shaders, its own logo screen with only the logo cards, simpler effects).
  The decision: match the PC.
- PC Ch. 1 (pc/Tales of Monkey Island/Tales of Monkey Island 1/Pack, a user-supplied copy): the
  port's .ttarch reader opens all four archives (v8; data 9100 files, voice 1650, ms 261, tx 1091;
  0 failed). Its meta reader parses the PC's .scene (48), .prop (705), .chore (1900), .anm
  (4733), .skl (64), .dlg (27) with 0 problems. .d3dmesh, .d3dtx and .style fail ("bad string
  length" ...): the PC stores meshes and textures for Direct3D (vertex declarations, DXT) and a
  newer style layout - new readers needed for those three.
- Route 1 chosen (run the PC data). PC .d3dtx parse with the iPad layout gives nonsense
  (mWidth 131121, mNumMipLevels 2608): the PC build's MetaClassDescriptions differ for some
  classes (textures, meshes, style guides; scenes / chores / props / anims / dialogs match).
  Plan: (1) dump the PC build's class layouts from MonkeyIsland101.exe (Ghidra project tomi_pc;
  tools/ghidra/DumpMetaDescs.java emulates the iPad's ARM builders - adapt to x86 and the PC's
  MetaClassDescription / MetaMemberDescription offsets); (2) let the meta reader pick the layout
  per stream from the ERTM header's class version CRCs; (3) PC textures: D3DFORMAT payloads (DXT1
  / 3 / 5, A8R8G8B8 ...) -> RGBA8 (or kept compressed where the GPU reads DXT: the Vita does);
  (4) PC meshes: D3D vertex declarations / streams -> the port's MeshData; (5) PC style guides;
  (6) the game on the PC archives, scanned against the references.
- Step 1 begun: the PC builders are found through their member-name strings (Ghidra tomi_pc,
  XRefs): T3Texture 0x429a30, StyleGuide 0x4fa240 (mPaletteClassPtrs), a mesh class 0x4a12c0
  (mTriangleSets). tmp/pc_builder_parse.py walks a decompiled builder's member records (+0 name,
  +4 offset, +8 flags, +0x10 next, +0x18 type getter; the first record in param_1[7]) and gives
  name / offset / flags / getter; getters are named by the iPad types of shared members. PC
  T3Texture: 27 members (adds mbEmbedMipMaps; mbEnablePreview / mbForcePreviewRebuild flag 1 = not
  serialized; mToolProps flag 0x20; another order). meta_schema_pc.inc holds the PC layouts;
  MetaTypeDef::members points at them; meta_use_pc_layouts(true) when a version 8 archive opens.
  PC .d3dtx now fail later, "bad block size": the PC's block wrapping per member type is next.
  The iPad data is unaffected (its checks and the opening run as before).
- PC textures read completely (1091 of 1091 in the PC data + texture archives, 0 problems):
  - the PC stream (bytes of adv_flotsammarquisinterior_meshesa_000.d3dtx): mSamplerState is ONE
    4-byte T3SamplerStateBlock in its block (the name-matched iPad type, a DCArray, was wrong);
    mName / mImportName blocked strings; ToolProps and the bools unblocked chars; mNumMipLevels,
    mD3DFormat (a FourCC: 'DXT5'), mWidth 1024, mHeight 512 ...
  - T3Texture serializer 0x5893b0: members; when mbHasTextureData an int n + n bytes = a DDS file
    (0x5b8790: D3DXCreateTextureFromFileInMemoryEx; decrypted when mbEncrypted) kept as "mDDS";
    then by mTextureDataFormats: 2 Tpl bytes, 0x100 Tpl alpha bytes, 4 JPEG bytes, 0x200 / 0x400
    int n + n bytes, 8 and 0x20 one more T3Texture each (the bump maps' second picture), 0x10 a
    counted set (int level + T3Texture each), 0x800 a raw w x h x 4 picture. (meta_render.cpp)
- PC meshes: the D3DMesh builder (0x4a12c0, serializer 0x5cc020) has 30 members - mName, mVersion,
  mbDeformable, mBoundingBox, mBoundingSphere, mTriangleSets, mVertexAnimations, mBonePalettes,
  mSkinningData, mBoneData, flags (lightmaps, low quality, vertex alpha, smooth normals),
  mTriangleStripState, mAnimatedVertexCount, mFlags, five texture-name lists (diffuse, detail,
  lightmap, bump, environment), toon settings, tool vertex entries. Only mName and mbToonRendering
  are shared with the iPad's D3DMesh: the PC layout is a different design (Direct3D vertex /
  index buffers), with many nested classes of its own (TriangleSet, VertexAnimation, BonePalette
  entries, SkinningData, BoneData, the texture-name containers ...). Better than one class at a
  time: a general dump of the PC build's class layouts (DumpMetaDescs.java for x86 / the PC's
  MetaClassDescription offsets), then the mesh serializer 0x5cc020 for the buffers.
- tools/ghidra/pc_layouts.py: crawls the PC build's class layouts from type getters (Ghidra
  tomi_pc, DumpFuncs per round). A PC getter: Initialize(&type_info pointer chain) - the MSVC
  type_info name at +8 (".?AV?$DCArray@VTriangleSet@D3DMesh@@@@" -> DCArray<D3DMesh::TriangleSet>,
  own demangler), size at desc+0x14, builder(&desc). Builders: member records (+0 name - a literal
  or the address of the string -, +4 offset, +8 flags, +0x10 next, +0x18 the type's getter; first
  record in param_1[7] / *(param_1+0x1c)); containers also install a serializer (operation 0x14)
  which is followed for the element type. First run from the mesh / texture / style guide member
  types: 33 types (BoundingBox 24 bytes = mMin, mMax; Sphere; Vector3; the mesh containers;
  ContainerInterface; ToolProps ...). Not yet: the element classes (D3DMesh::TriangleSet ...) -
  the containers' serializers reach their element getter some other way than a plain call;
  primitive getters (int / float / bool ...) carry no type_info (named from the iPad matches).
- pc_layouts.py, round 2: container serializers inline their element's getter (Initialize(&type_info);
  size; builder(&desc)) - now read there too. Basic types have no type_info: named by matching
  member names against the iPad schema (0x42aeb0 int - 2567 matches, 0x628440 float, 0x628480 bool,
  0x427a20 unsigned_int, 0x5b35d0 unsigned_long, 0x40c300 64-bit). Result from the mesh / texture /
  style guide roots: 62 types, 184 members, every member typed: D3DMesh::TriangleSet 544 bytes
  (shader names, bone palette / matrix index, geometry format, min/max vertex, start index, number
  of primitives, lighting group, bounds, 8 texture handles, mTriStrips, colours, toon, glow, shadows,
  alpha mode ...), VertexAnimation 40, AnimatedVertexEntry 56, AnimatedVertex(Sub)GroupEntry,
  BoneEntry / SkinningEntry / PaletteEntry 16, ActingPaletteClass 120, Transform, Quaternion,
  Color, Vector2/3, SArray<unsigned_short,2>, DArray<int> ... (8 helper getters met in serializers
  stay unnamed; no member uses them). Why not the iPad symbols for this: the PC build names its own
  classes and members; the iPad layouts already serve every PC file type except texture / mesh /
  style, which changed between builds (the PC mesh shares 2 of 30 members with the iPad's).
- PC meshes parse completely (357 of 357). My earlier "only 2 of 30 members shared" was wrong (that
  comparison dropped the iPad's Baseclass_ entries and shifted the lists): the PC D3DMesh differs
  only in its texture lists (mDiffuseTextureNames ... DCArray<String> instead of the iPad's
  DCArray<D3DMesh::Texture> + scales); StyleGuide is identical. tools/ghidra/gen_pc_schema.py now
  writes meta_schema_pc.inc from the crawl: only the classes whose PC layout differs (D3DMesh,
  D3DMesh::TriangleSet, D3DMesh::SkinningEntry, T3Texture, ActingPaletteClass - no mInstantChange -,
  T3IndexBuffer / T3VertexBuffer - no mUsage / mComponents).
  PC D3DMesh serializer 0x5cc020: members; mFlags bit 0 the index buffer (0x772f30, as the iPad's);
  then one T3VertexBuffer per stream in this order, with the usage declared at the end: 2 positions
  (0), 4 normals (2), 0x10 blend weights (3), 0x20 bone indices (4), 0x40/0x80/0x100/0x200 texture
  coordinates (1, 9 ...), 0x400 (7, tangents), 0x800 colours (5, if mbVertexAlphaSupport), 8 smooth
  normals (8, if mbMeshHasSmoothNormalsSupport). Each: members (mNumVerts, mVertSize, mType,
  mFlags), then mNumVerts x mVertSize raw bytes (0x5c0410); mFlags bit 0 would mean a compressed
  form (0x75ef30 / 0x75f040 / 0x75f7c0) - no Ch. 1 PC mesh uses it. (meta_render.cpp d3dmesh_pc)
- PC styles parse (21 of 21): the acting classes differ on PC - ActingPaletteClass has no
  mInstantChange, ActingPalette no mOverrunAllowed, ActingPaletteGroup no mMumbleMouth. Their
  getters are inlined in ActingPaletteClass's serializer (0x50fed0) in a form the crawler's pattern
  misses, so their builders are given by hand: pc_layouts.py ... ActingPalette=512290
  ActingPaletteGroup=5126b0. The crawler now follows every class's serializer (159 types).
  gen_pc_schema keeps the iPad reading for Symbol and PropertySet (own readers that handle the PC
  files) and the first member list of a class met twice.
  Every PC file type the game loads now parses: .d3dtx 1091, .d3dmesh 357, .style 21, .prop 705,
  .scene 48 (plus .chore / .anm / .skl / .dlg with the iPad layouts, as before). Step 1 of route 1
  is done.
- PC pictures (step 3 of route 1): texture.cpp decode_dds - the DDS inside each PC T3Texture
  ("DDS ", 124-byte header, levels from +128): DXT1 / DXT3 / DXT5 blocks, or plain pixels by the
  header's masks (8-bit luminance, 16 / 32 bits). The PC (meta_check -tex): DXT1 551, DXT5 377,
  32-bit 30, 16-bit 3, 8-bit luminance 1 = 962 decoded; the 129 bump maps ("bmap_*") keep their
  picture in the raw 0x800 section - not drawn by the renderer, left for later. On the Vita DXT is
  kept compressed (gfx_gl_texture_dxt: vitaGL's S3TC formats), on the PC decoded to RGBA8.
  The PC T3Texture has no mExactAlphaMode: its mAlphaMode stands in (DXT1 textures are mode 0
  but 2, DXT5 ones mostly 1 / 2).
  Check by numbers (tests/tex_compare.cpp: the same texture from the iPad and PC archives, both
  decoded, shrunk to 32 x 32, colour times opacity compared): 798 textures in both, 764 close,
  mean difference 3 of 255; color_1a8eb8 decodes to 25 140 181 (iPad) and 26 141 184 (PC). The
  rest: interface pictures redrawn for the iPad, and a few that differ in the art itself
  (obj_tubeu: blue 255 on PC, 5 on iPad, DXT5).
- PC meshes for drawing (step 4 of route 1): mesh.cpp load_streams_pc builds the vertex arrays from
  the PC's separate streams: float3 positions and normals, float2 texture coordinates (no flip
  needed), D3DCOLOR colours (alpha), three float weights and four bone bytes. The bone bytes are 4 x
  the position in the bone palette of the triangle set that uses the vertex (mBonePaletteIndex;
  palettes = DCArray<D3DMesh::PaletteEntry>: mBoneName, mSkeletonIndex) - a matrix takes four
  shader registers (Guybrush: bytes up to 68, palettes of 18 bones); the fourth byte is 0 in
  Ch. 1. mBoneData / mSkinningData are empty on PC. Texture names: mDiffuseTextureNames /
  mLightmapTextureNames (plain strings) when the handles are empty.
  Check (tests/mesh_compare.cpp: the same mesh from both builds' archives through load_mesh): 356
  meshes in both, all read; 251 with the same vertices in the same order all match (position,
  normal, UV); the other 76 (skinned, or characters with 5-12% more vertices on PC - the iPad build
  welded them) matched by nearest vertex: every PC vertex has an iPad twin within 1% of the mesh's
  size, following the same main bone (100%).
- **The opening runs on the PC data** (route 1, steps 5-6). render_shot / tomi.exe take PC data:
  render_shot --pc <exe>; the game program, on version 8 archives, reads the .lenc key from
  MonkeyIsland101.exe in the data folder or the one above it (the PC install's layout; on the Vita
  the user copies it next to the archives) and tells the scripts they run on PC.
  Scan of the opening on PC data (New Game at 10 s, every 5 s to 165 s): 0 missing textures, 0
  script errors, 0 warnings; the same cameras at the same times as the iPad run (cam_legal,
  cam_cutsceneChore, shipPirateA / B, cam_cutscene, cam_nav_wobbleAnimation from 130 s), the
  autosave at 130 s. Against the iPad: ~11 more meshes in the cutscenes (PC-only detail), the
  first wide shot with contrast 14-22 (iPad 2: nearly flat), brightness 5-15 higher; on the deck
  the world has 112 meshes (iPad 100) - the iPad's extra are its touch inventory bar (31) and
  tap circle. Styles pick the same mood idles. tomi.exe on PC data: menu at 57-58 fps, no errors.
  Not ported, PC-only (logged, harmless so far): RegistryKeyExists, TextRenderEmptyChars,
  WalkAnimatorUseCurrentPriorities, RenderUseLightsRadiusForDistances, GameSetName,
  GameSetFriendlyName, RenderForce_16_by_9_AspectRatio, RenderSetCurQualityLevel. Bump maps
  (129, raw 0x800 pictures) not drawn.
- **Lighting on PC data** (2026-12-10). The PC's mesh shader (normalmap3lights, 896 variants in
  .t3fxb: tags amb / lgt / 0-2lgt / bmp / spc / env / fog / skn / scm / vnd; disassembled with
  tmp/d3ddis.py, text in tmp/fx, not in git): per pixel
  texture x max(sAmbientLightColor + sum over 3 point lights colour x max(N.L, 0) x fade +
  sLightDirColor x max(N.-sLightDirDirection, 0), 0), fade = (max(1 - max(d - min, 0) x
  invDelta, 0))^2 (in the vertex program); alpha = texture alpha x ambient alpha x vertex alpha.
  No spherical harmonics, no wrap, no gamma - one ambient, one directional, three points. The
  parameter names: table at PC 0x933600 (index 10 sLightDirColor, 11 direction, 12 ambient)
  filled by 0x5f1cc0; the code that picks a group's lights for them (the PC SetLights) is not
  found yet. renderer.cpp set_lights_pc (PC data with TOMI_LIGHTS=1; TOMI_LIGHT_IPAD=1 for the
  iPad model): ambient lights summed, the strongest directional light in its own slot (others
  half into the ambient), the three strongest point lights.
- Measured: the opening's first wide shot (frame 800; static from 12 to 29 s) shows only the sky
  domes and the ocean, lit by ambient lights alone (light_cloudsAmbientSunset* (0.05, 0.25,
  0.50) ..., light_ocean_amb (0.01, 0.38, 0.50); the parts' own mAmbientColor 0, not
  self-lit), so both models give the same: mean RGB (4, 32, 50), brightness 30, contrast 8;
  unlit (33, 78, 95), brightness 69; the reference still (27, 52, 74), about 47. Not settled by
  numbers: whether that still is the same moment (the sky's colours are keyed over the
  sunset-to-night transition; lightning flashes), and whether the PC brightens these ambient
  colours somewhere (its SetLights). Lighting stays off by default.
- **PC menu: "Yes, I am!" did nothing** (on PC data). The New Game page
  (menunewgame.lua: ui_menu_button_newgameYes / No) keeps each button's action as a string, and
  button.lua's OnPress runs it with DoString("Game_New();") - DoString was not ported (the iPad's
  scripts never call it), so the click was swallowed. Ported (api_misc.cpp: runs the code as its
  own script thread, ScriptManager::Execute). Headless check: script_run --pc ... -x
  "600:Menu_Switch(eMenuNewGame)" -i 700:768:0:0.4:0.7 -> adv_ocean_demo.scene opens.
  Input log lines now name the agent under the cursor. script_run --decrypt <dir> writes the PC
  scripts decrypted (Lua 5.1 bytecode for luac51.py dis; tmp/ only).
  Every engine function the PC scripts name is named by the iPad scripts too (73 of 276 not
  implemented in either, mostly tool / debug functions or ones defined in Lua).
- **Play test on PC data: no Guybrush / LeChuck voices, LeChuck's back to Elaine, three
  differently lit parts, no rain.**
  - Voices: the PC keeps most lines as <id>.aud (1,240 Ogg AudioData) and some as <id>.vox; the
    port looked only for .vox. Now falls back to .aud (length and playback): all 17 lines of the
    opening play.
  - LeChuck: the real game asked directly (oracle scripts tests/oracle/facing.txt, monkey.txt: an
    AgentFind("FACING ...") call carries the values into the log). Its positions and forward
    vectors match the port's (a few cm; 17 deg off once). But sk14_idle_holdmonkey /
    sk14_action_raisemonkey turn his whole body ~138 deg from his forward (heel -> toe in the
    clip: (-0.73, -0.68), rest (0.09, 1.00)) - with it he faces Elaine (+0.99 at 40 s after New
    Game). The port's mixer applied layers by controller start order first, so a later idle chore
    at priority 1 undid holdmonkey at 1001. Now priority first, start order for ties
    (TOMI_MIX_BY_GROUP=1: the old order): he faces Elaine at 50 and 73 s (+0.94, +0.96).
  - The monkey: in the real game its parent is LeChuckDemon (on a node) from 2 s after New Game
    to the end; the port attached it only inside the nested raisemonkey blocks' windows (31-75 s,
    39-88 s, the first undoing the second's). Nested chores' agents are now attached with the
    chore's activation like the top-level ones (TOMI_NESTED_WINDOWS=1: the old way); the port now
    reports LeChuckDemon on a node all through. AgentGetParentNode ported.
  - render_shot TOMI_FACING=1: drawn facing from posed bones (shoulder normal; heel -> toe agrees
    and shows front = the negative side); Renderer::bone_world.
  - Rain: the opening's rain is three additive spheres (fx_sphererain1-3, fx_rain.d3dtx, alpha
    mode 8) under fx_rain_parent, which Prologue_OnCameraChange attaches to the view camera (the
    real game: AgentAttach(fx_rain_parent, "cam_cutsceneChore") 1 s after New Game). The port ran
    the scenes' camera-change callbacks only from the script camera functions, not when a chore's
    "Active Camera" switched cameras, so the rain stayed 330 units away. ScriptManager::
    check_camera_changes (each frame after the controllers) now calls them whenever a scene's view
    camera changed. Frame 1500: the rain changes 15.8 % of the pixels (hidden vs shown); frame
    2200 (cam_cutscene_shipPirateA): none - not checked against the original yet.
- **"Three parts with different lighting"** (seen in lit renders: the screen in three
  vertical strips, every shot): fx_overlay.scene's vignette - four corner quads ui_vignette_01..04
  at camera-local (+-3.45, +-1.05, 7.4), Render Axis Scale (1,1) (-1,1) (1,-1) (-1,-1), global 0.8,
  Render Constant Alpha 0.33-0.46, mesh ui_vignette.d3dmesh (a 5.12 square, u = 0 at -x, v = 0 at
  +y; the same in both builds), alpha mode 9, texture ui_vignette.d3dtx (alpha 115-128 at its
  u = 0, v = 0 corner, fading to 0; PC white, iPad black - on the iPad it never showed). The port
  draws mode 9 as mode 8 (add): the white panels brighten. Measured (shown vs hidden): top /
  bottom panels darkest at the screen's top / bottom edge (right), left / right panels darkest at
  their INNER edge (x 250 / 550 of 800) - hard seams. That follows from the data whatever the
  view's handedness, so the original does something the port does not: the PC shader's texture
  matrix (_sTextureMatrix0 c5 / c6, parameter 57 at 0x9336e4: uv' = 2 x 2 matrix x uv + offset,
  ignored by the port - also what would scroll the rain) and / or mode 9's real blend operation
  (D3D: maybe REVSUBTRACT). Tried reverse-subtract alone: the seams stay (darker instead of
  brighter) - not kept. Next: who sets parameter 57, or a screenshot of the real game to compare.
- **Screenshots of the real game** (oracle): proxy.c "shot <frame>" lines save the back buffer
  just before that frame's Present (GetBackBuffer -> [StretchRect if multisampled] ->
  GetRenderTargetData into a system-memory surface -> 24-bit BMP) into TOMI_ORACLE_SHOTDIR
  (run_oracle.cmd: tmp/oracle/shots); tools/bmp2png.py converts. tests/oracle/shots.txt takes the
  opening at the port's render moments (port frame N at 30 fps, New Game at 300 = real frame
  1200 + 2 (N - 300)). One earlier run stalled at frame 562 with D3DERR_DEVICELOST (a display
  change while it ran); the rerun was fine.
- What the real frames show against the port:
  1. 16:9 letterbox (black bars; the scripts' RenderForce_16_by_9_AspectRatio, not ported): the
     port draws 4:3.
  2. The vignette is a smooth darkening of the four OUTER corners - the port's panels have their
     dark corner inside (the u = 0 side faces the centre): the original mirrors their texture
     horizontally somehow (texture matrix?).
  3. Rain streaks in every shot (wide, LeChuck's close-up, the deck).
  4. 40 s after New Game the real game is on the wide establishing shot (clouds, stars, island,
     ship, rain); the port already shows the "Deep in the Caribbean" title card - the opening's
     timeline is out of step.
  5. Lighting: darker blue, LeChuck's green glow on the sails / rigging on the deck; the port's
     lit frames are flatter and brighter. LeChuck's close-up (63 s) has the same framing and pose.
- **16:9 letterbox** (the real game's frames: 1024 x 576 between 96-pixel bars in 1024 x 768):
  RenderForce_16_by_9_AspectRatio ported (api_misc.cpp; PC _project.lua calls it with true when
  IsPlatformPC): the logical viewport becomes 1024 x 576, which the renderer letterboxes and the
  cameras widen horizontally (vertical field of view kept), as do text places, picking and screen
  positions. LeChuck's close-up (63 s) now matches the real frame's framing within ~10 px (the
  mast at x 45-180 vs 50-180). The iPad's scripts do not call it (4:3 as before).
- **Opening timing vs the real game** (oracle scripts cameras.txt / campos.txt / pos50.txt /
  shots_title.txt; the port with script_run --fps 60, New Game at frame 1200 like the oracle):
  - The opening chore starts at the same moment (1.1 / 1.2 s after New Game); its first lines
    start 35.7 / 40.7 / 55.0 s (real) vs 36.2 / 41.5 / 56.0 s (port). Camera cuts: real
    shipPirateA 41.0, B 76.5, A 80.0, cam_cutscene 81.0 s; port 42.0 / 77.5 / 81.0 / 82.0 (the
    render tool at 30 fps the same). Within cam_cutscene_shipPirateA the keyed jumps come
    0.5 - 1 s later in the port (46.0 vs 46.5, 48.5 vs 49.0, 54.0 vs 55.0 ...). The oracle's times
    are frame counts at 60 fps; the real game's loading frames are longer than 1/60 s, so a lag
    of this size is probably its loading, not the port. The opening is NOT badly out of step.
  - The real cameras' directions at every cut match the port's exactly (AgentGetForwardVec).
  - The real ships rock: LeChuck's y 0.76 - 1.43, Elaine's -0.50 - 0.00, the cameras on the
    ship bob up to 0.5 m within a shot; in the port all of them stay still (to find: what moves
    obj_shipPirateA / B in the original - an animation, a chore track, a script).
  - At 50 s the real frame is LeChuck's face up close, the port's (same logical camera, within
    0.2 m) open sea: maybe the original aims or offsets the camera at draw time (a look-at?),
    or the 0.2 m of rocking matters at that distance. Not settled.
  - The real game shows no subtitles in these frames (PC default?); the port shows them.
  - TOMI_CAM_LOG=1: the renderer logs the camera each scene is drawn with.
- **The ships rock** (the real game: LeChuck's height 0.76 - 1.43 m, Elaine's
  -0.50 - 0.00 m, the cameras on the ship bob): the opening's chore has
  obj_shipPirate_waterMovement.anm (13.3 s) on obj_shipPirateA and ..._waterMovementViolent.anm
  on both ships. These animations have no bones: one value, CompressedKeys<Transform> (397
  samples + times, read by the meta reader but not by the pose loader), flag 0x4000000 - the
  agent's own NODE transform over time. The port treated 0x4000000 as a walk "stride" (constant
  values only; for keyed ones nothing), so the ships stood still. (The same flag's constant in
  sk14_idle_holdmonkey, (1.627, 1.351, -7.251), is LeChuck's own position at 87 s: a node value.)
  Now: pose.cpp keeps a keyed 0x4000000 value as AnimClip::node (both key formats), and
  apply_chore sets each chore agent's local transform from the strongest playing layer that has
  one (TOMI_NODE_LOG=1: which). Port vs real: LeChuck 0.69 - 1.44 m, Elaine -0.53 - -0.01 m (phase
  about 1 s apart, as the cuts). The deck shot (45 s) matches. Screenshot runs differ from
  camera-log runs by ~1 s of loading: comparing single frames across runs needs syncing on an
  event (a camera cut), not on frame numbers.
- **Vignette fixed by measurement**: alpha mode 9 is used by one mesh only,
  ui_vignette (fx_overlay.scene's four corner panels). The real game (oracle vignette.txt) has the
  same data as the port for them: rotation 0, positions (+-3.45, +-1.05, 7.4), axis scales
  (1,1) (-1,1) (1,-1) (-1,-1), opacity 0.33 at 17 s; the mesh / uv / texture agree between builds
  (texture alpha highest at u = 0, v = 0, mesh u = 0 at local -x) - so each panel's dark side lands
  inside. Ruled out: Scene: Start Quaterion (identity), texture tracks (RenderObject_Mesh::
  TextureInstance Xlate / Scale / Shear, driven only by animation values naming the texture - none
  name ui_vignette; the scene names it only in Render Lighting Groups), screen-space uvs
  (mUVGenMode 0). The real dark-sky frame (shot_sky.txt, 17 s): top-left / top-right / bottom-left
  corners darkest AT the edge (8 of 25 at the corner, smooth over ~0.4 of the width), the middle
  flat, and the bottom-right corner NOT darkened (24). Port now: mode 9 mirrors the texture's u and
  subtracts (reverse subtract, the PC texture is white): the profile matches (20 of 59 at the
  corner, unlit), no seams. Left open: how the original gets the mirror, and why its bottom-right
  panel (scale (-1, -1)) does not show (the port darkens that corner too).
- **Lighting matched against the real game** (oracle frames + values):
  - The dark sky (17 s): lit port (0, 28, 46) vs real (0, 29, 47) - the light model was right
    there (the old "reference" (27, 52, 74) was another moment).
  - Too warm elsewhere (deck / Elaine: red ~1.8x, green ~1.25x). Found, in order:
    1. Keyed chore properties now apply before their first key (that key's value): the real
       light_ShipAGlowLeChuck stays 0 until ~98 s (TOMI_PROPS_FROM_FIRST_KEY=1: the old way).
    2. Nested chores' keyed properties (fx_lightning_flash in the opening), weighted by the
       resource's contribution, from 0 - the real light_lightningShips flashes 0.04 / 0.57 / 1.29
       while the flash chore's one key is 3; chore-level nested chores (no agent) indexed too;
       resource names trimmed ("fx_lightningstorm.chore "). TOMI_NO_NESTED_PROPS=1 turns it off.
    3. Agents' idle chores ("Walk Animation - Idle" naming a chore, here switched by
       KeyframedValue<AnimOrChore> keys: light_lightningShips -> fx_lightningstorm.chore at
       40.44 s) apply their keyed properties too, looping on World::idle_clock, before the playing
       chores (TOMI_NO_IDLE_PROPS=1). The lightning lights were stuck at 1 / 7 (the scene values):
       now 0 with flashes (ships 0.02 / 0.99 / 1.14 at 34 / 40 / 42 s; real 0.04 / 0.57 / 1.29).
       Side effect, checked: 30 fx_fireMonkey* effects the port showed are hidden (the real game
       hides them all through the opening) - the cutscenes draw 72-84 meshes, not 108-116.
    4. The main one: lightmapped parts. The PC's normalmap3lights_lgt: texture x (2 x lightmap x
       lightmap alpha + (ambient + the lights with "Dynamic on LightMap") x
       sDebugDiffuseLightIntensity) x (1 + sLightMapHDR x max(lightmap alpha - 0.5, 0)). The port
       drew lightmapped parts with the lightmap only (effective light ~ (0.91, 0.97, 1.06) on the
       deck vs the real (0.43, 0.66, 0.90)). Now, for PC data: lightmap x alpha x 2 + the group's
       ambient and its Dynamic-on-LightMap lights (the HDR term not yet).
  - Result (whole frame, real vs port): deck 45 s (42, 67, 84) vs (44, 65, 78); Elaine 61 s
    (52, 69, 65) vs (56, 73, 72); sky 17 s (0, 29, 47) vs (0, 28, 46). Lighting is now ON by
    default for PC data (TOMI_LIGHTS=0 off); the iPad data: off unless TOMI_LIGHTS=1.
  - Not yet: the cloud lightning's own flash pattern (real flashes at 34, 36, 62-68 s; the port
    one at 68 s), the lightmap HDR term, rain streaks in these shots.
- **Rain** (checked against real frames and values, oracle rain*.txt):
  1. Placement: the prologue attaches fx_rain_parent to the view camera at local (0, 0, 0), world
     rotation (0, 0, 0). The opening's "fx_rain_parent blocking" (key (0.11, -7, 10)) fades out by
     its contribution keys (1 at -1 s -> 0 at 40.44 s); the port applied blocking at full weight
     always and kept only an agent's first blocking resource. Now every blocking resource of an
     agent is kept, weighted by its contribution; below a total of 1 the agent's own placement fills
     the rest; at 0 nothing (TOMI_BLOCKING_FULL=1: the old way). Rain parent now at the camera
     (port (-8.1, -0.1, 1.5), real (-8.2, -0.1, 1.5)).
  2. LeChuck: his one blocking resource has contribution 0 from 9.5 s to 94.9 s; there the real
     game places him by his animations' CONSTANT flag-0x4000000 value (a whole transform: in
     sk14_idle_holdmonkey (1.627, 1.351, -7.251) = his place at 87 s). AnimClip::node_const; applied
     only while the agent's blocking is faded out. His forward now equals the real game's at
     40 / 63 / 87 / 110 s ((0.23, -0.97), (-0.64, 0.77)) - closer than before.
  3. Texture transforms: chore resources whose object is a texture (fx_sphererain.chore ->
     fx_rain.d3dtx) key RenderObject_Mesh::TextureInstance values; the value's type is the top
     byte of its flags. iPad setters (0x22cda4 ...): +0x2c XlateU, +0x30 XlateV, +0x34 / +0x38
     ScaleU / V, +0x3c / +0x40 scale origin, +0x44 / +0x48 shear, +0x4c / +0x50 shear origin, +0x54
     rotate (degrees), +0x58 / +0x5c rotate origin; AddAnimatedTextureValue's switch: 0x11 / 0x12
     xlate, 0x13 / 0x14 scale, 0x1e / 0x1f scale origin, 0x18 / 0x19 shear, 0x1a / 0x1b shear
     origin, 0x15 rotate, 0x1c / 0x1d rotate origin, 0x16 alpha. Rain: xlate U -1 -> 0, V 5 -> -1
     per second, scale 1.7 x 1.9, rotate -4 .. -5.3 deg. ChoreData::tex, World::tex_xforms
     (own, nested and idle chores), the shader's u_tex_m / u_tex_o. Streaks now thin and slanted
     as in the real frames.
  4. PC vertex alpha: the colour stream's THIRD byte / 128 (fx_sphererain: mean 78.2 / 128 = 0.611
     = the iPad's float alpha; 34 meshes with alpha in both: mean difference by means 0.116, vs
     0.208 / 0.368 for byte 3 / 128 / 255; exact on several). The port read byte 3 / 255 (about a
     third): the lit rain was nearly invisible. TOMI_ALPHA_BYTE=<byte><h|f> to test.
  Result: the lit rain shows as fine slanted streaks over the frame (sky detail 0.88 vs the real
  0.53, rain off 0.21); deck / Elaine colours unchanged within a few levels. TOMI_UNLIT_ADDITIVE=1
  (test): additive parts unlit.
- **Play-test fixes on the deck** (Guybrush could not be moved and his legs went into the ground;
  oracle deck*.txt, legs.txt, rock.txt, lechuck.txt):
  1. Walking. directcontrol.lua needs MathRotateAroundAxis (Rodrigues, degrees) and
     AgentGetForwardAnimVelocity (now ported). Mouse walking: the first frame normalises a zero
     cursor offset (0/0 = NaN); PathAgentFacePos turned Guybrush toward that NaN point, a NaN
     rotation made every trigger box "overlap" (no separating axis is found with NaN), LeChuck's
     recoil dialog started and ended the walk. A non-finite target now leaves the agent as it is.
     Headless drag: Guybrush walks z -4.02 -> 0.84 in 2 s.
  2. Guybrush's height after the opening: he rides obj_shipPirateB and is let go (world kept) when
     demo_cs_demoopening_e1_25 ends. The ship's rocking (obj_shippirate_watermovementviolent, a
     flag-0x4000000 node animation) must be filled in UNDER the blocking: the ship's blocking
     contribution rises 0 -> 1 over 116.70 - 118.22 s and the real rocking fades with it (local
     height at 116.88 / 117.21 / 117.86 s: real -0.271 / -0.249 / -0.047, port now -0.273 /
     -0.242 / -0.036; before -0.317 / -0.377 / -0.180). The node pass now runs first, the
     blocking after it, blending with what the node pass left (TOMI_NODE_OVER=1: the old order).
     Guybrush ends at height -0.038, exactly the real value (was -0.142). Facings unchanged.
  3. ControllerGetTime / ControllerSetTime are in seconds (the real game: 116.53 of 117.93;
     iPad SetTime 0x336fb8 vs SetTimePercent 0x3370ec); SetTimePercent is the 0..1 one.
  4. AgentAttach keeps the world transform when no third argument is given (iPad 0x3466a8:
     gettop < 3 -> true).
  Still open: after the opening the real ship A keeps drifting and rocking, MonkeyA walks about
  the deck starting from its scene position (-0.59, -0.92, 0.06) and LeChuck's node moves to
  (0.48, 1.35, -7.26) facing (0.72, 0.70) on the frame the chore ends; the port leaves all three
  as the chore left them. No script call does it (the real log has none for them); the
  monkey's three nested wrist attachments are all "leave attached". Debug switches:
  TOMI_POS_TRACE=<agent> (who writes its position, attach records, detaches),
  TOMI_NODE_WEIGHTS=<agent> (+TOMI_NODE_ALL), TOMI_NODE_LOG (time / contribution keys).
- **Idle chores run as real chores** (oracle idle.txt, ctl.txt, fxvis*.txt,
  glowphase.txt, glowshots.txt):
  1. What moves LeChuck after the opening: his "Walk Animation - Idle",
     adv_demo_lechuckvoodoomonkeysfaceguybrush.chore (70 s). Its blocking places LeChuckDemon,
     obj_shipPirateA_blocking, the nav wobble cameras and more; MonkeyC's idle
     adv_demo_monkeysinhold.chore (38 s) walks MonkeyA - C. The real game finds both with
     ControllerFind. LeChuck's starts at 0 on the frame the opening ends (0.16 s 10 frames
     later); the monkeys' and Guybrush's idles loop all along.
  2. The port now plays each agent's idle as a persistent looping controller (World::
     idle_controllers, priority -1000000) on the agent's own clock (Agent::idle_time):
     - It restarts at 0 when the idle changes or when the agent is shown again: WalkAnimator::
       SetHidden 0x27152c stops the idle's controller when hiding and plays it when showing.
     - Its blocking, node animations, attachments (chore_activation) and keyed properties all
       apply, under every other chore.
     - The renderer poses the owner from it, and other agents named in it too (MonkeyA / B
       from MonkeyC's idle; before, they stood in T-pose).
     - ControllerFind finds idle controllers. Ended ones are kept (World::retired_idles),
       because scripts may still hold them.
     - TOMI_IDLE_GAME_CLOCK=1: the old shared clock; TOMI_IDLE_PROPS_ONLY=1: keys only;
       TOMI_IDLE_NO_HIDE_STOP=1: hidden agents' idles run on.
  3. A chore's agent named "default" is the agent playing it (Controller::owner;
     ChoreInst::GetRemappedAgentName). fx_voodooglowball_swirlvoodoo keys its "default"
     agent's Render Global Scale 2.93 -> 6.5 and Render Constant Alpha 0 -> 1 -> 0 over 2 s.
     The glow balls now pulse; each starts when the opening shows it, so each has its own phase.
  Result (60 fps, frames 9000 / 9300; port = real):
  - LeChuck local (0.48, 1.35, -7.26), forward (0.72, 0.70).
  - MonkeyA local (0.06, -0.92, -0.48), then (-0.45, -0.92, -0.50).
  - Guybrush (0.04, -0.04, -4.02).
  - The opening up to 110 s is unchanged.
  Still open:
  - The glow balls are drawn as large, strong green blobs; the real game shows at most a faint one.
  - The camera framing on the deck differs a little.
  - Agents an idle chore keys visible cannot be hidden by AgentHide (the same as before).
  - The idle's start-time branch in WalkAnimator::SetIdleAnimation 0x27333c (+0xbc < 0: a
    random start within the chore, at a random speed in [+0xac, +0xb0]) is not ported. Its
    defaults never take the random path.
- **The green glow around LeChuck** (oracle energy.txt, energykeys.txt):
  1. Which effect it is. The large hard-edged green disc was not the voodoo glow balls but
     fx_energyLeChuckA / B / Monkey (fx_energylechuck.prop), found with the new debug switch
     TOMI_SKIP_AGENTS=a,b (substrings; those agents are not drawn).
     - Both kinds use fx_infectedhand_sphere.d3dmesh, which has two parts, both alpha mode 5:
       - Part 0: a full sphere textured color_000 (black, adds nothing).
       - Part 1: a dome facing +z, planar-mapped with fx_infectedhand_glowsphere (a soft
         radial green gradient, dark at the dome's rim).
     - Seen side-on, the dome's outline cuts through the texture's bright middle: hence the
       hard edge.
  2. "Camera Facing" (true for these, the glow balls, the vignette, obj_sun_fx, the menu candle
     flames, the inventory combine items and more; RenderObject_Mesh::SetCameraFacing 0x22cd08)
     is now applied: the mesh takes the view camera's rotation. The dome faces the viewer and
     shows as a soft glow (turned the other way about y it shows its inside).
     TOMI_CAMFACE=0: off.
  3. Alpha mode 5 now blends source x alpha + destination (it was ONE, ONE). The PC shader's
     alpha is texture x vertex alpha, and "Render Constant Alpha" goes into the vertex alpha
     stream (RenderObject_Mesh::SetAlphaStream), so the keyed 0 -> 1 -> 0 alpha of the glow balls
     and energy now fades them. TOMI_MODE5_ONE=1: the old way.
  Checked: the renders at frames 700 (menu), 800, 1650 and 2130 are unchanged by either change
  (one pixel; the menu candle flames shift slightly with camera facing). The deck after the
  opening now shows a soft glow at LeChuck's hand, as in the real frames.
  Still open: the deck camera's framing; which glow is lit at a given moment depends on timing
  (each pulses every 2 s).
- **The deck camera** (oracle deckcam*.txt, navcam.txt, navmove.txt):
  1. Where the difference was:
     - The view camera cam_nav_wobbleAnimation (its own wobble) and obj_dummy_cam_nav_wobbleAnimation
       (local (0, 0, 5)) matched the real game.
     - Their parent, the nav cam cam_nav_wobblePosition (mode 4, cam_nav_oceandemoguybrushship.chore),
       sat at track time 0.337 in the port, (7.56, 1.70, 0.36); the real one at (7.80, 1.94, -0.43).
     - Guybrush stood at the same place in both.
  2. Cause: "NavCam - Target Agent Node" = LookHere. NavCam::Update 0x41189c aims at that child
     node of the target (Agent::GetChildNode). WalkAnimator::SetLookAtNodePosition 0x27171c adds
     it to the skeleton as an extra node at "Look-at Target Node Position" (Guybrush (0, 1.5, 0),
     named by "Look-at Target Node Name"), attached to the agent's node. The target offset
     (0, 0, 0.25) applies in that node's frame. The port aimed at Guybrush's feet plus the
     offset unturned.
  3. Now: target = agent transform x (look-at node position + offset).
     Switches: TOMI_NAVCAM_NO_NODE=1 (the feet), TOMI_NAVCAM_WORLD_OFFSET=1 (offset unturned),
     TOMI_NAVCAM_OWN_FRUSTUM=1 (the nav cam's own camera for GetTrackTime's frustum test; it is
     the scene's view camera now, per Agent::GetViewCamera there).
     Debug: TOMI_NAVCAM_LOG=<name substring>.
  4. Results:
     - After the opening: track time 0.374, (7.800, 1.941, -0.429); real (7.801, 1.942, -0.432).
     - Guybrush moved to (-0.6, 0, -1.5): port (7.444, 1.742, 0.684), real (7.444, 1.742,
       0.683); before (7.437, 1.745, 0.702).
     - The opening's agents and rain parent are unchanged at 40 / 63 / 87 / 110 s.
  Notes:
  - The original eases the camera's position (AnimBlendAccumulate by frame time x dampen);
    the port eases its track time. Both settle at the same place.
  - Mode 4's trigger percentages only decide whether the eased move is applied; the track
    time is recomputed every frame.
  - Seen in the comparison: the real game shows the inventory tab at the right edge on the
    deck; the port does not.
- **Inventory tab and visibility** (oracle uivis.txt, invtab.txt,
  invtrig.txt, invhid.txt, visible.txt, keyrevert.txt):
  1. The tab. ui.lua's tab thread (lines 215-233) slides ui_inventory_arrowExpand out with a chore
     while AgentIsUnderCursor(ui_main_inventoryTrigger) is true (the trigger at the right edge),
     and back when the cursor leaves.
     - AgentIsUnderCursor was not ported: it returned nothing, so the tab never came out.
     - Ported from luaAgentIsUnderCursor 0x3431dc -> GameWindow::IsAgentUnderCursor 0x335c24 ->
       IsAgentUnderDevicePos 0x3355b8 (that agent's own Selectable beneath the cursor), using
       selection.cpp agent_beneath_viewport.
     - Hover at x 0.985: the tab out at x 3.03 (real 3.08); leaving: back in and hidden.
     - The oracle's real-game screenshots show the tab only because its parked cursor counts as
       over the trigger.
  2. "Runtime: Visible" is hooked to Agent::SetVisibile, so any write to the key shows or hides
     the agent. World::advance now brings the hidden flag in line with the key every frame
     (TOMI_NO_VIS_SYNC=1: off).
     - MonkeyA (hidden by the opening at 93.42 s) had its key back at true at the opening's end
       but stayed hidden. The write that puts it back was not tracked down.
  3. A character's "<name>_shadow" is hidden and shown with it (WalkAnimator::SetHidden), also
     when the character starts hidden.
  4. AgentCreate's sixth argument is the start visibility. ui_inventory_cursor (created by
     inventory.lua with it) reports "Scene: Start Visibility" false in the real game; the port
     had no such key, and setup_agents made the agent visible.
  Result: the deck's visible agents at frame 9000 are the same in both games.
  Still different:
  - ui_inventory_fadeOutBlocker: the real game hides it during the opening; it is visible in
    the port.
  - inventory.scene's own agent: hidden in the real game; the port does not apply that to
    scene agents.
  Debug: TOMI_HIDE_TRACE=<agent>.
- **The rock island behind LeChuck's ship** (the real game
  seems to use fog; oracle fogdeck, fogall, fogtest, fogcal, foglight,
  rockfog, rockmove, rockred, islandlights, lmover, rockisland). Not solved; findings:
  - Its position comes from its idle chore adv_demo_islandrockofgelato_idle (300 s orbit),
    already at ~214 s of it 50 s after New Game in the real game. The start time of an idle
    seen this early is not known: the else-branch of WalkAnimator::SetIdleAnimation 0x27333c
    (random start, random speed in [+0xac, +0xb0]) is never taken with the defaults.
    Scripts can now set an idle's time (ControllerSetTime on ControllerFind) for comparisons.
  - Engine fog is off on the deck in the real game: the scene's "Fog Enabled" is false, and no
    agent has "Fog Mesh Enabled" or "Fog Override settings" set. The PC shaders' _fog variants
    do linear fog (f = clamp((camera distance - sMinFogDistance) / (max - min)), colour mixed
    towards sFogColor).
  - light_fog is not fog. It is an ambient light (type 2, (0.35, 0.7, 1.0)) in the groups
    "default" and "fog"; the sky domes are in "fog". Turning it red in the real game reddens
    the sky only, and its distances do not fog the scene.
  - The rock moved to 30 m in the real game is still a flat, pale blue shape. Its look does not
    depend on distance, and light_fog does not touch it.
  - Its texture-to-light-group map sends its textures to "island" (light_islandDirectional /
    Fill / Key / Fill2: same values in both games). It is lightmapped
    (obj_islandrockofgelato_000), with no texture or lightmap overrides.
  - Measured (rock at 30 m, mean RGB): real (36, 66, 75); port with its lightmap (57, 89, 83);
    without it (8, 36, 46). The real game is about the port without lightmap + 0.55 x the
    lightmap term: at night the real game uses about half of this rock's baked lighting. The
    mechanism is not found yet.
  - The small cloud domes (Clouds3 / 4 at ~150 / 127 m) sit above the horizon and do not cover
    the rock. Drawing blended parts after opaque ones changed nothing (not kept).
  - Debug added: TOMI_SKIP_AGENTS=a,b (not drawn), TOMI_SKIP_LM=a (no lightmap),
    TOMI_LIGHT_LIST=1 (every light: type, colour, distances, groups).
  - tools/oracle_run.sh runs an oracle script with a watchdog and stops a hung game.
- **The rock island, continued** (oracle hdrlm, dolisland, islandlpos,
  rocksplit, deckdof, rockalpha, rocklayer, rockdist):
  1. Lights clamp. The island's lights (light_islandDirectional / Fill / Key / Fill2, attached to
     the rock, all "Dynamic on LightMap") include light_islandFill at colour (-1, 0.05, 0.1) x 5.
     The PC shader clamps the summed lights at 0 before adding the lightmap:
     texture x (2 x lightmap x alpha + max(ambient + lights, 0)). The port added the raw sum,
     and the -5 red ate the lightmap's red.
     - Test: the rock parked at the same place and rotation in both games, island lights on and
       off. Middle of the rock, mean RGB:
       - real (21, 51, 30) / off (22, 34, 15);
       - port (23, 48, 29) / off (23, 33, 15); before the clamp, red 6.
     - Elsewhere: frames 700 / 800 / 1650 unchanged; 2130 slightly redder in 9187 pixels
       (+0.7 mean). TOMI_NO_LIGHT_CLAMP=1: off.
  2. Depth of field, made usable. The deck camera has it on (near 5.5, far 100, fall-off
     2 / 250, the same values in both games).
     - The port's composite read distances from a depth texture, and this PC's driver returns
       garbage from it (values outside 0 - 1, in a dotted pattern; a sized DEPTH_COMPONENT24
       did not help). Almost every pixel counted as nearer than "near": the "vaseline" frames.
     - Now each opaque part writes its blur amount into the target's alpha, as the PC's
       scenedepthoffield pass does (0.5 sharp, to 1 one far fall-off beyond far, to 0 one near
       fall-off before near; distance along the view axis). Blended parts mask alpha writes.
     - The composite follows fx_depthoffield (ps_3_0, 79 slots): the pixel's own |2a - 1|.
       Neighbours 1.25 % away are read from the blurred buffer's alpha, flagged far (> 0.51) or
       near (< 0.49); near blur spreads only when no neighbour is far.
     - Deck, edge strength (port without / port with / real): floor 7.67 / 7.47 / 3.30, railings
       2.19 / 2.15 / 1.97, Guybrush 5.60 / 5.60 / 5.02, rock 4.87 / 4.13 / 3.56. It was 1.0 -
       1.9 everywhere with the old composite.
     - Still off by default (TOMI_DOF=1, dof-on.txt). Debug: TOMI_DOF_DEBUG=1 (red = amount,
       green = own blur, blue = final blur).
  3. Still unexplained: far from the ship the real rock is see-through, low in contrast and
     bluish, with crisp edges; the port's is solid.
     - Not engine fog: every fog switch is off, and light_fog lights only the sky.
     - Not transparency: Render Constant Alpha is -1 in both.
     - Not something drawn over it: it stays hazy when drawn last (Render Layer 1000).
     - Not depth of field: swapping the fall-offs blurs it to a blob, unlike the real one.
     - Not HDR lightmaps (off) or lightmap overrides (none).
     - Rock parked at 41 m: colours match. Parked at 60 m on the same line (mostly behind
       LeChuck's ship): the visible part is real (49, 91, 98) vs port (40, 66, 45).
     - Its real 160 m look: region mean real (45, 96, 111) vs port (44, 103, 105); the port has
       more contrast (blue std 53 vs 31).
- **Oracle draw trace** (tests/oracle/d3d9_proxy/proxy.c: "trace <frame> <primitive counts...>").
  - On that frame every draw is logged ("#D"): primitive / vertex count, the vertex and pixel
    shader (CRC of the bytecode), render target, and render states queried from the device
    (blend, depth test / write, alpha test, colour write).
  - Draws with a listed primitive count also log all shader constants ("#C") and save the
    shaders (sh_<crc>.bin; disassemble with tmp/d3ddis.py) and the textures on stages 0 - 3
    (tex_<draw>_<stage>.bin: format, width, height, pitch, then the locked level 0).
  - Scripts: tracerock.txt, tracesky.txt.
- **What the trace showed** (deck, frame 9119):
  1. Every mesh is drawn three times:
     - a depth pre-pass (colour writes off);
     - the colour pass (RGB only);
     - a depth-of-field pass (alpha only; scenedepthoffield, as the port now does in one pass).
  2. Order: all opaque parts first (the ocean sky dome first), then the blended ones last:
     the stars, the water-transition band and the cloud domes, alpha-blended, depth test on,
     no depth writes. The port now sorts opaque before blended (TOMI_LAYER_STRICT=1: layer
     first). The night stars now show over the sky; frames 700 - 2130 unchanged by it.
  3. The rock island's cliff part (bmap_map_gelatoisland_cliffrockscbump) uses the bump
     variant of the lightmap shader.
     - It takes a normal map, sMaterialBumpDepth (2.98, 2.98, 1) and sBumpLightmapLookup: a
       256 x 256 A8R8G8B8 table the engine builds ("Setup Bumpmap Lookup"), indexed by the
       lightmap's luminance (0.3, 0.59, 0.11).
     - The shader normalises the table's colour by its length and uses (g, g, b) as a direction;
       the lightmap term is multiplied by its dot with the bumped normal.
     - Against a flat normal that is 0.707 up to luminance 0.576, rising to 0.98.
     - The port applies that factor to bump-mapped parts' lightmap term, bump detail taken as
       flat (TOMI_NO_BUMP_LM=1: off).
     - Whole-frame means, real / port before / port now: Elaine 61 s (52, 69, 65) / (57, 73, 71)
       / (50, 67, 67), closer; deck 45 s (42, 67, 84) / (43, 63, 74) / (40, 60, 72), a bit
       further.
  4. The rock's other parts use the plain lightmap shader. Its constants are the same as the
     port's: the island lights, ambient 0, sDebugDiffuseLightIntensity 1, light distances in
     world units around the rock. The captured diffuse and lightmap textures are the archive's.
- **The rock's haze: still open, narrowed**:
  - Hiding the cloud domes, the stars dome, the swirl, the energy effects or the glow balls in the
    real game changes nothing. Turning its depth of field off changes nothing. So the haze is in
    its own colour pass.
  - The real horizon sky behind it is also brighter than the port's.
  - Left: per-pixel lighting with the bumped normals (the port lights per vertex with flat
    normals), and the brighter night horizon.
- **Per-pixel bump lighting** (oracle tracebump.txt):
  - The bump maps (bmap_*.d3dtx) keep their picture in the nested mSub20 texture (type 3 normal
    map, DXT5); the top level's mDDS is empty. The texture loader now skips empty pictures
    (meta_check: 1091 pictures decoded, 0 not; was 129 bmap_* undecoded).
  - sMaterialBumpDepth = (h, h, 1) with h = the part's mfBumpHeight x 2.6, traced on six parts
    (heights 0.06, 0.6, 1.146, 1.26, 1.8, 3 -> 0.156, 1.56, 2.98, 3.276, 4.68, 7.8).
  - The vertex program (59a4cd5d) builds the tangent frame x = cross(n, t), y = t, z = n from the
    PC meshes' mTangents stream (now loaded; others get (1, 0, 0)).
  - The port's lighting moved from the vertex to the fragment shader: the lights' vectors and
    fades per vertex, the dot products per pixel with the bumped normal (map: 2 (g, a, b) - 1, x
    the depth, normalised). The lightmap term x dot(bumped normal, (g, g, b)) of the lookup.
    TOMI_NO_BUMP_LM=1: flat (no bump map); TOMI_BUMP_K: the depth factor (2.6).
  - Frame means (rows 96 - 672) unchanged from the per-vertex factor: menu 700 (72, 65, 39), sky
    800 (0, 24, 42), deck 1650 (40, 60, 72), Elaine 2130 (50, 67, 67). The detail is per pixel only.
  - The rock island's haze is not this: the bump touches only its cliff part, and its region
    (real mean (61, 108, 97), std (38, 47, 45)) stays (52, 103, 112), std (46, 62, 70).
- **Generated mip levels** (found while checking the rock): the PC textures store only level 0
  (env_gelatoisland_cliffrocksc: 131200 bytes = the DDS header + one 512 x 512 DXT1 level) with
  mbIsMipMapped 1, mbEmbedMipMaps 0, mNumMipLevels 10: the engine builds the rest at load. The
  port now does (2 x 2 box average) for textures that ask; lightmaps and bump maps say 1 level and
  stay so. TOMI_NO_GEN_MIPS=1: off. Far surfaces now sample small levels as in the real game
  (less shimmer); the rock's look did not change.
- Tools: meta_check -bumps (every mesh part with a bump map: primitives, height, map);
  render_shot --texture with TOMI_TEX_LEVELS=1 (mean colour per mip level); TOMI_DDS_LOG=1.
- The fragment shader's uniforms shared with the vertex shader are highp (GLSL ES wants the same
  precision in both). Vita build links; iPad script_run 0 errors.
- **The rock island's haze: solved** (oracle hazesnap.txt):
  - New in the proxy: "snap <draw numbers...>" saves render target 0 before those draws on the
    trace frame (rt_<frame>_<draw>.bmp); traced draws also log their vertex layout and the first
    24 vertices' values per element ("#V").
  - Snapshots of real frame 9119: after the opaque pass the rock looks like the port's (green,
    high contrast). The haze comes in at draws 762 - 764: three alpha-blended copies of
    fx_smokewavebocean.d3dmesh (agents fx_smokewavebocean1 - 3, 150 triangles, 300 vertices,
    fx_smokebig_mediumdark), a mist band over the sea between the ship and the island.
  - Their shader (vs e10107e2 / ps 65e999d7): colour = max(ambient, 0) x texture (ambient
    (0.35, 0.7, 1)), alpha = texture alpha x the vertex alpha (TEXCOORD1, FLOAT1).
  - The vertex alpha is the mesh's mColors stream read as one 32-bit float a vertex: the real
    values 0 / 0.25 / 0.5 are the bytes 00 00 00 00 / 00 00 80 3e / 00 00 00 3f. The port read
    the third byte over 128 (1.0 or 0 here; mean 0.067), so the mist was almost invisible. It
    now reads the float (TOMI_ALPHA_BYTE: the old byte reading, for tests).
  - Rock region (blue contrast std): real 42, port 70 -> 62; the island is now a hazy blue as in
    the real frame. Whole frames (rows 96 - 672), real / port: deck 1650 (42, 67, 84) /
    (44, 68, 84), was (40, 60, 72); Elaine 2130 (52, 69, 65) / (51, 69, 71); menu 700 unchanged;
    sky 800 (0, 29, 47) / (0, 23, 42), still darker.
  - Left: the aurora glow and the depth-of-field composite (draw 793) add more haze in the real
    frame; the night sky stays darker in the port.
- Tools: meta_check -sets (every mesh part: primitives, vertices, diffuse map); render_shot
  TOMI_ITEM_LOG=<agent substring> (place, alphas, texture transform, first vertex alphas).
- **The night sky: the glow after-effect** (oracle skysnap.txt,
  glowpost.txt):
  - The sky-only frame (port 800 / real 2200) is close: real (0, 26, 44), port (0, 23, 42). The
    visible difference was the deck view's sky: real a broad soft green haze, port thin rings
    (sky left real (69, 113, 81), port (38, 71, 76)).
  - The proxy now logs Clear calls on the trace frame ("#K": before which draw, flags, colour).
  - The real frame's end (draws 768 - 788): the scene is kept aside; colour and alpha cleared to
    0, depth kept; the parts with mGlowIntensity > 0 drawn again with their own shaders and
    blending, RGB only (768 - 773: LeChuck's three beard swirls, the three fx_voodooswirl parts),
    then again writing only alpha = sGlowIntensity (vs 5c29bb95 / ps 70b9528e, no blending,
    774 - 779); depth cleared; 5-tap blur (1 4 6 4 1) / 16 across then down at 256, 128, 64,
    32 (ps 84536516 / 155e6d47 ...; c0 = 1 / size); composite ps 3bccb470: scene + 5 x
    blur.rgb x blur.a, the scene's alpha.
  - Glowing parts in the game's meshes (meta_check -sets now prints glow): fx_voodooswirl (3),
    sk14_lechuckdemon beard swirls (3), the title-card logo glows (2), fx_lightshaft_inventory
    (0.15).
  - Ported: render/glow.{h,cpp} (keep, clear, blur chain, composite) and two more passes of the
    draw loop over glowing parts (u_glow_out: the alpha pass). TOMI_GLOW=0: off;
    TOMI_GLOW_SCALE: the factor (5).
  - Deck view sky, real / port: left (74, 119, 83) / (82, 132, 81), was (38, 71, 76); middle
    (85, 139, 100) / (83, 136, 97), was (61, 106, 94). Frames 700 / 800 / 1650 / 2130 unchanged
    (no glowing parts in view). Vita build links (glCopyTexSubImage2D, FBOs) - not run on a Vita.
- **The swirl's rings: anisotropic filtering**:
  - The port's rings were broad and soft even without the glow; with TOMI_NO_GEN_MIPS=1 they
    were crisp, so the softness came from the mip levels at a grazing angle.
  - The proxy's "#T" line now also gives the texture's level count and the stage's sampler
    states (GetSamplerState, device vtable 68: mag, min, mip filter, LOD bias, max mip level, max
    anisotropy). (A first try used 69, SetSamplerState, by mistake - it only disturbed the trace
    frame.) The swirl's draws: 9 levels (the engine-built chain), mag 3 / min 3 (anisotropic),
    mip 2 (linear), bias 0, max anisotropy 4.
  - The port now sets GL_TEXTURE_MAX_ANISOTROPY_EXT 4 on mip-mapped textures when the driver has
    GL_EXT_texture_filter_anisotropic (src/platform/gfx_gl.c; TOMI_ANISO=n, 1: off). The rings
    are thin and crisp again. Frames 700 / 800 / 1650 / 2130 unchanged in mean; iPad script_run
    0 errors; the Vita build links (the extension is used only if the driver lists it).
- **First run on the real Vita** (2026-12-12; installed and updated on the device):
  - Installed: TOMI.vpk copied to ux0:, the 7 iPad .ttarch to ux0:data/tomi/, installed
    with VitaShell. Launched over ssh-vita.
  - Menu: 40 - 58 fps, correct. The opening (adv_ocean_demo, 347 agents; title card): 6 fps, draw
    ~140 ms a frame (draw calls ~75, draw items ~15, the rest unlabelled), update ~25 ms (chores
    17, idles 10, skinning 9, anim mix 6); black bands across the picture. (A New Game tap at
    36 s was a manual one.)
  - Suspected: the glow (screen copies on vitaGL) - now off on the Vita unless glow-on.txt is in
    the data folder; and the per-pixel lighting shader - the Vita now builds a TT_LITE variant
    (lights summed per vertex, no bump map, no lookup loop; TOMI_SHADER_LITE=1 shows it on the
    PC). iPad data frame 1650: lite and full pixel-identical (the iPad data mostly has no scene
    lights); PC data: slightly brighter, no bump detail.
  - The log now has "glow", "lights" and "present (GPU wait)" timings and, each second, the last
    frame's draws / skinned meshes / triangles, for the next Vita run.
- **Stretched characters on the real Vita** (2026-12-12):
  - 16 screenshots through the LeChuck / Elaine scene: skinned characters (LeChuck's robe, the
    monkey, Elaine's hair, the oarsmen) thrown into long spikes; scenery fine; the PC draws the
    same scenes correctly. Not in Vita3K (2026-12-10).
  - New switches, read from the data folder (the Vita has no environment): gpu-bones.txt (a
    number: the GPU palette size, the shader's TT_BONES; TOMI_GPU_BONES on the PC) and
    cpu-skin.txt (skinning on the CPU; TOMI_CPU_SKIN). The startup log line "skinning: ..."
    says which. PC frames identical with each.
  - Real Vita, same scene, three runs: palette 160 (default) - spikes; palette 100 (LeChuck's 148
    and Guybrush's 104 bones then on the CPU) - LeChuck and the monkey clean, Elaine's hair and a
    hand still thrown out; CPU skinning - all clean, but draw ~62-66 ms against ~31-40 (8-12 fps
    against 13-19).
  - So the vertex shader's bone arrays fail on the real GPU (Vita3K does not show it). Not yet
    known: whether it is the arrays' size (the limit below 100 bones) or something else in the
    indexing. Program installed on the Vita: this build (default 160 - still spiky); previous
    ones backed up in tmp/vita/backup. Switch files removed again.
- **The cause of the stretched characters: float -> int rounding on the Vita GPU**:
  - An earlier port met the same spikes (2026-12-01) and found it with a read-back test: the
    Vita's GPU converts float to int rounding to the nearest even (3.5 -> 4), where a PC (and
    Vita3K) truncates (3.5 -> 3). Its fix: drop the fraction explicitly.
  - Here the skinning shader picked the bone with int(fi + 0.5): fi = 5 -> 5.5 -> 6 on the Vita,
    so every odd bone read the next one's data. That explains every character tearing, the
    partial "fix" with 100 bones (chance), and CPU skinning being clean. Now int(floor(fi + 0.5)).
  - The only other float -> int in the shaders (the bump lookup) already floors. PC frame
    identical.
  - Real Vita (installed without a backup): six shots through the LeChuck /
    Elaine scene, every character intact, GPU skinning with the 160-bone palette; 20 - 21 fps
    there (draw ~27 ms, update ~20 ms).
- **Speeding up the Vita's CPU side**:
  - render_shot --bench F: frames F to -f all updated and drawn, the profile's average per frame
    printed (fixed 1/30 s steps: repeatable). The iPad-data opening, frames 1500 - 2700, PC:
    chores 1.8 ms (idles 1.2, of which applying 0.4), draw items 1.1, skinning 0.8, anim mix 0.6.
  - apply_idles: every agent of every scene was given an idle_controllers entry (erased again
    each frame), its idle chore's name lower-cased and looked up by string, and put in a
    std::set. Now the name and data are cached on the agent (looked up only on a change), entries
    are made only for agents with an idle, and the seen list is a reused sorted vector. idles
    1.2 -> 0.9 ms (PC), the same pictures.
  - Posing over the cores (src/platform/jobs.c, from an earlier port, now built): while the draw
    list is built the main thread only gathers each skinned agent's animation layers; the mixing
    and the GPU palettes run as job pieces after the list (the Vita: helper threads on cores 1 - 3;
    the PC: in order on the caller). bone_pose (agents on a parent's bone) finishes a waiting pose
    first, and only palettes in palettes_ are deferred (the first try crashed on both). TOMI_NO_JOBS
    / no-jobs.txt: all on the main thread. The whole opening (144 scenes, --scan 30) without a
    crash; iPad and PC frames identical with and without the jobs.
  - Real Vita, the LeChuck / Elaine scene (same run as before, installed without a backup):
    20 - 21 -> 21 - 23 fps; update ~20 -> 17.5 - 19 ms; draw unchanged ~26 - 28 ms. Per frame:
    anim mix 7.2 -> ~1.0 on the main thread, but "pose jobs" (the main thread working and waiting
    for the helpers) 3.0 - 3.6 - 16 skinned agents split unevenly (LeChuck's 148 bones a large
    share); skinning 10.5 -> 3.5 - 4.3; idles 7.5 -> 4.8 - 5.1; chores 15 -> 11.6 - 13. Left:
    draw items ~13 - 15 (of which the posing above), chores ~12 (idles 5, chore props 3.3, chore
    apply 2.2 - 3, navcams 2.8), draw calls ~6.5, scripts 2.4, triggers 2.4.
- **A cheaper draw list**:
  - Measured with temporary timers (--bench, PC, iPad opening 1500 - 2700): the list 1.0 ms -
    sorting 0.3 (items ~170 bytes moved by stable_sort), transforms and property keys 0.3, meshes
    and posing 0.3, waiting for the pose jobs 0.3, visibility 0.1.
  - Sorted as pointers now. View culling added: each mesh's box as a sphere (1.5 x for skinned
    meshes), through the agent's matrix, against the six planes of the view (column-major vp:
    row 3 +- rows 0 - 2); meshes with a set's local transform, or no box, are never culled;
    culled before posing. TOMI_NO_CULL / no-cull.txt: off. drawn_ (a string per drawn mesh per
    frame, read by nobody) only when keep_drawn_.
  - Checks: the whole iPad opening (--scan 30, 144 frames) the same brightness / contrast with
    culling on and off; PC frames 1650 / 2130 pixel-identical to before; the rock frame identical
    with and without culling (237 rain-streak pixels differ from the build of the morning). PC:
    list 1.0 -> 0.8 ms, draw calls 0.7 -> 0.5. iPad scripts 0 errors; the Vita builds.
  - Real Vita, the same scene (installed without a backup): 21 - 23 -> 23 - 28 fps; draw 25 - 31 ->
    17.6 - 25 ms (update unchanged, 16.5 - 19.6). Draws a frame 210 -> 66 - 132 (skinned meshes
    16 -> 4 - 9, triangles 99 k -> 35 - 70 k); draw calls 6.4 -> 2.3 - 3.2 ms; draw items 13 - 15
    -> 10.5 - 11.4 ms; pose jobs 3 - 3.6 -> 1.0 - 1.8 ms. Left: the update ~18 ms (chores ~13:
    idles 4.8, chore apply 3.6 - 3.9, chore props 3.3, navcams 2.9; scripts 2.4, triggers 2.4).
- **A cheaper animation update**:
  - PC --bench (iPad opening 1500 - 2700): chores ~1.5 ms - idles 0.8 (applying 0.4), chore
    props 0.5 (own tracks 0.3, nested 0.1), node animations 0.2, blocking 0.1.
  - apply_chore_props: the "outranked" check walked every higher controller's tracks for each
    track (idles: every playing controller outranks them); each chore's (key, agent) pairs are now
    a sorted list (ChoreData::prop_hashes, made on first use) and the check a binary search. A
    per-frame table of all playing controllers' tracks was tried first and was slower (the
    opening's big chore re-hashed every frame). Tracks find their agent by a crc made at load
    (PropTrack::agent_crc); the scene named like the agent is searched only without such an agent
    or for the active camera; nested chores are de-duplicated with a small list, not a set.
  - apply_chore: the node pass built every agent's layers each frame to look for a node
    animation; may_move_node (cached on the ChoreAnims, nested chores followed as chore_layers
    does) skips agents none of whose clips has a node track or constant.
  - Checks: the whole iPad opening (--scan 30, 144 frames) identical to before; PC frames 1650 /
    2130 identical; iPad scripts 0 errors. The PC gain is within its run-to-run noise (chores
    1.4 - 1.6 ms); to be measured on the Vita.
- **The Vita's sunset sky** (the Vita showed a sunset sky while the PC showed a
  storm with rain):
  - Both data sets give the sky domes the same "Render Texture Overrides" (adv_ocean_demo's
    obj_skyDomeOcean / obj_skydomeClouds sceneprops: env_flottownbg* -> env_flottownsunsetbg*,
    the water transition -> its sunset version; logged with TOMI_ITEM_LOG). What turns them to a
    night storm on the PC is the scene's lights (the domes are lit by the ambient sunset lights,
    keyed dark over the opening). The port had scene lights off for the iPad data: the Vita showed
    the sunset textures unlit.
  - Now on by default for both (TOMI_LIGHTS=0: off). iPad data, first sky shot (frame 800):
    unlit (18, 51, 63), lit (0, 20, 34), the real game ~(0, 27, 45); the title menu's logo draws
    cleanly lit. The whole iPad opening runs (--scan 30); iPad scripts 0 errors.
  - The rain: the PC prologue.lua has a RainThread keeping fx_rain_parent (fx_sphererain1 - 6) at
    the camera; the iPad prologue.lua has no rain code at all, and its scene no rain agents (the
    mesh fx_sphererain.d3dmesh is still in its archives). The iPad release has no rain: the Vita
    (iPad data) matches it.
  - Left: some lit iPad colours are stronger than the PC's (the cabin door a saturated blue) - the
    iPad lighting model (set_lights, not the PC's) to be compared.
  - Real Vita (installed without a backup), the same scene: a night sky with stars, as the
    original. Speed 23 - 28 -> 21 - 28 fps: the animation update is cheaper (chores 13.4 -> 10.3 ms:
    chore apply 3.9 -> 1.6, chore props 3.3 -> 2.2, idles 4.8 -> 4.0) but the scene lights cost
    on the draw side (draw calls 2.3 -> 6.0 ms, of which picking the lights per part 1.2; the lit
    per-vertex shader path), so the frame rate stays about the same.
- **The Vita on the PC version** (the port is to be based on the PC version,
  using the iPad version as a reference for the debug symbols and touch screen capabilities, but
  still using the left stick to move Guybrush):
  - Copied to ux0:data/tomi_pc: the four PC .ttarch (257 MB) and MonkeyIsland101.exe
    (read for the .lenc script key, as on the PC). The Vita build uses that folder when the exe is
    there, unless ux0:data/tomi/use-ipad.txt exists; its saves go to ux0:data/TOMI00001_pc. The
    iPad files stay in ux0:data/tomi as the fallback. The log is then ux0:data/tomi_pc/log.txt.
  - The left stick: the PC scripts keep the Xbox 360 stick code - event 1024 (kEventCodeLeftStick)
    -> game.imap -> Game_OnLeftStick(event) -> DirectControl_SetJoystickDirection(Vector(event.x,
    event.y, 0)); menus, inventory and dialogs have their own OnLeftStick. The Vita build now queues
    1024 with the left stick's x / y (y up) each frame while it is pushed and once (0, 0) when let
    go (Vita only: on the PC the platform layer maps W A S D to the stick and the game reads those
    keys too). Checked on the PC with script_run -i (frames 4500 - 4559, PC data): stick up moves
    Guybrush from (0.04, -0.04, -4.02) to (-0.64, 0, -4.32), right to (0.53, 0, -5.04) - camera
    relative, the game's own direct control; no stick: he stays. 0 script errors.
  - Touch on the PC data: taps are mouse clicks, drags the PC's click-and-drag walking (as before).
  - The PC textures stay DXT on the Vita (gfx_gl_texture_dxt; no mips there yet).
  - First run on the real Vita (installed without a backup): "data in ux0:data/tomi_pc", the PC
    scripts keyed from the exe; the PC title menu (with Quit) at 35 - 59 fps; New Game -> the
    opening, night storm with rain, the characters intact. Memory fine: after 1800 frames C heap
    28 MB, vitaGL RAM 60 MB / VRAM 55 MB free (the DXT textures kept compressed).
  - 14 - 15 fps in the LeChuck / Elaine scene (iPad files: 21 - 28): draw ~48 - 54 ms - draw calls
    18 (picking lights 6.8), draw items 17.5, the GPU wait at present 15 ms; ~280 - 300 draws a
    frame (iPad: 66 - 132). Update ~16 ms.
  - Faults in the pictures: rectangular blocks (white, black, pixel-blocky) over parts of some
    frames, and the rain drawn as thick bright stripes (thin streaks on the PC). Not yet known
    which textures / meshes; the PC build of the same frames is clean.
- **Tiles of another frame on the Vita's screen** (they were seen on the screen too, not only in screenshots):
  in the PC opening, rectangular tiles (the GPU's screen tiles) show an earlier camera shot or a
  half-drawn moment (rain on black). Suspected: GXM's per-frame buffers overflowing with the PC
  files' load (~300 draws, ~80 k triangles; each draw's vertex constants ~5 KB with the bone
  table): the parameter buffer (16 MB default) and the vertex ring (2 MB default). Now set before
  vglInit: parameter 32 MB, vertex ring 8 MB, fragment ring 1 MB, VDM ring 256 KB
  (vglSet*BufferSize); <data root>/gxm.txt ("param vertex fragment vdm" in KB) overrides them; the
  log line "GXM buffers: ..." says which. To be checked on the Vita.
  - Real Vita with the larger buffers (log: "GXM buffers: parameter 32768 KB, vertex ring 8192 KB
    ..."): the tiles of an earlier shot are still there (12 shots of the opening). Not the buffer
    sizes. Ruled out by reading: no render-target switch, read-back or copy mid-frame (glow and depth
    of field off on the Vita; gfx_gl_read_pixel never called); the colour and depth are cleared at
    each frame's start; the swap is vitaGL's own (it waits for the frame). The iPad files showed a
    milder form earlier (a smeared band).
  - Test switches added (data folder): finish.txt (glFinish before each swap), double-buffer.txt
    (vglUseTripleBuffering off); with no-cull.txt, no-jobs.txt and gxm.txt.
  - Four test runs on the real Vita (one install; switch files made and removed per run), 10 shots
    of the opening each:
    1. as before: stale tiles in most shots (15 - 16 fps);
    2. finish.txt (glFinish before each swap): every shot clean - but 8 - 10 fps, the draw 80 -
       100 ms: the GPU needs ~80 - 100 ms a frame in this scene, the game gave it one every ~60 ms;
    3. double-buffer.txt: fewer stale tiles, not clean;
    4. no-jobs.txt + no-cull.txt: few tiles but long thin streaks across the picture (geometry that
       culling removes - culling helps the Vita here).
  - Cause: frames handed to the GPU faster than it draws them; vitaGL let a screen buffer be shown
    or reused before its tiles were drawn. Fix: plat_video_sync (glFinish) before each frame's
    drawing, after the game's update (which so still overlaps the GPU's work); no-sync.txt turns it
    off (tests). vitaGL declares GLsync but no fence functions, so glFinish it is. The honest rate is
    what the GPU manages (~10 fps here): its load is now the thing to cut (no mip levels for the PC's
    DXT textures on the Vita, the rain spheres' overdraw, ~300 draws).
  - Checked on the real Vita (installed without a backup): 10 shots of the PC opening, all clean.
    10 - 13 fps (waiting before the swap gave 8 - 10: the update now overlaps the GPU). Per frame:
    "GPU sync" (waiting for the last frame) ~37 ms, draw scenes ~23, chores ~11 - the GPU's load is
    what limits it now.
- **Mip levels for the PC textures on the Vita**: the Vita keeps the PC's DXT
  pictures compressed, and they carry only level 0 (mbIsMipMapped, levels left to the engine), so
  it sampled full-size textures everywhere. build_mips now makes the chain for compressed pictures
  too (build_dxt_mips): level 0 decoded, 2 x 2 box averages, each level compressed again in the
  picture's own format (encode_dxt: a range fit per block - the colours' bounding box inset by
  1/16, nearest of the decoder's own palette; DXT1 with transparent pixels in the three-colour
  mode; DXT5 alpha end points with eight steps; DXT3 4-bit alpha). Checked with render_shot
  --texture and TOMI_TEX_DXT=1 (the Vita's way decoded back, against the PC's RGBA levels): mean
  error 0.3 - 3 / 255 per channel on the levels below 0, level 0 identical (cliff rock, rain,
  voodoo swirl, LeChuck's beard swirl); the rock's lightmap stays one level as flagged.
  - Real Vita (installed without a backup): no measurable change - 10 - 13 fps as before, the wait
    for the GPU 37 - 41 ms a frame (36.6 before); loading no worse (4 seconds below 6 fps in both
    runs); VRAM free after 1800 frames 27 MB (31.9 before). Texture size is not what loads the GPU
    here; the mip chains stay (less shimmer, cheaper far away). Next: find what the GPU spends its
    ~80 ms on - overdraw (the six rain spheres, the sky domes, the smoke waves), vertex work, or
    the ~300 draws.
- **The port's drawing restructured as the original's** (docs/renderer-original.md): the draw loop is now three phases - collect (one prepared instance
  per draw: textures with overrides, blend / depth state, texture transform, lights, bump, and an
  effect key of the shader switches it uses), sort (the groups as before - opaque first, layers,
  blended back to front - and opaque draws within a layer by effect, then textures, then mesh, as
  RenderInstSort orders by layer, effect and state), draw in runs (state and switches only on a
  change; per draw the matrices, bones and what else differs). Lights: set_lights / set_lights_pc
  now fill a LightBlock; one block per distinct light set a frame (agent, group, texture,
  lightmapped, place), uploaded only when it changes between draws.
  - Checks: the whole iPad opening (--scan 30, 144 frames) identical before / after; PC frames
    1650 / 2130: 2 pixels differ (coplanar surfaces now drawn in another order); the rock frame
    250 (rain streaks, as between earlier builds). PC --bench, three runs each: draw scenes
    2.7 - 2.8 -> 2.5 - 2.7 ms, draw calls 1.2 -> 1.0 - 1.1, lights 0.4 -> 0.3. The Vita builds.
  - Real Vita (installed without a backup), the PC opening: 10 - 14 fps (10 - 13 before). The CPU
    side is cheaper - lights 6.4 -> 2.6 ms, draw calls 16.8 -> 13.1 ms a frame - but the wait for the
    GPU stays ~41 ms: the GPU limits the frame rate, so the CPU gain barely shows. 9 of 10 shots clean;
    one mostly black below a straight edge (a cut's fade or a screenshot mid-draw - to watch).
- **What the Vita's GPU spends its time on**: five runs of the PC opening,
  each with one group not drawn (skip-agents.txt, made before and removed after each run), the
  mean over game time 55 - 110 s against the normal run (11.0 fps, GPU wait 39.1 ms a frame):
  rain (fx_sphererain1 - 6) 13.8 fps / 19.9 ms - half of the GPU wait; sky and cloud domes
  (obj_skyDome*, six) 12.3 / 30.3; the corner vignette (ui_vignette_01 - 04, four full-screen
  panels) 11.8 / 33.4; the mist bands 11.3 / 36.9; the ocean surface 11.2 / 36.9. The cost is
  overdraw of large see-through surfaces: the six rain spheres, additive (mode 8), each covering
  most of the screen.
- **Lighter shader variants**: the scene shader is now built three ways
  from one text - 0 main; 1 without the cutout's discard (TT_NO_DISCARD: draws whose alpha
  threshold is 0 never discard anyway; on a tile GPU a shader with discard loses hidden-surface
  removal); 2 "plain", the Vita's lite build only (TT_PLAIN: also no lightmap lookup, no
  depth-of-field or glow output) for draws without a lightmap or bump map - the rain, the sky
  domes, the vignette, the characters. Each variant has its own uniform location table
  (TT_UNIFORMS, use_variant); the frame's values are set in each; the draw loop picks the variant
  per draw (main for cutouts and the glow / depth-of-field passes). TOMI_ONE_SHADER /
  one-shader.txt: variant 0 only.
  - Checks: the whole iPad opening (144 frames) identical with and without the variants; PC data
    with the lite shader (frames 1650, 2400) pixel-identical. The Vita builds.
  - Real Vita (installed without a backup), the PC opening, mean over game time 55 - 110 s:
    **20.4 fps (11.0 before), the wait for the GPU 0.5 ms a frame (39.1 before)** - more than the
    rain's own share (without it: 13.8 fps / 19.9 ms): the discard in the single shader had cost
    the tile GPU its hidden-surface removal for every draw. The frame is now CPU-bound (update
    ~16 ms, drawing ~30 ms). Pictures right (one dark shot at a cut, as before).
- **Drawing's CPU side, first cuts**: the Vita's last run (20 fps) spent
  ~30 ms a frame drawing - the list ~11 - 16 (posing ~4 - 6, gathering animation layers 1.5 - 4,
  waiting for the pose jobs 1 - 3), issuing ~6 - 13 (lights ~2.5). Cut: each agent's meshes kept
  between frames while its "D3D Mesh" / "D3D Mesh List" keys and names stay the same
  (agent_gpu_meshes - was a list of names lower-cased and looked up for every agent every frame);
  "Render Texture Overrides" looked up once per agent a frame; the texture-transform table keyed
  by a lower-case name made at load (Set::diffuse_lower). New timers: "draw collect" (preparing
  the draws) and "draw submit" (the GL calls). The whole iPad opening and two PC-data frames (lite
  shader) identical.
  - Real Vita (installed without a backup), mean over game time 55 - 110 s: 20.4 fps, as before -
    draw calls 11.2 -> 10.4 ms, lights 2.6 -> 2.4 (getenv was cheap there). The split now: draw
    scenes ~30 ms = the list 13.8 (posing 4.5 incl. gathering layers 2.1, waiting for pose jobs 2.5;
    the rest ~6.8: per agent visibility, keys, transforms, culling, items) + collect 6.0 (lights 2.4)
    + submit 4.4 (the GL calls); chores 11.6, scripts 2.8, triggers 2.8.
- **Each agent's draw-property keys kept**: akey() keeps, per agent, the keys
  drawing reads every frame (Runtime: Visible, Camera Facing, Render Axis / Global Scale, Render
  Layer, Render Depth Test / Write, Render Constant Alpha, Render Texture Overrides, Skeleton File,
  D3D Mesh / Mesh List, Render Lighting Groups); found again only when PropertySet::generation()
  moved (any set's structure changed: a key added / removed, parents, sets loaded / dropped) or the
  agent has another set; the values are read through them each frame. The counter moved 11 times
  in 1200 frames of the opening (render_shot --bench prints it).
  - Checks: the whole iPad opening (144 frames) identical; PC data frames (lite shader 1650 / 2400,
    full 2130) pixel-identical. PC --bench, old and new builds alternately, three pairs: draw scenes
    2.7 - 3.0 -> 2.5 - 2.7 ms. The Vita builds.
  - Real Vita (installed without a backup), mean over game time 55 - 110 s: 20.4 -> 21.3 fps; draw
    items 13.8 -> 12.2 ms, draw scenes 29.9 -> 28.1; collect 5.7, submit 4.5, posing 4.3, waiting
    for pose jobs 2.5, chores 12.0.
- **Animation update: the nav camera's track search**: nav_track_time
  (NavCam::GetTrackTime: ~100 - 300 coarse steps along the track, then finer ones) built a whole
  stand-in Agent and copied the Camera for every step, every frame - 2.9 ms a frame on the Vita
  (0.2 on the PC, where allocation is cheap). Now one stand-in and one camera copy per search, moved
  per step (world_transform keeps no cache, so reusing it is safe); the look-at key names hashed once.
  The whole iPad opening identical (14 of its frames through nav cameras); the deck camera at
  (7.81, 1.91, -0.45) as before. Not yet measured on the Vita.
- **Back-face culling** (reference frames from a video of the real game: the "Deep in the
  Caribbean" shot shows clouds, stars, the rock island and LeChuck's ship; the port showed rain on a
  plain blue gradient):
  - The real game (oracle skydomes.txt) has the same placement as the port in that shot: the domes at
    the origin, the camera cam_cutsceneChore at (274.26, 4.63, -77.27) - 285 m from the domes'
    centre, outside their 249 m (obj_skydomeocean.d3dmesh mRadius 248.84); the island at
    (-7.67, -1.34, 6.13). Its draw trace (skydometrace.txt) puts the dome's centre 284 m in front of
    the camera: an ordinary object, not drawn around the camera.
  - The port drew both sides of every triangle (GL_CULL_FACE off): the domes' near wall hid
    everything inside them. The proxy now logs D3DRS_CULLMODE per draw ("cull="): in the deck frame
    301 of 320 colour draws cull mode 2 (the rain spheres, the domes...), 14 none (double-sided
    parts), 5 mode 3 (cloud-dome parts - obj_skydomeClouds3 has a -1 x scale: mirrored).
  - Now: parts not mbDoubleSided are culled (glFrontFace CCW in the port's view = D3D's mode 2, found
    on the dome shot: CW culls the wrong side - a black screen), mirrored ones (negative determinant)
    with the other winding, double-sided ones not; the cull state is part of each draw's state.
    TOMI_CULL=off / cw / ccw. The Caribbean shot now shows the clouds, stars, island and ship as the
    real frame; deck and Elaine frames change in ~10 % of their pixels (the rain spheres' back
    halves gone, as in the real game; mean +2).
- **Logo card swap:** the opening chore (demo_cs_demoopening_e1_25) has a texture resource
  ui_titlecard_logolucasarts.d3dtx (and the logotype's) whose control animation holds, besides the
  float transform values, a KeyframedValue<String> of type 0x16: 'ui_titlecard_logolucasarts' at
  5.51 s, 'ui_titlecard_logotelltalegames' at 16.25 s - the card turns from LucasArts' logo to
  Telltale's. The port skipped String values; now kept (ChoreData::TexTrack::names, stepped) and the
  renderer draws TexXform::replace in place of the part's texture. Port frames 600-680 show the
  LucasArts card, 960+ the Telltale card (reference: the Telltale card at 0:25 of a video).
- **Monkey close-up ("Behold, the legendary Thirteenth Monkey", port ~1770 = real ~4120):** the
  port draws a dark wedge (LeChuckDemon part 7, his hat, one-sided) over the top left; the real game
  draws the hat too (trace monkeytrace.txt: cull mode 2) but it is not seen. The camera follows his
  head: real camera - head = (0.094, 0.170, 0.075) at 4101-4141 (lechuckhead2.txt, a probe agent
  AgentAttachToNode'd to 'head'); the port's (0.115, 0.17, 0.037). Clip planes equal (near 0.01, far
  350 - also in the real projection). With the opposite cull winding the port's screen is all black:
  the camera is inside the hat, as in the real game; the wedge is the part of the hat facing it.
  Head above the root: real 1.59 m (root y 0.79, head 2.38), port 1.49 m (0.83 / 2.32) - the
  port's LeChuck pose is ~10 cm more crouched there, which puts the hat's brim in view. Open:
  find which of his animations (blend / weight / additive) the port mixes differently.
  - Port script gaps found on the way: AgentGetWorldPos of a bone-attached agent (MonkeyA on
    LeChuck's wrist_L) gives its non-bone position; AgentAttachToNode with a 'dummy' agent gives
    (0, 0, 0); AgentHasNode returns nothing.
  - Debug switches: TOMI_BONE_LOG=agent:bone (a bone's world position), TOMI_SKIP_SET=agent:n (one
    part not drawn).
- **Vita r11 (culling, logo swap, nav-camera search; PC data):** installed (sha256 d1275034...).
  The menu now asks "Ready to start a new game?" after New Game (a save exists): the runner taps
  "Yes, I am!" (388, 383) with YES_TAP=1. Shots: the Telltale card, the Caribbean shot with the
  island, ship, clouds and stars; the monkey close-up still has the hat wedge. Mean over game time
  55-110 s: 19.8 fps, update 20.6 ms, draw 31.2 ms (r10: 21.3 fps) - the Caribbean shot now draws
  the sky, island and ship that were hidden before (draw 31-45 ms there).
- **An earlier port's wiki, chapters 2.2-2.5 and 2.11 (Vita practices), checked against this port:**
  already in place - vitaGL's smaller pools (vglInitWithCustomThreshold), low-precision pixel
  programs (shark wrapper), one shader per case (variants, no discard), int(floor(x + 0.5)), the
  clocks (444 / 222 / bus 222 / GPU bus 166), helpers on cores 1-2 with the main thread on core 0,
  waits that sleep after 2000 looks, the mixer on core 2 with its own file thread, RGBA textures
  under 16 pixels enlarged, a native renderer (no Direct3D replay), view culling. Added:
  - DXT chains stop at their last level of at least 4 x 4 (smaller ones damaged vitaGL's pool) and
    GL_TEXTURE_MAX_LEVEL is set on the Vita to match; sceGxmTransferFinish before each further mip
    level (DXT, PVRTC, RGBA: the level before may still be in flight while the memory is
    re-allocated); DXT pictures with a side under 16 pixels decoded to RGBA (enlarged there).
  - The log line "clocks: ARM, GPU, bus, GPU bus" to confirm them on the console.
  - The scene's texts in one vertex upload per frame, drawn in runs per font page (was one upload
    per text and page); subtitle rows identical to before (0 pixels > 30 differ, frame 1500).
- **The earlier port's wiki, the rest (chapters 1, 3-9) checked:** already in this port - saves written as
  .tmp then renamed (sceIoRename does not replace), the stick full from 0.85 with a dead zone, the
  PS TV's Ext2 pad read only on a PS TV, the rear touch pad off unless asked for, the trophy set-up
  dialog on its own thread before any unlock, the previous log kept. Added:
  - The log goes to the card from a writer thread (core 1, below the game's priority, about every
    0.5 s; at once when the 64 KB buffer fills; closed at exit): a line written from the game's
    thread costs the real Vita up to ~50 ms (wiki 3.4) and this port logs every second. A crash loses
    at most the last half second of lines.
  - The build date and time in the log's first line (which build runs: check first).
  - msaa.txt in the data folder: smoothed edges, 4 samples a pixel ("2": two). Off by default
    until measured on the console (wiki 7.1: 58 against 60 fps there).
  Not taken: the earlier port's level-geometry joining and particle sheet (its own data), the frame-rate Auto
  option (this port runs at ~20 fps), film patience (Ch. 1 has no films played through movie_vita yet).
- **Vita r12 (wiki changes + the unfinished pose mixer, from the working tree;
  sha256 ecdbec8d...):** log shows "clocks: ARM 444, GPU 222, bus 222, GPU bus 166" and the build
  date. Monkey close-up without the hat wedge. Opening 17.6 fps (r11b 19.8): "pose jobs" 2.1 -> 5.9
  ms (the new mixer), draw submit 5.4 -> 4.3. msaa.txt (4x): 16.6 fps, draw scenes +4.6 ms - left
  off by default.
- **Animation mix as the original's (LeChuck's hat in the monkey close-up):**
  - Original (iPad): every chore resource gets its own playback controller with its own
    mPriority (Chore::MergeAgentInstance); a nested chore is a sub-instance under its resource's
    controller. Per bone, the mixer takes values highest priority first, averages equal priorities
    by weight (that group counting as its largest weight), stops once ~full weight is reached,
    then pulls from the lowest group taken up to the highest (AnimationMixer_ComputeValue /
    AnimationMixerAccumulater). Each value is weighted per bone by the resource's
    mResourceGroupInclude against the bone's mResourceGroupMembership, clamped 0..1
    (ChoreAgentInst::AddAnimatedValue) - head gestures: AG_Neck +10, AG_Face -10.
  - Real-game tests: LeChuck's plain idle sk14_idle_leChuckDemon.anm at priority 3 or 100
    (ControllerSetPriority) does not move his head in the close-up (idleprio*.txt) - his idles
    do not reach the body while the cutscene holds him. Head probes (lechuckheadrot.txt): head
    (-7.24, 2.37, -7.09), turned ~21 deg from the port's, steady over a second.
  - Port now (anim/mixer.cpp mix_original): a mix tree - the agent's controllers, each mixed on its
    own; in a chore its resources by priority, a nested chore mixed on its own and entering at its
    resource's priority; leaves weighted by the resource-group masks. Controllers stack by
    Controller::anim_rank (0 chores, -1 style idles and PlayAnimation loops, -2 dialog background
    chores, -3 the walk animator's idle), then start order. TOMI_MIX_OLD=1: the earlier blend.
  - Result: LeChuck's head at the close-up (-7.24, 2.35, -7.08) (was (-7.25, 2.34, -7.04)); the hat
    wedge is gone from port frame 1767 on, still there 1760-1766 (the real game: none from the
    cut's start, oracle monkeycut.txt) - the remaining ~21 deg head turn is likely a procedural
    look-at (Procedural_LookAt is parsed but not applied; the chores key obj_lookAtElaine /
    obj_lookAtGuybrush). LeChuck still faces Elaine (TOMI_FACING at 50 / 73 s unchanged).
    Opening frames vs the old blend: 1500 / 2490 identical, 1720 4.3 % (LeChuck's head), 1650
    1.5 % (the hold monkeys' hands - real 3699-3799 shows one or two hands, timing-dependent),
    2130 0.3 % (Elaine's mouth: lip sync over the face chores). Anim mix 0.1 -> 0.2 ms (PC).
  - Debug: TOMI_DROP_LAYER=text, TOMI_DROP_GROUP=n, TOMI_BONE_LOG also prints the bone's axes,
    TOMI_LAYERS prints each group's controller.
  - Vita (run r12, built from this mix): no hat wedge on the real Vita, but the
    opening fell from 19.8 to 17.6 fps ("pose jobs" 2.1 -> 5.9 ms). Now: each skeleton's per-bone
    mask weights and tracked-bone flags are made once and kept (by skeleton and include list /
    clip), layers that count on no bone are not posed, untracked bones are not converted, and the
    tree and buffers are per-thread scratch reused across calls (no allocations per pose).
    Output byte-identical on the PC (frames 1650, 1770).
- **Vita r13 (the cheaper pose mix 927f2d0; sha256 9f9cf882...):** opening 20.4 fps over
  game time 55-110 s (r12 17.6, r11b 19.8); pose jobs 5.9 -> 2.4 ms, skinning 5.9 -> 5.2, draw
  scenes 33.8 -> 28.3. Monkey close-up without the hat wedge on the console.
- **The opening's Elaine part against the real game (camera-matched: real 4350 = port ~1900, real
  4449 = port ~1960, real 4650 = port ~2100; oracle elainepart.txt, shoulder.txt):**
  - The over-the-shoulder view toward Elaine is the real game's too (real camera (-5.39, 3.12,
    -9.59), port (-5.46, 3.39, -9.41)).
  - Depth of field: the real frames blur Elaine's back in the foreground (port 1960) and the deck's
    grate (port 1650); TOMI_DOF=1 renders both as the real game. Now on by default in the PC game
    (dof-off.txt turns it off); the Vita stays off unless dof-on.txt. render_shot: still TOMI_DOF=1.
  - The new animation mix (8bc3808) shows Guybrush's second hand out of the grate at 1650; the real
    game and TOMI_MIX_OLD=1 show one - passed on to the pose-mixer work.
  - Look-ats missing: the opening chore has nine Procedural_LookAt resources (module_procedual_look_at
    .prop with a target agent and an offset): Elaine -> LeChuckDemon 49.1-101.6 s, Guybrush ->
    elaine 102.4-117.8 / lechuckdemon 98.9-102.8, LeChuckDemon -> elaine / monkeya / lechuckdemon,
    Jacques -> jacques (sic) 94.2-98.8, two with no target. The port parses them but turns no head:
    at 1960 the real Elaine faces LeChuck (the back of her head), the port's looks aside.
- **Bone palettes (after the rendering decompile):** the original's per-frame skin cache shares
  matrices between a character's mesh parts; in the port every character in the opening is one
  skinned mesh with one palette already (sharing by agent and bone list found 0 to share in
  frames 1650 / 1770 / 2130 - not kept). But each *part* of a skinned mesh re-uploaded the whole
  palette: now a palette goes up only when the program does not hold it (kept per program, the
  variants may share one). Uploads per frame 151 -> 36 (1650), 66 -> 6 (1770), 36 -> 7 (2130);
  pictures byte-identical. TOMI_PALETTE_EVERY_DRAW=1: the old way.
  - Vita r14 (9f4011c, sha256 93ae8463...): 20.3 fps (r13 20.4) - no measurable gain; draw
    submit 4.3 -> 4.1 ms. Palette uploads were cheap on the console; kept (fewer GL calls, same
    pictures).
- **New game: the deck in T-pose before the opening** (seen on the Vita: Guybrush on the ship
  in the T-pose and the normal pose before the game starts): the port drew adv_ocean_demo for one
  frame (port frame 334) from a nav camera before the opening dialog's chore put up
  cam_cutsceneChore (frame 335) - Guybrush not yet animated. On the Vita those loading frames
  take a second or more. Real game (newgamestart*.txt): black from the menu until the cutscene
  camera, which is up two frames after SceneOpen; game.lua / trigger.lua's CameraPush of
  cam_nav_WobbleAnimation comes 6-8 frames after SceneOpen, under the chore's camera. The port
  pushes every "Camera Push" camera of the scene's data at creation (cam_nav_*_WobblePosition)
  and runs the scripts' pushes at once, so a nav camera was the view until the dialog started.
  Now a location opened with SceneOpen is not drawn for its first 6 frames unless a chore names
  a camera (Scene::fresh / drawable(), game_main and render_shot): frames 332-335 black, the
  water from 336 as before.
- **Procedural look-at (head turns) - anim/lookat.cpp:** the opening chore's nine look-at resources
  (embedded "Procedural_LookAt", resource properties over module_procedual_look_at.prop) were read
  but never applied. Keys (CRC64, matched against the prop's key hashes, now printed by
  meta_check -dump as key:<crc>): "Target Agent", "Target Agent Node" (LookHere), "Target Agent
  Node Offset", "Use Private Node" (true), "Constraints" (30 deg left / right, 35 up, 20 down);
  the host bone "head" under a key whose name is not in the program (0x3d3dfe9d72e94239). Each
  character's "Look-at Target Node Name / Position" places its LookHere 1.5 m up.
  - The original (GetLookAtQuat 0x1f83b8) puts a private node above the head and turns it by the
    target's left / right and up / down angles (clamped); as nothing else animates that node, the
    port turns the head after the skeleton mix by the resource's weight (contribution keys within
    its blocks x the chore's), the angles measured in the head's rest frame under its parent's
    pose (TOMI_LOOKAT_ANIMFRAME=1: the animated head). Of two on one head the higher priority aims
    last. A target hanging from this agent's own bones (the monkey on LeChuck's wrist) is read from
    the pose being made. TOMI_NO_LOOKAT=1: off; TOMI_LOOKAT_LOG=1: what is found and the angles.
  - Checked against the real game (oracle elainehead.txt, lechuckheadrot.txt): Elaine at port 1960
    (real 4449) head forward (0.07, 0.03, -0.29) - real (0.03, 0.04, -0.30), without (0.20, -0.03,
    -0.22): she now shows the back of her head, looking at LeChuck, as the real frame. LeChuck at
    the monkey close-up (port 1776 / real 4120): head x axis (0.28, 0.01, -0.12) - real (0.28, 0.01,
    -0.11); his up / down still ~15 deg lower than the real head's. The monkey close-up stays clear.
  - Also seen there, not done: the real monkey's eyes are green and half closed (fx_cloudedEyes_
    monkeyA?), the port's wide and white; the port's sea in that shot is brighter and more cyan.
  - The static-initialisation trap: key CRCs made at start-up in another file than crc64's table
    came out wrong (the table not built yet) - made on first use instead.
- **Chore playback rewrite, step 1 (the original's "prepare once, evaluate each frame"):** each
  controller gets a ChorePlan, made on first use and again when agents or scenes come or go
  (World::agent_gen): the agents of its keyed-property and blocking tracks, the agents whose node
  a clip may move, the nested chores (each once) with their tracks' agents. Each frame only
  samples, compares and writes: no agent lookups by name, no copies of the keyed values before the
  comparison (held values compared in place, floats without making a MetaValue), the held-key
  search starts at last frame's key, getenv out of the loops. Checked in a clean checkout (the
  working tree had unrelated changes): 9 frames 600-4000 byte-identical before / after.
  PC bench: chores 1.2 -> 0.8 ms (1650), 1.3 -> 0.9 (2130); chore props 0.5 -> 0.1, chore apply
  0.3 -> 0.1.
- **The monkey's clouded eyes (fx_cloudedEyes_monkeyA):** the real close-up (real 4120 / port 1776)
  shows the monkey's eyes green and clouded; the port drew none. Three things were missing:
  - Placement: the eyes agent is attached to MonkeyA, which hangs from LeChuck's wrist bone; the
    renderer applied a bone attachment only for the agent itself, so the eyes stood at the
    monkey's bone-less place below the deck and were culled. Renderer::placed walks every
    attachment up the parents, bones included (drawing, look-at targets, bone_world).
  - "Render Share Skeleton With Agent" = MonkeyA (key names now matched by CRC against the
    program's strings: tmp/opening/crc_names.txt): the mesh is posed with that agent's skeleton,
    where that agent stands.
  - fx_cloudedeyes.d3dmesh has no per-vertex weights: each triangle set follows one bone whole
    (mBonePaletteIndex / mBoneMatrixIndex into mBonePalettes - the two eye bones, children of
    bones 18 and 20 of sk39_monkey). MeshData::Set::rigid_bone; drawn with the bone's move from
    rest to its pose (Renderer::bone_delta); such meshes are not view-culled by their bind bounds.
  - Now green and clouded on the monkey's face; the real lids are lower (the face animation).
    Other frames: 0 - 25 pixels differ (1500, 1650, 1960, 2500).
- **Chore playback rewrite, step 2 (idle and visibility passes):** both looked a key up on every
  agent every frame (347 in the opening). Each agent now keeps its "Walk Animation - Idle" and
  "Runtime: Visible" keys as last found, while the property sets' structure (PropertySet::
  generation) and the agent's set are unchanged - values change in place, so the key stays valid
  (a check against fresh lookups found no stale key in the opening). The idle controller map is
  only searched for agents that ever had one. 9 frames 600-4000 byte-identical before / after in
  a clean checkout. PC bench (600 frames): chores 0.9 -> 0.5 ms (1650), 0.9 -> 0.6 (2130); idles
  0.5 -> 0.2, 0.4 -> 0.3.
  - Frame 2130 has one pixel (max difference 260) that flips with nothing but the program's
    build (seen with two unrelated changes, gone again on rebuild): something reads a value it
    never set, before these changes too - to look into.
- **Vita r15 (chore rewrite steps 1-2 ad83dd9 / 38876b4, plus the look-at e127ffc
  and monkey eyes ffc9911; sha256 d7a0150a...):** chores 11.0 -> 7.3 ms a frame (idles 4.4 -> 2.5,
  chore props 2.5 -> 1.6, chore apply 2.2 -> 1.5), update 19.6 -> 16.7 ms. Drawing grew ~3 ms
  (skinning 5.2 -> 6.3, anim mix 2.4 -> 3.0, GPU sync 0.1 -> 1.4: the look-at and eyes), so game
  time 70-100 s runs at the same 22.2 fps (r14 22.1); 55-110 s 20.0 (r14 20.3) with one 406 ms
  stall in the Caribbean shot.
- **Chore playback rewrite, step 3 (camera tracks / nav cams):** each nav cam searched its track
  every frame (100-300 steps then finer ones), testing each step with box_visible on a stand-in
  camera: eight copies of one point, the frustum tangents again each time; and it found its track
  by chore name with the names lower-cased every frame. Now the frustum tangents are worked out
  once per search and the already-transformed point is tested directly (point_in_frustum, the same
  arithmetic), and each nav cam keeps its track until its chore name changes. Frames 1500-5200
  identical (one run at 2600 differed by 4 pixels, max 25, but the same binary differs between
  its own runs there - run to run, likely the posing threads; run one at a time before == after).
  PC bench: navcams 0.1 -> 0.0 ms (2130), 0.2 -> 0.0 (4600, Guybrush on deck); chores 0.6 -> 0.5.
- **Logo cards flashed white** (the logos flashed white for a second, which they
  should not): the real game keeps the cards cream; their lettering pulses green
  (oracle logoglow*.txt). The glow layers ui_titlecard_logoGlow / logotypeGlow are additive copies
  of the cards whose "Render Lighting Groups" (Map<Symbol,Symbol>) put the logo textures into
  group logo_glow (crc64 56b957ccab51ddd7), lit only by light_logos_glow (0.4, 1, 0), whose
  intensity the chore keeps at 0 between pulses. The port dropped lights whose colour came out
  zero, so the glow parts matched no light and took the fixed one - the logo texture added at
  full strength, a white wash for ~50 frames per card (port 565-615, 1090-1135). Zero lights now
  stay (adding nothing): cards cream, green pulses at 655-705 and 955-1050.
- render_shot: TOMI_SCAN_SAVE=<folder> also writes each --scan frame as scan_<frame>.png.
- **Directional lights point towards the light** (the cabin door glowed bright blue on the deck,
  real dark purple): with every light on, the door patch was (67, 107, 158), real (36, 47, 77);
  without light_ShipADirectional (46, 67, 106). The lights' forward axes (TOMI_LIGHT_LIST now
  prints them): light_guybrush_bounce (0, -1, 0), light_default_key (0.53, 0.85, 0.06),
  light_ShipADirectional (0.10, 0.45, -0.89) - a bounce light from the floor and key lights from
  above only make sense as directions *towards* the light. The port used the opposite (light
  travelling along forward). Now forward = towards the light (PC and iPad paths); TOMI_DIR_FLIP=1:
  the old sign. Mean error against the real frames (camera-matched): deck 1650 / 3749 34.8 -> 32.5,
  Elaine 1960 / 4449 16.7 -> 10.7, Caribbean 1500 / 3600 7.8 -> 7.7; door (46, 77, 127). Not checked
  on the iPad data. TOMI_SKIP_LIGHTS=a,b leaves lights out (tests).
- **The monkey close-up's sea** (port brighter / greener): the waves (obj_oceanWaves, a skinned wave
  mesh) are lit by light_ocean_amb (0.01, 0.38, 0.50 - the real draw's ps c4 has the same) and the
  lightning point light, which is starting a flash right at that frame (port 1776: intensity 0.25,
  1785: 1.83); without it the port's sea is far darker than the real. Timing-sensitive, left.
  Oracle: oceanwaves.txt, oceanwavestrace.txt, lightning.txt.
- **LeChuck's look at the monkey, up / down:** still ~15 deg lower than the real head (port head
  forward (0.11, -0.12, 0.25), real (0.11, -0.04, 0.28); left / right exact). Measuring in the head's
  parent frame instead of its rest frame changes nothing (its rest rotation is ~identity); the
  port's target (the monkey's LookHere 1.5 m up plus the resource's offset (0.4, -1.25, 0), in the
  monkey's frame on LeChuck's wrist) comes out ~0.17 m lower than the real game's must be. Next:
  the real monkey's orientation there (probe agents on its root) to see where its LookHere is.
- **Vita r16 (camera tracks af89f62; the build also had an uncommitted renderer
  change; sha256 691b31c5...):** navcams 2.6 -> 0.8 ms, chores 7.3 -> 5.3. Game time 70-100 s:
  update r14 17.4 -> r15 14.0 -> r16 12.1 ms (the chore rewrite: -5.3 ms), but drawing grew
  28.9 -> 31.8 -> 34.3 ms with the other work (look-at, monkey eyes, renderer), so
  22.1 fps in all three. The 53-54 s draw stall (406 + 1406 ms) is still there.
- **Vita r15 stall / cost after the eyes and look-ats** (reported from the Vita run: draw 406 then
  1448 ms at game time 53-54 s, skinning +1.1, anim mix +0.6, GPU sync +1.3 ms in 70-100 s):
  - The rigid-part meshes (the monkey's eyes) were never view-culled, so the monkey and LeChuck
    were posed and the eyes drawn in every shot - the first of them the far Caribbean shot, where
    LeChuck's animations then loaded. Now culled by a sphere of at least 2.5 m round their agent.
  - A chore's look-ats were read at a character's first draw (the opening chore: 11 ms on the PC,
    far more on the Vita's card); now with the chore's animations, when its controller first
    shows (New Game's load).
  - PC bench (port 1460-1560 / 2000-2100): draw scenes 4.2 / 3.4 ms with the eyes and look-ats,
    4.1 / 3.5 without - no cost left. Not re-measured on the Vita.
- **The deck's load stall (Vita r15 / r16: draw 406 + 1406 ms at game time 54 s, the cut to the
  deck: draws 45 -> 272, nearly all in "draw collect" - the deck's meshes and textures loading at
  first sight).** r13 / r14 had none: their first frame after New Game drew 343 items (the whole
  ship), loading everything inside the load; since r15 that frame shows only the first shot's 37.
  Renderer::preload_scene now loads every visible agent's meshes and textures at a scene's first
  draw (the opening: 69 meshes in 183 ms on the PC, within New Game's load). TOMI_NO_PRELOAD=1:
  off. Pictures unchanged (frame 1650: 0 pixels). Not measured on the Vita.
- **White rain as the camera rises after the logos** (the rain was very white and then returned
  to normal rain): the same cause. During the rise (port 1290-1320) the rain spheres
  were lit by the fixed light because their group's light was at zero and dropped; thick white
  streaks (brightness 38 -> 58). With zero lights kept: no streaks there (real 2900-3140, oracle
  rainrise.txt, shows none either), the rain as before from ~1350; frames 1500 identical, 1650
  within 1 %.
- **Vita r17 (HEAD b648562: eyes culled again 0591911, scene preload 11aa618; sha256
  dcd16233...):** the 53-54 s stall is gone; the New Game load's longest frame grew 3.2 -> 8.5 s
  (the deck's meshes and textures load there now). Game time 70-100 s: 22.6 fps (r16 22.1), update
  12.1 ms, draw 33.5 (r16 34.3, r14 28.9); skinning 6.0 -> 5.4, anim mix 2.8 -> 2.3. "GPU sync"
  stays at 3.1 ms (r14 0.1): the graphics chip is now the limit for part of each frame.
- **Preload spread over frames** (Vita r17: the deck stall gone, but New Game's longest load frame
  3.2 -> 8.5 s with the whole-scene preload): now a budget a frame (TOMI_PRELOAD_MS, default 10 ms)
  from the scene's first draw; on the PC the opening scene's 73 meshes are done ~15 frames in
  (149 ms in all); on the Vita ~5 s of work spread over the ~30 s before the deck's first shot.
- **"GPU sync" 0.1 -> 3.1 ms since r15 is the processor waiting, not new GPU work:** over game time
  70-100 s every run has the same frame time (r14 45.3 ms, r15 44.9, r16 45.2, r17 44.2 - 22 fps),
  so the GPU has taken ~45 ms a frame all along; r14's processor needed as much (update 17.4 + draw
  28.9), r17's needs less (update 12.1 after the chore rewrite) and waits ~3 ms for the GPU before
  drawing. More frames now need less GPU work, not less CPU.
- **Mix ranking revised (hold monkeys' hands, LeChuck's head turn):** a later check found MonkeyB
  raising his left hand out of the grate at port 1650 under the per-controller tree; the real game
  keeps it down (oracle monkeybhand.txt: MonkeyB's wrist_L at y -0.81 .. -1.08 over 3700-3850; the
  tree -0.30, the old blend -0.71 .. -0.88). There MonkeyC's idle grabair (priority 5) wins over the
  opening's wave (1): chores are not stacked whole. (The LeChuck priority-3 / 100 test was weak:
  ControllerFind returns one of several instances of that idle.) Now one level, as the original's
  mixer: every layer a value ranked by its controller's base (style idles -10000, dialog
  background chores -20000, else 0) plus its resource priorities summed down the nesting
  (sk14_idle_holdmonkey 1 + 1 = 2 over the walk idle's 0, under the head gestures' 40);
  TOMI_MIX_TREE=1 keeps the tree. Results: MonkeyB's wrist (-8.64, -0.80, -0.19) at 1650 (real
  ~(-8.61, -0.85, -0.10)); LeChuck's head at the close-up (-7.24, 2.35, -7.08) and now turned as
  the real one (x axis (0.28, 0.01, -0.12), real (0.28, 0.01, -0.11)) - no look-at needed; wedge
  still at 1760-1766, gone from ~1767; he faces Elaine at 50 / 73 s; other frames within 0.3 % of
  the old blend in the same build.
- **Animation layer building (the chore rewrite's next step):** the renderer rebuilt its index
  of which controllers animate which agent (a map of strings, plus a stand-in controller per
  idle chore animating other agents) for every drawn scene every frame. It now keeps the index
  while a fingerprint of its inputs is the same (the world's agent generation, every agent's
  idle chore, every playing controller and its chore / agent) and only moves the idle stand-ins'
  clocks; TOMI_CTL_EVERY_FRAME=1: as before. 10 frames 600-5200 identical except the known
  build-dependent pixel (473, 502) at 2130. PC bench: draw items 0.7 -> 0.6 ms (2130).
  Note (from a look at r14-r17 of the opening): over game time 70-100 s the GPU needs ~45 ms
  a frame in every run; since the chore rewrite the CPU is faster than that and waits ~3 ms
  ("GPU sync"), so further CPU savings do not raise the opening's fps until the GPU's work drops.
- **What the Vita's graphics chip costs (gpu-time.txt, e9e13b4; runs gt_*, game time 70-100 s):**
  waiting for the chip right after each hand-over ("GPU frame"): baseline 13.9 ms; without the
  rain 10.4 (-3.5), the sky domes 13.0 (-0.9), the mist 13.4 (-0.5), the ocean 13.8 (-0.1), the
  vignette 14.0 (0). So the chip needs ~14 ms a frame, not ~45: the opening's ~45 ms frame is the
  processor's (update ~12 + drawing ~31-33 ms). The 3 ms "GPU sync" is the wait placed before the
  drawing (the stale-tile fix, cd41ffc): the chip starts a frame at its hand-over, the next update
  takes ~12 ms < 14, so the drawing waits the rest - which is why the chore rewrite's faster
  update (17.4 -> 12.1 ms) gave no fps: it turned into waiting. Drawing-side processor savings
  count in full; update savings only while the update is longer than the chip's ~14 ms. Cheaper
  rain would shorten the wait (-3.5 ms of chip time).
- **Correction to the "GPU sync" note above:** measured with gpu-time.txt (glFinish after each
  present), the GPU needs ~13.9 ms a frame over game time 70-100 s, not ~45. The ~45 ms frame is
  the processor's (update ~12 + drawing ~31-33 ms); the ~3 ms "GPU sync" is the pre-draw wait
  because the next update (~12 ms) is shorter than the GPU's ~14 ms. So drawing-side CPU savings
  count in full; the earlier "only less GPU work helps" was wrong.
- **Draw preparation and sending, per-draw cuts:** one look-up of the chores' texture table per
  draw (it was two: swap and transform, a map keyed by name), TOMI_SKIP_LM read once (getenv on
  every draw), the prepared draws sorted as pointers (an Inst is ~110 bytes), the skinning switch
  sent only when it changes. 10 frames 600-4600 identical. PC: draw collect 0.3 -> 0.2 ms (4600);
  on the Vita the step is ~6 ms (20-30x the PC's), to be measured there.
- **Lights:** set_lights walked all of the scene's lights for every light set: now a per-frame
  index from lighting group to its lights (b6a2d1e). And gather_lights (newly timed: 0.5 ms a frame
  on the PC, more than the whole draw preparation) checked every agent for module_light.prop each
  frame - has_parent with a name turned into a heap string per agent - and looked up ten keys per
  light by name; now each scene's light agents and their keys are kept while agents and the
  property sets' structure are unchanged, the values read each frame
  (TOMI_LIGHT_KEYS_EVERY_FRAME=1: as before). 10 frames identical (bar the known pixel at 2130).
  PC: gather lights 0.5 -> 0.1 ms; draw scenes 1.9 -> 1.4 (2130), 1.9 -> 1.6 (4600).
- **Vita r18 (drawing cuts cec151b, b6a2d1e, bbf0720; sha256 b7d664a7...):** game time 70-100 s
  **26.0 fps** (r17 22.6), 55-110 s 23.2 (r17 20.4); drawing 33.5 -> 27.8 ms (draw scenes 30.7 ->
  24.5: draw items 14.4 -> 12.0, draw collect 6.0 -> 4.5, lights 2.5 -> 1.7; gather lights, newly
  timed, 1.5 ms left), update 11.9. The stalls left are the New Game load at 21-22 s (the scene
  preload now spread over frames there).
- **Toward 30 fps, small drawing cuts:** "Render Share Skeleton With Agent" now through the
  per-agent key cache (akey; it was a lookup by name for every agent with meshes, every frame), and
  each light's group CRCs kept until its group names change. Frames identical (1650, 1770, 4600,
  and the earlier 10-frame run with these in it).
  - Tried and dropped: posing the parents of bone-attached agents (and share-skeleton targets) on
    the helper threads before the list is made. PC, same build with / without (TOMI_NO_PREPOSE):
    draw scenes 1.8 -> 2.0 ms (1650), 1.9 -> 1.9 (4600) - only a few parents, the hand-over and the
    wait cost more than mixing them here, and the other poses then could not run alongside them.
- **Where the Vita's draw list goes (run r19, fine-timers.txt, 5d4cdf5):** list 13.5 ms = placement
  5.2 (!), skinning 4.2, pose jobs 2.0, parts 1.8, agent setup 0.6. Placement is mostly Elaine:
  her rope hangs on her root bone, so her pose (13 layers - idles, face, blinks, eyes, phonemes,
  hair - on 101 bones) is mixed on the main core while the list is made (PC: ~1 ms of 0.3-0.4 ms
  placement per frame... measured per call: Elaine ~1.0 ms, LeChuck ~0.23 ms). ~40 ship parts
  hang on bones of the (unskinned) ships' skeletons too: each asked again the long way.
  - Per draw now: each agent's placement and skeleton, and each parent's pose (or none), worked
    out once (placed_memo_, skel_memo_, parent_pose_memo_; TOMI_NO_PLACED_MEMO=1: as before).
  - The mixer took each layer's pose through the agent's frame for every bone and back
    (pose() then bone_local) - now pose_local gives the tracked bones' parent-relative transforms
    straight from the keys (TOMI_POSE_ROUNDTRIP=1: the old way). Same up to rounding: 0 - 551
    pixels differ per frame (frames 600-4600), nearly all by 1-2 levels, a few edge pixels more;
    the check points (MonkeyB wrist_L at 1650, LeChuck head at 1776) unchanged.
  - With the old posing the memos alone give frames identical to before (bar the known pixel).
    PC: skinning 0.3 -> 0.2 ms. To be measured on the Vita.
  - Lesson: a temporary debug line removed by its marker (sed '/TEMP/d') took a real call with it
    (the finish of a pending pose) - the bone check points caught it before any commit. Debug code
    goes on lines of its own.
- **Vita r20 / r20f (posing ebe88e1; sha256 28dd03eb...):** 70-100 s 26.2 fps (r18 26.0), with
  timers 26.4 (r19 25.0); draw list 13.5 -> 11.4 ms: placement 5.2 -> 4.4, skinning 4.2 -> 3.5,
  anim mix 1.9 -> 1.5, pose jobs 2.0 -> 1.5. Placement is still Elaine's pose mixed on the main core
  (her rope hangs on her root bone).
- **Bone-attached agents in a second pass:** agents hanging on a bone of a skinned agent (Elaine's
  rope on her root) or sharing another's skeleton (the monkey's clouded eyes) are now taken after
  the first pass's poses are mixed on the helper threads, so Elaine's pose is no longer mixed on
  the main core in the middle of the list (TOMI_NO_LATE_ATTACHED=1: one pass). Bone check points
  unchanged; frames 600-4600 identical (bar the known pixel). PC: placement 0.3 -> 0.2 ms, pose jobs
  0.1 -> 0.2 (the same work, moved); the gain is for the Vita.
- **The "DXT5 upload ... GL error 0x500" warnings** in every Vita log since r12 (20 shown, the
  rest silenced): GL_TEXTURE_MAX_LEVEL, enabled on the Vita by a55067c, is unknown to vitaGL
  (GL_INVALID_ENUM, left for the next glGetError, the upload's). Harmless (vitaGL ignored it and
  takes the mip count from the levels uploaded, which stop at 4 x 4) but misleading; the setting is
  PC-only again.
  - **Vita r21 / r21f (1c148c5, sha256 736aa737...): slower** - 70-100 s 25.4 fps (r20 26.2), with
    timers 24.2 (r20f 26.4); draw list 11.4 -> 14.7 ms: placement 4.4 -> 1.9 as meant, but pose jobs
    1.5 -> 3.1 and the rest of the list up (two passes over 347 agents with the late test on each,
    and the first pass's jobs no longer overlapping the list). The second pass is taken out again;
    the GL_TEXTURE_MAX_LEVEL fix stays (r21: 0 "GL error" warnings, r20: 20).
- **The Wii version as a reference (a Chapter 1 WiiWare copy, disc/wii-eu; unpacked
  only into tmp/wii, nothing in git):** the data is three ttarch archives of version 7 (the PC's
  are 8) inside a U8 container (0000000a.app). TTArchive now reads version 7 too (no flag byte
  before the table size; table and blocks zlib-wrapped). Its files are "ERTM" meta files like the
  PC's, but several classes are laid out differently (skeleton entries, strings): neither the
  iPad nor the PC layouts read them (TOMI_WII_PC_LAYOUTS=1 tries the PC's) - not pursued.
  Compared by size over the 9,028 files both versions have: textures 10 % of the PC's (21 vs
  221 MB), meshes 25 % (Elaine 80 vs 260 KB), animations 38 %, chores 73 %, skeletons 73 %. So
  the Wii build shrank what the graphics chip and memory carry - not what limits the Vita (the
  processor's per-frame work); its chores are much the same.
  - Mistake: the first U8 unpacker joined the archive's absolute build-machine folder name
    ("c:\telltale\projects\...\Wii_Pack\") onto its output and wrote the 5 files (37 MB) to
    a folder of that name on the system drive. Copied to tmp/wii/app_0000000a/Wii_Pack; the stray
    folder needs deleting by hand (a safety check stops removals there). The unpacker now keeps only the last name part.
- **Part matrices:** most mesh parts have an identity local transform; their model and mvp
  matrices are now the mesh's (vp x model once per mesh) instead of two 4 x 4 products per part
  (TOMI_PART_MATRICES=1: per part). Exact; frames 600-4600 identical (bar the known pixel). PC
  timer too coarse to show it (~540 products a frame less); for the next Vita run.
- **Waiting agents set aside, narrowly:** an agent whose placement needs a pose not ready yet
  (hanging on a bone of a skinned agent whose pose is still queued or not made - Elaine's rope -
  or sharing such a skeleton) is set aside the moment that shows and taken after the first pass's
  poses are mixed; the test runs only on agents with a bone-attached chain or a shared skeleton (the
  whole second pass with a test on every agent was slower, r21). TOMI_NO_LATE_ATTACHED=1: as before.
  Frames 600-4600 identical; bone check points unchanged. PC: placement 0.3 -> 0.2 ms, the total
  unchanged (the work moves to the helper threads); for the Vita to judge.
- **Vita r22 / r22f (identity part matrices b704503, narrow set-aside 4a38a2c; sha256
  1c7fec90...):** 70-100 s **26.9 fps** (r20 26.2), draw 27.7 -> 26.4 ms; with timers 26.5 (r20f
  26.4), 55-110 s 24.4 (23.6). Draw list 11.4 -> 10.9 ms: placement 4.4 -> 1.9, pose jobs 1.5 -> 2.9
  (Elaine's pose now on the helper threads), skinning 3.5 -> 3.2, parts 1.6 -> 1.4. Kept.
## Phase 2 (2026-12-14): the Wii version in detail - what Telltale simplified (and what not)

Question: the Wii ran the game on weaker hardware - can its data show how to cut
the processor's per-frame work on the Vita (posing, animation layers, draws, lights)? Answer, in
short: **no - the Wii build did not simplify any of that.** Same characters, same bones, same
chores and animation layers, same scene, same lights; its savings are in storage formats and
textures. Details, all measured on a Chapter 1 WiiWare copy against the PC data
(tools and dumps in tmp/wii only, nothing of the game in git).

- **Reading the Wii files.** Python reader `tmp/wii/wiimeta.py` (on top of
  tools/formats/metaread.py, the iPad class lists), worked out on the bytes against the same files
  of the PC version. Two general rules: no size blocks around members, and a Symbol is its 8-byte
  hash only. Then older member lists for a few classes: Skeleton::Entry (no constraints), Chore
  (no flags / dependencies, three extra bools - names from main.dol's strings), Animation (no
  additive mask; version 1: every value carries its name and flags; compressed key payloads as
  on the iPad), Scene (no 2D shadow / FX colour members), D3DMesh / TriangleSet (shorter material
  list; index buffer as on the iPad; vertex streams compressed - read up to the first stream's
  header only). Result: all 64 skeletons, 1,895 chores, 4,730 animations, 48 scenes, 694 props
  and 356 meshes read completely and self-consistently (index count = 3 x triangles and vertex
  count = highest index + 1 on every mesh; decoded key times end exactly at each animation's
  end). Not added to the C++ reader (not needed: nothing here is to be run from Wii data).
  Not read: textures (d3dtx; size already compared above), dialogs, sounds.
- **Opening scene (adv_ocean_demo + adv_ocean + adv_commonfx):** the same 360 + 20 + 39 agents,
  every agent's properties identical (the only difference: LeChuckDemon has "Render 3D Alpha" on
  the PC, not on the Wii - the port does not use that setting). The same 70 + 9 + 1 light agents
  with the same values.
- **Skeletons:** identical bone counts, all 64 (Elaine 101, LeChuck demon 113, Guybrush 104,
  monkey 97); 63 identical in every value. No bones were removed.
- **Meshes:** the same parts and bone palettes per model (Elaine 28 parts / 9 palettes, LeChuck
  34 / 10, Guybrush 28 / 10, monkey 19 / 10, pirate ship 62 parts) and about the same vertices
  (all meshes 710,565 PC, 715,847 Wii). The Wii index lists have 15 % fewer triangles, but they
  are the same triangles: the PC lists carry 16-20 % zero-area (degenerate) triangles that the
  Wii build dropped - real triangles LeChuck 6,594 / 6,594, monkey 4,870 / 4,870, Elaine 5,948 /
  6,039 (the PC count is a little low where a part is a strip). So no lower-detail models.
- **Animations:** every bone still covered (Elaine's idle 101 of 101 on both). The Wii stores
  rotation and position as separate channels (the PC one combined transform per bone) and mixes
  them in separate mixers (AnimationMixer<Quaternion> / <Vector3> in main.dol). Total keys over
  all 4,730 animations about the same (PC 2.81 million transform keys; Wii 1.63 million rotation
  + 1.28 million position keys). Some animations are thinner on the Wii (Elaine's tied-up idle:
  PC 34 keyed bones x ~34 keys; Wii 15 keyed rotations with ~5 keys, 14 keyed positions), others
  are not - no general key reduction.
- **Chores:** 1,701 of 1,895 identical in resources, priorities, enabled flags, blocks and
  resource-group weights; the 194 that differ are content revisions (voice lines of other
  lengths, so later block times; a few animations added or removed), not cuts. The opening chore
  (demo_cs_demoopening_e1_25): 316 resources on the Wii, 314 on the PC, same layering. Elaine's,
  LeChuck's, Guybrush's and the monkeys' idle and style chores: identical (all 284 character /
  idle / style chores, except 19 small differences, mostly one extra resource on the PC's
  Guybrush face idles). So the Wii mixes the same 13 layers on Elaine's 101 bones.
- **Effects / module settings:** the PC's extra property keys (fog, 2D shadows, FX levels and
  colour, cartoon outlines, HDR lightmaps, specular multipliers) are defaults of features the
  2011 PC engine added; not Wii cuts. The Wii scripts (plain Lua 5.0 bytecode, 66 files) use the
  same names as the iPad's in the opening's script; nothing in them lowers quality.
- **What could be copied onto the PC data on the Vita, behind switches:**
  1. Drop the degenerate triangles from the PC index lists at load (what the Wii build did):
     16-20 % fewer indices per character draw. Saves only graphics-chip work (vertex fetches),
     which is not the Vita's limit; no processor gain expected - low priority.
  2. Treat a bone's position as constant when its PC keys never change it (the Wii split
     rotation and position, so most bones carry only rotation keys): the port could check at
     load whether a CompressedTransformKeys channel's position bits are all zero and then skip
     evaluating position for it. Saves part of the key evaluation inside "anim mix" (1.5 ms a
     frame on the Vita in r20), so at most a few tenths of a millisecond; to be measured.
  3. Nothing for posing, layers, draw count or lights: the Wii version has the same of each.
     The processor savings have to come from the port itself (fewer layers evaluated when their
     weight is zero, sharing poses, cheaper mixing), not from the Wii's data.
- **Not checked:** the Wii program's own per-frame behaviour (main.dol not disassembled - only
  its strings read: it has the same quality-level / cull / light-distance settings names as the
  other builds), texture sizes per texture, Dolphin (not run).
- **Two exact cuts (PC: draw scenes 2.0 -> 1.7 ms, skinning 0.4 -> 0.2 at 2130):**
  - The mvp and model matrices are sent only when they differ from what the shader program holds
    (a mesh's identity parts share them and are drawn one after another); TOMI_MATRIX_EVERY_DRAW=1:
    every draw.
  - Each skinned mesh's table of skeleton bones per mesh bone is made once per mesh and skeleton
    (Renderer::bone_map) - it was a search of the skeleton for every mesh bone, for every skinned
    mesh, every frame (on the GPU path too, where only the palette fill uses it, which searched again).
  - Frames 600-4600 identical except one pixel at 4000 (max 15 of 255; each build repeats its own
    picture) - the same values reach the GPU, so likely another build-dependent pixel like (473, 502)
    at 2130: something reads a value it never set. To look into with the other one.

## Phase 2 (2026-12-15): the Wii opening run in Dolphin - how fast the Wii itself was

The Wii version was run in Dolphin, installed portably
(dolphin-2609b-x64, portable.txt: settings and Wii storage in its own User folder)
with Chapter 1 installed - title 00010001/57494c50 ("WILP"; 57494550 is Chapter 3).
Started from the command line (`Dolphin.exe -n 0001000157494c50`), New Game, the opening watched
with Dolphin's frame-rate, emulation-speed and statistics overlay (settings restored afterwards).
The Wii save was copied first (tmp/wii/dolphin-save-backup; New Game did not change it).

- **The Wii game runs at 30 fps at most:** menus at 60, the game itself at 29.97 (every second
  TV refresh) - a 30 fps cap, like the Vita target.
- **It does not hold 30 in the opening:** logos, title card, wide ship and deck shots 30 fps;
  LeChuck's close-ups with the monkeys 17.6 - 24 fps (most samples ~19.9, frame times 50-57 ms);
  Elaine's close-up 28.8. Dolphin's emulation speed stayed at 100 % throughout, with this PC able
  to run it 1.7 - 2.6 times faster, so the slowdown is the emulated Wii's, not the PC's.
  (Dolphin times the Wii's processor only approximately; a real Wii may differ somewhat.)
- **Draws per frame on the Wii** (Dolphin's "draw calls"): wide ship shots 300 - 330, LeChuck
  close-ups 200 - 250, Elaine's close-up 139, logos 66. The port draws about 270 in the opening -
  the same order; the Wii did not draw less.
- **For the port:** the Vita's 26.9 fps (r22) is already above what the Wii version managed in
  the same scenes (~20 in LeChuck's shots). The Wii is no example of a faster opening; the 30 fps
  goal is beyond what Telltale reached there. The game printed nothing to Dolphin's log.
- **The iPad version's own frame rate: not measurable here.** The app (Chapter 1 v1.1, iPad
  only, iOS 4.2+, 32-bit armv7) runs only on a real iPad with iOS 10 or older; no Windows
  emulator runs it (touchHLE covers a few early iPhone games only), and no such iPad was available.
  What is known instead: the iPad data in the port draws 66 - 132 things a frame in the
  LeChuck / Elaine scene (the PC data ~280 - 300) - the iPad's simplification is in its data.
- **Vita r23 / r23f (matrices on change, bone table once: b2928b4; sha256 088b80ac...):** 70-100 s
  **28.8 fps** (r22 26.9), 55-110 s 25.9 (23.6); drawing 26.4 -> 24.4 ms. With timers: draw scenes
  23.7 -> 22.0, draw items 10.9 -> 9.9, skinning 3.2 -> 2.5, draw submit 4.1 -> 3.3 ms.
- **Light list storage kept, texture entry per part:** gather_lights made its list again every frame
  (a name string and a group list per light, a list per group in the index); the storage is now
  reused. Each mesh part remembers its texture's entry in the chores' texture table (looked up by name
  per draw before; the table only gains entries, at fixed places, so a pointer is good while its size
  is unchanged; TOMI_TEXXF_EVERY_DRAW=1: as before). Frames identical (bar the known pixel). PC: draw
  collect 0.3 -> 0.2 ms.
- **The PC version's own frame cost, on this PC (2026-12-15):** the original game is capped at
  60 fps, so its frame rate says nothing on a fast PC; instead the oracle DLL now times frames
  (a `timing` line in the background script: per 60 frames the game's work per frame - from one
  Present's return to the next Present, i.e. without the cap's waiting - the time inside Present
  and the draw calls; tests/oracle/d3d9_proxy/proxy.c, off without that line). Run: New Game at
  frame 1200, 10 - 138 s after it (frames 1800 - 9480, 60 fps; log
  tmp/oracle/tomi_oracle_20261215_192912.log; Ryzen 9 5900HX):
  - work per frame **6.0 ms on average** (3 - 9 ms: the first 30 s - logos, sea and sky - about 3, the ship and the characters
    5 - 9), a few loading frames of 100 - 500 ms; Present 0.3 ms;
  - **550 draw calls a frame on average, up to ~990** (it draws in several passes: depth, glow,
    depth of field, per-light passes) - two to four times the port's ~270 and the Wii's 200 - 330.
  - The port on the same PC, same data and stretch (render_shot --pc ... -x "300:Game_New()"
    --bench 600 -f 4440, 30 fps steps): update 1.1 ms + draw scenes 1.3 ms = **~2.4 ms of
    processor time a frame**. So the port already does the PC game's work with less than half the
    processor time and half the draws (the original's time includes its Direct3D driver calls
    and the oracle's own logging; both run the same scripts and data).
  - Taken together: the PC original leaves most of the work to a strong graphics card (many
    passes), the Wii version (~20 fps in LeChuck's shots) and the iPad data cut passes or draws;
    none of them shows a cheaper way to pose or mix the characters than the port has.
- **Vita r24 / r24f (17bc176; sha256 34cd3340...):** 70-100 s **29.2 fps** (r23 28.8), 55-110 s
  26.4 (25.9); drawing 24.4 -> 23.7 ms. With timers: draw scenes 22.0 -> 20.8, draw collect 4.9 ->
  4.4, gather lights 1.5 -> 0.9 ms.
  - **Vita r25 / r25f (31d8109, sha256 fc7859e7...): slower** - 70-100 s 28.3 fps (r24 29.2),
    lights 1.7 -> 2.1 ms: the ship rocks, so nearly every part's place changes every frame and the
    kept sets almost never match; only the fingerprint and the table's upkeep remained. Reverted.
- **Vita r26f (b44832e, timers inside the draw preparation):** draw collect 5.2 ms = textures 1.9,
  state 0.4, lights+key 2.3 (light sets 1.8); draw submit 3.6 = draw calls 2.4 + the rest 1.2. Each
  timer reading costs ~1 us on the Vita (the step's total rose 0.8 ms with them).
- **Draw preparation's storage kept; light sets trimmed:** set_lights' point-light list and
  set_lights_pc's list are kept between calls; with the PC data the soft term (thrown away by
  set_lights_pc) is no longer worked out; a group's ambient sum and strongest directional light are
  worked out once per drawn scene (TOMI_LIGHT_BASE_EVERY_CALL=1: per call). The draw records, light
  blocks and the light-key table keep their storage (the key table was a std::map with a new node
  per key every frame; now a flat hash table); the per-frame agent -> texture-override table is gone
  (akey keeps it). 10 frames identical (bar the known pixel), wrist check point unchanged.
- **Vita r27 / r27f (cb85925; sha256 bf675360...):** 70-100 s **29.7 fps** (r24 29.2), 55-110 s
  26.9 (26.4); drawing 23.7 -> 23.0 ms. With timers: light sets 1.8 -> 0.8, lights+key 2.3 -> 1.4,
  draw collect 5.2 -> 4.3 ms; textures still 2.0 (timer readings included).
- **Textures picked as the list's item is made:** "dc textures" (r27f 2.0 ms) was ~10 us a draw in
  the heavy shots and ~4 in the light ones; not the slow path (407 visits in 2400 frames) nor the
  property lookups (their generation never changes in the opening): most likely cache misses - the
  preparation is the first to touch each draw's part, mesh and agent again. The pick (overrides,
  chore swap, the texture-table entry) is now made where the item is made and kept in it
  (TOMI_TEX_AT_COLLECT=1: in the preparation, as before). 10 frames identical (bar the known pixel).
- **Vita r28 / r28f (e609df8; sha256 12763cd6...):** 70-100 s 29.9 fps (r27 29.7), 55-110 s 26.7
  (26.9): no real change. The texture pick's time moved with it: dc textures 2.0 -> 0.2, dl parts
  1.3 -> 3.1 ms. On the PC the pick takes the quick way nearly always (texture-table lookups: 528 in
  ~250k picks; slow path 407 visits in 2400 frames), so its few reads are the cost: the agent's
  override containers, the agent-keys table node and the part's three cache arrays (set_xf,
  set_tex, set_tex_done) - each a separate, cold block of memory on the Vita.
- **One pick record per part, the agent's part once per mesh:** GpuMesh's set_tex, set_tex_done and
  set_xf (three blocks) are one vector of SetPick; the agent's override lists and its "Render
  Texture Overrides" key are read once per mesh in the list, not per part. 10 frames identical.
- **Vita r29 / r29f (74e00d3; sha256 6e3e39f0...):** 70-100 s 29.7 fps, 55-110 s 27.2 (r28 29.9 /
  26.7): no change; dl parts still 3.0 ms. Memory layout is not it either - next: count on the Vita
  which way each pick goes.
- **Counted, not guessed:** fine-timers.txt now logs the texture picks every 60 drawn scenes (picks,
  slow ones, texture-table lookups, agent-key rebuilds). The earlier "407 slow visits" count was
  wrong: render_shot without --bench/--scan draws only its last frame. In timing runs ~3 picks per
  scene take the overridden way (the ship's "Render Texture Overrides": masts, windows, pillars) -
  names copied and lowercased, compared item by item, textures looked up by name, every frame.
- **The overridden pick remembered:** per part, for its agent and a fingerprint of every name it
  reads (the swap, the agent's lists, the override key's items), when the agent's lists are empty
  (TOMI_TEX_SLOW_EVERY_DRAW=1: as before). 10 frames identical; a scan of every 30th frame with a
  check computing both ways on each reuse found no mismatch.
- **render_shot --scan is not repeatable:** the same build run twice differs in 16 of 154 frames
  (LeChuck's lip-synced face near 4170-4590, single pixels elsewhere) - compare scans only with a
  same-run check, not two runs.
- **Vita r30 / r30f (5ad52e4; sha256 b76b0969...):** 70-100 s **30.0 fps** (r29 29.7), 55-110 s
  26.9 (27.2); drawing 23.2 -> 22.9 ms; with timers dl parts 3.0 -> 2.4, draw items 12.1 -> 11.5.
- **The heavy stretch (r30f, 56-67 s vs 70-100 s):** 20.0 vs 28.5 fps; update 18.9 vs 12.0, draw
  34.1 vs 24.2 ms; 314 vs 227 draws, 12 vs 7 skinned. "sound" 5.3 vs 1.3 ms a frame (4-8 steady
  there); "dl parts" 9.4 vs 2.4, but that is one 78 ms frame at 62 s (textures loaded at a camera
  cut) - otherwise 2-4.
- **Sound mixed outside the lock:** SoundSystem::render held the sound lock for the whole block,
  Vorbis decoding included, while the game's per-frame update (Sound::UpdateSounds) takes it several
  times - the game waited for the mix. Now the mixer copies the game's settings under the lock,
  decodes and mixes without it, gives the seconds played back under it; a drift seek is a request
  the mixer carries out; channels are shared_ptr (one can go while being mixed). TOMI_SOUND_MIX_LOCKED=1:
  as before. script_run -a over 4000 frames (133 s): the recording byte-identical.
- **Vita r31 / r31f (6e7bca9; sha256 abdf1858...):** 70-100 s **30.3 fps** (r30 30.0), 56-67 s
  21.8 (19.6), 55-110 s **27.9** (26.9); update in 56-67 s 27.2 -> 14.9 ms. With timers "sound"
  56-67 s 5.3 -> 0.9 ms. The audio check logs the same peaks (sound plays).
- **Preload: override and bump textures too.** The 78 ms frame at the cut to
  cam_cutscene_shipPirateA (Vita game time ~62 s): obj_shipPirateB is the first ship's model with
  "deck B" textures through its "Render Texture Overrides" - nine textures (env_piratedeckbwindows,
  obj_piratedeckbstairs, the sails...) loaded in one frame at its first shot; preload_scene loaded
  only the parts' own diffuse and lightmap. It now loads bump maps and every override target (the
  agent's lists and the key's values) too. 10 frames identical; a load log over 4600 frames shows
  only fx_voodooswirl (frame 3213) and fx_watersplash (4026) still loaded at first use.
- **Vita r32 / r32f (0dbc404; sha256 6b744c8b...):** the cut's load is gone - the largest "dl
  parts" second in 56-67 s 71.4 -> 4.3 ms (preload: 613 texture uses instead of 523, 7.4 s spread
  over the frames before the deck's first shot). 70-100 s **30.6 fps**, 56-67 s 22.5 (21.8), 55-110 s
  **28.2** (27.9). Second 63 still ~15 fps: the new shot itself (361 draws, 12 skinned, 94k
  triangles against ~265 / 11 / 70k before it).
- **Vita r33n (0dbc404 with no-sync.txt: no glFinish before drawing):** 70-100 s 34.3 fps (r32 30.6),
  56-67 s 29.0 (22.5), 55-110 s 32.5 (28.2) - but the stale tiles are back (screenshot 8: the top
  third an earlier LeChuck shot, the rest Elaine's). The wait cannot simply go. It sits before all
  the drawing, of which most is processor work (lists, posing, preparing); only the submit hands
  commands to the GPU. But the first scene clears at its start and skin() uploads vertices in the
  middle of the list, so moving the wait later means first splitting the drawing into a prepare
  pass (all scenes) and a submit pass.
  - **Vita r34 / r34f (769fb93; sha256 499a4e36...): fast but wrong - reverted.** 70-100 s 34.2 fps,
    56-67 s 29.1, 55-110 s 33.1 (as r33n's no-wait run), "GPU sync" 3.2 -> 0.0 ms. But the
    pictures differ from r32 on the Vita only (the PC's are identical): the Telltale card dark (its
    paper texture missing, only the green logo), white dots over the sky where the clouds were, the
    water in front of the deck wrong, and screenshot 9 still has a band of the previous shot at the
    bottom. So the stale tiles are not (only) GPU commands overlapping the last frame's, and doing the
    frame's GPU setup after the lists (texture and mesh uploads, CPU-skinned buffers now come before
    the clear and the shader values) changes something in vitaGL. Not understood yet; reverted to
    the wait before all drawing.
- **Test build for the r34 pictures (switches, the default as r32):** the split comes back behind
  data-folder switches - late-order.txt (the drawing's GPU work after its lists, the wait still
  before all drawing), late-sync.txt (both moved, as r34), upload-wait.txt (the wait run before any
  texture or mesh upload: on the Vita uploads are GPU transfers - gfx_gl's sceGxmTransferFinish
  notes - and in r34 the preload's uploads came while the GPU still drew the last frame; the card's
  and the clouds' textures are exactly the preloaded ones). PC: default and late order identical
  (frame 4600's face pixels fall in two groups across earlier runs anyway).
- **Vita r35a / r35b (ca8e5f9; sha256 1b78e7eb...), the switches:**
  - r35a late-order.txt (the split order, the wait still first): 70-100 s 30.2, 55-110 s 28.0 fps;
    textures right; 2 of 10 screenshots split horizontally between two shots (s04, s06).
  - r35b late-sync.txt + upload-wait.txt (the split, the late wait, but the wait first whenever a
    texture or mesh is about to load): 70-100 s 33.6, 56-67 s 28.2, 55-110 s 32.0 fps; textures
    right (the card, the clouds); 2 of 10 split (s07, s09).
  - So: r34's wrong textures = uploads (GPU transfers on the Vita) while the GPU still drew the last
    frame; waiting before them fixes it and costs little (steady frames load nothing). The split
    pictures are not caused by the late wait (r35a has them with the wait first) and grow with the
    frame rate; they may be the screenshot itself - ssh-vita's `screenshot` (no source at hand) likely copies the shown buffer while the game draws into the buffers in
    turn. The old "stale tiles" (2026-12-12) were also only ever seen in screenshots. To settle it:
    watch the screen during a r35b-style run.
- **Watched on the screen (r36w, the r35b switches, no screenshots): no split** in the whole opening
  (watched by eye; 70-100 s 34.1, 55-110 s 31.6 fps). The split pictures - and so most likely the
  2026-12-12 "stale tiles" too - were ssh-vita's screenshots, which copy a buffer the game is drawing
  into meanwhile; the faster the game, the more often. Screenshots of a fast-running game are not
  proof of a drawing fault: check by eye.
- **The split is now the default:** the drawing's GPU work after its lists, the wait for the last
  frame's GPU work at the first scene's GPU work or before any texture / mesh upload (late-order,
  late-sync and upload-wait no longer needed). early-sync.txt (TOMI_EARLY_ORDER): everything as
  before. PC frames identical.
- **Vita r37 (3662b01, the new default, no switch files; sha256 41edb430...):** 70-100 s **33.5 fps**,
  56-67 s 28.8, 55-110 s **31.9** (r32 30.6 / 22.5 / 28.2); textures right in all 10 screenshots
  (the card, the clouds, the ship), no GL errors in the log.
- **Notes from play on the Vita (2026-12-15): loading screen, missing subtitles, "monkey" said twice.**
  - **Subtitle pages:** the subtitle box shows "Text Max Lines To Display" lines; the port drew the
    first page only, so LeChuck's long lines lost their ends ("will! Arrrr! Impressed yet?", "torn
    apart by a school of my ravenous piranha poodles..."). The original (iPad RenderObject_Text:
    ComputePages 0x232914, ComputeCurPage 0x232cd4, GetPercentToDisplay 0x231a94) makes pages of
    that many lines and shows the last whose first character / the text's length is not past the
    bound subtitle's time / (its length - 0.75 s). Ported: SubtitleSystem::display_progress,
    Renderer::text_progress. PC: frames 1950 and 2600 now show the second pages; the rest identical
    (4600's face pixels as before).
  - **Loading screen:** the original's _system.lua - System_Loading cycles ui_loading_1..3 (a skull in
    a dashed ring, turned a little in each) through RenderFullscreenTexture, and
    ResourceSetLoadingCall("System_Loading()") has the engine run it while resources load (cleared at
    the end of _system). Ported: ResourceSetLoadingCall keeps the code and runs it at resource
    loads (at most every 0.1 s, on a Lua thread of its own), RenderFullscreenTexture draws through
    src/app/loading_screen.cpp (the plain 2D path: no scene shaders needed). The game also shows it
    from the window's first moment and turns it between the renderer's shader compiles (the Vita:
    ~5 s) and before reading the exe's key (~2 s) - the Vita was black ~11 s before.
  - **"Monkey" twice:** likely the voice's drift seek (Parameterize: > 0.65 s from the game's
    position): frames over 1/15 s lose time (dt is capped) around the line's start. Logged now:
    "sound drift: ... jumped" and "long frame: N ms" - to confirm on the Vita first.
  - **Vita r38 (0f11f91; sha256 eecceb26...): the loading screen shows (start-up screenshot 2:
    the skull in its ring, from 2.45 s), but the game crashed as the scripts began loading** (the
    log ends at "scripts decrypted", 10.8 s; dumps in ux0:data, no reader set up). The new thing
    there: the loading call's Lua (System_Loading) run on its own Lua thread from inside a resource
    load, drawing and presenting from deep in the scripts' loading. Now: while the call is set the
    engine turns the ring itself at the loads (the same three pictures; loading_call_tick kept for
    tests, not used), only on the main thread, and the Vita's main stack is 1 MB
    (sceUserMainThreadStackSize; newlib's default 256 KB).
- **Vita r39 (3e3927e; sha256 f3b67904...): no crash.** The loading screen showed at start-up
  (2.4-5.4 s); subtitle second pages shown (LeChuck's "will! Arrrr! Impressed yet?", "torn apart by a
  school of my ravenous piranha poodles..."); 70-100 s 33.4, 55-110 s 32.6 fps.
  - **"Monkey" twice, found:** at the cut to cam_cutscene_shipPirateA, where LeChuck's 14.4 s line
    starts, three frames of 303, 411 and 267 ms; dt capped at 1/15 s lost ~0.8 s, and Parameterize
    jumped every sound back - "118430208.vox played 3.72 s, the game's 2.99 s: jumped" (music and
    ambience too). The cap is now 0.5 s. (The long frames themselves - likely the voice's decode on
    the main thread - remain to cut.)
  - **The loading screen should come after "ready to start a new game", not at start-up.** After New
    Game the Vita spends ~13 s in frames of 0.7-4.9 s (31-43 s in r39). Now: no picture at start-up;
    once the game has run (30 smooth frames), the scripts' loading call (set again at New Game)
    turns loading mode on - the ring turns at the loads and the game's frames are not shown - until
    a second of frames under 70 ms. PC: on at New Game, off ~1 s later.
  - **The monkey LeChuck holds looked wrong** - handled in the separate pose fix (Fix LeChuck's pose).
- **The held monkey's pose (seen on the Vita: the monkey that is being held by lechuck was not
  right)**: in the monkey close-up (port ~1770-1810, real 4119) MonkeyA threw its head back with
  its mouth open and an arm up; the real monkey faces the camera, arms down. Cause: the one-level
  ranking put MonkeyC's hold idle (adv_demo_monkeysinhold, which animates MonkeyA too: grabair at
  priority 2) level with the opening's nested held pose (sk39_monkeya_sk14_idle_holdmonkey, 1 + 1),
  so the two were averaged. Agents' walk idles now rank just under the chores (base -1): MonkeyA
  -1 + 2 under 2; MonkeyB's grabair -1 + 5 still over the opening's wave (1) - hand down (wrist
  y -0.71 at 1650); LeChuck's gestures still win his neck (head axes as before). The renderer's
  stand-in controllers for idle chores that pose other agents now count as idles (priority
  -1000000). The Vita screenshots also show horizontal tearing (ssh capture of a running frame).
- **Vita r40 (a2bae8d + 4f53ce3; sha256 15393c9f...):** no voice jump for LeChuck's line any more
  (39 drift jumps in the run, none of 118430208.vox); the held monkey right (faces the camera, arms
  down - the separate pose fix); subtitle pages; 70-100 s 34.0, 55-110 s 32.5 fps. The loading
  screen came on at New Game (screenshot l1: the skull) but went off at 43.1 s on the menu's last
  smooth frames, and the opening's first frame then took 5 s in view (48.1 s). Now: the game draws
  as usual under the loading screen (its first draws are the loads), not shown; the screen ends
  once a scene opened since the load began - not ui_, logic, fx_, inventory: the location,
  adv_ocean_demo - is drawn and a second of smooth frames follows. (A draw-count rule hid the
  Telltale card shot on the PC: ~34 draws.) PC: on at New Game, "adv_ocean_demo.scene drawn", off.
- **Vita r41 (0354d5d; sha256 1642d77f...):** the loading screen covers the whole New Game load -
  on 35.2 s, "adv_ocean_demo.scene drawn" 46.3 s (after a 5.3 s first frame), off 55.7 s, every
  long frame of the load behind it; then smooth (70-100 s 33.6, 55-110 s 32.7 fps); no voice jump.
  But the clock ran on under it with the 0.5 s cap: game time 24 -> 33 s, the opening's start
  hidden. Now under the loading screen a frame counts at most 1/30 s (the original's clock stops
  while it loads).
- **The held monkey, rest of the stretch** (seen on the Vita after a2bae8d: the monkey still
  looked wrong): in LeChuck's medium shot ("I wouldn't hold your breath...", port 2370-2460, real
  5120-5240, oracle heldmonkey.txt) the port's MonkeyA hung straight and stiff; the real one
  dangles from his hand, curled, knees bent, arms up to his grip. MonkeyC's hold idle animates
  MonkeyA with its wave (priority 4): at base -1 that ranked 3, over the opening's held pose
  (1 + 1) and level with its nested raise action (2 + 1). The two real-game cases pin the walk
  idles' base to exactly -3 (MonkeyA: b + 4 < 2; MonkeyB: b + 5 > 1). Now: the medium shot as the
  real one, the close-up unchanged, MonkeyB's wrist and LeChuck's head as before; frames
  2640-3180 unchanged but 2700 (Guybrush's arm, 4.8 %) - a shot the real game shows from another
  camera at that line (low angle, Guybrush pointing): not compared, a separate difference.
- **The cabin door's colour** (deck wide shot "Behold, the legendary Thirteenth Monkey", port 1650 =
  real 3750; the port drew the door bright blue, lighter at the top, with a lime knob; the real one
  is violet with an olive knob). Oracle tracedoor.txt / tracedoor2.txt / tracedoor3.txt (draw trace
  of its parts, 289 and 320 triangles):
  - The door (obj_doorShipPirateA/B) is lit by the ShipA group - its "Render Lighting Groups" remap
    is right. The real draw: key (0.9, 0.63, 0.9), night light (0, 0.225, 0.375), fill (0.845,
    0.975, 0) as the three point lights, light_ShipADirectional as the directional light, and the
    ambient (0.1, 0.2, 0.35) = light_ShipAAmbient alone.
  - The port's ambient was (0.25, 0.55, 0.95): it added the group's second ambient light
    (light_ShipANightLightSails) and half of its second directional light
    (light_ShipANightLightDirectional).
  - In the real game: with those two made 3x and 4x brighter, the door still gets neither. With
    light_ShipAAmbient turned off, it gets light_ShipANightLightSails instead. So: ONE ambient
    light, the group's first that is on; one directional light, the group's first; the rest add
    nothing. (light_ShipADirectional's name ends in a space: the try to turn it off missed.)
  - Now so in set_lights_pc (TOMI_LIGHT_SUM_AMBIENT=1: the old sum). Lightmapped parts pick the
    first directional light among those with "Dynamic on LightMap", as before.
  - Result, real / before / after: door panel (54, 64, 84) / (62, 95, 162) / (46, 58, 95); door
    top (40, 48, 101) / (53, 85, 185) / (40, 52, 109); knob (97, 112, 61) / (132, 192, 92) /
    (99, 119, 55). Elaine's shot (port 2130 vs real 4699): top crate (49, 60, 38) / (62, 85, 59) /
    (49, 60, 38), lower crate (38, 56, 38) / (54, 81, 60) / (41, 57, 40).
  - Frames 600 1050 1500 1650 1770 2130 2600 3200 4000 4600, before / after (same build): 1770 and
    2600 identical; 600 / 1050 a faint edge of the logo card's glow (0.4 %, at most 11 of 255);
    1500 131 pixels; the rest only ship props in the ShipA group and the like - the door, the
    gunpowder barrels, the wheel, crates, the plant / figurehead shape by Elaine, things by the
    wheel (1650 7.6 %, 2130 13.7 %, 3200 6.8 %, 4000 1.7 %, 4600 0.6 %). LeChuck, Guybrush, Elaine,
    walls, stairs unchanged.
  - TOMI_LIGHT_LIST now also prints each light's "Dynamic on LightMap" (lm).
  - Proxy note: some saved pixel shaders are cut short (sh_8ed708b2.bin, 140 bytes); the 289
    part's register layout (c0-c2 lights, c3 directional, c4 ambient) is read off the values.
- **Vita r42 (8a51a67: + the held monkey 5010ea9, the door's lighting 8a51a67, the clock under the
  loading screen 8704a60; sha256 ccb5800b...):** loading screen on 34.8 s (New Game), the location
  drawn 45.5 s, off 55.0 s; the opening's Telltale card now seen after it (r41 ran it hidden); the
  held monkey up beside LeChuck's hat (screenshot 4); no voice jump; 70-100 s 34.2, 55-110 s 31.8 fps.
  The door's shot was not among the screenshots. Keep-awake was on after the run (left as found).
- **Goal: 60 fps.** A 60 fps frame is 16.7 ms; the Vita's is ~11 ms update +
  ~19 ms drawing on the processor (one after the other) with the GPU at ~14 ms alongside. Small cuts
  first, then likely the update for the next frame on another core while this one draws.
- **Trigger and style lists kept between frames:** update_triggers sorted every agent of every scene
  into triggers / selectables (has_parent by name, ~800 agents with the menu and inventory scenes
  open) each frame - 0.3 of its 0.4 ms on the PC, ~2 of 2.5 ms on the Vita; Style looked "Style
  Guide" up by name on every agent. Both lists now kept per scene while World::agent_gen,
  PropertySet::generation and each agent's property set stay the same (TOMI_TRIGGERS_EVERY_FRAME=1,
  TOMI_STYLE_EVERY_FRAME=1: as before). 10 frames identical; PC update 1.42 -> 0.98 ms.
- **Footsteps list kept:** the footsteps step looked up "Footsteps - Sound files" on every agent of
  every visible scene each frame (0.2 ms of the PC's ~1 ms update); the agents with that key are now
  kept per scene like the trigger and style lists (TOMI_FOOTSTEPS_EVERY_FRAME=1: as before). The
  opening's recorded sound (script_run -a, 4000 frames) byte-identical.
- **Vita r43 / r43f (493663c; sha256 b3f72150...): 70-100 s 40.3 fps (r42 34.2), 55-110 s 37.1
  (31.8); update 10.8 -> 7.1 ms.** With timers (70-100 s): triggers 2.5 -> 0.8, scripts 2.6 -> 0.9
  (the trigger callbacks' scripts no longer woken?), style off the list. Now: drawing ~18 ms (draw
  items 11.4: pose jobs 3.0, dl parts 2.6, skinning 2.3, placement 1.4; draw collect 2.6, submit
  3.7), update ~7 (chores 5.6: props 1.5, apply 1.3; idles 2.9: apply 1.3; sound 1.0, navcams 0.8).
- **The update beside the drawing (chosen design: a full copy of what the drawing reads).**
  - **Stage 1, the design (docs/frame-snapshot.md):** every read the drawing makes of the game
    and what in the update writes it - agents' property values and the sets' structure (and
    `find`'s memo, written by reading), agents' transforms / parents / cameras / idles / texture
    overrides, scenes and their camera lists, the controllers (the renderer even writes their
    parsed chore), `tex_xforms`, the agent table, walk clocks, lip sync, the subtitle callbacks,
    the shared file caches, the profile counters, the loading screen.
  - **Stage 2, the copy, on one thread:** `WorldMirror` (scene/world_mirror.h) is a second World
    on a second PropCache, synced after each update: property sets marked when written
    (PropertySet::touch) get their values copied in place; when the structure count moved, every
    set's parents and key list are compared; scenes and agents are rebuilt when the lists change
    and their drawn fields copied every frame; controllers matched by id. Everything keeps its
    address (the renderer's caches are keyed by pointers). `DrawCopy` (render/draw_copy.h) adds the
    walk clocks, lip sync, and the subtitle texts the drawing will ask for, answered at the sync.
    Checks (PC): TOMI_SNAP_CHECK=1 compares copy and live game after every sync - 0 differences
    over 1500 frames each frame, and 4 x 130 s of tomi.exe; with the value copy switched off
    (TOMI_SNAP_SKIP_VALUES) it reports every missed set, so it does look. render_shot --snap: the
    10 frames 600 ... 4600 byte-identical to the live drawing; --scan 30 to frame 4800 (160
    frames): two live runs and the copy run all identical. Cost on the PC: "snapshot" ~0.2 ms a frame.
  - **Stage 3, two threads (game_main):** the update runs on a thread of its own (app/update_worker.h;
    the Vita: 1 MB stack, cores 1-2, priority under the posing helpers) while the main thread draws
    the copy. A frame: poll input (main) -> wait for the update -> take the copy -> start the next
    update with this frame's input and time -> draw, present. Input events are applied by the
    update (they call scripts). The loading mode starts at the update's loads, the ring is turned by
    the main thread (at its own loads and while it waits); RenderFullscreenTexture from the update is
    shown by the main thread. Shared: ResourceSystem::load reads one file at a time; clips,
    skeletons, chore animations, look-ats and fonts share one lock; profile timers per thread
    (reported at the sync point). Found on the way: chore_layers' nesting depth was a plain static
    and a chore entry's clip was filled in by whichever thread came first - now per thread / under
    the lock. The first overlapped PC run crashed once at ~90 s game time (before those two fixes;
    not reproduced since: 4 x 130 s with the check, 3 x 210 s through the autosave). Switches:
    serial.txt (or TOMI_SERIAL) the old way (live game, one thread), snap-serial.txt the copy on one
    thread, snap-check.txt the check. tomi.exe now logs a crash's code addresses (PC).
- **The held monkey at Elaine's line** (seen on the Vita r42: in the over-LeChuck's-shoulder shot
  "Not half as much as I'll be when Guybrush guts your diseased carcass..." the monkey he holds is
  stretched up, one arm high over its head, feet dangling; port 2070-2115, real 4589-4649, oracle
  elainemonkey.txt): MonkeyC's hold idle (adv_demo_monkeysinhold, a walk idle, base -3) plays its
  left-hand set on MonkeyA there - appearlefthand 10, idle_monkeyholdlefthand 6, wavelefthand 9,
  hidelefthand 7 - all over the opening's held pose (1 + 1). The real monkey hangs, arms down.
  - Real-game tests: ControllerStop on the hold idle (it stops: playing false, time held) changes
    neither MonkeyB's nor MonkeyC's wrist (holdstopcheck.txt / holdstopcheck0.txt), nor MonkeyB
    with contribution 0 / stopped (holdoffb.txt, holdstopb.txt), nor the held MonkeyA (holdoff.txt);
    ControllerSetPriority on it does nothing either (holdprio_HPL.txt - as the iPad code reads:
    each resource's controller has its own mPriority, PlaybackController::SetParent passes time
    and contribution down, not priority). While the opening animates the monkeys, the idle does not show.
  - So the "MonkeyB's grabair (5) must win" case that pinned -3 was wrong: the opening itself
    raises MonkeyB's left hand (appearlefthand 42.06 s, wavelefthand 42.64-45.94 s), and the real
    wide shot shows that hand out of the grate. The wrist heights compared before do not say
    otherwise: the ship rocks (LeChuck 0.76 - 1.43), so world y between runs is not comparable;
    x / z agree. (TOMI_BONE_LOG's world positions also miss an attachment to a node: MonkeyA
    reads ~1.8 from LeChuck's wrist while the chore holds it 0.48 from it - use oracle probes.)
  - Now walk idles at base -30000, under every chore and the style idles / background chores.
    Elaine's line: the monkey hangs, arms down. Unchanged: frames 600, 1100, 1500, 1720 (close-up),
    1790, 2130, 2400 (medium shot), 3000; 2560 / 2700 ~10 pixels; 1650 / 1680 MonkeyB's left hand
    out of the grate (as the real wide shot); 3400 Guybrush's arm now at his side as the real one
    (oracle idlerule.txt, real 7309); 3900 LeChuck far back, a few pixels. TOMI_IDLE_BASE=n: another
    base (-3 the rule before).
  - Remaining: the real camera cuts to this shot ~2 s earlier on the opening's clock (real
    opening 55.7-56.7 s, port 57.8-59.3 s), so the held pose's loop is elsewhere (real monkey a
    little lower and tilted). Colour: the same as the real one where the pose matches (2072 vs real
    4589) - the greener look was the raised pose in the light, not the lighting.
  - Debug: TOMI_LAYERS prints each layer's rank, nesting priorities and include groups, and each
    group's controller time; TOMI_RES_DUMP=<agent lower case> lists the agent's resources in each
    chore with priorities and blocks.
  - **Stage 4, Vita r44 / r44f (afd908b..a9e445c, built from the commit; sha256 213613b6...):
    no crash; pictures, subtitles and the loading screen right (s02 split: the screenshot).**
    70-100 s 40.7 fps (r43 40.3), with timers 38.7 (r43f 36.0); 55-110 s 34.4 (r43 37.1). The
    main thread barely waits for the update ("update wait" 0.5 ms), but the drawing is slower
    beside it: draw scenes 23.9 vs 17.9 ms (draw items 14.1 vs 9.8, pose jobs 4.2 vs 2.6), the
    copy 1.6 ms - the update now competes with the posing helpers for cores 1-2, and both for
    memory. 55-110 s lost to stalls at LeChuck's line (game time ~64 s): frames of 540, 1276 and
    649 ms, every sound jumped back ("monkey" twice again) - the update parsed the new chores under
    the shared cache lock while the drawing waited for that lock for clips it already had.
  - **The caches' lock only for looking and adding (08abe5f):** each thread remembers its
    lookups (no lock), files are parsed outside the lock. PC: 10 frames from the copy identical to
    the live drawing with the same build (4600: the known face pixels, 121 bytes); 2 x 150 s with
    the check clean.
- **Vita r45 (08abe5f + the pose fix 83b3af5; sha256 7b18821e...): the stalls stayed.** 70-100 s
  36.3 fps, 55-110 s 39.0 (r44 40.7 / 34.4); frames of 0.5 - 1.2 s at 64, 67, 69 and 74 s game
  time, sounds jumped (83 drift jumps, r43 55). In those seconds both threads were slow at once in
  work that loads nothing (gather lights 200 ms, idle apply 216 ms): the one shared property
  structure count - every key the update made at a shot change threw away the drawing's remembered
  lookups and key caches mid-frame, and the copy's sync and lazy loads the update's. (The caches'
  lock was not it.) The second run (fine timers) did not start: another app (NOIR00001) was open
  on the Vita; the runner stopped without touching it.
  - **The copy's own structure count (68989ce):** PropCache::generation - the game's sets keep
    PropertySet::generation, the copy's cache counts its own; the renderer's key and light caches
    go by their world's cache. PC: 10 frames identical, 2 x 150 s with the check clean.
- **Vita r46 / r46f (68989ce; sha256 81b4276d...): both runs had the fine timers on** (a
  fine-timers.txt was in ux0:data/tomi_pc before r46 - r45 had none, our runner did not make it;
  r46f's clean-up removed it), so they compare with r43f (36.0 / 36.8 fps): 70-100 s **39.8 and
  38.2**, 55-110 s 36.1 and 37.6. The update is hidden ("update wait" 0.7 ms); the frame is the
  main thread's: draw scenes 22-23 ms (r43f 21.4), the copy 1.6 ms. The shot-change stalls are back
  to r43's size (300 - 380 ms) but one 930 ms frame at 65.5 s (LeChuck's line); 67 drift jumps.
  No crash; no plain run of this build yet.
- **Vita r46p (the same build, plain - no switch files): 70-100 s 42.9 fps (r43 40.3), 55-110 s 37.8
  (37.1); update 8.8 ms beside the drawing, draw 23.3 (the copy included).** No crash. Long frames
  after 55 s up to ~0.8 s (65.5, 101.4, 104.8, 106.1 s; r43's longest 0.38 s), 62 drift jumps
  (r43 55) - the shot changes cost more beside the update; still to find. Now the frame is the
  main thread's drawing alone: the next gains are in the drawing (~22 ms) and the copy (~1.6 ms).
- **After a property-structure change the update waits for the drawing (a6198d9):** at shot changes
  both threads rebuild their remembered lookups and lists; side by side on the Vita each took ~2.5 x
  as long (r46f at 105 s: draw scenes 1426 vs r43f 574 ms in that second, triggers 288 vs 125,
  footsteps 216 vs 78). That frame's update now starts after the drawing (tandem.txt: side by side
  always). Not yet on the Vita.
  - **All PC checks again, on a clean build of a6198d9** (the working tree had unfinished pose work in
    renderer.cpp): the 10 frames from the copy identical to the live drawing; --scan 30
    to 4800: the copy run identical to the second live run, the two live runs 9 frames apart
    (LeChuck's lip-synced face 4170 - 4620, as known), the check 0 differences; tomi.exe 130 s
    each - overlapped with the check, overlapped, serial.txt: no crash, no differences, to game
    time 128 s, one or two frames over 200 ms each (the same in serial), ~40 update-after-drawing
    frames. (Earlier the same day the PC stalled for seconds in every mode: an image
    generation was running.)
- **Vita r47 (a6198d9, plain; sha256 dd4bbb79...): 70-100 s 43.3 fps (r43 40.3, r46p 42.9),
  55-110 s 39.1 (37.1 / 37.8); update 8.8 ms beside the drawing, draw 23.1.** The shot-change
  stalls are back to r43's size: longest after 55 s 309, 314, 393, 414 ms (r46p 767 - 816, r43
  298 - 382); 36 updates started after the drawing; 61 drift jumps (r43 55). No crash, no GL
  error; pictures, subtitles and the loading screen right. The overlapped version is the default.
  Next gains: the drawing (~22 ms on the main thread) and the copy (~1.6 ms).
- **Bone sweep of the opening against the real game** (goal: everything like
  in the original). Frame-by-frame pictures do not line up: the real game's frame -> time mapping
  and its line (camera-shot) timing vary from run to run by ~2 s against the opening chore's clock
  (oracle campos2.txt: the over-LeChuck's-shoulder shot at 57.84 s in one run, ~55.7 in another; the
  port 57.83), while the opening clock itself runs with the game's total time (camtiming.txt: a
  constant 22.064 s apart) and the camera agents switch on it (40.64 / 76.45 s, the port 40.50 /
  76.33). So: tests/oracle/bonesweep.txt samples root, head and both wrists of Guybrush, Elaine,
  LeChuck, MonkeyA-C and Jacques every 0.5 s of the opening's clock from a Lua thread (made after
  NewGame resets the globals, which happens at a frame that varies by run; one AgentFind line per
  character - the proxy log cuts long strings; the proxy takes 512 lines of 512 characters); the
  port: render_shot --scan 15 with TOMI_BONE_LOG=<the same list>; tools/bonesweep_compare.py
  prints the stretches where a root (placement) or a point relative to the root (pose) is off.
  - TOMI_BONE_LOG now takes several agent:bone pairs and gives positions where the agent is drawn
    (through an attachment to a bone: the monkey in LeChuck's hand read 1.8 off before).
    render_shot TOMI_WHERE=agent,...: world position, axes, local position, parent.
    pose_check prints an animation's node track.
  - Found and fixed: Jacques at the ship's origin at 93.8-94.8 s (the real one on the railing): the
    opening's sk39_monkey_sk14_action_lechuckputjacquesonrailing has a keyed node track that is the
    identity all along; as a node value it overwrote bg_demo_advcancel_shipb's blocking. A keyed node
    that never leaves the identity is dropped at load (anim/pose.cpp). Now within 0.12 all along.
  - Found and fixed: obj_shipPirateB level from 0 to 65 s; the real one tilted -0.57 deg and 0.002 up
    (shipbguy.txt) - the first frame of its obj_shippirate_watermovementviolent, whose block starts
    at 65.69 s. Before any block of a chore has ended, an animation of the agent's own node (no
    bone tracks) holds the first frame of its block to come (anim/mixer.cpp chore_layers). Guybrush
    on it now at the real (-18.283, 1.279, -128.279). (The same for bones is wrong: LeChuck's wrists
    bent at 0.3 s.)
  - Checked, the same as the real game: Elaine's head at the "Guybrush!" close-up (79-81 s, axes within
    ~0.03, elainehead3.txt); the "put down the monkey" shot (the low angle with Guybrush pointing is
    the port's too - the earlier note came from a frame mapping); camera switches; Jacques hidden
    until ~93.5 s (jacquesvis.txt).
  - Not fixed: LeChuck 78.3-80.5 s turned and 0.38 off: from 78.0 s the real one follows
    bg_demo_advcancel_shipb's blocking (z 25.85), before that the opening's sk14_idle_holdmonkey
    constant node, as the port does all along; letting any chore's blocking win over the constant
    node breaks 40-78 s (the same bg chore is playing there), so the rule is not that. He is a speck
    on the far ship then. The hold monkeys (MonkeyA in the hold, MonkeyB, MonkeyC) differ while their
    idle plays: the walk animator starts an idle at a random speed (WalkAnimator::SetIdleAnimation:
    rand() between two limits; the real grate idle ran at 0.90 of the opening's clock), so no run
    matches another. Guybrush's root bone sits 0.12 further back from his agent than the real one.
- **Chore resource timing: a time key of 1 is the resource's length (mResLength)**, not the
  animation's. The opening's sk14_lechuck_voodooanimb.anm is 4.17 s long, its resource 2.667 s over a
  2.667 s block (114.66-117.33 s) with time keys 0 -> 1: the port spread the whole animation over the
  block, so LeChuck dropped his arms at 116.8 s; the real one keeps them up to the end (wrist_L over
  the root 0.371 / 0.825 / 0.874 / 0.921 / 0.958 at 115.0 / 115.5 / 116.0 / 116.5 / 117.0 s; played at
  its own speed 0.387 / 0.831 / 0.890 / 0.940 / 0.982; spread 0.793 / 0.890 / 0.960 / 1.019 / 0.049).
  ChoreAnims::Res::length; the same for nested chores (anim/mixer.cpp). Bone sweep: LeChuck's
  differences at 99.8 s (sk14_lechuck_voodooanim, the same lengths) and 115-117 s are gone, nothing new.
  TOMI_TIME_BY_CLIP=1: the old way. (Chore::MergeAgentInstance gives each resource's controller
  SetLength right after making it.) TOMI_RES_DUMP now prints each resource's length, time and
  contribution keys.
- **"Keep optimizing the drawing for 60" - two cuts:** the posing helpers' batch (poses, then
  palettes, one batch) starts after the draw list and is finished just before the GPU work, so the
  main thread collects textures, states and lights meanwhile (1abb678); a scene's text agents are
  kept (draw_texts and the copy's subtitle questions asked every agent for two keys every frame) and
  a dialog item's text kept once asked (a50f65a; PC "snap texts" 0.2 -> 0.0 ms). PC: 10 frames
  identical (4600: LeChuck's face, the known variation).
- **Vita r48 / r48f (a50f65a; sha256 095db84c...): 70-100 s 46.6 fps (r47 43.3), 55-110 s 42.9
  (39.1); with timers 44.2 / 40.0 (r46f 38.2 / 37.6); draw 20.7 ms (r47 23.1).** Longest frames
  after 55 s 304 - 420 ms (as r47); 58 drift jumps; no crash; pictures right (2 split screenshots).
  r48f (70-100 s): draw scenes 20.6 = draw items 11.6 (dl parts 2.9, skinning 2.6, dl placement
  1.6, pose layers 1.2) + draw calls 6.7 (collect 2.6, submit 3.6, ds draw calls 2.4); "pose jobs"
  still 2.7 (now the wait at the end: the helpers are slower than the collection); the copy 1.6
  (snap agents 1.3: every agent's fields, ~800 agents with the menu and inventory scenes).
- **The copy: only the drawn scenes' agents in full (88f5945):** about half the opening's agents
  are in scenes not drawn (the hidden menu, inventory, dialog, debug): they keep only their idles up
  to date (the controller index reads every scene's); a scene is judged on the live game, so one
  coming into view is copied in full that frame (TOMI_SNAP_ALL_AGENTS=1: all). PC: the check 0
  differences over 4800 frames (camera lists of undrawn scenes no longer compared); 10 frames
  identical; a --scan 30 from the copy differs from the same build's live scan only in LeChuck's
  face (4170 - 4620). (Against an older build's scans also 3150 - 3840: unfinished animation
  work in the working files, in both runs of the new build.) fine-timers.txt
  now logs the posing batches: pieces, the longest single pose, each helper's busy time.
- **Idles at a random speed** (WalkAnimator::SetIdleAnimation 0x27333c): a new idle's controller
  plays at a speed picked at random within the agent's "Idle Scale Range" (equal min and max: 1).
  Real game (oracle idlescale.txt): 0.85-1.15 for MonkeyA-C, Guybrush, Elaine; LeChuck 1-1. The real
  grate idle (adv_demo_monkeysinhold) ran at 0.90 of the opening's clock in the runs measured
  (monkeyshown.txt: 29.35 s at 20 s, 50.99 at 44 s), never restarted, never hidden; it started ~12.6 s
  of game time before the opening, while the real game was still loading - which, with the random
  speed, is why the hold monkeys' poses differ from run to run and from the port's (bone sweep).
  Agent::idle_speed (chore_play.cpp apply_idles); hidden and shown again an idle keeps its speed.
  TOMI_IDLE_SPEED_ONE=1: always 1. TOMI_IDLE_LOG=<agent>: the agent's idle clock each frame.
  Bone sweep: no change outside the idles.
- **LeChuck's look-at at the monkey (the hat wedge at the close-up's start), measured, not fixed:**
  LeChuck's head every frame over 47.2-48.2 s (oracle hatwedge.txt) and every second over 41-72 s
  (lechuckheadaxes.txt): its position matches the port's within ~0.01, its left / right turn too,
  but while he looks at MonkeyA (41-51 s, look-at priority 3, target the monkey's LookHere (0, 1.5, 0)
  + offset (0.40, -1.25, 0)) the port's head is tipped ~14 deg further down all along (head y axis
  (0.10, 0.87, 0.49) against the real (0.03, 0.97, 0.25) at 47.2 s); the port computes up -15.1 deg.
  With no up / down turn at all the port matches the real head over the whole window (44.7 s:
  x (0.89, 0.14, -0.44) y (-0.04, 0.97, 0.22), real 45.0 s x (0.89, 0.14, -0.43) y (-0.02, 0.96,
  0.27)); outside it (53-72 s) the port matches as it is. But Elaine at LeChuck (port 1960) needs
  her up turn (forward y 0.031 with it, -0.016 without, real 0.04), so the up turn is right in
  general and the real monkey target sits higher than the port's: LookHere under the monkey's
  root bone (0.26 up) overshoots (head y z -0.02 .. -0.14), the offset in LeChuck's frame is worse,
  half the up turn still ~7 deg low. Open: where the original puts a held agent's LookHere
  (WalkAnimator::SetLookAtNodePosition / SkeletonInstance::GetAddAdditionalNode). The module's
  constraints are as the port has them (-30..30, -20..35; "Use Private Node" true). The LookHere node
  is attached to the agent's own node (WalkAnimator::SetLookAtNodePosition 0x27171c, decompiled to
  tmp/ios_lookhere.c), as the port has it. Angles measured in the skeleton's rest frame instead of
  under the parent's pose: LeChuck's turn wrong by ~25 deg, Elaine unchanged - not that. TOMI_LOOKAT_LOG
  now also prints the module defaults and each look-at's priority.
- **Off-screen characters stand still in the real game:** Guybrush's root and head do not move by a
  millimetre over 0-60 s of the opening (he is on the far ship, off screen; bonesweep.txt), while the
  port's idle moves him slightly - the original seems not to animate an agent nobody sees. Not
  copied (invisible either way); his 0.13 offset in the bone sweep comes from it.
- **Look-at measured and turned from the head's parent (LeChuck's head at the monkey, the hat wedge):
  fixed.** Procedural_LookAt::SetupLookAtNode 0x1f7c88 makes the private node a new additional node,
  attaches the head under it and it to the head's former parent with no offset, and sets its base
  rotation to the identity: the node sits at the PARENT's origin (the neck), in the parent's frame.
  The port measured the target from the head and turned about it. From the neck the monkey in
  LeChuck's hand is nearly level (up -1 .. +1 deg instead of -15): his head over 41-51 s now as the
  real one (47.2 s: x (0.96, 0.04, -0.26) y (0.03, 0.97, 0.25), real the same; 48.2, 44.7 s too) and the
  black wedge of his hat brim over the lens at the close-up's first frames (port 1760-1766) is gone.
  Elaine at LeChuck over 49-62 s matches the real head to ~0.003 (oracle elaineheadaxes.txt; before
  ~0.01). Bone sweep: LeChuck's small head differences at 52 s gone, nothing new. Ruled out on the
  way (all measured): an empty look-at target as the view camera, dropping out-of-range angles
  (Elaine's left / right turn is clamped at 30 deg - matches only so), LookHere only for walk
  animators (the real MonkeyA has one: MonkeyA_shadow / obj_lookAtMonkeyA exist), the target bone's
  rest pose. TOMI_LOOKAT_FROM_HEAD=1: the old way. TOMI_LOOKAT_LOG prints each look-at's blocks.
- **Vita r49 / r49f (6b3cd48; sha256 806a4b75...): 70-100 s 47.3 fps (r48 46.6), 55-110 s 41.8
  (42.9: varies run to run); the copy 1.6 -> 1.1 ms (snap agents 1.3 -> 0.9).** With timers 44.8 /
  40.3. The posing batches (r49f, 70-100 s, per frame): 10 pieces, helpers busy ~4.7 ms together,
  but the longest single pose 2.5 - 4.6 ms (LeChuck, most likely) - the main thread's 2.7 ms wait is
  that one piece, not too few cores.
  - **Still some stuttering even at 30 fps, when the game shows LeChuck's ship at first.**
    r49: after the loading screen ~20 frames of 0.25 - 0.42 s, from the ship shots at 50 - 59 s on,
    at nearly every shot change (as in r43). In those seconds the update rebuilds its trigger /
    footstep / script lists (r49f 55 s: "update wait" 130 ms, triggers 77, scripts 77) and the
    drawing its key caches. TOMI_STRUCT_LOG (new) on the PC, frames 1200 - 3300: 46 structure
    changes, nearly all a key made or removed on one agent's run-time set (cameras, lights,
    LeChuckDemon, the glow balls) - and each threw away every set's remembered answers.
  - **A key on a set nothing inherits from flushes only that set's answers (5e3305f):** the
    caches of keys found still see it (PropertySet::generation), but rebuild with every other
    answer warm; memo_generation counts inheritance changes only; the copy likewise, and compares
    every set only when inheritance or membership changed. TOMI_KEY_FLUSH_ALL=1: as before.
  - **Frames are no longer repeatable since the pose commit d0d330e** (idle speeds from
    std::rand): the same build differs in all 10 frames run to run. With that number pinned to 0.5
    in a private test copy: 10 frames identical twice, old rule = new rule, live = copy; the copy
    check 0 differences over 4800 frames; TOMI_PROP_MEMO_CHECK no stale answer. PC frame times today are noise (other runs alongside).
- **Vita r50 / r50f (0dc2694 = 5e3305f + the pose commit d0d330e; sha256 7e36055e...): the
  shot-change stutters are gone. After the loading screen 2 frames over 200 ms (r49: 18), 5 over
  100 ms (21), the longest 313 ms (417); 70-100 s 48.4 fps (47.3), 55-110 s 45.1 (41.8);** with
  timers 45.3 / 43.3 (44.8 / 40.3); 9 updates started after the drawing (r47: 36); 58 drift jumps.
  No crash; pictures right (2 split screenshots). The two left (313 ms at 58.9 s, 288 ms at 78.7 s)
  are voice lines starting (LeChuck's "At last...", Elaine's "Not half as much..."): ~270 ms
  between the subtitle and the voice's sound on the update thread - the .vox read and decoded
  whole, and the main thread waiting for that update.
- **Voice lines decoded as they play (the voice stutter):** of r50's two remaining stutters,
  Elaine's (288 ms at 78.7 s) is 118430336.vox - one of the PC data's few Speex .vox lines (most
  are Ogg .aud, which already stream) - decoded whole on the update thread when its line starts
  (~270 ms between the subtitle and the sound in the log). Now VoiceStream / SpeexSource decode a
  packet at a time as the mixer asks (same decoder, same order); TOMI_VOICE_WHOLE=1: as before.
  PC: the opening's recorded sound (script_run -a, 4000 frames, 34 .vox uses) byte-identical to
  the whole decode. LeChuck's (313 ms at 58.9 s) is an .aud: a frame whose update waited for the
  drawing (a structure change) - not the voice.
- **Lighting work - the opening against the
  real game, frame pairs by camera:** tests/oracle/lightpairs.txt takes 60 real shots over the
  opening with the opening's clock and the view camera's position; render_shot TOMI_SCAN_CAMPOS=1
  adds the camera's position to each scan line; tools/lightpairs_compare.py pairs them (same camera
  agent, position within 0.05, clock within 3 s: 55 of 60 pairs) and compares brightness per frame
  and per grid cell; sheets side by side. tools/d3d9_disasm.py disassembles the proxy's saved
  shaders (tmp/oracle/shots/sh_<crc>.bin). render_shot: TOMI_LIST_DRAWN=1 lists each scene's drawn
  meshes with their box on screen; TOMI_DOF=1 now reaches the scan renderer too.
  - **The vignette was not drawn at all** (since the det-based culling for mirrored parts): the real
    game darkens the outer corners by 15 - 30 levels (median real / port over the 55 pairs: top-left
    0.36, top-right 0.43, bottom-left 0.64, bottom-right 1.00). The real draw (oracle tracerain.txt,
    "trace 2700 2"; shaders 96ffb58f / d043616d disassembled): reverse subtract, colour = 0.4
    (light_ui_main_vignettes ambient) x texture, alpha = texture alpha x 0.33 ("c13.w" x the
    alpha stream) for all four panels; each panel's matrix has its local x to the screen's right
    and its local z towards the camera - turned 180 deg about its own y against the port's: the
    port's mirrored texture (u_flip_u) is half of it, the other half is the winding (the camera
    sees the panel's front). The fourth draw (ui_vignette_04, axis scale (-1, -1)) carries
    ui_vignette_02's matrix with the unmirrored cull mode: nothing of it shows, the bottom-right
    corner is never darkened. Now: mode 9 culls the other winding, the doubly mirrored panel is not
    drawn. Darkening at 37 s (8 x 5 cells, the corners): real 19.1 / 21.4 / 21.3 / 1.3, port
    18.9 / 19.5 / 18.4 / 0.0. TOMI_VIGNETTE_OLD_CULL=1: as before.
  - **Culling by the box:** after the sphere test, meshes that keep to their box (not skinned, not
    moved by a bone) are tested by the box's corners against the view's planes (box_in_view). The
    real game draws 3 rain spheres at 25 s, the port drew 5 (fx_sphererain5 / 6, ~140 m off, their
    spheres reaching into the view; oracle rainspheres.txt / rainpos.txt: all six shown, placed as
    the port's); now 4 (fx_sphererain6's box still reaches round the camera). Ten frames over the
    opening pixel-identical to the sphere test alone: only draws that show nothing go.
    TOMI_CULL_SPHERE=1: the sphere only.
  - Depth of field: with it (the PC game's default) the over-the-shoulder shots' blurred Guybrush
    matches the real frames; render_shot needs TOMI_DOF=1. The Vita keeps it off (GPU time).
  - With the vignette back the port's brightness matches over the opening: real / port per pair
    median 0.99 (mean 0.988; 47 of 55 pairs within 0.92 - 1.04; the 3 - 10 % excess before was the
    missing vignette). 8 outliers (x0.66 - 1.40) are lightning flashes landing in one game and not
    the other (41.2, 47.6, 48.8, 57.3, 66.8, 68.0, 77.3, 87.6 s).
  - The Telltale card's water ripple (fx_waterrippleTitleCard, fx_waterripplemonkey.d3dmesh) is a
    clear halo in the port and faint in the real frames (26.7 s: the ring adds +15 / +15 / +5 over
    the sea in the port, +5 / +1.5 / -5 in the real; the card itself identical). Its real draw:
    vertex alphas as the port's; at 23.6 s a texture x c0 shader with c0 alpha 0 (invisible), at
    26.7 s a lit one (ps 3b7243ab: three point lights plus a constant, alpha = texture x t5.w). The
    trace pairs that ps_2_0 with a vs_3_0 (not allowed by D3D9: the proxy's vertex shader name is
    stale there), so t5 is not read off yet (oracle traceripple*.txt). Its lights are the real
    ones (TOMI_LIGHT_TRACE now also prints set_lights_pc's result: ambient (0.19, 0.195, 0.18), the
    key as directional, the fill / rim / bounce as points - the real draw's c0 - c3), its texture
    scrolls at the real rate (v -0.22 / s; real offset 0.521 at 23.57 s, 0.826 at 26.69 s) with
    another phase (~0.32 apart) - and the real ring is faint at three phases, the port's bright at
    three others: the real ripple shows about a third of the port's (its alpha). Not a fault: chance in both (see "The Telltale card's water ripple" below).
  - Correction: the foreground figure of the over-the-shoulder shots is Elaine (purple bandana;
    the camera at (-8.3, 1.0, 4.0) by her), not Guybrush - he is ~130 m off on the other ship there.
    Elaine matches (bone sweep). The real Guybrush does not move at all from 0 to 60 s (root and head
    the same to the millimetre: not animated while nobody sees him), so his 0.13 offset in the
    sweep is the port animating an unseen agent - nothing to see.
- **Vita r51 (bbaf30b; sha256 6307729a...): Elaine's voice stutter gone** - her .vox line now
  starts 19 ms after its subtitle (r50 ~270 ms), no long frame there. 70-100 s 48.3 fps (r50 48.4),
  55-110 s 46.1 (45.1); after the loading screen 2 frames over 200 ms, 5 over 100 ms (as r50), 50
  drift jumps; no crash. Left: 312 ms at 59.9 s (LeChuck's "At last...", an update after the
  drawing - a structure change), and a new one-off 537 ms at 73.8 s: that second's drawing spent
  535 ms in "pose layers" (animation layers - files loaded on first use?), just after MonkeyA's
  short line and at the frame-3600 memory report; not in r50 at that moment, no look-ats read then.
  Needs a timer run to tell whether it repeats.
- **Vita r51f (the same build, fine timers): the 74 s stall did not repeat** - a one-off. 70-100 s
  45.9 fps, 55-110 s 44.0 (r50f 45.3 / 43.3); after the loading screen one frame over 200 ms (335
  ms at 60.1 s, LeChuck's "At last...": the update after a structure change), four of 159 - 187 ms.
- **LeChuck's "At last..." stutter (r51f 335 ms at 60.1 s):** the second after it, "update wait"
  206 ms - the update rebuilding its trigger / footstep / dialog lists from scratch. TOMI_STRUCT_LOG:
  right at the subtitle, the subtitles' first look at the preferences loads prefs_treasure_hunt.prop
  and prefs_usage.prop, and a first load flushed every set's answers. A first load changes no answer
  found so far (a find that needed the file would have loaded it): now it tells only the caches of
  keys found, and its parents are noted as inherited from (the leaf rule); the copy likewise for a
  brand-new copy (TOMI_LOAD_FLUSH_ALL=1: as before). PC with the idle speeds pinned: 10 frames
  identical old / new and live / copy, the copy check 0 over 4800 frames, no stale memo.
- **Vita r52 (df4f3ef: + the pose commit 9ff2c78 seeded idle speeds, ac2841c vignette /
  culling; sha256 a1e29059...): LeChuck's "At last..." stutter gone** (nothing over 100 ms at
  59 - 60 s). 70-100 s 48.1 fps, 55-110 s 45.0 (r51 48.3 / 46.1); no crash; 58 drift jumps. Two
  frames over 300 ms not in r50 / r51: 311 ms at 94.4 s and 359 ms at 106.1 s, each right after
  LeChuck's second mood switch (Devilish, Angry - the same switches in every run; the second time
  its idle's files are loaded already). Not yet known whether they repeat (r51's 74 s one did not)
  or come from the new pose commits; a timer run would tell.
- **Vita r52f (the same build, fine timers): the 94 s / 106 s frames did not repeat** - one-offs.
  70-100 s 45.4 fps, 55-110 s 43.6 (r51f 45.9 / 44.0); after the loading screen the longest frame
  214 ms (65.4 s, the cut to LeChuck's "Behold..."), then 167, 162, 107 ms - no frame over 0.25 s.
- **Vita r53 / r53f (4006d00: the biggest poses handed out first; sha256 e96a8bd4...): no gain.**
  70-100 s 47.9 fps (r52 48.1), 55-110 s 45.3 (45.0); timers 45.7 / 43.9; "pose jobs" 3.4 ms (3.1).
  The longest single pose per 10 frames averages 4.4 ms (r51f 4.0) while all helpers together are
  busy ~3.6 ms a frame: one pose (LeChuck's) is longer than everything the main thread does
  meanwhile - only splitting that pose over the cores would shorten the wait. Longest frames after
  the loading screen 350, 245, 198 ms; no crash.
- **Vita r53d (the same build e96a8bd4 with dof-on.txt - question: how does depth of field affect
  the fps): 70-100 s 13.7 fps (47.9 without), 55-110 s 13.6 (45.3).** The time is the GPU: "GPU
  sync" 53.5 ms a frame, "draw calls" 59 (the main thread waiting for the chip), draw items
  unchanged. The blur shows (backgrounds behind the characters), but the Telltale card came out
  blank: "DXT5 upload 512x1024 level 0: GL error 0x500" at 21 s (the depth of field's targets
  allocated first?). As made (the PC's passes at full size) it is far too heavy for the Vita.
- **A big pose spread over the helpers (MixSplit):** mix() in steps - prepare, the layers' keys read
  in parts, the bones mixed in parts, chained - with the same arithmetic; a pose of layers x bones
  >= 600 (TOMI_POSE_SPLIT) becomes three reading, three mixing and one finishing piece. PC: 10
  frames identical whole / split (4600: LeChuck's face; the split equals the previous commit's frame
  there), live / copy identical.
- **Idles start at a random point too** (WalkAnimator::SetIdleAnimation's second rand():
  SetTime(length x rand / RAND_MAX), with the random speed): the real lightning storm
  (light_lightningShips' idle, Idle Scale Range 0.85 - 1.15, switched from fx_lightningstorm_off
  between 40 and 45 s) stood at 23.0 s of its 65.5 s at 45 s of the opening, i.e. it began ~18.4 s in
  (oracle lightningidle.txt, lightningtime.txt: in that run its speed ~1.0, clock = opening - 21.99);
  the port started every idle at 0. Now a random start from the same seeded generator (runs stay
  identical). The flashes still land elsewhere than in any one real run - they are random there
  too. TOMI_IDLE_START_ZERO=1: from 0.
- **The deck after the opening, against the real game:** tests/oracle/decksweep.txt samples the
  same 28 points and the view camera every 0.5 s for 30 s from the opening's end (a thread waiting
  for demo_cs_demoopening to stop; time by GetTotalTime); the port: render_shot --scan 15 from frame
  3873 (the opening's end), tools/bonesweep_compare.py <real> <port> 0.12 3873 (its 4th argument
  now sets the port's zero frame). Result: Guybrush within 0.12 all along; Elaine, Jacques and
  LeChuck within 0.12 but for single samples (0.13 - 0.32, his walk idle's gestures a frame apart);
  the camera cam_nav_wobbleAnimation bobbing the same ((7.8, 1.8 - 2.3, -0.4 .. -0.6) both); only the
  grate monkeys differ - their random idle phase and speed.
- **The deck's lighting after the opening matches** (tests/oracle/decklight.txt: real shots with the
  camera every ~1.1 s for 30 s; port render_shot --scan from 3873; tools/decklight_compare.py pairs
  them by time and camera): per frame real/port 0.98 - 1.03, 4 x 8 cells 0.92 - 1.12; outliers
  (0.73 - 1.76) are lightning flashes, random in both.
- **Texture animation belongs to an agent, not only to a texture name**
  (RenderObject_Mesh::AddAnimatedTextureValue): the opening's and the storm's nested rain chores key
  fx_rain.d3dtx for fx_sphererain1 alone, and the real game draws the six rain spheres with six
  different texture matrices (oracle tracedeckrain.txt, vs c5/c6). The port kept one entry per
  texture, so the storm's 2.0 x 0.6 at -32.8 deg was on all six. Now World::tex_xforms also holds
  "<agent>|<texture>" (a resource's agents from the chore's mAgents), and the renderer takes the
  agent's entry first. All six matrices now within ~0.05 of the real ones; rain detail on the deck
  (high-pass in the sky) port 2.24 vs real 2.00 (before 2.31). Same 6 rain draws in both, colour
  0.05 / 0.02 (light_rain1/2 ambient) in both. TOMI_TEX_BY_NAME=1: the old way; TOMI_TEX_LOG,
  TOMI_TEX_WHO=<name>: debug. The logo card is unchanged.
- **...but fd27b5f lost the stars**: a texture resource listed under the chore agent "default"
  (an idle's own agent: obj_skydomestars_rotate keys env_skydomewaterstars 13 x 7 with its scroll)
  went to "default|<texture>", which no mesh reads; the star dome was drawn untiled (identity) and
  its stars vanished. "default" is now the controller's owner (as for the other keyed values); none:
  by texture alone. Real star draw (oracle tracedeckrain.txt with 549): vs c5 (13, 0, 0, 7), c6
  (-0.19, 0.80) - the port now 13 x 7, (-0.19, 0.80). Opening frames 700 / 1111 pixel-identical to the
  old keying, 2400 differs in the rain only. Deck cells 0.93 - 1.10. The deck's rain + stars detail
  (sky high-pass) port 2.31 vs real 2.00 - the rain streaks still a bit stronger, cause not found:
  same 6 draws, same colours (0.05 / 0.02), same blend, alpha = texture x vertex alpha in both, same
  anisotropic 4 filtering.
- **Hidden agents on the deck** (oracle deckhidden.txt, AgentIsHidden at ~8680): every agent the port
  does not draw as hidden there (105: fire monkeys, light shafts, bubbles, glow hatch...) is hidden in
  the real game too. The real frame still has draws the port has not matched (3 more glow-sphere
  pairs, the swirl's 868-triangle parts a second time, 4 more quads, 9 meshes of 6 triangles after
  the scene) - since identified, none a fault (see "The deck's unmatched draws" below). TOMI_LIST_DRAWN now also lists the parts' triangles / alpha modes
  and the agents not drawn (hidden, Runtime: Visible, culled by sphere or box).
- **LeChuck 78.3 - 80.5 s fixed: a resource plays before its first block where its contribution
  already stands above 0.** The opening's sk14_action_lechuckputjacquesonrailing.chore has its
  block 80.54 - 94.88 s and its time keys from 80.54 s, but its contribution keys jump to 1 at
  78.31 s; the real LeChuck turns to its first frame there (facing the camera on the far ship in
  the wide shot from ship B, the monkey at his left; the port showed his back with the
  sk14_idle_holdmonkey turn of 166 deg). Measured: his wrist line turned ~152 deg between 78.0 and
  78.5 s in the real game; of the candidate placements the dialog background chore's
  (bg_demo_advcancel_shipb, -4.3 deg) put his root 0.12 from the real one, the hold-monkey turn
  0.39. (Not the cause, checked: "Phoneme Enable" - property 03a705213e7cb2a7, keyed on 78.63 -
  80.54 s - is lip sync; the mouth animations have no root track.) Now chore_layers takes a
  resource before its first block when its contribution (after its first key) is above 0, at its
  time keys' first value; TOMI_NO_CONTRIB_EARLY=1: blocks only. Whole-opening bone sweep: LeChuck's
  and MonkeyA's 78.8 - 79.3 s gone (root 0.38, wrists 1.4 / MonkeyA 1.9), nothing new elsewhere;
  the deck sweep after the opening unchanged (single samples only). tmp/light/crc.exe hashes names
  the Telltale way (CRC-64 of the lower-cased string) for finding a property's name in the exe's
  strings.
- **The Telltale card's water ripple: no difference - its brightness is chance in both games.**
  The ring (fx_waterrippleTitleCard) is drawn by its agent's idle, fx_waterripplemonkey_idle.chore
  (5 s, looped: the texture's v offset keyed 1 -> 0, linear), and idles play at a random speed
  within the agent's Idle Scale Range from a random start (as the port does since the grate idle).
  The texture's alpha has four bands along v (period 0.25) and the vertex alpha runs 0 -> 0.6
  across the ring, so the phase alone decides how much of the ring shows. The real game's texture
  is byte for byte the archive's (oracle tex dump; DXT5 256 x 256, 9 levels, anisotropic 4), its
  vertex alphas the port's. Real rate this run -0.22 / s (0.826 at 26.69 s, 0.717 at 27.18 s; a
  second run), the port's -0.184 (idle speed 0.918). In the second real run (traceripple2.txt at
  27.18 s) the real ring is the clear halo and the port's the faint one - the reverse of the
  first. Debug: TOMI_TEX_WHO=<texture> TOMI_TEX_WHO_T=1 prints each keyed value with its chore
  time; TOMI_TEX_FORCE_V=<agent part>:<v> forces a part's texture v offset.
- **The deck's unmatched draws, identified: none a fault** (oracle tracedecksmall.txt: trace 8680 6 2
  868 with the frame's shot; tracedeckspheres.txt: 162 72; textures named by matching the proxy's
  tex dumps against the archives' DDS data).
  - After the scene, the vignette panels, then the inventory tab: four quads
    (ui_inventory_combine_background, _containerbottom, _containertop, ui_dialog_arrow), nine strips
    of 6 triangles (env_lightshaftbig_alp: fx_lightshaft_inventory), the inventory sphere
    (fx_infectedhand_sphere_inventory, off screen right) and the tutorial text (186 triangles, text
    and its shadow). The tab shows only because the oracle's parked cursor counts as over the
    tab's trigger (see "Inventory tab and visibility").
  - The swirl's second 868-triangle set is the glow colour pass, then its alpha pass; LeChuck's
    three 52-triangle beard swirls the same. The port has both passes.
  - The glow spheres: voodoo glow balls A - G and the energy spheres pulse their Render Constant
    Alpha on their own idles (port at 4290: A, D, G, energyLeChuckB at 0, the others 0.5 - 1); the
    real draws carry it in ps c0.w (0.78, 0.60, 0.51, 1 ...). How many show is phase, as for the
    ripple. The real one at alpha 1 is drawn ONE / ONE instead of SRCALPHA / ONE - the same
    picture, since its vertex alpha is 1 and its texture (X8R8G8B8) has none. That ball's ps c1 is
    (0.80, 1, 0.68) where the others have 0.5 grey; the proxy's shader name there is stale (the
    saved ps reads no c0.w), so what c1 does is not read off.
- **The deck's rain and "softness": no cause found; several ruled out.** Over the 20 deck pairs the
  port has more fine detail (high-pass) everywhere - sky 1.36 vs 1.02, planks 6.82 vs 5.87, grate
  7.32 vs 6.06, the far ship 6.23 vs 5.51 - and a Gaussian blur of ~0.5 px on the port's frames
  matched the real numbers in every region (the sky needs ~0.85). Checked and ruled out:
  - A post blur. The real DOF composite (ps d13cb629) adds half a texel itself (c0 / c1 = 1 / 1024,
    1 / 768) and in focus returns the sharp picture as the port's does; the strongest edges are
    as sharp in both (top 0.2 % gradient real 157, port 162; a 2 x 2 average would give 93); the
    tutorial text, drawn after the composite, has the same detail (real 19.9, port 19.7).
  - The rain texture's levels. The proxy now also saves levels 1 - 4 of each traced texture
    (tex_<draw>_<stage>_L<n>.bin): the real engine's levels of fx_rain (DXT1 256, 9 levels) are
    the 2 x 2 box averages, as the port's (mean / spread within 1 - 8 %).
  - Sampler states: every traced binding has LOD bias 0 and max mip 0; anisotropy 4 in both.
    TOMI_LOD_BIAS=b (PC debug) sets a bias on the port's textures: +0.5 / +1 move the sky detail
    only from 0.99 to 0.96 / 0.89 (real 0.73 on three pairs).
  - On three single pairs the planks came out the other way (real 8.93, port 7.80): the 20-pair
    numbers are partly pair mismatch (camera, lightning, Guybrush). Only the rain over the sky
    is more visible in the port on every pair (the port's rain adds at most 25 / 255, p99 10).
  - The real ps c0 of each rain draw is (0.05, 0.05, 0.05, 1), vertex alpha 1 - as the port's.
- **The rock island's place on the deck is chance too.** The oracle shows it left of LeChuck's ship
  where the port's sky is empty: its idle (adv_demo_islandrockofgelato_idle, 300 s orbit) is at
  184.6 s at frame 1400 and 214.1 s at 3000 in the real game - the same 214 s as an earlier run,
  but only because the oracle fixes the clock (_time64 = 1262347200), which the scripts seed the
  random numbers from. The port gives it a random start and speed (1.10 here) as for the other
  idles (oracle rockidle.txt).
- **The deck's rain fixed: nested chores' blocking.** Measured on its own in one real frame
  (oracle rainsnap.txt: the proxy's render target before the first and after the last of the six
  rain draws; the port: rain shown / hidden, no DOF) - per cylinder five matched, but the
  camera-held fx_sphererain1 put 10 x the rain on the lower half of the view (mean 0.35 vs 0.10).
  Its draw matrix: the real one sits 0.12 m off the eye (vs c3 (-0.294, -0.005) vs the port's
  (0.000, -0.275)). The real fx_rain_parent's local is (0.110, 0.054, 0) with a 91.6 deg yaw and a
  slight sway, put back every frame (rainlocal.txt: set to 0 by a script, back the next frame) -
  the 2 s loop fx_sphererainidle.chore, nested in the deck's storm idle (fx_lightningstorm.chore,
  light_lightningShips) over its whole 65.5 s; the port applied nested chores' keyed properties
  and textures but not their blocking. Now apply_chore also takes a nested chore's blocking
  tracks inside the nested resource's blocks, at the nested chore's (looped) time and the
  resource's contribution; an agent the chore's own blocking places keeps that
  (TOMI_NO_NESTED_BLOCKING=1: off; TOMI_NESTED_LOG lists what it places: the rain parent, and two
  lights from fx_lightningstorm_objectson whose keys are where they stand). Rain added on the deck
  frame: whole 0.69 (real 0.66), lower half 0.42 (0.44), sky 1.57 (1.33). Frames 700 / 1111 / 1500
  identical; 2400 / 3300 / 4305 differ in the rain only.
  - Still different: the rain parent's rotation. The prologue's thread sets its world rotation to
    (0, 0, 0) every frame (prologue.lua:64); the real game runs the scripts before the chores, so
    the idle's 91.6 deg (camera-relative) wins there, while the port's frame order lets the
    script win (world-level). Forcing the real rotation (TOMI_FORCE_WORLDROT=<agent>:x,y,z, debug)
    changed the rain little.
  - Ruled out on the way: Telltale's AgentSetWorldRot (Node::SetWorldQuaternion 0x3215a0: local =
    q / parent global; Quaternion::operator* is the Hamilton product) is the port's; its Euler
    conversions are not each other's inverse, in the real game the same way as in the port
    (rainrot3.txt: (10, 20, 30) reads back (-1.17, 22.80, 28.02) in both).
  - Debug: TOMI_ITEM_LOG now also prints a part's vertex alpha by height and its MVP rows (to set
    beside the oracle's vs c0 - c3).
- **A chore's placement wins over a script's transform write of the same frame.** The real rain
  parent's draw has the storm idle's rotation although prologue.lua:64 sets its world rotation to 0
  every frame; through the opening it sits at its blocking key (0.110, -7, 10) from 27 s, then the
  idle's (0.110, 0.054, 0) from 41 s, whatever the camera-change callback's AgentSetPos(0) did
  (oracle rainopening.txt). Now an agent moved by a script's AgentSetPos / SetRot / SetWorldPos /
  SetWorldRot gets its chore blocking again after the script threads (blended with the script's
  value where the blocking's contribution is below 1): World::blocked_poses / script_moved,
  ScriptManager::update. On the deck only fx_rain_parent is affected (TOMI_REASSERT_LOG lists
  them); its draw matrix now matches the real one to ~0.001 (vs c0 (0.0794, 0.0014, -0.9997),
  c3 (-0.295, -0.005); real (0.0793, 0.0019, -0.9996), (-0.294, -0.005)). Rain added on the deck
  frame: sky 1.26 (real 1.33), whole 0.70 (0.66), lower half 0.47 (0.44). Frames 400 / 700 / 1111
  identical, the rest differ in the rain only. TOMI_SCRIPTS_WIN=1: off.
  - Not kept: putting back every agent whose local differed after the scripts. That also undid
    attachments (MonkeyA on LeChuck's wrist, LeChuck on the ship), walking and the island orbit:
    LeChuck turned his back at 2400, Guybrush got to the mast and the tutorial moved on.
- **Walking against the real game: a goal off the walk boxes went to the wrong place (fixed).**
  oracle walkdeck.txt: on the deck PathAgentTo(Guybrush, his position + (-3, 0, 0.5)) - a point
  off the deck's side - and his position every 6 frames with the log's ms. Real: from (0.035,
  -0.038, -4.022) straight to (-0.773, 0, -3.256) in ~0.7 s (~1.6 m/s), the deck point nearest the
  target. The port walked the other way to (-0.321, 0, -5.401). WalkBoxes::nearest_point was
  called as nearest_point(goal, r, goal): the output aliased the input, so each better candidate
  moved the point being measured from. Now the input is copied; the path is (0.035, -0.038,
  -4.022) -> (-0.773, 0, -3.256), the same end point to the millimetre, at the same speed.
  walk_check 5200 paths, 0 bad; frames 2400 / 4305 / 4800 unchanged. Touch walking on the Vita
  aims at points off the walk boxes all the time, so this matters there most. Debug:
  TOMI_NEAREST_LOG=1; TOMI_PATH_LOG now also prints the goal.
- **Walking up the deck stairs matches; walkers now turn smoothly.** oracle walkstairs.txt:
  PathAgentTo(Guybrush, his position + (2, 0, -4)) - up the stairs to the upper deck, four turns -
  position and heading every 6 frames with the log's ms, set beside the port's (every 3 frames,
  interpolated to the real times): the path, its height on the stairs, the speed and the arrival
  (4.4 s) all within ~3 cm. The heading did not: the port faced each new leg at once, the real
  Guybrush turns towards it with the error a quarter every 0.1 s. PathMover::ComputeCurrentPosAndQuat
  0xc43e4: the direction from the path position 0.01 m ahead, then Quaternion::Slerp from the
  current rotation by min(1, rate x the frame time), the rate the walk animator's "Turn Dampen"
  (12.5 for every character here; 12.5 without one) - at ~60 fps 0.21 a frame, 0.25 per 0.1 s as
  measured. Now advance_walkers does the same; the heading follows the real one within a few
  degrees at every turn and at the start. Frames 2400 / 4305 / 4800 unchanged.
  TOMI_WALK_TURN_AT_ONCE=1: the old way.
- **AgentAttachToNode was missing (added); the walk's limbs measured.** The bone sweep's way of
  reading bones (dummies on a character's nodes, oracle walkbones.txt) showed the port's dummies at
  0: luaAgentAttachToNode 0x34581c (agent, parent, node, keep world = true; Node::AttachTo the
  parent's child node) was only a name. fxcontainer.lua uses it to put effects on a character's
  bone (keep world false). Now attach + Agent::attach_node, as the chores' mAttachToNode; a bottle
  hung on Guybrush's wrist_R this way is drawn at that bone (-0.25 0.77 -3.82). AgentGetWorldPos of
  such an agent still gives the parent's frame, not the bone's (the poses live in the drawing).
  - Walking up the deck stairs, root / pelvis / head within ~5 cm of the real ones all the way;
    wrists and ankles within 2 - 5 cm on the first flat stretch, then 15 - 30 cm off from the sharp
    turn at the stairs' foot (~1.2 s) on: the port's walk cycle runs ~0.1 s behind the real one
    from there (the same foot spread one sample later), to the end. The port's clock runs at
    exactly 1 (d.z / stride, Guybrush's Forward Scale Min Clamp 1); turning at once makes it
    worse, the horizontal or 3D speed instead of d.z changes nothing. Where the real cycle gains
    the 0.1 s is not found (the oracle samples are 0.1 s apart). Open.
  - Every frame (oracle walkfine.txt, ankles and root, the port time offset that fits each 0.2 s
    best): no jump at the stairs - on straight stretches the port is a steady 0.055 - 0.06 s behind
    with no drift (0.6 - 1.0 s, 1.6 - 2.1 s); the real cycle gains it in steps at the turns (0.3 -
    0.6 s after the 40 deg turn, and at the sharp one, where the shapes fit worst: rms 0.2 m at
    1.3 s). The port's clock cannot speed up there (d.z / stride clamped at 1). A walk-animator
    rule about turning, not seen yet - about two frames of phase.
    WalkAnimator::Update 0x270d5c: the velocity = (the node's global position) / (a Transform kept
    at +0x78 from the last frame), negated, / dt; below a threshold the walk fades out; else the
    controller's time += (dt x scale) x velocity.z / the forward clip's stride z, with the min
    clamp - the port's rule, but in the last frame's frame, not this one's. What +0x78 holds is
    unclear (the update copies the node's global position, +0x48 - 0x50, into +0x78 - 0x80): if
    its rotation part is stale, turns would change velocity.z. Not changed.
- **Taking the voodoo recipe matches** (oracle userecipe.txt: Game_RunSceneDialog('use_voodooRecipe')
  on the deck, Guybrush's root / head / wrist_R and the camera every 6 frames; the port: bone log
  with --scan 3 from 4300 and the camera by Lua). The real game stalls 971 ms on the dialog's first
  frame (loading) and its clock skips it; 0.9 s later on, the two agree: Guybrush at the mast under
  cam_cutsceneChore, the walk off at 2.7 s, his end place (2.534, -0.060) within 2 cm with the same
  idle bob, cam_nav_GuybrushShipFrontLeft_WobbleAnim after it.
- **The recipe close-up was missing: a thread resumed in the update it was made in (fixed).** After
  taking the recipe the real game shows the examine view (the "Cursed Cutlass of Kaflu"
  parchment, oracle recipeshot.txt: shots 8999 / 9279); the port stopped with examine.lua:142
  "attempt to index local 'sceneAgent' (a nil value)". TOMI_API_LOG: inventory.lua's thread,
  itself run before the update's thread loop, starts the examine thread; that runs at once to
  SceneAdd('ui_examine') / RenderDelay / Yield - and the loop, whose count of threads was taken
  after both were made, resumed it in the same update, before the scene was opened. Now a thread
  made earlier in the update waits for the next one, as one made in the loop already did
  (ScriptThread::born, ScriptManager::updates_; TOMI_THREAD_SAME_UPDATE=1: as before). The
  parchment shows at both times, placed as the real one. Side effect: the opening starts one frame
  later (its clock 1/30 s behind at a given frame: the port's opening time is now (frame - 336.1)
  / 30); frames one later are as before (2401 vs 2400: 17 pixels, 4306 vs 4305: 753, rain and
  idles). walk_check 5200 / 0 bad.
  - Still different here: the port shows Guybrush's lines as subtitles over the parchment, the
    real shots none; the camera behind it sits a little differently.
  - The subtitles are not a difference: the oracle's real game has "Enable Subtitles" false in its
    preferences (oracle subpref.txt; a setting saved on this PC - the port reads true, the
    default), which is why no real shot shows subtitles, the opening's either. It binds and reads
    each line as the port does (SubtitleBindDisplayAgent / SubtitleGetText at the same lines;
    16 shots over the close-up, recipesubs.txt). Comparisons with real shots should keep in mind
    that the real ones have no subtitles.
  - The camera behind it is not a difference either. Through the cut-scene cam_cutsceneChore
    matches within a few cm; afterwards cam_nav_GuybrushShipFrontLeft_WobbleAnim bobs (y 1.8 - 2.9)
    by LeChuckDemon's idle adv_demo_lechuckvoodoomonkeysfaceguybrush (its blocking moves the
    camera). That idle stood at 6.66 s at the real 8700 and at 14.17 s at the port's 4300 - the
    two runs started the dialog at different deck times (oracle lechuckidle.txt). Started at the
    port's 4075 (idle 6.67 s), the bob matches the real one on the real game's own clock (lows
    2.02 / 2.03 at 5.6 s, highs 2.85 / 2.86). So the real 0.9 s at the dialog's start is loading
    before the dialog's chore begins while the idles run on.
- **Every interaction of the ship runs without a script error.** tests/port/run_demo_items.lua runs
  the 47 non-cut-scene items of demo.dlg (use_* / combine_* / hint_*) one after another on the
  deck in one render_shot run, each to its end: 0 script errors. The one exchange without a chore
  (combine_cutlass_rootBeerFizzy, exchange 0) has no lines - the original's TimedText
  (DialogUI::DispTempSpokenText 0x2b08e4: a chore built from the lines, voice, subtitle) would
  have nothing to play, so finishing it at once is the same. The port's debug log now names such
  exchanges. Which items run (the others end at once: their conditions) depends on the
  inventory, as in the game.
- **The ship's interactions against the real game** (oracle allitems.txt: all 47 items in turn on
  the deck, at each one's start and end Guybrush's position, the camera, the mode; the real run got
  through 26 before the game stopped by itself). Same order of states in both: every item ends
  with Guybrush at the same place (cm) under the same camera, 20 of 26 within 0.05 s in length.
  The others: combine_cutlass_rootBeerFizzy +3.5 s, hint_defeatLeChuck +3.6 s, hint_soakSword
  +0.4 s in the real game are its loading stalls (3.85 / 3.66 / 0.48 s of frames over 80 ms
  inside them); use_cutlass_chuckThePlant's 0.58 m and use_breathMints_elaine's 0.4 s are the
  deck time: run alone and started at the same idle time (port 4075 for real 8700, see the
  camera above), Guybrush follows the real one within ~0.1 m (oracle useplant.txt) and the
  Elaine item is identical frame for frame (usemintselaine.txt). GetFrameNumber /
  EngineGetFrameNumber added (the oracle scripts use them; the game's scripts do not).
  - The oracle: two runs of tools/oracle_run.sh at once kill each other's game (it
    stops any running copy first) - check `tasklist | grep MonkeyIsland101` before a run.
  - The other 21 (oracle allitems2.txt, from use_cutlass_elaine on, from a fresh deck in both):
    18 end at the same place under the same camera within 0.2 s or a stall (use_monkeyCoffin
    +5 s real); use_cutlass_grog / _jacques / _leChuck end 0.7 m apart on LeChuck's ship (its
    rocking phase, deck time). **use_jacques: fixed.** The real Guybrush stays where he is
    (cam_nav_wobbleAnimation, cam_cutscene_shipPirateA for the line, back; oracle
    usejacques.txt, every 6 frames); the port's was put on the upper deck at (-0.83, 1.37, -8.40)
    by demo_use_jacques_e1_16.chore's "Guybrush blocking" (priority 100000, no blocks,
    contribution 1), whose Transform track has mFlags 0x4000101 where blocking tracks have
    0x4000100. Bit 0 is "off": the only other such tracks by the deck are obj_skydomeClouds'
    in demo_cs_demoend_e1_35 / demo_cs_demoendmarketing, keying the clouds to (0.27, 11.54,
    7.86) from 67.5 s - and in the real cs_demoEnd the clouds never go there (oracle
    demoendclouds.txt: local y -2.88, then 0 from ~80 s). Now blocking_track skips Transform
    values with bit 0 (TOMI_BLOCKING_FLAG1=1: as before; TOMI_BLOCKING_FLAG1_LOG=1 lists them):
    use_jacques matches the real one frame for frame, camera included; frames 700 / 1111 / 2400
    / 3300 / 4305 / 4800 pixel-identical; both item sweeps 0 script errors, use_jacques and
    use_leChuck now as the real ones.
  - Seen on the way, not changed: on the deck the real obj_skydomeClouds sits at local y -2.88
    (a quarter of obj_skydomeclouds_rotatestorm's -11.5); the port's alternates between that
    chore's -11.5 and obj_skydomeclouds_rotate's 0 (TOMI_POS_TRACE=obj_skydomeClouds), reading 0
    in Lua - the real game blends the two by weight.
- **The stall at the voodoo recipe (seen on the Vita: when guybrush clicks on the voodoo recipe the game stalls
  for a couple seconds) - the player's dialog now read ahead under the loading screen.** With the
  chores of demo.dlg already read ahead at the opening (DialogSystem::run, 770fd0c), the recipe's
  close-up still held one frame 233 ms on the PC (render_shot TOMI_SLOW_FRAMES=25: update / draw
  frames over 25 ms): examine.lua runs examine_voodooRecipe from guybrush.dlg, whose first run
  read its 123 chores / 488 animations then (196 ms on the PC; on the Vita: the 573 ms at the
  close-up). Now the first read-ahead (the opening's demo.dlg, under the loading screen) also
  reads the player's dialog (Game_GetPlayerDialog, called from the engine): "preload guybrush.dlg:
  123 chores, 488 animations" at frame 334; the close-up's frame 30 ms, the pick-up no frame over
  25 ms. Memory: ~1/5 of demo.dlg's read-ahead (488 against 2342 animations; that one +37 MB on the
  PC). DialogSystem::preload_dialog; no-preload.txt / TOMI_NO_PRELOAD=1 turns both off.
- **The pauses at the opening's end (on the Vita: 1138 + 1102 ms) - both gone on the PC.** At
  frame 3874 the port's update took 101 ms (render_shot --bench 3870, TOMI_SLOW_FRAMES): LeChuckDemon
  switches to his deck idle adv_demo_lechuckvoodoomonkeysfaceguybrush.chore (read then: it is named
  only in a script of demo.dlg, not as a chore of it) and the autosave is written. 1) The dialog
  read-ahead now also takes every "<name>.chore" in the .dlg file's text: demo.dlg 116 chores /
  2504 animations (was 113 / 2342); the frame's update 101 -> 38 ms. 2) SaveGame gathers and
  serializes on the frame (~2 ms) and writes on a thread of its own (plat_save_write_async: a Vita
  kernel thread at 0x10000110, a Windows thread on the PC; one write at a time - the next write, a
  read, a delete or a list waits; the quit and atexit wait too): the write itself took 140 ms on
  the PC (4.7 s once with the disk busy), ~1.1 s on the Vita. The file is byte for byte the
  same. Now no update frame over 20 ms from the opening's end on. TOMI_SAVE_SYNC=1: the write on the
  frame, as before.
- **Hitches at the first shot of an effect (on the Vita: 186 ms at game time 150.6 s and
  others at cuts).** The scene read-ahead (Renderer::preload_scene, under the loading screen)
  skipped hidden agents; the ones a shot shows later loaded at their first draw. TOMI_LATE_LOAD_LOG=1
  prints each mesh / texture load: over the opening after the read-ahead, the voodoo swirl (port
  frame 3214 = the Vita's 150.6 s), the lightning monkey, the title cards' Gelato pieces, the
  water splash and the coffin monkey's reflection map. Now the read-ahead also takes hidden agents
  whose "Runtime: Visible" a playing chore keys (World::chore_shows) and the reflection maps
  (mhEnvMap): 97 meshes instead of 74; late now only the water splash on the deck (shown by a
  chore that starts later) and a texture swap. All hidden agents would have been 176 (the PC's
  peak +39 MB); those of all chores read so far 171 - the dialog read-ahead reads nearly all of
  them. TOMI_PRELOAD_VISIBLE_ONLY=1: as before. Not yet explained in the Vita log: the 530 /
  547 ms frames at 233.2 / 401.5 s (left-stick walking, nothing else logged) and ~180 - 270 ms at
  a door click, the inventory's first opening and ui_joymouse.scene's opening.
- **The inventory's first opening (on the Vita: 266 ms at 349.7 s) - read ahead now.** The scene
  read-ahead ran only for scenes being drawn: the hidden ones (ui_inventory, ui_examine, the title
  cards' and chapter screen's) loaded all their meshes and textures at their first showing - the
  inventory 15 in one frame, 387 ms on the PC (TOMI_LATE_LOAD_LOG). Now Renderer::preload_hidden,
  called after each frame's drawing (game_main, render_shot's --scan), reads one hidden scene at a
  time within the same frame budget (TOMI_PRELOAD_MS, 10 ms). The inventory opened at 4300 now loads
  only its item icon and the two item textures put on at opening; no frame over 40 ms. The menu's
  meshes count too but were loaded at the main menu already. TOMI_NO_PRELOAD_HIDDEN=1: off.
  - Tools: render_shot's --scan with TOMI_SCAN_FROM=<frame> draws only from that frame (bone logs
    of a stretch without the whole opening); TOMI_WALKCLOCK_LOG=<agent> prints the walk clock.
- **Vita r54 / r54f (9f11f9a: big poses split; sha256 dfc890fa...): no gain.** 70-100 s 47.6 fps
  (r53 47.9), 55-110 s 45.5; timers 45.6 / 43.8; "pose jobs" 3.2 ms. After the loading screen 3
  frames over 100 ms, none over 200 (r53: 7 / 2). The pieces per frame stayed 9: no pose was split.
  On the PC the longest whole poses are 5 - 9 layers x 97 - 113 bones, and they run outside the
  after-list batch: agents hanging on a bone (the monkey in LeChuck's hand, Elaine's rope) need the
  parent's pose mid-list, and all poses so far were mixed whole there (run_all) while the main
  thread waited. Now that batch is built the same way (574561f, timed as "pose jobs mid-list"). The
  main thread also mixes a parent inline when it has no pose yet ("anim mix", ~1 ms).
- **Vita r55 (574561f; sha256 6db7bc4e...): froze** at game time 57.9 s (seen on the Vita;
  the log stops but for the sound's peaks). The split poses' pieces waited for earlier pieces with
  jobs_wait, which takes other pieces meanwhile: a helper inside a mixing piece's wait could take
  that pose's finishing piece, which waits for the mixing piece it interrupted - on the same
  thread. Now jobs_wait_done (only waits; earlier pieces are always taken, so it ends). The PC has
  no helpers (pieces in order), so it never showed there. Afterwards another app was
  open on the Vita - not touched.
- **Vita r56 (73ebd52: pieces only wait; sha256 6da16455...): no freeze** - the opening ran to game
  time 114 s; pictures right; no crash. 70-100 s 48.0 fps, 55-110 s 45.1 (r54 47.6 / 45.5). After
  the loading screen 2 frames over 200 ms (222, 372). The wait moved: "pose jobs mid-list" 3.0 ms,
  the batch after the list no longer among the top costs - even split, the mid-list poses keep the
  main thread waiting ~3 ms (the helpers' share there not yet measured).
- **Vita r56f (the same build, fine timers): no freeze (to 118 s); 70-100 s 43.9 fps.** "pose jobs
  mid-list" 2.8 ms; helpers busy ~1.5 ms each a frame; 8.4 pieces a frame. The longest whole pose in
  some stretches: 1 layer, 6 bones, 2 - 4 ms - not mixing but the helper paused: the sound's thread
  (plat_audio, priority 0x100000F0, above the helpers' 0x10000100) is on core 2 with a helper, and
  mixes and decodes there; the update thread shared cores 1 - 2 too. Now (old-cores.txt: as before)
  helpers on cores 1 and 3, the update on core 2 with the sound, the drawing on core 0.
- **Vita r57 / r57o (85664cb: helpers on cores 1 and 3, the update on core 2; r57o the same build
  with old-cores.txt): no gain - reverted.** The fixed 70 - 100 s window misleads here: the opening
  started at game time 26 in r57 but 38 in r57o (New Game is tapped at a fixed wall time). Aligned to
  the loading screen's end (t0; tmp/vita/fpsalign.sh): t0+15..45 s / t0+0..55 s - r57 47.3 / 49.5,
  r57o 46.4 / 48.9, r56 48.6 / 51.5, r50 - r54 49.0 - 49.2 / 51.5 - 51.8, r48 - r49 46.2 - 46.5 /
  49.6. Two helpers made the posing wait grow (3.7 ms); both runs of the day ~2 fps under r56 for
  reasons not in the layout. (r48 - r56 all started at 26 - 27 s: their 70 - 100 s figures stand.)
- **Vita r58 (2d101ee: mid-list only the poses the set-aside agents need; sha256 512c7e37...): no
  gain.** Aligned (t0 27): 48.6 / 51.1 fps (r56 48.6 / 51.5). "pose jobs mid-list" 3.0 -> 2.3 ms,
  but the rest of the list grew by as much (draw items 10.8 -> 11.7); one 473 ms frame; no crash.
  The timer run r58f did not happen: another app was opened during it - and the runner
  then stopped without removing its switch file: fine-timers.txt stayed in ux0:data/tomi_pc (most
  likely also the unexplained one before r46). tmp/vita/run_pc.sh now removes its switch files and
  restores keep-awake when another app opens mid-run (the other app left alone).
- **Vita r58f (the same build, fine timers; the leftover fine-timers.txt removed by this run's
  clean-up):** aligned (t0 31) 48.1 / 50.2 fps (r56f 48.4 / 50.7). "pose jobs mid-list" 1.8 -> 1.3
  ms, but "dl parts" 1.6 -> 2.6 and draw items 9.0 -> 9.6: the time moved, not gone. At t0+15..45 s
  the main thread's frame is ~20 ms: draw items 9.6 (parts 2.6, skinning 2.2, placement 1.7,
  mid-list poses 1.3, setup 0.7), draw calls 5.2 (collect 1.6, submit 2.4), the copy 1.0, lights
  0.9, GPU sync 0.7. The posing cuts have reached their end; 60 fps needs the drawing's own work cut.
- **Vita r59 / r59f (HEAD 72a896d: undrawn parents' poses queued into the mid-list batch, with
  563290d's stars fix; sha256 94c9da20...): no gain.** Aligned: r59 (t0 26) 48.3 / 51.1 fps (r58
  48.6 / 51.1), r59f (t0 26) 47.9 / 49.9 (r58f 48.1 / 50.2). No crash, screenshots right. Timers at
  t0+15..45 s against r58f: "dl placement" 1.7 -> 0.4 ms and skinning 2.2 -> 1.2, but "pose jobs
  mid-list" 1.3 -> 2.6 (the main thread now waits for those poses there); draw items 9.6 -> 9.4.
  The helper cores, not the main one, are now the limit for the poses.
- **Drawing: texture-table lookups shared (6c820fa).** The slow stretch of the opening is the deck
  with Elaine on the mast (t0+32..46 s, 32 - 37 fps, draw ~30 ms): there "dl parts" was 5.7 ms a
  frame. The two pirate ships, the barrels, cannons and cloud domes share meshes, and each part's
  record of its texture-table entry kept one agent: ~230 lookups a frame (a lower-cased key built,
  two std::map finds). Agents with no "<agent>|" entries of their own now share one entry per part
  (by the table's size, as before); the override fingerprint is made once per agent; the draw list
  is reserved at its peak. PC: lookups at frame 2600 631 -> 77; 10 frames identical; --scan 30 two
  runs identical (4230 - 4620 vary run to run in the old way too: LeChuck).
- **Vita r60 / r60f (6c820fa; sha256 2f51ffc1...):** aligned r60 (t0 27) 47.9 / 51.3 fps, r60f (t0
  26) 48.4 / 51.1 (r59 48.3 / 51.1, r59f 47.9 / 49.9). On the deck (game time 58 - 72 s) 37.4 fps
  (r59f 35.9). At 67 s: table lookups 227 -> 8 a frame, "dl parts" 5.7 -> 2.0 ms - but "pose jobs
  mid-list" 3.9 -> 5.1 ms: the main core now waits longer for the helpers' poses. In this shot the
  posing on the helper cores is the limit.
- **Posing: keys by halving, tracks once per clip (a6950dd).** sample() searched each track from its
  first key (17.7 keys read per lookup over the opening, PC; tracks up to 265 keys): now upper_bound
  for tracks in time order (1.2); each bone's track pointer cached per skeleton and clip instead of
  a std::map find per bone and layer. fine-timers.txt logs the batch pieces by kind. PC: 10 frames and
  the opening's 28-point bone log identical to the old way.
- **Vita r61 / r61f (a6950dd; sha256 6334fcb1...):** aligned r61 (t0 26) 49.0 / 51.6 fps, r61f 48.5 /
  51.2 (r60 47.9 / 51.3, r60f 48.4 / 51.1); the deck (game time 58 - 72 s) 38.3 fps (r60f 37.4); "pose
  jobs mid-list" at 67 s 5.1 -> 3.0 ms a frame. The pieces on the deck, per frame summed over the
  threads: whole poses ~3 ms, reading keys 2.5 - 5, mixing 1 - 1.5, finishing 0.25, palettes 0.4,
  waiting for needed pieces 1.5 - 8 (the chain read -> mix -> finish -> palette). Single pieces still
  take 17 - 46 ms now and then (whole poses of 44 bones; in those windows every kind is slow: the
  cores taken by something else). Reading keys is still the biggest part: halving costs the Vita a
  memory fetch per step.
- **Posing: each track remembers its last keys (this commit).** A clip moves on about a key a frame:
  the keys the last sample used and the next pair are checked first (k[i] <= t < k[i + 1], so the same
  pair), halving only when neither holds. TOMI_KEY_NO_HINT=1: halving only. PC: 10 frames and the
  bone log identical.
- **Vita r62 / r62f (f43cdb0 with b93a245; sha256 df42abc1...): no real change.** Aligned r62 (t0 27)
  49.2 / 52.1 fps, r62f 48.7 / 51.2 (r61 49.0 / 51.6, r61f 48.5 / 51.2); the deck 39.7 plain, 37.9
  with timers (r61f 38.3). Pieces on the deck per frame (62 - 70 s, summed over threads): reading keys
  2.5 ms (r61f 2.6), whole 2.7, mix 1.0, finish 0.4, palettes 0.6, waiting 4.0. So the key search was
  not what reading costs: it is the samples themselves (two keys, the track, the bone: memory fetches,
  then a normalise each - ~1.3 us a sample). At 67 s the main core's frame (~29 ms): draw calls 13.8
  (submit 5.5, collect 4.0, GPU sync 3.5), draw items 11.8 (mid-list wait 3.2, parts 2.1, skinning
  2.1), chores 6.1, idles 3.1.
- **Drawing: shader variants without the bone palette (d79652e).** On the deck the glDrawElements
  calls alone were 3.5 ms a frame (~10 us a draw, ~360 draws). The scene shader's palette (2 x 160
  vec4, ~5 KB) is in every variant, and the draws not skinned (about three quarters) went with it:
  three more variants are built with TT_NO_SKIN and used for draws without a palette.
  TOMI_SKIN_IN_ALL / skin-in-all.txt: as before. PC: frames identical (4600 varies run to run).
- **Vita r63 / r63f (d79652e; sha256 79b25234...): a gain.** Aligned r63 (t0 24) 49.7 / 52.9 fps,
  r63f (t0 23) 49.7 / 52.4 (r62 49.2 / 52.1, r62f 48.7 / 51.2). The deck aligned (t0+32..46 s): r63
  41.9 fps, r63f 40.5 (r62 40.2, r62f 37.9, r61 38.5). "ds draw calls" there 3.5 -> 2.6 ms a frame,
  "draw submit" 5.5 -> 4.5. (The opening started at game time 23 - 24 here, 26 - 27 before: deck
  figures at fixed game times are 3 s off; compared from t0.) So vitaGL sends a program's whole
  uniform set with each draw: the per-draw values are what to keep small.
- **Drawing: palette 160 -> 112, a 16-bone variant (4ba7c8a).** The opening's skinned meshes have
  at most 108 bones (LeChuck 108, Guybrush 98, Elaine 93, the monkeys 90 / 41); sails, cannons,
  flag, waves, Elaine's rope 3 - 11 (variants 6 - 8, 16 bones). TOMI_GPU_BONES=160 /
  TOMI_ONE_PALETTE: as before. PC: frames identical to the old way.
- **Vita r64 / r64f (4ba7c8a with b4a0dd1, its missing <cstring> added in the build copy; sha256
  aa47950c...): no gain.** Aligned r64 (t0 22) 49.2 / 52.4 fps, r64f (t0 18) 49.5 / 52.1 (r63 49.7 /
  52.9, r63f 49.7 / 52.4); the deck (t0+32..46 s) 42.1 / 39.8 (41.9 / 40.5). There "ds draw calls"
  2.1 -> 1.8 ms, the rest the same: the skinned draws are few (~100 of ~360). Characters right in
  the screenshots. At the deck the main core's frame is now ~24 ms: draw calls 10.7 (GPU sync 3.5,
  submit 3.5, collect 3.1), draw items 10.5.
- **The GPU on the deck now (aa47950c, gpu-time.txt: the main thread waits
  for the GPU after each frame - "GPU frame" is the GPU work left once the main thread has sent
  it all; the frame rate drops with the wait).** tmp/vita/gpu_tests3.sh, one group left out per run
  (skip-agents.txt), means by stretch from the loading screen's end (t0):
  | left out | t0+15..30 | t0+30..46 (deck) | t0+46..60 |
  |---|---|---|---|
  | nothing | 5.2 ms | 16.5 ms | 13.4 ms |
  | rain (fx_sphererain1 - 6) | 4.9 | 12.4 | 10.2 |
  | sky and cloud domes | 5.2 | 14.9 | 12.6 |
  | mist bands (smokewave) | 4.7 | 15.7 | 13.2 |
  | ocean surface | 4.2 | 16.2 | 13.4 |
  | corner vignette | 4.5 | 15.9 | 13.1 |
  On the deck the rain is ~4 ms of the GPU's frame, the domes ~1.6, the mist, ocean and vignette
  under 1 each; ~9 ms is the rest (the ship, the characters). With the main thread's ~21 ms of
  its own work there, the deck's GPU frame is ~20 ms: both sides have to shrink for 60 fps there.
  The clocks are at their highest already (ARM 444, GPU 222, bus 222, GPU bus 166).
- **The rain at half size (try lighter rain; 78ce49a, rain-half.txt, off by default).**
  HalfLayer: the six rain spheres' draws into a target of half the width and height, added back
  (additive anyway); that target has no depth. PC: mean difference 0.2 - 0.45 of 255, under 0.1 % of
  pixels more than 8 (streaks a little softer; faint streaks over LeChuck's hat at 3200).
  - **Vita r65 (f3adb7fa, rain-half.txt): faster but wrong.** 51.0 / 53.7 fps (r64 49.2 / 52.4), the
    deck 44.8 (41.9), "GPU sync" there 3.1 -> 0.9 ms - but a pale haze over every shot: on the Vita
    a switch of the drawing target in the middle of the scene lost the scene's depth, and the mist
    and cloud layers after the rain covered everything.
  - **Fix (a465dea):** the rain goes to the half-size target first (pass -1, cleared by a black
    quad), the picture's depth is cleared again (nothing drawn yet), and the target is added once at
    the first rain draw's place - no switch in the middle of the scene. PC as before.
  - **Vita r66 (1097bd20, with the latest walking.cpp; rain-half.txt):** 52.0 / 54.3 fps, the deck (t0+30..
    46 s) 47.0 (r64 41.9), t0+46..60 51.8 (52.0). The haze is gone; colours right. But the ssh
    screenshots show many black horizontal bands in every shot (r64: hardly any) - tearing of the
    capture or on the screen, to be seen on the Vita itself. The timer run r66f stayed on the main
    menu (the New Game tap missed; 42 fps there, "GPU sync" 20 ms a frame - the menu).
  - **Looked at on the Vita (716cab0):** no bands on the screen itself - the capture; the half-size rain
    is the Vita's default now (rain-full.txt: the full rain; the PC keeps the full rain).
- **Free play on the Vita (d01703f1, ~20 min): the orange patch after the explosion** - the
  credits' flight swaps Guybrush's hand to "sk20_guybrush_handPox.d3dtx." (a trailing dot in the
  chore data), not found, drawn untextured; keyed names now lose trailing dots and spaces (6c810ee).
- **The beach's chapter card at 10 fps, the ambient loops jumping:** "dialog" in the update grew over
  the session - 0 ms at the start, ~7 after the deck, 73 ms on the card (play log
  tmp/vita/play/play_log2.txt). Finished controllers stay in World::controllers_ (every sound is one:
  ~830 by then) and the subtitles looked each one up by a search through the list. Now
  find_controller(id) keeps each id's place, checked at every use (TOMI_CTL_SEARCH=1: searched). PC
  with 885 controllers (800 sounds started by a script, then LoadScript('Beach.lua')): dialog 0.5 ->
  0.2 ms, update 1.40 -> 0.94; 10 frames identical. The PC's 0.5 ms does not explain the Vita's 73,
  so the dialog system logs what it holds every 600 calls ("dialog system: running, pending, chore
  links, subtitles, controllers seen, controllers"). Both landed in fd6f387.
  - **The cause found (on the Vita the card "never leaves", log tmp/vita/play/play_log4.txt):** the new
    count line showed the controllers growing on the card from 857 to 4507 in four minutes, and
    chores 28 ms, chore props 24, idles 22, the copy 16 a frame. The PC with a log of every new
    controller (LoadScript('Beach.lua') from the opening): fx_infectedhand_1 - 4 about 18 a second -
    Guybrush's pox hand (episode.lua: FXContainer_Add(guybrush, 'fx_infectedhand_container');
    fxcontainer.lua plays a random chore per FX agent, then Sleep(RangeRandom(0, 0.2))). The real
    engine frees finished controllers; the port kept them all. Now World::drop_finished removes
    those stopped for over 2 s and the scripts' objects for them stop resolving (37cd362,
    TOMI_KEEP_CONTROLLERS=1: kept). PC beach card: 65 controllers instead of 1583, update 1.61 ->
    0.96 ms.
- **ControllerFadeTo's arguments (9788c33):** the scripts call (controller, time, value [, pause])
  (episode.lua's random ambience fades, sound.lua's music pause / resume); the port read value and
  time swapped. Music / ambience controllers now loop with their sound. The deck's missing music is
  not explained yet: prologue.lua pauses the music before the opening and no opening script resumes
  it, yet a YouTube playthrough has music there - an oracle probe is written
  (tests/oracle/deckmusic.txt, lines 513 characters: to shorten before a run).
  - **The deck's music found (6809475):** the oracle (deckmusic.txt) - during the opening the music
    controller is paused at 0.01, "Sound - Pause Music" true; when demo_cs_demoopening ends the key
    goes false and within a second the music is at 1.0 and plays on. The port set the key false too,
    but its key callbacks passed the key as a Symbol object, and sound.lua's
    Sound_OnPropertyChanged compares it with the string "Sound - Pause Music": never equal, so
    Sound_PauseMusic(false) never ran. Callbacks now get the key's name when known
    (TOMI_CALLBACK_KEY_SYMBOL=1: as before). PC: the music at 1.0 from frame ~3880, as the real game.
  - Oracle runs started side by side break each other (oracle_run.sh kills a running game first): a
    tmp/oracle/LOCK file (the runner's name inside) while a run goes; others wait.
## 2026-12-16: the wiki (docs/wiki)
- A wiki of what was learned was written. docs/wiki/ has 13 chapters plus an index (~2,150
  lines): the project and its rules, how Telltale Tool works, the data formats, reverse-engineering
  methods, checking against the real game, ToMI chapter 1 specifics, porting to the Vita, the speed
  work run by run, working on the real Vita, mistakes and lessons, tips, a switches reference and a
  glossary. Written from this log, docs/ and the tools; plain words, no game data or original code.

## 2026-12-16: the wiki brought up to date

docs/wiki gained what was found since 61306d0: nested chores' blocking and the rain's placement,
the chance-driven ripple / glow balls / rock island, the deck's extra real draws explained, the
softness causes ruled out, r59-r64 with the shared texture lookups and the palette-free shader
variants (vitaGL sends a program's whole uniform set per draw), the Vita build break from a
missing header and the check that never ran, new switches.
- Wiki: the rain's chore-over-script fix (7fa634d) added to chapters 2, 6 and 11.
- Wiki: walking to the nearest walkable point (a86dece) and the deck's GPU budget (246a8fc) added.
- **The Vita log of a play-through (log of 2026-12-16, build 19:41, rain-half on; tmp/vita/play-dec16/log.txt).**
  12 min of play; 72 long frames. Three kinds:
  - After loading the ship (game time 110.0 - 110.9 s): 7 s of 100 - 700 ms frames (one of 5.9 s)
    while the scene's meshes and textures come in, with the ambience jumping ("sound drift").
  - First use of an interaction's chore: 1290 ms at the monkey coffin (that second: pose layers
    110 ms, chore apply 107 ms per frame - its animations read from the archive then), 681 + 573 ms
    at the recipe and its close-up, 1138 + 1102 ms at the opening's end (LeChuck's next chore and
    the autosave being written). The real PC game stalls too (971 ms at the recipe), the Vita longer.
  - The deck's own rate in free play: 36.5 fps on average, 30 - 39 for 333 of 460 s (r66's fixed
    opening views: 47) - frames alternating between one and two refreshes. There the drawing is
    ~29 ms a frame: draw calls 16.8 (GPU sync 7.0), draw items 10.1, with up to 466 draws in some
    views.
- Wiki: turn dampen and the walk clock, AgentAttachToNode, the recipe and stairs matching, half-size rain (r65/r66, the Vita's mid-scene target lesson), free-play stutters and speed, new switches.
- **Left-stick walking went one way only on the Vita (build 1097bd20) - fixed.**
  InputSystem::queue took a negative x or y as "no position: use the cursor's", and the left stick's
  event 1024 carries its direction (-1 .. 1): left and down became the cursor's positive position, so
  every push but up / right walked Guybrush the same way. The "no position" mark is NaN now (the
  default; InputMapperQueueEvent passes it). render_shot's TOMI_STICK=from:to:x:y[;...] queues the
  stick as the Vita build does: right, left, up and down now each walk Guybrush his own way on the
  deck (and they did not before). Not from the walking changes (a86dece, 5343424, 7fa634d): with
  the direction set directly the stick walked right in all of them.
- **LeChuck "in front of the camera" (same build): the inventory tab, after the recipe's
  close-up failed.** The Vita screenshots show the inventory's gold scroll edge huge at the right,
  and the Vita log has examine.lua:142 failing at 332 s (the recipe's close-up). A PC run with
  that failure showed the same giant tab; with the thread fix (cb6a039) the close-up shows and the
  tab does not. Not from 7fa634d (a run with TOMI_SCRIPTS_WIN=1: the same picture).
- **Stutter fixes to try on the Vita.**
  - 3 (finish the ship's loading under the loading screen): already so - in that log the
    loading screen stayed up from 128.7 to 148.8 s, and the 0.1 - 5.9 s frames at 140 - 148 s were
    behind it (the ship's 74 meshes and textures, 7.4 s). Nothing to change; only its length.
  - 2 (actions' animations read ahead): DialogSystem::run, the first time a dialog resource runs,
    reads every chore it names into the caches its first play would fill - World::preload_chore:
    chore_data, load_chore_anims, its .anm clips (load_clip) and nested chores (depth 3), look-ats.
    demo.dlg (started by the opening, under the loading screen): 113 chores, 2342 animations, 710 ms
    on the PC; a later use (the monkey coffin) reads nothing new. PC peak memory 646 MB against 609
    (+37 MB) - the Vita's margin is to be seen (vitaGL RAM free ~58 MB at the deck). no-preload.txt
    / TOMI_NO_PRELOAD=1: off.
  - 1 (an even 30 when it cannot keep up): fps-auto.txt / TOMI_FPS_AUTO - 60 while the game keeps
    up; down to every second refresh after two seconds under 45 fps; back to 60 when the frames' own
    work (the drawing before the present, the update) stays under 13 ms for 3 s, that wait doubling
    (to 60 s) whenever it had to come down again within 10 s. Off by default; fps30.txt is the
    fixed 30.
- **The inventory never showed (on the Vita) - fixed.**
  ThreadStart(Inventory_Open) on the deck: the real game draws the scroll with the items (oracle
  invopen.txt), the port nothing - ui_inventory stayed hidden. inventory.lua:627 hides it at the
  scene start in both games; in the real one it shows again in the frame ui.lua's tab thread plays
  ui_inventory_rollreveal_on.chore (8339, the oracle's parked cursor over the tab; oracle
  invhidden.txt, invhidden2.txt), which keys "Runtime: Visible" true on the scene's own agent
  ui_inventory.scene (ui_inventory_open.chore does too). SceneHide hides that agent as well in the
  real game (1262: scene hidden, its agent hidden, "Runtime: Visible" false); the port hid the scene
  only, so the key changed nothing and the scene stayed hidden. Now SceneHide also hides / shows
  the scene's agent (set_agent_hidden, which sets the scene's flag). The open inventory matches the
  real shot, with or without the tab hovered first. Frames 200 - 4305 unchanged.
  TOMI_SCENEHIDE_SCENE_ONLY=1: the old way; TOMI_SCENE_HIDE_LOG=1 logs scene hides.
- **Vita buttons mapped onto the PC input maps' keys (a dump of the .imap files is in tmp/snap/imapdump.txt).** The PC
  build binds no pad button to "use" (objects are used by clicking them: the touch screen), and the
  Vita sent only Enter / Esc / I / arrows. Now (plat_vita_gl.c): START Esc (menu), SELECT / TRIANGLE
  I (inventory), CROSS Enter (choose in dialogs, inventory, menu), SQUARE E (examine the inventory
  item), L C (combine) and F4 (the hotspots while held), R Shift (run while held), CIRCLE the right
  mouse button at the last touch (look at what is there; drop the item in hand), d-pad arrows.
  PC check: E queued with the inventory open runs Inventory_OnButtonExamine (its item chore).
  Not yet seen on the Vita. Free-play "use" with a button would be new (the PC has none) - still to
  be decided.


## 2026-12-16: a Frame Rate choice in the Settings menu (Auto, 30, 60)

- **Settings > Graphics has a "Frame Rate" row** (ec57178). The page's "Graphics Quality" row did
  nothing in the port (RenderGetQualityLevels: none), so its label, number and two arrows now show
  and step Auto / 30 / 60 (round). The game's scripts are not changed: as menusettings.lua loads,
  the port's own few lines of Lua (engine/script/port_menu.cpp) wrap its MenuSettings - the row is
  shown again after the menu's own handlers (its Refresh writes the quality number back). No new
  globals. TOMI_NO_PORT_MENU=1: the game's menu as it is.
  - **Auto**: 60 while the game keeps up; an even 30 (every second refresh) after two seconds in a
    row under 45 fps; back to 60 once the frames' own work stays under 13 ms for a while - 3 s the
    first time, doubling on every later drop, to 60 s (before: it doubled only when it came back
    down within 10 s). **30**: every second refresh, a steady 30. **60**: every refresh (60 at most).
  - A new choice applies from the next frame ("frame rate: X (target N frames a second; game time
    T s)" in the log) and is kept in the save folder as port-framerate.txt ("auto", "30", "60"; the
    Vita: ux0:data/TOMI00001_pc); the first line at start says which. No file: 60 (as before).
    fps30.txt / fps-auto.txt (TOMI_FPS_AUTO) in the data folder still choose for one run (the
    remembered choice stays; the menu can still change it).
  - TOMI_AUTORUN=<path from the data folder>: an autorun file elsewhere (PC tests leave the shared
    data folder alone).
- PC (PC data, tomi.exe): the row reads "Frame Rate  < 60 >"; Up -> Auto (fps 57), Up -> 30 (fps
  29 - 32 the next seconds), Down -> Auto (56 - 58); the page left and opened again still shows
  Auto; a restart with "30" saved starts at "frame rate: 30" (fps 29 - 30); TOMI_FPS_AUTO=1 starts
  at Auto and leaves the saved file alone. render_shot of the opening (frames 1650, 1900, 2400,
  PC data) with and without the menu hook: the pictures byte-identical.
- **The sword vanished at the grog barrel (seen on the Vita) - animations' "Runtime: Visible" keys.**
  oracle swordgrog.txt: ChorePlay('demo_use_cutlass_grog_e1_40.chore') on the deck, obj_swordEnchanted
  every 10 frames: the real sword is hidden until ~3.0 s, then shown to the end; the port's stayed
  hidden. No script shows it and no chore keys it: obj_swordEnchanted_sk20_guybrushHoldSword_reveal
  .anm (in the nested sk20_guybrushholdsword_reveal.chore, block from 2.65 s) has a
  CompressedKeys<bool> "Runtime: Visible" track - off at 0, on from 0.33 s - and the port read only
  the animations' transform tracks. Now load_clip keeps such tracks (AnimClip::bools), and
  apply_chore sets an agent's visibility from the highest-priority animation in play that keys it
  (chore_layers' layers, at their times; only for agents a clip of the chore keys it for). The sword
  now shows from ~3.0 s and stays, as the real one. Frames 700 - 4305 unchanged.
  TOMI_NO_ANIM_VISIBLE=1: off.

- Wiki: Vita buttons, the inventory / sword / hand / stick fixes, dialog read-ahead and the Frame Rate menu, controllers kept, the oracle's subtitles off (up to dbc4e3f).

## 2026-12-16: an FPS Counter choice in the Settings menu

- **Settings > Graphics: the Resolution row is "FPS Counter" now**. The row's list of
  display modes (empty in the port: the Vita has one screen) is hidden; its Apply button, moved up to
  the Full Screen button's height, shows On / Off and switches the frame counter in the corner.
  Same way as the Frame Rate row (engine/script/port_menu.cpp, the port's Lua after
  menusettings.lua; the list hidden again after each of the menu's own handlers, which show it).
  (The button's shadow is attached to the button: moving both moved the shadow twice - a dark box
  beside the title; only an unattached shadow is moved now.)
- Remembered in the save folder as port-fpscounter.txt ("on" / "off"); none: on (as before).
  fps-hide.txt in the data folder still hides it for one run (the menu can turn it back on).
- PC (PC data): the page shows "FPS Counter  [On]" beside Full Screen, the list gone; a press:
  "fps counter: off (Settings, remembered)", the button "Off"; the page left and opened again: Off,
  the list still hidden; a restart starts with Off, a press turns it on. The opening's frames 1650,
  1900, 2400 (render_shot, PC data) with and without the menu hook: byte-identical. The Vita build
  compiles; not run on the Vita yet.

## 2026-12-16: a Depth of Field choice in the Settings menu

- **Settings > Graphics: the Full Screen row is "Depth of Field" now** - On (slow) / Off. Full
  Screen did nothing in the port (the Vita has one screen, the PC window stays as it is). Same way
  as the other two rows (engine/script/port_menu.cpp). The button says "On (slow)" because on the
  Vita it costs most of the frame rate (r53d: the opening 48 -> 14 fps, GPU-bound).
- A new choice applies from the next frame ("depth of field on / off (game time T s)" in the log)
  and is kept as port-dof.txt in the save folder; none: the platform's default as before (PC on,
  Vita off). dof-on.txt / dof-off.txt in the data folder still decide for one run.
- **The Telltale card blank with depth of field on (r53d), not solved - a lead.** The "DXT5 upload
  512x1024 level 0: GL error 0x500" there was probably not the upload's own error: DepthOfField::
  make_targets asks for a GL_DEPTH_COMPONENT24 depth target first (likely unknown to vitaGL:
  GL_INVALID_ENUM = 0x500, read and handled), then the unsized format; an error from that second
  call was left for the next glGetError - the next texture upload's check. The error is cleared
  now, and one line says which depth target was made ("depth of field: depth target WxH unsized
  (sized: GL error 0x.., unsized: 0x..)"). The upload's warning only logs (the texture is kept), so
  the blank card itself has another cause still to find - the next Vita run with depth of field on
  shows the new line and whether the card is still blank.
- PC (PC data): the page shows "Depth of Field  [On (slow)]"; a press: "depth of field off (game
  time 17 s)", "Off"; a restart starts with it off, a press turns it on again. Opening frames 1650 and
  2400 (render_shot) with and without the menu hook byte-identical (and 2400 equal to the last
  check's). The Vita build compiles; not run on the Vita yet.
- **What else the animations key (meta_check -anmprops: every .anm value that is not a bone track,
  by type and name).** Besides bones: "Runtime: Visible" (CompressedKeys<bool>, 111 animations -
  applied since dbc4e3f), "Field of View" (CompressedKeys<float> or one float, the 72 camera
  animations), the stride / relativeNode vectors, phonemes, and two bool names in the parrot's
  (sk37) gestures not identified. Of the camera animations 71 hold 49.13 deg (the cameras' own
  value); cam_cutscene_sk20_action_desingeinjectpoxhandgrog.anm holds 35.49 for its 5.7 s (De Singe
  and the pox, later in Ch. 1). Now load_clip keeps float tracks too (AnimClip::floats, linear between
  keys) and the animation-property pass of apply_chore sets a camera's field of view from the
  highest-priority animation in play that keys it. That shot (its chore played on the deck with its
  camera pushed) narrows to 35.5 deg; the opening's frames unchanged (one pixel at 2770: 49.1343
  against 49.134342). Not compared with the real game (the shot is in another scene).
  TOMI_NO_ANIM_VISIBLE=1: both off.

- Wiki: the fade argument order, music paused on the deck, fixed cameras, Field of View in animations, the 47 interactions, the three Settings rows, the leftover GL error (up to 9788c33).

## 2026-12-16: the "blank Telltale card" with depth of field on the Vita (r53d) - not a fault

- **The card was not blank.** r53d's first screenshot (tmp/vita/r53d/s01.png) shows the Telltale card
  with its paper texture and logo, caught at the end of its shot - the camera turning up to the sky,
  the card leaving at the bottom right. r53 (the same build without depth of field) caught it centred.
  The two runs' screenshots are simply a few seconds apart: r53d's second shot already has LeChuck's
  "At last, my victory is at hand!" under "Deep in the Caribbean", r53's not yet. The logo has no green
  glow in either: glow is off on the Vita (glow-on.txt).
- On the PC the card with depth of field on (TOMI_DOF=1, render_shot frame 1000, PC data) matches the
  picture without it (tmp/fpsprobe/card/). A PC test of a guess - the Vita ignoring the colour mask
  that keeps see-through draws from overwriting the blur amount in the alpha channel - blurs the card
  but does not blank it; nothing in the Vita pictures shows that blur, so it was not taken further
  (and the test switch removed).
- The "DXT5 upload 512x1024 level 0: GL error 0x500" of that run came 1 s after the depth of field's
  targets were first made (at the main menu, cam_menu, 20.2 s; the upload at 21.2 s), consistent with
  the left-over error from the depth target's fallback, cleared since 4d979fd.
- To see it on the Vita (on a real Vita run): Settings > Graphics > Depth of Field On, New
  Game; the log's "depth of field: depth target WxH unsized (sized: ..., unsized: ...)" line, no "DXT5
  upload ... 0x500", and a screenshot ~2 s after "loading screen: off" shows the card.
- **Running "glided" (on the Vita: holding R) - fixed.** Game_OnButtonRun sets "Walk Animation -
  Forward" to "Player - Run Anim" and the speed scale to "Player - Run Speed" (1.5). On the deck the
  run animation is the bare sk20_move_guybrushwalkdeterminedship.anm (walking: the chore of the same
  name). The real game runs at ~2.3 m/s there (oracle rundeck.txt), the port 2.4 - the speed was
  right. But the renderer pushed a bare forward animation at priority 0, under the idle's weight
  shift (2), so the legs stood while he moved (ankle_L flat at 0.12 m over 20 frames). The original
  plays a bare one on its own controller above the idle's (WalkAnimator::SetForwardAnimation
  0x274228: ApplyAnimation on a controller of its own priority); now it ranks above every idle
  resource. Running steps (the cycle 1.2 - 1.4 x faster); walking and frames 1111 - 4800 unchanged.
  TOMI_BARE_FORWARD_PRIO0=1: the old way. Also: load_clip now reads KeyframedValue<Transform>
  tracks (the real run, sk20_move_guybrushrun.anm, is made of them alone; its relativeNode a
  constant 3.2 - the stride), and TOMI_WALKCLOCK_LOG names the forward value and clip.


## 2026-12-16: the game's own settings are kept between launches (prefs.prop)

- **The settings menu's changes were lost at every start.** The menu's Exit calls
  Save(GetPreferences()) when something changed (menusettings.lua: mbChanged), but the port's Save
  was a stub, and nothing read a saved prefs.prop - so music / voice / sound volume, subtitles,
  pop-up text and the hint level went back to the defaults (prefs_*.prop) each launch.
- Now Save of the preferences writes their own keys (the ones the game set over the prefs_*.prop
  defaults) to the save folder as prefs.prop, in the port's save-game format (TOMISAVE, the script
  field "<preferences>"; save/save_load.cpp save_preferences); the game program reads it back
  right after ScriptManager::initialize, before the project script (load_preferences). The Vita:
  ux0:data/TOMI00001_pc/prefs.prop (PC data). The test programs (render_shot, script_run) do not read
  it, so their pictures and logs do not depend on a saved file; the opening calls no Save of the
  preferences ("preferences:" 0 times to frame 2400). Other sets' Save stays a stub.
- PC (PC data, tomi.exe): Enable Subtitles true -> false and Volume Music 1 -> 0.9 in the menu, Exit:
  "preferences: 9 keys saved (prefs.prop)"; the next start: "preferences: 9 keys read", subtitles
  false, music 0.9. The 9 keys: those two plus what the scripts set at start (Style Idle Transition
  Time, Render Quality, bLaunchWebsiteOnExit, four unnamed string lists) - as the real game's
  prefs.prop would hold. The Vita build compiles; not run on the Vita.

## 2026-12-16: a hole in Guybrush's left cheek - the PC meshes' triangle strips

- **Guybrush had no cheek on the ship deck.** A Vita screenshot
  (tmp/vita/shots/now3_face.png) shows the sea through his face between the eye and the ear - inside
  one strip of the screenshot, with triangle-shaped edges, so not the capture's tearing. The PC
  (PC data) shows the same when he faces right on the deck (render_shot, TOMI_STICK right from
  4900, frame 5000); the iPad data does not. It is there with no animation at all (every layer
  dropped) and with culling off nothing fills it: the triangles were missing, not posed wrong.
- **Cause: a PC triangle set can end in triangle strips, and the port drew only its list.** The PC
  build's sets have mTriStrips and mNumTotalIndices besides mNumPrimitives. sk20_guybrush's face
  set (14): 552 listed triangles = 1656 indices, mNumTotalIndices 1679, mTriStrips {13545, 13568} -
  the index-buffer positions where its strip starts (right after the list) and where the next set
  begins: one 23-index strip, 21 triangles (13 not degenerate) - the cheek. Ruled out on the way:
  the fourth bone weight (none dropped on Guybrush), the vertex palettes by range (the same as by
  use), the head gesture's face values (within a fraction of a millimetre of the idle's), alpha
  cut-outs (the texture is opaque), GPU vs CPU skinning (the same).
- Fix (render/mesh.cpp): the strips become listed triangles of their set (every second one's
  winding turned, degenerate ones left out); meshes without strips keep their index buffer as it
  was. TOMI_MESH_LOG=1 logs "N triangles from strips". On the deck: obj_shippirate 206 (its
  diamond windows had holes with a stray triangle - now glass, as in the iPad data's), the barrels
  12 each, sk03_elaine 12, sk20_guybrush 13.
- PC frames: the deck's at 5000 - the cheek and the ship's windows filled, nothing else; the
  opening's 1900 and 2400 identical, 1650 a thin crack in a gunpowder barrel closed. Not run on the
  Vita yet (the same code there).
- **The hotspot key (F4; the Vita's L) showed nothing - fixed.** selectiondimmer.lua:60 multiplies by
  GetAverageFrameTime(), which the port lacked (nil: the Vita log, 274.7 s); added. The script then
  marks each useable.prop agent with RenderSetAgentSelectableAE(agent, "Game Selectable") and ramps
  RenderSetSelectDimAmountAE to 0.8 (4 per second). The iPad's two are empty; the PC's are not:
  0x68a8e0 keeps the amount (0x46b710: global 0x90f4ec), 0x68b350 sets a byte on the agent's render
  object, and the frame's after-effects (list 0x90ab88; 0x46bc60 turns them on) put effect 0x22,
  fx_dimselection, in place of the glow's composite. Its pixel shader (tmp/pcfx/fx_dimselection.txt):
  out = mix(scene, mix(scene x 0.2, scene, glow.a), amount) - the glow picture's alpha is the mask.
  Port: World::select_dim and Agent::select_ae (WorldMirror copies both); with the dim on, the glow
  passes run (on the Vita too, glow-on.txt or not), the selectable agents' parts writing alpha 1, and
  Glow::end composites as fx_dimselection. Only the scene holding selectable agents does it: the
  overlay and interface scenes after it ran the passes too and took the picture to 0.2^5, black.
  Not yet checked against the real game: which blur level is the mask (now the glow's: 32 at 1024,
  soft) and the alpha the parts write (1) - oracle tests/oracle/dimshot.txt, to run when the real
  game is free.
- **A held inventory item vanished (on the Vita: combine) - fixed.** Picking an item to use or
  combine hides it from the grid and shows it only as the cursor: Inventory_SetCursor puts the item's
  texture (ui_item_*.d3dtx) in ui_inventory_cursor's "Cursor Texture" ("Cursor Size" 48 / 36, "Cursor
  Offset X / Y" -24, 24: centred; green "Cursor Color" over another item) and calls CursorSet; the
  plain pointer is CursorSet('cursor_on' / 'cursor_off'). The port's CursorSet did nothing and it
  draws no pointer (the PC: the system's; the Vita: touch). Now CursorSet keeps the look
  (World::cursor_*, copied by WorldMirror) and Renderer::draw_cursor draws it after the scenes while
  it is an item's - at the pointer (the Vita: the last touch), sized for 768 lines.


## 2026-12-16: reflection maps (mhEnvMap) - the monkey coffin's sheen

- A survey of the 357 PC meshes (scratch tool, tmp/) for set fields the port does not read: triangle
  strips in 105 sets (drawn since 788668f), reflection maps (mhEnvMap) in 5 sets - the monkey coffin
  (obj_coffinmonkey, on the deck: map_coffinmonkeyref, mfReflectivity 0.23), Le Flay's sword, the
  tar puddle - and specular colour maps in 77 sets, all in Flotsam locations (not reached yet). No
  camera-facing, vertex-animated, toon or generated-UV sets.
- **Reflection maps drawn as the PC's normalmap3lights_env does** (disassembled with tmp/d3ddis.py):
  the vertex program mirrors the view direction on the normal and turns it to world space, the
  picture's place = (x / 2 + 1/2, -y / 2 + 1/2); the pixel program adds picture x mfReflectivity x
  the picture's alpha at the texture's own coordinates to the lit colour. Port: Set::env /
  reflectivity (mesh.cpp), u_env (unit 3) / u_refl in the scene shader, bound per draw; not in the
  glow's passes; such parts never take the plain variant. TOMI_NO_ENV=1: none.
- PC: the coffin (moved into the deck view for the check) gets a faint blue sheen on its sides;
  the opening's 1650 / 1900 / 2400 identical with and without, and to the build before the change;
  the Vita's lite shader (TOMI_SHADER_LITE=1) compiles and draws the same on the PC. Not run on the
  Vita yet (vitaGL compiles the shaders itself) - check the coffin and the log's shader lines there.

## 2026-12-16: TextGetLineHeight / TextGetNumLines - the save menu's "story so far" scrolls

- **The Save & Load menu's scroll arrows failed with a script error.** scroll.lua (the "story so
  far" text: Scroll_AddAgent(agent, TextGetLineHeight(agent) / 164.87, 4)) compares
  TextGetNumLines(agent) with the lines per page - TextGetNumLines was not ported (it returned
  nothing: "attempt to compare"), and TextGetLineHeight returned a guessed 0.04 (a step of 0.0002
  scene units: no visible scroll even if the rest had worked).
- Now (script/api_text.cpp): TextGetLineHeight = the font's mHeight x "Text Leading" - as the
  original (luaTextGetLineHeight -> RenderObject_Text::GetLineHeight 0x232300: font +8 x the text's
  +0x4f4, which the port's text code already knew as Text Leading); no font: 0. TextGetNumLines = the
  lines the text takes as drawn ("Text String", else its dialog resource item), from the renderer's
  own wrapping, now in render/text_layout.cpp (text_lines) and used by both - so they agree. The
  font reader (render/font.cpp) moved from the renderer library to the engine library (it uses no
  GL) so the scripts can measure text. (TextGetNumLines' original was not found in the decompiled
  parts: its job read from scroll.lua.)
- PC (PC data, tomi.exe): the save menu with a long text in "story so far": 50 lines, line height 50;
  two scrolls down and one up move it by 0.303 scene units each (one line), no script error. The
  opening's frames 1650 and 2400 (2400 with a subtitle) from a clean build of the last commit and
  the same with this change: byte-identical. The Vita build compiles.
- Seen meanwhile, not changed: the port draws "story so far" unclipped - a text longer than its box
  runs over the Load button below it (before any scrolling too); the original shows 4 lines at a
  time inside the box.
- **Skipping a spoken line (the right mouse button; the Vita's Circle) - fixed.** No input map has a
  skip: subtitle.imap's 769 calls Subtitle_OnMouseR, which in dialog mode calls TextAdvancePage(the
  subtitle text agent) - missing in the port. The original (luaTextAdvancePage 0x3a73a0 ->
  RenderObject_Text::AdvanceDisplayPage 0x232b0c) sets the text's controller (the line's) on to where
  the next page starts, or on the last page to the end: that skips the line. Port: api_text.cpp, with
  SubtitleSystem::by_display_agent; pages as the renderer makes them ("Text Max Lines To Display", 2
  on ui_subtitle). The wheel's line (use_shipwheel) ends at the click (frame 4321, not 4437); the dialog
  goes on. TOMI_IMAP_LOG=1 lists every input map's events as they are read.


## 2026-12-16: "Text World Space Z" - the save menu's story text behind the frame, as the original

- The save menu's "story so far" ran over the menu's frame and the Back sign when it was long or
  scrolled. The original draws every text with the depth test on and no depth writes (RenderFX:
  render states 2 = 1, 3 = 0, 4 = 4 - GL_DEPTH_TEST, depth mask, depth func in
  T3RenderStateBlock's apply 0x21d5..), at depth 0 of an orthographic camera - in front of
  everything - unless "Text World Space Z" (SetWorldSpaceZ, +0x580) is set: then at its point's
  depth through the scene camera's projection. Of the menu scene's 54 texts only
  ui_menu_saveload_storySoFar has it (probe: PropertyGet over SceneGetAgents).
- The port now does the same (render/text.cpp): a "Text World Space Z" text gets its point's depth
  ((f + n) d - 2 f n) / ((f - n) d) as the matrix's z and is drawn depth-tested (LEQUAL, no writes),
  when its scene's own depth is in the framebuffer (meshes drawn there, not into the depth of
  field's target: Renderer::text_depth_ok_); other texts as before. The story text now goes behind
  the wooden frame's lower edge and the Back sign.
- Not a clip: nothing else hides it - the menu has no mask mesh (the save page's agents listed: the
  paper, buttons and dotted lines are behind the text). So a story longer than the box still shows
  over the paper and the Load button, in the original as well by this reading; the scroll arrows
  (db897b7) page through it.
- PC: a clean build of ab6e7d4 and the same with this change: the opening's frame 2400 (a subtitle),
  the main menu and the Settings page byte-identical. The Vita build compiles.
- **Installed on the Vita: ab6e7d4, sha256 06cc06e8...**, built in a clean
  worktree (tmp/wt-fresh). PC build of the same commit: script_run 9000 frames, 0 script errors.
  Not run on the Vita yet.
- **An inventory item put on a golden (combine) circle vanished (seen on the Vita) - fixed.** The
  script places it right (ShaderOverrideTexture on ui_inventory_combine_itemTop / Bottom, shown, the
  place chore keying "Runtime: Visible" and "Render Constant Alpha" 0 -> 1), but those slots have
  "Camera Facing" and the port's rule (the mesh takes the camera's rotation) turned them away from the
  inventory camera (turned 180 deg about y): culled. The PC's rule (render-instance setup 0x7617f0,
  facing type 0; the flag is the mesh's +0xa5, set by 0x5da090): camera rotation x the constant at
  0x90d114 = (0, 1, 0, 0), half a turn about y (made at start-up from pi/2 about (0, 1, 0)). Now the
  port's too. The vignette's stand-ins for that half turn (reversed winding, mirrored u) are off; its
  skipped corner panel is found by the new matrix signs; the four corners measure as before (deck
  frame 4305: 70.7 -> 81.8 at the top left only, from the glow balls, which now face the other way;
  the menu and frame 1650 unchanged). Not yet compared with the real game: a glow-ball draw's matrix
  (tests/oracle/combineslot.txt traces the combine items). Also: tests/oracle/ropeelaine.txt - Elaine's
  rope in her conversation matches the real game; pose_check -b all prints every bone.


## 2026-12-17: the menus driven end to end; save dates on the Vita

- **Every menu page and button driven through the scripts (script_run, PC data): no script errors.**
  The main menu's Save & Load (slots, scroll, next / previous, load of an empty slot), New Game and
  Quit ("No"), every Settings button on its three pages (the port's rows included), then a new game;
  in free play (frame 4600) the pause menu (Menu_Open, then 200 frames for its slide-in), Save into
  slot 2 ("SaveGame: 101_<date>.save", the slot showing "Prologue" and the date), Load with the
  confirmation's Yes (the box's buttons act on the rolled-over one: DialogBox_OnRollOn first) -
  "LoadGame", the deck back, Guybrush where he was. Slot 1 is the autosave (no Save button: as the
  script means). (The fixed "01/01/10 13:01:04" there is script_run's own clock - the PC oracle's,
  for comparisons; tomi.exe takes the real one.)
- **Save dates on the Vita** (not seen yet, from reading the code): menusaveload.lua stamps a save
  with os.date("%c"). Lua's os.date uses the C library: the PC's (MSVC / mingw) writes
  "12/17/26 07:19:53" as the PC game shows, the Vita's newlib "Thu Dec 17 07:19:53 2026", and the
  Vita's C library has no time zone (UTC). Now "%c" is always the PC's form, and on the Vita the
  local time comes from the system clock settings (SceRtc: sceRtcConvertUtcToLocalTime) -
  src/lua/loslib.c, docs/lua-vm.md. PC: unchanged ("12/17/26 07:19:53", the save file name from
  "%m-%d-%y_%H-%M-%S" as before); the Vita build compiles; not run on the Vita.
- **The hotspot dim against the real game** (oracle dimshot.txt, shots in tmp/light/dim): the deck
  darkens to 0.365 of its brightness in the real game and 0.354 in the port (the script's 0.8 through
  fx_dimselection: 0.36). Still different: the selectable agents stand out less in the real game
  (LeChuck only a little brighter; the port: fully bright with a soft halo) - the mask's level or
  strength (the glow picture's blur, the alpha the parts write) is not the real one yet.
- **The hotspot dim's mask held the glowing parts too** - LeChuck's storm swirl (glow intensity) wrote
  its glow into the mask and stayed bright over a third of the sky; the real game dims it with the
  rest (dimshot.txt). Under the dim the mask is now the selectable agents' alone (TOMI_DIM_WITH_GLOW=1:
  as before). Whole frame: port 0.35, real 0.365 of the undimmed brightness.

- **Quit -> Yes left a black screen (fixed).** Game_Quit (game.lua) fades the music, ambience and
  the overlay out and calls EngineQuit, which the port did not have (a no-op): the screen stayed
  black and the program ran on. EngineQuit now sets ScriptManager::quit_requested, and the game
  program ends at its next frame (the update worker stopped, sound and video closed as when the
  window is closed); on the Vita main returns - back to the home screen. PC (tomi.exe, PC data):
  Quit, Yes at 16.0 s -> "EngineQuit: the game ends", "0 script errors", the program gone ~1 s
  later. The test programs carry on (they do not read the flag). Not run on the Vita.

## 2026-12-17: specular highlights (normalmap3lights_spc), from traces of the real deck

- **Which parts get specular - the real game's deck frame traced** (oracle spectrace_deck.txt: every
  draw of real frame 8700; the pixel shaders named by matching the proxy's CRC32 of each program
  with all 1,951 programs in the 1,124 .t3fxb files, tmp/spec/shmap.py). Each part is drawn three
  times - depth only (colour writes 0), colour (RGB), alpha only - so only the colour passes say
  which program lights it. There: parts without a lightmap and with a specular colour use
  normalmap3lights_spc (95 draws: Guybrush, LeChuck, the monkey, the pirates, the wheel, the ocean
  waves, the star dome); with colour 0 plain normalmap3lights; lightmapped parts the lgt_1lgt /
  _2lgt programs, which have no specular even with a specular colour (the pirate ship); parts with
  no light at all _0lgt. (The deck's barrels use a ps_2_0 catch-all with an ambient texture - not
  ported.) The beach (spectrace_beach.txt) also lights lightmapped parts with specular from the
  dynamic lights (normalmap3lights_*_lgt_spc_vnd: lightmap + specular only) - not ported yet.
- **The values, traced** (spectrace_deckconst.txt, 7 chosen draws' constants):
  sMaterialSpecularParams0 = (a, 1 - a, mfReflectivity, mSpecularOnAlpha), Params1 =
  (mSpecularColor, mfEccentricity). The shader: per point light (only those - not the directional),
  (max(a x + 1 - a, 0))^2 with x = the half vector's dot with the normal, x its fade and colour, x
  Params0.z, x the specular colour (or the mhSpecularColorMap texel), added to the lit colour;
  alpha += its luminance (0.45, 0.885, 0.165) x Params0.w. a stands in for x^n, n = 1 / max(ecc^2,
  1e-6) (GetSpecularExponent 0x3f62b0): T3EffectMaterialInterface::GetSpecularFactor 0x3f60bc fits
  it so the largest difference on 0..1 is smallest; the port's fit (golden section, renderer.cpp
  specular_fit) gives 35.4653 / 8.7788 / 7.0005 for ecc 0.1005 / 0.2041 / 0.2294 where the real
  game sent 35.4652 / 8.77819 / 7.00095. Params0.z is the part's mfReflectivity (eyes 1, the rest
  0.5 in the trace; the agent property "Render Specular Fresnel" was suspected - RenderObject_Mesh
  +0x204 - but the traced values follow the material).
- Port (renderer.cpp, mesh.cpp): Set::spec_color / eccentricity / spec_map / spec_on_alpha /
  spec_strength; per pixel on the PC (the bumped normal where there is a bump map), summed per
  vertex in the Vita's lite shader; only for lit parts without a lightmap with a specular colour or
  map, not in the glow's passes; such parts never take the plain variant. TOMI_NO_SPEC=1: off.
- PC: the deck at port 4075 (= real 8700): only the characters change (Guybrush's hands, belt and
  boots, LeChuck, the monkey) - the hands now as bright as the real frame's
  (tmp/spec/real_deck_8699.bmp); the lightmapped ship unchanged. The opening's frame 1900: a faint
  sheen on LeChuck's coat (120k pixels, at most 145 of 765). The lite shader (TOMI_SHADER_LITE=1)
  draws the same on the PC. Not run on the Vita yet.
- The oracle is shared: tmp/oracle/LOCK (a name inside) is created before a run and
  removed after (noclobber, so two runs never both take it); the shots folder can lose files
  between runs - copy them out right after.
- **Camera facing checked on the glow balls** (oracle glowballtrace.txt, trace 8680 72: the domes of
  fx_infectedhand_sphere.d3dmesh): in the real game's world-view-projection the first row's x is
  positive (8.3 - 18.5; 128.7 for the near one) and the third row's z negative - as the port's new rule
  gives (fx_energyLeChuckA +9.44 / -3.34); the old rule had both signs reversed. With the combine circles
  (combineslot.txt: the mints in the top circle as the port draws them) the half turn is confirmed.

- Wiki chapters 14 (the 896 script-API functions as C signatures, port status) and 15 (271 studied engine functions with readable C sketches in our own words; no decompiler output).
- **The Vita's d-pad and Cross in the menus.** The d-pad arrives as the
  arrow keys (Menu_OnButtonUp / Down / Left / Right), Cross as Enter (Menu_OnMouseL), but on the
  main menu nothing could be picked: its six buttons are added (Buttons_Add) and never linked as a
  column (Buttons_SetVertical - the New Game / Quit pages and the dialog boxes link theirs); on the
  PC the mouse's roll-over selects one. The port's Lua after menumain.lua (port_menu.cpp kMainHook)
  links them, round; Down / Up with none selected start at the first / last. Save & Load already
  had its own: Left / Right the slot, Up / Down the story text. The Settings pages still have no
  d-pad handling (touch there).
- **The menus' highlight never showed (fixed).** A selected button plays ui_menu_text_select.chore
  (keys "Non-Proportional Text Scale" to 1.1: the word grows) as ChorePlay(chore, 100, "default",
  button) - luaChorePlay takes, after the priority, pairs of agent names (the chore's agent played
  on another). The port's ChorePlay ignored all but the name, so the chore keyed nothing. Now the
  "default" pair sets Controller::owner (chore_play.cpp's chore_agent already resolves "default" to
  it); other pairs are noted, the priority still not taken. PC: hover "Settings" -> 1.1, d-pad Down
  -> "Quit" 1.1 and "Settings" back to 1; Down, Down, Up, Enter -> Menu_Switch(eMenuSaveLoad) (the
  first button). A clean build of the last commit and the same with this: the opening's 1650, 2400,
  4000 and the Settings page byte-identical. The Vita build compiles; not run on the Vita.
- **Texture visibility keyed by animations (value kind 0x17) - the seagull's wings.** The "two unknown
  bool tracks" of sk37 (a286f542184466e4, 581cf5cf07f7b730) are sk37_seagull_wingsfolded.d3dtx and
  sk37_seagull_wings.d3dtx, mFlags 0x17000000: a texture's visibility (as the chores' texture
  resources' bool of the same kind). Each seagull animation shows one wing set; the port drew both, so
  a dark open wing stuck out of the standing seagull on the dock (LoadScript('Dock.lua'), frame 900).
  Now: AnimClip::BoolTrack keeps its flags, constant "bool" values are read too, the highest-priority
  animation keying a texture decides (chore_play.cpp, with "Runtime: Visible"), Agent::hidden_textures
  (WorldMirror copies it) and the renderer leaves out the parts drawn with a hidden texture.
  TOMI_NO_TEX_VISIBLE=1: off; TOMI_BOOL_LOG=1 lists the bool tracks as clips load. The opening has no
  other such tracks (frame 1650 identical with it on and off).


## 2026-12-17: the beach's lightmapped parts (normalmap3lights_lgt_*_vnd) - no ambient, specular only

- **The real beach traced** (oracle spectrace_beach.txt, frame 4800 after LoadScript('Beach.lua');
  constants spectrace_beachconst.txt): every lightmapped part there is drawn with a "_vnd" program -
  normalmap3lights_lgt_vnd (lightmap x 2 x its alpha x (1 + sLightMapHDR x max(alpha - 0.5, 0)),
  plus the ambient - sent as 0 - and no light's diffuse) or, with a specular colour,
  _lgt_spc_vnd / _bmp_lgt_spc_vnd / _scm_lgt_spc_vnd: the same plus the specular of the point
  lights (the beach's "objects" group: key (1, 0.95, 0.6), fills (0.3, 0.41, 0.75)), the values as
  the deck's (a, 1 - a, mfReflectivity, 0) / (colour, eccentricity); bump depth 3.9 = height 1.5 x
  2.6 as the port's. sLightMapHDR 0 there.
- The rule taken: the deck's lightmapped ship (lgt_1lgt / _2lgt: ambient + the lights with
  "Dynamic on LightMap", no specular) has such lights in its groups; none of the beach's lights has
  the flag. So: a lightmapped part whose group has no "Dynamic on LightMap" light gets no ambient,
  no directional and no point light's diffuse, and its point lights only for the specular
  (renderer.cpp set_lights_pc: PcGroupBase / LightBlock::vnd, u_vnd). TOMI_NO_VND=1: the old way.
- PC, beach (port 3000 vs real 4799, region means): stone wall real (100, 85, 45) - before (116, 95,
  51), now (102, 86, 49); planks (120, 92, 30) - (142, 108, 38), (120, 91, 30); sand (179, 150, 62)
  - (207, 174, 75), (179, 149, 62); boat (160, 150, 113) - (185, 174, 136), (159, 149, 111). The
  opening's 800 / 1900 / 2400 and the deck at 4075: identical with and without. The lite shader
  gives the same mean on the PC. Not run on the Vita yet.
- **The dim's mask in the real game** (oracle dimtrace.txt, all draws of a dimmed deck frame): 247
  draws write alpha only (colour write mask 8), with depth test and depth writes on - but into the
  main target, and the full-screen passes after them are the depth of field's (ps 84536516,
  155e6d47, cfd03a12, 155e6d47, composite d13cb629): that alpha pass is the depth of field's, not a
  selection mask. Correction, second trace (trace 8760 2 186): the dimmed frame (mean 29 against 78.7
  undimmed) has NO fx_dimselection quad; its last draws are two 186-triangle screen meshes and one
  full-screen quad with ps 177ad96e (vs 877e6024, SRCALPHA / INVSRCALPHA blending) - the dim is drawn
  as a blended overlay there (or per draw: a 0.162 grey constant recurs in the pixel constants), not
  as the port's composite. The port's whole-frame result matches regardless. Strength: LeChuck's yellow hat
  keeps 0.55 of its brightness in the real game (8694 -> 8769), 0.75 in the port - a mask of about 0.29
  against 0.61 (0.36 = none). The blur level or the composite's read of the mask differs; open.
  "Camera Facing Type": set only in module_renderable.prop (default) and on fx_glowBlueBottleB, both 0 -
  the port's one rule covers the game.


## 2026-12-17: the missing script functions on live paths ported (api_extra.cpp)

- **Survey**: every call of an unported
  API function in the PC scripts (tmp/pclua/*.dis: GETGLOBAL of the name, with the enclosing
  function), and the data's dialogs, chores, props and scenes searched for the names and their
  Lua wrappers (tmp/pcdump). 62 unported functions are named by the PC scripts; the ones on paths
  that run: GetTextFileContents (credits.lua), ControllerSetScene (credits.lua), ControllerSetContribution
  (sound.lua, ambience by distance), ContainerGetElementName (utilities.lua ContainerReplace, used by
  trigger.lua), ChoreGetAgents (camera.lua Camera_OnChange), PropertyIsLocal (inventory.lua),
  PropertyGetValuePropertySet (fxcontainer.lua FXContainer_Init), SceneGetAgentSceneProps
  (game.lua Game_SetSceneDialog), AgentGetSceneProperties (finale.lua), MeshGetDiffuseTexture
  (agent.lua AgentOverrideTexture, from button.lua), ShaderSetLightGroup (fxcontainer.lua,
  inventory.lua), GarbageCollect (trigger.lua). Vita logs had hit ShaderSetLightGroup,
  ControllerSetContribution, ContainerGetElementName and GarbageCollect (Flotsam beach).
  Not needed: the Physics_* wrappers (physics.lua) are called by no script and no data file;
  tools.lua / assets.lua are developer tools; registry, Wii, iPad-store and start-up settings.
- **Ported** from the iPad functions' rules (decompiled into tmp only): api_extra.cpp, kApiExtra
  (TOMI_NO_API_EXTRA=1: the stubs as before). ControllerSetScene keeps controller id -> scene in
  ScriptManager::controller_scenes; forget_scene stops them. ShaderSetLightGroup maps every texture
  of the agent's "D3D Mesh" to the group in "Render Lighting Groups" of its scene properties (or,
  with false, its own), keeping other entries - as the original's Map<Symbol,Symbol> merge.
- **Checks (PC, PC data):** a probe on the deck calls each: credits.txt 4898 characters; the storm
  chore's agents (light_lightningShips, fx_rain_parent); PropertyIsLocal false / true as expected;
  the set's owner; scene properties; Guybrush's mesh's diffuse texture; contribution 0.25; with
  ShaderSetLightGroup(Guybrush, "objects") his map has 6 entries and his lighting changes (45,539
  bytes differ). script_run 9000 frames 0 script errors; the opening's --scan 10 against
  TOMI_NO_API_EXTRA: the 10 gate frames identical but 2130's known pixel, the other differences
  single pixels (no new function runs in the opening: the same stub list); the beach (LoadScript
  Beach.lua, --scan 250 to 4000) identical, 0 script errors; the open inventory identical.
- **The settings pages with the d-pad.** The settings menu has no
  OnButtonUp / Down / Left / Right of its own (Menu_OnButtonX calls the current menu's), so the
  d-pad did nothing there. The port's Lua (port_menu.cpp, with the Settings rows) gives it some:
  Up / Down go through the shown page's rows - its title (the page arrows) and each setting, in
  their order on screen (Gameplay: hints, pop-up text, subtitles; Audio: music, voice, sounds;
  Graphics: FPS counter, depth of field, frame rate), round - marked with the menu's own selection
  arrow (ui_menu_arrowSelect, which roll-over attaches to a row; on the title: left of its
  "previous" arrow); Left / Right turn the pages on the title, press a setting's down / up arrow,
  switch an On / Off one; Cross (Enter, Menu_OnMouseL with no agent) switches an On / Off one or
  turns to the next page. A tap forgets the d-pad's row. Everything goes through the menu's own
  OnMouseL, so the settings are set, shown and remembered as by touch. PC (script_run, PC data, a
  clean build of the last commit plus this): hints 3 -> 4 -> 3, pop-up text and subtitles off / on,
  sounds 1 -> 0.89 -> 0.80, FPS counter off, depth of field on, frame rate 60 -> Auto -> 30, the
  pages Gameplay -> Graphics -> Gameplay -> Audio; 0 script errors. The opening's frame 2400, the
  Settings page and the main menu byte-identical with and without it. Not run on the Vita.
- **Pause menu and inventory with the d-pad: already working (checked, nothing changed).** In free
  play (script_run, frame 4600, PC data, 24cf5f4): Menu_Open, Up -> "Resume Game" (the column's
  last, linked since e0ad250), Cross -> mode 9 back to 1. The inventory (SELECT / Triangle =
  UI_OnButtonInventory) links its 20 slots itself (Inventory_Init: Buttons_SetVertical /
  SetHorizontal / SetDefaults): Right -> slot 1, Right -> slot 2; Cross (Inventory_OnMouseL with no
  agent) picks the selected item up - the breath mints the held item, as a tap does.
- **Loading from the title screen; the save slots' descriptions.** From the main menu at start
  (no game running) Load goes straight to LoadGame (no confirmation, as the script means): the
  deck comes back with Guybrush in place. The slots' location / date / story are kept by
  menusaveload.lua in the preferences ("Saved Game Slot" and four string lists), so they too
  needed 17f0b40: tomi.exe with the saved prefs.prop shows slot 2 as "Prologue 01/01/10 13:01:04",
  without it "Unknown Location / Unknown Date" (script_run never reads prefs.prop, so its slots are
  always "Unknown"). The left stick in the menus: Menu_OnLeftStick steps only when the direction
  changes (held = one step), so the port's stick event every frame is fine. Dialog choices link
  their buttons themselves (dialog.lua Buttons_SetVertical); no choice dialog on the deck to try.

## 2026-12-17: the credits' lines no longer overlap (CR and LF each a line break)

- The end credits (credits.lua: GetTextFileContents('credits.txt') into ui_creditsText_text, Text
  Leading 0.5) drew every line half on top of the one before. The real game (oracle
  creditsshot.txt, shots at 1799 - 2699) spaces them 27 px apart at 1024 x 768, with the same letter
  sizes as the port (DIRECTOR OF PRODUCTION TECHNOLOGIES spans x 257 - 766 in both). credits.txt has
  CRLF line ends, and RenderObject_Text::GetLines (0x232d5c) breaks the line at 0x0d and at 0x0a
  alike: a CRLF is two breaks, which the 0.5 leading halves back. The port's text_lines took a CRLF
  as one break. Now each is a break (text_layout.cpp); TOMI_CRLF_ONE_BREAK=1: as before. The port's
  credits now 27 px a line, blank lines 53 px, as the real ones.
- Checks: the opening's --scan 10 against TOMI_CRLF_ONE_BREAK=1: the 10 gate frames identical, no
  frame over 20 pixels apart (the opening's texts have no CR).
- Seen on the way: after a location change in the middle of the opening's dialog (Game_EndScene in
  a test) the dialog keeps playing in the port, its lines over the new location; whether the real
  game does the same is being checked (oracle endscenemid.txt). Normal play changes location only
  between dialogs.
- **Installed on the Vita: bd8510e, sha256 1a10e5d9...**, from the clean worktree; PC: script_run 9000 frames 0 script errors. Not run on the Vita yet.

## 2026-12-17: Flotsam's beach on the Vita - the specular is the GPU's cost
- The beach ran at 17 - 19 fps GPU-bound (build 37876900) against a steady 30 two builds
  before (e40533b5). Between them: reflection maps (6f84805) and specular (68fb480). no-spec.txt /
  no-env.txt (270d9ff) turn them off on the Vita. tmp/vita/run_beach.sh: four runs of build
  74f449b5, autorun.txt (300 Game_New(), 420 LoadScript('Beach.lua')) and gpu-time.txt, the last 20
  seconds after the loading screen (the chapter card over the beach, the beach drawn under it):
  | run | fps | GPU frame (ms) |
  |---|---|---|
  | as is | 18.9 | 38.3 |
  | no-spec.txt | 27.9 | 15.8 |
  | no-env.txt | 18.9 | 38.3 |
  | both off | 34.8 | 11.8 |
  The specular is ~22 ms of the beach's GPU frame (its per-pixel light loop on the Vita's lite
  shader, over the beach's large lit surfaces); the reflection maps cost little alone.
  (The test's Game_New leaves the opening's dialog playing over the beach: LeChuck heard - a test
  artefact.)
- **Extra: "Go To" in Settings > Gameplay (jump to other locations).** A fourth row made of
  copies of the game's own row parts (AgentCreate with the original's property set as the parent;
  the arrow signs and shadows are agents of their own, "...Arrow" / "...Shadow", copied with their
  offsets and rotations): the place's name, the hint row's arrows to choose, a narrowed Subtitles
  button "Go". Go closes the menu, turns the tutorial hint off and calls Game_EndScene(script) as the
  scenes' own exits do: Prologue (the ship), Beach, Dock, VoodooLady, Lab, FlotsamJungleDay_1 (the
  bare FlotsamJungleDay stays on the title menu), Finale - each checked from the title menu and from
  the deck, no script errors. The other rows move up 0.88 apart to fit. D-pad: Left / Right choose
  (a row with arrows and a button: the arrows step), Cross goes. The clones must be looked up again
  after AgentCreate (AgentFind's table is the one the menu's clicks carry).


## 2026-12-17: after the explosion (cs_demoEnd) - the logo card and the credits' lighting

- **After the boat explodes the opening was still not correct.** The real cs_demoEnd from
  the deck (oracle demoendshots.txt: Game_RunSceneDialog('cs_demoEnd') at 8700, a picture every
  150 frames; demoendcard.txt: positions and the cut-scene's time) against the port's (render_shot
  --scan 75 from port 4075). Real: the ship's wide shot, the "Tales of Monkey Island" logo over it
  (the "Tales of" banner sliding in), Guybrush flying past on a piece of the ship at night with the
  first credits, the ship at sunset on a green sea, the view from above. Port: a full-screen
  mirrored parchment with "TALES OF" several times, then a fixed teal view with a dark shape.
- **Textures' own wrap (mSamplerState) - the logo card.** The banner (ui_titlecards_TalesOfBanner,
  ui_titlecards_talesofbannerTitle) never moves (the real positions match the port's: camera at z
  131.45, banner at 95, logo at 101.04, the same hidden keys); it slides in by its texture offset
  (keys to -1.43 in U). Its picture says clamp: T3Texture mSamplerState, bits 0-3 the U wrap and
  4-7 the V wrap, 1 repeat / 0 clamp (PC files: 0x11 for 955 pictures; 0x00 for the banner, its
  title, the chapter screen's background, beckmann_lookup, ui_item_coffinmonkey; 0x01 / 0x10 one
  each). The port repeated every texture, so the parchment filled the screen. Now TextureImage::
  sampler_state is read and GL_CLAMP_TO_EDGE set where it says 0 (TOMI_WRAP_ALL=1: as before).
  The same fixed the teal flight view (the clamped sky / overlay textures).
- **Nested chores of different priorities on one property - the credits' lighting.** cs_demoEnd nests
  adv_ocaen_demo_lightsnight (priority 1, 81.3 - 110 s), _lightsdawn (2, 83.3 - 114.2, contribution 0
  -> 1 by 98.6) and _lightsday (3, 96.4 - 123), each keying 11 light colours and 7 floats. The port
  wrote each nested chore's value in turn - a float x its own contribution, a colour held at its
  key - so the last one won: at 89 s the dawn's colours in full, the flight lit warm and green where
  the real one is still night. Now such values are layered as the mixer does: the higher priority
  first, taking its contribution of what is left (89 s: dawn 0.37, night 0.63); colours interpolated
  between their keys. Values of one priority only (the opening's lightning storms, the legal screen's
  fade) are written as before (TOMI_NESTED_LAST=1: the old way everywhere; TOMI_MIX_LOG=1 lists what
  is mixed).
- PC: the logo now appears over the ship with the banner sliding in and out; the flight is night
  blue; the sunset sea green, as the real frames. The opening's 800 / 1300 / 1900 / 2400 / 3300 and
  the deck at 4075: identical with and without both changes.
- Still open: the real flight is a little darker; the port's cut-scene runs ~15 s behind the real
  one by the explosion (stalls); after the view from above the port shows the ship's windows and
  then ~20 s of a sun in a blue sky - the real pictures stop there (the run ended at real 14099), so
  the last part (Guybrush on the plank, the seagull, 116 - 131 s) is not compared yet.
- **Real game: a location change ends the running dialog** (oracle endscenemid.txt, 2026-12-17):
  DialogIsRunning true before Game_EndScene('Dock') mid-opening, false 5 / 10 / 20 s after. The
  port keeps it running (true at all three), its lines showing over the new location. To fix:
  stop the dialogs (and their chores) when a script reload / location change happens. Open.
- **cs_demoEnd's last part compared** (oracle demoendshots2.txt, real 13950 - 17550, run with
  run_oracle.cmd's own limit raised to 900 s - oracle_run.sh's 400 s stopped the first run at
  14099): the real game too goes from the view from above to the ship's windows (Story By), a low
  shot of the hull (Based on Characters), then holds the sun in a blue sky to the end - as the port.
  The only extra in the real pictures is the inventory tab at the right edge (the proxy's pointer
  there), not part of the cut-scene.
- **Fixed: a location change ends the running dialogs** (script_manager.cpp: DialogSystem::stop_all,
  StopAll 0x2a3a6c, before a LoadScript's restart; TOMI_DIALOGS_SURVIVE_RELOAD=1: as before). The
  port now as the real game: DialogIsRunning true before Game_EndScene('Dock') mid-opening, false at
  5 / 10 / 20 s; no line over the dock. script_run 9000 frames 0 script errors; frames 1050 / 2600 /
  4600 identical to the old way; the Lab's and the Voodoo Lady's own opening dialogs still run.

## 2026-12-17: a location change ends the running dialog (Scene::ShutdownAll's DeleteAll)

- **The open item from the cs_demoEnd notes (oracle endscenemid.txt).** In the real game a dialog
  running when the location changes ends: Game_EndScene('Dock') mid-opening, DialogIsRunning false
  5 / 10 / 20 s later. The port kept it (true at all three), its lines over the dock. The original's
  Scene::ShutdownAll (iPad 0x327c24, every scene closed for SceneOpen) begins with
  DialogUI::ShutDown and DialogManager::DeleteAll. The port's World::update now calls
  DialogSystem::delete_all before closing the scenes: every running dialog's current line's chore
  stopped and the instance retired (its subtitles ended, DlgEnd), the queued ones dropped. Logged:
  "dialogs: N running, M queued ended (the scenes closed for a new location)".
- PC (script_run, PC data; a clean build of a9b1ae0 and the same with this): before - true, true,
  true; after - "dialogs: 1 running ... ended", false, false, false; 0 script errors either way. The
  opening's 1650 / 2400 / 4000 byte-identical (the opening changes no location: the step never ran).
  Not run on the Vita. (The shared folder's build crashed after the location change meanwhile - from
  unfinished edits there; the clean copy does not.)

## 2026-12-17: the pirate ship's rope after the bottle scene

- **The rope no longer hangs through Elaine's legs (Vita screenshot after cs_breakBottle).**
  cs_breakBottle attaches obj_ropeShipPirate to obj_shipPirateA (no keep-world, leave attached) and
  plays obj_ropeShipPirate_drop.anm, whose only placement is a constant node value: (0.652, 6.292,
  1.575), a quarter turn about x - up the rigging. The port applied constant node values only where
  an agent's blocking had faded out; the rope has no blocking, so it sat at the ship's origin. Now an
  agent the chore attaches and no blocking places takes it too (TOMI_NO_ATTACHED_NODE=1: off). During
  the scene: port (-8.27, 6.14, 1.52), the real game (-8.27, 6.15, 1.63) (oracle ropebottle.txt).
- The scene's closing dlg script calls AgentRestore('obj_ropeShipPirate', 1) in both games: the real
  rope is at its start place (-8.601, 3.079, 2.223) that frame, as in the port, but later up the
  rigging again (-9.04, 5.99, 0.88 at 11990; oracle ropebottle2.txt) - the ended chore's animation
  still places it. Now a chore that leaves an agent attached keeps the node value it gave it
  (Agent::node_held, applied after scripts each update) until another chore places the agent
  (TOMI_NO_NODE_HOLD=1: off). Rope minus Elaine: real (0.46, 6.02, -1.49), port (0.82, 6.30, -1.42).
- The new rule also fires for obj_swordEnchanted (breakBottle, use_cutlass_chuckThePlant,
  use_cutlass_grog: frames pixel-identical with and without) and Elaine in cs_crossShips (1 mm).
  All 46 items: 0 script errors.
- **ChorePlay's priority taken.** ChorePlay(chore, priority, ...) now sets the controller's priority
  (of chores keying one property the higher wins, chore_play.cpp); no number: the default as before.
  Survey (script_run, PC data, Game_New to frame 5000, ChorePlay / ChorePlayAndWait wrapped): only
  the menus' and dialog choices' highlight chores give one (100, with "default" -> the button);
  ui_main_on, ui_legal, ui_menu_open, ui_overlay_fadeout none. The highlight still grows and moves
  with the d-pad; a clean build of ec4a03c and the same with this: the opening's 1650 / 2400 / 4000,
  the main menu with a highlighted item and the Settings page byte-identical.

## 2026-12-17: the remaining Vita hitches

- **ui_joymouse.scene's opening (258 ms on the Vita at 237.9 s)**: directcontrol.lua opens it with
  SceneAdd('ui_joymouse') at the first click-and-drag on the deck (a tap). On the PC
  (render_shot -x "4300:SceneAdd('ui_joymouse')", TOMI_SLOW_FRAMES=25) no frame over 25 ms: 2 meshes,
  4 textures. Not reproduced; the Vita cost is unexplained.
- **The door click (179 ms, 310.3 s) and the 530 / 547 ms frames (233.2 s, 401.5 s)**: the log says
  nothing else at those frames (no load, no scene, no dialog). Now each long frame (over 70 ms, sync
  point to sync point) logs its own timers: "long frame N ms (sync to sync), timed (ms): ..."
  (tt::profile_since_last). Time missing from the list was spent outside the timed parts. The next
  Vita log will name them. All 46 items with the rope hold: 0 script errors.
- **No timing lag after all** (oracle demoendtime.txt: the chore's clock and GetTotalTime every 60
  frames from the Game_RunSceneDialog call): the real demo_cs_demoend_e1_35 starts ~0.2 s after the
  call and then runs exactly with the game clock (total - chore = 156.28 s from 2 s to 101 s); the
  port's the same (0.2 s, then 135.87 throughout). The "~15 s behind" above came from matching by
  frame numbers - under the proxy the real game does not run a steady 60 frames a second.
- **The PC's point-light picking (the Voodoo Lady's purple glow).** The shop was missing its purple /
  blue glow (blue 17.9 against the real 34.7; oracle scene_voodoolady.txt). Its seven
  light_purpleGlow* lights (point, mostly blue 7 - 20, 2.4 - 4.3 m, "Dynamic on LightMap") were never
  picked: the port ranked point lights as the iPad does, by their faded strength at the object's centre,
  so the room-sized meshes got none (TOMI_LIGHT_TRACE: all three slots black). The PC's picking
  (0x5f0f90, lightmapped 0x5f0cd0, called from 0x775e32 / 0x775e5d) skips black and disabled lights
  (and, on lightmapped parts, those without "Dynamic on LightMap") and keeps the three NEAREST, by the
  distance less the light's radius when RenderUseLightsRadiusForDistances is on (global 0x90f47c;
  _project.lua turns it on for the whole game) - the shader then fades each per pixel. Now the port's
  PC path (TOMI_LIGHT_PICK_STRENGTH=1: the old ranking); the API exists (the renderer's default is
  on). Mean error against the real frames: Voodoo Lady 15.5 -> 10.1 (blue 32.4, curtain 41 vs 45);
  dock 4.85, lab 7.28, beach 9.28 unchanged; the opening's deck 1650 and Elaine 1960 / 2130 unchanged
  (oracle openingshots.txt: real 3749 / 4449) once black lights are skipped - without that the cabin
  door lost light_ShipANightLightBaked to the dark light_ShipAGlowLeChuck. The exact radius branch
  (+0x5c / +0x60) is read approximately: distance less min + range, at least 0.

- **My dialog stop (d939aeb) removed: it doubled another change's** (6233ce3, the same rule as
  Scene::ShutdownAll's DeleteAll, in world.cpp). With both, arriving at a new location crashed
  (render_shot segfault right after Game_EndScene('Beach')); with only 6233ce3 the dialog still ends
  as in the real game (oracle endscenemid.txt). TOMI_DIALOGS_SURVIVE_RELOAD is gone with it.

## 2026-12-17: the beach's chapter card hid the welcome cut-scene

- beach.lua: SceneAdd('ui_chapterscreen'), Game_RunSceneDialog('cs_welcomeToFlotsam'),
  Dialog_Run('flotsamBeach_guybrush_nipperkin', 'Opening'), SceneRemove. The card's scene agent
  ui_chapterscreen.scene has "Scene: Start Visibility" false (Runtime: Visible false): the scene starts
  hidden, and the Nipperkin dialog shows it near its end (its exit script removes it; the card flies
  off with fx_paper_chaptercardflyaway). The port's setup_agents skipped the scene agent's start
  visibility ("the scene agent hides its scene: not here"), so the card drew over the whole welcome
  cut-scene and the Nipperkin dialog - only the card was seen. Now a scene agent that starts
  invisible hides its scene (world.cpp; TOMI_SCENE_START_VISIBLE=1: as before).
- Checks (PC): the beach from Game_EndScene('Beach'): the sunrise cut-scene and Nipperkin's dialog
  show (cam_cutscene..., cam_NipperkinBeach_*), the card appears after the dialog's last choices
  (scan 6900, cam_chapterscreen), flies off, then free play on the shore (cam_nav_shore), 9000 frames
  0 script errors (choices picked by a test thread). The opening's --scan 10 against the old rule:
  identical but 2130's known pixel (the menus at 0 - 290 too); Dock, Lab, Voodoo Lady, jungle 5,
  Finale: the same cameras, meshes and texts.

## 2026-12-17: WalkBoxesDisableAreaAroundAgent as the original (the jungle's door, well and hole)

- luaWalkBoxesDisableAreaAroundAgent 0x3abb90 (Enable 0x3ab678): the agent's Selectable box,
  inflated by a size (number, every axis) or a vector (default 0, both from the iPad program's data),
  in the agent's global frame; WalkBoxes::SetTrisIntersectingEnabled 0x3109d0 takes each triangle into
  that frame (operator/) and BoundingBox::CollideWithTriangle decides. The port's stand-in took
  triangles with a corner within 0.5 m of the agent's origin and blocked nothing in any of its three
  uses (jungle 6 obj_doorMerfolk, 10 obj_flotsamJungleWishingWell, 13 obj_flotsamJungleHole): Guybrush
  could walk through them. Now the box against each triangle (separating axes), 2 triangles each
  (of 16 / 23 / 16), 0 script errors. TOMI_WALK_AREA_RADIUS=1: as before; TOMI_WALK_AREA_LOG=1 logs.
- **Guybrush walked instead of floating at the end cut-scene's close - fixed.** The earlier running fix
  (7b8aa69) ranked a bare "Walk Animation - Forward" +100000; its layers rank -3 (mixer base -30000),
  so it landed at +70000, over every chore. When cs_demoEnd moves Guybrush onto the plank (blocking),
  the walk animator's stride then beat the cut-scene's floating pose (frame 6950 of render_shot with
  Game_RunDialog('cs_demoEnd') at 4300). Now +29000: -1000, over the walk and style idles, under the
  chores. Floating as before; running still steps (ankle_L 0.08 - 0.29).


## 2026-12-17: a lite glow for the Vita - LeChuck's green rings soft again

- **The green rings around LeChuck were not correct - on the Vita.** The voodoo swirl in the
  sky (fx_voodooswirl, mGlowIntensity > 0) is drawn as thin rings that the real game softens with
  its glow after-effect (scene + 5 x blurred glow). The Vita had no glow at all since 2026-12-12
  (the full one, with its two screen copies, took the title card to 6 fps): hard bright rings.
- **Lite glow (render/glow.h), the Vita's default now:** no screen copies (on vitaGL each copy waits
  for the frame drawn so far). The glowing parts are drawn straight into the first blur level's
  square target (256 at 1024; no depth there - a glowing part behind something glows a little
  through it, the blur spreads it anyway), blurred as before (5-tap across / down at 256 .. 32), and
  added onto the picture with blending ONE, ONE: + 5 x blur.rgb x blur.a, its alpha untouched. The
  full glow's two viewport-size pictures are made only when it is used. Vita: glow-on.txt the full
  glow, glow-off.txt none; the selection dim (hotspot key) keeps the full path (it needs the scene
  copy). PC: the full glow as before (frame 4600 byte-identical to a clean build); TOMI_GLOW_LITE=1
  shows the lite one.
- PC, deck at 4600, the swirl's area (rows 90 - 200, columns 450 - 950) mean RGB: full (63, 114, 94),
  lite (73, 126, 95), none (44, 89, 92): the lite glow softens the rings as the full one does, a
  little brighter (the hidden parts' glow). tmp/fpsprobe/rings/glow_modes.png. The Vita build
  compiles (tomi.self f2866e08 from a clean copy); its cost on the Vita not measured yet.
- Still different on both: the port's swirl covers more of the sky than the real one (to the left,
  over the hint text) - its size / placement not looked at yet.
- (The lite glow - glow.cpp / glow.h, renderer.cpp's glow switch and the entry above - went in with
  0ef7235, under that commit's Flotsam message: it was in the shared index when that commit was made.)

## 2026-12-17: the inventory's combine always failed

- **Every combine played the failure - fixed.** inventory.lua:488 decides by DialogGetSoloItemUserdata(dlg, name) ==
  'success': the item's mUserData is the Symbol "success" (crc64 0x2f7d5be8e9d3494a), a Symbol
  object (a table) on the left, a string on the right. The port had Telltale's luaV_equalval (a table
  with __eq asked when the types differ), but lvm.h's equalobj still tested the types first, so
  OP_EQ never reached it: Symbol == string was always false. RECON "Lua VM" had it right (the PC /
  iPad OP_EQ calls luaV_equalval directly). Now equalobj is luaV_equalval. Mints + root beer:
  ui_inventory_combinesuccess (the circles light, ui_inventory_combine_starburst's flash), then
  "Whoah! Fizz city!" - as the real game (oracle combine.txt, shots 8879 / 8899); before,
  ui_inventory_combinefail and the items back in the grid before the line. All Symbol-string
  comparisons in the scripts change with it: script_run 9000 frames and all 46 items, 0 script errors.
- **The end cut-scene's lights now as the real ones** (oracle demoendlights.txt: the 12 lights the
  night / dawn / day chores key - colour and intensity - at chore times 84 - 105 s, real and port).
  Two more rules found: (1) a nested chore's contribution counts twice - squared - in the layering
  (at 89 / 95 s the dawn chore's contribution is 0.315 / 0.862 by its flat-tangent keys; the real
  lights give it 0.099 / 0.743 of the blend: the ocean ambient's red 0.25 / 1.83, the stars'
  intensity 0.904 / 0.269); (2) a property the chore keys itself (priority 100000) is not touched
  by its nested chores (light_ShipADirectional's intensity: 0 in the real game throughout; the port
  had 0.6 - 0.8, lighting the ship). All 84 values within 0.05 now (most within 0.02); the opening
  and the deck identical. TOMI_MIX_LINEAR=1: the contribution once.
- **An item scene did not stop the ship's background chatter - fixed.** dialog.lua's begin
  handler (line 273) asks DialogIsSoloItemRunning(id) and, if true, stops the other dialogs
  (DialogStop at line 281; the real game: 2..7 at the combine, oracle combine.txt). The port starts a
  solo dialog's begin callback before it makes the item (DialogInstance::RunSoloItem), so it said
  false and the chatter could talk over the item's lines. The real function (0x35fcdc) also counts a
  pending solo item: now a solo dialog that has not finished counts. All 46 items: the same 81 lines,
  0 script errors. A script-API return comparison of the two combine runs (tmp/light/retdiff.py)
  finds no other difference except subtitle numbering (the real run had six chatters in that
  stretch, every 10 - 14 s, the port's run ended 12 s after its first).

## 2026-12-17: hidden content in the PC data

The four PC archives hold 12,172 files (4,732 .anm, 1,900 .chore, 1,501 .aud, 1,124 .t3fxb, 1,091
.d3dtx, 705 .prop, 410 .vox, 357 .d3dmesh, 69 scripts, 48 scenes, 27 .dlg ...; lists in
tmp/hidden/*.list). What a player does not normally see:
- **A developer menu, reachable in the PC release with Ctrl + Shift + D + F1.** debugmenu.lua,
  debug.imap and ui_debug.scene load with every episode; ui.imap maps F1 to UI_OnButtonDebugButtons
  (free play and close-ups), and DebugMenu_ToggleButtons opens it only if IsToolBuild() or
  DeveloperKeyPressed(). The PC exe's luaDeveloperKeyPressed (0x6a76f0, registered at 0x828866) is
  GetKeyState(VK_SHIFT) & GetKeyState(VK_CONTROL) & GetKeyState('D') (all held); the iPad's
  (0x381de8) always false. Its buttons (episode.lua): Prologue, Beach, Dock, De Singe's Lab, Jungle,
  Voodoo Lady, Treasure Hunt, Finale - a jump to each part of the chapter - plus Menu and Credits.
  The F2 item icons (37 items) are added only in a tool build: empty in the release. The port's
  DeveloperKeyPressed is not ported (false), so the menu does not open there.
- **Two cut dialogs with choices:** demo_guybrush_elaine.dlg (34 lines, 12 with English text, 2
  voiced) - "I can't find any root beer!", "So, what's new with you?", "Sorry I'm late.", "I've
  replaced the root beer with root grog!", "Hey, the cutlass is all glowy!", "What should we do
  now?", Elaine: "Have you looked in that creepy monkey coffin!?" - and demo_guybrush_lechuck.dlg (31
  lines, 12 with text, none voiced) - "What's with all the monkeys?", "Would you mind releasing my
  wife?", "Destiny, shmestiny, Elaine's MY wife!", "Check the ring, LeChuck.", "Didn't you used to be
  a ghost? Or a demon?". No script, scene or other dialog refers to them (demo.dlg,
  env_shipguybrushdeck.dlg, guybrush.dlg, adv_ocean_demo.scene checked).
- **The trial version's ending:** prologue.lua runs cs_demoEndMarketing instead of cs_demoEnd when
  IsRegistered() is false (the port: true, the full game).
- Leftovers of other versions: ui_text_ps3.dlg and ui_text_ipad.dlg (unused; ui_text_wii.dlg is
  referred to by ui.lua), ui_joymouse.scene (not a leftover - correction: the click-and-drag walking
  circle with its arrow, opened by directcontrol.lua's mouse mode at the first drag; the port draws it), french / german /
  russian .langdb besides english (the port: English only), an extensionless sk20_guybrushsitonbutt
  (a stray animation name, 1,717 bytes), _actors.aam, credits.txt (used by the credits).
- **The end cut-scene's camera "inside LeChuck" (weird shots that fill the whole screen after
  the strike) - improved.** cam_cutsceneChore, its field of view (30), clip planes and LeChuckDemon's
  agent place all match the real game at the same chore time (oracle demoendcam.txt, demoend3.txt,
  demoendagent.txt; the real game plays the cut-scene ~200 frames later, so compare by
  ControllerGetTime). The difference was his pose: after sk14_lechuckswordingut_tograbguybrush (block
  11.52 - 15.78 s) the real LeChuck keeps its pose (root 0.8 - 0.9 m back, 18.7 and 22.9 s; demoendpose
  .txt), the port held only the chore's last-ended resource (a head gesture) and under the idles, so he
  stood up where the camera is. Now (mixer.cpp chore_layers) every finished pose resource holds its
  frame at its last block's end, at its contribution there (most fade to 0: only the grab stays),
  under the chore's playing resources and over the idles, later-ended on top. TOMI_HOLD_LAST_ONLY=1:
  as before; TOMI_HOLD_FULL=1: at weight 1; TOMI_HOLD_LOG=1 lists the held ones. Shots at 18.7 / 22.9 s
  now show LeChuck's face behind the wheel as the real ones do. Still off: the real pose is ~80 % of the
  grab's (root local z -0.82 vs -1.01; LeChuck 0.2 m nearer), and Guybrush, held up in the grab, shows
  at the frame's left edge where the real shot has none. Opening frames 1650 identical, 3600 ~1000 px.

- **Languages in every version in the project folder.** Text = the .langdb files (each a full translation, ~2,400
  entries and 240 - 340 KB like the English); speech = one voice archive per chapter, English.
  - PC (GOG, chapters 1 - 5): English, French, German, Russian text in every chapter (chapters 3
    and 4: their data archives' file tables are encrypted - read with each chapter's own exe key,
    55 bytes before its Blowfish S-box, the same scheme as the .lenc scripts; tmp/hidden/
    ttarch_enc.py). GOG's goggame-1207659066.info declares English only; the game picks the file
    named by prefs_language.prop's "Game Language Database". Russian is Windows-1251 ("ГЛАВА 1 ...").
  - iPad HD (chapters 1, 2, 3, 5): English, German, Russian (no French); a language button
    (ui_menu_langbutton.prop). iPhone (chapters 4, 5): English, German. No iOS .lproj folders.
    Also 0_cms_prod.ttarch: bttf_english.landb / cms_english.landb (1.4 / 0.5 KB, a store module's
    texts - "bttf": Back to the Future).
  - Wii (Europe, WiiWare): chapter 1 English only (one english.langdb); only Nintendo's HOME-menu
    and strap screens are in 7 languages (eng, fra, ger, ita, jpn, ned, spa). Chapters 2 - 5: their
    main data is still inside the encrypted .wad files (only the banner / HOME parts are unpacked) -
    not readable here.

## 2026-12-17: every action of the Flotsam dock and beach runs (Game_RunSceneDialog of each use_/combine_/hint_ item, choices picked by a test thread, script_run 90000 frames)

- Dock 52 actions, beach 40: all ran to their end, 0 script errors. The Voodoo Lady (16 done) and
  the lab (5 done) were cut off when the drive disconnected, no errors until then - to run again.

## 2026-12-17: languages - French and German on the title screen

- **The PC data's languages:** english / french / german / russian.langdb (full translations,
  ~2,400 entries each). The voices are English for all: a line's voice is <its id>.vox, and the ids
  are the same in every database (none names its own voice data) - so another language is its text
  with the English speech, as the PC release. The fonts (weathered_sf_30, windlass_40,
  windlasslowercase_40 - the iPad's too) have the accented Latin letters (é, ö, ç: checked in a
  render) but no Cyrillic: Russian (Windows-1251) shows as accented Latin ("Âû òî÷íî...") - not
  offered until the port has a Cyrillic font.
- **Where: the plank under the main menu** - the iPad's menumain.lua puts its language flags there
  (ui_menu_flagEN / flagDE on ui_menu_item05; SetLanguage: LanguageSetDatabase,
  TextRefreshRenderedText, EngineFlushCache); the PC's menu has the same button, empty and not
  "Game Selectable". The port's Lua after menumain.lua (port_menu.cpp kMainHook) makes it
  selectable, shows the language's name ("English" / "Français" / "Deutsch", the ones whose .langdb
  is there) and steps to the next on a press (tap, click, the d-pad's Cross - the column's 5th):
  LanguageSetDatabase (which already set "Game Language Database" in the preferences and the game
  database), then Save(GetPreferences()) - kept with the preferences (17f0b40), read at start.
- The drawing copy kept dialog items' texts forever ("a dialog item's text does not change"): now
  looked up again when the game language changes (DialogStore::lang_gen).
- PC (PC data): the menu reads "Sauvegarder & Charger / Nouvelle partie / Options / Quitter /
  Reprendre la partie" and "Français" on the plank; UI_GetText('TextSettingsAudio') "Options
  sonores" / "Audioeinstellungen"; the opening's subtitles in French / German with the English
  voices (5 lines to 2400, as in English); tomi.exe: German chosen, restart - German. English (the
  default): the opening's 1650 / 2400 / 4000 and the Settings page byte-identical to a clean build.
  The Vita build compiles (e6890fa8 from a clean copy); not run on the Vita. (The plank now shows
  "English" on the title screen.)

## 2026-12-17: rigid triangle sets - Club 41's door slit opens

- The PC obj_doorflotsamtownclub41.d3dmesh has no per-vertex bones (no mWeights / mBoneIndices,
  mSkinningData / mBoneData empty) but one mBonePalettes entry of 2 bones, and each triangle set
  names its bone (mBoneMatrixIndex): sets 0 - 2 on bone 0, set 3 (the slit plate, 12 triangles) on
  bone 1, which obj_doorFlotsamTownClub41_slitOpen / slitClosed.anm turn. The port drew such meshes
  unposed: the slit stayed shut while the bouncer talked. Now a mesh whose sets name more than one
  bone gets each set's vertices on its bone at weight 1 (mesh.cpp; TOMI_NO_RIGID_SETS=1: as before);
  single-bone meshes stay unskinned (cheap). Meshes affected so far: the club door, the Keelhauler
  weathervane and printing machine, the town bell (Flotsam), obj_coffinmonkey and fx_cloudedeyes
  (ship). The slit now opens with the bouncer's eyes behind it (use_club41Door). Opening --scan 10
  against the old way: the 10 gate frames identical but 1770 (23 bytes) and 4600 (known), 17 frames
  differ by at most 28 bytes (1760 - 1830, the coffin).
- **Russian, with the port's own Cyrillic letters.** The game's fonts have Latin letters only at 0xC0 - 0xFF (and the iPad's are the same),
  so russian.langdb (Windows-1251) showed as accented Latin. tools/fonts/make_cyrillic.py draws the
  66 Cyrillic letters of Windows-1251 (Ё ё, А - я) from a font file into one atlas (white, coverage as
  alpha, common baseline and capital height) and writes src/engine/render/cyrillic_glyphs.inc
  (run-length coded, ~52 KB). Made from **PT Serif Bold** (ParaType, SIL Open Font License 1.1 -
  tools/fonts/PT_Serif_OFL.txt; downloaded from github.com/google/fonts ofl/ptserif, the .ttf kept
  out of the project). render/font.cpp gives every font a second set of glyphs for those codes, cut
  out of the atlas so that its baseline and capital height meet the font's own (measured on its
  "M": weathered_sf_30 baseline 38, capital 28), on a page of its own; FontData::glyph() takes them
  while the game language database is Russian (DialogStore::set_game_language_db /
  game_language_db -> fonts_use_cyrillic) - the same codes stay é, ö ... in French and German.
  Without the include the port builds as before and does not offer Russian.
- The plank now steps English -> Français -> Deutsch -> Русский. PC: the menu reads "Данные / Новая
  игра / Настройки / Выйти / Продолжить игру", the opening's subtitles in Russian (English voices).
  English and French, the Settings page: byte-identical to a clean build with the letters compiled in.
  The Vita build compiles (a7359f11 from a clean copy); not run on the Vita. Memory: one 1024 x 488
  RGBA page (2 MB) per font that is loaded (three in the game).
- **The held pose is the clip's last key before its end - the end cut-scene shot now matches.** The
  real LeChuck at 18.7 s stood at 80 % of the port's held grab, Guybrush likewise (oracle
  demoendguy.txt: Guybrush's head 1.245 2.625 -6.808, LeChuck's wrist_R 1.317 2.198 -7.536). Not a blend:
  sk14_lechuckswordingut_tograbguybrush's root is -0.82 back at 4.13 s and -1.01 at its full length
  4.267 s - that last key closes the loop (the first frame again), and the real game holds the frame
  before it. mixer.cpp held_time(): while adding the held poses (and the clips of a held nested chore)
  a clip's time is capped at its last key before the end. Now LeChuck's root and wrist_R match to the
  millimetre, his head and Guybrush's head within 6 cm, and the shot frames LeChuck's face as the
  real one (Guybrush out of frame). TOMI_HOLD_AT_END=1: the closing key, as before. Opening frames
  1650 / 2130 identical, 3600 ~2600 px.


## 2026-12-17: the Go To row's right arrow jumped at once

- The Go button is the Subtitles button narrowed by "Render Axis Scale" (0.3 x); its click box
  ("Extents Min / Max", which the scale does not change) kept the full width: on the menu it spanned
  x 0.18 - 2.74, over both arrows (0.05 - 0.69, 2.13 - 2.77) - a tap on the right arrow picked Go.
  Now Go's box is scaled with it (from the original button's extents, so a second build of the menu
  does not shrink it again), Go is a little wider (0.42) and the arrows sit further apart: arrows
  -0.32 - 0.32 and 2.60 - 3.24, Go 0.92 - 2.00 (port_menu.cpp). 0 script errors.
- **Tap targets on the deck match the real game** (oracle pickmap.txt: AgentAtScreenPos over a 48 x 24
  grid at real 8800 / port 4400). Both have LeChuck, Jacques and a large obj_islandRockOfGelato area
  (its "Extents" box, far away, covers the upper deck behind Guybrush in both). The real map's extra
  ui_inventory_arrowExpand at the right edge is the tab slid out because the PC's pointer rested on
  ui_main_inventoryTrigger (AgentIsUnderCursor true), not a port difference. Item use through the UI
  (mints picked, inventory closed, Game_OnMouseL on Elaine): use_breathMints_elaine runs.
- Adjusted with a later note on the pose: the right arrow at 5.30 (5.67 sat on the parchment's
  edge), the left at 3.12 (boxes 2.80 - 3.44 | Go 3.67 - 4.75 | 4.98 - 5.62 in the row's frame), and
  the label is the place's name alone ("Go To: Voodoo Lady" ran under the left arrow). Checked from
  the title menu (Menu_Switch(eMenuSettings), two page turns, Menu_OnMouseL on the right arrow twice):
  PortJumpPlace 2 -> 4, still in the menu, the row reads "Voodoo Lady < Go >".
- **The end cut-scene shot by shot (oracle demoendshots.txt) - inconclusive, recorded for the method.**
  The real game's "shot N" frames do not keep a fixed offset from its Lua frame count over this
  cut-scene (the shots ran 0 - 6 s ahead of the chore time the timeline demoendcam.txt gives for the
  same frame numbers), so shots there cannot be paired by frame. Compare by the chore's own time
  (ControllerGetTime) and positions instead: camera (demoendcam.txt) and LeChuck's pose (demoendpose /
  demoendguy) match. Pairs that do show the same moment (LeChuck's and Elaine's close-ups, Guybrush at
  night) show no difference worth a fix.


## 2026-12-17: hidden content, second pass

Method: every file of the data, menu and texture archives unpacked (10,522; tmp/hidden/all), then
for each file every way another file could name it - its name or stem as text in any file or
decrypted script, or its CRC-64 name hash in a scene, property, chore, dialog, mesh, style,
skeleton, input map, walk box, phoneme table or font (tmp/hidden/refs.py -> orphans2.txt: 3,036,
nearly all per-line face animations .anm and effect shaders .t3fxb, which are found by other
means). Every English text line (2,422) checked the same way by its id (langrefs.py ->
unused_lines.txt: 114 not used). Found, on top of the first pass:
- **A prototype's lines set on Melee Island (~75 lines, none voiced):** Guybrush at "The SCUMM
  Bar!", recruiting "Ignatius Cheese" (who defends his bar with insult arm-wrestling from "a greedy
  Australian"), two dart players, Deadeye Dave's "Palace of Prostheses", the Voodoo Lady ("Or maybe
  I've got an unbreakable five-game deal with Lucasarts"), Guybrush with no crew "to take me to
  Lucre Island"; the Cheese lines repeated under DESINGE as a speaker test. No dialog uses them.
- **Cut lines of the chapter:** De Singe on the skin sample and his "experimental Enlargorama", his
  exile story (the Queen's poodles); Elaine and LeChuck lines of the two cut demo dialogs; monkey
  noises. **Three of them are voiced** (114194816 "Sea monster, are you nuts?", 114195200 "Set sail
  for the Jerkbait Islands, Mr. Winslow!", 114195584 "LeChuck?! What kind of Voodoo trickery is
  this?!") - tmp/hidden/unused_audio/voice_*.ogg.
- **Console / demo text:** a PlayStation tutorial ("press the cross button ... L1 and R1"), "Game
  paused. Press SELECT to continue", "Purchase", "Thanks for playing the Tales of Monkey Island
  demo! ...", "Starting a new game will overwrite your existing save in slot number 1."
- **Two music pieces nothing plays:** hands-on-deck.aud (46 s) and ship-at-sea.aud (32 s), and
  main-theme-full.aud (95 s, the credits play other cuts) - tmp/hidden/unused_audio/*.ogg (the .aud
  files are Ogg Vorbis behind a 56-byte header). Also unused: amb_lightning_01/02/04,
  amb_shipmonkeys, fol_boltrattle_02, ui_arrowselect, ui_mapscribble_02, stinger-success-1.
- **Pictures:** a treasure chest in three materials (wood, metal, bolts, with bump maps) and a gold
  parrot's bump map - no mesh of Ch. 1 uses them; the PC's own arrow cursors (cursor_default /
  cursor_highlight, grey and green); a Voodoo Lady chair and shack door texture; baked-light pages of
  the beach, dock and jungle. Contact sheet: tmp/hidden/unused_textures.png.
- **Animations of characters not in the chapter:** sk03_idle_mommabosco (Momma Bosco, a Sam & Max
  character - a leftover of Telltale's shared female skeleton), sk03_idle_stinky /
  sk03_move_stinkywalk; De Singe examining an x-ray (sk20_idle_desingeexaminexray), Guybrush quick
  turns, a get-slapped action, monkey arm gestures, and ~250 face gestures nothing keys.
- **Other:** adv_flotsamjunglemap.wbox (a walk box of a jungle map scene that is not in the game),
  the windlass_40 / windlasslowercase_40 fonts, a scorpion skeleton (sk13_scorpion.skl), a palm tree
  skeleton, unused chores (the Merfolk idol wheels' spin chores, idol 2 - 4 "up", calendar light
  shows 2 - 4, a circular screen wipe, ui_main_message on/off).
Nothing found that a player can reach: all of it lies in the archives unused. The developer menu
(first pass) remains the only hidden thing the PC game itself can open.

## 2026-12-21: the title screen's language plank shows flags

- The plank under the main menu showed the chosen language's name; now it shows every available
  language's flag in a row - the chosen one bright, the others faded (alpha 0.4) - as the iPad's
  menu does (ui_menu_flagEN / flagDE there, the unselected at Render Constant Alpha 0.25). A press
  (tap, click, Cross) still steps to the next language.
- The flags are the port's own, drawn in code (render/font.cpp add_flags: the Union Jack for
  English, France, Germany, Russia, 3:2, with a thin dark edge): the PC data has no flag pictures and
  the iPad's are English and German only (ui_flag_en / ui_flag_de.d3dtx). Every font gets them as
  coloured glyphs at codes 0x10 - 0x13 (faded: 0x14 - 0x17), each about its capitals' size; text
  draws such a glyph in its own colours and without the shadow. The plank's text is those codes.
  TOMI_LANG_NAMES=1: the language's name, as before.
- PC data, frame 700: English bright, the row fits on the plank; German chosen: the German flag
  bright, the menu in German. Not run on the Vita.
- A tap or click on a flag now chooses that language (Cross, and a press beside the flags, still
  step to the next): render/text_layout.h text_char_at - the character of a text agent's line
  nearest a viewport x, laid out as draw_texts lays it out - given to the menu's Lua. Tested with
  taps queued at the flags (CursorSetPos + InputMapperQueueEvent 768 on the plank, frame 600): French,
  Russian, German, English each chosen; a tap between two flags takes the nearer. (The taps save the
  preferences: the test's prefs.prop in the PC data's Pack/saves was deleted after.)
- Two rows: English and French above, German and
  Russian below (half of the languages per row, rounded up; a "\n" between). The plank's Text Leading
  0.75 put the second row behind the skull under the plank: the flag rows use 0.62 and a Text Offset
  of (0, 0.12) - a flag 20 px tall at 1024 x 576, the rows 24 px apart, both on the plank.
  text_char_at takes the tap's y too (the line under it, as draw_texts stacks them). Taps at each of
  the four flags (from French): English, French, German, Russian chosen.
- More space between the flags: two
  spaces between the flags of a row, Text Leading 0.8 and Text Offset (0, 0.14) - both rows still on
  the plank, clear of the skull (PC render, 1024 x 768). Taps at each flag (PC, frame 900): French,
  German, Russian chosen; a tap in the gap takes the flag after it.
- **The hotspot key shows names instead of darkening.** port_menu.cpp now also wraps selectiondimmer.lua: SelectionDimmer_Show(true) (F4; the
  Vita's L: Game_OnButtonDimmerPress) starts a thread that, every frame, takes the scene's agents with
  "Game Selectable" that are shown and on screen, asks Game_GetPopUpText for each (the game's own
  hover name) and puts a copy of ui_subtitle_popUp with that text at the agent's selection point
  (AgentGetSelectionScreenPos -> AgentSetWorldPosFromScreenPos); labels are kept inside the screen and
  pushed down a line past one they would cover (width estimated from the letters, 1 % of the screen
  each; 12 lines at most). Release hides them. No darkening (PortDimHotspots = true in Lua: the
  game's darkening, as before). Deck: Important Monkey, LeChuck, The Legendary Rock of Gelato, Cannon,
  Quarters Door, Hatch; the beach: 13 labels. No script errors.

- **Guybrush's head thrown back talking to Winslow on the dock: fixed.** In flotsamDock_guybrush_winslow.dlg the background chore
  bg_flotsamtowndock_winslowblocker (a 5 s loop, rank -2) has Guybrush look at Winslow (look-at
  priority 1), and the dialog's chore plays guybrush_headgesture_oneframetiltup (89, ag_head) over
  it. The port turned the head ~20 deg further up on top of the gesture. Real game (oracle
  winslowlook.txt: probes on his head and neck every 30 frames): the head is the animations' alone,
  within ~3 deg of the port with no look-at; the blocker chore does play there at full weight
  (winslowbg.txt). LeChuck at the monkey (opening 43-53 s, look-at priority 3) sits under his own
  chore's head gestures (40, 41) and holding idle (1 + 1000), yet the real head needs the turn at
  full weight (lechuckheadall.txt, LeChuck's head every 0.5 s of the whole opening: 5.8 deg mean
  with it, 8.1 when those layers covered it, 25 deg at 46-53 s). So a look-at turns the head over
  its own controller's mix, and higher controllers' head animations cover it as any value:
  renderer.cpp scales each look-at by 1 - mix_cover_above (mixer.cpp: other controllers' layers
  ranking above the look-at in the flat mix order, one priority by its largest weight, masked by
  the resource groups). Guybrush at Winslow now 4.1 deg mean off the real head (20 before);
  LeChuck unchanged. TOMI_LOOKAT_OVER_ALL=1: every look-at over the whole mix, as before;
  TOMI_LOOKAT_LOG prints each look-at's mix priority and cover. Note: the port's Lua probes
  (AgentAttachToNode + AgentGetWorldPos) read the pose without look-ats; compare port heads with
  TOMI_BONE_LOG instead.
- **The jungle's and the finale's cameras (oracle scene_flotsamjungleday_1 / scene_finale, cam_*.txt,
  junglestart.txt).** Real vs port at 4800 after LoadScript at 1200:
  - Finale: both draw cam_cutsceneChore at the same place; the real game at its own "Field of View"
    30, the port at 38 - keyed by env_shipguybrushdeck_enter_1_e1_35.chore (one key, 38 at 6.8 s of
    19.8 s) and kept after the chore had ended. Now every camera returns to its own fov / near / far
    (Camera::base_*: its keys at setup, CameraSetFOV) at the start of each frame, before idles,
    chores and animations key them (TOMI_CAMERA_KEEP_KEYED=1: as before). Error 47.5 -> 24.2 (left:
    Winslow's pose - he faces the camera in the real frame, gestures in the port).
  - Jungle: the real game ends on cam_nav, the port on cam_nav_backarea. The port's SceneOpen takes a
    few frames; at 1202 trigger_backarea saw Guybrush still at (0, 0, 0) (inside its box) before
    cs_guybrushDiscoversMachine (1205) placed him at (-0.41, -0.67, 4.20) - the trigger pushed
    cam_nav_backarea, game.lua pushed it again, the exit popped one. The real game opens the scene
    and runs its start scripts in one go (a 46-frame load stall: its first script frame is 1247, the
    cutscene already on). Now no trigger is tested in a scene's first frames (Scene::fresh, 6;
    TOMI_TRIGGERS_AT_OPEN=1: as before). Error 50.2 -> 13.0; the deck, beach and dock starts differ by
    a few hundred pixels of idle phase, the Voodoo Lady and lab not at all.
  - TOMI_FOV_LOG=1 names the chore that keys a camera's field of view.

- **Look-ats, corrected rule (replaces the cover rule of d69c8b8, "Guybrush's head thrown back" above): "look-ats off" hold.** The cover
  rule (higher controllers' head animations cover a look-at) broke the Elaine conversation on the
  deck: real Guybrush and Elaine heads (oracle elaineheads.txt, probes every 30 frames of
  demo_guybrush_elaine.dlg from 8700) fit the old rule (Guybrush 6.2 deg mean, Elaine 15.0) and
  not the cover rule (10.8, 19.4): their style idles (sk20_idle_guybrushcocky, Elaine's tied-up
  idles) rank over the background chore's look-ats and must not take the head from them. What
  sets Winslow apart is Guybrush's style idle sk20_idle_guybrushproud: it carries three
  Procedural_LookAt resources with no Target Agent (head, guybrush_eye_L/R; priority 50, block
  0.94-1.94 of its 2.67 s loop), and they are pose resources (mbNoPose 0), so like any pose they
  hold after their block. The port dropped target-less look-ats. Now (lookat.cpp / renderer.cpp)
  they are kept as "look-ats off": they turn nothing, and lower-priority look-ats on the same host
  bone count only by 1 - their weight; a target-less pose look-at holds at its last block end
  (looping controller: from the loop before). Proud Guybrush thus never looks at anyone. Results
  (port TOMI_BONE_LOG vs the real probes): Winslow 5.8 deg mean (old rule 18.3, without the hold
  15.2), Elaine conversation Guybrush 6.2 / Elaine 15.0 (as the old rule), LeChuck's opening 4.8
  (unchanged). Holding every pose look-at (TOMI_LOOKAT_HOLD=all) gives the same numbers here;
  default only the target-less ones hold (TOMI_LOOKAT_HOLD=none: none). TOMI_LOOKAT_OFF_IGNORED=1:
  target-less look-ats do nothing, as before. The decompiled Procedural_LookAt_Value::ComputeValue
  (0x1f8ecc) gives the look-at as a mixer value with contribution 1 (GetLookAtQuat 0x1f83b8).
  Open: Elaine's head 15 deg off in her conversation either way (and 0.3-1.5 m off in place: her
  swinging), not the look-at.
- **Elaine's 15 deg / 0.3-1.5 m in her conversation: the ship's rocking phase at the dialog's
  start, which differs between runs. Not a port difference.** Elaine hangs from obj_shipPirateA,
  which LeChuck's idle chore adv_demo_lechuckvoodoomonkeysfaceguybrush.chore (70 s) rocks with
  obj_shippirate_watermovementviolent.anm. Within the conversation the port's rocking has the real
  speed and shape (oracle shippiratea.txt: ship x -9.7 .. -8.6 .. -10.0, rot.x +-2.3), but it starts
  at another phase: in this real run the idle's clock crawled between the opening's end and the
  dialog (19.96 s at frame 5000, 20.20 s at 8690, then normal speed: 20.27 at 8710, 21.13 at 8760;
  lechuckidleclock.txt) and the ship sat almost still, while a separate real run (the recipe) had the
  idle at 6.66 s at 8700 (lechuckidle.txt) and the port has 14.0 s. So the deck's time before the
  dialog runs differently in the oracle runs (loading, or the original not advancing what nobody
  sees - not settled); comparisons of anything the idle moves should align the idle first.
- **End cut-scene: Guybrush (and the cutlass on him) dropped out of LeChuck's grip at 15.8-17.6 s
  and stayed up at 24.2-26.4 s: fixed (two hold bugs).** The side-by-side of the end cut-scene
  (oracle demoendshots3.txt, 12 shots with the chore's time; the port within 0.05 s) matched except
  at 17.4 s, where the real cutlass is in LeChuck's hand and the port's was gone. The cutlass hangs
  from Guybrush; Guybrush's node is held by sk14_lechuckswordingut_tograbguybrush (block 11.52 -
  15.78 s, contribution 1 until 24.18 s, then 0) over bg_demo_lechuck's blocking on the deck (that
  dialog background chore plays in the real game too, demoendbg.txt).
  1. chore_layers kept the finished pose resources in one list per thread, and a nested chore playing
     at the same time (over 15.7 - 17.5 s) ran chore_layers again and emptied it: the held grab was
     lost until that chore ended. Now one list per nesting level (TOMI_HOLD_SHARED=1: as before).
  2. A held pose counted by its contribution where its block ended (1); the real game follows the
     contribution keys after the block - the grab ends at 24.18 s and Guybrush is on the deck from
     24.9 to 26.4 s. Now the contribution at the current time (TOMI_HOLD_WEIGHT_AT_END=1: as before).
  Real vs port 23 - 63 s (demoendhold.txt: LeChuckDemon's root / right wrist probes, Guybrush's node,
  every 15 frames; demoendguynode.txt 14 - 28 s): Guybrush 0.105 -> 0.007 m mean, LeChuck's root
  0.083 -> 0.043, wrist 0.068 -> 0.050; left over: the cut edges at 24.1 / 26.3 s and LeChuck's wrist
  at 29.3 - 29.8 s (0.4 - 0.8 m, as before). The opening's heads (lechuckheadall), the Elaine and
  Winslow conversations: unchanged. The rest of the side-by-side matches; the opening's too
  (openingshots2.txt, 13 shots): only depth of field (an option, off by default) and the port's
  subtitles differ. TOMI_HOLD_LOG now names the agent, time and nesting depth.
- **End cut-scene, LeChuck's wrist 0.4-0.8 m off at 29.3-29.8 s: no difference.** Sampled every frame
  (oracle demoendwrist.txt; port TOMI_BONE_LOG --scan 1), the arm lift of
  sk14_leChuckDemon_sk20_action_guybrushWithdrawSword peaks at 3.10 m at 29.64 s real / 29.60 s port
  and is down again at 29.92 / 29.90 s: 1-3 frames apart. The 15-frame samples of demoendhold.txt
  caught the 0.3 s motion at different points. (The real game ran at ~15 fps with a Lua thread
  logging every frame: give such runs a longer watchdog limit, 1100 s.)
- **Installed on the Vita: 2780898, sha256 61ca05c8...** - a clean rebuild in
  tmp/wt-fresh (ninja clean; TOMI_VITAGL_LIB=tmp/vitagl/libvitaGL.a, the shader cache;
  without the uncommitted renderer.cpp edit). PC: the opening and Beach, Dock, VoodooLady, Lab, jungle
  5, Finale 0 script errors. script_run.exe does not link at 2780898 (port_menu.cpp's
  tt::text_char_at lives in the render library) - to be fixed with the frame-rate work.
- **Winslow at the wheel (finale) - idle animations' constant node values.** After the camera fix the
  finale's remaining difference was Winslow: real (0.358, 3.039, -3.481) facing +z, port
  (-0.632, 3.039, -4.212) facing +x (oracle winslowpos.txt) - his scene start. The real place is the
  constant node value (flag 0x4000000, relativeNode) of his idle, sk15_idle_pirateBSteerShip.anm
  (in sk15_idle_piratebsteership.chore, set by env_shipguybrushdeck_enter_1_e1_35's "Winslow"
  resource). The port applied constant node values only where the chore's blocking had faded out
  (or the chore attaches the agent); now also in an idle chore (Controller::owner) with no blocking
  track for the agent - idles are applied before the playing chores, whose blocking still places
  over them. TOMI_NO_IDLE_NODE=1: off. Only 12 animations carry a constant node value (mostly walk
  strides, not idles). Finale error vs real 24.2 -> 17.5; the opening, Voodoo Lady and lab
  unchanged, the beach / dock / jungle only in Guybrush's pulsing hand glow.

- **Guybrush's T-pose now and then: fixed.**
  A new log line, "pose <agent>: no animation on the body (...)" (once each time an agent's layers
  have no track for its skeleton's root; the rest pose would show), found it on the deck: Guybrush's
  idle adv_demo_guybrushkeepaliveanxious.chore is 60 s long and loops, and its body idle
  sk20_idle_guybrushanxiousship.anm (pose resource) begins 0.198 s into each loop. Between the loop's
  start and that, nothing played and nothing was held (a hold needed a block already ended in this
  loop): the rest pose for ~5 frames every 53 s (the idle runs at 1.137). Same for Jacques at the
  start of LeChuck's 70 s idle adv_demo_lechuckvoodoomonkeysfaceguybrush (his idle begins at 1.44 s).
  chore_layers now takes `looping`: in a looping chore a pose resource not yet begun in this loop
  holds its last block's end from the loop before (TOMI_NO_LOOP_HOLD=1: as before). Looping: the
  walk animator's idle / forward sources, controllers with looping set, and the agents' idle
  controllers (priority -1000000). Deck to frame 9000: Guybrush bare 3 times before, none after;
  no character bare any more (props without animations - sails, cannons - remain). The Elaine,
  Winslow and opening head checks: unchanged.
- **Nipperkin slid instead of walking: fixed.** The port's walk animator (FootstepSystem,
  footsteps.cpp) followed only agents with "Footsteps - Sound files"; WalkAnimator::Update is every
  walking agent's own, footsteps only listen. Nipperkin has no footstep sounds, so when the beach
  dialog and cs_nipperkinLeaves move him (by their blocking) his legs kept the idle. Now every agent
  with a "Walk Animation - Forward" key gets the walk clock (sounds still only for those with sound
  files). New walkers (TOMI_WALK_STARTS=1 logs who starts and stops): Nipperkin and Marshall on the
  beach, Nipperkin on the dock, GuybrushCredits in the end titles; nobody on the deck or in the
  opening (the rocking ships do not set anyone walking). TOMI_WALK_ONLY_FOOTSTEPS=1: as before.

## 2026-12-21: LeChuck's voodoo swirl on the deck matches the real game (the open note under the lite glow)

- The note "the port's swirl covers more of the sky than the real one" came from pictures taken at
  different moments (tmp/fpsprobe/rings/cmp_4600.png: another camera in the real shot). Measured now
  (oracle swirlprobe.txt, 40 samples): on the deck (cam_nav_wobbleAnimation, fov 30) the real
  fx_voodooswirl has Render Global Scale 1.75 and Render Axis Scale (1.5, 1.69, 1.35) - the port's
  exactly - parent obj_shipPirateA, its place wandering -9.3 .. -7.9 / 2.8 .. 3.6 / -7.7 .. -6.7 with
  the ship (port -8.06, 3.14, -7.38); the camera at (7.8, 1.8 .. 2.4, -0.5) in both. (In the opening's
  cut-scenes its axis scale is 0.15, as the port's.)
- Same-time shots (oracle swirlshots.txt, real 8800 - 9600, port 4600 - 5100): the swirl spans the same
  width (over the hint text in both), the real one at times gone between pulses; LeChuck's hat glows as
  brightly in some real frames. No difference to fix. (The tab at the right edge in the real shots: the
  proxy's pointer on ui_main_inventoryTrigger, as noted under the tap-target map.)

## 2026-12-21: the crash at ~1473 s (build 61ca05c8 = 2780898) - out of memory in decode_texture again

- Dump psp2core-1797851632 (tmp/vita/crash4; module base 0x8103d000, ELF tmp/wt-fresh/build-vita/
  tomi_game): draw_scene -> Renderer::texture -> load_texture -> decode_texture -> operator new ->
  __cxa_throw -> terminate -> abort. Not too much in use: the log's last line before it (1445 s,
  the dock) has C heap 89.9 MB used of the arena's 132.8 MB, against the 136 MB limit - the heap is
  fragmented, and a picture's 1 - 3 MB block found no gap. (plat_heap_free() = limit - used then
  says ~46 MB free, so the read-ahead's 40 MB guard does not see it.)
- Fix (texture.cpp): load_texture frees the file's bytes before decoding (the parsed MetaValue holds
  its own copy: one copy less at the peak), and a std::bad_alloc while reading or decoding one
  picture is caught - logged ("texture X: out of memory - not drawn"), the picture not drawn
  (cached as missing until the location change's release forgets it) instead of abort.
  TOMI_TEX_OOM_ABORT=1: as before. PC: frames 1500 / 4000 identical to the old way, the dock 0
  script errors. Vita build e03c5c75 (185d425 + this).
- Still open (memory and speed work): the fragmentation itself - the arena grows to
  the limit while a third of it is gaps; the read-ahead guard should look at the arena, not the
  bytes in use.
- **Open: the finale's horizon (port: a dark brown band; real: dark teal sea).** The band is
  obj_oceanMonkey (hidden in the port, the horizon matches the real frame; in the real game it is
  shown, alpha -1 - oracle oceanmonkey.txt). Its texture's "Render Lighting Groups" entry
  (tile_oceanmonkey.d3dtx -> Guybrush) lights it with the character lights, which leave the far
  water dark. Real draws (oceantrace.txt, trace 4800 55): solid part draw 77 and blended part draw
  161, both vs d043616d / ps e2b02d1b (per pixel: three point lights c0 - c2 x faded N.L from the
  vertex shader's c9 - c11 / ranges c7 / c8, a directional c3, plus ambient c4, x texture). Draw 77:
  c0 - c3 = the Guybrush group's lights, c4 = 0 - as the port's. Draw 161 (blended): the same lights
  but c4 = (0.719, 0.719, 0.719), which no ambient light in the scene has - where it comes from is
  not found; giving the port's blended part that ambient did not reach it (the light blocks are
  shared per group). Next: why the blended part gets 0.719, and whether the port's per-group block
  sharing hides a per-part difference.


## 2026-12-21: Settings' "Resolution" row (Full / Performance) on the Graphics page

- A "Resolution" choice, Full or Performance, for the Vita's GPU
  share of a frame (13 - 19 ms on the beach; 720 x 408 brings it under 16.7). The engine side is
  185d425 (plat_resolution_chosen / _choose, resolution.txt; the Vita's drawing size fixed at start).
- The row: a copy of the Depth of Field row's label and button (port_menu.cpp, the Go To row's clone
  helper) on the page's free corner - the left column under FPS Counter (row y -3.65, as Frame
  Rate's on the right). The button reads "Full" / "Performance" and switches; the label reads
  "Resolution", or "Restart to apply" while the saved choice is not the one this start draws at. The
  d-pad reaches it (Up / Down, Cross / Left / Right switch).
- Only where the platform has the choice (the Vita); the PC's page is unchanged (byte-identical
  with and without). TOMI_RES_ROW=1 shows the row on the PC with a choice kept in memory: checked
  there - "Resolution / Full", a press "Restart to apply / Performance". Not run on the Vita.
- **Beach arrival: Marshall's legs filled the shot at 15.5 - 20 s; fixed (agents a chore has not
  animated yet take the first frame of its next pose resource).** Side by side (oracle
  beacharrivalshots.txt, beachlegs.txt) the real game shows only Guybrush on the sand there. Same
  camera (beachcam.txt: cam_cutsceneChore, place and 30 deg as the port's), same Marshall node and
  visibility (beachmarshall.txt) - but his skeleton (beachmarshallbones.txt) stands still 0.9 m back
  (root (22.842, 0.386, -1.922)) until 17.7 s: the first frame of sk20_action_pirateAWalkToStop (block
  from 17.94 s; the walk sk20_move_pirateAWalk is disabled, mbEnabled 0). The port played his idle at
  his node. chore_layers: when none of an agent's resources in a chore plays or has ended, the pose
  resource whose block comes first gives its first frame, over the agent's idles (shift -6000 + 4 x
  start, as held poses) - the bones' counterpart of the node rule below it, and what the real
  opening shows of Guybrush off screen (no motion at all, bonesweep.txt). Port root now (22.842,
  0.386, -1.922) to the millimetre. Unchanged: the head checks (Elaine, Winslow, LeChuck's opening),
  the end cut-scene vs demoendhold.txt, the opening's 13 shots (2 differ by < 400 px), the end
  cut-scene's shots. TOMI_NO_FIRST_FRAME_HOLD=1: as before.
  Seen in passing: at 43.8 s of the end cut-scene the real Guybrush holds the glowing cutlass and
  the port's shows none - to look at.

## 2026-12-21: the Vita log of build 61ca05c8 (24 min: ship, beach, dock) - a new agent no longer flushes every lookup
- **Read:** tmp/vitalog/log_1221_1224.txt, the first log with the "long frame ... timed (ms)" lines.
- **Found:** after both arrivals (beach 714 s, dock 1205 s), 3 - 9 s of 0.2 - 0.6 s frames, each
  "scripts ~110, triggers ~65" plus "update after the drawing (the property sets' structure changed)".
  On the PC (render_shot -x "1200:LoadScript('Dock.lua')", TOMI_STRUCT_LOG=1 now also marks each
  frame's end) Dock.lua makes the 20 fx_container_infectedHandGuybrush_fx agents one every other
  frame (1220 - 1258). Each AgentCreate went through PropCache::create (bump) and
  structure_changed: every set's remembered key answers and has_parent answers went, so the
  scripts' property reads and the triggers' list rebuild started from scratch each such frame.
- **Fix:** a set create() makes new, that no set inherits from, changes no other set's answers:
  only the shape count moves; World::create_agent gives its parents through
  PropCache::parents_given (inherited list updated, the new set's own memos). A set that was
  there already: everything goes, as before. TOMI_MADE_FLUSH_ALL=1: as before.
- **Checked:** dock frames 1218 - 1262 (PC bench): update 8.4 -> 1.8 ms a frame (scripts 4.9 -> 0.6,
  triggers 3.0 -> 0.3), drawing 186 -> 90 ms. Script calls and results identical over 1500 frames
  (API logs), the dock picture identical; 46 items 0 script errors; 9000 frames 0 script errors.
- **Not fixed, seen in the same log:**
  - Dialog preloads stall the frame: demo.dlg 20.1 s at New Game (loading screen); in play
    demo_guybrush_elaine.dlg 1.8 s (429 s), flotsamBeach_guybrush_nipperkin.dlg 3.2 s (775 s),
    flotsamDock_guybrush_winslow.dlg 2.2 s (1439 s).
  - VRAM runs out at location changes: "VRAM 0.5 MB" (beach 714 s), "VRAM 0.0 MB, RAM 25.9 MB" (dock 1203 s);
    the loading screen's first drawings take 13 - 17 s, then 3 - 4 s of 0.2 - 3 s frames ("not smooth").
  - A cut-scene's first pose: env_flotsamtowndock_cs_meetwinslow 1.6 s in chore apply / skinning (1418 s).
  - Dialog starts: dialog + sound 0.2 - 0.7 s (343, 440, 548 s).

## 2026-12-21: what chapters 2 - 5 need

- Each chapter's PC scripts decrypted with its own exe key (key 0xB8 before the S-box; chapters 3
  and 4: the data archives' file tables encrypted the same way, their chunks plain deflate) -
  tmp/chapters/scripts.py, ch1..ch5/*.lua (69 / 71 / 55 / 67 / 62 scripts); GETGLOBAL names
  counted per chapter (calls<n>.tsv, where<n>.tsv).
- Script functions named: 276 / 272 / 271 / 271 / 273; the port lacks 49 / 50 / 50 / 50 / 53. Chapters
  2 - 5 together: 279 named, 225 ported, 54 lacking = chapter 1's 49 (same call sites: tools, setup,
  _project, vector maths, physics.lua only) + 5 new: AgentCollide (ch2 map.lua, ch5 episode.lua),
  AgentGetWalkAnimatorIdleController (ch3 / ch5 finale.lua), ShaderHideTexture (ch4 episode.lua x3),
  DialogJumpToBranch (ch5 crossroadsswordfight.lua x3), PropertyImportKeyValues (ch5 episode.lua x2).
- Data: the same file types in all five; meta-stream class versions (type hash, version hash) of
  every file's header (classes.py): all the same as chapter 1's except D3DMesh::TriangleSet
  (version b3c77f19, chapters 2 - 5). Not read by the survey: 26 files of chapter 3, 61 of chapter 4
  ("read past end of data" - the encrypted archives' last chunk?). Wiki chapter 17 has the table.
- **The beach's blown paper.** obj_paper2
  stayed at its scene start (26.49, 0.80, 3.32) and only blinked (its visibility keys). The real one
  flies across the beach in gusts, looping with paperidle_beach.chore (36.8 s; oracle paperbeach.txt,
  paperparent.txt): its parent is obj_paper_parent while it flies. That chore is obj_paper_parent's
  idle; it nests fx_paperFlap.chore under obj_paper2, and the nested chore's "default" (its 20-key
  "default blocking" and its attachment of "default" to obj_paper_parent, keeping the world place)
  means the agent listing it - obj_paper2 - not the idle's owner. The port took "default" as the owner:
  it moved and attached obj_paper_parent instead. Now nested blocking and nested attachments resolve
  "default" to the listing agent (TOMI_NESTED_DEFAULT_OWNER=1: as before). The port's path now equals
  the real one point for point (8 s earlier: the real game's load); the opening, dock, lab, jungle and
  finale frames unchanged.


## 2026-12-21: the 5 script functions only chapters 2 - 5 call, ported

src/engine/script/api_later.cpp (kApiLater; TOMI_NO_API_LATER=1: stubs as before), from the iPad
functions (out/decomp/ch25_api.c, ch25_b.c - not in git):
- AgentCollide 0x3450ac: both agents' Selectable boxes at their world transforms through
  IsOverlapping 0x117818 -> bool (no visibility test). triggers.cpp agents_overlap (the trigger
  boxes' separating-axis test).
- AgentGetWalkAnimatorIdleController 0x3858a8: the WalkAnimator's idle controller (+0x18) as a
  controller object, nil if none -> World::idle_controllers[agent].
- ShaderHideTexture 0x3a0220 (agent, texture, hide): the RenderObject_Mesh texture slot (stride 0xdc,
  count +0x1c0) whose texture is that one gets +0x1b = hide, +0x1d = 1 (dirty); first match only.
  Here texture_overrides[texture] = "" (the renderer's "overridden with nothing: not drawn"); false
  removes that entry only (a ShaderOverrideTexture of the texture stays).
- DialogJumpToBranch 0x361c5c (id or nil = GetCurrentDialog, branch) -> true when the active
  DlgDlgInstance's current branch instance took the name at +0x48 - the port's
  BranchRun::pending_jump, already followed by branch_update. DialogSystem::jump_to_branch.
- PropertyImportKeyValues 0x3917b8 (dst, src [, filter]) -> ImportKeysValuesAndParents 0x15748
  (src, true, true, filter): src's own keys (unless src has flag 0x10000; with a filter only keys the
  filter has, parents searched) into dst, then per parent of src: its keys the same way
  (recursively - so a parent's value overwrites src's own, as the original's order), and the parent
  added to dst's parents unless there already, flag 0x10000, or (with a filter) not the filter.
  Chapter 5's ghost_on / ghost_off.prop hold one key each (D3D Mesh).
Checked on chapter 1's data (script_run / render_shot, PC): AgentCollide self true, other agents
false; Guybrush's idle controller playing; DialogRun McGee + DialogJumpToBranch(nil, "MAP") at once:
the choices become the map branch's four ("So I can investigate the winds!" ...) instead of the
first four, without the jump unchanged; ShaderHideTexture('Guybrush', 'sk20_guybrush', true): his
body gone, hands left; hide then show: frame byte-identical; PropertyImportKeyValues of
sk20_guybrush into a new set: keys and parents (player, looker) there, with a filter only looker.
New-game frames 2400 / 5000 byte-identical to a clean build. 0 script errors. Vita build compiles
(58e8c5ba, clean copy); not run on the Vita. Wiki chapter 17
updated (297 of 896 ported; chapters 2 - 5 lack only chapter 1's 49 leftovers).
- **Installed on the Vita: edd8983, sha256 c718ffea...** - clean rebuild in
  tmp/wt-fresh with tmp/vitagl/libvitaGL.a (the 20:49 one: hooks, the safe shader cache and the
  draw timers of a11d726, off unless fine-timers.txt). PC: opening 9000 frames and six locations 0
  script errors. parts-serial.txt is still on the Vita (harmless now: the helper-core parts are off).

## 2026-12-22: the jungle's endless monkey noise

- The Vita log (tmp/vita/play5, build c718ffea, 16 min): 369 "sound drift: amb_monkey.wav
  ... jumped", and the other looping ambience the same (amb_flags_lp 551, amb_beebuzz_01 374,
  amb_fireburn_lp 339, the printing press 290 ...). FlotsamJungleDay_JungleSFX plays amb_monkey
  (and boar / bees / birds) through Sound_PlayAndUpdate as looping ambience. Two kinds of jump, each
  an audible restart: (1) around the loop: the mixer wraps at the file's end while the controller's
  time is still just short of it ("played 0.01 s, the game's 4.67 s") - the port jumped back near
  the end; (2) stalls: the game clock lags the audio, ~0.66 s, past the 0.65 s limit.
- Fix (sound_system.cpp, Parameterize's drift): a looping sound's drift is measured around its
  loop (fmod by the file's length, the shorter way round) and the jump goes to the loop position;
  looping music and ambience allow 2 s before a jump. TOMI_SOUND_DRIFT_STRICT=1: as before.
  Not checkable on the PC without audible play (render_shot / --mute run no mixer); to check in the
  next Vita log: the drift lines on looping ambience should nearly vanish. Jungle 5 0 script errors;
  Vita build 2ea8b040.

## 2026-12-22: loading and memory (patches 0001 to 0014)

- **The game never asked for the extended memory.** param.sfo had ATTRIBUTE2 = 0 (our vita-mksfoex writes 0
  when it is not told; newer ones write 12), so the game had the standard 256 MB of main memory. Now 12:
  365 MB. It takes one install of the .vpk with VitaShell. The C heap's size is chosen as the program starts
  (ld --wrap=_init_vita_heap): 200 MB with at least 300 MB free, else 136 MB as before.
- **Opening a location was quadratic since 040cb00**: PropCache::inherited() searched every property set for
  every set. Now counted per parent as parents come and go (ParentList). The dock's World::open: 2,363 M ->
  206 M instructions. TOMI_INHERIT_CHECK=1 compares both answers.
- **DXT mipmaps straight from the compressed blocks** (render/dxt_mips): same bytes (tests/dxt_mips_check),
  about a quarter of the ARM instructions.
- **A location's models and pictures read and unpacked on all cores** while the loading screen is up
  (render/load_many, Renderer::load_ahead): in the archive's order, each compressed chunk once, 2 - 8 MB at a
  time. serial-load.txt: the old way.
- **The meta parser**: each type's way of being read worked out once (MetaPlan): animations 5.7 times fewer
  instructions, chores 3.7, dialogs and languages 4 - 6. All 11,302 files give the same tree.
- **The drawing order**: opaque parts were sorted by GL name and address, so by the order they were loaded in.
  Of two parts at the same depth the first drawn wins. Loading ahead changed that; GpuTexture::seq /
  GpuMesh::seq (the order of first use) keep it as it was.
- **Chapter 1 could not be finished: the idols and the map's unlocked places could not be clicked.** What the
  player can click is one flag in the original, the property "Game Selectable", and AgentSetSelectable writes it.
  The port kept a second flag and wanted both. map.lua unlocks places whose property is false in ui_map.scene;
  the jungle's script switches an idol's wheels by the opposite of the property. Found by an automatic player.
  TOMI_SELECTABLE_FLAG=1: as before.
- **The finale crashed when the map on the deck was clicked**: its chore attaches obj_spyGlass to Winslow, and
  that agent is not in adv_ocean_act3.scene. apply_chore read its name for a log line before it checked.
- **The game got stuck when a view was opened again** (the island's map at its 8th opening here). The scripts'
  handles go by memory address; forget_scene marked a closed scene's handles as gone but left them in the table,
  so the next agent at that address got a dead one (fxcontainer.lua:76 and :285, then no click on the map did
  anything). Agents and scenes now leave the table as controllers already did. TOMI_KEEP_DEAD_OBJECTS=1: as before.
- **Guybrush was held far outside jungle 1**: De Singe's looping balcony chore went on after the location change
  and took hold of the new location's Guybrush, so the merfolk machine could not be used. A location change now
  ends the old location's chores and animations (World::stop_old_chores); a dialog that is told to stop ends its
  background chores. TOMI_KEEP_OLD_CHORES=1: as before.
- **The game hung at random** (seen when choosing the dock on the map: the map closed, the location did not change).
  A script's handle to a thread was the ScriptThread's address, and an ended thread's address soon goes to a new
  one: ThreadIsRunning(old) in game.lua:768 said that a change was still going on. ThreadKill(old) could also stop a
  wrong thread, directcontrol.lua's among them. The handle is now the thread's number, never used twice.
  TOMI_THREAD_BY_ADDRESS=1: as before.
- **An automatic player** (tests/port/player.lua, script_run --play) plays chapter 1 from a new game to the credits
  in about 2 minutes, with clicks through our own picking. It found the five blockers above.
- **render_shot's pictures depend on the clock**: the game seeds its random numbers with os.time(), and lua_Number is
  a 32-bit float, so the seed changes every 128 s. Compare two builds inside one window.
- Checked on Linux with the PC data: 9,900 frames over all kinds of places, 992 of 992 compared pictures the
  same as f48fc76a's. **Not run on the Vita yet; the seconds saved there are not known.**
- **Put in on 2026-12-23**: a batch of patches (0001-0014: extended memory, quadratic location opening, DXT mipmaps, parallel load-ahead, meta parser, drawing order, selectable flag, thread handles, automatic player) applied with `git am` on f48fc76 in tmp/wt-patches (branch patches-loading), clean. Checks on
  Windows: the ten gate frames, old (f48fc76) and new rendered side by side in the same clock window, all
  byte-identical, 0 script errors; the automatic player (script_run --play) "THE CHAPTER IS WON" at frame
  187,530, 0 script errors in 250,000 frames; the Vita build (clean, TOMI_VITAGL_LIB=tmp/vitagl/libvitaGL.a)
  compiles and LINKS (tomi.self f63d5b81) and its TOMI.vpk has ATTRIBUTE2 = 12 (check_memory_setting.py).
  An uncommitted TOMI_CAM_LOG line was committed first (0de2d6e), then patches-loading merged.
  Still to do: the .vpk installed once with VitaShell (the memory setting is read from the installed app), and
  one play on the Vita for the log lines of the loading changes.
- **Copied to the Vita: ux0:/TOMI-extended-memory.vpk** (tmp/wt-patches/
  build-vita/TOMI.vpk of patches-loading 01223b2, sha256 27bb5941..., eboot f63d5b81, ATTRIBUTE2 = 12), next to
  the old ux0:/TOMI.vpk, which is untouched. To be installed with VitaShell; until then the Vita
  runs the earlier eboot.

## 2026-12-23: the Vita log of the extended-memory build (play6), and the sounds that never ended

- **play6** (a play-through; tmp/vita/play6/log.txt, eboot f63d5b81 = patches-loading 01223b2,
  the .vpk installed with VitaShell): `memory: 352 MB free at the start, C heap 200 MB - the extended memory`, vitaGL
  94 MB of RAM free at the start (play5: 49). 6.4 minutes logged; the log ends while the game ran at 30 fps. No dump
  from this build: of the card's three newest, two are another program's ("scooby watchdog" thread, no tomi module),
  one the Dec 22 02:16 build's tomi_read_ahead thread waiting on its condition (an exit).
- **Loading** (loading screen on to off; play5 in brackets): beach 12.3 s (46.1), dock 14.3 (46.2), jungle screens
  8.0 - 9.2 (16.2, 14.9), the dock again 15.9 (24.9). Every one ended "4 s after the location was drawn, not smooth":
  the 4 s always ran out (frames of 80 - 180 ms after a load: snapshot 26 - 48 ms, GPU sync 20). The dock's pictures
  loaded ahead in 4.9 s the first time, 7.9 s the second.
- **Stutter outside loading**: frames of 200 ms or more 4.2 a minute (6.3), of 500 ms 0.2 (1.7), of 1 s 0.2 (0.7). The
  one long frame, 1.7 s, was the island map's first opening (draw items 1,289 ms: its models and pictures, not loaded
  ahead). Mean 25.8 fps.
- **Memory**: the animations kept at every location change (147 MB of the heap left at the beach, 76 at the second
  dock); there C heap 116 MB used (arena 131 of 200), VRAM 0.4 MB left, vitaGL RAM 68 MB.
- **The monkey noises were still there** (f48fc76 had only fixed the loop's wrap-around): 3,023 drift jumps in 6.4
  minutes, amb_monkey.wav 647 of them, more and more of them at the dock. Three causes, each checked in the real game
  (tests/oracle/junglesound.txt) or the iPad code:
  1. **ControllerDisableTimeSync did nothing.** In the original it sets PlaybackController flag 0x8000
     (luaControllerDisableTimeSync 0x38c818): UpdatePlaybackControllers (0x337ae0) then advances the controller by
     the unscaled time, so it never parts from its audio, and Sound::Parameterize (0xe4824) never has to move it.
     Sound_PlayAndUpdate (the jungle's direction sounds, the dock's flags, presses and sea), the music and the
     ambience set it. Here those ran on the game's clock and jumped at every stall. Now: no drift jump with 0x8000.
  2. **Sounds the scripts started never ended.** A location change makes the Lua state anew (ScriptManager::Load:
     Shutdown, DeleteAllScriptObjectsAndThreads, GarbageCollect). In the real game four looping copies of a sound,
     with time sync off, music, ambience or nothing, were all gone one location later, and copies with
     ControllerDrift (flag 0x40000, luaControllerDrift 0x38c540) still played two later: Sound_PlayMusic and the
     ambience set it, and the music finds its controller again by name (ControllerFind("Music")). Here every sound
     went on ("Sounds go on", World::stop_old_chores): each jungle screen's FlotsamJungleDay_JungleSFX loops
     (monkeys, boar, bees, bats) stayed at the volume of the moment Guybrush left, one more of each per screen, and
     played at the dock. Now World::end_script_sounds, just before the Lua state is made anew, ends every sound a
     script started that does not drift; ControllerDrift sets 0x40000.
  3. **SoundPlay's volume and fade-in were ignored.** LuaHelperPlaySound (0x3a2dbc): the second argument is the
     controller's contribution (SetContribution right after SetName), a third, not 0, a fade-in (FadeIn instead of
     Play; the default at 0x3a31ec is 0.0). JungleSFX's first copy, SoundPlay(sound, the door's distance volume, 3),
     played at full volume at once, far doors too. Now as the original.
  Switches: TOMI_NO_CONTROLLER_FLAGS=1, TOMI_KEEP_OLD_SOUNDS=1, TOMI_SOUNDPLAY_FULL=1 (all three: as before).
- **Checks**: on the PC (tmp/wt-patches, fcea72d + this change): the probe of tests/oracle/junglesound.txt gives the
  real game's answers (the copy without drift gone one location later, the three with it still playing two later);
  the jungle's own direction sounds (monkeys, bees, sea of jungle 5) end at the change to jungle 6 and none reaches
  the dock (before: all still there); drift jumps over 5,500 frames of jungle and dock 331 -> 121, none of a sound
  with time sync off (script_run has no audio device: its mixer stands still and every sound looks behind, but it
  shows which ones are moved); SoundPlay(sound, 0.5, 3) gives 0.00 -> 0.25 -> 0.50 over 3 s, SoundPlay(sound, 0.3)
  0.30; the ten gate frames byte-identical with all three switches on, 0 script errors; the automatic player "THE
  CHAPTER IS WON" at frame 187,530 (as before), 0 script errors in 250,000 frames, 69 location changes ended
  sounds. Not yet heard on the Vita.
- **The game's own scale now applies too**: sound.lua starts the music and the ambience with SoundPlay(sound, its
  volume x the scene's music or ambience scale, the scene agent's "Scene - ... Scale" property times a factor per
  kind) and fades them in from silence to that; here they started at 1 whatever the scale.

## 2026-12-23: the Vita log of f63d5b81 (tmp/vita/play6) - the trigger check's two slow parts
- **Trigger callbacks, ~240 ms (54.6, 56.5, 104.9, 105.6, 334.3 s):** each is the zone trigger
  starting a town music piece (town-bar, town-glass, town-jungle, town-newspaper, town-desinge:
  1.4 MB .aud each). SoundSystem::length read the whole file on its own, then start read it again
  (file()): twice off the card. length now parses the head of the file() copy the channel keeps.
  PC, three starts in one frame ("sound start", new timer): 1.55 -> 0.65 ms a frame.
  TOMI_SOUND_LENGTH_READ=1: as before.
- **Trigger lists, 45 - 130 ms (each arrival; the dock at 243 - 248 s on every frame):** the lists
  were made again whenever the structure count moved (any key made in any run-time set) and asked
  every agent's has_parent twice. Now made again only when agents come or go or the inheritance
  count (memo_generation) moves, and each agent keeps its answer (Agent::trig_kind) for its set
  and that count. PC dock arrival: trigger lists 0.2 -> 0.0 ms a frame. TOMI_TRIGGER_LISTS_SHAPE=1: as before.
- **Checked:** API logs identical over a 2400-frame dock walk with the stick (camera triggers
  cam_nav_bridgeActive, cam_nav_jungle fire the same); 46 items 0 script errors; 9000 frames 0
  script errors; the Vita build links.

## 2026-12-23: people sit, stand and jump at the wrong moment (patches 0022 to 0029)

- **Report: not all animations ran correctly - Nipperkin sat when Guybrush was not talking and stood when he was talking to him, and this changed every time during the conversation. Check that everything is animated correctly and that all bones are placed correctly on the model.**
- **Nipperkin: "User Idle 1".** At each choice the talk's waiting chore (bg_..._dialogIdle) sets the speakers' "Style Idle" to
  that name. It is no mood: the agent's own property "User Idle 1" (to 5) has the chore, here
  bg_flotsamTownBeach_nipperkinGazetteKeepAlive.chore. StyleSystem looked for a mood, found none and stopped the idle, so he
  fell back to sitting at his table. The same with D'Oro, McGee, Winslow, Crimpdigit and De Singe.
- **Bones: all right.** Every mesh bone of every character finds its joint, and the rest poses agree.
- **All animations of the chapter gone through**: the player plays the chapter with every frame posed (nothing drawn), and
  TOMI_POSE_CHECK reports each jump of a character between two frames. Before 2,331 jumps, now 1,547, most of them at cuts. The
  rest were looked at one by one: placements at cuts, PathAgentFacePos (turns at once in the original too), fast moves and jumps
  in the clips themselves (the hand slipping off the wheel; the flying paper at its loop, the same in the real game's recording).
- **What was wrong, each measured against the recordings in tmp/oracle where there is one:**
  - the pirates' moods are written for the agent "default", and that moved nobody;
  - animations counted inside their blocks. They count by their keys at every moment: Guybrush in the opening 12 -> 1 mm off,
    Elaine 4 -> 2, LeChuck's head 1.16 -> 0.91 degrees, MonkeyA 16 -> 11 mm. Four special rules (held poses, loop hold,
    first-frame hold, weight at the end) fell away;
  - a clip at its very end showed its first frame (t = length wrapped to 0);
  - a chore inside a chore: its priorities were added to the outer one's, its contribution counted once instead of twice, and
    its keyed values only for its first use and one level deep;
  - look-ats inside inner chores and idles were left out;
  - the walk animator has three idles, the port had one: Guybrush in a T-pose on his own ship in the last part;
  - his walking and running clips on Flotsam keep their speed as keys (1.6 and 3.2 m/s), and he went at 1.2 for both;
  - the priority given to ChorePlay / PlayAnimation did not count for the pose: De Singe's table half tilted and jumping;
  - AgentGetWorldPos of something on a bone gave the feet (the gap noted in this log in phase 2, with MonkeyA on LeChuck's
    wrist): the poxed hand's glow rose from the ground.
- Cost, thousand instructions a frame of the update and the posing on the PC, before -> now: dock 4,031 -> 4,117, deck 4,043 ->
  4,304, beach 3,287 -> 3,225, the last part's ship 1,994 -> 2,193.
- **Not known: the engine's own heights** (walk animator, moods, triggers' -999, glances' -597). They were put in an order that
  fits every recording; a recording of the real game with a trigger's chore over a walk would settle -999.
- **Still open:** after a turn the port's step is up to 0.15 s behind the real one's (stairs, 20261216_195929).
- **0015 to 0029 have not run on a Vita yet.**

## 2026-12-23: the broken pictures and the stutter of play6 (patches 0015 to 0021)

- **Report: still a lot of stuttering and fps drops, and new graphical glitches: the background jungle
  texture at the docks does not render properly.** Loading is 3 to 4 times quicker (beach 46.1 -> 12.3 s, dock 46.2 ->
  14.3 s), the extended memory works (C heap 200 MB), the longest freezes in play went from 7.1 to 1.7 s.
- **The broken pictures: uploads while the graphics chip draws, again** (r34 / r35, 2026-12-15). load_ahead hands a
  location's pictures over one right after the other, and the loading ring drawn in between was still being drawn when the
  next one came. gfx_gl.c now waits for the chip before every upload when something may still be drawing
  (gfx_gl_drawing), and for the copies after it; loading comes before any scene of the frame is drawn
  (Renderer::preload_first). loose-uploads.txt: without the wait.
- **The stutter: the sound's core was overloaded.** "audio: peak" comes every 5.1 s when the sound keeps up; in play5 and
  play6 the gap grew to 7 - 9 s with the location changes. The sound thread has the highest priority on core 2, so the
  posing piece that landed there waited: 195 of play6's 267 frames over 70 ms have 20 ms and more of "pose jobs", up to
  153. The biggest part were the old places' looping noises, each unpacked on and on (47 at once in the automatic player's
  run): ended by 3edfaa7's end_script_sounds. And beside that: silent sounds are not unpacked, short ones keep their
  samples (PcmStore), the mixing makes no divisions a sample any more: together 7,677 M -> 2,120 M instructions for the same
  80 s.
- **A tick in every sound**: the mixer took the last sample before a refill from the buffer's end, a 0, 0.09 s after
  each start and at each round of a loop.
- **The town's music held the picture 0.24 s at each new part**: 1.4 MB read twice, once for the length alone (dd44fdd:
  once). Lengths now come from the first 4 KB (load_described), files from 96 KB on are read by the background thread.
- **After arriving, 4 to 6 frames a second for up to 5 s** (play6, 243 - 249 s), hidden behind the loading screen the rest
  of the time: all eight location changes waited the full 4 s, "not smooth". The scripts make their effects one a frame,
  and each new agent had every key and list looked up again, from the second visit on every set's remembered answers too.
  PropertySet::stamp, KeyMark, AgentPick (scene/agent_pick.h) and WorldMirror::add_agents ask only about what changed.
  AgentPick takes the place of dd44fdd's trig_kind, for the triggers and for the footsteps, moods, lights and texts.
- **"draw submit" 158 / 232 / 602 ms: specular_fit**, 120,000 powers for each new eccentricity, in the frame that first
  showed it. Now 1,001 of them, while the model is loaded; the same result to the bit.
- **Read one by one in the middle of a frame**: the map (1.7 s), the menu's first page, a cut-scene's things. load_ahead
  works in play too (joined with 17ea518: hidden scenes a little a frame), and what a playing chore will show is loaded
  from its start on.
- **Path finding read freed memory** (WalkBoxes::find_path: a reference into the vector it adds to): a wrong path
  or none, at random. Found by playing the chapter under AddressSanitizer.
- **The finale's horizon is solved** (the 0.719 of 2026-12-21): it is the part's own mAmbientColor. The real game
  uses it as the ambient light of a part whose light group has no ambient light; with one, that light alone counts;
  parts with a light map get none. The oracle logs show it: LeChuck's beard swirls 0.388 / 0.355 / 0.339 (ps c6,
  2026-12-12 12:09), the finale's sea 0.719 (ps c4, 2026-12-21 12:19), the opening's sea light_ocean_amb only (ps c2,
  2026-12-12 18:27). 48 parts have one and no light map. TOMI_NO_OWN_AMBIENT=1: as before.
- Open: 1,086 ms in "scripts" at 118.3 s of play6 (jungle 5, just after the loading screen). Nothing here takes that long,
  and the background reader stood still at the same time.
- **0015 to 0021 have not run on a Vita yet.**
- **Put in on 2026-12-23**: a batch of patches (0015-0029: the broken pictures and stutter fixes, and the animation fixes 0022-0029) applied with `git am` on 17ea518 in tmp/wt-patches (branch patches-animations), clean; merged as b2a5ce3. Checks on
  Windows: the ten gate frames with the old switches of 0016 and 0022 - 0028 set are byte-identical to 17ea518's, rendered
  side by side in one clock window; without them 600 and 1050 are the same and 1500 - 4600 changed, as meant (0.04 - 1 %
  of the pixels; 1500 and 4600 looked at: whole). **Those new pictures are the gates from now on** (tmp/animgate/new*.png).
  0 script errors. The automatic player: "THE CHAPTER IS WON" at frame 176,370 (187,530 before: Guybrush's own walking
  speed), 0 script errors in 250,000 frames. tests/oracle/junglesound.txt and the jungle-to-dock probe give the same as on
  3edfaa7. The Vita build (clean, TOMI_VITAGL_LIB) compiles and LINKS: tomi.self 573ffdf5, TOMI.vpk a075d99e, ATTRIBUTE2 =
  12. Not installed yet.
- **Installed on the Vita: eboot 573ffdf5** = main a4ce208 (the merge b2a5ce3 of patches
  0015 - 0029 on 17ea518, so with 3edfaa7, dd44fdd, 2952024 and 17ea518), copied over f63d5b81, sha256 compared. Only the
  eboot: the extended-memory .vpk was installed with VitaShell before play6. ux0:data/tomi_pc/parts-serial.txt is still
  there and read by nothing.
- **The docks' background still broken on 573ffdf5** (Vita screenshot 13:08, tmp/vita/shots/now_130818.png: the
  jungle backdrop behind the buildings a blue square of noise; the shot itself clean, not a split). So 0017 did not cure
  it. An empty ux0:data/tomi_pc/serial-load.txt was put on the Vita (a test: the old
  one-by-one loading instead of load_ahead on all cores; read at start). Whole with it: load_ahead is the cause; still
  broken: something else. To be taken off again afterwards.
- **LeChuck's green in the opening (compared with the "Do ya mind?" scene): no difference.** The port's
  -f 2200 is the cut-scene before Guybrush arrives; the real LeChuck is not green there either, his
  lights the same (oracle lechuckgreen.txt). Green comes with play: light_leChuck_fill_A turns
  (0.15, 0.65, 0) and light_ShipAGlowLeChuck intensity 1 (real 6100, port 5500: it loads sooner;
  lechuckgreen2.txt), both in the port. The close-up itself (cs_demoEnd at 3.0 s) matches the real
  one (tmp/light/lc_dym_cmp.png). The poxed hands' glow spheres pulse (scale 3 - 6.5) on LeChuck's
  hands in both (handglow.txt; AgentGetWorldPos leaves the bone out, the drawing does not). Left: the
  gameplay sky's green streaks differ by time; not compared at the same chore time.

- **serial-load.txt did not cure it**: with it on (log "serial-load.txt: on"), the screenshots show the same
  noise on the ground before Club 41's door (now_132046.png) and in the jungle's bushes (now_132401.png). So not
  load_ahead. Next suspect (from an earlier port): DXT mip chains uploaded down to 4 x 4, where the RGBA path stops at
  16 x 16 (an earlier port found that uploads under 16 damage vitaGL's pool); with VRAM full the pictures sit in RAM, next to each
  other. **Installed: eboot 6c8ad393** (main a36e313: 573ffdf5's code plus dxt-mips-16.txt), and an
  empty ux0:data/tomi_pc/dxt-mips-16.txt put there. serial-load.txt left in place.
- Two other questions: **the gangplank "missing" after the fire** is the game's own swap (cs_climbAnchorChain hides
  obj_gangplankNarwhal and shows obj_gangplankNarwhalBurnt; the same in the port's run from bot_027.save). **Guybrush off
  screen after the Winslow talk**: cam_nav_dockFollow has no "NavCam - Animation", and update_navcams skips such a
  nav cam (nav_track null), so it stands still (49 - 56 degrees off Guybrush; the same on 17ea518). NavCam::Update
  0x41189c (tmp/navcam_update_decomp.c) has a second, per-mode part for that; left for the pose work.
- **The dock's follow camera after the Winslow talk (on the Vita: Guybrush off screen, the camera
  not following): fixed - nav cameras without an animation, and a dampen of 0.** The scripts make
  cam_nav_dockFollow the view after "Be seeing you!"; it has no "NavCam - Animation" and mode 8
  (EnumMode, the PC exe's names in order: 1 eNone, 2 eLookAt, 3 eOrbit, 4 eAnimation_Track, 5
  eAnimation_Time, 6 eAnimation_Pos_ProceduralLookAt, 7 eScenePosition, 8
  eDynamicConversationCamera), reference agent cam_nav_dock, distance 5, target Guybrush's LookHere
  + (0, -0.05, 0.25), dampen 4. update_navcams skipped every nav cam without a track. NavCam::Update
  0x41189c (tmp/navcam_update_decomp.c): mode 8 places the camera "Dynamic Conversation Distance"
  from the target point towards the reference agent's position and looks at the point (Node::LookAt);
  mode 2 stays (or at "Home Position") and looks; both eased by dt x dampen (AnimBlendAccumulate /
  AnimBlend<Quaternion>), and a factor <= 0 turns the blend off - the camera goes there at once.
  Real game (oracle dockfollow.txt: Game_EndScene('Dock'), CameraPush('cam_nav_dockFollow'),
  Guybrush placed at four spots): the port now matches at all four - camera place to the millimetre,
  forward within 1.1 - 1.9 deg - once the reference cam_nav_dock (always active, mode 4, dampen 0)
  also moves: the port eased its track time by dt x 0 and so never moved it. A dampen of 0 now moves
  at once (modes 4 / 5 too). That also moves the deck's cam_nav_wobblePosition (dampen 0) after the
  opening: gate frames 4000 and 4600 change, and the real deck camera (oracle deckcamfollow.txt, frames
  8400 / 8690) is where the new port puts it ((7.801, 1.942, -0.432) real, (7.800, 1.941, -0.429)
  new; before (7.512, 1.704, 0.491)) - the other eight gates are byte-identical. The case
  (script_run bot_022.save + tmp/camprobe/probe.lua + player.lua): after the talk Guybrush is 5 - 6
  deg off the camera's axis (49 - 56 before). Automatic player: THE CHAPTER IS WON, 0 script
  errors; script_run 9000 frames 0 errors; the Vita target builds (world.h changed: rebuild it whole).
  TOMI_NAVCAM_NO_PROCEDURAL=1 (no modes 2 / 8), TOMI_NAVCAM_DAMPEN0_HOLDS=1 (dampen 0 frozen): as
  before; TOMI_NAVCAM_TT=<cam> logs a track camera's track-time search.

## 2026-12-23: saving and loading gone through, (patches 0030 to 0033)

- **Do saving and loading work correctly?** They work: saving, saving over, loading
  from the pause menu and from the title screen, the automatic save and Resume Game, all with clicks on the PC. Three faults
  found, all in what the game looks like or does after a load.
- **How it was checked:** the automatic player saves at every step of the story: 100 saves. Each was loaded and saved again, and
  the two files compared part by part; then the player went on from each; and a picture at each save was laid beside one after
  loading it.
- **What a character holds lay at its feet after a load.** A save held which agent a thing is attached to, not which bone
  (the original's SaveGame::AgentInfo: mbAttached, mAttachedToAgent, mAttachedToNode). 224 things in the 100 saves, most of them
  hidden; seen: Crimpdigit's bottle, the bomb on the clothesline. Now in a part of its own at the file's end ("NODE", with its
  length: an older build skips it, a damaged one costs only the bones). A thing saved loose is let go too. Back at the same place
  after a load: 36,811 of 36,811 attachments. TOMI_SAVE_NO_BONES=1: as before.
- **An idol of the jungle did not answer after a load next to it**, 3,000 to 4,000 script errors in 6,000 frames of the player. A
  load runs the place's script with the place itself as the last one, and that way in leaves out
  FlotsamJungleDay_SetIdolSelectables, so the script's own list of the idol's wheels is empty. port_menu.cpp calls it before
  FlotsamJungleDay_EnterScene when the script has not. TOMI_NO_IDOL_FIX=1: as before. **Perhaps the original's own fault**
  (the oracle could tell: save next to an idol, load, click it).
- **The Save & Load page: the "story so far" over the buttons.** The page has a cover above the text (layer 1, the text 0) and two
  planes with no opacity at all that only write depth. The port drew every text after everything else. Now a text with "Text
  Render Layer" is drawn before the first see-through part of a higher layer, and such planes write depth while a text in the
  world is shown. The words of a menu page also no longer stand there before the page has faded in. TOMI_TEXT_ALL_LAST=1: as
  before.
- **The game's own rules, not faults:** in a conversation "Sorry, you can't save right now."; a save made with the map open
  loads into the jungle; the ship's haze and the island come by after a while, as after a normal arrival.
- **Same as before:** the ten gate frames and 100 pictures through the chapter to the pixel. 5,800 damaged saves under
  AddressSanitizer and UBSan: no finding. 60 loads in a row: 37.2 to 40.1 MB of heap.
- **Found: "Text Background" is never drawn** (texts that are boxes). Done in 0038, see below.
- **0030 to 0033 have not run on a Vita yet.**

## 2026-12-23: the broken pictures at the docks, cause and cure, (patches 0034 and 0035)

- **Report, 00:32: the background jungle texture at the docks does not render properly** (blue blocks of noise in the sky; the
  grass at Club 41 and jungle bushes too). Patch 0017 (wait for the chip before every upload) and serial-load.txt did not cure it;
  0017's explanation was a guess, and wrong.
- **Which picture:** the noise on now_130818.png covers exactly the triangles of env_flottownbgc_alp (512 x 512 DXT5, the clouds).
  Drawn with the data of the beach's tile_wooddarkred_a, begun 5,376 bytes behind its start, the square looks like the one on the Vita
  (correlation 0.38; every other place and picture tried 0.16 or less), the smaller levels too. So the picture never
  got into its memory, no level of it.
- **Cause:** vitaGL's vgl_reserve_data_pool hands out pieces without any alignment; sceGxmTransferCopy refuses DXT3 / DXT5 data
  (RAW128, units of 16 bytes) that does not start at a multiple of 16; vitaGL does not look at the answer. A DXT1 picture with a
  4 x 4 level is 8 bytes over: all DXT5 pictures after it in the frame are lost until the next one. env_flottownbga and bgb come
  after an even number of DXT1 pictures and are whole, bgc after an odd number. One picture a frame never shows it; load_ahead
  (0005) hands over several. Perhaps r34's wrong textures were this too.
- **Made to happen off the Vita:** gfx_gl.c and vitaGL as ARM code on a pretended chip with that rule: of the docks' 286 pictures 17 to 20
  broken, depending on when the loading ring is drawn in between; with dxt-mips-16.txt 0 (nothing is 8 bytes over any more).
- **Cure (0034):** the processor stores DXT pictures itself, all levels in one piece (dxt_store.h, vglTomiTextureMemory);
  chip-uploads.txt: as before. The ring buffer's pieces are multiples of 16. Refused copies are counted and logged. 0 of 286 and 0 of
  1,057 broken (289 before). **vitaGL has to be built again.**
- **Also gone:** vitaGL asked for a picture's memory again at every level and had to move it once the memory had gaps: 5,019 moves, 888 MB,
  over the chapter's 1,057 pictures in the pretended memory. Loading should get faster, most of all the second visit to a place.
- **Not run on a Vita yet.** The chip's own answer has not been seen; the log would show it now.

## 2026-12-23: the half-second freezes in play, (patches 0036 and 0037)

- **Seen in the Vita logs, seven times in 64 minutes** (crash4 1316.3 and 1319.4 s; play6 log-previous 331.3; play7 log2 202.2, 466.7, 557.8 and
  561.3): one frame of ~530 ms with nothing new on the screen, 494 - 524 ms of it in "GPU sync" (466.7: in "present (GPU wait)"). The same as
  the "530 / 547 ms, not explained yet" of 2026-12-16.
- **What it looks like:** sceGxmFinish sleeps until the chip's signal; now and then a signal is missed and its time limit wakes it. Always the
  same half second, whatever the picture.
- **0036:** plat_video_sync looks at the number the chip writes at each scene's end (vitaGL's query_fence) every 0.1 ms (vglTomiFinish in
  vitagl_tomi.patch). gpu-wait-sleep.txt: as before. After three seconds in all without the number it goes back to sceGxmFinish by itself.
- **Not proved and not run on a Vita.** If ~500 ms still come in "GPU sync", the chip itself stands still, or it is a screenshot taken over Wi-Fi.
- The first second of each start in the same timer ("GPU sync 1011" at 6.2 s) is something else: vitaGL's start picture fading out
  (SPLASH_FADE_SEC 1; make NO_SPLASHSCREEN=1 would leave it out).

## 2026-12-23: the game's fades and dark sheets ("Text Background"), (patches 0038 and 0039)

- **Never drawn until now:** a text's box in "Text Background Color", at least "Text Min Width" x "Text Min Height" (units of 100 font pixels,
  as "Text Width"), around the same point. In the whole chapter only sheets over the full picture use it (and the debug buttons):
  ui_overlay (black; ui_overlay_fadeIn / fadeOut.chore key the alpha; white at the two explosions), ui_overlay_text (hidden),
  ui_inventory_fadeOutBlocker (0.25), ui_menu_blocker (0.6, layer -30), fx_textBackground of adv_common.scene ("Text World Space Z": behind
  Guybrush; fx_poxFlareUp_guybrushVoodooLadys / guybrushLab, cs_seizeNarwhal, use_wishingWell), obj_guybrush_bgAnger,
  text_toBeContinued.
- **When they show in the chapter** (the automatic player, frames at 30 a second): New Game out and in; 27,519 the opening's explosion, white for
  0.1 s; 52,193 the docks' explosion, 0.7 s; fades at 71,637, 110,150, 161,221, 162,189, 184,586; the pox 79,859 to 80,048; the end card
  186,614 to 186,851; the credits' end 193,000. Every one goes away again.
- Drawn by the text's own layer (0032's way), before its letters. With depth of field on, the ones with a depth of their own are left out.
  no-text-boxes.txt / TOMI_NO_TEXT_BOXES=1: as before.
- **Not known:** a margin round a box with real words; whether the inventory's rolled edge at the right is darkened in the original too (it is an
  opaque part, drawn before the sheet, as the oracle's draw trace has it: opaque first).
- **Not run on a Vita yet.**
- **Put in on 2026-12-23**: a batch of patches (0030-0039: saving and loading, the broken pictures at the docks, the half-second freezes, the fades and dark sheets) applied with `git am` on 807bdd7 in tmp/wt-patches (branch patches-pictures), clean; merged as f8144e9. Checks
  on Windows: the ten gate frames byte-identical to 807bdd7's, rendered side by side, 0 script errors; the automatic
  player "THE CHAPTER IS WON" at frame 176,370, 0 script errors. **vitaGL rebuilt** from 2bdbe89 with the new
  tools/vita/vitagl_tomi.patch (the old library kept as tmp/vitagl/libvitaGL-before-0034.a, the old tree's diff as
  tmp/vitagl-before-0034.diff): under MSYS2's make the compilers found no temporary folder ("Cannot create temporary
  file" in the Windows folder, also from PowerShell and with TMP / TEMP set at the call), so CC / CXX got -pipe
  (build_vitagl.sh, dfc907a); nm shows vglTomiTextureMemory and vglTomiFinish. The Vita build (clean, TOMI_VITAGL_LIB)
  compiles and LINKS: tomi.self 6efc32fd, TOMI.vpk 351275d3, ATTRIBUTE2 = 12. Not installed yet.
- **Installed on the Vita: eboot 6efc32fd** = main f8144e9 (patches
  0030 - 0039 on 807bdd7: the pictures written by the processor, the GPU wait on the chip's counter, the fades,
  saving and loading, and the dock follow camera 54b529a), built with the rebuilt tmp/vitagl/libvitaGL.a;
  copied over 6c8ad393, sha256 compared. ux0:data/tomi_pc/serial-load.txt and dxt-mips-16.txt removed (the
  dxt-mips-16 look was not reported before this). parts-serial.txt still there, read by nothing.

## 2026-12-23: the hitch at the first words with someone, (patches 0040 and 0041)

- **Seen in the Vita log** (play7, Winslow, 116.3 s): frames of 164, 373, 157, 71, 88, 75 and 79 ms ("dialog 124", "idle apply 259"); at later
  lines and at a cut-scene's start 94 to 212 ms.
- **Cause:** taking the files apart, more than reading them. The world, the sound and the subtitles each read and parsed every chore that
  starts, in that frame; a parsed chore takes forty times its file. The animations and moods came on top, and the background thread was
  reading the same talk just then.
- **0040:** when a place opens, all moods of its people and the first words of their talks go to the head of the background list
  (TOMI_NO_PEOPLE_AHEAD=1: as before). The background thread makes of each chore what the world, the sound and the subtitles need to start it
  (scene/chore_ready.h; ready-chores-off.txt / TOMI_NO_READY_CHORES=1: as before). Talks are read ahead again after the animations
  were thrown away at a location change. Whoever stops the background thread gets its turn after the chore in hand.
- PC, the four frames of Crimpdigit's first words: 43.3 -> 7.5 million instructions, 84 -> 9 files read. Over the chapter the starts of
  talks and cut-scenes over 2 ms: 80 frames with 298 ms -> 40 frames with 130 ms.
- **Rule of thumb from the Vita logs:** a million instructions of parsing cost the Vita 7 to 9 ms.
- **The gates and the clock:** the scripts seed their random numbers with os.time(), which moves every 128 seconds as a 32-bit float. Two
  runs further apart differ in hair and idles, whatever the build (wiki 5.4).
- Checked: the chapter won, 22,633 events the same; all 1,900 chores the same made before / now / in the background / by both threads at once.
  **Not run on a Vita yet.**

## 2026-12-23: opening the map, the close look and the menu, (patch 0042)

- **Seen in the Vita log** (play5, 873.8 s, the second opening of ui_examine): 299 + 148 ms, "scenes 151, scripts 74, triggers 62".
- **Cause:** each of the scene's agents (ui_map 60, ui_examine 114) threw away every remembered answer of every property set three times, and
  the frame after looked everything up again. The scene's file was read and parsed at each opening, and its agents were looked for one by one
  through the whole list, each name made lower case for each comparison.
- **0042:** a new set that nobody inherits from leaves the others' answers alone, also when only the agent's own run-time set from a saved game
  names it (PropCache::create's heir). Sets still there from the last visit are kept. Scene files: the agents by name; the
  interface's and the referenced ones stay parsed; Scene::data is gone, only the scene's own name is kept. A set remembers where its
  parents are until sets are dropped (ParentList::set). The interface's 94 chores are read in the background.
  TOMI_OPEN_FLUSH_ALL=1 and TOMI_PARENTS_BY_NAME=1: as before.
- PC, the frame of the opening and the next: map 54 -> 26, close look 65 -> 23 million instructions.
- Checked: the whole chapter with TOMI_PROP_MEMO_CHECK=1 and TOMI_INHERIT_CHECK=1, no stale answer; the same 22,633 events; 100 saves loaded and saved
  again, byte for byte the same. **Not run on a Vita yet.**

## 2026-12-23: models and pictures loaded in the middle of play, (patch 0043)

- **Seen in the Vita logs:** play7, 407 to 436 s: 124, 133, 195 and 354 ms at camera changes and lines, all of it "draw items"; play6: the map's
  29 models 425 ms over its first frames, 17 ms a picture and 22 ms a model behind the loading screen.
- **Cause:** load_ahead loads what is visible or shown by a playing chore. What is hidden when a place opens was read, unpacked and handed
  over in the frame that first showed it: over the chapter 215 frames with 634 models and pictures (PC, the automatic player).
- **0043:** render/later_loads.h. The background thread reads and unpacks what the open scenes' agents name and is not loaded, and the pictures
  that chores put in place of others (ready_chore_pictures, World::chores_swap); the drawing takes over 3 ms' worth a frame, 15 under the
  loading screen (Renderer::load_later). Renderer::keep: ui_examine, ui_map, ui_dialogbox, ui_dialog_base, ui_joymouse and the ui_item_* pictures are
  read while the title menu is up and stay. load-when-shown.txt / TOMI_LOAD_WHEN_SHOWN=1: as before. 10 frames left over the chapter.
- **Memory:** at most 9 MB of C heap and 18 MB of graphics memory more a place, 1 and 10 MB that stay; nothing more ahead under 24 MB of
  graphics memory or 40 MB of C heap. vitaGL takes video memory first: plat_video_ram_first takes the free part away with vglAlloc while a kept
  picture is handed over, so that it lands in main memory.
- Checked: tests/later_loads_check (all 1,448 models and pictures); 170 pictures of six saved games and the ten gate frames the same with and
  without; thread checker and memory checker 0 findings. **Not run on a Vita yet.**

## 2026-12-23: the game's own saves, (patch 0044)

- **Seen in the Vita log** (play7, 87.8 s, half a second after the docks' loading screen went off): 257 ms, "scripts 120", with SaveGame
  101_auto.save in it. The game saves by itself 35 updates after each arrival at the docks and at some points of the story, 16 times over the
  chapter.
- **Cause:** all property sets that changed at run time (1,000 at the first visit, 3,500 late in the chapter; 0.3 to 1.1 MB) were copied, then
  written out byte by byte, in that frame. The file itself went to the card on a thread already.
- **0044:** PropertySet::written keeps a set's form in the file until the set changes (touch(), or its parents). SaveLoadManager::prepare writes
  a few that changed each update, 32 for 90 updates after a scene opened, else 3. A loaded game's sets bring theirs along.
  TOMI_SAVE_ANEW=1: as before; TOMI_SAVE_CHECK=1: every kept piece compared with its set at each save.
- PC, one save late in the chapter: 20.7 -> 3.5 million instructions. The files are the same byte for byte: 100 saves of the chapter, and 100
  loaded and saved again. **Not run on a Vita yet.**

## 2026-12-23: the drawing works out only what changed, (patches 0045 to 0049)

- **Seen in the Vita log** (play7, 487 s at the docks): draw scenes 27.5 ms in the median, 31.1 in one frame of ten: draw items 11.3, draw
  collect 5.6, draw submit 8.5. With the snapshot and the wait for the chip nearly all of the 33 ms: any extra work drops a frame.
- **Counted there:** 357 agents asked and ~460 parts made, lit and sorted twice a frame, ~40 of them other than in the frame before. The
  camera drifts a little in every frame, so each matrix with the view is new, but nothing else. The lights change in 94 of 100 frames (the
  fires flicker), their places never. 40 property sets are written a frame, hardly ever one that others inherit from.
- **0045:** WorldMirror gives each copied agent the number of the sync that last changed its look, its dress (models, pictures) or its
  place (Scene::marks; the keys that count: scene/draw_keys.h). draw_scene keeps an entry per agent (KeptAgent) and works out the changed ones
  again. A part keeps its choice of lights, their colours are filled in for each frame. draw-anew.txt / TOMI_DRAW_ANEW=1: as before.
- **0046:** the triangles of a model's parts that nothing else tells apart lie one behind the other, a run of them is one draw call (docks 388
  -> 289, the chapter 38 % fewer). draw-each.txt / TOMI_DRAW_EACH=1: as before.
- **0047:** a shader variant gets a frame's values when it is first used in a scene, of a light set only what differs. send-all.txt / TOMI_SEND_ALL=1.
- **0048:** the bump maps are not loaded where the shaders have no use for them (TT_LITE, the Vita): at the docks 56 of 406 pictures, 15 of 82 MB.
  relief-loaded.txt / TOMI_RELIEF_LOADED=1.
- **0049:** each scene keeps its lights, the marks say which changed.
- PC, in 1,000 instructions a frame of draw_scene: docks 4,547 -> 1,502, beach 2,838 -> 1,385, jungle 2,678 -> 1,289.
- Checked: a library between the program and OpenGL makes a number of everything each draw call would draw with; over the whole chapter
  (186,000 frames) the numbers are the same before and after. Memory checker 0 findings. **Not run on a Vita yet.**

## 2026-12-24: shorter loading screens, (patches 0050 to 0055)

- **Seen in the Vita log** (play6): 14.3 s from "loading screen: on" to "off" between the beach and the docks, 6 of them for models and
  pictures; 8 to 9 s between two places in the jungle.
- **Counted for the docks:** 51 models and 269 pictures, 27 MB packed in 560 reads. The smaller sizes of the pictures, which the PC's files leave to
  the engine, were most of the processor's work: 3.0 thousand million ARM instructions, four times the unpacking.
- **0050:** the old place's things went before the new place could say what it needs; now they go once the new place's own scene can be drawn, and
  what both use stays (Renderer::scenes_changed / release_unused; scenes have numbers now). The ring is shown five times before the loading, so that
  vitaGL has given the memory back. Under 32 MB of free graphics memory all goes at once. Jungle 7 to 10: 1 model and 3 pictures to load, before 7
  and 47. free-at-once.txt / TOMI_FREE_AT_ONCE=1: as before.
- **0051:** neighbouring chunks of the archives in one read of up to 512 KB: 124 reads for the docks. The log says what the card took.
  small-reads.txt / TOMI_SMALL_READS=1.
- **0052:** the scripts' decrypted text stays in memory (0.5 MB). TOMI_SCRIPTS_READ_AGAIN=1.
- **0053:** half a smooth second ends the loading screen, not a whole one (TOMI_LOADING_SECOND=1). Loading no longer counts against 60 pictures a second
  in "Auto": after five changes of place it wanted a minute of light frames.
- **0054:** the smaller sizes with NEON throughout, eight blocks at once: 0.66 thousand million instructions for the docks, the same bytes.
  TOMI_SLOW_MIPS=1.
- **0055:** a thread of its own reads the files of a new place, a few runs ahead of the unpacking (render/load_many.cpp, Reader): the card and the cores
  work at the same time. read-inline.txt / TOMI_READ_INLINE=1.
- Checked: the whole chapter with the clock held, before (0044) and after: 187,000 frames, the same draw calls in each (the solid parts partly in
  another order: one or two single pixels at the docks); all 12,172 files of the archives the same bytes; the smaller sizes of all 1,057
  pictures the same bytes; changes of place under the thread checker and the memory checker: 0 findings. **Not run on a Vita yet.**
- **What is left, on the PC** (1 ms is about 20 ms on the Vita): in 96 minutes 69 updates over 2 ms and 15 over 3 ms in play, from no single cause; the
  drawing under 1.5 ms in 99 of 100 frames. What still drops frames on the Vita should be the graphics chip, vitaGL or the card.
- **Put in on 2026-12-24**: a batch of patches (0040-0055: the first-words hitch, the map and menu, mid-play loading, the game's saves, drawing only what changed, shorter loading screens) applied with `git am` on b20e76a in tmp/wt-patches (branch patches-drawing), clean; merged as 0381a25. Checks on
  Windows: the ten gate frames byte-identical to b20e76a's, rendered side by side, 0 script errors; the automatic player
  "THE CHAPTER IS WON" at frame 176,370, 0 script errors in 250,000 frames; later_loads_check over the archives ends with
  "the same". The Vita build (clean, TOMI_VITAGL_LIB, vitaGL as for 0034) compiles and LINKS: tomi.self 08f12314, TOMI.vpk
  4e58ad3c, ATTRIBUTE2 = 12. Not installed yet.
- **The logs on the Vita before the next install**, in tmp/vita/play8-before/:
  log.txt is the DXT test build 6c8ad393 (built Dec 23 13:24; 301 s, 7 places; "serial-load.txt: on" and "dxt-mips-16.txt:
  compressed pictures' mip levels stop at 16 x 16"), log-previous.txt the build 573ffdf5 (built Dec 23 12:49; 1,171 s, the
  whole of play7). **The build 6efc32fd (17:20) was never started**, so there is no log of it. No new crash dumps.
- **Installed on the Vita: eboot 08f12314** = main 0381a25 (patches 0040 - 0055 on b20e76a, on 6efc32fd's picture fix
  and freeze fix), copied over 6efc32fd, sha256 compared. No switch files in ux0:data/tomi_pc but parts-serial.txt (read by
  nothing). The next play-through goes to tmp/vita/play8/.

## 2026-12-24: the place names on the island's map with the hotspot key (a requested feature)

- **Report: the label text did not show when L was pressed on the map.** The
  port's hotspot labels (L / F4, since f6f3121: the hover name of every usable object on screen) did nothing on the
  map: the map switches game.imap off (active there: hints.imap, ui.imap, map.imap) and map.imap has no entry for
  code 115, so the key reached nothing. And the labels were taken from the location's scene, not ui_map.scene.
- **Now:** input.cpp adds {115, press, Game_OnButtonDimmerPress} and {115, release, Game_OnButtonDimmerRelease} to
  map.imap once, when the map is read (the maps stay for the whole run; the scripts' InputMapperAddEvent would pile
  up at every location change). The dimmer hook (port_menu.cpp) names, in map mode, the ui_map.scene agents with a
  "Map Location - Text Name" that are selectable (unlocked), not hidden and on screen, with the name the map's own
  Map_OnRollOn shows under the cursor: DialogGetText("ui_map", name) - Beach, Dock, Jungle Entrance, Giant Doorway,
  Creepy Shack, Giant Wind Control Device, Buried Treasure. TOMI_NO_MAP_LABELS=1 / PortMapLabels = false: as before.
- Checks on the PC (tmp/wt-patches, branch map-labels): with the map open from bot_022.save, F4 -> "input 115/0 ->
  Game_OnButtonDimmerPress (map.imap)", labels Jungle Entrance (0.36, 0.50), Dock (0.22, 0.66), Beach (0.30, 0.71),
  gone on release; outside the map the old labels (game.imap). Picture: tmp/maplabel/shots/map_labels.png. Gates
  byte-identical to 0381a25, 0 script errors; the automatic player "THE CHAPTER IS WON" at 176,370, 0 script errors.
- **Open (2026-12-24):** under the loading screen on the Vita the copy step ("snapshot" / "snap props") took
  25 - 60 ms a frame against ~3 ms after it (a Vita play-through log); the PC does not show it. Earlier changes and
  what replaced them: 2952024 by patch 0053, 17ea518 by 0021, a36e313's dxt-mips-16.txt by 0034.
- **An installer for players** (2026-12-24): tools/installer/tomi_installer.py (TOMIVitaInstaller.exe) makes the Vita's
  folder from the player's own PC game; the known files are the GOG release, GOG's install places are searched first.

## 2026-12-24: play8, 75 minutes of play on the Vita with eboot 08f12314 (main 0381a25)

- tmp/vita/play8/log.txt (8.5 MB, 4,526 s; log-previous.txt is the DXT test run). "C heap 200 MB - the extended memory",
  "GPU wait: looking at the chip's counter", "compressed pictures: put into their memory by the processor"; 0 "the
  graphics chip refused", 0 "no memory for a DXT", 0 "the chip's counter did not come", 0 "no room in the graphics
  memory". No crash dump.
- **Loading screens: 115 changes of place, 1.5 to 6.0 s each** (play6: 12 - 16 s, play5: 46 s); most end plainly (smooth
  at once), 21 "1.5 / 1.6 s after the location was drawn, no frame over 250 ms".
- **Stutter outside loading** (63.7 min): frames of 200 ms or more 0.8 a minute (play6 4.2, play5 6.3), of 500 ms 0.1
  (0.2, 1.7), of 1 s one. The long ones: 1,397 ms at 1101.5 ("scripts 1382"), 980 ms at 3532.6 ("skinning / pose layers
  960"), 753 ms at 2782.3 ("footsteps 650", skinning 678), and **two ~500 ms "GPU sync" frames still** (518 ms at 1546.0,
  494 ms at 2985.6; play7 had four in ten minutes): with the counter wait and no missed counter, the chip itself stands
  still there.
- Mean 30.1 fps (under 25 in 531 of 4,363 s). fps-auto goes to 30 and back to 60 after 3 - 6 s (patch 0053 works).
- **Sound: 52 drift jumps in 75 minutes** (play6: 3,023 in 6.4 minutes); script sounds ended at 114 location changes.
- **Saving:** the autosave writes 36 / 168 property sets "now", the rest kept (patch 0044 works).
- **Memory:** C heap used 90 - 140 MB, the arena 143 MB at 466 s, 178 at 2,698 s, 182 at 3,557 s and after (of 200):
  levelling off; "animations kept" with 57 - 61 MB of the heap left (they go under 56). At the end VRAM 0.0 MB, vitaGL
  RAM 70.7 MB. To watch in longer plays.
- Not in a log: whether the pictures were whole (only the screen shows that).
- **Installed on the Vita: eboot 1b8778af** = main b5ed756 (08f12314's code plus the place names on the map with L;
  later commits are the installer and RECON only), copied over 08f12314, sha256 compared. VitaShell was open at the time;
  the game was not running.

## 2026-12-24: chapter 2, The Siege of Spinner Cay (a batch of patches, 0056 to 0073)

- **Chapter 2** (on the same day as play8, see 0072): with the PC data of that chapter the port plays it from New Game
  to the credits (the automatic player, tests/port/player_2.lua: 135,000 updates, 75 minutes), 0 script errors. On
  Linux; **nothing of it has run on a Vita yet.**
- **What it needed** (wiki 6.10): 0056 the script key at another address in each exe, looked for by the tables beside it;
  0057 one member more in a mesh's triangle set (version 0xb3c77f19: mOverride3DAlpha); 0058 a crash when a place is
  left in the update in which a script made an agent there (the sea map: the list of new agents was not cleaned at the
  closing).
- **0060, the rule for an animation's place:** absoluteNode places the whole agent in every chore, as keys or as one
  single value, unless the chore resource's mFlags bit 0 is set, or an outer chore's that plays it. The single value had
  been used in three special cases found one by one. Seen in chapter 2 (the loss of the hand showed only sea; filmed in
  the real program in Wine: the same picture as the port's now), and right for chapter 1 as well: 20 shots of
  cam_cutscene had shown a wall or an empty dock. Chapter 1 with both rules, a picture every 100 updates: 2,432 of 2,463
  the same, the others are those shots and a shift of the walk back to the docks. TOMI_NODE_CONST_OLD=1: as before.
- **0061:** the held item's picture is not drawn between CursorHide(true) and (false). TOMI_CURSOR_ALWAYS=1.
- **0063, 0064, several chapters:** each in a folder of its own (ux0:data/tomi_pc, tomi_pc2 ... tomi_pc5; saves
  TOMI00001_pc, _pc2 ...), its exe beside its archives. With more than one there the player chooses
  (src/app/episodes.cpp), beginning with the last played (port-chapter.txt). Quit leaves the chapter:
  sceAppMgrLoadExec starts the program anew. Shaders, the port's settings and the log are shared. Five logs are kept.
- **0065:** a scene started by a script was not read ahead: the quarrel in the merfolk's hall (161 s, 80 animations)
  took 101 ms on the PC in the frame that began it, about 2 s on the Vita. Now also what the texts of the place's
  scripts and of the place's own file name, everybody's own idles, and what a scene's values give somebody. At the
  Vita's pace, whole chapters: updates in play over 1.5 ms that read files 88 -> 5, files 286 -> 12.
  named-ahead-off.txt.
- **0066, 0067, saving:** found by loading 119 games saved over the chapter and playing on from each. The floor a script
  gave a place (SceneSetWalkBoxes) is the scene agent's property "Walk Boxes" now, so it is in the saved game: a game
  saved in the bait shop could not be finished. World::tex_xforms of an agent go with it when its place closes (the ship
  had its night pictures in every game after the finale). A new or loaded game reads the floors again (pieces switched
  off stayed off). TOMI_FLOOR_NOT_KEPT=1, TOMI_PICTURES_STAY=1, TOMI_FLOOR_PIECES_STAY=1.
- **0070, chores inside chores:** what an inner chore does (attachments, places, keyed values, pictures, look-ats,
  lines) counts only for the agents that list its resource in the outer chore; several inner chores that place one agent
  are mixed, by the outer resources' priority, the share squared. Chapter 2: Guybrush in the air at the raft's arrival at
  Spinner Cay, the ship standing still in the sword fight. Checked against a film of the original's opening (at most 2
  pixels). TOMI_INNER_FOR_ALL=1, TOMI_NESTED_PLACE_FIRST=1.
- **0071, sounds:** those of inner chores and of idles were not played (502 in chapter 1, 434 in chapter 2); a sound went
  round at its end although its time keys did not; a sound of one channel was too loud (the original: 71 % on each
  side). Held against a recording of the original. TOMI_INNER_SOUNDS_OFF=1, TOMI_IDLE_SOUNDS_OFF=1,
  TOMI_SOUND_LOOP_OLD=1, TOMI_MONO_FULL=1.
- **0072, the freezes in play8** (build 08f12314, log.txt): 42 times "location change: freed ... chores and ... clips",
  nearly every change of place from 1,615 s on: 0.25 to 0.9 s for it, then frames of 1 to 2.3 s and seconds at 10 fps
  while the new place's animations were read again; 61 s of long frames in all. Away from them 6 long frames a minute.
  The heap in pieces: its area 180 to 185 of 200 MB, 90 to 128 MB in use, so "under 56 MB left" at every change. Now
  only the animations used longest ago go, as much as is missing to 60 MB, nothing asked for since the loading began;
  the sounds' files are kept up to 8 MB (26 MB after that hour). flush-all.txt: as before.
- **Memory and work** against chapter 1 (wiki 8.9): graphics memory at most 111.5 MB (Spinner Cay; the docks 118.7),
  C heap 247 MB with nothing freed (232), draws in the median frame 353 (the docks 491), triangles 84,000 (84,000).
- **To do:** the first run on the Vita.
- **Put in on 2026-12-24**: patches 0056-0073 applied with `git am` on d8d02ca (a branch of its own), clean. Gates
  byte-identical to d8d02ca's (all ten, also 4000 / 4600), 0 script errors; chapter 1's automatic player "THE CHAPTER
  IS WON" at 170,100, 0 script errors; chapter 2's (player.lua + player_2.lua) to ui_credits.scene, 0 script errors in
  200,000 frames. Vita build links: tomi.self f5654e18, TOMI.vpk eac61174, ATTRIBUTE2 = 12. **Installed** over
  1b8778af, sha256 compared; chapter 2's four archives and MonkeyIsland102.exe (exe last) copied to
  ux0:data/tomi_pc2/, each sha256 compared. The ELF for crash dumps: tmp/vita/elf-f5654e18/tomi_game.
- **The installer for chapter 2 as well** (c49bdf5): the player picks the "Tales of Monkey Island" folder (or one
  chapter's); chapters 1 and 2 are found, each checked against the GOG release's SHA-256s and copied into tomi_pc /
  tomi_pc2 with its exe last (the game takes a chapter for present once its exe is there); chapter 2's 0_shaders /
  0_t3_fx are left out. A row per chapter in the window, --chapters 1,2 without it. The pictures come from chapter 1
  when it is there, else chapter 2 (tomi_pictures.py takes the chapter). Installer version 1.1. Checked: both chapters
  made in 7 minutes; chapter 1 run from its made folder gives frames 1500 / 3000 byte-identical to the original's and
  9000 frames without a script error; the automatic player plays chapter 2 from its made folder exactly as from the
  original (160 steps to Spinner Cay's bait shop, 0 script errors).

## 2026-12-24: CIRCLE no longer skipped spoken lines on the Vita (eboot f5654e18)

- **Seen on the Vita: CIRCLE did not skip spoken lines any more.** Vita logs: play8 81 right-button presses, 67 to
  Subtitle_OnMouseR (subtitle.imap); the new build's log (tmp/vita/play9/log-now.txt) 2 presses, both Game_OnMouseR,
  0 to subtitle.imap, though 152 lines were shown. subtitle.imap is switched on only by Subtitle_OnBeginSequence, which
  SubtitleSystem::begin_sequence calls only when no other chore's sequence is still open. Not reproduced on the PC:
  the opening, the Winslow talk (also with TOMI_JOBS=3 and a location change mid-line) and the whole chapter with a
  press every 600 frames give the same skips on d8d02ca and 0bf28a7 (90 of 295).
- **Now:** begin_sequence first drops open sequences whose chore no longer plays (World::find_controller), with a log
  line; game_main logs each right-button press with the input maps that are on. Over the whole chapter on the PC one
  such sequence was open (env_flotsammarquisinterior_cs_guybrushescapes2_e1_50.chore, the lab's escape): 91 skips
  instead of 90. TOMI_KEEP_STALE_SEQUENCES=1: as before. Vita build 9bbec58d (0bf28a7 + this). The cause on the Vita is
  open until its log shows the new lines.
- Also seen: the town's plank path and rocks look over-bright on the Vita; the PC renders the dock's path and pillars
  normally with full and with the lighter shader (TOMI_SHADER_LITE). (The cause was found on 2026-12-25, see below.)
- **Installed 2026-12-24:** eboot 9bbec58d (0bf28a7 + the CIRCLE change, 22663b2), sha256 matched on the Vita;
  ATTRIBUTE2 = 12. Gates: all ten frames identical to d8d02ca, 0 script errors. ELF for crash dumps:
  tmp/vita/elf-9bbec58d/tomi_game. Not yet played at the time of this entry.

## 2026-12-24 (evening): patches 0074-0079 - saving, the inventory, the animations' memory, the heap's lock

- **0074, saving:** the save had its own thread, but one write went on at a time and everything that needed a file
  waited for it, and right after a save the scripts look for the file they just saved and save the preferences: 15 of 15
  saves in play8 froze the game, 0.1 to 1.9 s. Now a list in memory (src/platform/save_later.h) that every reader looks
  into first. TOMI_SAVE_WAITS=1 (PC). tests/save_later_check.cpp.
- **0075, the inventory and the menu:** the drawing's copy of the game knew nothing of what hidden scenes' agents look
  like, so the read-ahead of 0043 did nothing on the Vita. The copy has their property sets now; the interface's models,
  pictures and chores stay (+10 MB of graphics memory), and the small models that a place's scripts make.
  TOMI_SNAP_HIDDEN_BARE=1, TOMI_NO_INTERFACE_AHEAD=1, TOMI_MADE_GO=1.
- **0076, the animations' keys:** one block an animation, rotations in 16 bits, what never changes once: 137 -> 57 MB
  for all of chapter 1's, 149 -> 57 for chapter 2's. At most 0.0033 degrees off; the ten fixed frames differ at edges
  (TOMI_KEYS_EXACT=1: not). New reference pictures are needed.
- **0077, chapter 2's animations** are mostly KeyframedValue<Transform>, which went through the tree of values: 1.4 KB
  for a key of 41 bytes, 48 MB for a moment for sk20_desinge_sk23_action_morgangivepoxhanddesinge.anm. Read as they lie
  in the file now, twenty times cheaper; the same to the last bit.
- **0078, the heap's one lock** (play9, build f5654e18: 3 s at 7 to 12 fps at the beach, 970 s, and at the docks,
  1,148 s, after 0072 had thrown the oldest animations away; "idle apply" 72 ms instead of 3). newlib's malloc walks a
  sorted list for each block of 512 bytes or more that comes back; the background reader does that a million times at a
  place, and everybody waits. Each thread keeps its small blocks now (src/platform/blocks.cpp, operator new and delete).
  blocks-off.txt. tests/blocks_check.cpp. Found with newlib's own _mallocr.c under the game on the PC (wiki 5.2).
- In main since d0d6ab9. **To do:** a long play on the Vita with them.

## 2026-12-25: chapter 3 on the PC, and what it showed about chapters 1 and 2

- Made on a branch of its own from 269a2bf, with patches 0074-0079 first; in main since d0d6ab9.
- **Chapter 3 plays from New Game to the credits** (3ff9190; encrypted archives 8b52828; wiki 6.11). The oracle DLL
  works with all five chapters' programs (42af98b; the addresses of chapters 2 to 5 are the same).
- **Lights, read again from the program** (0x775ac0 and what it calls; the entry of 2026-12-16 had read the distances
  only "approximately"): a096fe3, 3baf3f6, wiki 2.12. TriangleSet's virtual table 0x83b694: +0x24 has a light map,
  +0x68 / +0x6c its sphere, +0x98 mbToonRendering (no mesh of chapters 1 to 3: 0x5f0cd0, two lights, is never used).
  LightInstance: +0x3c on, +0x3d "Dynamic on LightMap", +0x5c far, +0x60 near.
- **The over-bright docks on the Vita: found.** The Vita takes the way without the specular of light-mapped parts, and
  there the group's ambient light was added to every light map. With the Vita's shader on the PC (TOMI_SHADER_LITE=1
  TOMI_NO_VND=1) against the real game, mean red: docks 149 -> 110 (106), De Singe's lab 90 -> 73 (64), jungle 95 -> 82
  (78); with the light maps' relief factor (24ab52d) the lab 64 66 51, the real game 64 66 51. With TOMI_SHADER_LITE
  alone, as on 2026-12-24, this stayed hidden: the Vita's drawing needs both switches.
- **Rotations between keys** (601e6f3): KeyframedValue<Transform>::ComputeValue 0x445fc4, on the sphere and the shorter
  way.
- Comparing whole chapters: every place in turn in the real game and in the port, each real picture with the port's
  nearest one (tmp/ch3/tour.ps1, tour2.py; needs Python with Pillow).
- CIRCLE after loading a saved game: read once more, no cause found; the next log from the Vita (build 9bbec58d or
  later) has the lines for it.
- **See-through parts in the order their agents were made** (2026-12-26): the port sorted them back to front. Oracle:
  `tracestep <n>` repeats `trace` every n frames; the port: TOMI_LIST_BLENDED=1; compared pair by pair by triangle
  counts (tmp/ch3/ordcmp.py). First tried with the scene's list order: 34 pairs wrong, all but 5 of them in the two
  places with a referenced scene (jungle, finale of chapter 1).
- Relief on lit parts without a light map (08b826a): Roe Island's barrels, the Voodoo Lady's shop.

## 2026-12-26: Vita build 35ec7381 installed

- From d0d6ab9 (main; 20 commits since 269a2bf: patches 0074-0079, chapter 3, lights per part, see-through order). Hash
  compared on the Vita. It replaced 9bbec58d. Not yet played at the time of this entry.
- To look at: brightness of the docks and rocks, chapter 3's loading and speed (ux0:data/tomi_pc3), CIRCLE after loading
  a saved game.

## 2026-12-26: chapters 4 and 5

- **Both play from New Game to the credits by themselves** on the PC, 0 script errors (tests/port/player_late.lua with
  player_4.lua / player_5.lua; chapter 5 with its epilogue, back to the title menu). Chapters 1 to 3 run again with both
  faults below fixed: to the credits, 0 script errors.
- Two faults that stopped them: triggers on a bone (fdedfe3, the club's rug), a chore attaching to "nothing" (6a028cb,
  after the ferry).
- **On the Vita on 2026-12-26:** build 61c08ba3 (from fb55193; hash compared), the data in ux0:data/tomi_pc4 and
  tomi_pc5 (hashes compared). It replaced 35ec7381. It did not hold the drawing fixes below.
- Installer 1.2 and "Go To" with chapters 4 and 5 (fb55193). Sizes and SHA-256 are of the GOG release's files.
- **Drawing, found by comparing chapter 5's places with the real game** (after that build):
  - "Render 3D Alpha": a see-through model goes into the depth first, whole and without colour, then its colours
    (9711ee5; the ghosts' mouths and belts showed through their backs). GetNeedLocalPreZPass 0x224488, GetZWriteAlpha
    0x2226c0; order from the PC's draws.
  - "Render Force As Alpha", or any "Render Constant Alpha" >= 0: drawn among the see-through parts
    (GetForceAsAlphaPass 0x2226ac; the filling of the rips was painted over by the sky).
  - mUVGenMode 1: the picture lies on the screen about the model's centre, uv = (ndc - ndc of the centre) x (1 -
    scaling) x (zoom ? view z : 1), y also / the screen's aspect (SetScreenSpaceUVMode 0x3fa734; PC vs f6ec0e30, ps
    78e6e94b). Used by chapter 5's obj_ripcrossroadsbackgroundinset and chapter 4's sk20_stan, obj_coatstanchewed,
    obj_laesponjagrandepenultimate; no model of 1 to 3.
- The last fix: the rips' bands are there now (looked at, OceanRaft); Stan's coat too (courtroom, with the Vita's
  drawing; not beside the real game's).
- **On the Vita on 2026-12-26, 14:40: build 70644b9b** (from 7cb4fef, all of the above; hash compared). It replaced
  61c08ba3. ELF: tmp/vita/elf-70644b9b/tomi_game. Chapters 1 to 3 with the Vita's drawing against 55 pictures of the
  real game: as near as before or nearer.
- **To do:** a picture of Stan in chapter 4 beside the real game's; obj_ripcrossroadsbackgroundscreen (see below), the
  rips' haze and the lamps look a little too bright; compare all of chapter 4; chapters 1 to 3 against the fixed frames,
  since see-through parts are drawn differently now; blocks_check, save_later_check.
- Chapter 5's JungleClearing, OceanShip and Finale compared (real pictures in tmp/ch3/oracle/shots/tour_c5b, their
  frames count from 1600; tmp/ch3/shot/tour2_c5b_*.png): colours very near the real game's.
- obj_ripcrossroadsbackgroundscreen was first noted as having a shader of its own in the real game (drawn ONE, ONE; ps
  c0 7.0 -6.0 0.5, c2 3.12). CORRECTION: the log shows its draw (ripdraw.log, 1900 n=163, 28 triangles, ONE ONE, depth
  written) with vs=0 ps=0, as the shimmer's two (n=161, 162). So probably no shader of its own but the fixed pipeline,
  and those constants would be left over from an earlier draw: NOT proven (compare the constants of n=160). Textures:
  obj_ripscreen, bmap_obj_ripscreen (tex_163_*.bin in oracle/shots/ripdraw). Next: the picture before and after n=163
  (the difference is what it adds), then the same in the port.
- Real pictures of chapter 4 (Courtroom, Beach, Dock, Club, Lab, FlotsamJungleNight_1): tmp/ch3/oracle/shots/tour_c4,
  frames count from 1600, 1100 a place. Not compared yet (tour_VN.ps1 for the port's pictures, then tour2.py).

## 2026-12-26: patches 0080-0082 - the idols' wheels and the weather vane

- **0080, the mysterious idols (chapter 1) showed the same picture at every click**: a bone no playing animation has a
  track for keeps its last place in the original; the port put it back to rest. The wheels are turned by chores that
  end, and on re-entering a place the script plays each wheel's last turn, pauses it and kills it after about 31 frames.
  World::hold_ended (scene/held_pose.cpp, called at the end of ScriptManager::update) keeps what an ended,
  paused-and-killed or changed-idle animation left, per agent, in Agent::held_pose; the mixer starts from it. An
  animation still registered but at weight 0 is mixed over rest, as before. It also cured the oyster, the lab's scales,
  the cannon and Guybrush's straight arms at the ship's wheel in the finale. TOMI_POSE_NOT_KEPT=1: as before;
  TOMI_HELD_LOG=1.
- **0081, the ancient weather vane pointed the wrong way**: two causes. On the idols and the hut only
  Procedural_LookAt resources play on obj_weatherVaneMerFolk, and Renderer::skin drew the rest pose without them when
  there was no animation (TOMI_LOOKAT_NEEDS_ANIM=1). In the hand (obj_weatherVaneMerFolkSmallGuybrush) they have "Use
  Private Node" = false: they set the bone itself, over its animations; the port added them, 81 degrees off
  (TOMI_LOOKAT_ALWAYS_ON_TOP=1). 23 of chapter 1's 845 look-ats are like that; Winslow's left arm in
  adv_winslow_shiptilt.chore is the other one you can see. The arrow's tip is the bone's +z; the target is each place's
  windFocalPoint.
- Checked on Linux, before chapters 4 and 5 were added: chapters 1 to 3 to their ends, 0 script errors; with the three
  switches 0 of chapter 1's 13,035 pictures differ from 0fbad29.
- **Put in, 2026-12-26:** 0080-0082 are in main (ba0f836). The Vita build c49f0a67 is from 3cb0bc2 (ba0f836 + chapters 4
  and 5; no conflicts), so that chapters 4 and 5 stay on the Vita. ATTRIBUTE2 = 12. This combination was not tested on
  the PC: no gates, no automatic player. ELF: tmp/vita/elf-c49f0a67/tomi_game.
- **On the Vita since 2026-12-26: build c49f0a67** (hash compared; it replaced 70644b9b). Not yet played.

## 2026-12-26: chapters 4 and 5 merged into main

- Merge a3ceef6: chapters 3, 4 and 5 are now all in main. The sources are identical to those of Vita build c49f0a67.
- **Not tested at the time of this entry:** the merged version has not been run through the gates or the automatic player on the PC, and none of
  chapters 3 to 5 has been played through on the Vita.

## 2026-12-26 (evening): five chapters played on the PC with the merged version; docs and installer

- README, docs/ and the wiki now cover all five chapters; plan, verification, oracle-howto and script-api are marked as early records.
- **The merged version (chapters 4 and 5 together with patches 0080-0082, the program of Vita build c49f0a67) played on the PC for the
  first time**: the automatic player, 300,000 updates a chapter, chapters 1 to 5 each from New Game to the credits, 0 script errors.
  Only script_run: no pictures were compared, no gates run.
- Installer 1.2: its messages still said chapters 1 to 3; rows of the window moved. The packed program made all five chapters
  (25 files, SHA-256 equal to the game's) and TOMI.vpk with the pictures. The window was looked at; its Install button was not clicked.

## 2026-12-26 and 2026-12-27: hidden content in chapters 2 to 5, and more of chapter 1

- Same method as 2026-12-17 (names as text, CRC-64 name hashes, line ids - these now from the parsed files instead of
  4-byte values at every offset), every candidate checked a second time. Control: chapter 1 gives the same 114 unused lines
  and 3,047 unnamed files (3,036 then).
- Every .dlg holds the makers' working notes (mNotes of a DialogExchange): 2,642, 1,573, 2,479, 2,556 and 1,739 in chapters
  1 to 5.
- Little was cut after chapter 1: single voiced lines, a few sounds, music and chores, the developer menu in every chapter.
  After chapter 5's end the PC version shows a teaser for the next Sam & Max game (cs_smPromo), and the port shows it.
- **Recordings "without text" (chapters 3, 4 and 5) belong to lines that borrow them:** LanguageResource mhVoiceData /
  mhAnimation name another line's file.
- Trap: a conversation's action can rename a thing ("Useable - Name": the well becomes firefliesWell), so a name in no
  script or scene can still be used.
- All of it is on the wiki's page Hidden-content.

## 2026-12-27: borrowed recordings, Morgan's shouts, the manatees (patches 0085, 0086, 0090)

- **0085, silent lines:** the port did not read mhVoiceData / mhAnimation. Four lines in chapter 4's courtroom and one in
  chapter 3 were silent in English, 95 in French and Russian. TOMI_OWN_VOICE_ONLY=1: as before.
- **0086, Morgan shouts in chapter 3's finale:** finale.lua starts `ambient_morgan`, but the items are called
  `ambient_morgan1`, so ten recorded lines are never heard. They now get the name asked for. This is a change to the
  original, whose silence was worked out from its data and not yet checked in the running game. TOMI_MORGAN_SILENT=1: as the original.
- **0090, the manatees sing in English and German too:** 67 lines of their talks were silent, because only the French and
  the Russian text name their recordings. The port takes the names from french.langdb, for these talks only. In all 88
  places the line lasts exactly as long as the recording. TOMI_MANATEES_SILENT=1: as before.

## 2026-12-27: Winslow at the wheel, and 35 other scenes without their cameras (patch 0088)

- **At the end of chapter 1 Winslow was never in the picture.** cs_sailAway plays at the dock but keys its camera on
  adv_ocean_act3.scene, the scene it was made in. The port dropped camera cuts for a scene that is not open, so the dock's
  own camera stayed on. Now such a cut goes to the scene its camera stands in. TOMI_LOST_CAMERA_CUTS=1: as before.
- 36 chores (of those the automatic player met) had lost their cameras that way: 13 in chapter 1, 10 in chapter 2
  (LeChuck's entrance), 12 in chapter 4, 1 in chapter 5. The log names each one ("camera cuts of ...").
- Not checked against the real game: whether the dock's own camera is seen for a moment while the scene fades out there too.

## 2026-12-27: version 1.1

- 0085, 0086, 0088 and 0090 together. The automatic player took all five chapters from New Game to the credits on the PC,
  0 script errors; no pictures were compared in that run.
- **Not played on a Vita yet:** none of these four changes has run there, and no full play of chapters 2 to 5 there is
  recorded. (Corrected: this entry first said that three points had been checked on a Vita. That was a mistake.)

## 2026-12-27: chapter 2 on the Vita (tmp/vita/play11, five runs with the code of version 1.0)

- Runs: chapter 4 for 38 s, chapter 1 (29 min, to cs_sailAway and the end), chapter 2 three times (21, 22 and 46 min; the
  times count from the program's start, the choice of the chapter included), up to Spoon Isle and Roe Island. 0 script
  errors, no crash.
- **CIRCLE works again:** last run 264 presses logged, 227 taken by a map, 223 to Subtitle_OnMouseR. No stale sequence was
  dropped in any run, so the cause of 2026-12-24 is not proven to be that.
- About 30 to 35 fps on average (samples of the log). Still long: 1 to 3.7 s frames when a place opens ("idles", "idle
  apply" up to 2.4 s) and at some scenes' starts in chapter 2 (1527 s: 2.8 s and 2.0 s; "chore apply" 1.4 s). Sound drift
  jumps: 53 in chapter 1, 49 in the last run.
- Memory at the end of the last run: C heap 127 MB used, arena 153 of 200 MB.
- Files not found: map_environoceansunset.d3dtx, obj_toolmerfolkoyster_open.chore (ch. 1), ui_mapgulfmelange_exitprologue,
  watereffectraftarrive, trenchfoot_stare, hardtack_stare (ch. 2). See the next entry.

## 2026-12-27: the waterfalls of Spinner Cay, and two of the missing files (patches 0092, 0093)

- **Of the sounds of one file only the one begun last is heard in the original;** when it ends, the one before it goes on.
  SoundPlay's and the chores' sounds each for themselves. The port mixed all: the three waterfalls, begun in one frame, were
  three times as loud (0.72 against 0.25). Patch 0092; TOMI_SOUND_ALL_COPIES=1: as before.
- **ControllerSetVoice on a chore does not reach its sounds.** The muttering in the throne room was 1.7 times too loud.
  Patch 0092; TOMI_CHORE_SOUND_MARKS=1: as before. The room: original -25.3 dB, before -20.0, now -24.9.
- Measured in the real chapter 2, steered by a script of our own beside its archives. Trap: the game's numbers are floats,
  so os.time() + 3 is os.time(); wait with Sleep.
- **The six files that are not found are in none of that chapter's archives.** Two repaired in patch 0093: the merfolk's
  tool stands open at the open idols (a slip in a script; TOMI_NAME_SLIPS=1), and Morgan's sword mirrors the sunset (picture
  borrowed from chapter 2, where it is installed; TOMI_NO_BORROW=1). Both differ from the original. The other four have
  nothing to put in their place.

## 2026-12-27: L names the places on the maps of chapters 2 and 5 (patch 0095)

- The hotspot key's hook looked for ui_map.scene only. Chapter 2's sea maps are ui_mapGulfMelange.scene and
  ui_mapIslandsJerkbait.scene; chapter 5's places have no "Map Location - Text Name", their names are the saved games'
  (DialogGetText("ui_saveload", "Map Location - Script")). Chapter 3 has no map.
- L on the Gulf of Melange: Brillig Island, Jerkbait Islands, Rock of Gelato, Flotsam Island, Isle of Ewe, Boulder Beach; on
  the Jerkbait map: Roe Island, Spinner Cay, Spoon Isle. The names go on release.
- tmp/vita/play12: 199 s of version 1.1's code on the Vita (Spoon Isle), 0 script errors, no crash; none of its changes came
  up there.

## 2026-12-27: version 1.2

- 0092, 0093 and 0095 on top of version 1.1. The automatic player took all five chapters from New Game to the credits on the PC,
  0 script errors; no pictures were compared in that run.
- Not tried on a Vita yet: neither these changes nor those of version 1.1.
