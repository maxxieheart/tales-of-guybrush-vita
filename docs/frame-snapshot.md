# The drawing's copy of the game (frame snapshot)

Goal: the update of frame N+1 runs on another core while frame N is drawn (the Vita: ~7 ms
update + ~18 ms drawing one after the other today; overlapped, a frame costs about the drawing
alone). For that the drawing must not read anything the update writes. The design is a full
copy: after each update the parts of the game the drawing reads are copied into a second `World`
(the mirror), and the renderer draws from that copy only.

## What the drawing reads, and who writes it

The renderer (`src/engine/render/renderer.cpp`, `text.cpp`; `glow`/`dof` read nothing of the
game) and the frame loop (`src/app/game_main.cpp`) read:

| Read by the drawing | Where | Written by the update |
| --- | --- | --- |
| Agents' property values: `akey` (14 keys: visible, camera facing, scales, layer, depth, alpha, texture overrides, skeleton, mesh, mesh list, lighting groups, shared skeleton), `key(w_, ...)` (walk idle / forward animation, lights' 10 keys, "Render Lighting Groups", depth of field keys, "Render Texture Overrides"), look-at target node keys, text keys (`tkey`: ~20) | everywhere | scripts (`AgentSetProperty`, `PropertySet`), chores' keyed properties (every frame), style idles, triggers, dialog |
| Property sets' structure: keys, parents; `find`'s memo, `has_parent`'s memo (both written by *reading*) | `PropertySet::find` | key creation / removal, parents changed, sets loaded / dropped (`PropertySet::generation`) |
| Agent fields: `hidden`, `local` (transform), `parent`, `attach_node`, `camera` (fov, clips), `idle_chore`, `idle_time`, `texture_overrides`, `texture_override_all`, `name`, `props` | `placed()`, `world_transform()`, draw list, `build_agent_controllers`, posing | chores (blocking, attachments), walking, scripts (`AgentSetPos`, `AgentHide`, `AgentAttach`, `ShaderOverrideTexture`), `apply_idles` |
| Scenes: list and order, `agents` (order), `priority`, `hidden`, `fresh`, `cameras`, `chore_cameras` (rebuilt every frame), `scene_agent`, `name` | the frame loop's scene list, `draw_scene`, `drawable()` | `SceneOpen/Add/Remove`, `World::update`, chores (camera layers), `World::advance` |
| `World::controllers()`: order, `playing`, `chore`, `agent`, `time`, `contribution`, `priority`, `anim_rank`; `anims` / `anims_tried` (written by the renderer) | posing (`build_agent_controllers`, `skin`) | chore playback, `World::advance` (every frame), scripts |
| `World::tex_xforms` (by texture name) | texture picks | chores (every frame) |
| `World::agent_gen()`, `find_agent()` (the agent table) | light cache, controller index, shared skeleton, look-at targets | agents and scenes coming and going |
| `viewport_w/h` | projection, text | the renderer's setup (rare) |
| The walk clocks (`set_clocks`: game time, per agent walk time and contribution) | posing | footsteps / walk animator |
| Lip sync (`LipSyncSystem::entries`) | posing | the dialog's phoneme keys, `update` |
| `text_lookup` (dialog store), `text_progress` (subtitle playback) | `draw_texts` | dialogs, subtitles |
| Shared caches: `ResourceSystem::load`, `load_clip`, `load_skeleton`, `load_chore_anims`, `load_chore_lookats`, `load_font` | posing, meshes, textures, fonts | the update loads chores, clips, skeletons, scripts, sounds through the same caches |
| The profile counters (`profile_add`) | everywhere | everywhere |
| The loading screen: `g_resource_load_tick`, `RenderFullscreenTexture` | GL drawing and present | the scripts' loading call, resource loads during the update |

## The copy (`src/engine/scene/world_mirror.h`)

A `WorldMirror` owns a second `PropCache` and a second `World` built on it; the renderer is
constructed on the mirror's `World`. `sync()` runs once a frame, after the update, while neither
the update nor the drawing runs. Everything in it keeps its address from frame to frame (the
renderer's caches are keyed by agent, controller and property-key pointers), values are assigned
in place (strings and lists keep their storage):

- **Property sets.** Every live set has a twin by name in the mirror cache (`PropertySet::mirror_`
  points to it). A set is marked when it is written (`touch()`: `set`, `create`, `remove`,
  `clear_keys`, `replace_keys`, `assign`, containers handed to scripts); the sync copies the marked
  sets' values in place. When the structure changed (`PropertySet::generation`, now atomic) or
  sets came or went, every set's parents and key list are compared; a set whose structure differs
  is copied whole, sets gone from the live cache go, and the copy's own structure count (`PropCache::use_own_generation`)
  is bumped so that the renderer's key caches and the copy's memos are made again. (One shared count
  made each thread throw away the other's lookups mid-frame: r45.)
- **Scenes and agents.** When the scene list or any scene's agent list (pointers, order) differs
  from the last sync, the mirror's scenes and agents are rebuilt in the live order, reusing the
  copy of every agent that is still there (`Agent::mirror`, `Scene::mirror`); the agent table
  (`find_agent`) is rebuilt from the live one. Each frame every agent's drawn fields are copied
  (pointers translated to the copies), and each scene's priority, hidden, fresh, cameras and
  chore cameras.
- **Controllers.** Matched by id; the copy keeps the renderer's own `anims` (made again when its
  chore changes); the drawn fields copied each frame; the list in the live order.
- **`tex_xforms`**: values assigned in place, new names added, names gone removed.
- **The rest**: the walk clocks and lip sync are copied into the mirror; the subtitle text and
  progress the drawing will ask for are asked at the sync for every text agent in the mirror and
  answered from that table while drawing.

`TOMI_SNAP_CHECK=1` (or `snap-check.txt`): after each sync every set, agent, scene, controller
and texture transform is compared with the live one and differences are logged - the test that
the marks miss no write.

## Threads (stage 3)

- The main thread keeps everything GL: the drawing (with its mesh / texture uploads), the
  presents, the loading screen. The update (scripts, chores, sound's game side, input handling)
  runs on a worker thread (the Vita: 1 MB stack, cores 1-2, priority just under the posing
  helpers so they still get their cores).
- A frame: (main) poll input -> wait for the worker's update -> `sync()` (the update's results
  into the copy; the profile counters gathered) -> the worker starts the next update with this
  frame's input and time -> (main) draw the copy, present.
- The update never frees anything the drawing holds: the drawing holds only the mirror's objects;
  the shared caches (clips, skeletons, chore animations, look-ats, fonts) are never emptied, and
  they and `ResourceSystem::load` take one lock.
- While the update runs, the loading screen is turned by the main thread: the update's resource
  loads mark that the ring should turn (and the loading mode starts there, as before), the main
  thread turns it while it waits for the update.
- `serial.txt` in the data folder (or `TOMI_SERIAL=1`): the old way, the renderer on the live
  world, no copy, one thread. `snap-serial.txt`: the copy, but on one thread (update, sync, draw).
