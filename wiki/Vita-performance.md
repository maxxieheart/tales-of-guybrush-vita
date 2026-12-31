# 8. Making it fast on the Vita

[Home](Home) · previous: [Porting to the PS Vita](Porting-to-the-PS-Vita) · next: [Testing on the Vita](Testing-on-the-Vita)

The story of the opening cut-scene going from **6 fps to about 52 fps** on the real Vita, what each
step did, what didn't work and why, and how to measure without fooling yourself. The goal was first
30 fps, then 60. Since Flotsam also: the beach's graphics-chip cost (8.8), memory (8.9) and loading (8.10). From
2026-12-21 to 2026-12-24 most of the work went into **freezes**: single long frames, slow seconds after
arriving somewhere, and long loading screens (8.7); where everything stands is in 8.11.

---

## 8.1 How to read a frame

The game logs once a second:

```
fps N, update X ms, draw Y ms (game time T s)
per frame (ms): chores ..., idles ..., draw scenes ..., draw items ..., skinning ..., present ...
```

Words used below:

- **update**: the game logic (scripts, chores, idles, triggers, sound control). Since r44 it runs on
  its own thread beside the drawing.
- **draw scenes**: everything the main thread does to draw. It splits into **draw items** (building
  the list: placing objects, posing, skinning setup, parts) and **draw calls** (**collect**: textures,
  states, lights; **submit**: handing it to the GPU).
- **pose jobs**: the main thread waiting for the helper threads' poses.
- **GPU sync / present**: waiting for the graphics chip.
- **fine timers** (`fine-timers.txt`): splits the big timers into parts. Costs ~2-3 fps itself.

The key insight, measured at r17 with `gpu-time.txt`: **the GPU needed only ~14 ms a frame while the
CPU needed ~45 ms**. The game was CPU-bound. So: savings on the drawing side count in full; update
savings count only while the update is longer than the GPU's work. (An earlier conclusion that "only
less GPU work helps" was wrong, misread from the GPU-sync numbers.)

## 8.2 Measuring correctly

- **Use the real Vita.** Vita3K varies up to 2× between runs.
- **Fixed game-time windows**: 70-100 s (the steady deck/Elaine part) and 55-110 s (with the heavy
  Caribbean and ship shots). `LOG=<tag>/log.txt sh tmp/vita/fpsavg.sh`.
- **Better: align to the loading screen's end** (t0) and report t0+15..45 s and t0+0..55 s:
  `tmp/vita/fpsalign.sh`. New Game is tapped at a fixed wall-clock time, so if loading is faster or
  slower the opening starts at a different game time (26 s in r57, 38 s in r57o) and fixed windows
  compare different scenes.
- **Compare timer runs only with timer runs** (`rNNf`) and plain with plain (r48 46.6 vs r48f 44.2).
- **Run-to-run noise is about 1-2 fps**, and whole days differ (r57's day ran ~2 fps under r56's).
  Repeat or compare with a same-day baseline.
- **Count events, don't infer them**: frames over 100 ms / 200 ms after the loading screen, sound
  drift jumps, updates started late.
- **A single long frame**: re-run once before chasing it; several did not repeat.
- **Check for leftover switch files** before a run (two runs were accidentally timer runs).
- **Count what each path does before optimising it.** `render_shot` without `--bench` draws one frame
  only, which once gave a completely wrong count.
- `python tmp/vita/prof.py <log> a b`: mean of each profile entry over game time a..b.
- **Play logs.** Besides the numbered runs, the Vita's log of a whole play was kept after each install
  and named in order (play5, play6, play7 ...). The rows of 8.7 name the log and the game time (in
  seconds) where a freeze was seen. Since cd79cf4 every frame over 70 ms writes a line "long frame N
  ms (sync to sync), timed (ms): ..." with its own timers; time missing from the list was spent
  outside the timed parts.
- **Count instructions on the PC when the Vita is not at hand.** Many of the 2026-12-23/24 fixes were
  measured as ARM-like instruction counts of the same frames on the PC (a million instructions of
  parsing ≈ 7-9 ms on the Vita; 1 ms of PC time ≈ 20 ms on the Vita). Say so when a number is not
  from the console.
- **Check that nothing else changed.** For speed changes that must not change the picture: the ten
  "gate" frames rendered by both builds side by side within one clock window (the scripts seed their
  random numbers from the clock, which moves every 128 s) must be byte-identical; the automatic player
  must still win the chapter with 0 script errors; and since 2026-12-23 a small library between the
  program and OpenGL makes one number of everything each draw call would draw with, which must be the
  same for every frame of the chapter (8.8).

## 8.3 The early climb (before numbered runs, and r11-r22)

| Step | Result |
|---|---|
| First run, iPad data (2026-12-12) | menu 40-58 fps; **opening 6 fps** (draw ~140 ms, update ~25) |
| Bone rounding fix (`int(floor(x + 0.5))`) | correct characters; 20-21 fps |
| Posing on helper threads (`jobs.c` from an earlier port) | 21-23 fps; anim mix 7.2 → 1.0 ms on main |
| View culling (sphere per mesh, ×1.5 for skinned) | 23-28 fps; draws per frame 210 → 66-132 |
| **Switched to PC data** | 14-15 fps (~280-300 draws a frame, bigger textures) |
| `glFinish` sync (against "stale tiles") | 10-13 fps |
| Shader variants **without `discard`** | **11.0 → 20.4 fps**, GPU wait 39 → 0.5 ms |
| Per-agent key cache, light index per group | 21.3 fps |
| r15 chore playback rewrite | chores 11.0 → 7.3 ms |
| r16 camera tracks cheaper | nav cams 2.6 → 0.8 ms |
| r17 eyes culled, scene preload spread over frames | 22.6 fps; 1.4 s stall at the deck's first sight gone |
| r18 draw cuts | **26.0 fps** |
| r20 placement memos | 26.2 fps |
| r21 second pass for bone-attached agents | **slower** (25.4), reverted |
| r22 identity part matrices, narrow set-aside | **26.9 fps** (70-100 s) |

Earlier, in the emulator, the big wins were remembering property lookups (15 → 27-29 fps there) and
trigger parent checks (28 → 39-53 fps there): **looking keys up through parent chains for hundreds of
agents every frame is the original design's biggest cost** in a straightforward port.

## 8.4 From 27 to 52 fps (r23-r66)

| Run | Change | fps 70-100 / 55-110 s | Notes |
|---|---|---|---|
| r22 | baseline | 26.9 / 23.6 | |
| r23 | matrices sent only when changed; bone map made once | 28.8 / 25.9 | |
| r24 | light list storage kept; texture entry per part | 29.2 / 26.4 | |
| r25 | light sets kept between frames | 28.3 | **slower**: the ship rocks, the cache never hits; reverted |
| r27 | prep storage kept, light sets trimmed | 29.7 / 26.9 | |
| r28 | texture pick moved earlier | 29.9 / 26.7 | no change: the time moved |
| r29 | per-part records merged | 29.7 / 27.2 | no change |
| r30 | slow texture pick remembered | **30.0** / 26.9 | the real cause, found by counting |
| r31 | sound mixed outside the lock | 30.3 / 27.9 | sound 5.3 → 0.9 ms |
| r32 | override and bump textures preloaded | 30.6 / 28.2 | 71 ms frame at a cut gone |
| r34 | GPU wait moved late, prepare/submit split | 34.2 / 33.1 | **wrong textures** (uploads during GPU work; perhaps rather the refused copies of chapter 7.4, lesson 3); reverted |
| r35b | late wait + wait before uploads | 33.6 / 32.0 | textures right |
| r37 | that order made the default | 33.5 / 31.9 | |
| r38 | loading screen | — | **crash** at script load |
| r39-r42 | loading screen fixed; clock rules | 33.4-34.2 | |
| r43 | trigger / style / footstep lists kept per scene | **40.3** / 37.1 | update 10.8 → 7.1 ms |
| r44 | **update on its own thread + world copy** | 40.7 / 34.4 | stalls up to 1.3 s at shot changes |
| r45 | cache lock only for look-up/add | 36.3 / 39.0 | stalls stayed |
| r46p | copy has its own structure counter | 42.9 / 37.8 | |
| r47 | update waits after a structure change | 43.3 / 39.1 | stalls ~0.3-0.4 s |
| r48 | poses batch after the list; text agents kept | **46.6** / 42.9 | draw 23.1 → 20.7 ms |
| r49 | copy skips undrawn scenes' agents | 47.3 / 41.8 | copy 1.6 → 1.1 ms |
| r50 | "leaf rule" cache flush | **48.4** / 45.1 | frames over 200 ms: 18 → 2 |
| r51 | voices decoded as they play | 48.3 / 46.1 | Elaine's voice stutter gone |
| r52 | first-load leaf rule | 48.1 / 45.0 | LeChuck's line stutter gone |
| r53 | biggest poses handed out first | 47.9 / 45.3 | no gain |
| r54 | big poses split in pieces | 47.6 / 45.5 | no gain: none was split |
| r55 | mid-list poses split too | — | **froze** (a job waiting for itself) |
| r56 | pieces only wait | 48.0 / 45.1 | aligned 48.6 / 51.5 |
| r57 | helpers on cores 1+3 | aligned 47.3 / 49.5 | no gain; reverted |
| r58 | mid-list only the needed poses | aligned 48.6 / 51.1 | no gain: the time moved |
| r59 | undrawn parents' poses also queued mid-list | aligned 48.3 / 51.1 | no gain: the main core now waits for the helpers |
| r60 | **shared texture-table lookups**, draw list sized once | aligned 47.9 / 51.3 | deck 35.9 → 37.4; lookups 227 → 8 a frame, "dl parts" 5.7 → 2.0 ms |
| r61 | animation keys found by halving; each bone's track found once per clip | aligned 49.0 / 51.6 | deck 38.3; mid-list pose wait 5.1 → 3.0 ms |
| r62 | each track remembers its last keys | aligned 49.2 / 52.1 | no real change: reading costs the samples, not the search |
| r63 | **shader variants without the bone palette** for unskinned draws | aligned **49.7 / 52.9** | deck 40.2 → 41.9; draw calls 3.5 → 2.6 ms |
| r64 | palette 160 → 112 bones, 16-bone variant | aligned 49.2 / 52.4 | no gain: only ~100 of ~360 draws are skinned (draw calls 2.6 → 1.8 ms on the deck) |
| r65 | **rain at half size** | 51.0 / 53.7 | deck 44.8, GPU wait 3.1 → 0.9 ms, but **a pale haze**: the mid-scene target switch lost the depth |
| r66 | half rain drawn before the scene | **52.0 / 54.3** | deck 47.0 (r64 41.9); haze gone |

**The deck shot is the slow part of the opening**: Elaine on the mast, both ships, barrels and
cloud domes, about 30–45 s after the loading screen. It went from 32–37 fps (r58) to about 42
(r63/r64). Compare it from the moment the loading screen ends (t0), not by game time: the opening's
start in game time moved by 3 s between runs.

## 8.5 What helped, and the idea behind each

- **Stop doing per-frame work whose answer didn't change.** Kept per scene and rebuilt only when the
  agent list, property-set structure or the agent's set changes: triggers and selectables, agents with
  a style guide, agents with footsteps, text agents. That was r43's +6 fps.
- **Keep storage between frames** instead of rebuilding lists, strings and `std::map`s each frame
  (light lists, draw records, a flat hash table for light keys).
- **Don't compute what is thrown away** (a lighting term the PC path discards).
- **Remember the slow path's answer** with a fingerprint of everything it read (r30).
- **Sound decoding outside the lock**: the mixer copied settings under the lock, decoded and mixed
  without it, wrote back how far it played. The update no longer waited for Vorbis decoding.
- **Preload** everything a scene will draw, including texture overrides and bump maps, spread over
  frames with a time budget (`TOMI_PRELOAD_MS`, 10 ms) so it neither stalls nor lengthens New Game's
  load.
- **Order the GPU wait late**: do the CPU-only work first, wait for the last frame's GPU work only at
  the first GPU command or upload.
- **Run the update beside the drawing**, drawing from a copy.
- **Forget only what a change affects.** A key added to a set nothing inherits from only affects that
  set (the leaf rule); a first load of a set changes no answer already found. These removed nearly all
  stutters at camera cuts: there were 46 structure changes in the opening, nearly all one key on one
  agent.
- **Decode voices as they play**, not whole at the line's start (~270 ms between subtitle and sound
  before).
- **Share an answer between objects that share a model** (r60). The two ships, barrels, cannons and
  cloud domes share meshes, and each part's note of its texture settings remembered only the last
  agent that used it: ~230 lookups a frame, each building a lower-case text key and searching two
  maps. Agents without settings of their own now share one answer per part.
- **Make per-draw GPU state small** (r63): see [chapter 7.4](Porting-to-the-PS-Vita), lesson 12.
- **Free what the original frees** (37cd362): finished controllers kept for ever made every
  per-frame pass over them grow with play time.
- **A cheap shader for cut-outs** (1d99400): the start screen's tree layers (28 fps before; the gain
  on the Vita still to be measured); chapter 7.4, lesson 16.
- **Keep the game's files off the frame**: write saves on their own thread, read ahead whatever a
  coming shot or menu will need (see 8.7).

## 8.6 What didn't help, and why

- **Caching things that change every frame** (r25): the ship rocks, so every part moves. Check the hit
  rate before building a cache. (Light sets kept between frames did pay off later, in 0c39d1a, once
  the cache was keyed by a fingerprint of the scene's lights instead of by what moves: beach light
  sets 2.2 → 1.0 ms. The key decides whether a cache ever hits.)
- **Moving work around** (r28, r29, r58): the cost was cold memory, paid by whichever code touches the
  data first. If moving code moves the time with it, it's cache misses, not the code.
- **More helper cores / other core layouts** (r53, r54, r57): the main thread waits for **one big
  pose** (LeChuck's, 2.5-4.6 ms), not for too few cores. And the audio thread has a higher priority on
  core 2, so a helper there gets paused.
- **Splitting poses in the wrong batch** (r54): the big poses were in the mid-list batch (agents
  hanging on a bone need their parent's pose during list building), which the split didn't touch.
- **MSAA 4×** (-1 fps), **bigger GXM buffers** (no effect), **CPU skinning** (correct but far slower),
  **glFinish after the frame** (8-10 fps).
- **Depth of field** on the Vita: 13.7 fps.
- **Faster key search in animations** (r61, r62): halving helped once (the tracks were searched from
  the first key, up to 265 keys); remembering the last key pair added nothing. What reading keys
  costs is the samples themselves: two keys, the track and the bone fetched from memory, then a
  normalise, about 1.3 µs a sample.
- **Queuing more poses to the middle of the list** (r59): the main core simply waited for the helper
  cores instead. In the deck shot the helpers' posing is now the limit.
- **A smaller bone palette** (r64): right idea, but only a quarter of draws are skinned, so too small
  to show.

## 8.7 The stutters

> **Spoiler warning:** the table names scenes of chapters 1 and 2.

Separate from the average fps, play on the Vita showed short freezes and repeated sounds. The table
is roughly in the order they were found; the last rows are the freeze work of 2026-12-21 to 2026-12-24.

| Symptom | Cause | Fix |
|---|---|---|
| "Monkey" said twice | long frames + game clock capped at 1/15 s → sounds 0.8 s ahead → drift resync jumped them back | cap 0.5 s |
| 0.5-1.3 s freezes at LeChuck's line (r44) | the update parsed chores under a shared cache lock | per-thread memo, parse outside the lock |
| freezes stayed (r45) | one structure counter shared by game and copy | the copy's own counter |
| both threads rebuilding caches at once (r46) | ~2.5× slower each | update waits after a structure change |
| ~20 frames of 0.25-0.4 s at shot changes (r49) | every structure change flushed every set's answers | the leaf rule |
| Elaine's voice stutter | Speex line decoded whole when it started | decode as it plays |
| LeChuck's line stutter (r51) | a first load of two preference sets flushed everything | first loads notify only the affected caches |
| 78 ms frame at a camera cut | nine override textures loaded at first use | preload them |
| 7 s of 100–700 ms frames after the ship loads (free play) | the scene's meshes and textures come in; the ambience jumps | open |
| 0.6–1.3 s at the first use of an interaction (monkey coffin, recipe, the opening's end) | its chore's animations read from the archive then; the autosave is written | dialog chores read ahead (770fd0c); the real PC game stalls ~1 s too. The remaining cases below (fixed on the PC, not yet re-measured on the Vita) |
| 573 ms at the voodoo recipe's close-up (Vita; 233 ms on the PC) | the close-up runs from the player's own dialog `guybrush.dlg` (123 chores, 488 animations), read at its first use | that dialog read ahead too, under the loading screen (d9f92a4); PC: 30 ms |
| 1,138 + 1,102 ms at the opening's end (Vita) | LeChuck's deck idle chore, named only inside a script of `demo.dlg`; the autosave written on the frame (~1.1 s on the Vita) | chores named anywhere in the dialog's text read ahead (now 116 chores, 2,504 animations); the save written by its own thread (2c986c8). PC: that update 101 → 38 ms, nothing over 20 ms after |
| 186 ms at an effect's first shot (Vita, 150.6 s: the voodoo swirl; others at cuts) | the scene read-ahead skipped hidden agents; the lightning monkey, title-card pieces and the coffin's reflection map loaded at first draw | read ahead hidden agents a playing chore will show, and reflection maps (94adcb6): 97 meshes instead of 74 |
| 266 ms at the inventory's first opening (Vita) | hidden scenes (inventory, examine, title cards) loaded everything at first showing: 15 loads in one frame, 387 ms on the PC | hidden scenes read ahead one at a time within the 10 ms budget after each frame (6686323); PC: no frame over 40 ms |
| the chapter card before the beach "never leaves"; 857 → 4,507 controllers in 4 minutes (chores 28 ms, chore properties 24, idles 22, the copy 16 a frame) | finished controllers never freed; the pox-hand effect adds ~18 a second | freed after 2 s (37cd362); PC: 65 instead of 1,583 |
| the loading screen never ending on the beach | it waited for a second of frames under 70 ms; the beach's are ~100 ms | ends at most 4 s after the location is drawn (cfd1848) |
| 530 / 547 ms frames at 233 / 401 s (walking with the left stick), in every long log since: one every 2 to 10 minutes, nothing new on the screen (seven times in 64 minutes of logs up to 2026-12-23) | the wait for the graphics chip: "GPU sync" (once "present") 494 - 524 ms, whatever the picture. `sceGxmFinish` sleeps until the chip's signal; it looks as if a signal is missed now and then and only its time limit wakes it | the game looks every 0.1 ms at the number the chip writes at each scene's end (vitaGL's `query_fence`), no signal needed (6059e3b, `vglTomiFinish`; after 3 s without the number it goes back to `sceGxmFinish` by itself; `gpu-wait-sleep.txt`: as before). Not proved and not yet seen on the Vita: if such frames still come, the chip itself stands still, or it is a screenshot taken over Wi-Fi. (The first second of each start in the same timer is vitaGL's start picture fading out, something else.) |
| 164, 373, 157, 71, 88, 75, 79 ms at the first words with someone (play7, Winslow, 116.3 s: "dialog 124", "idle apply 259"); 94 - 212 ms at later lines and at a cut-scene's start | taking the files apart, more than reading them: the world, the sound and the subtitles each read and parsed every chore that starts, in that frame, the animations and the moods came on top, and the background thread was at the same talk just then | the moods of the people here and the first words of their talks are read when the place opens, and the background thread makes of each chore what the game needs to start it (`scene/chore_ready.h`, 46f58b3; `ready-chores-off.txt`: as before). PC, the four frames of Crimpdigit's first words: 43.3 → 7.5 million instructions, 84 → 9 files read. Not yet measured on the Vita. **Rule: a million instructions of parsing cost the Vita 7 to 9 ms, and a parsed chore takes forty times its file** |
| 299 + 148 ms at the second opening of the close look at an item (play5, 844 and 874 s; "scenes 151, scripts 74, triggers 62"), the map the same | with each of the 60 to 114 agents of the scene every remembered answer of every property set was thrown away three times, and the frame after looked everything up again; the scene's file was read and parsed at each opening, its agents looked for one by one through the whole list, a set's parents by their names | new sets that nobody inherits from leave the others' answers alone, sets still there from the last visit are kept, the interface's scene files stay parsed, agents by name, a set remembers where its parents are; the interface's own chores are read in the background (d185c89; `TOMI_OPEN_FLUSH_ALL=1`, `TOMI_PARENTS_BY_NAME=1`: as before). PC, the frame of the opening and the next: map 54 → 26, close look 65 → 23 million instructions. Not yet measured on the Vita |
| 124, 133, 195, 354 ms at camera changes and lines, all of it "draw items" (play7, 407 to 436 s); the map's 29 models 425 ms over its first frames (play6) | what was hidden when a place opened was read, unpacked and handed over in the frame that first showed it, about 20 ms for each model or picture on the Vita. Over the chapter: 215 frames with 634 of them (PC, frames counted) | **loaded in the background** (`render/later_loads.h`, `Renderer::load_later`, d94587a): the background thread reads and unpacks what is hidden in the open scenes, the drawing takes over 3 ms' worth a frame (15 under the loading screen). What the interface opens in play - map, close look, questions, the items' pictures - is read while the title menu is up and stays loaded (`Renderer::keep`). `load-when-shown.txt`: as before. Chapter: 10 frames left. Not yet measured on the Vita |
| 257 ms half a second after arriving at the docks (play7, 87.8 s, "scripts 120"): the game saves by itself there | every property set that changed at run time (1,000 at the first visit, 3,500 late in the chapter; 0.3 to 1.1 MB) was copied and written out in that frame, byte by byte: 21 million instructions, and more later | each set keeps what it looks like in the file until it changes (`PropertySet::written`), a few that changed are written again each update (32 after a scene opened, else 3), a loaded game brings its own; the save puts them together (aeeff8b; `TOMI_SAVE_ANEW=1`: as before, `TOMI_SAVE_CHECK=1`: every kept piece compared). PC: 20.7 → 3.5 million instructions, the same files byte for byte. Not yet measured on the Vita |
| ~180-270 ms at a door click and at `ui_joymouse.scene`'s opening | not explained yet (nothing else in the log; `ui_joymouse` costs under 25 ms on the PC) | open; since cd79cf4 each frame over 70 ms logs "long frame N ms (sync to sync), timed (ms): ..." with its own timers, so the next Vita log names the part (time missing from the list was spent outside the timed parts) |
| animations read again in the middle of play after a location change | the change freed every animation no playing chore reached (a57c2f2), and the next location needed many of them back | freed only when the C heap has under 56 MB left (5093620; `flush-anims.txt`: always) |
| 3-9 s of 0.2-0.6 s frames after arriving at the beach (714 s) and the dock (1205 s); each "scripts ~110, triggers ~65 ms" (the 24-minute log of build 61ca05c8, the first with "long frame ... timed" lines) | `Dock.lua` makes 20 effect agents, one every other frame; each new agent's property set threw away every remembered answer, so the scripts and the trigger lists started from scratch | a brand-new set nobody inherits from leaves the others' answers alone (040cb00; `TOMI_MADE_FLUSH_ALL=1`: as before). PC dock frames 1218-1262: update 8.4 → 1.8 ms (scripts 4.9 → 0.6, triggers 3.0 → 0.3); script calls identical over 1,500 frames |
| dialog files read ahead on the frame: `demo.dlg` 20.1 s at New Game (under the loading screen); in play `demo_guybrush_elaine.dlg` 1.8 s, `flotsamBeach_guybrush_nipperkin.dlg` 3.2 s, `flotsamDock_guybrush_winslow.dlg` 2.2 s; one 17 s frame at the beach's arrival (play5) | the dialog read-ahead (770fd0c) ran inside the script call, at the dialog's first use; and each chore was parsed three times there (by the world, the look-ats and the animations): on the PC 314 of `demo.dlg`'s 580 ms | a chore file is parsed once for its three readers (bc555a0: `demo.dlg` 483 ms, `guybrush.dlg` 119 → 98 ms), and the read-ahead runs on **a thread of its own**, low priority on cores 1-2, while those cores are idle (ce1572a; 1b043ed made it a pthread). Under 40 MB of free C heap it waits; at a location change it drops only what the last place queued. PC: 2,992 animations read in the background in 1 s. `read-ahead-inline.txt`: as before |
| at location changes the loading screen's first drawings take 13-17 s, then 3-4 s of 0.2-3 s frames | video memory runs out: "VRAM 0.5 MB" at the beach, "VRAM 0.0 MB, RAM 25.9 MB" at the dock; and the game ran in the standard 256 MB | the extended memory (9959043, chapter 7.1); a new place's models and pictures read in the archive's order and unpacked on all cores while the loading screen is up (086314b, `Renderer::load_ahead`; `serial-load.txt`: as before): 3.5 s at the beach, 6 s at the dock, 2 s in the jungle (play6). Mip maps made straight from the compressed blocks (b222b36) and each file type's reading worked out once (adf0eba; chapter 3). Loading screen on to off (play5 → play6): beach 46.1 → 12.3 s, dock 46.2 → 14.3 s, jungle screens 16 → 8-9 s |
| the dock's opening itself (`World::open`) took long | since 040cb00 `PropCache::inherited()` searched every property set for every set: work growing with the square of the sets | who inherits from whom is counted as parents come and go (7478f3f): 2,363 → 206 million instructions for the dock (`TOMI_INHERIT_CHECK=1` compares both answers) |
| the same, the processor's share | the smaller sizes of the pictures, which the PC's files leave to the engine, were most of it: 3.0 thousand million ARM instructions for the dock's, four times the unpacking of the archives | eight blocks averaged at once, a block compressed as a whole, all with NEON (`render/dxt_mips.cpp`, 6a147d7): 0.66, the same bytes |
| the same, how much of it is the memory card? | not known: the log only had the whole. A new place's files were read chunk by chunk, ~40 KB each: 560 reads for the dock | neighbouring chunks come in one read of up to 512 KB (124 for the dock; a51703b), and the log says "of that the card: 27.4 MB in 124 reads, n ms" |
| the same, the card and the cores took turns | the core that needed a run of chunks first read it, and the others soon waited for it; while all of them unpacked, the card stood still | a thread of its own reads, a few runs ahead of the unpacking, for as long as the loading takes (f6a2c65). With reads slowed to 60 MB a second and two cores on the PC: all the chapter's pictures in 1.3 instead of 2.2 s |
| 14 s from the beach to the dock, 8 - 9 s from one jungle place to the next (play6, "loading screen: on" to "off") | everything of the old place freed first, also what the new one uses; the ring's pictures read each time and 12 MB large | what both use stays (jungle 7 to 10: 1 model and 3 pictures to load instead of 7 and 47), the ring stays loaded and small (976606b); the scripts' decrypted text stays in memory (004b7e4). Built and installed, not yet measured on the Vita |
| every load in play6 ran the full 4 s after the place was drawn ("not smooth") | the frames under the loading screen are slower than the same frames after it (~100 against ~33 ms in the jungle), so a second of frames under 70 ms never came | the loading screen ends 1.5 s after the place is drawn when no frame of the last half second took over 250 ms (2952024), and half a smooth second is enough (fb350cb; `TOMI_LOADING_SECOND=1`: a whole one) |
| after arriving, 4 to 6 frames a second for up to 5 s (play6, the dock at 243-249 s), elsewhere hidden behind the loading screen | the scripts make their effects one a frame, and each new agent had every scene's lists of triggers, footsteps, moods, lights and texts and every agent's keys looked up again; from the second visit on every set's remembered answers were thrown away too | only what changed is asked again (a8f322c: `PropertySet::stamp`, `KeyMark`, `AgentPick` in `scene/agent_pick.h`, `WorldMirror::add_agents`). PC, the 55 frames after arriving at the dock: update 598 → 119 million instructions, trigger lists 71 → 6 ms (`TOMI_AGAIN_FLUSH_ALL=1`, `TOMI_SHAPE_ALL=1`, `TOMI_SNAP_REBUILD_ALL=1`: as before) |
| 0.15 - 0.5 s frames for seconds after arriving (play5) | the update starts after the drawing whenever the copy's structure moved; the 20 effects' new property sets, which nothing inherits from, only moved the shape count, yet those frames started late too | the update starts late only when the copy's lookups were all made again (1ae60e8). Vita3K, the dock route: 54 late starts → 3 |
| trigger callbacks of ~240 ms (play6, 54.6 to 334.3 s) | a zone trigger starts a town music piece (1.4 MB); its length was read from the whole file, then the file was read again to play it: twice off the card | the length comes from the head of the copy the channel keeps (dd44fdd), since 1350e65 from the first 4 KB, and music files from 96 KB on are read in the background (b2d8faf). PC, three starts in one frame: 1.55 → 0.65 ms |
| trigger lists of 45 - 130 ms at each arrival, every frame at the dock at 243-248 s | the lists were made anew whenever the structure count moved, and asked every agent's parents twice | made again only when agents come or go or the inheritance changes (dd44fdd); later each agent's answer is kept by `AgentPick` (above) |
| 195 of play6's 267 frames over 70 ms had 20 ms and more of "pose jobs", up to 153 | the posing piece on core 2 waited for the sound thread, which has the highest priority there and was overloaded: "audio: peak" came every 7-9 s instead of 5.1. The old places' looping noises were never ended and each was unpacked on and on (47 at once in one automatic run) | the scripts' sounds end at a location change (3edfaa7, chapter 2.11); silent sounds are not unpacked, short ones keep their samples, the mixing makes no division a sample (b2d8faf): 7,677 → 2,120 million instructions for the same 80 s |
| "draw submit" 158 / 232 / 602 ms in the frame that first showed a character (play6) | `specular_fit` worked out 120,000 powers for each new material value, in that frame | worked out once a value (1,001 of them, the same result to the bit) while the model is loaded; the characters' specular maps loaded ahead too (49dec82) |
| 1.7 s at the island map's first opening (play6: "draw items" 1,289 ms), 0.4 s at the menu's first page | a scene opened in play had its models and pictures read one by one in the frame | `load_ahead` works in play too, for scenes that open and agents the scripts make, and what a playing chore will show is loaded from the chore's start on, 5 ms a frame (49dec82, 17ea518; `TOMI_PLAY_LOAD_SINGLE=1`, `TOMI_NO_PRELOAD_CHORES=1`: as before) |
| 1.6 s at Winslow's cut-scene start (`env_flotsamtowndock_cs_meetwinslow`), 0.2-0.7 s at dialog starts | a cut-scene's first pose (chore apply, skinning); dialog and sound start | open |
| (chapter 2, found on the PC before any run on the Vita) the quarrel in the merfolk's hall: 101 ms on the PC in the frame that begins it, about 2 s on the Vita; 88 such frames over the chapter with 286 files | the background thread read what a *dialog* lists. This scene is started by a script (one chore of 161 s with 80 animations), and idles that another scene gives somebody came into use unread | it also reads the scenes named in the text of the place's scripts, of the place's file and of its settings, the place's own dialog, everybody's own idles, and what a scene's values give somebody (idle, keep-alive, moods) (`anim/read_ahead.h`, `read_ahead_named`; patch 0065; `named-ahead-off.txt`: as before). At the Vita's pace, whole chapters: 88 → 5 frames in play over 1.5 ms that read files, 286 → 12 files, the longest 101 → 3 ms; chapter 1 now 14 with 33. The memory limit (40 MB of C heap left) is as it was |
| 0.1 to 1.9 s at a save in play, 15 of 15 (play8) | the save itself has its own thread since 2c986c8, but one write went on at a time and everything else waited for its end; and right after a save the scripts look for the file that they just saved, and save the preferences | what is still to be written is a list in memory (`src/platform/save_later.h`): whoever reads, asks for or lists a file finds it there, nobody waits for the card (patch 0074; `TOMI_SAVE_WAITS=1` on the PC) |
| 28 of 108 openings of the inventory 0.1 to 0.4 s, the same at the menu and at the first touch of an item (play8) | its pages were read ahead since 0043, but only on the PC's one-thread way: on the Vita the drawing draws a copy of the game, and that copy knew nothing of what the hidden scenes' agents look like. And what a flush of the animations took from the interface was read again | the copy gives hidden agents their property sets too; the interface's own models, pictures and chores are read at the title menu and stay (+10 MB of graphics memory), so do the small models that a place's scripts make (patch 0075; `TOMI_SNAP_HIDDEN_BARE=1`, `TOMI_NO_INTERFACE_AHEAD=1`, `TOMI_MADE_GO=1`) |
| three seconds at 7 to 12 pictures a second after 0072's flush (play9, at the beach and back at the docks: "idle apply" 72 ms instead of 3, "pose layers" 53 instead of 1), and 21 to 28 instead of 30 for the 20 s in which the docks' animations were read | **the heap's one lock.** newlib's malloc (dlmalloc 2.6.5) puts a block of 512 bytes or more back into a list that it walks from its largest; after a flush there are thousands of gaps in those lists. The background reader asks for and gives back over a million small blocks at a place, and the drawing and the update waited for it with each of their own few hundred requests a frame. Found by running the game over that very allocator on the PC (chapter 5.2) | each thread keeps the small blocks that it gives back and takes the next ones from there (`src/platform/blocks.cpp`, patch 0078; `blocks-off.txt`). The reader's calls to the heap 1.2 million → 60,000 at a place, two threads side by side 980 → 11 ns for a block. And the flush hardly comes any more: 8.9 |
| (chapter 2) animations read twenty times more slowly than chapter 1's | most of chapter 2's are `KeyframedValue<Transform>`, which went through the tree of values: 1.4 KB for a key of 41 bytes, 48 MB for a moment for the largest one | read as they lie in the file (patch 0077): all 5,509 taken apart in 131 instead of 668 ms on the PC |
| 1.0 s at 2776.8 s and 0.35 s after each save that the game makes by itself (play11, "scripts 1006") | right after a save the scripts list the saved games and ask for each of them; the card, busy with the writing, let them stand | the names of the files in the save folder are known in memory after one look (`src/platform/save_later.h`, patch 0097; `TOMI_SAVE_LOOK=1` on the PC) |
| 2.0 s three seconds after the first arrival at Spinner Cay (play11, 1533.0 s: "chore apply 1396, pose layers 499"); 0.4 to 0.6 s each time a sea map opened (7 of 7) | the people's first actions, and the map's 15 and 11 MB, were read when they were wanted | read while the player is still at the place before (patch 0100, 8.10) |
| 0.34 s at the end of a loading screen (play11, 1020.9 s: "freed the oldest 533 chores and 766 clips ... in 342 ms") | they were taken apart then and there, some hundred thousand blocks, behind the caches' lock | they only change hands; the background thread takes them apart (patch 0101; `TOMI_FLUSH_HERE=1`). PC: 19 and 37 ms -> 6 and 11 |
| 0.55 s at the title menu's opening, every time (play11) | 60 small files, each a read of the card and 64 KB to unpack | all the small files in memory (patch 0099, 8.10) |
| 3.6 s of black after the choice of the chapter (play11, 180.55 to 184.17 s) | the archives' tables of pieces read a number at a time (4,700 reads of four bytes: 1 s), and the whole of the game's .exe, 6 MB in reads of 1 KB, to find its key (2 s) | one read for a table; of the .exe only the 4 KB where the key lies (patch 0098; `TOMI_KEY_SEARCH=1`) |

**The first fixes for the stutters (2026-12-16/17):**

- **Read a dialog's chores ahead** (770fd0c): the first time a dialog file runs, every chore it names
  is read into memory, with its animations and nested chores. The opening's `demo.dlg` names 113
  chores and 2,342 animations: 710 ms on the PC, under the loading screen; +37 MB of memory (the
  Vita's margin to be watched; ~58 MB free at the deck). `no-preload.txt` turns it off.
  Since 2026-12-17 it also takes every `<name>.chore` written anywhere in the dialog file's text
  (116 chores / 2,504 animations) and the player's own dialog (`guybrush.dlg`, about a fifth more
  memory again). Reading *all* hidden agents ahead would have cost +39 MB on the PC; only those a
  playing chore will show are read (97 meshes). **On Flotsam that memory ran out**: the dock's and
  the player's dialogs name every action's clips, and the Vita stopped at the coal and the
  anchor chain (109 of 136 MB used, a texture found no room). Since 3e89496 the read-ahead stops when
  less than **40 MB** of C heap is left; the rest is read when used (8.9). Since ce1572a all of this
  runs on the read-ahead thread, not inside the script call (table above).
- **Finish loading under the loading screen**: already so. The ship's 74 meshes and textures (7.4 s)
  load behind it; only its length could change.
- **The Settings > Graphics page** now has three of the port's own rows in place of rows that did
  nothing on one screen: **Frame Rate** (Auto / 30 / 60, replacing Graphics Quality), **FPS Counter**
  (On / Off, replacing Resolution; b39ca0e) and **Depth of Field** (On (slow) / Off, replacing Full
  Screen; 4d979fd; on the Vita it costs most of the frame rate). Each is saved in the save folder
  (`port-framerate.txt`, `port-fpscounter.txt`, `port-dof.txt`). The game's scripts stay untouched: a
  few lines of the port's own Lua (`engine/script/port_menu.cpp`) adjust the menu as it loads.
  Careful: a button's shadow is attached to the button, so moving both moves the shadow twice.
  A fourth row, **Resolution** (Full / Performance), came on 2026-12-21 (185d425, cfe3452; see 8.8).
  It sits in the page's free corner, the left column under FPS Counter, and is a copy of the Depth of
  Field row. The button reads "Full" / "Performance"; the label reads "Resolution", or "Restart to
  apply" while the saved choice isn't the one this start draws at. The d-pad reaches it. It shows
  only where there is a choice (the Vita); the PC's page is unchanged (`TOMI_RES_ROW=1` shows it on
  the PC for a look). Saved as `resolution.txt` in the save folder.
- **An even 30 when 60 can't be kept**: the **Frame Rate** row (Auto, 30, 60; ec57178), in the place
  of the "Graphics Quality" row that did nothing. **Since e6af6c0 the Vita's default is a steady 30**
  (a choice remembered in Settings still wins; the PC's default is 60): a steady 30 with more of the
  effects was preferred to an uneven 60. Auto runs at 60 while the
  game keeps up, drops to every second refresh after two seconds under 45 fps, and goes back to 60
  once the frames' own work stays under 13 ms (3 s the first time, doubling on each later drop up to
  60 s). Seconds with the loading screen don't count, and a new place begins again with 3 s: each load
  had counted as a drop, so after five changes of place Auto wanted a minute of light frames
  (fb350cb). The choice is saved as `port-framerate.txt` in the save folder. The game's scripts aren't
  changed: a few lines of the port's own Lua wrap the menu as it loads.
- **The dialog step that grew over play** (73 ms a frame on the beach card after 20 minutes): the
  subtitles searched the ever-growing list of finished controllers. Now looked up by id.

**Free play is slower than the fixed opening views.** A 12-minute play log (build of
2026-12-16, half rain): the deck ran 36.5 fps on average, 30–39 fps for most of the time, against 47
in the opening's fixed views. Walking around shows up to 466 draws in some views; drawing took ~29 ms
a frame (draw calls 16.8, of which waiting for the GPU 7.0; draw items 10.1). Measure free play too,
not only the opening.

Stalls are audible, not only visible: every long frame can make sounds resync.

**The start screen** (the main menu's background) ran at only **28 fps** on the Vita: seven
full-screen cut-out tree layers kept the GPU busy ~35 ms a frame. The plain cut-out shader (1d99400)
takes most of that work away; its gain on the Vita is not measured yet. There are no new numbered opening runs since r66: the later builds were played on the Vita
instead (the first, ab6e7d4, sha256 06cc06e8...), and their logs gave the stutter rows above.

## 8.8 Where the time is now, and the way to 60

**Latest (r64, the deck shot, the slowest part):** the main core needs about **24 ms** a frame:
sending the draws 10.7 ms (waiting for the GPU 3.5, submitting 3.5, collecting 3.1) and building the
draw list 10.5 ms. The opening as a whole runs about **49–50 fps** (r43 was 40.3).

The earlier picture, at r58f, in the steady part, the main thread needs about **20 ms** a frame (60 fps needs 16.7):

| Part | ms |
|---|---|
| Building the draw list | 9.6 (parts 2.6, skinning setup 2.2, placement 1.7, waiting for mid-list poses 1.3, setup 0.7) |
| Collect + submit | 5.2 (collect 1.6, submit 2.4) |
| The world copy | 1.0 |
| Gathering lights | 0.9 |
| Waiting for the GPU | 0.7 |

**The graphics chip is a limit on the deck too** (measured by waiting for the chip after each frame,
leaving one group out at a time): it needs about **20 ms** a frame there, about as much as the main
core, so the deck can't reach 60 fps by CPU cuts alone. The chip's time left after the CPU finishes
sending, in ms:

| Left out | Early opening | Ship deck | After the deck |
|---|---|---|---|
| nothing | 5.2 | 16.5 | 13.4 |
| rain | 4.9 | 12.4 | 10.2 |
| sky and cloud domes | 5.2 | 14.9 | 12.6 |
| mist | 4.7 | 15.7 | 13.2 |
| ocean surface | 4.2 | 16.2 | 13.4 |
| corner darkening (vignette) | 4.5 | 15.9 | 13.1 |

So rain costs about 4 ms on the deck, the sky domes 1.6, the rest under 1 ms each, and the ship and
characters about 9. The early opening has room to spare (57–58 fps there). The Vita already runs at
its highest standard clocks. The way to 60 on the deck: CPU cuts *plus* cheaper rain (drawn at lower
resolution, or fewer layers), which changes the picture slightly, so it needs a look side by side first.

**Flotsam's beach is a different problem** (Vita runs, 2026-12-17): about **17-19 fps**, and the
time goes to the **graphics chip**, not the processor (the loading-screen log there showed frames of
~100 ms). Two builds earlier it had held a steady 30; in between came reflection maps (6f84805) and
specular highlights (68fb480). Four runs of one build (`tmp/vita/run_beach.sh`: `autorun.txt` with
`300:Game_New()` and `420:LoadScript('Beach.lua')`, plus `gpu-time.txt`; the last 20 s after the
loading screen):

| Run | fps | GPU frame (ms) |
|---|---|---|
| as it was | 18.9 | 38.3 |
| `no-spec.txt` | 27.9 | 15.8 |
| `no-env.txt` | 18.9 | 38.3 |
| both off | 34.8 | 11.8 |

So the **specular highlights cost ~22 ms** of the beach's GPU frame (their per-pixel light loop over
the beach's large lit surfaces); the reflection maps little. First the Vita dropped specular on
lightmapped parts (1703c0f), which didn't help (median GPU frame 34.6 ms before, 37.8 after: the
buildings aren't lightmapped in the port); now **only characters get specular on the Vita**
(6bb4458; with `no-spec.txt` the frame was 12.1 ms). See [chapter 7.4](Porting-to-the-PS-Vita#74-gpu-lessons-the-expensive-ones),
lessons 17-18, for the black buildings this caused and the cheaper draw calls that followed. With
these builds the graphics chip needs **13-19 ms** of a beach frame (the 60 fps work of 2026-12-21,
below), no longer 38.

**Toward 60 fps (2026-12-21):** each draw now tells vitaGL its vertex range, and light sets stay
from frame to frame (0c39d1a: beach lighting 3.6 → 2.3 ms, light sets 2.2 → 1.0 ms); and
`res-720.txt` / `res-640.txt` draw fewer pixels for the display to scale up (5093620; not measured
yet).

- **A Resolution setting** (185d425 engine side, cfe3452 the Settings row): Full or
  Performance. The Vita's graphics chip needs 13-19 ms of a beach frame; drawing at **720 × 408**
  should bring that under 16.7 ms. The choice is kept in `resolution.txt` in the save folder
  (`plat_resolution_chosen` / `plat_resolution_choose`), and because the Vita fixes its drawing size
  when vitaGL starts, it takes effect **from the next start**. Built (tomi.self 4ff89521 from a clean
  copy), not yet measured on the Vita.
- **Tried and turned off: making the meshes' parts on the helper cores** (9a3c970, off by default
  since 73de4ab). The draw list's "parts" step (2.7 of the beach's 7.6 ms list) was split up: each
  mesh's parts went to one helper core, and anything that had to load came back to the main thread.
  The PC's deck and beach pictures stayed the same. On the Vita (build 9ed258c5) the beach's
  parts took **4.3 ms that way against 2.2 ms** on the main thread: the helpers share cores 1-2 with
  the game update, which runs beside the drawing, so there was no free core to take the work
  (chapter 7.5). `parts-cores.txt` / `TOMI_PARTS_CORES=1` turns it back on for a test.
- **What did not change is kept (2026-12-23, patches 0045 to 0049: 5873e9c, f578704, 22525ef, 7be276f, fb63ae0).** In play7 an ordinary frame at the docks took 27.5 ms of
  drawing on the main core: the list 11.3, the collection with its lights 5.6, handing over 8.5. Counted there: 357 agents asked and
  ~460 parts made, lit and sorted twice for every frame, ~40 of them other than in the frame before (all of them move on the
  screen, because the camera always drifts a little, but only their matrix with the view changes by that). So now:

  | Patch | Before | Now |
  |---|---|---|
  | 0045 the kept list | every agent's keys, pictures, light set and place in the order looked up again for every frame | the drawing's copy of the game says which agents changed (`Scene::marks`: look, dress, place), and only those are worked out again (`KeptAgent`, `KeptPart` in renderer.cpp); a part's *choice* of lights is kept, their colours are filled in for each frame, so flickering fires cost next to nothing |
  | 0046 parts alike in one call | a character's body is in many parts (one for each group of bones the original could pose at once), each a draw call | the triangles of a model's parts that nothing else tells apart lie one behind the other (`group_parts`), and a run of them goes over in one call: a quarter of the docks' calls, a third over the first quarter of the chapter |
  | 0047 only what differs is sent | every one of the ten shader variants got the frame's values for every scene, also for scenes without a part (29 times a frame); a light set went over whole | a variant gets them when it is first used in a scene; of a light set only what the program does not have |
  | 0048 no relief pictures | the bump maps were loaded and bound for every draw, though the Vita's shaders (`TT_LITE`) have no use for them | not loaded: at the docks 56 of 406 pictures, 15 of 82 MB, at the beach 28 of 322, 6.5 of 56 MB |
  | 0049 the scene's lights | every light read again for each of the frame's scenes | each scene keeps its lights, and the marks say which changed |

  PC, docks (20 frames of a late visit), in 1,000 instructions a frame: 4,547 before, 2,025 with 0045, 1,704 with 0046, 1,502 with
  all five; the beach 2,838 and 1,385, the jungle 2,678 and 1,289 (with the PC graphics driver's own work). **Not measured on the Vita
  yet**; `fine-timers.txt` logs "kept list (last 60 scenes): ...". The rule of 8.6 (check the hit rate before building a cache) is why
  the lights are split that way: their colours change in 94 of 100 frames there, their places never.
- **How two versions' drawing is compared**: a small library between the program and OpenGL makes one number of
  everything each draw call would draw with - program, values, pictures and buffers by content, blending, depth, triangles - however
  it was set. The automatic player plays the chapter with both, the clock held, and every frame's number must be the same. It found
  an object that kept its old size for one frame, which no picture had shown.
- **The outlook for 60 on the beach** (an estimate of 2026-12-21): with the graphics chip brought
  under 16.7 ms by the smaller size, the **main core** is the limit; handing the draws to the chip
  directly through GXM (below vitaGL) was estimated to save about 6 ms. A first step is in (edd8983:
  what vitaGL compiled for each shader variant is read at start-up through hooks in the patched
  vitaGL, chapter 7.2), and timers inside vitaGL's draw show where its ~8.5 µs a draw go (a11d726,
  `fine-timers.txt`); nothing draws through GXM directly yet.

**Start-up time**: the shader compiles took ~25 s of every start until vitaGL's shader cache
(d2525f6; chapter 7.4, lesson 19). In Vita3K a second start reaches the menu in 9.4 s instead of
23.6 s.

The update (~8.8 ms) is hidden on its own thread. **The posing and core changes have reached their
end**; 60 fps needs the drawing's own CPU work cut, in several smaller steps. Ideas not yet tried:
evaluate fewer layers when their weight is zero, share poses, cheaper mixing, skip position channels
that never change, drop zero-area triangles (GPU only, and the GPU isn't the limit).

**Parts out of the picture** (patch 0110, 2026-12-30; not yet measured on the Vita). A model used to be drawn whole as
soon as some of it was in view, and the places are few large models of up to 130 parts. Now each part is tested by
itself, as in the original:

| All cameras of all places | Original | Port before | Port now |
|---|---|---|---|
| chapter 5, 218 pictures: draws | 34,314 | 55,277 | 29,943 |
| ... million triangles | 9.5 | 14.9 | 9.0 |
| chapter 1, 536 pictures: draws | 90,114 | | 78,784 |
| ... million triangles | 21.6 | | 18.9 |
| chapter 2, 299 pictures: draws | 51,901 | | 43,636 |
| chapter 3, 216 pictures: draws | 34,514 | | 28,286 |
| chapter 4, 248 pictures: draws | 51,162 | | 42,777 |

(Every part in a draw of its own, `TOMI_DRAW_EACH=1`; normally neighbours go together.) The test is six planes a part,
for a body two bones or three more. It helps where the processor sends the draws and where the graphics chip has many
corners to place; the pixels are the same as before.

What all of patches 0103 to 0114 together cost and save in a picture, counted on the PC with the Vita's drawing
(callgrind, 20 pictures each):

| Chapter 1 | Draws before | now | Million instructions before | now |
|---|---|---|---|---|
| the docks | 456 | 290 | 3.48 | 3.43 |
| Flotsam's beach | 406 | 328 | 2.79 | 2.88 |
| the Voodoo Lady's | 212 | 157 | 2.32 | 2.42 |

The instructions are the game's own; what the graphics library does for each draw is not in them, and on the Vita that
is much. The test of the parts is about 0.1 million of them, the mixing of the animations 0.04 more than before.

## 8.9 Memory: running out of room

On the ship memory was never a problem. On Flotsam it was the first thing that stopped play: each
new location loads more models, pictures and animations, and the port kept everything it had ever
loaded. The Vita has two separate pots of memory, and **both can run out**:

- the **C heap** (`malloc` / `new`: scenes, property sets, animations, the port's own data), a fixed
  size chosen in `src/platform/vita/plat_vita.c` (`_newlib_heap_size_user`);
- **vitaGL's pools** (textures, meshes' GPU copies, shaders' memory) in the rest of the RAM and in
  the 128 MB of video memory.

What happened, in order (2026-12-17 unless noted):

| Symptom | Cause | Fix |
|---|---|---|
| out of memory at the **fourth location** | models and pictures of every place visited stayed loaded | **`Renderer::release_unused`** at a location change frees the models and pictures no open scene uses (ef6b790; `keep-loaded.txt` / `TOMI_KEEP_LOADED=1`: the old way) |
| a crash at the first location change once pictures were freed | small RGBA mip levels had damaged vitaGL's pool; the damage shows when freeing | RGBA mip chains stop at 16 × 16; the release waits for the GPU (b8ed67a; chapter 7.4, lesson 6) |
| `std::bad_alloc` loading the dock (the Vita and Vita3K alike) | the 128 MB C heap full (114.6 MB used) while vitaGL had 53 MB free | C heap **160 MB** (5687a92) |
| the dock loaded, then the way to the jungle crashed | 160 MB starved vitaGL: the dock left it 0.1 MB of RAM and no video memory | animations freed too, then the C heap back to **136 MB** (265090a) |
| — | animations, chores, look-ats and their memos parsed for the last location stayed | **`flush_anim_caches`** at a location change frees what no playing chore or idle reaches, before the loading screen (a57c2f2): Vita3K's dock 125 → 88 MB of C heap (~105 while loading); `keep-anims.txt` / `TOMI_KEEP_ANIMS=1`: the old way |
| — | (2026-12-23) what is hidden is loaded too, and the interface's things stay (d94587a) | at most +9 MB of C heap and +18 MB of graphics memory a place (the docks 9 and 15, the ship 1 and 17), and 1 and 10 MB that stay. The play logs had 68 MB or more of vitaGL's RAM free everywhere; under **24 MB** of graphics memory or 40 MB of C heap nothing more is loaded ahead. What stays goes into main memory, not into the video memory (`plat_video_ram_first`) |
| animations read again mid-play after a change | the flush freed what the next place used | flush only when **under 56 MB** of C heap is left (5093620; `flush-anims.txt`: always) |
| the Vita out of room at the coal and the anchor chain (109 of 136 MB used, a texture found no room) | the dialogs' read-ahead read every action's clips | read-ahead stops **under 40 MB** left (`plat_heap_free`, 3e89496) |
| (2026-12-21) the crash at the dock, ~1473 s into play (build 61ca05c8): `draw_scene` → `load_texture` → `decode_texture` → out of memory → abort (crash dump read as in [Testing on the Vita](Testing-on-the-Vita)) | **fragmentation**: only 89.9 MB in use, but the heap's area had grown to 132.8 of the 136 MB limit, a third of it gaps, and a picture's 1-3 MB block found no gap. `plat_heap_free` (limit − used) said ~46 MB free, so the 40 MB read-ahead guard and the 56 MB animation flush never acted | (1) a picture that finds no room is skipped, logged "texture X: out of memory - not drawn", and tried again after the next location change; the file's bytes are freed before unpacking, one copy less at the peak (3381f22; `TOMI_TEX_OOM_ABORT=1`: end the game as before). (2) `plat_heap_free` now counts the heap's untouched end in full and its gaps at half (45bbd3a), so the guards see the problem |
| (2026-12-22) the game had only the standard 256 MB of main memory | `param.sfo` never asked for more (ATTRIBUTE2 = 0) | the extended memory: 365 MB, C heap **200 MB** when at least 300 MB are free, else 136 (9959043; chapter 7.1). Play6: "352 MB free at the start, C heap 200 MB", vitaGL 94 MB of RAM free at the start (49 before) |
| (2026-12-23) play6: the heap left at the beach 147 MB, at the second dock 76; there 116 MB used (arena 131 of 200), VRAM 0.4 MB left, vitaGL RAM 68 MB | the animations were kept at every change, as there was room | no fault; the guards of the rows above still hold |
| (2026-12-24, play8) from minute 27 on the game froze after nearly every change of place: 0.25 to 0.9 s, then frames of 1 to 2.3 s, then seconds at 10 fps; 42 times | the heap in pieces again: its area at 180 to 185 of 200 MB with 90 to 128 MB in use, so under 56 MB counted as left at every change, and the flush threw **all** animations away that nobody played at that moment. Those of the place just reached were read again in the first pictures after the loading screen | only the animations **used longest ago** go, as much as is missing to 60 MB, and nothing that was asked for since the loading began; all of them only under 32 MB (patch 0072; `flush-all.txt`: as before). The sounds' files (26 MB after an hour) are kept up to 8 MB, voice lines not at all (`TOMI_SOUND_KEEP_FILES=1`) |
| (2026-12-24) at a change of place everything of the old place went first, also what the new one uses | the old place's things were freed before the new place could say what it needs | they go once the new place's own scene can be drawn, and what both use stays (976606b; `Renderer::scenes_changed` / `release_unused`). The loading ring is shown five times before the loading starts, so that vitaGL has given the memory back; under **32 MB** of free graphics memory everything goes at once (`free-at-once.txt`: always) |

Every location change writes a **"memory now: ..."** line to the log (the C heap and vitaGL's pools,
ef6b790 / a57c2f2), and the game logs the same now and then during play: read those first when a
location crashes. Lessons: a bigger C heap is not
simply better (it takes from vitaGL); free what the original frees at a location change, but not what
the next place will read again; and give every read-ahead a memory limit, not only a time limit.
And **"free" is not "usable"**: after a long play the heap is full of gaps, so measure the room a big
block can still find, not just limit − used. With the 200 MB heap of the extended memory the fragmentation came back
after about half an hour of play (play8, the row above); the animation flush now gives back only what is missing
instead of everything, and the animations themselves have become much smaller:

**The animations take a third of what they took** (patch 0076, 2026-12-24). They were most of the heap: 137 MB for
all of chapter 1's, 149 for chapter 2's, in hundreds of small blocks each. Now an animation is one block: rotations in 16
bits a number (off by 0.003 degrees at most, 0.0006 on average), a rotation or position that never changes once, keys that
are like both their neighbours left out; positions and times as they were. 57 MB each, and they play 40 % faster. A whole
chapter with nothing freed (32 bits, over the Vita's own allocator): 232 → 132 MB in use and an area of 145 for
chapter 1, 247 → 123 and 161 for chapter 2, so the flush at 56 MB left should hardly ever come. `TOMI_KEYS_EXACT=1`: the keys
as they were, to the last bit.

**Chapter 2 needs no more than chapter 1** (measured on the PC on 2026-12-24, before any run on the
Vita, with the 32-bit build and a count of what is handed to the graphics chip):

| | chapter 1's most | chapter 2's most |
|---|---|---|
| pictures and models in graphics memory | 118.7 MB (the docks) | 111.5 MB (Spinner Cay); open sea 80.9, prologue 75.4, finale 75.0, Brillig 70.1 |
| C heap over a whole chapter, nothing freed for want of room | 232 MB; since patch 0076 132 | 247 MB; since patch 0076 123 |
| draws in a frame, half of the time / in the heaviest twentieth | 491 / 626 (the docks) | 353 / 490 (Spinner Cay) |
| triangles, the same | 84,000 / 116,000 | 84,000 / 121,000 |

Its largest pictures are 2048 × 2048, its largest model has 23,909 corners, the most bones are 101 (the
port's limit is 112).

**Since patch 0100 a change of place frees only what there is no room for.** Of the graphics memory 56 MB are to be
free when a place has opened (and 4 MB of the video memory, the faster kind): what is missing to that goes, first what
neither this place nor those nearby show, and of it what was used longest ago. Room is made *before* the new place's
models and pictures come. What is loaded for the places nearby stops at 40 MB free, what the open place may show later
at 24. The models' points leave the C heap once they are in the graphics memory (20 MB for chapter 2's jungle;
`TOMI_MESH_KEEP=1`). `release-all.txt`: everything that is not shown goes, as before.

---

## 8.10 Loading: what is read when

In play11 (the code of version 1.0) a change of place took **1.6 s** in the jungle (81 of them) and **4.6 s**
elsewhere (12), the first arrival at Spinner Cay 11.7, the start of a saved game 6.2. Where it went, in the jungle:
0.23 until the new scene was open, 0.53 its files and scripts, 0.33 until it was drawn, 0.55 waiting for smooth
frames. The card brings 12 MB a second and wants 1 ms for every read; a place needs up to 28 MB of packed pictures and
models. So the only way to a short loading screen is to have read it before. What the background thread
(`anim/read_ahead.cpp`) does now, in this order:

| When | What | Where | The old way |
|---|---|---|---|
| from the program's start, 2 to 4 s | **all the small files of the chapter into memory**: scenes, property sets, chores, dialogs, skeletons, scripts - 2,800 files, 17 MB, packed again to 4.6. In the archives they lie scattered: each one cost a read and the unpacking of 64 KB for its 2, 9 ms, and a place asks for a hundred | `ResourceSystem::gather_small` (0099) | `small-files-off.txt` |
| at the title menu | what the places of the **newest saved game** and of the game's own save show, then the chapter's first place | `saved_places` in `src/app/next_places.cpp` (0100) | `next-places-off.txt` |
| in play, first | what the open place keeps hidden, then the actions of its people (as before) | 0043, 0065 | |
| in play, in between and after that | the **places that may come next**: the actions that their files and scripts name, their models and pictures, a few at a time. Which: the table `kWays` in `next_places.cpp` (from the automatic player's runs and the logs of plays on a Vita), the place before, and of a jungle all the others. The sea maps count as places | `Renderer::next_places`, `later_loads.cpp` (0100) | `next-places-off.txt` |
| in play, last | what of the places nearby does not fit into the graphics memory (40 MB of it stay free): read into the C heap **as it is packed**, 16 to 40 MB, the pieces used longest ago go first | `src/engine/file_pages.h` (0099), `Renderer::fetch_rest` | `file-pages-off.txt` |

What has been read is handed to the graphics chip by the main thread, and for a compressed picture that costs the Vita
14 ms a megabyte: the processor writes into memory that it does not cache. With 40 MB more of them per place that
would be a dropped frame every second or so, so the background thread does that too (`Renderer::begin_fill`,
`gfx_gl_texture_dxt_begin / _fill / _end`; pictures of 64 KB and more, at most 6 MB on their way; `fill-here.txt`).

And at the change itself: room first (8.9), then what is still missing on all cores, then three quick frames instead
of half a second of them (6.5).

Measured on a PC, the game program with reads as slow as the card's (12 MB a second and 1 ms each), nothing drawn,
graphics memory (93 + 57 MB) and heap as small as the Vita's; seconds from the ring's coming to its going, 8 s at each
place:

| Chapter | Loads | Before, mean | Now, mean | Places (before -> now) |
|---|---|---|---|---|
| 1, Launch | 22 | 1.8 s | **0.5 s** | docks 3.1 - 4.2 -> 0.4 - 2.0, jungle 1.0 - 1.6 -> 0.2 - 0.8, lab 2.1 -> 1.1, beach 1.9 -> 0.4, Voodoo Lady 1.7 -> 0.2 |
| 2, Siege | 18 | 1.7 s | **0.2 s** | jungle 0.9 - 3.1 -> 0.2 - 0.3, Spinner Cay 2.8 - 3.8 -> 0.2 - 0.6, Roe 1.4 -> 0.3, Isle of Ewe 1.0 -> 0.3, Boulder Beach 0.8 -> 0.2, Brillig 1.1 -> 0.2 |
| 3, Lair | 11 | 2.0 s | **0.6 s** | manatee, mouth and belly 1.5 - 3.8 -> 0.2 - 1.2, open sea 1.6 - 1.9 -> 0.2 - 0.8, ocean floor 1.6 -> 0.3, De Singe 2.7 -> 1.2 |
| 4, Trial | 23 | 1.5 s | **0.4 s** | jungle 0.7 - 2.1 -> 0.2 - 0.5, beach 1.5 - 3.2 -> 0.3 - 1.4, club 2.0 -> 0.5, courtroom 1.9 -> 0.5, docks 2.0 - 2.7 -> 0.2 - 1.0, lab 1.9 -> 1.0 |
| 5, Rise | 17 | 1.5 s | **0.3 s** | ocean floor 1.4 - 2.5 -> 0.2 - 0.5, crossroads 1.0 - 1.6 -> 0.2 - 0.4, raft 1.0 - 1.3 -> 0.2, club 1.6 - 2.3 -> 0.2 - 0.3, jail 1.2 -> 0.2, LeChuck's ship 3.7 -> 1.0 |

Together: 91 loads, 154 s before, 36 s now. No freeze in play over 70 ms with the new version (the old: 0.16 s in
chapter 1, 0.77 in 2, 0.15 in 3).

The processor there is some twenty times faster than the Vita's, so its share is missing: the Vita's scripts and scene
make up 80 million instructions at a change, 0.4 to 0.5 s. **Nothing of this has run on a Vita yet.** The log says
what to look for: "small files: ... in memory", "the next places: ... loaded in the background", "... more read into
memory as they are packed", "the archives' pages in memory: ...", "location change: freed n models and n pictures, n
MB".

Learned on the way:

- **Everything a place needs must be counted before room is made**, models and pictures: with things of three places
  in memory the docks' pictures found none, and only for a moment did the test program say so. `TOMI_VIDEO_SIM=93,57`
  and `TOMI_HEAP_SIM=280` (12.2) make the PC run out where the Vita would.
- **How much graphics memory is free is a dear question**: vitaGL's `vglMemFree` goes through every block. Once a
  second and before room is given up on, not in every frame (`Renderer::video_left`).
- A read of four bytes costs the Vita nearly as much as one of 4 KB, and newlib's `fread` reads 1 KB at a time.
- A new place in the game (another chapter, a cut scene's) wants its line in `kWays`; without one only the place
  before it is kept.

---

## 8.11 Where things stand (2026-12-31)

- **On the Vita, version 1.2** (2026-12-30, chapter 2 from Spinner Cay to the sea battle, 85 minutes in four runs),
  the last version with a log from there: **32 fps** on average, 0 script errors. **113 loading screens, 1.9 s on
  average**: the jungle's 90 took 1.5 s, the other 23 took 3.2 s, the longest 8.2 s (Spinner Cay). Outside loading,
  frames of 200 ms or more 0.7 a minute, of 500 ms 0.35, of 1 s and more four in all. C heap at the runs' ends 120 to
  128 MB, its area 138 to 178 of 200. **One crash**, on arriving at Spinner Cay (chapter 10.3).
- **Version 1.3** has the cure for that crash and all of patches 0096 to 0114: the loading of 8.10, parts out of the
  picture left out (8.8), the glow that is hidden by what stands before it (chapter 7.4, lesson 9). **It has not been
  measured on a Vita yet.** What to look at first in its log: the loading screens' lengths, the lines named in 8.10,
  "GPU sync" with a lamp in view.
- **Before that, play6** (the extended-memory build, played on 2026-12-23, 6.4 minutes) had a
  mean of 25.8 fps at the default 30, frames of 200 ms or more 4.2 a minute (6.3 before), of 500 ms
  0.2 (1.7) and of 1 s 0.2 (0.7); the longest freeze in play went from 7.1 to 1.7 s (the map's
  first opening, fixed since). Loading took 12-14 s for the beach and the dock instead of 46.
- **play8** (2026-12-24, 75 minutes on eboot 08f12314, which has everything in the last rows of 8.7:
  the picture fix and the GPU fence wait, the first words made ready in the background, the map and
  close look without the thrown-away answers, background loads, the game's saves prepared ahead, the
  kept draw list, the shorter loading screens): **115 loading screens of 1.5 to 6.0 s** (play6: 12-16 s);
  outside loading, frames of 200 ms or more 0.8 a minute, of 500 ms 0.1, of 1 s one; mean 30.1 fps
  (under 25 in 531 of 4,363 s); Frame Rate Auto goes to 30 and back to 60 after 3 - 6 s; 52 sound drift
  jumps in 75 minutes (play6: 3,023 in 6.4 minutes); no "the graphics chip refused", no crash dump.
  Still there: **two ~500 ms "GPU sync" frames** (518 ms and 494 ms; play7 had four in ten minutes),
  where the chip itself stands still, and under the loading screen the world copy took 25 - 60 ms a
  frame against ~3 ms after it (the PC does not show it). From minute 27 on, the freezes after a change
  of place of 8.9, fixed since (patch 0072).
- **play9** (2026-12-24, eboot f5654e18, with that fix): seconds at 7 to 12 fps at the beach (970 s) and the docks
  (1,148 s) after the oldest animations had been thrown away. The cause was the heap's one lock (8.7), the cure is
  patch 0078, with the smaller animations of patch 0076. **No play on the Vita has measured these yet**, nor the saves
  and the inventory of patches 0074 and 0075.
- **play11** (2026-12-27, the code of version 1.0; chapter 1 for 29 minutes, chapter 2 for about 1.5 hours in three runs): about
  30 to 35 fps on average, 0 script errors, no crash. Still long: frames of 1 to 3.7 s when a place opens ("idles", "idle
  apply" up to 2.4 s) and at some scenes' starts in chapter 2. C heap at the end of the last run 127 MB, its area 153 of 200.
- **On the PC** the automatic player took all five chapters to the credits, with version 1.2 and with 1.3.
- **Memory in play8**: C heap used 90 - 140 MB, the heap's area 143 MB at 466 s, 178 at 2,698 s, 182 at
  3,557 s and after (of 200), levelling off; at the end vitaGL RAM 70.7 MB, VRAM 0.0 MB. To watch in
  longer plays.
- **The PC's timers**, with all of it but patches 0096 and later (1 ms there is about 20 ms on the Vita): in 96
  minutes of play 69 updates over 2 ms and 15 over 3 ms, from no single cause; the drawing under 1.5 ms in 99 of 100
  frames. What still drops frames on the Vita should be the graphics chip, vitaGL or the memory card.
- **Still open**: one 1,086 ms frame in "scripts" just after the loading screen in jungle 5 (play6),
  while the background reader stood still; ~180-270 ms at a door click and at `ui_joymouse.scene`'s
  opening; 1.6 s at Winslow's cut-scene start (a cut-scene's first pose); whether the heap still
  fragments with the smaller animations; play8's two GPU stalls and the slow world copy under the loading screen;
  chapters 3 to 5 on the Vita (chapters 3 and 4 also have to decrypt every chunk they read).

---

Next: [9. Testing on the Vita](Testing-on-the-Vita)
