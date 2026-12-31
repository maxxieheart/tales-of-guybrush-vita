# 2. How the Telltale Tool engine works

[Home](Home) · previous: [How this port was made](How-this-port-was-made) · next: [Data formats](Data-formats)

This chapter explains the engine that *Tales of Monkey Island* (2009) was built with: Telltale Tool,
the "T3 Trunk" generation. It is written for someone who has never seen the engine. Each section
starts with the idea in plain words, then gives the details that matter when you rewrite it.

Addresses in this chapter are from the iPad build of chapter 1 (`MonkeyIsland101`, ARM, with its
full symbol table) unless they say "PC" (the GOG `MonkeyIsland101.exe`, x86, no symbols). They are
there so you can find the original function again in Ghidra, never to copy code.

---

## 2.1 The big picture

Telltale Tool is a **data-driven engine with a script layer on top**:

- **The C++ engine** knows how to load files, draw meshes, play animations and sounds, run dialogs,
  find paths, and so on. It knows nothing about Monkey Island.
- **The game itself** is data: scenes (lists of "agents"), property sets (bags of named values),
  chores (timelines that animate everything), dialogs, and **Lua scripts** that glue it together.
- The scripts call about **900 engine functions** ("the script API"), like `AgentFind`,
  `ChorePlay`, `DialogRun`, `SceneOpen`.

That split is why this port works the way it does: rewrite the engine in readable C++, and let the
game's own scripts and data run on it unchanged. If the engine behaves like the original, the game
behaves like the original.

```
   game data (.scene .prop .chore .anm .dlg ...)   game scripts (.lua / .lenc)
                     \                                  /
                      \                                /
                   Telltale Tool engine (the port rewrites this)
                         |            |            |
                      drawing       sound        input
```

## 2.2 One frame of the game

The original's main loop (`GameEngine::Loop`, iPad 0x3364b8) does, in this order:

1. **Playback controllers** advance (every playing animation, chore and sound has one).
2. **Scenes** that scripts asked to open get opened (`Scene::UpdateScenes`), new agents set up.
3. **Save/load** requests are carried out (New Game and Load are queued, not done at once).
4. **Input** events go to the active input maps, which call Lua functions.
5. **Scripts**: a queued script load restarts Lua; then every script thread that is ready runs.
6. **Triggers** (invisible boxes that react when a character walks in) are tested.
7. **Render**.

Getting this order right matters. Two examples the port learned the hard way:

- The boot script `_boot.lua` is **queued**, not run at once. Scenes that the system script opened
  are set up *before* the boot script restarts Lua. The port first ran it immediately and the log
  of calls went out of step with the real game.
- Before each Lua restart the engine runs `InputMapperDeactivateAll()`.

## 2.3 Scripts: Lua 5.1 with Telltale's changes

The game's scripts are compiled Lua 5.1 bytecode. Telltale changed the Lua virtual machine in five
ways, and the port's copy of Lua (`src/lua/`, stock 5.1.4, changes marked `TOMI:`) has the same
changes:

| Change | What it means |
|---|---|
| Numbers are 4-byte `float`, not `double` | `tostring(0.1)` prints `0.10000000149012`. Don't "fix" it. |
| Opcodes renumbered | 45 slots: the 38 stock opcodes in stock order plus 7 dummy slots (at 0, 8, 13, 15, 26, 35, 41). Stock Lua reads the files once `lopcodes` uses the same numbers. |
| Equality across types | If the first operand is a table with an `__eq` metamethod, it is called even when the types differ. That is how a Symbol object can equal a string. The port had this rule (`luaV_equalval`), but Lua's quick test `equalobj` in `lvm.h`, which the `==` instruction uses, still compared the types first, so a script's `Symbol == "string"` was always false. That made **every inventory combine fail** (`inventory.lua` compares a solo item's user data with `'success'`). Fixed in 47a92f5: `equalobj` is now `luaV_equalval`. |
| File loading through the engine | `loadfile` and `require` read from the game archives; PC scripts are encrypted (`.lenc`, see chapter 3). |
| `table.contains(t, v)` | An extra library function (uses `__eq`). |

Two more behaviours that surprise people:

- **`error()` does not stop the script.** In this engine it only reports (`LuaAlert`) and the script
  carries on. The port must do the same or scripts die where the original survives.
- On the 64-bit PC test build, string lengths in the bytecode are still 4 bytes; the port's
  `lundump.c` / `ldump.c` read them as 32-bit.

### Script threads

Scripts run as **threads** (Lua coroutines managed by `ScriptManager`). `ThreadStart(fn)` runs the
new thread at once until its first `Yield()` or `Sleep()`. Each frame, ready threads and sleepers
whose time is up are resumed. Many engine calls "wait": `DialogWait`, `ChoreWait` and friends put the
thread to sleep until something finishes.

**A script's handle to a thread is the thread's number, never used twice** (d24daf7). The port first
handed out the thread's address, and an ended thread's address soon went to a new one:
`ThreadIsRunning(old)` in `game.lua` then said a location change was still going on and the game
hung at random (seen when choosing the dock on the map), and `ThreadKill(old)` could stop the wrong
thread, `directcontrol.lua`'s among them (`TOMI_THREAD_BY_ADDRESS=1`: as before). A thread made
during an update is resumed from the next update on, not again in the same one: `examine.lua` adds
its scene, yields and then needs it open (`TOMI_THREAD_SAME_UPDATE=1`: as before).

`LoadScript(name)` does not load at once: the next update **restarts the whole Lua state** and runs
the script. New Game works the same way: it closes scenes and controllers, restarts Lua and runs the
chapter's first script (`Prologue.lua` in chapter 1).

### The script API

Every API function is registered by a small static constructor that calls
`LuaFunctionRegObject(collection, fn, "Name")`. There is no table to read: the registrations were
found by scanning the whole code section for that call pattern.

- iPad: **896 functions in 48 collections**. PC: **879**.
- Chapter 1's scripts reference **326** of them. The real game's call counts over the opening are
  the best guide to what matters (top: `Yield`, `AgentSetWorldRot`, `AgentIsUnderCursor`,
  `DialogIsRunning`, `PropertyHasGlobal`).
- About 25 names the scripts mention are not registered at all (tool-only or dead code).
- Return types matter. `PropertyMakeLocal` returns a boolean; `GetViewportDimensions` returns a
  Vector3 table `{w, h, 0}`, not two numbers; `RenderGetDisplayResolutions` returns a table.
  The scripts depend on these shapes.

## 2.4 Property sets: the engine's memory

A **property set** (`.prop` file, or one made at run time) is a bag of named, typed values:
`"Walk Radius" = 0.75`, `"Light Color" = (1, 0.5, 0)`. Almost everything in the game is
described by property sets.

The important features:

- **Inheritance.** A set has a list of parent sets. Asking for a key looks in the set, then its
  parents, recursively. A character's run-time set inherits from the scene's description of that
  character, which inherits from files like `character.prop` and `module_walk_animator.prop`.
- **Keys are names hashed with CRC-64.** In the files you mostly see 64-bit numbers. Names were
  recovered by hashing every string in the executable and matching (see chapter 4).
- **Setting a value converts it** to the type the key already has (found in the set or a parent).
- **Callbacks.** Scripts can register a function that runs when a key changes. They fire **only on a
  change**, each in a **new script thread**, processed in up to 10 passes per frame.
- **A callback gets the key's name as a plain string.** `sound.lua`'s `Sound_OnPropertyChanged`
  compares the key it is given with the text `"Sound - Pause Music"`. The port passed a Symbol object
  instead, which never equals a string, so the music the prologue paused before the opening never
  resumed (fixed in 6809475; the port now passes the name whenever it knows it).
- **Run-time names.** An agent's live set is called `"<scene>:<agent>" Runtime Properties`.
- **Modules.** Behaviour is attached through parent sets: an agent whose parents include
  `module_walk_animator.prop` gets a walk animator; `module_selectable.prop` makes it clickable;
  `module_camera.prop` makes it a camera; `module_lipsync.prop` gives it lip sync, and so on.

A practical lesson: looking keys up by walking the parent chain is **expensive** when done for
hundreds of agents every frame. The port's biggest early speed-ups were remembering answers, and
the later stutter fixes were about *forgetting only the answers a change really affects* (chapter 8).
One more case of that (040cb00): a **brand-new** set that no other set inherits from (a new agent's
run-time set) can't change any other set's answers, so making one no longer throws away every
remembered answer. `Dock.lua` makes 20 `fx_container_infectedHandGuybrush_fx` agents, one every other
frame, and each used to wipe all remembered answers; on the Vita that gave 3-9 s of slow frames after
arriving (chapter 8.7). `TOMI_MADE_FLUSH_ALL=1`: as before.

## 2.5 Scenes and agents

A **scene** (`.scene`) is a list of **agents** (`Scene::AgentInfo`: a name and a property set).
An agent is anything in the world: a character, a camera, a light, a mesh, a trigger box, a text
label, an invisible helper.

- `SceneOpen(name)` only *records* the request; the scene opens on the next update. `SceneAdd`
  opens one on top of the others (menus, subtitles and the inventory are separate scenes).
- A scene can **reference** other scenes; their agents are merged in
  (`Scene::CreateReferencedAgents`). Example: the dialog buttons' data lives in
  `ui_dialog_base.scene`, not in the scene that is opened.
- `SceneGetAgents` returns agents in **file order**, not creation order.
- Position comes from "Scene: Start Position" and "Scene: Start Quaterion" (Telltale's spelling).
- Visibility: "Scene: Start Visibility" sets "Runtime: Visible", which is hooked to the hide flag.
  Forgetting this put title cards and credits floating in the ocean scene.
- **The scene's own agent counts too.** A scene has an agent of its own (named like the scene, e.g.
  `ui_chapterscreen.scene`). If that agent's "Scene: Start Visibility" is false, **the whole scene
  starts hidden**, and a chore or script shows it later. The port skipped the scene agent here, so
  Flotsam's chapter card covered the whole welcome cut-scene and the Nipperkin dialog on the beach
  (the game could not go on). Fixed in 0426624 (`world.cpp`; `TOMI_SCENE_START_VISIBLE=1`: as
  before).
- **A location change closes everything that belonged to the old scenes.** The original's
  `Scene::ShutdownAll` (called for every `SceneOpen` of a new location) **first ends every running
  dialog** (`DialogUI::ShutDown`, `DialogManager::DeleteAll`), then closes the scenes. Measured in the
  real game (oracle `endscenemid.txt`): a dialog running at `Game_EndScene('Dock')` is gone 5 s later;
  the port's went on with its subtitles over the dock until 6233ce3. And the closing scenes' agents
  must leave every controller: the port kept the beach's idles pointing at deleted agents, and the
  dock then crashed on the Vita (`std::length_error` in `apply_chore_props`; fixed in 5b44269: owners
  cleared, their idle controllers retired).
- **A closed scene's agents leave the scripts' object table** (8973a45). The scripts' handles go by
  memory address; the port marked a closed scene's handles as gone but left them in the table, so the
  next agent made at that address got a dead handle. After the island's map had been opened eight
  times no click on it did anything (`TOMI_KEEP_DEAD_OBJECTS=1`: as before).
- **A location change ends the old location's chores and animations** (3a8faea). De Singe's looping
  balcony chore went on after the change and took hold of the new location's Guybrush, so he was held
  far outside jungle 1 and the Merfolk machine could not be used. A dialog that is told to stop ends
  its background chores too (`TOMI_KEEP_OLD_CHORES=1`: as before).
- **What the player can click is one flag, the property "Game Selectable"**, and
  `AgentSetSelectable` writes it (1fdacfd). The port kept a second flag of its own and wanted both,
  so the island map's unlocked places and the jungle's idols could not be clicked and chapter 1 could
  not be finished. Found by the automatic player (`TOMI_SELECTABLE_FLAG=1`: as before).
- Every walking character gets two helper agents created by the engine: `<name>_shadow` and
  `obj_lookAt<name>`. The port missed these at first: the real game had 15 more agents.
- **Scene Render Priority** orders both drawing and clicking (higher wins). In chapter 1: game 0,
  effects overlay 10, title cards 11, inventory 20, main UI 40, subtitles 50, overlay 60, menu 70,
  click circle 999999999.

### Nodes and transforms

Agents are placed with a position plus a quaternion. The rules that matter:

- `Transform a * b`: **a is the parent**. World = parent × local. The first version of the port had
  it the other way round and every character stood in a rest pose with arms out.
- Agents can be **attached** to another agent, and optionally to a **named bone** of that agent's
  skeleton ("Scene: Attach Node"). The rope around Elaine and the monkey in LeChuck's hand depend on
  the bone attachment.
- `Vector3::Right` is **(-1, 0, 0)**. Left is +x.
- Cameras' "Field of View" is in degrees for a 4:3 picture; the vertical angle is fov / 1.3333.
  The PC scripts force a 16:9 letterboxed view (1024 × 576 inside 1024 × 768).

## 2.6 Chores: the timelines

> **Spoiler warning:** some examples below name moments of the story of chapters 1 to 3 and how a puzzle of chapter 1 works.

A **chore** (`.chore`) is a timeline. It lists **resources**, each with a time range ("blocks"),
a priority and a "control animation" with keyed values over time. A resource can be:

- an **animation** (`.anm`) for a character's bones;
- a **nested chore**;
- a **sound**, a **voice line** (a "language resource": subtitle + voice + lip sync);
- an **agent resource**: keyed **property values** for an agent ("Active Camera", "Field of View",
  "Light Intensity", "Runtime: Visible", "Render Constant Alpha" ...);
- a **texture** resource that animates a texture's offset, scale or rotation (the rain streaks);
- a **look-at** (head turns, `Procedural_LookAt`).

Each resource's control animation has a **"time"** track (where in the clip, as a fraction 0..1,
keyed in chore seconds) and a **"contribution"** track (its weight, for fading in and out).

Facts that took a long time to get right:

- **Before its first key a track already holds its first key's value**, not the scene default.
  (Camera tracks hold their first camera from time 0; a glow light stays 0 until its first key.)
- **A time key of 1 means the resource's length**, not the clip's length. A 4.17 s animation used
  as a 2.667 s resource plays at its own speed and is cut, not stretched.
- **Dialog background chores loop** until the dialog stops them. Elaine's tied-up pose only exists
  in those chores; without looping her arms stuck out.
- **Chores can attach agents** (a resource's attachment data, with a bone name). Attachments are
  made when the chore's controller becomes active, not per block.
- A chore agent named **"default"** means *the agent that plays the chore*, not an agent called
  "default". **Inside a nested chore, "default" is the agent that lists it**, not the outer chore's
  owner (00c4f18). On Flotsam's beach, `paperidle_beach.chore` is the idle of `obj_paper_parent` and
  nests `fx_paperFlap.chore` under `obj_paper2`; the nested chore's "default blocking" (20 keys) and
  its attachment of "default" to `obj_paper_parent` both mean `obj_paper2`. The port took "default"
  as the idle's owner, so it moved the parent and the paper only blinked in place; now the paper
  flies across the beach in gusts on the real path (`TOMI_NESTED_DEFAULT_OWNER=1`: as before).
  **It holds for bone animations as well** (patch 0022). The seven pirate characters (Nipperkin,
  McGee, D'Oro ...) share their moods this way: `nipperkin.style`'s "Suspicious" is
  `sk15_idle_piratebsuspicious.chore`, written for "default". Those animations moved nobody, so the
  pirates had no mood poses, faces or mouth shapes (`TOMI_DEFAULT_LOST=1`: as before).
- **Nested chores' keyed properties count too**, weighted by their contribution: every use of a chore, and
  those inside inner chores as well. The port took each inner chore once and one level deep only, so the
  cannon's hit on LeChuck's ship was never shown (patch 0024; `TOMI_NESTED_ONCE=1`).
- **Nested chores' blocking counts too.** A nested chore's "<agent> blocking" tracks place agents,
  at the nested chore's own (looped) time and its resource's contribution. The deck's rain holder
  is placed this way by a 2 s loop nested inside the 65.5 s storm chore; without it the rain sat in
  the wrong place and looked ten times too strong at the bottom of the view. An agent placed by the
  outer chore's own blocking keeps that placement.
- **What an inner chore does counts only for the agents that list its resource** in the outer chore (if
  nobody lists it: for everybody): its attachments, places, keyed values, pictures, look-ats and lines. The
  port let it count for everybody it names: in chapter 2 Guybrush hung in the air at the raft's arrival at
  Spinner Cay, and in chapter 1 Morgan would have said a line twice at once (patch 0070;
  `TOMI_INNER_FOR_ALL=1`: as before).
- **Several inner chores that place the same agent are mixed.** The ship at sea hangs on four sways at once
  (close, medium, far, neutral), each with its share. The highest priority of the *outer* resource goes first,
  each takes its share of what is left, and an inner chore's contribution counts squared, as it does for keyed
  values. The port took the first one only: chapter 2's ship stood still in the sword fight. Compared with a
  film of the original it is at most 2 pixels off now; with the share counted once the sway was twice as large as
  the original's (patch 0070; `TOMI_NESTED_PLACE_FIRST=1`: as before, `TOMI_MIX_LINEAR=1`: counted once).
- **Idles that animate textures are random too.** An idle plays at a random speed within the agent's
  "Idle Scale Range" from a random start point. That alone decides how bright the Telltale card's
  water ripple looks, how many glow balls show at a moment, and where the rock island sits in the
  sky. Two runs of the real game differ the same way.
- Resource names can have **trailing spaces** (`"fx_lightningstorm.chore "`), and keyed texture
  names even **trailing dots** (`"sk20_guybrush_handPox.d3dtx."`). Trim both: the untrimmed hand
  texture wasn't found and Guybrush's hand was drawn as an orange patch after the explosion.
- **Animations can key a camera's field of view.** 72 camera animations carry a "Field of View"
  track; 71 hold the cameras' usual 49.13°, one (De Singe's pox-hand shot, later in chapter 1)
  narrows to 35.5° (applied since 6a01726).
- **Animations can key visibility too.** An `.anm` can hold a yes/no "Runtime: Visible" track besides
  its bone tracks. The sword at the grog barrel is hidden until its reveal animation switches it on
  (~3 s in); no script or chore does it. The highest-priority animation in play that keys it decides.
- **Animations can show and hide single textures.** A yes/no track of kind `0x17` (flags
  `0x17000000`) is named after a texture and says whether the mesh parts drawn with that texture show.
  The seagull's animations switch between its open wings and its folded wings this way; the port drew
  both, so an open dark wing stuck out of the standing seagull on Flotsam's dock (fixed in 7aeff50).
  Again the highest-priority animation that keys the texture decides.
- **Spoken lines can sit inside nested chores.** The end cut-scene (`demo_cs_demoend_e1_35`) nests
  three of Guybrush's action chores, each with one of his lines. The port took lines only from a
  chore's own voice resources, so his replies there were silent. Now a nested chore's lines play at its
  blocks in the parent chore, timed from the block's start (35673e7).
- **A blocking track with flag bit 0 set is switched off.** Blocking tracks normally carry flags
  `0x4000100`; a few carry `0x4000101`, and the real game ignores those. One is in the Jacques
  interaction (`demo_use_jacques_e1_16.chore`, "Guybrush blocking"): used, it put Guybrush on the upper
  deck, while the real one stays where he stands. The only other ones near the deck key the end
  cut-scene's clouds to a place the real clouds never go. Since 6d934be the port skips them too.
- **`ChorePlay` can play a chore on another agent.** After the priority come pairs of agent names:
  `ChorePlay(chore, 100, "default", button)` plays the chore's "default" agent on `button`. The menus
  use it to make the selected word grow (`ui_menu_text_select.chore`, text scale 1.1). The port
  ignored the pairs, so no menu highlight ever showed (fixed in e0ad250 for the "default" pair; other
  pairs are noted in the log). **The priority is used since bbfcbbd**: it becomes the controller's
  priority (of two chores keying one property the higher wins). Since patch 0027 it also decides
  whose pose is on top (2.7). Who passes one in chapter 1: the highlight chores (100), the lab's table
  (100 - 103), the triggers (-999), the glances of `look.lua` (-597); `PlayAnimation` passes 100 or 10000.
- **Nested chores of different priorities on one property are layered**, as the mixer does with
  bones. The end cut-scene nests three lighting chores (night priority 1, dawn 2, day 3) that key the
  same 11 light colours and 7 numbers. The port wrote them one after another, so the last one won
  and the night flight was lit like dawn. Now the highest priority goes first and takes its share of
  what is left (c8f009d). Two more rules came from the real lights (oracle `demoendlights.txt`, 84
  values, all now within 0.05): **a nested chore's contribution counts twice (squared)** in this
  layering (dawn at contribution 0.315 gives 0.099 of the blend), and **a property the chore keys
  itself is not touched by its nested chores** (0020be2). Values keyed by one priority only (the
  opening's lightning, the legal screen's fade) are written as before. `TOMI_NESTED_LAST=1`,
  `TOMI_MIX_LINEAR=1` and `TOMI_MIX_LOG=1` (chapter 12).
- **An animation counts at every moment of its chore as its keys say. Its blocks say nothing** (patch
  0023). The contribution track says how much it counts and the time track where in the clip it
  stands: before the first key as the first one says, after the last as the last one does, always at the
  resource's own priority. For a long time the port played an animation inside its blocks and had a
  rule of its own for each case that didn't fit: a finished pose held after its last block (743d67a,
  3ddde73, 845b480), a pose held into a looping chore's next round (bd2ea7b, the T-pose every ~53 s),
  the next animation's first frame held before its block (1831d60, Marshall's legs on the beach). All of
  that is in the keys, and so is what the rules missed: an arm that points on between two blocks, or
  Winslow's arm on the tilting ship, which dropped 0.5 m at every gesture's end because a held pose was
  put under whatever else plays. Against the real game's bones: Guybrush in the opening 12 → 1 mm off
  on average, Elaine 4 → 2, LeChuck's head 1.16° → 0.91°, MonkeyA 16 → 11 mm with none of its 0.28 m
  leaps left, nothing worse. Resources without contribution keys still go by their blocks (none in
  chapter 1). `TOMI_BY_BLOCKS=1`: by the blocks, with the old rules and their own switches
  (`TOMI_HOLD_*`, `TOMI_NO_LOOP_HOLD`, `TOMI_NO_FIRST_FRAME_HOLD`).
- **At its very end a clip shows its last frame.** Its time goes round only past its length. The port
  took the remainder, which is 0 at the end: the first frame. 256 animations of chapter 1 rest on their
  last frame, 283 s of play in all: the merfolk idols that have risen, the opened stone door, De Singe's
  hands on his hips (patch 0023; `TOMI_END_WRAPS=1`: as before).
- **An agent shown without any animation** is named in the log: `pose <agent>: no animation on the body
  (...)`.
- **Animations can key a thing's size** ("Render Axis Scale", 40 clips). What Guybrush takes out of his
  coat grows from nothing and shrinks away again, the bomb swells before it blows. The size stays when the
  animation is over, until the thing is hidden (patch 0024; `TOMI_NO_ANIM_SCALE=1`).
- **Keyed colours and sizes go from key to key as numbers do.** The port held each until the next key, so
  the opening's green swirl grew in jumps (patch 0024; `TOMI_KEYS_HELD=1`).
- **A chore can key an agent's model** (`Handle<D3DMesh>`): 31.5 s into
  `env_shipguybrushdeck_cs_endepisode_e1_36.chore` `obj_shipPirateB` becomes another ship (patch 0024).
- **An agent a chore attaches keeps the place the chore's animation gave it.** The pirate ship's rope
  (`obj_ropeShipPirate`, attached to `obj_shipPirateA` in `cs_breakBottle`) is placed only by a
  constant node value of its drop animation (up the rigging). The port applied such values only
  where a blocking had faded out, so the rope hung at the ship's origin, through Elaine's legs. Now
  an attached agent that no blocking places takes the value, and keeps it after the chore ends until
  another chore places it (ec4a03c; `TOMI_NO_ATTACHED_NODE=1`, `TOMI_NO_NODE_HOLD=1`).
- **An animation can place the whole agent: its `absoluteNode`**, as keys over time or as one single
  value. Both count, in every chore, for people and cameras alike - unless the chore's resource says that
  the agent stays where it is: **bit 0 of the resource's `mFlags`**, or of an outer chore's resource that
  plays this one. That mark is on gestures borrowed from another place (the finale's Winslow greets with
  one made at the docks): 13 animations and 3 inner chores of chapter 1, 30 animations of chapter 2. The
  port had used the single values in three special cases only (the rope above was one), found one by one
  against the real game; everywhere else 20 shots of chapter 1's cut-scene camera showed a wall or an
  empty dock, and chapter 2 lost the loss of the hand (only sea) and the hug at the stairs (patch 0060;
  `TOMI_NODE_CONST_OLD=1`: as before; `TOMI_PLACE_LOG=1` names who is placed by what).
- **Blocking resources** ("<agent> blocking") place an agent; an agent can have several, each with
  its weight. Below a total weight of 1 the agent's own position fills the rest.
- **Node animations** (animation flag `0x4000000`, no bone tracks) move the whole agent. The ships'
  rocking is one. It is *not* a walking stride, which was the first guess.

**What an animation leaves behind** (patch 0080). A bone that no playing animation has a track for is left where the
last one put it; it does not go back to rest. The port put it back. The mysterious idols' wheels are turned by
six-step chores that end; the script pauses and kills them on arrival, and only the bones remember where the wheel
stands: every click showed the same picture again. `World::hold_ended` (`scene/held_pose.cpp`) keeps the end of what
ended, was paused and taken away, or was an idle that changed; `HeldPose` in `anim/mixer.h`. An animation that is
still registered but counts nothing is mixed over rest, as before. Others that showed it: the oyster's shell, the
lab's scales, the cannon, Guybrush with his arms straight out at the ship's wheel in the finale.
(`TOMI_POSE_NOT_KEPT=1`: as before.)

**Rotations between two keys go the shorter way, on the sphere** (601e6f3, 2026-12-25), as in the original. The port
had gone number by number: the camera at the bottom of the sea in chapter 3 stood 9 degrees off
(`TOMI_KEY_ROT_OLD=1`: as before).

**What hangs on a bone is where the bone is**, for clicks (3ff9190) and for triggers (fdedfe3) as well as for the
picture. And a chore that attaches an agent to "nothing" lets it go (6a028cb). Chapters 3, 4 and 5 could not be
finished without these.

### Playback controllers

- **The real engine frees finished controllers; the port kept them all for a long time.** Every
  sound is a controller too, so after 20 minutes of play there were ~830, and anything that looked a
  controller up by searching the list got slower and slower (the subtitles did: the dialog step grew
  from 0 to 73 ms a frame on the Vita; now looked up by id). On Flotsam's beach it got much worse:
  Guybrush's pox-hand effect (`fxcontainer.lua` plays a random `fx_infectedhand_1-4` chore per effect
  agent, then sleeps 0-0.2 s) adds about 18 controllers a second, and on the Vita the chapter
  card went from 857 to 4,507 controllers in four minutes. Since 37cd362 the port removes a controller
  that has been stopped for more than **2 seconds**; a script that still holds it gets nothing back
  from it. PC beach card: 65 controllers instead of 1,583, update 1.61 → 0.96 ms.

Every playing thing has a **PlaybackController**: time, speed, contribution (weight), priority,
paused or not, a parent. A chore's resources get child controllers. Facts:

- Children inherit time and contribution from the parent, **not priority**.
- A paused chore still counts: what it keys, whom it places and its camera stay as they are at its time.
- `ControllerGetTime` / `ControllerSetTime` are in **seconds**; `ControllerSetTimePercent` is 0..1.
- `ControllerFadeTo` fades over time (the port's first version jumped at once).
- Flags pick the sound group: voice, music, ambient, else effects.

## 2.7 Animation mixing: how a pose is made

> **Spoiler warning:** some examples below come from later scenes of chapter 1, among them a puzzle in the jungle.

Each frame, each character's skeleton is built from many layers at once: the idle, the walk, the
current chore, the mood, head gestures, blinks, mouth shapes. The original mixer
(`AnimationMixer_ComputeValue`), as the port finally understood it:

1. **Each controller is mixed on its own**: its resources by their priorities, a chore inside a chore the same way
   again. What comes out is one value per bone. It enters the bone's mix at the **height** of its controller, with the
   share of the strongest of its resources. A scene's contribution counts twice (squared), a bare clip's once.
2. Per bone, values are taken **highest first**. Equal heights are averaged by weight. Once about full weight is
   reached, lower ones are ignored.
3. Each value is weighted per bone by the resource's **group include** against the bone's **group
   membership** (head gestures only move the head, and so on).
4. The result is pulled from the lowest one taken up to the highest.
5. It is pulled **from where the bone stands**, not from the rest pose (see "Poses stand" below).

The engine's own heights, **measured in the original** (chapter 4, 2026-12-30: a clip, or a small chore that sets a
mood, started at one number after another over what is asked about; which of the two is seen, and at the same number
both by halves). `rank_base` in `anim/mixer.h`:

| Height | Who stands there |
|---|---|
| 11100 and up | mouth shapes |
| 10000 | hair and feathers in the wind (their script gives the number) |
| 9900 | a talk's lines |
| 100, or the number a script gives | `ChorePlay` |
| 0, or the number a script gives | `PlayAnimation` |
| -597 | the glances (`look.lua` gives that number) |
| -598 | the third idle, "Walk Animation - Eyes", and the ambient scenes (`game.lua`) |
| -599 | walks and runs, clip or chore |
| -600 | moods (style idles) |
| -998 | a dialog's background chores |
| -999 | the triggers' chores (`trigger.lua` gives the number) |
| -1000 | the first idle, "Walk Animation - Idle" |
| -1001 | the second, "Walk Animation - Idle Face" |

Until patch 0105 the port had these in an order of its own, found by what was seen. Three things were wrong in it: the
"Idle Face" stood over the idle (McGee and Hardtack in chapter 4's courtroom looked straight ahead, not at the
witness), a scene started by a script at 100 or more covered a talk's lines, and a walk that is a chore stood under
the moods. And all resources of all controllers stood in one row: in nine moments of talks with two half-counting
gestures the wrist was up to 10 cm off, now within 1 cm. **The same order holds for what is keyed and for who places
an agent**: the lower ones first, the highest has the last word. `TOMI_OLD_HEIGHTS=1` / `old-heights.txt`,
`TOMI_MIX_FLAT=1`: as before.

**Equal heights and keyed values:** numbers mix by the same rule; for yes / no and text the original lets the *older*
chore win, the port the newer. 36 conversations run side by side (chapter 5.5: 559 camera cuts, 711 changes of mood)
show no difference from it, so it was left.

Getting these wrong produced every "the monkey in LeChuck's hand looks wrong" report. **The height always
comes first** (patch 0027): `lab.lua` plays De Singe's tilted table at 102 over the turned one at 100,
whose resources have priorities 1 and 2. With the numbers left out the two were averaged, so the table
stood half tilted and jumped 0.33 m after each tilt, Guybrush with it. The hair and the feathers in the
wind (10000) lay still in every talk, and Guybrush slid past D'Oro because a trigger's chore covered his
walk. `TOMI_NO_SCRIPT_PRIORITY=1`: as before; `TOMI_NEST_SUM=1`: an inner chore's priorities added up;
`TOMI_NEST_LINEAR=1`: its contribution counted once.

**Poses stand** (patch 0104). An animation that counts only partly pulls a bone towards its own value *from where the
bone stands*, by its share, and in every picture anew. So one that fades out leaves the bone where it was, and one
that fades in has it sooner than its share says. Measured with the chest in chapter 4's jungle: paused at a share of
0.5 the way that is left shrinks by half a picture; after the chest has fallen open, its scene fades out over the last
quarter of a second, and it stays open. The port mixed over the rest pose, and the chest closed again. `StandingPose`
keeps each agent's bones from picture to picture (the port draws fewer than the original's 60: one picture stands for
several steps). `TOMI_POSE_FROM_REST=1` / `pose-from-rest.txt`: as before. **Bones of things without a skin** move
too: what hung on one stood at the thing's feet (`TOMI_BONES_NEED_SKIN=1`: as before).

**The walk animator plays up to three idles at once** (patch 0026): "Walk Animation - Idle", under it "Walk Animation
- Idle Face", over both "Walk Animation - Eyes" (`module_walk_animator.prop` has all three). The port knew only the
first. Without the second Guybrush stood on his own ship in the last part with his arms straight out: there his first
idle only names the second one, in which he wrestles with his poxed hand. Also missing were the hand's twitching from
the beach on, LeChuck's glowing beard, Jacques's clouded eyes and the ocean's drifting waves. The "Idle Force Start"
of an idle is the second it starts at (-1: a random point). `TOMI_NO_SIDE_IDLES=1`, `TOMI_NO_FORCE_START=1`: as
before.

A **bare forward animation** (a walk or run that is a single `.anm`, not a chore) plays on a controller of its own
**above** the idle's layers. Running on the deck (R on the Vita) uses the bare
`sk20_move_guybrushwalkdeterminedship.anm`; the port put it at priority 0, under the idle's weight shift (2), so
Guybrush slid along at the right speed (~2.3 m/s, as the real game) with his legs still. Fixed in 7b8aa69, but that
fix ranked it too high (+70000 in the end, over every chore), so when the end cut-scene moved Guybrush onto the plank
his walking stride beat the cut-scene's floating pose. Now it has the walk's own height (-599: over the idles and the
moods, under every chore). Some animations, such as the real run `sk20_move_guybrushrun.anm`, are made only of
`KeyframedValue<Transform>` tracks; the port reads those too now.

Two more rules:

- Bone **translations** in this data are **unit directions**, not positions (value flag `0x200`):
  position = direction × the bone's length, rotated into place. That is why the "positions" all
  looked like length 1 at first.
- **Walk idles** start at a **random point** and play at a **random speed** within the agent's
  "Idle Scale Range" (for example 0.85 - 1.15). So in the real game, idle poses differ from run to
  run, and no frame-exact match is possible for agents standing in their idle. The port uses its own
  generator with a fixed seed so its own runs repeat exactly.

### Look-at (head turns)

Chores contain `Procedural_LookAt` resources that turn a head towards a target. The real engine
inserts a private node **at the head's parent** (the neck) and turns that, clamped to the module's
limits (30 deg left/right, 35 up, 20 down). Measuring the turn from the head instead put LeChuck's
head about 14 degrees too low. Out-of-range angles are clamped, not dropped.

**"Look-ats off"** (3a517b3). Some idles carry `Procedural_LookAt` resources **with no target agent**.
Guybrush's proud mood idle (`sk20_idle_guybrushproud`) has three (head and both eyes, priority 50).
They turn nothing, but they are pose resources, so like any pose they **hold** after their block
(see "Finished poses hold" in 2.6), and while they hold, a lower-priority look-at on the same bone
counts only by 1 − their weight. So a proud Guybrush looks at no one. The port dropped them, and on
Flotsam's dock Guybrush's head was thrown back ~20° while talking to Winslow (a background chore's
look-at stacked on a head gesture). Against the real head (oracle `winslowlook.txt`) now 5.8° mean
off (18.3 before). A first fix that let any higher controller's head animation cover a look-at
(d69c8b8) fixed Winslow but broke the Elaine conversation on the deck (`elaineheads.txt`), so it was
replaced. Switches: `TOMI_LOOKAT_HOLD`, `TOMI_LOOKAT_OFF_IGNORED` (chapter 12).

**Look-ats sit in inner chores and in idles too** (patch 0025). The eyes' come that way
(`nipperkin_eyes_lookatguybrush.chore` inside what Nipperkin does at his table), and so do most of the
"look-ats off". The port took a chore's own only, only for agents that chore also animates, and none of an
idle's: the speakers did not look at each other while the player chose a line, and LeChuck, Winslow and the
Voodoo Lady did not look up at Guybrush. A look-at counts by its contribution keys at every moment, as
animations do, and has the height of its controller. The higher one leaves the lower ones on the same bone
only what its weight doesn't take (`TOMI_LOOKATS_OWN_ONLY=1`: as before). Note: probe scripts
that read a bone through `AgentAttachToNode` + `AgentGetWorldPos` see the pose **without** the
look-at; compare heads with `TOMI_BONE_LOG` instead.

**Look-ats aim other things than heads** (patch 0081). The merfolk's weather vane is two of them: its arrow at the
agent `windFocalPoint` (each place of the jungle has its own, at the way to go), its wheel at a fixed point. It showed
the wrong way for two reasons:

- On an idol and on the Voodoo Lady's hut **nothing but look-ats plays** on it. With no animation the port drew the
  rest pose and left the look-ats out, so it pointed the same way everywhere (`TOMI_LOOKAT_NEEDS_ANIM=1`: as before).
- In Guybrush's hand its look-ats have **"Use Private Node" = false**: there is no node of their own, the look-at is
  one more animation of the bone itself, and at full weight the bone points at the target whatever its animations do.
  The port added the hand's animation, 81 degrees (`ChoreLookAt::on_top`; `TOMI_LOOKAT_ALWAYS_ON_TOP=1`: as before).
  Nearly all others, heads and eyes, have true (the module's default).

**The target "cam" is the camera in use** (patch 0106). No place has a thing of that name, so these look-ats did
nothing. In 21 scenes of chapters 1 to 4 somebody looks there: Guybrush when he tries two things together that don't
go together (`guybrush_genericcombine.chore`), with the bottle of hemlock, out of breath on the sea floor; the Voodoo
Lady at the start of chapter 4's docks, Winslow, Moose. Checked against the original with the sea floor's: his whole
body turns to the camera there. And the flames of the monkey at chapter 4's docks: their group (an `obj_dummy` with
one bone) turns to the camera, and the eleven pictures of the flame hang on it. Without it they were seen edge-on: no
fire at all (`TOMI_NO_LOOK_AT_CAMERA=1` / `no-look-at-camera.txt`: as before).

### Lip sync and moods

- A voice line's animation has one value, **"Phoneme"**, that sets the speaker's mouth shape key
  (13 shapes: AA EE I O U MM FV TH LL NN SH Default Neutral).
- The character's phoneme table (`.ptable`) maps each shape to a one-frame mouth pose; each shape
  fades in and out on a small curve, newest on top.
- **Moods** ("styles": Angry, Stern, Worried, Devilish...) are set by chores keying "Style Guide"
  and "Style Idle". A mood brings its own idle and even its own **second phoneme table** (angry mouth
  shapes).
- **"Style Idle" can also say "User Idle 1" to "User Idle 5"** (patch 0022). That is no mood: the
  agent's own property of that name says what it does. While the player chooses a line, a talk's waiting
  chore (`bg_..._dialogIdle`) gives both speakers their "keep-alive" this way, and the scenes say which:
  `bg_flotsamTownBeach_nipperkinGazetteKeepAlive.chore` for Nipperkin, others for D'Oro, McGee, Winslow,
  Crimpdigit and De Singe. The port looked for a mood of that name, found none, and the speaker fell back to
  what he does when nobody talks to him. So **Nipperkin sat down at every choice and stood up at every
  line** (seen on the Vita, 2026-12-23). `TOMI_NO_USER_IDLES=1`: as before.
- **A mood lasts as long as the conversation** (patch 0106). In the original "Style Idles On" of both speakers is true
  from the first line to the last. What a line gave stays while the player chooses the next one, and in a line that
  has no mood for one of the two; then both end together, and "Style Idle" is empty again (watched at chapter 5's raft
  and in its club). The port ended a mood with the line's chore: everyone went back to his neutral stance while the
  choices were up. `TOMI_MOOD_PER_LINE=1` / `mood-per-line.txt`: as before.

## 2.8 Walking, paths and triggers

- **Walk boxes** (`.wbox`): a triangle mesh of where you can walk. Paths are found with A* over the
  triangles through "gate points" on shared edges.
- The original calls `FindPath` with **radius 0**. "Walk Radius" (0.75 for characters) is only used
  to work out where to stand when using something. Using it as a path radius made every path fail.
- **Walkers turn smoothly**, not at once. Each frame the facing turns towards the path's direction
  (taken 0.01 m ahead) by a fraction `min(1, Turn Dampen × frame time)`; "Turn Dampen" is 12.5 for
  every character here, about a quarter of the remaining angle each 0.1 s. (The port faced each new
  leg at once until 5343424.)
- **The walk cycle's clock** advances by frame time × the forward movement ÷ the walk clip's stride,
  clamped at a minimum of 1 ("Forward Scale Min Clamp"); below a speed threshold the walk fades out.
  The original measures the movement against a transform kept from the *previous* frame; that may be
  why the real cycle gets ~0.06 s ahead of the port's at turns (still open).
- **`AgentAttachToNode`** hangs an agent on a character's bone (effects in `fxcontainer.lua` use it). It was only a
  name in the port until abcaaae. **`AgentGetWorldPos` and `AgentGetWorldRot` of such an agent give the place at the
  bone** (patch 0027), where the last picture had it. Until then they gave the character's feet, and the green glow
  around Guybrush's poxed hand rose from the ground between his boots. Since patch 0112 every place and direction that
  a script asks for is the one at the bone: `PathAgentGetUsePosition` too (the pry bar and the turtle on the merfolk's
  display in chapter 2 are walked to at 70 and 85 cm of height, as measured in the original; 39 and 55 before), the
  vectors, the turns, `AgentLocalToWorld` (`TOMI_NO_BONE_PLACES=1`: as before).
- Walk speed comes from the walk animation itself: a value with flag `0x4000000` holds the speed
  (Guybrush's walk: 1.6 m/s), times "Walk Speed Scale". Some files hold it as keys and not as a single
  value, `sk20_move_guybrushwalk.anm` (1.6 m/s) and `sk20_move_guybrushrun.anm` (3.2 m/s) among them. The
  port missed those and used 1.2 m/s for both, so on Flotsam he went too slowly and his feet slid (patch
  0026; `TOMI_WALK_SPEED_SINGLE=1`: as before).
- **A walk that is a chore goes round over the chore's length**, not its first clip's, and keys its agent's
  properties (patch 0026). In the last part Guybrush fights with his hand for 6 to 11 s as he walks,
  and only the first second of it was ever seen (`TOMI_WALK_CHORE_1S=1`: as before).
- **A target outside the walk boxes**: the character walks straight to the **nearest walkable point**
  and stops there. Measured in the real game: sent 3 m off the deck's side, Guybrush went straight to
  the nearest deck point in about 0.7 s. (The port's search once overwrote the target with each
  better candidate and walked the other way; fixed in a86dece. This matters on the Vita, where a tap
  often lands outside the walkable area.)
- **Footsteps** are detected from the heel bones' height (below 0.05 m = a step, above 0.075 m = foot
  lifted) and play the next sound of a list **in order**.
- **Every agent with a walk animation walks**, not only those with footstep sounds (bd2ea7b). The
  port's walk animator (`FootstepSystem`, `footsteps.cpp`) used to follow only agents with
  "Footsteps - Sound files"; in the original every walking agent has its own walk animator and the
  footsteps only listen to it. Nipperkin has no footstep sounds, so when the beach dialog and
  `cs_nipperkinLeaves` moved him his legs kept the idle and he slid. Now every agent with a "Walk
  Animation - Forward" key gets the walk clock (sounds still only with sound files). New walkers:
  Nipperkin and Marshall on the beach, Nipperkin on the dock, `GuybrushCredits` in the end titles.
  `TOMI_WALK_ONLY_FOOTSTEPS=1`: as before; `TOMI_WALK_STARTS=1` logs who starts and stops walking.
- **Path finding read freed memory** until 66b9ca0: `WalkBoxes::find_path` kept a reference into
  the list it was adding to, so a path came out wrong, or none, at random. Found by playing the whole
  chapter under AddressSanitizer.
- **Triggers** are oriented boxes; when an agent enters or leaves, a Lua callback runs. A hidden
  agent counts as outside. Chapter 1 uses triggers to switch the deck cameras as Guybrush walks.
  **No trigger is tested in a newly opened scene's first 6 frames** (a308943): the real game opens a
  scene and runs its start scripts in one go, but the port takes a few frames, and in the jungle a
  trigger saw Guybrush still at (0, 0, 0) before the start cut-scene placed him, pushed the wrong
  camera, and the jungle ended on `cam_nav_backarea` instead of `cam_nav` (`TOMI_TRIGGERS_AT_OPEN=1`:
  as before).
- **Which agents a trigger has to test is kept between frames.** The lists were made anew whenever
  the property sets' structure count moved (any key made in any run-time set), and each made them
  ask every agent's parents twice: 45-130 ms on the Vita at each arrival, and every frame at the dock
  for a while. Since dd44fdd they are made again only when agents come or go or the inheritance
  changes; since patch 0020 each agent's answer is kept by `AgentPick` (`scene/agent_pick.h`), which
  the footsteps, moods, lights and texts use too. The PC's dock arrival: trigger lists 0.2 → 0.0 ms
  a frame, the same camera triggers firing.
- **`WalkBoxesDisableAreaAroundAgent`** (and `Enable...`) close the walk triangles under an object, so
  nobody walks through it. The original takes the agent's selection box ("Selectable"), grows it by
  an optional size (a number or a vector, default 0), and closes each walk triangle that touches the
  box, tested in the agent's own frame. The port's first stand-in closed triangles with a corner
  within 0.5 m of the agent's origin and closed nothing in any of the jungle's three uses (the
  Merfolk door, the wishing well, the hole): Guybrush walked through them. Since 80a7a3d it is the
  box test (2 triangles closed each; `TOMI_WALK_AREA_RADIUS=1`: as before, `TOMI_WALK_AREA_LOG=1`
  logs).
- **Picking** (what's under the cursor): a ray from the view camera against each selectable agent's
  box; highest scene priority wins, then the nearest.

## 2.9 Cameras

**The player never steers the camera.** Each area has camera positions placed by the designers that
pan and switch automatically as Guybrush walks (trigger boxes, nav cams), and cut-scenes take the
camera over. Turning it further than designed shows unfinished backs of scenery. A right-stick
"look around" could only be a small nudge that springs back, an experiment at most.

- The **view camera** is the front of the scene's camera list. Scripts push and pop cameras.
- A chore that animates the scene agent creates a **camera layer**; its "Active Camera" key puts a camera on that
  layer. That is how cut-scenes take over the view. Of two such chores **the higher one's** camera counts, as with the
  bones (2.6), and among equal ones the one started last (patch 0105). Tried in the original with a scene of chapter
  5's finale played over a talk: at its usual height the talk's cameras stay, at 20000 its own are shown.
- **A camera cut can name a scene that is not open:** the scene the chore was made in (`mChoreSceneFile`), not the one it
  plays in. The port used to drop such cuts, so the place's own camera stayed on: at the end of chapter 1 Winslow was
  never in the picture, up in the crow's nest or at the wheel. Now the cut goes to the scene its camera stands in (patch
  0088). 36 chores that the automatic player met were hit: 13 in chapter 1, 10 in chapter 2, 12 in chapter 4, 1 in chapter
  5. The log names each one ("camera cuts of ... are for ..., which is not open"). How the original finds the scene was not
  looked up; the evidence is the camera names and the pictures. `TOMI_LOST_CAMERA_CUTS=1`: dropped, as before.
- **Camera-change callbacks** run whenever the view camera changes, also through chore keys, and they
  run as **direct calls, not threads**. Chapter 1 attaches the rain to the camera in its callback.
- **Nav cams** follow a target by choosing the time along their own camera chore at which the target
  is nearest the view's centre. Some have "NavCam - Always Active" and update every frame even when
  they are not the view camera; missing that put the camera 20 m away after a switch.
- **How they move** (patch 0103, measured picture by picture at the beach and in the jungle of chapter 4, to 0.1 mm).
  Modes 4 and 5: the camera goes from where it stands towards the best place on its track, by the frame's time × the
  dampening in each picture. The port let the *time* on the track follow like that: the same on an even track, a jump
  where a stretch is short in space and long in time (`TOMI_NAVCAM_EASE_TIME=1`). Mode 7: it stands where the scene
  has it, whatever its animation (`TOMI_NAVCAM_SEVEN_MOVES=1`). Some tracks key the width of the view as well, 13
  cameras in the five chapters; it follows by 0.9 of the same step (`TOMI_NAVCAM_OWN_FOV=1`). The target can be a
  **bone** ("NavCam - Target Agent Node": "root", "spine2"): the sword fight in chapter 4's club is shown that way,
  and the port looked at the fighters' feet (`TOMI_NAVCAM_NO_BONE=1`). While the target is out of sight all along the
  track, the best of the coarse steps counts, without the finer search (`TOMI_NAVCAM_FINE_ANY=1`). All five switches:
  as before.
- **A camera can hang on a bone** ("Scene: Attach Node"), and so can what a nav cam looks at. Four do: three on the
  plate of De Singe's examination table in chapter 1, one on Guybrush in chapter 5's finale. The port put them at
  their owner's feet: while Guybrush lies strapped to the table, some fifty lines showed his legs and a hand, not his
  face, and in the finale "Whoaaaa!" showed his boots. The lab's own camera (mode 2) looks at `obj_lookAtCamera` on
  the same plate, so it turns with the table; here it looked at the table's foot all the time. The drawing poses the
  camera's owner first, so that the camera stands where the bone is in that very picture; clicks and screen positions
  take the bone as last drawn. Until a bone has been drawn once, a nav cam does not count as started and so stands
  right at once (patch 0112). `no-bone-camera.txt`: as before.
- **A keyed field of view lasts only while its chore plays.** Every camera goes back to its own
  field of view and near / far planes (its scene values, or what `CameraSetFOV` set) at the start of
  each frame, before idles, chores and animations key them again. The finale's camera kept a field
  of view of 38 that an ended chore had keyed (the real one is back at 30); fixed in a308943
  (`TOMI_CAMERA_KEEP_KEYED=1`: as before; `TOMI_FOV_LOG=1` names the chore that keys a camera's field
  of view).
- **Nav cams without an animation still move** (54b529a). After the talk with Winslow the scripts
  make `cam_nav_dockFollow` the view; it has no "NavCam - Animation", and the port skipped every nav
  cam without a track, so the camera stood still and Guybrush walked off the screen. The original's
  `NavCam::Update` (0x41189c) has a part for each mode: mode 8 (`eDynamicConversationCamera`) puts the
  camera "Dynamic Conversation Distance" from the target point towards the reference agent and looks
  at the point; mode 2 (`eLookAt`) stays and looks. Both ease by frame time × dampen, and a factor of
  0 or less turns the easing off: the camera goes there at once. Measured in the real game (oracle
  `dockfollow.txt`) at four places of Guybrush, the port's camera is now within a millimetre and
  1.1-1.9 degrees (`TOMI_NAVCAM_NO_PROCEDURAL=1`, `TOMI_NAVCAM_DAMPEN0_HOLDS=1`: as before).

## 2.10 Dialogs, subtitles, voices

- **Extensions lie.** In this build `.dlg` is the older `DialogResource` system (used by all 26 game
  dialogs) and `.dlog` is the newer `Dlg` system (two files). Always read the class names inside.
- A dialog has branches, items and exchanges. **Rules** decide what is visible (property checks on
  "Game Logic" or an agent's properties).
- `DialogRun` only queues; the dialog manager runs the dialog over the next frames. Only one branching
  dialog runs at a time, any number of single "solo items".
- **A solo item counts as running before it starts.** `dialog.lua`'s begin handler asks
  `DialogIsSoloItemRunning` and, if true, stops the other dialogs (the ship's background chatter). The
  port runs a solo dialog's begin callback before it makes the item, so the answer was false and the
  chatter talked over the item's lines. The original also counts a pending solo item; the port does
  too since 5b7e1f5.
- **A location change ends the running dialogs** (see 2.5, `Scene::ShutdownAll`). Logged as
  "dialogs: N running, M queued ended (the scenes closed for a new location)".
- **Playback modes** decide which exchange of an item plays next (in order, stop at end, shuffle...).
- Text comes from the **language database** (`english.langdb`) by id. `[director's comments]` and
  `{acting commands}` are stripped before showing. The PC data also has `french`, `german` and
  `russian.langdb` (full translations, ~2,400 lines each). A line's voice file is named by its id,
  and the ids are the same in every language, so another language is its text with the English
  voices, as in the PC release. `LanguageSetDatabase` switches the file and stores the choice in the
  preferences ("Game Language Database"). The port's copy of dialog texts for drawing is looked up
  again when the language changes (`DialogStore::lang_gen`).
- **A line can take another line's recording and mouth:** `mhVoiceData` and `mhAnimation` in the language database name them
  ("<id>.wav", "<id>.anm"). The port used to look only for the line's own number, so such lines were silent (patch 0085;
  `TOMI_OWN_VOICE_ONLY=1`). In the talks with chapter 3's manatees only the French and the Russian text name them; the port
  reads the names from `french.langdb` for the other languages too (patch 0090, [Chapter 1 inside](Chapter-1-inside), 6.11).
- **Subtitles** are created when a voice resource's contribution rises above 0 and destroyed when it
  falls back. A long line is shown in **pages** of "Max Lines To Display" lines; the page shown is the
  last one whose first character's share of the text is not past the line's elapsed share of
  (its length − 0.75 s).
- **Voices**: iPad lines are Speex (`.vox`, 32 kHz ultra-wideband, 640-sample packets); PC lines are
  mostly Ogg Vorbis inside `.aud`. Decoded Speex audio runs up to 0.072 s past the stated length:
  play only the stated length.

## 2.11 Sound

> **Spoiler warning:** one example below names a scene of chapter 2.

- `.aud` files are a small header plus an **Ogg Vorbis stream at offset 56**. Scripts name sounds
  `x.wav`; the engine finds `x.aud` (or `x.vox`).
- A sound is tied to a playback controller: volume = contribution × group volume × scene level;
  it pauses and ends with the controller.
- **Drift resync**: if a sound is more than 0.65 s away from where its controller says it should be,
  the engine seeks it. If the game clock loses time, every sound jumps back. That is exactly what
  made LeChuck say "monkey" twice in the port (chapter 6).
- Group volumes are multiplied from three factors: the menu volume, the project's audio mix (set in
  `_project.lua`) and the scene's levels. Without the project mix the opening clipped badly.
- The iPad build uses **no 3D sound** at all: placement is only the chores' "pan" values.
- **Reverb**: 27 FMOD presets; chapter 1 never turns reverb on.
- **`ControllerFadeTo(controller, time, contribution)`**: the time comes first, then the target
  level. The port read them swapped (fixed in 9788c33), which garbled every fade: music pausing and
  resuming, and the ambient sounds that rise and fall at random. Check the order of every API
  call's arguments against the original, not against the name's obvious meaning.
- Music and ambience controllers **loop**.
- **A chore's sounds are its own and those of every chore in it,** at any depth, and an agent's idle has
  sounds like any other chore. The port played a chore's own only: 502 sounds of chapter 1 and 434 of
  chapter 2 were not heard (Nipperkin's pencil, D'Oro's shovel, the knives in the lab; all the clashing
  swords of the fight with Morgan, which is her idle). Proven with a recording of the original's chapter 2,
  61 sounds of the opening each at its time (chapter 5.4; patch 0071; `TOMI_INNER_SOUNDS_OFF=1`,
  `TOMI_IDLE_SOUNDS_OFF=1`: as before).
- **A sound begins again at its end only if its time keys go back to the start** (a loop is a saw-tooth of
  time keys). The port let every sound over 0.5 s go round until the game took it away, a frame or so late:
  short ones were heard twice, and one that its keys hold at its end began again and again - the opening's
  music under the main theme in the end cut-scene (patch 0071; `TOMI_SOUND_LOOP_OLD=1`).
- **A sound of one channel plays at 71 % on each side** (FMOD's way of placing it in the middle), one of two
  channels as it is. With that every sound is as loud as in the recording, and the mix no longer passes full
  scale (patch 0071; `TOMI_MONO_FULL=1`). A sound's first moment is at full volume
  (`TOMI_SOUND_SOFT_START=1`: faded in).
- **Of the sounds of one file only the one begun last is heard.** When it ends, the one before it goes on where it would be
  by then. The sounds of the scripts (`SoundPlay`; "x" and "x.wav" are the same) and those of the chores count each for
  themselves, so one of each can be heard at once. Measured in the original's chapter 2
  ([Checking against the real game](Checking-against-the-real-game), 5.4). The port used to mix all of them: the three
  waterfalls of Spinner Cay, begun in the same frame, were three times as loud (patch 0092; `TOMI_SOUND_ALL_COPIES=1`: as
  before).
- **`ControllerSetVoice`, `SetAmbient` and `SetMusic` do not reach a chore's sounds.** They count for `SoundPlay`'s. A
  chore's sounds are effects, or music by their resource's flag. `Game_SetAgentIdles` marks its sound chore as voice, and in
  the port the muttering in the throne room was 1.7 times too loud (patch 0092; `TOMI_CHORE_SOUND_MARKS=1`: as before).
- **`SoundPlay(sound, volume, fade)`**: the second argument is the controller's contribution, a third
  one (not 0) a fade-in in seconds (`LuaHelperPlaySound`, 0x3a2dbc). The port ignored both, so the
  jungle's direction sounds started at full volume at once, far doors too; `sound.lua` also starts
  the music and ambience at the scene's own scale this way (`TOMI_SOUNDPLAY_FULL=1`: as before).
- **Time sync off and drift: two controller flags** (2026-12-23, 3edfaa7).
  `ControllerDisableTimeSync` sets flag `0x8000`: such a controller advances by the unscaled time,
  never parts from its audio, and is never moved back. `ControllerDrift` sets `0x40000`. The port's
  versions did nothing, so the jungle's looping sounds were moved back at every stall
  (`TOMI_NO_CONTROLLER_FLAGS=1`: as before).
- **A location change ends the sounds the scripts started**, except those that drift on: the Lua
  state is made anew at every change, and in the real game four looping copies of a sound were gone
  one location later while copies with `ControllerDrift` still played two later (oracle
  `junglesound.txt`). The port let every sound go on, so each jungle screen added one more monkey,
  boar, bee and bat loop and they all played at the dock: 3,023 drift jumps in 6.4 minutes of play
  on the Vita. Now `World::end_script_sounds` ends them just before the Lua state is made anew
  (`TOMI_KEEP_OLD_SOUNDS=1`: as before).
- **A looping sound's drift is measured around its loop** (f48fc76): the mixer wraps at the file's
  end while the controller's time is still just short of it, which looked like a drift of nearly the whole file; looping
  music and ambience also allow 2 s before a jump (`TOMI_SOUND_DRIFT_STRICT=1`: as before).
- **The port's own sound work** (patch 0019, b2d8faf): silent sounds are not unpacked at all, short
  ones are unpacked once and kept, music files from 96 KB on are read by the background thread, and a
  sound's length comes from the first 4 KB (1350e65). The town's music pieces (1.4 MB each) had been
  read twice off the card when a zone trigger started them: ~240 ms each on the Vita. The mixer also
  took a 0 from the buffer's end before each refill, a tick 0.09 s into every sound
  (`TOMI_SOUND_TICKS=1`: as before).
- **The deck has music in the real game.** The prologue pauses the background music before the
  opening; when the opening's chore ends, the key "Sound - Pause Music" goes false and the real game's
  music controller rises from 0.01 to 1.0 within a second (oracle `deckmusic.txt`). The port set the
  key too, but its callback never recognised it (see "callbacks get the key's name" in 2.4). Since
  6809475 the port's music also comes back at about frame 3,880, as the real game's.

## 2.12 Drawing

> **Spoiler warning:** some examples below name places and characters of chapters 1 to 5.

How the original draws a frame (see also `docs/renderer-original.md`):

1. **Collect**: every visible render object submits "render instances" (mesh part + shader variant +
   parameters + states) to the scene's manager.
2. **Sort**: by layer, then shader, then textures, then depth.
3. **Passes** (PC): a depth pre-pass, the colour pass, and a depth-of-field pass that writes only
   alpha. Glow and other after-effects come at the end.

Blended (see-through) parts are drawn **after all opaque parts**, in submission order, with depth
test on and depth writes off. Submission order is, within a layer, **the order the agents were made in**: those of a
referenced scene first, then the scene's own - not the order of `SceneGetAgents`, and not back to front (measured in
17 places of chapters 1 to 3, 2026-12-26: 5 of 5703 pairs the other way round, back to front 901). So the sea covers
the leaves and the crate behind Brillig Island's sand, in the real game too (`blend-by-depth.txt`: back to front, as
the port did before).

Three rules for see-through models that chapters 4 and 5 showed (2026-12-26, 9711ee5 and 7cb4fef):

- **"Render 3D Alpha"**: the model goes into the depth first, whole and without colour, then its colours. Without it the
  mouths and belts of chapter 5's ghosts showed through their backs.
- **"Render Force As Alpha"**, or any "Render Constant Alpha" of 0 or more: drawn among the see-through parts. The
  filling of chapter 5's rips had been painted over by the sky (`no-3d-alpha.txt` turns both rules off).
- **`mUVGenMode` 1**: the picture lies on the screen about the model's centre, not on the model (Stan's coat in
  chapter 4, the rips in chapter 5; no model of chapters 1 to 3). `no-screen-uv.txt`: on the model, as before.

**A change of "Render Layer" puts a thing behind all others of its new layer**, also one that is changed back at once.
Its model, its opacity, hiding and showing it, or the same number again don't (tried at chapter 5's raft, eight
times). `ghost_on.prop` does it, so Guybrush's ghost comes after the rip and the Ferryman's jar (patch 0108;
`Agent::turn`; `TOMI_LAYER_KEEPS_PLACE=1` / `layer-keeps-place.txt`: as before).

**Which parts leave depth** (measured in every picture of chapters 2 to 5, and right for chapter 1; patch 0108):

- solid parts and those with alpha test: yes. Blended ones (mode 1): never, not even when the picture has no holes and
  the part is drawn solid.
- a thing with "Render Force As Alpha" (chapter 5's rips): all its parts do, whatever "Render Depth Write" says. What
  fills a rip hides the wisps behind it.
- a thing with "Render Constant Alpha" *given* and no "Render 3D Alpha": none, although it is 1 and looks solid (the
  bottom of chapter 2's cliff, faded in once). `TOMI_FORCED_NO_DEPTH=1` / `forced-no-depth.txt`: both as before.

**Parts out of the picture are not drawn, one by one.** The original tests each part's own sphere; the port drew a
model whole as soon as some of it was in view (over chapter 5's places 55,194 parts, the original 35,679). Now it
leaves out the parts whose corners are all beyond one side of the view, a body's by where its bones are (patch 0110;
`TOMI_DRAW_WHOLE=1` / `draw-whole.txt`: whole; the pictures are the same).

**Order inside a frame matters.** The real game runs the scripts *before* the chores, so a value a
chore keys wins over one a script sets each frame. Example: the prologue sets the rain holder's
world rotation to zero every frame, but in the real game the rain's idle chore then turns it 91.6°
again. Since 7fa634d the port does the same: when a script and a chore both place an object in one
frame, the chore wins, but only for objects a script moved or turned directly (on the deck, just the
rain holder). A first try that let chores win over *every* later change also undid attachments and
walking: LeChuck turned his back and Guybrush walked off to the mast on his own.

### Lighting (PC data, measured against the real game)

- Lights are agents with `module_light.prop`: type (0 directional, 1 point, 2 ambient), colour,
  intensity, distances, groups.
- Each mesh part belongs to a **lighting group**. Careful: "Render Lighting Groups" maps the **CRC of
  the part's diffuse texture name** to a group, not the part's own group name.
- **All of it is decided for each part, by the part's own sphere** (its `mBoundingSphere`, turned and placed with
  the agent, not with its size nor a bone's movement; read from chapter 1's program, 0x775ac0, and measured,
  2026-12-25). Per part: **one ambient light** (the group's nearest that is on, 0x5f0ea0), **one directional
  light** (the nearest, 0x5f0b70) and **up to three point lights** (0x5f0f90). Further ones add **nothing**. (The port
  once summed the ambient lights, and the cabin door came out bright blue.)
- **Which three point lights:** black and switched-off ones are skipped, and so is a light whose far distance
  does not reach the part's sphere. The rest are ranked by how far the sphere's middle is beyond the light's
  **near** distance (0 inside it; past the far distance the far distance itself); the shader then fades each
  light per pixel. Three earlier readings were wrong, each seen in one place only: ranked by strength (the
  iPad's), the Voodoo Lady's shop had no purple glow; measured from the agent's place and by the far distance,
  her chair in chapter 3 lost its blue light; with equal near and far distances taken as no reach, Guybrush
  stood black in the manatee's mouth. `TOMI_LIGHT_ORIGIN=1`: from the agent's place and by group, as before.
- A directional light's forward axis points **towards** the light.
- The sum of dynamic lights is **clamped at 0 before** the lightmap is added (one light in chapter 1
  has a negative colour).
- **Lights at zero intensity must be kept.** If dropped, a part finds no light in its group and falls
  back to a full-strength default light: white logos, white rain.
- **A group that no light of the place has gets the lights of the group "default"** (tried with chapter 5's rips:
  `light_ripColor`, switched off, turns what is behind them dark), but not a part with a light map: it has its light
  map alone (45 parts of chapter 4's docks, group "meshesC"). If there is no default light either, a solid part is
  dark, or as its own ambient colour says: the paper that the wind blows over chapter 4's night beach shone white in
  the port. A see-through one keeps its full light. `no-default-lights.txt`, `TOMI_ALONE_BRIGHT=1`.
- **A lamp's distances** (tried with a candle in the Voodoo Lady's hut, eight pairs; right for every lamp of all five
  chapters): first the far one is taken, but not under the near one that the lamp has (1 m for a new lamp), then the
  near one, not over the far one. The light falls off by 1 / max(far − near, 0.001). So every lamp reaches 1 m at
  least (the hut's shrine, given 0.7), and one with both the same gives full light as far as that and nothing beyond:
  the port had no end there, and a row of bright dots ran along the sail's hem in the manatee's mouth.
  `lamp-no-end.txt`.
- **An ambient light takes no notice of "Light Dimmer"** (the wreck's figurehead in chapter 3's belly stood in the
  dark). `ambient-dimmer.txt`.
- **A part that shines by itself** (`mbSelfIlluminated`: eight parts in all five chapters, LeChuck's and the
  Ferryman's eyes, the glass of Winslow's lantern, the cannon's sparks) takes no light at all: its picture as it is,
  times 1 (the port's stand-in light for parts without any, 0.6 to 1 by its direction, made LeChuck's eyes dull until
  patch 0113). `self-lit-lamps.txt`.
- **A lamp may take light away:** the light of the prologue's island (`light_islandFill`) has a red of −5. The
  original sends it as it is, and only the sum stops at 0; the port cut each lamp off at 0 (until patch 0113).
  `no-negative-light.txt`.
- **Pictures that lie on the screen** (Stan's coat, the rips) take light up to 1, no more. `TOMI_SCREEN_LIGHT_FULL=1`.
  (All from patch 0107, if no other is named; each switch: as before.)
- Lightmapped parts: texture × (2 × lightmap × lightmap alpha + clamped lights), plus bump-mapped
  variants that use a lookup table the engine builds at start-up.
- **A part with a light map is lit only by lights marked "Dynamic on LightMap"**, the ambient one too
  (0x77611a). If none of the part's own lights has the mark, it is drawn with the PC's `_vnd` programs (0x7745ce):
  light map only, plus the point lights' specular if it has a specular colour. This is decided **for each part**,
  not for the group: one candle's light with the mark had taken the shine off everything in the Voodoo Lady's shop.
  The deck's ship has such lights and is drawn with ambient + those lights, no specular; on Flotsam's beach no light has
  the mark. The port lit the beach's walls, planks, sand and boat 15-27 levels too bright until 6a622d5 (stone wall
  now (102, 86, 49) against the real (100, 85, 45)).
- **The Vita draws no such specular** (too slow), but the ambient light without the mark must stay away all the
  same. It was added on top of every light map until 2026-12-25: the docks were half as bright again as the real
  game's (on the Vita the plank path and the rocks looked over-bright).
- **A light map on a part with relief counts for 71 %** (more where it is bright): the engine's lookup table against
  a flat normal. The Vita's shader has no relief, so it takes that factor alone (`no-relief-factor.txt`: not).
- **Relief (bump maps) also shows on lit parts without a light map** (08b826a): Roe Island's iron barrels.

### Specular highlights and reflection maps (PC data, traced in the real game)

- **Which parts shine.** In a traced real deck frame, parts **without** a lightmap and **with** a
  specular colour use the specular program (`normalmap3lights_spc`, 95 draws: Guybrush, LeChuck, the
  monkey, the pirates, the wheel, the ocean waves, the star dome). Parts with specular colour 0 use the
  plain program; lightmapped parts get no specular on the deck even with a specular colour (the
  pirate ship). Only **point lights** make highlights, not the directional light.
- **The formula's idea.** Per point light: take how closely the surface faces halfway between the
  light and the eye (a number x from 0 to 1), make a highlight of (a·x + 1 − a)², fade and colour it
  like the light, multiply by the part's `mfReflectivity` and its specular colour (or specular colour
  map), and add it to the lit colour. The squared line stands in for the classic x to the power n
  (n = 1 / eccentricity²); the engine picks `a` so the two curves differ as little as possible. The
  port's own fit gives 35.4653 / 8.7788 / 7.0005 where the real game sent 35.4652 / 8.77819 / 7.00095.
  With "specular on alpha" the highlight's brightness is added to the alpha too.
- The port has it since 68fb480: per pixel on the PC, summed per vertex in the Vita's lighter shader.
  On the deck only the characters change (Guybrush's hands now as bright as the real frame's).
- **Reflection maps** (`mhEnvMap`, 5 sets in chapter 1: the monkey coffin on the deck with
  reflectivity 0.23, Le Flay's sword, the tar puddle): the view direction is mirrored on the surface's
  normal, that direction picks a point in the reflection picture, and picture × `mfReflectivity` ×
  the picture's alpha is added to the lit colour (`normalmap3lights_env`; ported in 6f84805). The coffin
  gets a faint blue sheen.

### Camera-facing meshes

"Camera Facing" meshes (glow balls, LeChuck's energy spheres, the vignette, the inventory's golden
combine circles) take **the camera's rotation times half a turn about the up axis** (PC 0x7617f0,
the constant quaternion (0, 1, 0, 0) at 0x90d114). The port first used the camera's rotation alone:
the combine circles then faced away from the inventory camera and were culled, so an item put on a
golden circle vanished, and the vignette needed two stand-ins (reversed winding, mirrored u) to look
right. With the half turn (c1354e1) both stand-ins are gone and the real game's draw matrices for the
glow balls agree in sign (oracle `glowballtrace.txt`). "Camera Facing Type" is 0 everywhere in this
game, so this one rule covers it.

### The hotspot key's dim

Holding the hotspot key (F4 on the PC, L on the Vita) runs `selectiondimmer.lua`, which marks every
usable agent with `RenderSetAgentSelectableAE` and ramps `RenderSetSelectDimAmountAE` to 0.8. The
script needs `GetAverageFrameTime`, which the port lacked, so nothing happened (fd1c296). The iPad
engine does nothing with these calls; the PC darkens the picture and keeps the usable objects
bright. The port does it as the PC exe's `fx_dimselection` effect reads: the glow passes draw the
selectable agents' parts as a mask, and the picture is mixed towards 0.2 × itself outside it. Only
the scene holding selectable agents does this (the overlay and interface scenes after it once took
the picture to 0.2⁵, black), and since 3888c64 glowing parts no longer enter the mask (LeChuck's storm
swirl stayed bright over a third of the sky). Whole frame: port 0.35 of the undimmed brightness, real
0.365. **Still different:** a later trace showed the real dimmed frame has no `fx_dimselection` quad
at all; it ends with a blended full-screen overlay, and the usable objects stand out less (LeChuck's
hat keeps 0.55 of its brightness, 0.75 in the port).

**Since f6f3121 the port shows names instead (a change of the port's own, not the original).** The port's Lua wraps
`selectiondimmer.lua`: while the key is held, every usable agent on screen gets a label with the
game's own hover name (`Game_GetPopUpText`) at its selection point, in a copy of `ui_subtitle_popUp`;
labels are kept on screen and pushed down past one they would cover (12 at most). Deck: Important
Monkey, LeChuck, The Legendary Rock of Gelato, Cannon, Quarters Door, Hatch. Setting
`PortDimHotspots = true` in the port's Lua brings back the darkening.

**On the island's map too, since 2026-12-24.** The map switches `game.imap` off and turns
`map.imap` on, which has no entry for the key, so it did nothing there. The port adds the key to
`map.imap` once, when the map is read (`input.cpp`: `Game_OnButtonDimmerPress` / `Release`, as in
`game.imap`; the maps stay for the whole run while the scripts run again at every location change).
With the map open, the labels name the places one can go to (`kGameSelectable`, as the map unlocks them)
with the name the map's own `Map_OnRollOn` shows under the cursor: `DialogGetText("ui_map", "Map
Location - Text Name")` - Beach, Dock, Jungle Entrance, Giant Doorway, Creepy Shack, Giant Wind Control
Device, Buried Treasure. On a touch screen nothing rests over a place, so these names were never seen
on the Vita before. `TOMI_NO_MAP_LABELS=1` or `PortMapLabels = false`: as before.
Chapters 2 and 5 since patch 0095: chapter 2's two sea maps have scenes of their own (`ui_mapGulfMelange`,
`ui_mapIslandsJerkbait`), and chapter 5's places take their names from `DialogGetText("ui_saveload", "Map Location -
Script")`. Chapter 4 has chapter 1's map, chapter 3 none.

### The glow

> **Spoiler warning:** names characters and places of chapters 4 and 5.

Parts with a glow intensity are drawn once more into a picture of their own: their colours, then their strength into
its alpha. Both are blurred, and picture + 5 × colour × strength comes out. As both are blurred, the glow grows with
the *square* of the share that can be seen of a glowing thing. Measured in chapters 2 to 5 (patch 0111):

- **"Render Depth Test Function" is the test of the glow's colours, nothing else.** "Less" for chapter 5's ghosts
  (`ghost_on.prop`, Kevin, Ted, Morgan, Bill): their own depth is there already, so they have no glow; the port gave
  them a halo. "Equal" for the moon over chapter 4's docks, which leaves no depth: none either.
- **A see-through part's strength is blended by its picture's alpha**, all others' is the same all over. So the fog
  (0.2) glows next to nothing.
- What stands before a glowing part hides its glow, too: only thin strips shine between the shutters of De Singe's
  balcony door.

What the Vita does instead is in [Porting to the PS Vita](Porting-to-the-PS-Vita#74-gpu-lessons-the-expensive-ones),
lesson 9.

### Blend modes, culling, mip maps

- Alpha modes: 0 opaque, 1 blend, 2 alpha test + blend, 3 test only, 4 inverse test, 5 **source + destination**, and
  source × alpha + destination only while the thing is faded (its constant alpha under 1; until patch 0108 always,
  `mode5-alpha.txt`), 6 multiply, 8 additive, 9 reverse subtract (the vignette).
- Parts that are not double-sided are **back-face culled**; mirrored parts (negative scale) cull the
  other side. Without culling, the sky dome's near wall hid a whole shot.
- PC textures store only the top mip level but say they are mip-mapped: **the engine builds the mip
  chain at load**. The real game also uses anisotropic filtering ×4.
- **Each texture says whether it repeats or stops at its edge** (its `mSamplerState`, chapter 3.7).
  Nearly all repeat, but a few are clamped: the end cut-scene's "Tales of" banner slides in by moving
  its texture, and repeated it filled the screen with mirrored parchment. The port repeated every
  texture until c8f009d (`TOMI_WRAP_ALL=1`: as before).
- **Meshes whose triangle sets hang on different bones are posed** even without per-vertex bones
  (chapter 3.7, "rigid triangle sets"): Club 41's door slit, the weathervane, the town bell.
- "Camera Facing" meshes turn to face the camera (glow balls, energy spheres, the vignette); the
  exact rule is below.
- "Render Texture Overrides" swaps textures per part (the second pirate ship is the first one with
  nine textures swapped).

### Text

Text agents ("Text String" + "Text Font") are drawn as a 2D overlay at their agent's projected
position, laid out in font pixels against a reference screen size (800 × 600 by default, 1920 × 1080
for the UI). Menu labels take their text from a dialog resource.

- **Depth.** The original draws every text with the depth test on and depth writes off, at the very
  front, unless the text has **"Text World Space Z"**: then it sits at its own point's depth in the
  scene. In the menus only the save page's "story so far" text has it, so its lines go behind the
  wooden frame and the Back sign. The port drew all texts on top until 987663e.
- **Layer.** A text has a "Text Render Layer" and is drawn among its scene's parts by it, under those of a
  higher "Render Layer". Two things in the menu rest on it (patch 0032; `TOMI_TEXT_ALL_LAST=1`: as
  before): the "story so far" (0) lies under `ui_menu_content_backgroundStorySoFarOverlay` (1), the page's
  picture once more with a hole in its vertex alpha, so only four lines show, the last one fading; and while a
  page slides in, `ui_menu_content_foreground` (15) covers it and then fades. `ui_menu_textblocker` and
  `ui_menu_textblocker2`, two planes nobody can see, hide the lines above and below the wooden frame by their
  depth. (987663e's note "the menu has no mask mesh" was wrong: these three are the masks.)
- **Background.** "Text Background" puts a box in "Text Background Color" behind a text, at least "Text Min
  Width" × "Text Min Height" (units of 100 font pixels, as "Text Width") around the same point. The game hardly
  uses it for texts: its boxes are sheets over the whole picture, with a blank or no text at all, and a chore keys the
  colour's alpha. `ui_overlay` (`ui_overlay_fadeIn` / `fadeOut`) is **the fade to black** at New Game, between some places and
  at the end, and the **white flash** of the two explosions (the opening's end, the docks);
  `ui_inventory_fadeOutBlocker` (0.25) and `ui_menu_blocker` (0.6) darken the game behind the open inventory and
  menu; `fx_textBackground` has a depth of its own ("Text World Space Z") and darkens everything **behind Guybrush**
  while the pox flares up; `text_toBeContinued` is the end card's black. The port drew none of them until 2026-12-23
  (`no-text-boxes.txt` / `TOMI_NO_TEXT_BOXES=1`: as before). With depth of field on, the sheets with a depth of their own
  are left out: the scene's depth is not at hand there. A box around a real text (only the debug buttons have one) may
  have a margin in the original; not known.
- **Line height** = the font's height × "Text Leading" (`TextGetLineHeight`); `TextGetNumLines` counts
  the lines as the text is wrapped when drawn. The save page's scroll arrows (`scroll.lua`) need both
  (db897b7; the port's wrapping code moved to `render/text_layout.cpp` so the scripts and the drawing
  agree).
- **Pages and skipping.** A subtitle shows "Text Max Lines To Display" lines at a time (2 on
  `ui_subtitle`). `TextAdvancePage` moves the line's controller on to where the next page starts, or
  on the last page to the end, which skips the line. The right mouse button (Circle on the Vita) calls
  it through `Subtitle_OnMouseR` (ab6e7d4).
- **CR and LF are each a line break.** The original's line splitter breaks at a carriage return
  (0x0d) and at a line feed (0x0a) alike, so a Windows line end (CR LF) is two breaks. The credits
  (`credits.txt`, CR LF line ends, "Text Leading" 0.5) rely on it: half a line height twice. The port
  took CR LF as one break and every credits line sat half on the one before. Fixed in bd8510e
  (`text_layout.cpp`; `TOMI_CRLF_ONE_BREAK=1`: as before): 27 px a line at 1024 × 768, as the real
  credits.
- **The port's own additions to texts** (not in the original): the title screen's language flags are
  coloured glyphs the port draws in code at codes 0x10 - 0x17 of every font, and the Cyrillic letters
  for Russian come from the free PT Serif font (chapter 6.2).
### The cursor and a held item

Picking an inventory item to use or combine hides it from the grid and shows it **as the cursor**:
`Inventory_SetCursor` puts the item's picture in `ui_inventory_cursor`'s "Cursor Texture" (size 48 or
36, centred, green over another item) and calls `CursorSet`. The port's `CursorSet` did nothing, and
the port draws no pointer of its own, so the item vanished. Now the port draws the item's picture at
the pointer (on the Vita: at the last touch) while one is held (6b3d737).

The scripts hide the pointer (`CursorHide(true)`) when a scene begins that plays by itself, and show it
again after it. The held item goes with it (patch 0061: it had stood over the whole talk where it was
last used; `TOMI_CURSOR_ALWAYS=1`, `TOMI_CURSOR_LOG=1`).

### Scenes can be hidden in two ways

`SceneHide` hides a scene **and the scene's own agent** (whose "Runtime: Visible" is then false). A
chore that keys "Runtime: Visible" true on that agent shows the scene again. The inventory relies on
this: it is hidden at the scene start, and its roll-out chore shows it. The port hid only the scene,
so the inventory never opened (fixed in fea5e60).

## 2.13 Saving and loading

> **Spoiler warning:** some examples below name places and moments of the story of chapters 1 and 2.

- A save holds **no Lua state**. It holds which script ran last, the scene agents' places and
  attachments, and every saved property set.
- Loading closes everything, restarts Lua, rebuilds the property sets, and runs the last script again
  with the global `loaded` set to true. The chapter script reads progress from properties and skips
  ahead.
- **What a place's script keeps in a variable of its own is gone after loading.** The scripts know
  the case by the last script being themselves and take another way in. At the jungle's four idols that
  way forgets which idol the place has (`FlotsamJungleDay_SetIdolSelectables`), and the idol did not
  answer until Guybrush left and came back: the port makes the call itself (patch 0031). To find
  such cases let the automatic player go on from a save (`script_run -x "60:LoadGame('bot_108.save')"
  --play ...`): done from 100 saves over the chapter, this was the only one.
- **What the engine itself keeps outside the properties is lost, or worse, stays.** Three cases found by
  loading 119 games saved in chapter 2 (patches 0066, 0067):
  - *The floor a script has given a place* (`SceneSetWalkBoxes`: the bait shop, the throne room, LeChuck's
    ship, the ship at the docks in chapter 1). The scripts set the usual one each time the place opens, but
    not when a game is loaded, and count on the engine. It is the scene agent's property "Walk Boxes" now.
    Without it Guybrush, saved in the shop, stood in the city at the first step, still inside for the
    story, and the game could not be finished. `TOMI_FLOOR_NOT_KEPT=1`: as before.
  - *What chores did to pictures* (moved, faded, put in place of others; `World::tex_xforms`) belongs to the
    agent and goes with it when its place closes. After the finale every later ship had night pictures.
    `TOMI_PICTURES_STAY=1`: as before.
  - *Pieces of a floor switched off* (`WalkBoxesDisableTri`, `...AreaAroundAgent`) are on again in a new or
    loaded game: the original flushes everything it has read, so the port reads the floors again.
    `TOMI_FLOOR_PIECES_STAY=1`: as before.
- **A save keeps the bone a thing hangs on** (d0f740a). The original's `SaveGame::AgentInfo` holds
  `mbAttached`, `mAttachedToAgent` and `mAttachedToNode`; the port's save held only the agent, so
  after a load what a character held lay at its feet (Crimpdigit's bottle, the bomb on the
  clothesline; 224 such things in 100 saves over the chapter). The bone now goes in a part of its own
  at the file's end (`NODE`, with its length, so an older build skips it). Back at the same place
  after a load: 36,811 of 36,811 attachments (`TOMI_SAVE_NO_BONES=1`: as before).
- **The game's own saves are prepared ahead** (aeeff8b). The game saves by itself 35 updates after
  each arrival at the docks and at some points of the story, 16 times over the chapter. Every
  property set changed at run time (1,000 at the first visit, 3,500 late in the chapter; 0.3 to
  1.1 MB) was copied and written out byte by byte in that frame: 257 ms on the Vita. Now each set
  keeps its written form until it changes (`PropertySet::written`), and a few that changed are written
  again each update. PC, one save late in the chapter: 20.7 → 3.5 million instructions; the files are
  the same byte for byte (`TOMI_SAVE_ANEW=1`: as before; `TOMI_SAVE_CHECK=1` compares every kept piece).
- **The game's own rules, not faults:** the game refuses to save during a conversation; a save made with the map open loads into the jungle.
- New Game also flushes all run-time properties.
- **The preferences are saved apart from the game.** Leaving the settings menu after a change calls
  `Save(GetPreferences())`. The port's `Save` was a stub, so volumes, subtitles, pop-up text and the
  hint level went back to the defaults (`prefs_*.prop`) at every start. Since 17f0b40 it writes the
  keys the game changed (9 after a typical change) to `prefs.prop` in the save folder, in the port's
  own save format, and the game program reads it back at start-up before the project script. The
  test programs don't read it, so their pictures never depend on a saved file.
- **Save dates.** The save menu stamps a save with `os.date("%c")`. That text comes from the C
  library, which differs: the PC writes `12/17/26 07:19:53`, the Vita's library a long English form,
  and the Vita's library knows no time zone. The port now always writes the PC's form, and on the
  Vita takes the local time from the system clock settings (56ede72, `src/lua/loslib.c`).
- **The autosave is written in the background** since 2c986c8: the save is gathered on the frame (~2 ms) and written
  to the card by a thread of its own (one write at a time; quitting waits for it). The write alone took ~1.1 s on the
  Vita. The file is byte for byte the same. Since patch 0074 nobody else waits for the card: what is still to be
  written is a list in memory (`src/platform/save_later.h`) that every reader looks into first. And since patch 0097
  the names of the files in the save folder are known in memory after one look: right after a save the scripts list
  all saved games and ask for each of them, and the busy card let them stand for up to a second (`TOMI_SAVE_LOOK=1` on
  the PC: as before).
- **Quitting.** Quit → Yes in the menu runs `Game_Quit`, which fades out and calls `EngineQuit`.
  Without it the screen stayed black and the game ran on; since 065a947 the game ends at the next
  frame (on the Vita: back to the home screen).

## 2.14 Loading screen and the game clock

- `_system.lua` registers a loading function with `ResourceSetLoadingCall`; the engine calls it while
  resources load, and it cycles three pictures with `RenderFullscreenTexture`.
- The original's **game clock stops** while it loads. A port that lets the clock run during long
  frames skips the start of cut-scenes and makes sounds resync (see 2.11).
- **The port reads ahead under its loading screen** whatever it can (chapter 8.7 has the numbers):
  every chore a dialog file names (also those named only inside its scripts' text), the player's own
  dialog (`Game_GetPlayerDialog`, `guybrush.dlg`), hidden agents that a playing chore will show,
  reflection maps, and, a little each frame afterwards, the hidden scenes (inventory, examine,
  title cards). The real PC game stalls ~1 s at some of these points too.
- **When the port's loading screen ends.** The original's ends when loading is done. The port loads in the background
  as well, so its loading screen stays until the new place has been drawn and then waits for smooth frames: a second
  of frames under 70 ms at first; on the Vita the frames under the loading screen were slower than the same frames
  after it, so every load ran into the 4 s limit (cfd1848). Since 2952024 it ends 1.5 s after the new place is drawn
  when no frame of the last half second took over 250 ms, and since fb350cb half a second of frames under 70 ms is
  enough (`TOMI_LOADING_SECOND=1`: a whole second, as before). Since patch 0100 three frames in a row under 100 ms are
  enough (`loading-half.txt`: half a second of them). The 4 s limit stays.
- **The port's loading screen recognises a new location by its number** (`Scene::number`: each scene
  opened gets the next one), not by its address in memory: Flotsam's beach could be given the memory
  the ship's scene had just freed, the port took it for the old scene, and the loading screen never
  ended (9b68f21).
- **At a location change the port frees what there is no room for** (models, pictures, and when
  memory is short, animations), once the new place's scene is there and says what it uses; what both
  need stays, and since patch 0100 also what the places nearby show, as far as it fits
  ([chapter 8.10](Vita-performance#810-loading-what-is-read-when)). That is the Vita's memory story:
  [chapter 8.9](Vita-performance#89-memory-running-out-of-room).

---

Next: [3. Telltale data formats](Data-formats)
