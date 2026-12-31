# 12. Switches reference

[Home](Home) · previous: [Tips for developers](Tips-for-developers) · next: [Script API](Script-API)

> **Spoiler warning:** some rows name puzzles, places and story moments of chapters 1 to 5.

The port has many on/off switches, for tests and for restoring the old behaviour after a change
("A/B on the same build"). On the PC they are **environment variables**; on the Vita, which has none,
they are **switch files** in the data folder (`ux0:data/tomi_pc/` with PC data). Most files only need
to exist; a few hold a value. **Remove switch files after a test**: leftovers silently change later
runs. The log lists every switch file it found.

**With several chapters on the memory card** ([Porting to the PS Vita](Porting-to-the-PS-Vita), 7.3) a switch file
belongs into the folder of the chapter that is played (`ux0:data/tomi_pc2/` for chapter 2 ... `tomi_pc5/` for chapter 5). Those of the screen and
the graphics chip are read before the choice, from chapter 1's folder: `gxm.txt`, `double-buffer.txt`, `no-sync.txt`,
`gpu-wait-sleep.txt`, `msaa.txt`, `res-720.txt`, `res-640.txt`, `shader-cache-own.txt`; `chip-uploads.txt`,
`loose-uploads.txt` and `dxt-mips-16.txt` with the first picture, so put them into both.

This list was collected on 2026-12-16 from the source and checked against it again on 2026-12-17, 2026-12-21,
2026-12-24 and 2026-12-26; those of patches 0085 to 0093 were added on 2026-12-27, those of patches 0097 to 0114
(**version 1.3**, whose code is not in the repository yet) on 2026-12-30. If in doubt, search the code for the name
(`getenv("TOMI_` and `plat_file_open` / `data_switch` for the files).

Gone (no longer read):

- `TOMI_DIALOGS_SURVIVE_RELOAD` (its dialog stop was a duplicate and was removed);
- `TOMI_LOOKAT_OVER_ALL` (the cover rule it undid was replaced);
- `TOMI_PARTS_SERIAL` / `parts-serial.txt` (lived only from 9a3c970 to 73de4ab; the parts on the
  helper cores are now off unless `parts-cores.txt` / `TOMI_PARTS_CORES=1`). A `parts-serial.txt`
  left in the data folder is read by nothing and can be deleted;
- `TOMI_SOUND_LENGTH_READ` (dd44fdd: a music file read once more just for its length; since 1350e65
  the length always comes from the first 4 KB, see `TOMI_HEAD_WHOLE` below);
- `TOMI_TRIGGER_LISTS_SHAPE` (dd44fdd: the trigger lists rebuilt whenever the structure count moved;
  its per-agent answer was replaced by `AgentPick`, patch 0020).

---

## 12.1 Switch files (data folder; PC and Vita)

| File | Effect |
|---|---|
| `autorun.txt` | lines `frame:lua`, run at that frame (1/30 s units), e.g. `300:Game_New()`. Delete for normal play |
| `use-ipad.txt` | (in `ux0:data/tomi/`) use the iPad data even if the PC data is there |
| `fps30.txt` | a steady 30 fps for one run. Since e6af6c0 30 is the Vita's default anyway (a choice remembered in Settings still wins); the PC's default is 60 |
| `fps-auto.txt` | Auto frame rate for one run (`TOMI_FPS_AUTO`); normally chosen in Settings > Graphics and saved as `port-framerate.txt` in the save folder |
| `no-preload.txt` | don't read a dialog's chores ahead, nor the player's dialog (`TOMI_NO_PRELOAD`) |
| `read-ahead-inline.txt` | a dialog's chores and animations read inside the script call that asks for them, not by the low-priority read-ahead thread on cores 1-2 (`TOMI_READ_AHEAD_INLINE`; before ce1572a) |
| `load-when-shown.txt` | what is hidden when a place opens, and the map's, close look's and items' models and pictures, are loaded in the frame that shows them, not in the background (`TOMI_LOAD_WHEN_SHOWN`; before patch 0043) |
| `ready-chores-off.txt` | what a chore starts with is made in the frame that starts it, not in the background (`TOMI_NO_READY_CHORES`; before patch 0040) |
| `named-ahead-off.txt` | only what a dialog lists is read ahead, not the scenes named in the place's scripts and in the place itself, nor everybody's own idles (`TOMI_NO_NAMED_AHEAD`; before patch 0065) |
| `plain-cutout-off.txt` | Vita lighter shader: cut-outs drawn with the full shader again, not the plain cut-out variant (`TOMI_PLAIN_CUTOUT_OFF`) |
| `fps-hide.txt` | no fps overlay for one run (normally Settings > Graphics > FPS Counter, saved as `port-fpscounter.txt`) |
| `dof-on.txt` / `dof-off.txt` | depth of field on / off for one run (default on on the PC, off on the Vita; normally Settings > Graphics > Depth of Field, saved as `port-dof.txt`) |
| `rain-full.txt` / `rain-half.txt` | full-size rain (Vita default: half) / half-size rain on the PC (`TOMI_RAIN_FULL`, `TOMI_RAIN_HALF`) |
| `glow-through.txt` | the lite glow added over everything, after the picture (`TOMI_GLOW_THROUGH`; before patch 0111: lamps shone through walls and people) |
| `glow-same.txt` | every glowing part glows, with the same strength all over, and nothing small hides it (`TOMI_GLOW_SAME`; before patch 0111: halos around chapter 5's ghosts, one white spot at chapter 4's balcony door) |
| `glow-on.txt` / `glow-off.txt` | Vita: the full glow after-effect (two screen copies) / no glow at all. Default since 0ef7235: the lite glow (before: no glow) |
| `spec-lm.txt` / `spec-all.txt` | Vita: specular also on lightmapped parts / on everything, the PC's way (default since 6bb4458: characters only); either also gives lightmapped parts the PC's ambient rule back |
| `no-spec.txt` / `no-env.txt` | Vita: no specular highlights / no reflection maps (to measure their cost) |
| `draw-whole.txt` | a model is drawn whole as soon as some of it is in the picture (`TOMI_DRAW_WHOLE`; before patch 0110) |
| `glass-dull.txt` | Vita: the glass over chapter 4's idols without its shine (`TOMI_GLASS_DULL`; before patch 0109) |
| `shader-full.txt` | Vita: the PC's full shaders (per-pixel lighting and bump maps) instead of the lighter ones, to measure what they cost (e6af6c0) |
| `draw-each.txt` | every part of a model in a draw call of its own (`TOMI_DRAW_EACH`; before patch 0046) |
| `draw-no-range.txt` | draws without their vertex range (`glDrawElements`, before 0c39d1a) |
| `res-720.txt` / `res-640.txt` | Vita: draw at 720 × 408 / 640 × 368, scaled up by the display (5093620). Normally chosen in Settings > Graphics > Resolution (Full / Performance = 720 × 408, from the next start; saved as `resolution.txt` in the save folder, 185d425 / cfe3452); a switch file wins over the setting |
| `parts-cores.txt` | make the draw list's mesh parts on the helper cores (`TOMI_PARTS_CORES`; 9a3c970, off by default since 73de4ab: slower on the Vita, 4.3 against 2.2 ms on the beach) |
| `keep-loaded.txt` | keep every model and picture at a location change (before ef6b790; `TOMI_KEEP_LOADED`) |
| `loading-half.txt` | the loading screen ends after half a second of frames under 70 ms, not after three under 100 ms (`TOMI_LOADING_HALF`; before patch 0100) |
| `next-places-off.txt` | nothing is loaded for the places that may come next (`TOMI_NO_NEXT_PLACES`; before patch 0100) |
| `release-all.txt` | at a location change every model and picture that the new place does not show goes, whether there is room or not, after its own have come (`TOMI_RELEASE_ALL`; before patch 0100). Nothing is loaded for the next places then either |
| `small-files-off.txt` | the chapter's small files stay in the archives (`TOMI_NO_SMALL_FILES`; before patch 0099) |
| `file-pages-off.txt` | what was read from the archives is not kept as it is packed (`TOMI_NO_FILE_PAGES`; before patch 0099) |
| `fill-here.txt` | the drawing's thread puts every picture into the graphics memory itself (`TOMI_FILL_HERE`; before patch 0100) |
| `free-at-once.txt` | at a location change the old place's models and pictures go as soon as its scenes have closed, also those that the new place uses (`TOMI_FREE_AT_ONCE`; before patch 0050) |
| `keep-anims.txt` / `flush-anims.txt` | at a location change never free animations (before a57c2f2; `TOMI_KEEP_ANIMS`) / always free them, not only under 56 MB of C heap left (`TOMI_FLUSH_ANIMS`) |
| `flush-all.txt` | when the C heap gets short, all animations that nobody plays go at a location change, not only the ones used longest ago (`TOMI_FLUSH_ALL`; before patch 0072: the freezes of a 75-minute play) |
| `blocks-off.txt` | every small block of memory comes from the C library's heap again (`TOMI_NO_BLOCKS`; before patch 0078) |
| `no-shader-cache.txt` | the port's own shader cache: always compile (it is off anyway unless `shader-cache-own.txt`) |
| `shader-cache-own.txt` | Vita: use the port's own shader cache in `shader_cache/` (opt-in since d2525f6; it crashed the real Vita's start). vitaGL's own cache (`vgl_shader_cache/`) needs no switch |
| `shader_cache/storing.txt` | not a switch you make: left by a start that died while keeping a shader; the own cache stays off until it is deleted |
| `pvrtc-off.txt` | iPad PVRTC textures decoded on the CPU (Vita3K needs it) |
| `serial.txt` | old frame mode: one thread, drawing from the live world |
| `draw-anew.txt` | the drawing's list (agents, parts, light sets, order) and the scene's lights made anew for every frame (`TOMI_DRAW_ANEW`; before patches 0045 and 0049). The tests' switches that change single parts (`TOMI_SKIP_SET`, `skip-agents.txt`, `no-cull.txt` ...) do that too |
| `ambient-dimmer.txt` | an ambient light's "Light Dimmer" counts (`TOMI_AMBIENT_DIMMER`; before patch 0107: the figurehead in chapter 3's belly in the dark) |
| `lamp-no-end.txt` | a lamp's distances as they are given, and one with both the same has no end (`TOMI_LAMP_NO_END`; before patch 0107: bright dots along the sail in the manatee's mouth) |
| `no-default-lights.txt` | a part whose group has no light gets none, not those of the group "default" (`TOMI_NO_DEFAULT_LIGHTS`; before patch 0107) |
| `self-lit-lamps.txt` | parts that shine by themselves are lit like all others (`TOMI_SELF_LIT_LAMPS`; before patch 0107) |
| `no-negative-light.txt` | a lamp with a colour below 0 takes no light away (`TOMI_NO_NEGATIVE_LIGHT`; before patch 0113: the rock island of the prologue a little too red) |
| `no-bone-camera.txt` | cameras that hang on a bone, and what a walking camera looks at, stand at their owner's feet (`TOMI_NO_BONE_CAMERA`; before patch 0112: Guybrush's legs in De Singe's lab) |
| `mouse-hints.txt` | Vita: chapter 1's hints speak of the mouse and of W, A, S and D, as on the PC (`TOMI_NO_TOUCH_HINTS`; before patch 0114). On the PC `TOMI_TOUCH_HINTS=1` shows the Vita's |
| `forced-no-depth.txt` | "Render Force As Alpha" and a given constant alpha say nothing about depth (`TOMI_FORCED_NO_DEPTH`; before patch 0108) |
| `mode5-alpha.txt` | added light always times its picture's alpha (`TOMI_MODE5_ALPHA`; before patch 0108) |
| `layer-keeps-place.txt` | a thing whose layer changes keeps its place in the order of drawing (`TOMI_LAYER_KEEPS_PLACE`; before patch 0108) |
| `no-relief-factor.txt` | light maps on parts with relief at full strength (`TOMI_NO_RELIEF_FACTOR=1`; before 2026-12-25) |
| `blend-by-depth.txt` | see-through parts from the back to the front, not in the order their agents were made (`TOMI_BLEND_BY_DEPTH=1`; before 2026-12-26) |
| `send-all.txt` | every shader variant gets the frame's values for every scene, and light sets go over whole (`TOMI_SEND_ALL`; before patch 0047) |
| `relief-loaded.txt` | Vita: the bump maps are loaded, though its lighter shaders do not show them (`TOMI_RELIEF_LOADED`; before patch 0048) |
| `small-reads.txt` | the archives are read chunk by chunk (~40 KB a read), not up to 512 KB of neighbouring chunks at once (`TOMI_SMALL_READS`; before patch 0051) |
| `read-inline.txt` | a new place's files are read by the core that needs them first, not by a thread of its own beside the unpacking (`TOMI_READ_INLINE`; before patch 0055) |
| `serial-load.txt` | a new location's models and pictures one by one as they are drawn, not ahead on all cores (`TOMI_SERIAL_LOAD`; before 086314b, 2026-12-22) |
| `loose-uploads.txt` | Vita: pictures are handed to the graphics chip without waiting until it has finished drawing (before patch 0017; test only). It was not the cause of the broken pictures at the docks: see `chip-uploads.txt` |
| `chip-uploads.txt` | Vita: compressed (DXT) pictures copied by the graphics chip through vitaGL's buffer again, not put into their memory by the processor (chapter 7.4, lesson 3) |
| `dxt-mips-16.txt` | Vita: compressed pictures' smaller levels stop at 16 × 16 (`TOMI_DXT_MIPS_16`): the test of 2026-12-23. It hid the fault, because without the 8 bytes of a DXT1 picture's 4 × 4 level everything stays at multiples of 16; not needed any more |
| `snap-serial.txt` | one thread, drawing from the copy |
| `snap-check.txt` | compare the copy with the live world after every sync (slow) |
| `tandem.txt` | always run the next update beside the drawing, even after a structure change |
| `early-sync.txt` | wait for the GPU before all drawing (the old order) |
| `gpu-time.txt` | wait for the GPU after each frame and time it; for measuring only (fps drops) |
| `fine-timers.txt` | detailed timers in the draw list, texture-pick counts (costs ~2-3 fps) |
| `no-jobs.txt` | posing on the main thread only |
| `no-cull.txt` | no view culling |
| `skip-agents.txt` | don't draw agents whose name contains one of these words (commas or lines) |
| `cpu-skin.txt` | skin on the CPU |
| `pose-from-rest.txt` | an animation that counts partly is mixed over the rest pose, not from where the bone stands (`TOMI_POSE_FROM_REST`; before patch 0104: chapter 4's chest closes again) |
| `old-heights.txt` | the port's own order of chores, moods and idles, not the engine's (`TOMI_OLD_HEIGHTS`; before patch 0105) |
| `mood-per-line.txt` | a mood ends with the line that gave it (`TOMI_MOOD_PER_LINE`; before patch 0106) |
| `no-look-at-camera.txt` | nobody looks at the player, and chapter 4's monkey spits no fire (`TOMI_NO_LOOK_AT_CAMERA`; before patch 0106) |
| `gpu-bones.txt` | a number: GPU bone palette size (default 160) |
| `one-shader.txt` | one shader variant for everything |
| `gxm.txt` | Vita: GXM buffer sizes in KB, "param vertex fragment vdm" |
| `double-buffer.txt` | Vita: two screen buffers instead of three |
| `no-sync.txt` | Vita: no GPU wait before drawing (shows torn tiles; test only) |
| `no-text-boxes.txt` | no "Text Background": no fades to black, no white flashes, no dark behind the inventory and the menu (`TOMI_NO_TEXT_BOXES`; as before 2026-12-23) |
| `gpu-wait-sleep.txt` | Vita: that wait with `glFinish` again, sleeping until the chip's signal, not looking at the number it writes (chapter 8.7) |
| `msaa.txt` | Vita: 4× MSAA ("2" in the file: 2×); off by default |
| `one-palette.txt` | as `TOMI_ONE_PALETTE`: one 112-bone palette only, no 16-bone variant |

Retired (no longer read): `finish.txt`, `late-order.txt`, `late-sync.txt`, `upload-wait.txt`,
`old-cores.txt`.

## 12.2 Frame mode, threads, timing (environment)

| Variable | Effect |
|---|---|
| `TOMI_SERIAL`, `TOMI_SNAP_SERIAL`, `TOMI_SNAP_CHECK` | as `serial.txt` / `snap-serial.txt` / `snap-check.txt` |
| `TOMI_SNAP_ALL_AGENTS` | copy every agent in full (default: undrawn scenes' agents only get idles) |
| `TOMI_SNAP_SKIP_VALUES` | test: the copy skips values on purpose (the check must catch it) |
| `TOMI_EARLY_ORDER`, `TOMI_GPU_TIME`, `TOMI_FINE_TIMERS`, `TOMI_NO_JOBS` | as the switch files |
| `TOMI_JOBS_WAIT` | finish pose jobs where they start |
| `TOMI_MIDLIST_ALL` | mid-list, mix every pose so far |
| `TOMI_POSE_ORDER=made` | pose jobs in creation order, not biggest first |
| `TOMI_POSE_SPLIT=n` | split poses of layers × bones ≥ n (default 600; 0 = never) |
| `TOMI_NO_PRELOAD`, `TOMI_PRELOAD_MS=n` | no scene preload / preload budget per frame (10 ms) |
| `TOMI_PRELOAD_VISIBLE_ONLY=1` | scene read-ahead skips hidden agents and reflection maps (before 94adcb6) |
| `TOMI_NO_PRELOAD_HIDDEN=1` | hidden scenes (inventory, examine, title cards) not read ahead (before 6686323) |
| `TOMI_LATE_LOAD_LOG=1` | print each mesh / texture loaded after the read-ahead (at first draw) |
| `TOMI_PRELOAD_BETWEEN=1` | loading for a scene in the middle of the frame, just before it is drawn (before patch 0017) |
| `TOMI_PLAY_LOAD_SINGLE=1` (or `TOMI_LOAD_AHEAD_LOADING_ONLY=1`) | what appears in play is loaded one by one, on all cores only behind the loading screen (before 17ea518 / patch 0021) |
| `TOMI_NO_PRELOAD_CHORES=1` | what a playing chore will show is loaded in the frame that shows it (before patch 0021) |
| `TOMI_NO_NAMED_AHEAD=1` | as `named-ahead-off.txt` |
| `TOMI_READ_ANY_TURN=1` | the background reader takes turns with the game at the archives (before patch 0018) |
| `TOMI_OPEN_FLUSH_ALL=1` | opening a scene throws every remembered answer of every property set away with each of its agents (before patch 0042) |
| `TOMI_PARENTS_BY_NAME=1` | a property set's parents are looked for by name each time (before patch 0042) |
| `TOMI_NO_PEOPLE_AHEAD=1` | the moods of the people here and a talk's first words are read when they come (before patch 0040) |
| `TOMI_VIDEO_FREE=n` | test (PC): pretend n MB of graphics memory are free (under 24: nothing is loaded in the background) |
| `TOMI_READ_AHEAD_SLOW=n` | test: the background reader takes n ms longer for each chore, model and picture, so the game asks for much that is not read yet, as on the Vita |
| `TOMI_AGAIN_FLUSH_ALL=1`, `TOMI_SHAPE_ALL=1`, `TOMI_SNAP_REBUILD_ALL=1` | one new object: every set's answers thrown away / a key found looked up again when any set's keys changed / the drawing's copy makes all its lists again (before patch 0020) |
| `TOMI_SAVE_SYNC=1` | write saves on the frame, not on their own thread (before 2c986c8) |
| `TOMI_SAVE_WAITS=1` | (PC) whoever needs a saved file waits until the one being written is done (before patch 0074) |
| `TOMI_SAVE_LOOK=1` | (PC) the save folder is looked through each time somebody asks for a file or a list (before patch 0097) |
| `TOMI_SAVE_SLOW=n` | (tests) n ms more for each write: a slow memory card |
| `TOMI_SAVE_ANEW=1` | a save writes every property set anew in its frame (before patch 0044) |
| `TOMI_SAVE_CHECK=1` | debug: what a property set kept of its form in the file is compared with the set at each save ("save check: ... changed unseen") |
| `TOMI_SAVE_NO_BONES=1` | what hung on a bone hangs on the character's own place after loading (before patch 0030) |
| `TOMI_NO_IDOL_FIX=1` | an idol of the jungle does not answer after loading a game saved next to it (before patch 0031) |
| `TOMI_FLOOR_NOT_KEPT=1` | the floor a script gave a place (`SceneSetWalkBoxes`) is not in the saved game (before patch 0066: chapter 2's bait shop) |
| `TOMI_FLOOR_PIECES_STAY=1` | floor pieces switched off stay off in a new or loaded game (before patch 0067) |
| `TOMI_PICTURES_STAY=1` | what chores did to pictures stays when the place closes (before patch 0066: the ship's night pictures after chapter 2's finale) |
| `TOMI_LOADING_WAIT_SMOOTH=1` | the loading screen waits for smooth frames without the 4 s limit (before cfd1848) |
| `TOMI_LOADING_SECOND=1` | the loading screen ends after a whole second of smooth frames, not half a one (before patch 0053) |
| `TOMI_LOADING_NAMES_ONLY=1` | what is a location is told by its scene's name alone (before patch 0100: 16 s of the ring before the title menu after the credits) |
| `TOMI_ONE_CHUNK=1` | only the last piece unpacked from an archive is kept, not the last 32 (before patch 0099) |
| `TOMI_MESH_KEEP=1` | the models' points stay in the C heap after they were handed over (before patch 0100) |
| `TOMI_KEY_SEARCH=1` | the whole of the game's .exe is read and searched for the scripts' key (before patch 0098) |
| `TOMI_FLUSH_HERE=1` | old animations are taken apart where they are given up, not by the background thread (before patch 0101) |
| `TOMI_SCRIPTS_READ_AGAIN=1` | the scripts are read and decrypted at every change of place (before patch 0052) |
| `TOMI_LOADING_PLAIN=1` | Vita: the loading ring's pictures unpacked, read again for every loading screen (before patch 0050) |
| `TOMI_KEEP_CONTROLLERS=1` | keep finished controllers for ever (before 37cd362) |
| `TOMI_KEEP_LOADED=1`, `TOMI_KEEP_ANIMS=1`, `TOMI_FLUSH_ANIMS=1`, `TOMI_FLUSH_ALL=1` | as `keep-loaded.txt` / `keep-anims.txt` / `flush-anims.txt` / `flush-all.txt` |
| `TOMI_HEAP_FREE=n` | (PC, tests) as if n MB of the C heap were left, as on the Vita after a while |
| `TOMI_HEAP_SIM=n` | (PC, tests) as if the C heap were n MB large: what C++ holds is off it. 280 is about the Vita's 200 (pointers are twice as long) |
| `TOMI_VIDEO_SIM=93,57` | (PC, tests) the Vita's two kinds of graphics memory, main and video, in MB: the renderer's models and pictures are counted, what is given back is there again four pictures later, and "graphics memory: no room for n KB" is logged where the Vita would have none |
| `TOMI_FLUSH_WANTED=1` | what the new place still waits to have read may go with the oldest animations (before patch 0078) |
| `TOMI_KEYS_EXACT=1` | the animations' keys whole, not packed (before patch 0076): the same pictures as before to the last bit |
| `TOMI_NO_INTERFACE_AHEAD=1` | the interface's chores are read when they are first used, and go like all others (before patch 0075) |
| `TOMI_MADE_GO=1` | the small models that scripts make go at every change of place (before patch 0075) |
| `TOMI_SNAP_HIDDEN_BARE=1` | the drawing's copy knows nothing of hidden scenes' agents (before patch 0075) |
| `TOMI_SOUND_KEEP_FILES=1` | every sound's and voice line's file stays in memory (before patch 0072) |
| `TOMI_KEEP_STALE_SEQUENCES=1` | an open sequence of spoken lines whose chore no longer plays is kept (before 22663b2: CIRCLE could stop skipping lines) |
| `TOMI_PARTS_CORES=1` | as `parts-cores.txt`: the mesh parts made on the helper cores (off by default since 73de4ab) |
| `TOMI_VITAGL_LIB=<file>` | (CMake, Vita build) the vitaGL library to link; default `tmp/vitagl/libvitaGL.a` if it exists (the shader-cache build), else the SDK's |
| `TOMI_SOUND_MIX_LOCKED` | mix sound under the lock (old way) |
| `TOMI_SCRIPT_PROFILE` | profile scripts |
| `TOMI_SELECTABLE_FLAG` | `AgentSetSelectable` sets a flag of the port's own instead of `Game Selectable` (old) |
| `TOMI_KEEP_DEAD_OBJECTS` | a closed scene's agents stay in the scripts' handle table (old) |
| `TOMI_THREAD_BY_ADDRESS` | a script's handle to a thread is its address (old) |
| `TOMI_KEEP_OLD_CHORES` | chores and animations go on after a location change (old) |
| `TOMI_SLOW_MIPS` | DXT mipmaps by unpacking the whole picture (old) |
| `TOMI_READ_AHEAD_INLINE` | as `read-ahead-inline.txt` |
| `TOMI_THREAD_SAME_UPDATE=1` | a script thread made during the update is resumed in that same update, as before (then `examine.lua` found no scene yet and the recipe close-up did not open) |
| `TOMI_ITEMS_GROW=1` | the draw list grows as needed instead of having room for the biggest list so far at once (old) |
| `TOMI_INHERIT_CHECK` | compare the counted answer of `PropCache::inherited` with the search through every set |
| `TOMI_JOBS=1..3` | that many helper threads on the PC, as on the Vita |
| `TOMI_FIXED_FPS=30` | every frame counts 1/30 s; sound, clock and random numbers go by frames too: two runs play the same |
| `TOMI_MAX_FRAMES=n` | the program ends after n frames |
| `TOMI_WINDOW=640x480` | the window's size |
| `TOMI_FRAME_HASH=n` | every n-th frame's picture as a number in the log |
| `TOMI_SHOT_EVERY=n`, `TOMI_SHOT_DIR` | every n-th frame saved as a .ppm picture |
| `TOMI_STABLE_ORDER` | opaque parts sorted by name: two builds draw them in the same order |
| `script_run --play tests/port/player.lua` | the automatic player: chapter 1 from a new game to the credits (about 2 minutes on the PC). For chapter 2 give `--play tests/port/player_2.lua` after it, for chapter 3 `player_3.lua`, for chapters 4 and 5 `player_late.lua` and then `player_4.lua` or `player_5.lua` |
| `script_run ... --play tests/port/player_all.lua` | the by-ways: everything a player could do in one place, each from the same saved game (the file's head says how) |
| `tomi --chapters <chapter 1's folder>` | (PC) the choice of the chapter, as on the Vita: the others are looked for in the folders of the same name with the chapter's number behind it (`tomi_pc`, `tomi_pc2` ...) |
| `TOMI_SAVES=folder` | with `--chapters`: chapter 1's folder for saved games (else `saves`); the others' have their number behind the name |
| `TOMI_CHAPTER_KEYS=RLX` | with `--chapters`, for tests: the choice made by itself, one letter every 20 pictures: R, L = the next, the one before, X = play it, Q = leave |

## 12.3 Drawing

| Variable | Effect |
|---|---|
| `TOMI_DOF`, `TOMI_DOF_DEBUG`, `TOMI_DOF_UNSIZED` | depth of field on / debug colours / driver workaround |
| `TOMI_NO_OWN_AMBIENT=1` | a part's own `mAmbientColor` is ignored (before patch 0016: the dark band on the finale's horizon) |
| `TOMI_GLOW=0`, `TOMI_GLOW_SCALE=f` | glow off / glow strength (5) |
| `TOMI_GLOW_LITE=1` | the Vita's lite glow on the PC |
| `TOMI_LIKE_VITA=1` | the PC draws as the Vita does: its lighter shaders, only characters shine, half-size rain, the lite glow |
| `TOMI_GLOW_LAYERS=a,b` | how many metres before the glowing parts the glow's net stands, one or more (0.12) |
| `TOMI_ALONE_BRIGHT=1`, `TOMI_SCREEN_LIGHT_FULL=1` | a solid part that no light goes for keeps its full light / pictures on the screen take light over 1 (before patch 0107) |
| `TOMI_UNLIT_LIST=1` | debug: each part drawn without the scene's lights, or with those of the group "default" |
| `TOMI_LIGHTS_PER_FRAME=1` | light sets made anew every frame (before 0c39d1a) |
| `TOMI_LIGHT_PICK_STRENGTH=1` | point lights ranked by strength at the object's centre, the iPad's way (before 1792f18) |
| `TOMI_LIGHT_ORIGIN=1` | a part's lights by the agent's place, the far distance and the group (before a096fe3 and 3baf3f6) |
| `TOMI_LIGHT_REACH_OLD=1` | a light with equal near and far distances has no reach (before d0db3c9) |
| `TOMI_RENDER_CULL_OLD=1` | "Render Cull" off is not looked at (before 031d52a: Morgan missing in chapter 3's opening) |
| `TOMI_RELIEF_LM_ONLY=1` | relief (bump maps) on parts with a light map only (before 2026-12-25: Roe Island's iron barrels were smooth) |
| `TOMI_LIST_BLENDED=1` | debug: the see-through parts of every picture in the order they are drawn |
| `TOMI_KEY_ROT_OLD=1` | rotations between two keys number by number (before 601e6f3: the camera at the bottom of the sea) |
| `TOMI_NO_BONE_PICK=1` | clicks do not find what hangs on a bone (before 3ff9190) |
| `TOMI_NO_BONE_TRIGGERS=1` | triggers do not find what hangs on a bone: chapter 4's steps on the club's rug are not counted |
| `TOMI_NO_NOTHING_DETACH=1` | an animation that attaches someone to "nothing" leaves them attached: in chapter 5 nothing can be used after the ferry |
| `no-3d-alpha.txt`, `TOMI_NO_3D_ALPHA=1` | see-through models without their depth first, and forced ones not among the see-through parts (before 2026-12-26): in chapter 5 the ghosts' mouths show through their backs, the rips are empty |
| `no-screen-uv.txt`, `TOMI_NO_SCREEN_UV=1` | pictures that lie on the screen (Stan's coat, the rips) are put on the model instead |
| `TOMI_WRAP_ALL=1`, `TOMI_SAMPLER_LOG=1` | every texture repeats, ignoring its own clamp (before c8f009d) / print each texture's sampler state |
| `TOMI_NO_RIGID_SETS=1` | meshes with triangle sets on different bones drawn unposed (before d60984c) |
| `TOMI_CRLF_ONE_BREAK=1` | CR LF in a text is one line break (before bd8510e) |
| `TOMI_TEXT_ALL_LAST=1` | every text of a scene drawn after its parts, "Text Render Layer" ignored (before patch 0032: the story text over the Save and Load buttons) |
| `TOMI_LANG_NAMES=1` | the title screen's language plank shows the language's name, not flags |
| `TOMI_SHADER_LITE` | the Vita's lighter shader on the PC |
| `TOMI_ONE_SHADER`, `TOMI_GPU_BONES=n`, `TOMI_CPU_SKIN` | as the switch files |
| `TOMI_NO_CULL`, `TOMI_CULL=off\|cw\|ccw`, `TOMI_CULL_SPHERE`, `TOMI_CULL_LOG=name` | view culling off / back-face winding / sphere-only culling / log |
| `TOMI_VIGNETTE_OLD_CULL` | the vignette's old culling |
| `TOMI_LIGHTS=0`, `TOMI_LIGHT_IPAD`, `TOMI_LIGHT_LINEAR` | scene lights off / the iPad's rule / gamma experiment |
| `TOMI_LIGHT_SUM_AMBIENT`, `TOMI_NO_LIGHT_CLAMP`, `TOMI_DIR_FLIP` | old lighting rules |
| `TOMI_LIGHT_TRACE`, `TOMI_LIGHT_LIST`, `TOMI_SKIP_LIGHTS=a,b` | light logs / leave lights out |
| `TOMI_LIGHT_KEYS_EVERY_FRAME`, `TOMI_LIGHT_BASE_EVERY_CALL` | recompute as before |
| `TOMI_NO_BUMP_LM`, `TOMI_BUMP_K=f`, `TOMI_SKIP_LM=name`, `TOMI_UNLIT_ADDITIVE` | lighting experiments |
| `TOMI_MODE5_ONE`, `TOMI_ALPHA_BYTE` | blend mode 5 never times the alpha / vertex alpha as a byte (tests) |
| `TOMI_ANISO=n`, `TOMI_NO_GEN_MIPS` | anisotropy (4; 1 off) / don't build mip levels |
| `TOMI_LAYER_STRICT`, `TOMI_DEPTH_LIST` | sort by layer first (old) / list layered parts |
| `TOMI_SKIP_AGENTS=a,b`, `TOMI_SKIP_SET=agent:n` | don't draw agents / one part |
| `TOMI_CAMFACE=0\|old` | camera-facing off / the camera's rotation alone, without the half turn (before c1354e1) |
| `TOMI_VIG_CULLFLIP=1`, `TOMI_VIG_UFLIP=1`, `TOMI_VIG_SKIP=mm` | the vignette's old stand-ins for the half turn (other cull winding, mirrored u) / its old choice of skipped panel |
| `TOMI_NO_SPEC=1` | no specular highlights (before 68fb480) |
| `TOMI_NO_ENV=1` | no reflection maps (before 6f84805) |
| `TOMI_NO_VND=1` | lightmapped parts without "Dynamic on LightMap" lights lit as before 6a622d5 |
| `TOMI_DIM_WITH_GLOW=1` | the hotspot dim's mask also takes glowing parts (before 3888c64) |
| `TOMI_NO_TEX_VISIBLE=1` | animations' texture visibility (kind 0x17) ignored (before 7aeff50) |
| `TOMI_PLAIN_CUTOUT_OFF` | as `plain-cutout-off.txt` |
| `TOMI_TEX_OOM_ABORT=1` | a picture that finds no memory ends the game, as before 3381f22 (now it is skipped, logged "texture X: out of memory - not drawn") |
| `TOMI_TEX_PICK_LOG=agent`, `TOMI_CURSOR_LOG` | debug: a part's texture choice / `CursorSet` and `CursorHide` calls |
| `TOMI_CURSOR_ALWAYS=1` | the held item is drawn also while the scripts hide the pointer (before patch 0061) |
| `TOMI_PART_MATRICES`, `TOMI_MATRIX_EVERY_DRAW`, `TOMI_PALETTE_EVERY_DRAW`, `TOMI_TEXXF_EVERY_DRAW`, `TOMI_TEX_SLOW_EVERY_DRAW`, `TOMI_TEX_AT_COLLECT`, `TOMI_NO_PLACED_MEMO`, `TOMI_NO_LATE_ATTACHED`, `TOMI_NO_PARENT_QUEUE`, `TOMI_CTL_EVERY_FRAME`, `TOMI_TEXT_AGENTS_EVERY_FRAME` | each turns one speed-up off (old way) |
| `TOMI_TEX_BY_NAME`, `TOMI_TEX_LOG`, `TOMI_TEX_WHO=name` | texture animation by name only (old) / logs |
| `TOMI_PICK_PER_PART=1` | a part's texture choice and the agent's override fingerprint worked out for every part, not once per agent (old; it also turns the kept draw list off) |
| `TOMI_LIST_DRAWN` | list drawn meshes and why others weren't |
| `TOMI_CAM_LOG`, `TOMI_ITEM_LOG=name`, `TOMI_BONE_LOG=agent:bone,...`, `TOMI_MESH_LOG`, `TOMI_DDS_LOG`, `TOMI_UNTEXTURED` | debug logs |
| `TOMI_STICK=from:to:x:y[;...]` | render_shot: push the left stick as the Vita does, over a frame range |
| `TOMI_HIDDEN_WINDOW=1` | window off screen (automated runs) |
| `TOMI_SKIN_IN_ALL` (switch file `skin-in-all.txt`) | the bone palette in every shader variant again (before d79652e) |
| `TOMI_ONE_PALETTE` | one 112-bone palette only, no 16-bone variant |
| `TOMI_TEX_WHO=texture TOMI_TEX_WHO_T=1` | print each keyed texture value with its chore time |
| `TOMI_TEX_FORCE_V=part:v` | force a part's texture v offset (debug) |
| `TOMI_LOD_BIAS=b` | mip LOD bias on the port's textures (PC debug) |
| `TOMI_FORCE_WORLDROT=agent:x,y,z` | force an agent's world rotation (debug) |

## 12.4 Animation, chores, cameras

| Variable | Effect |
|---|---|
| `TOMI_LAYERS=agent` | print that agent's layers and pose |
| `TOMI_DROP_GROUP=n`, `TOMI_DROP_LAYER=text` | leave layers out |
| `TOMI_MIX_FLAT=1` | all resources of all controllers in one row (before patch 0105) |
| `TOMI_BONES_NEED_SKIN=1` | things without a skin have no bones that move (before patch 0104) |
| `TOMI_POSE_STEPS=n` | each picture stands for n of the original's (default: by the time that has gone, 1 to 8) |
| `TOMI_MIX_OLD`, `TOMI_MIX_BY_GROUP`, `TOMI_POSE_ROUNDTRIP`, `TOMI_TIME_BY_CLIP` | older mixing rules |
| `TOMI_IDLE_BASE=n` | another rank for walk idles (default -30000); since patch 0105 only together with `TOMI_OLD_HEIGHTS=1` or `TOMI_MIX_FLAT=1` |
| `TOMI_IDLE_GAME_CLOCK`, `TOMI_IDLE_PROPS_ONLY`, `TOMI_IDLE_NO_HIDE_STOP`, `TOMI_IDLE_SPEED_ONE`, `TOMI_IDLE_START_ZERO`, `TOMI_NO_IDLE_PROPS`, `TOMI_IDLE_LOG=agent` | idle variants / log |
| `TOMI_NESTED_WINDOWS`, `TOMI_NO_NESTED_PROPS`, `TOMI_BLOCKING_FULL`, `TOMI_NODE_OVER`, `TOMI_PROPS_FROM_FIRST_KEY` | older chore rules |
| `TOMI_NO_ANIM_VISIBLE=1` | animations' "Runtime: Visible" and "Field of View" tracks ignored (old) |
| `TOMI_SCENEHIDE_SCENE_ONLY=1`, `TOMI_SCENE_HIDE_LOG=1` | SceneHide hides only the scene (old) / log scene hides |
| `TOMI_SCRIPTS_WIN=1` | a script's placement wins over a chore's (before 7fa634d) |
| `TOMI_NO_NESTED_BLOCKING=1` | nested chores don't place agents (before b4a0dd1) |
| `TOMI_WALK_TURN_AT_ONCE=1` | walkers face each new leg at once (old way) |
| `TOMI_WALKCLOCK_LOG=agent` | print the walk cycle's clock (and the forward value and clip) |
| `TOMI_BARE_FORWARD_PRIO0=1` | a bare forward (walk / run) animation at priority 0, under the idle (before 7b8aa69); since patch 0105 only together with `TOMI_OLD_HEIGHTS=1` |
| `TOMI_BLOCKING_FLAG1=1`, `TOMI_BLOCKING_FLAG1_LOG=1` | use blocking tracks with flag bit 0 (before 6d934be) / list the skipped ones |
| `TOMI_NESTED_LINES_OFF=1` | nested chores' spoken lines not played (before 35673e7) |
| `TOMI_BOOL_LOG=1` | list the yes/no tracks as animations load |
| `TOMI_KEY_NO_HINT=1` | animation keys found by halving only, no remembered key pair |
| `TOMI_KEY_SCAN=1` | animation keys searched from the first key, not by halving (before r61) |
| `TOMI_TRACK_BY_NAME=1` | each bone's track looked up by name, not once per clip (before r61) |
| `TOMI_NO_CONTRIB_EARLY=1` | an animation counts only inside its block, also when its contribution key starts earlier (LeChuck turning to the camera before he puts the monkey on the railing) |
| `TOMI_NO_IDLE_NODE=1` | an idle animation's constant node value does not place the agent (before: Winslow at the wheel in the finale stood a quarter turn away) |
| `TOMI_NESTED_LOG`, `TOMI_NODE_LOG`, `TOMI_NODE_WEIGHTS=agent`, `TOMI_NODE_ALL`, `TOMI_CHORE_LOG`, `TOMI_RES_DUMP=agent` | chore logs |
| `TOMI_NAVCAM_EASE_TIME=1`, `TOMI_NAVCAM_SEVEN_MOVES=1`, `TOMI_NAVCAM_OWN_FOV=1`, `TOMI_NAVCAM_NO_BONE=1`, `TOMI_NAVCAM_FINE_ANY=1` | following cameras as before patch 0103: the time on the track is eased, not the place / mode 7 moves / the width of the view in the track not used / a bone as target not known / the finer search also when the target is out of sight |
| `TOMI_NAVCAM_OWN_FRUSTUM`, `TOMI_NAVCAM_WORLD_OFFSET`, `TOMI_NAVCAM_NO_NODE`, `TOMI_NAVCAM_LOG` | older nav-cam rules / log |
| `TOMI_NAVCAM_NO_PROCEDURAL=1` | nav cameras without an animation (modes 2 and 8) stand still, as before 54b529a (the dock's follow camera after the talk with Winslow) |
| `TOMI_NAVCAM_DAMPEN0_HOLDS=1` | a nav camera with a dampen of 0 stays frozen instead of moving at once (before 54b529a) |
| `TOMI_NAVCAM_TT=<camera>` | debug: log a track camera's track-time search |
| `TOMI_NO_LOOKAT`, `TOMI_LOOKAT_FROM_HEAD`, `TOMI_LOOKAT_ANIMFRAME`, `TOMI_LOOKAT_LOG` | look-at off / older rules / log (also each look-at's mix priority) |
| `TOMI_LOOKAT_HOLD=all\|none` | which pose look-ats hold after their block: every one / none (default: only the target-less "look-ats off", 3a517b3) |
| `TOMI_LOOKAT_OFF_IGNORED=1` | target-less look-ats do nothing (before 3a517b3) |
| `TOMI_NESTED_LAST=1` | nested chores' values written in turn, the last wins (before c8f009d) |
| `TOMI_MIX_LINEAR=1`, `TOMI_MIX_LOG=1` | a nested chore's contribution counted once, not squared (before 0020be2) / list what is layered |
| `TOMI_HOLD_LAST_ONLY=1`, `TOMI_HOLD_FULL=1` | finished poses: only the last-ended one holds (before 743d67a) / held at weight 1 |
| `TOMI_HOLD_AT_END=1` | a held pose uses the clip's closing key, not the last key before the end (before 3ddde73) |
| `TOMI_HOLD_SHARED=1`, `TOMI_HOLD_WEIGHT_AT_END=1` | one held list for all nesting levels / held weight fixed at the block's end (both before 845b480) |
| `TOMI_HOLD_LOG=1` | list held poses (agent, time, nesting depth) |
| `TOMI_NO_ATTACHED_NODE=1`, `TOMI_NO_NODE_HOLD=1` | an attached agent no blocking places doesn't take the chore's node value / doesn't keep it after the chore (before ec4a03c) |
| `TOMI_INNER_FOR_ALL=1` | what an inner chore does counts for everybody it names (before patch 0070: Guybrush in the air at Spinner Cay's raft) |
| `TOMI_NESTED_PLACE_FIRST=1` | of several inner chores that place the same agent the first one counts (before patch 0070: chapter 2's ship stood still) |
| `TOMI_MIX_LINEAR=1` | an inner chore's share of placing an agent counted once, not squared (the sway twice as large as the original's) |
| `TOMI_NODE_CONST_OLD=1` | an animation's single place for the whole agent counts in three special cases only (before patch 0060: 20 camera shots of chapter 1, the loss of the hand in chapter 2) |
| `TOMI_PLACE_LOG=1`, `TOMI_IDLE_CHANGES=1` | debug: who is placed by an animation, by which and where / who gets another idle, and when |
| `TOMI_SCENE_START_VISIBLE=1` | a scene agent's start visibility doesn't hide its scene (before 0426624) |
| `TOMI_TRIGGERS_AT_OPEN=1` | triggers tested in a scene's first frames too (before a308943) |
| `TOMI_CAMERA_KEEP_KEYED=1`, `TOMI_FOV_LOG=1` | a camera keeps a keyed field of view after its chore (before a308943) / name the chore that keys a camera's field of view |
| `TOMI_LOST_CAMERA_CUTS=1` | a chore's camera cuts for a scene that is not open are dropped (before patch 0088: Winslow at the wheel, LeChuck's entrance in chapter 2). Now they go to the scene their camera stands in |
| `TOMI_NAME_SLIPS=1`, `TOMI_NO_BORROW=1` | the merfolk's tool stays closed at the open idols / Morgan's sword has no reflection at the end of chapter 1 (before patch 0093, and as the original's files are) |
| `TOMI_WALK_AREA_RADIUS=1`, `TOMI_WALK_AREA_LOG=1` | `WalkBoxesDisableAreaAroundAgent` as the old 0.5 m stand-in (before 80a7a3d) / log the closed triangles |
| `TOMI_POS_TRACE=agent`, `TOMI_HIDE_TRACE=agent`, `TOMI_NO_VIS_SYNC` | placement / hiding traces |
| `TOMI_NO_LOOP_HOLD=1` | in a looping chore, a pose not yet begun in this loop doesn't hold the loop before's end (before bd2ea7b: the T-pose every ~53 s) |
| `TOMI_NO_FIRST_FRAME_HOLD=1` | an agent no animation of a chore has reached yet plays its idles, not its next animation's first frame (before 1831d60: Marshall's legs on the beach) |
| `TOMI_NESTED_DEFAULT_OWNER=1` | a nested chore's "default" means the outer chore's owner (before 00c4f18: the beach's paper didn't fly) |
| `TOMI_NO_USER_IDLES=1` | "Style Idle" = "User Idle N" not known (before patch 0022: Nipperkin sat down at every choice) |
| `TOMI_DEFAULT_LOST=1` | a chore's bone animations for "default" move nobody (before patch 0022: no moods for the pirates) |
| `TOMI_BY_BLOCKS=1` | animations count inside their blocks only, with the rules for held poses (before patch 0023). `TOMI_HOLD_*`, `TOMI_NO_LOOP_HOLD` and `TOMI_NO_FIRST_FRAME_HOLD` work only with it |
| `TOMI_END_WRAPS=1` | a clip at its very end shows its first frame (before patch 0023) |
| `TOMI_NEST_SUM=1`, `TOMI_NEST_LINEAR=1` | a chore inside a chore: its priorities added up / its contribution counted once (both before patch 0023). The first one since patch 0105 only together with `TOMI_OLD_HEIGHTS=1` or `TOMI_MIX_FLAT=1` |
| `TOMI_NESTED_ONCE=1` | keyed values of inner chores: each chore once and one level deep (before patch 0024) |
| `TOMI_KEYS_HELD=1` | keyed colours and vectors held until the next key, keyed models left out (before patch 0024) |
| `TOMI_NO_ANIM_SCALE=1` | animations don't change sizes (before patch 0024) |
| `TOMI_LOOKATS_OWN_ONLY=1` | look-ats of a chore itself only, none of inner chores and idles (before patch 0025) |
| `TOMI_POSE_NOT_KEPT=1`, `TOMI_HELD_LOG=1` | bones no animation moves any more go back to rest (before patch 0080: the idols' wheels) / log what is held and who is drawn with it |
| `TOMI_LOOKAT_NEEDS_ANIM=1` | look-ats of something without any animation are not drawn (before patch 0081: the weather vane on the idols) |
| `TOMI_LOOKAT_ALWAYS_ON_TOP=1` | "Use Private Node" = false ignored (before patch 0081: the weather vane in the hand) |
| `TOMI_OWN_VOICE_ONLY=1` | a line never uses the recording or the mouth of another line that its text names (before patch 0085: four silent lines in chapter 4's courtroom) |
| `TOMI_MORGAN_SILENT=1` | Morgan does not shout in chapter 3's finale, as in the original's data (before patch 0086) |
| `TOMI_MANATEES_SILENT=1` | 67 lines of the talks with the manatees (chapter 3) are silent in English and German (before patch 0090). Now they take the recordings the French text names |
| `TOMI_WALK_SPEED_SINGLE=1` | Guybrush walks and runs at 1.2 m/s on Flotsam (before patch 0026) |
| `TOMI_WALK_CHORE_1S=1` | a walk that is a chore goes round after its first clip's length, its keyed values left out (before patch 0026) |
| `TOMI_NO_SIDE_IDLES=1`, `TOMI_WALK_FACE_CUT=1` | only the first of the three idles / the second one cut off at once when a walk starts (patch 0026) |
| `TOMI_NO_FORCE_START=1` | "Idle Force Start" ignored (before patch 0026) |
| `TOMI_NO_SCRIPT_PRIORITY=1` | the priority a script gives counts for keyed values only (before patch 0027: De Singe's table half tilted) |
| `TOMI_NO_BONE_PLACES=1` | `AgentGetWorldPos` of something on a bone gives the character's feet (before patch 0027), and so do the walk targets and directions the scripts ask for (before patch 0112) |
| `TOMI_FOOTSTEPS_EVERY_FRAME=1` | the walk clock looks everything up for agents standing still too (before patch 0028) |
| `TOMI_POSE_CHECK=1`, `TOMI_POSE_CHECK_MIN=m` | log every jump of a character between two drawn frames, from 0.08 m (or m) on: `jump frame ...` with the layers before and after |
| `TOMI_READ_LOG=1` | log each clip and chore the game reads itself, not the background thread |
| `TOMI_WALK_ONLY_FOOTSTEPS=1`, `TOMI_WALK_STARTS=1` | the walk animator only for agents with footstep sounds (before bd2ea7b: Nipperkin slid) / log who starts and stops walking |
| `TOMI_LIPSYNC_LOG`, `TOMI_PATH_LOG`, `TOMI_FOOTSTEPS_LOG` | logs |
| `TOMI_NEAREST_LOG=1` | debug: path finding's nearest point on the walk boxes |
| `TOMI_REASSERT_LOG=1` | debug: log each agent a script moved in a frame whose chore placement (blocking) is put back over the script's value |

## 12.5 Properties, scripts, data, sound

| Variable | Effect |
|---|---|
| `TOMI_NO_PROP_MEMO`, `TOMI_PROP_MEMO_CHECK` | property lookup memo off / checked on every use |
| `TOMI_KEY_FLUSH_ALL`, `TOMI_LOAD_FLUSH_ALL`, `TOMI_STRUCT_LOG` | old full flushes / log structure changes (since 040cb00 also marks each frame's end) |
| `TOMI_MADE_FLUSH_ALL=1` | a new agent's property set throws away every remembered answer, as before 040cb00 |
| `TOMI_TRIGGERS_EVERY_FRAME`, `TOMI_STYLE_EVERY_FRAME`, `TOMI_FOOTSTEPS_EVERY_FRAME` | per-frame lookups (old) |
| `TOMI_CTL_SEARCH=1` | controllers found by searching the list (old) |
| `TOMI_NO_PORT_MENU=1` | the game's settings menu without the port's Frame Rate row |
| `TOMI_NO_MAP_LABELS=1` | the hotspot key (F4, the Vita's L) does nothing on any chapter's map, as before 2026-12-24 (without the switch: the names of the places one can go to, in chapters 1, 2, 4 and 5; in Lua `PortMapLabels = false` too) |
| `TOMI_RES_ROW=1` | show the Settings > Graphics "Resolution" row on the PC too, with the choice kept in memory only (cfe3452; normally the Vita only) |
| `TOMI_AUTORUN=path` | an autorun file elsewhere than the data folder |
| `TOMI_DATA=folder` | (PC) the data folder, if none is given on the command line |
| `TOMI_API_LOG=file` | log every script-API call in the oracle's format |
| `TOMI_NO_API_EXTRA=1` | the 12 functions of `api_extra.cpp` back to stubs (before e818ed1) |
| `TOMI_NO_API_LATER=1` | the 5 functions only chapters 2 to 5 call (`api_later.cpp`, 4ee9a3b) left as stubs answering nil |
| `TOMI_CALLBACK_KEY_SYMBOL=1` | property callbacks get the key as a Symbol object, not its name (before 6809475) |
| `TOMI_IMAP_LOG=1` | list every input map's events as they are read |
| `TOMI_STORE=1` | keep the iPad store front-end script |
| `TOMI_WII_PC_LAYOUTS` | read Wii archives with PC layouts (test) |
| `TOMI_VOICE_WHOLE` | decode voice lines whole (old) |
| `TOMI_SOUND_LOG`, `TOMI_NO_SOUND=1` | sound log / no audio device |
| `TOMI_MUSIC_ONCE=1` | music and ambience play their file once instead of looping (before: the deck's free play had no music after the opening) |
| `TOMI_FADETO_OLD=1` | `ControllerFadeTo`'s time and level read the other way round, as before (the music paused at the opening's start never came back) |
| `TOMI_SOUNDPLAY_FULL=1` | `SoundPlay`'s volume and fade-in ignored: every sound starts at full volume at once (before the 2026-12-23 sound fix: the jungle's far doors as loud as near ones) |
| `TOMI_SOUND_DRIFT_STRICT=1` | a looping sound's drift measured straight, not around its loop, and 0.65 s for all (before f48fc76) |
| `TOMI_NO_CONTROLLER_FLAGS=1` | `ControllerDisableTimeSync` and `ControllerDrift` do nothing (before the 2026-12-23 sound fix): sounds with time sync off are moved back to the game's clock again, and nothing drifts on |
| `TOMI_KEEP_OLD_SOUNDS=1` | the sounds the scripts started go on after a location change, drift or not (before the 2026-12-23 sound fix: the jungle's monkeys piled up). Both this and `TOMI_NO_CONTROLLER_FLAGS=1` for the whole old way |
| `TOMI_INNER_SOUNDS_OFF=1`, `TOMI_IDLE_SOUNDS_OFF=1` | the sounds of chores inside others / of agents' idles are not played (before patch 0071) |
| `TOMI_SOUND_LOOP_OLD=1` | every sound over 0.5 s goes round until the game takes it away (before patch 0071: heard twice) |
| `TOMI_SOUND_ALL_COPIES=1` | every copy of a sound is heard, not only the one begun last (before patch 0092: Spinner Cay's waterfalls three times as loud) |
| `TOMI_CHORE_SOUND_MARKS=1` | a script's marks voice / ambience / music on a chore count for its sounds (before patch 0092: the muttering in the throne room too loud) |
| `TOMI_MONO_FULL=1`, `TOMI_SOUND_SOFT_START=1` | a sound of one channel at full strength on both sides / every sound faded in (before patch 0071) |
| `TOMI_SOUND_UNPACK_SILENT=1`, `TOMI_SOUND_NO_KEEP=1` | sounds that cannot be heard are unpacked too / short sounds are unpacked every time they play (before patch 0019) |
| `TOMI_SOUND_READ_INLINE=1`, `TOMI_HEAD_WHOLE=1` | music files are read in the frame that asks for them / a sound's length from the whole file (before patches 0019, 0018) |
| `TOMI_SOUND_TICKS=1` | the mixer's 0 before each refill: a tick 0.09 s into every sound (before patch 0019) |

## 12.6 Tools only

| Variable | Used by | Effect |
|---|---|---|
| `TOMI_SCAN_SAVE=dir`, `TOMI_SCAN_CAMPOS`, `TOMI_SCAN_FROM=frame` | render_shot | save scan pictures / add camera position / draw only from that frame |
| `TOMI_WHERE=agent,...`, `TOMI_FACING`, `TOMI_FACING_PROBE` | render_shot | positions, facing |
| `TOMI_SLOW_FRAMES=ms` | render_shot (`--bench` / `--scan`) | print updates and drawings over that many ms (default 30) |
| `TOMI_TEX_DXT`, `TOMI_TEX_LEVELS` | render_shot `--texture` | Vita's DXT levels / mean colour per mip |
| `TOMI_DUMP_ALL` | meta_check | whole lists |
| `TOMI_CHECK_EVERY=n` | later_loads_check | only every n-th saved game (for a slow checker) |
| `TOMI_ALL_VERTS`, `TOMI_ALPHA_LIST` | mesh_compare | |
| `TOMI_ORACLE_AUTO`, `TOMI_ORACLE_SHOTDIR`, `TOMI_ORACLE_TIME` | the proxy DLL | script, screenshot folder, fixed clock |
| `TOMI_ROOT=<repository folder>` | Python tools | run from a worktree |
| `TOMI_GHIDRA_PROJECT` | Ghidra scripts | use a copy of the project |

---

Next: [13. Glossary](Glossary)
