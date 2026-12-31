# 5. Checking against the real game

[Home](Home) · previous: [Reverse engineering](Reverse-engineering) · next: [Chapter 1 inside](Chapter-1-inside)

The single most useful idea in this project: **don't guess what the original does, ask it.** The
real PC game runs on the same PC, and a small proxy DLL turns it into a measuring instrument, "the
oracle". This page explains the oracle, the port's own test programs, the automatic player, how to
compare the two without fooling yourself, and the checks every change has to pass.

---

## 5.1 The oracle: a proxy `d3d9.dll`

### Why it works

`MonkeyIsland101.exe` (MSVC, 2011, no address randomisation) imports only `Direct3DCreate9` from
`d3d9.dll`. `d3d9.dll` is not a protected system DLL, so **a `d3d9.dll` placed next to the exe is
loaded instead of the system's**. The project's proxy forwards the real Direct3D calls and, before
the game starts, patches a few places in memory:

1. It checks bytes at three addresses. If the exe is not the expected one, it patches **nothing** and
   logs "not the expected exe". Since 42af98b it knows all five chapters' programs (the addresses of
   chapters 2 to 5 are the same).
2. It hooks the constructor every script-API function is registered through, so every API call goes
   through a small thunk that logs: name, arguments, results (or "yield"), the calling script file and
   line, the frame number, the thread and the nesting depth.
3. It replaces the C runtime's clock with a fixed date (2010-01-01 12:00 UTC; `TOMI_ORACLE_TIME`
   changes it), so `math.randomseed(os.time())` gives the same random numbers every run.
4. It hooks `Present` to count frames, take screenshots and run commands between frames.

Source: [`tests/oracle/d3d9_proxy/`](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/tests/oracle/d3d9_proxy/proxy.c)
(one C file). Build: `sh tests/oracle/d3d9_proxy/build.sh` (MSYS2 mingw32, 32-bit) →
`tmp/oracle/d3d9.dll`. **Nothing is installed:** removing the DLL restores the game; the files on disk
are never changed.

### Running it in the background

```
tools\run_oracle.cmd [script] [timeout s, default 1500]
sh tools/oracle_run.sh tests/oracle/<script>.txt <TAG> [seconds]
```

`run_oracle.cmd` copies the DLL in, starts the game with `TOMI_ORACLE_AUTO=<script>`, waits, removes
the DLL and moves the log to `tmp/oracle/`. `TOMI_GAME` gives the game's folder (default:
`pc\Tales of Monkey Island\Tales of Monkey Island 1` in the project) and `TOMI_ORACLE_OUT` the output
folder (default `tmp\oracle`). `oracle_run.sh` adds a watchdog (default 420 s; the real game sometimes
hangs at quit or while loading), kills leftovers, and prints the `"<TAG> ..."` result lines.

- **Only one oracle run at a time.** `oracle_run.sh` stops any running copy of the game before it
  starts, so two runs at once kill each other's game. Check
  `tasklist | grep MonkeyIsland101` first. Copy your pictures out of the shots folder right after the
  run; the next run can overwrite them.
- **Long runs need a longer watchdog.** The default limit stopped a run of the end cut-scene before
  its last part; it was run again through `run_oracle.cmd` with the limit raised to 900 s. A real game
  logging from a Lua thread every frame runs at only ~15 fps: give such runs ~1100 s.
- **Don't overwrite an existing oracle script.** Twice a new test was saved under the name of an
  existing one and the old one had to be restored. Check that a name is free before writing a probe.
- **The `offscreen` mode keeps the game out of the way**, so the PC stays usable during a run: window
  at (-6000, -6000), never activated, vsync off with a 60 fps cap, cursor/focus/keyboard grabs turned
  into no-ops, the window always told it is active.

### Oracle script lines (`tests/oracle/*.txt`, about 250 of them)

| Line | Effect |
|---|---|
| `offscreen` | run hidden (see above) |
| `timing` | log work per frame (Present to Present), Present time, draw calls |
| `<frame> <lua>` | run a Lua chunk on the main thread between frames |
| `shot <frame>` | save a screenshot |
| `trace <frame> <prim counts...>` | log every draw of that frame (`#D`); for listed draws also all shader constants (`#C`), the shaders, the textures, the vertex layout and first vertices (`#V`), sampler states (`#T`) |
| `snap <draw numbers...>` | save the render target **before** those draws (see the frame being built) |
| clears | logged as `#K` |

### Asking the real game questions

- Engine calls from a probe must go through `ThreadStart(...)`: running `Game_New()` directly from
  the hook ended the game. Use `1200 ThreadStart(Game_New)` and `ThreadStart(EngineQuit)`.
- To read values, pass them as a string to a harmless logged call:
  `AgentFind("TAG pos " .. tostring(...))`. The value appears in the log as the argument.
- A command line is cut at 511 characters and the log takes 512 lines of 512 characters: define
  helper functions once (after the Lua restart, around frame 1400), then call them.
- Experiments by script work well: brighten or turn off a light, hide an agent, stop a controller,
  attach a probe agent to a bone to read the bone's world position, push a camera
  (`CameraPush('cam_nav_dockFollow')`) and place Guybrush at a few spots.
- To see one effect's share of a frame, save the real game's picture **just before its first draw
  and just after its last** (the rain: `rainsnap.txt`), and in the port show and hide it.
- To name a real draw you don't recognise, match the proxy's saved textures against the archives'
  pictures. The proxy also saves mip levels 1–4 of each traced texture (`tex_<draw>_<stage>_L<n>.bin`).
- **Anything driven by a random idle differs between runs of the real game too** (ripples, glow
  balls, the rock island). Record the real game twice before calling such a difference a fault. The
  oracle fixes the clock, and the scripts seed their random numbers from it, so two oracle runs can
  agree by accident where normal play wouldn't.
- **The oracle's real game had subtitles turned off** ("Enable Subtitles" false in the preferences
  saved on the test machine). That is why no real shot shows subtitles, while the port (default on)
  shows them. Read the preferences before calling that a difference.
- **Align the random idles before comparing a camera** that an idle moves: the deck camera's bob
  follows LeChuck's idle, and two runs that start a dialog at different deck times look different
  until the idle's time is matched.
- **Sample often enough.** Recording every 0.1 s made a walk difference look like one jump at the
  stairs; recording every frame showed a steady two-frame lag gained in small steps at turns.
- Long first frames: the real game also stalls on a dialog's first frame (971 ms when taking the
  recipe) and its clock skips that time. Line up by events after the stall, not by frame number.
- `render_shot --scan` with `TOMI_SCAN_FROM=<frame>` draws only from that frame on, for bone logs of
  one stretch without drawing the whole opening.
- **The oracle itself changes the game a little**: its parked mouse makes the inventory tab slide out.
- **Each real part is drawn three times**: depth only (no colour written), colour, then alpha only.
  Only the colour pass tells you which shader program lights a part; name the program by matching
  its checksum against the data's programs ([Data formats](Data-formats), 3.7). An alpha-only pass
  with depth writes is the depth of field's, not some other effect's mask.
- `GetFrameNumber` / `EngineGetFrameNumber` exist for probe scripts (the game's own scripts don't
  use them); the port has them too, so the same probe runs in both.
- **Probe scripts by topic** (all in `tests/oracle/`):
  - the ship: `allitems.txt` / `allitems2.txt` (all 47 interactions: Guybrush's place, the camera and
    the mode at each one's start and end), `useplant.txt`, `usemintselaine.txt`, `usejacques.txt`
    (single interactions, every 6 frames), `deckmusic.txt` (the music controller after the opening),
    `rundeck.txt` (running speed), `deckcamfollow.txt` (the deck camera after the opening),
    `shippiratea.txt` and `lechuckidleclock.txt` (the ship's rocking and LeChuck's idle clock),
    `ropeelaine.txt`, `ropebottle.txt`, `ropebottle2.txt` (Elaine's rope), `swirlprobe.txt` and
    `swirlshots.txt` (LeChuck's voodoo swirl), `lechuckgreen.txt`, `lechuckgreen2.txt`,
    `handglow.txt` (LeChuck's green light and the glow on his hands);
  - looks: `dimshot.txt` / `dimtrace.txt` (the hotspot dim), `spectrace_deck.txt`,
    `spectrace_deckconst.txt`, `spectrace_beach.txt`, `spectrace_beachconst.txt` (every draw of a deck
    or beach frame and the chosen draws' shader constants), `glowballtrace.txt` and
    `combineslot.txt` (camera-facing matrices), `oceanmonkey.txt` / `oceantrace.txt` (the finale's
    sea plane);
  - the end cut-scene: `demoendshots.txt`, `demoendshots2.txt`, `demoendshots3.txt` (pictures, with
    the chore's time), `demoendcard.txt` (the logo card), `demoendtime.txt` (its clock),
    `demoendcam.txt`, `demoendlights.txt`, `demoendpose.txt`, `demoendguy.txt`, `demoendguynode.txt`,
    `demoendhold.txt`, `demoendwrist.txt`, `demoendbg.txt`, `demoendclouds.txt`; the credits
    (`creditsshot.txt`); the opening's pictures (`openingshots.txt`, `openingshots2.txt`);
  - Flotsam: a camera and frame of each location (`scene_dock.txt`, `scene_lab.txt`,
    `scene_voodoolady.txt`, `scene_finale.txt`, `scene_flotsamjungleday_1.txt`, `junglestart.txt`);
    the beach arrival (`beacharrivalshots.txt`, `beachlegs.txt`, `beachcam.txt`, `beachmarshall.txt`,
    `beachmarshallbones.txt`, `beachnipper.txt`); the flying paper (`paperbeach.txt`,
    `paperparent.txt`); the docks' follow camera (`dockfollow.txt`); which sounds survive a location
    change (`junglesound.txt`); a dialog at a location change (`endscenemid.txt`);
  - other: tap targets over a 48 × 24 grid (`pickmap.txt`), heads (`winslowlook.txt`,
    `winslowbg.txt`, `elaineheads.txt`, `lechuckheadall.txt`), the combine (`combine.txt`).

  Keep each line under 511 characters (`deckmusic.txt` had 513 at first).
- **Compare pictures taken at the same moment.** "The port's voodoo swirl covers more of the sky"
  came from two pictures where the real one had another camera. Measured (`swirlprobe.txt`), the
  swirl's scale (1.75, axis 1.5 / 1.69 / 1.35), parent and place were the port's exactly, and
  same-time pictures matched: no difference to fix.
- **Inside a long cut-scene, compare by the chore's own time** (`ControllerGetTime` on its
  controller), not by frame numbers. Under the proxy the real game does not run a steady 60 frames a
  second, so its "shot N" frames drifted 0-6 s against the chore. Matching by frame number once made
  the port's end cut-scene look ~15 s behind; measured by the chore's clock (`demoendtime.txt`) both
  start ~0.2 s after the call and then run exactly with the game clock.
- **Sample fast motions every frame.** LeChuck's wrist looked 0.4-0.8 m off at 29.3-29.8 s in samples
  15 frames apart; sampled every frame (`demoendwrist.txt`) the arm lift peaks at 29.64 s real and
  29.60 s port: 1-3 frames apart, no difference.
- **Time before a dialog can run differently in two real runs.** Elaine's swing in her conversation
  depends on the ship's rocking phase, which comes from LeChuck's 70 s idle; in one real run that
  idle's clock crawled for a while before the dialog (`lechuckidleclock.txt`), in another it did not.
  Align the idle before comparing anything it moves.
- **Port tests that tap or click can save the preferences.** A test of the title screen's flags
  saved a `prefs.prop` into the PC data's `Pack/saves` folder; delete such files after the test, or
  later runs start in another language.

### Comparing logs

The port writes the same log format: `TOMI_API_LOG=<file> script_run ...`.

```
python -I tools/oracle_log.py <log>                          # summary per function
python -I tools/oracle_diff.py <oracle.log> <port.log> [--after Game_New] [--ignore NAME] [--keep-timing]
```

`oracle_diff` matches calls **by order**, not by frame (the real game runs 60 fps, the port's tests
30), compares the n-th call of each function (numbers to 1e-5) and reports the first divergence.
**Run the port on the PC's own scripts** (`--pc <exe>`) for this; the iPad scripts are a different
touch interface and make the logs incomparable. Progress was measured as "functions with identical
call counts" (46 → 65 → 66) and "first 4,000 calls in the same order" (86.5 % → 94.6 %).

### Traps found with the oracle

- The game stops updating when its window is inactive → the proxy says "active".
- `Present` blocks for ever after ~360 frames when the window is on no monitor → vsync off + cap.
- The oracle's frame counter assumes 1/60 s per frame, but loading frames are much longer. So the
  real game *seemed* 0.5-1 s ahead of the port. It wasn't.
- A display change during a run gives `D3DERR_DEVICELOST`: run again.
- The proxy once used vtable slot 69 (SetSamplerState) instead of 68 (GetSamplerState) and disturbed
  the frame it was measuring.

## 5.2 The port's own test programs

> **Spoiler warning:** the part on the automatic player mentions puzzles and places of chapters 1 and 2.

All in `tests/`, built into `build/pc/`. Run from the data folder.

| Program | What it is for |
|---|---|
| `tomi.exe <data folder>` | the plain game program (same as the Vita's) |
| `play.exe` | windowed game with test options: `-x frame:lua`, `--new-game`, `-i` / `-I` inputs, `--shot frame:file`, `--quit frame`; F12 screenshot |
| `render_shot` | run headless to a frame and save a picture, or numbers (below) |
| `script_run` | the scripts headless: errors, unported API calls, sound recording, the automatic player (below) |
| `ttarch_check`, `lua_check`, `meta_check`, `meta_tree`, `walk_check`, `vox_check`, `pose_check`, `tex_compare`, `mesh_compare` | format and data checks |
| `load_many_check`, `later_loads_check` | every model and picture the same when loaded ahead, in the background, or plainly |
| `dxt_mips_check`, `dxt_store_check` | the compressed pictures' smaller sizes and their storage, byte for byte |
| `save_later_check`, `blocks_check`, `file_pages_check` | saved games on a slow card, the threads' small blocks, the archives' pages in memory (below) |

### `render_shot`

```
render_shot <data root> <archive>... [-f frames] [-x frame:lua]... [--scene name] [-o out.png]
            [--size WxH] [--texture name.d3dtx] [--scan N] [--bench F] [--snap] [--pc exe]
```

- `-f 4000 -x "300:Game_New()"`: start a new game at frame 300, picture at 4000.
- `--scan N`: every Nth frame, one line of numbers (camera, meshes, texts, missing textures, script
  errors, brightness, contrast, near-black share). `TOMI_SCAN_SAVE=<folder>` also saves the pictures.
- `--bench F`: frames F..end all updated and drawn at fixed 1/30 s steps; prints average timings.
  Repeatable CPU timing on the PC.
- `--snap`: draw from the drawing's copy of the world, as the game program does.
- `--texture name`: decode one texture to PNG (checks the decoders).
- **Without `--bench` or `--scan` it draws only the last frame.** A count of per-draw events from a
  plain run counts one frame. (This produced a wrong "407 slow visits" once.)
- **Scans are not repeatable run to run**: LeChuck's lip-synced face (frames ~4170-4620) and single
  pixels differ. Compare a scan only with another scan from the same run.
- **Pictures depend on the clock** (see 5.4): compare two builds rendered side by side within the same
  two minutes.
- **Finding stalls on the PC**: `TOMI_SLOW_FRAMES=25` prints every update or drawing over 25 ms (with
  `--bench` or `--scan`), and `TOMI_LATE_LOAD_LOG=1` prints each mesh or texture loaded after the
  read-ahead, i.e. at its first draw. The PC's long frames point at the Vita's (the recipe close-up:
  233 ms on the PC, 573 ms on the Vita). As a rule of thumb, 1 ms on the PC is about 20 ms on the
  Vita, and a million instructions of file parsing cost the Vita 7-9 ms.
- `pose_check -b all` prints every bone of a pose.

### `script_run`

```
script_run <data root> <archive>... [-s script.lua] [-f frames] [-x frame:lua]... [--fps n]
           [--pc exe] [-a out.wav] [-p] [-i frame:code:type:x:y]... [--saves folder]
           [--dump frame:file] [--decrypt dir] [--play tests/port/player.lua] [--mem]
```

- `-f 9000 -x "300:Game_New()"`: five minutes of game headless, with 0 script errors.
- `-a out.wav` records the whole sound mix deterministically: **byte-identical before and after**
  a refactor is the sound regression test. (`script_run` has no audio device: its mixer stands still,
  so sound timing and drift cannot be judged from it.) `-a -` mixes a whole chapter's sound without
  keeping it and says where it was cut off at full scale (patch 0071).
- `-i 4500:768:0:0.5:0.6` injects a left click (code 768, type 0 down) at 0.5, 0.6.
- `--dump frame:file` writes the world state, for save/load round trips.
- `script_run` uses the oracle's fixed clock, so its saves show the date `01/01/10 13:01:04`;
  `tomi.exe` takes the real one. It doesn't read `prefs.prop`, so its save slots always read
  "Unknown Location / Unknown Date".
- **Every menu page and button can be driven through the scripts**: Save & Load (slots, scrolling, an
  empty slot), New Game, Quit → No, every Settings button on its three pages, then a new game, the
  pause menu, a save into slot 2 and loading it back: 0 script errors. Slot 1 is the autosave and has
  no Save button, as the scripts mean. `TOMI_IMAP_LOG=1` lists every input map's events as they are
  read, which shows what a key or button is bound to.
- **Every interaction of a location can be run in a row**: `Game_RunSceneDialog` of each `use_`,
  `combine_` and `hint_` item, choices picked by a test thread, 90,000 frames. Flotsam's dock (52
  actions) and beach (40) all ran to their end with 0 script errors; the runs of the Voodoo Lady (16
  done) and the lab (5 done) were cut off and still need a full run.
- **`script_run` links only the engine library**, not the drawing one. A helper once put in the
  drawing library made it fail to link. Build every program, not just the game.

### The automatic player

`script_run --play tests/port/player.lua` plays **the whole of chapter 1, from a new game to the
credits**, in about two minutes headless, with clicks through the port's own picking (`TestInput`).
It ends with "THE CHAPTER IS WON" (at frame 176,370 of 30 per second at the time of writing) and must
show 0 script errors in 250,000 frames. It is the main end-to-end test:

- it found the five faults that made the chapter impossible to finish (the idols and the map's
  places could not be clicked, a crash at the finale's map, dead script handles after a view was
  opened again, an old location's chore holding the new Guybrush, a thread handle used twice);
- it saves at every step of the story (100 saves); each was loaded, saved again and compared part by
  part, and played on from;
- with `TOMI_POSE_CHECK=1` and every frame posed (nothing drawn), it reports each jump of a character
  between two frames, which is how the animation faults of 2026-12-23 were found (2,331 jumps before,
  1,547 after, the rest explained one by one: cuts, turns that are instant in the original too, the
  clips' own fast moves);
- it was also run under AddressSanitizer, UBSan and a thread checker (it found path finding reading
  freed memory).

**Chapter 2** has a player of its own on top: `--play tests/port/player.lua --play tests/port/player_2.lua`
plays it from New Game to the credits (135,000 updates, about 75 minutes of game). The player can also
start from a saved game (`-x "60:LoadGame('bot_108.save')"`). It clicks what a player could click, knows
the ways between the places and what the story needs next, writes what it does into the log (`BOT
<update> WANTS / DO / HOLDS / STORY`) and saves `bot_<n>.save` at every step. A chapter's own file adds
the places, the steps and the lines to say. `TestLogic()` lists the story's switches with their values,
`TestKeep(name [, value])` keeps something over a change of place.

**Chapters 3, 4 and 5** have players too (since 2026-12-25 and 2026-12-26), and each plays its chapter from New Game to
the credits on the PC with 0 script errors: `--play tests/port/player.lua --play tests/port/player_3.lua` for chapter 3,
and for chapters 4 and 5 `player_late.lua` (what the two share) in between:
`--play tests/port/player.lua --play tests/port/player_late.lua --play tests/port/player_4.lua` (or `player_5.lua`).

More ways to use it:

- **Every by-way of a place**: `tests/port/player_all.lua` tries everything that can be done where a
  saved game stands, one after the other (every object, every item on what has an answer to it, every
  way out, every line of every talk), then ends the run with `TestEnd()`. Chapter 2 from 74 saved
  games: 2,600 actions.
- **From every saved game to the end**: the surest test of saving. Copy one save into an empty folder,
  `--saves <folder>`, load it, let the player go on and count the runs that open `ui_credits.scene`.
  Loaded one after another in the same program they also show what one game leaves behind for the
  next (chapter 2.13).
- **`--dump` before and after**: besides agents and properties also the moved and swapped pictures,
  and each open place's floor with the pieces that are off.
- **Small programs of their own**: `save_later_check` (random saves, reads and deletions with a slow card: every answer
  as if each had been done at once), `blocks_check` (the threads' stores of small blocks: sizes, hand-over between
  threads, nobody writes into another's), `file_pages_check` (random reads of an archive against the plain file, with
  much memory left and with little).
- **The Vita's own allocator under the game on the PC.** glibc's malloc hides what newlib's does. Its source is one
  file, `newlib/libc/stdlib/_mallocr.c` in VitaSDK's newlib (GitHub); compiled into a small library with `malloc`,
  `free` and the rest as its names, a counter in each of its loops, and put before the C library with `LD_PRELOAD` -
  for the 32-bit `script_run` also the memory as on the Vita (`--mem n`).
- **A whole chapter beside the real game**: every place in turn in the real game and in the port, each real picture with
  the port's nearest one. Several drawing faults of chapters 3 and 5 were found that way. Since 2026-12-30 all five
  chapters have been through it, with their draw calls and conversations: 5.5.
- **The order of the draws**: the oracle's `tracestep <n>` repeats `trace` every n frames, `TOMI_LIST_BLENDED=1` lists
  the port's see-through parts; the two are compared pair by pair by their triangle counts.
- **The Vita's drawing on the PC**: `TOMI_LIKE_VITA=1` (patch 0109): its lighter shaders, only characters shine,
  half-size rain, the lite glow. Before that it took two switches together, `TOMI_SHADER_LITE=1 TOMI_NO_VND=1`; with
  the first alone the over-bright docks stayed hidden.
- **As little memory as the Vita has**: `TOMI_HEAP_SIM=n` (as if the C heap were n MB large; 280 is about the Vita's
  200, because a pointer on the PC is twice as long) and `TOMI_VIDEO_SIM=93,57` (its two kinds of graphics memory).

### The game's own code on the Vita's kind of processor

Since 2026-12-31, on Linux. `tests/arm/build.sh` builds `tomi` and `script_run` as ARM code, with the processor
options of the Vita's build, and `qemu-arm -cpu cortex-a9` runs them, 60 pictures a second in most places. The window,
the sound card and OpenGL are empty (`tests/arm/nothing.c`). Everything before the drawing calls is the real code:
loading, the helper threads, animation, lights, skinning, sorting, the sound's mixing.

What shows there and not in a PC program:

| | On the PC | There, as on the Vita |
|---|---|---|
| a float, a pair or a block of numbers read from an address that is no multiple of 4 (`vldr`, `ldrd`, `ldm`) | works | the program stops |
| `char` | has a sign | has none |
| a number too large for an `int`; a negative one made `unsigned` | nonsense; wraps round | the largest `int`; 0 |
| `size_t`, pointers | 64 bits | 32 bits |
| the NEON code | not in the program | runs |

What it cannot show: the Vita's own C library and its pthreads, vitaGL and the graphics chip, its memory and its speed.

Version 1.3 went through it before it was given out: the automatic player from New Game to the credits in all five
chapters (300,000 pictures each), and the game program through several places of each. 0 script errors, the same
places and as many warnings as on the PC. **Run it before every version that somebody is going to install.**

## 5.3 Comparing pictures and numbers without fooling yourself

These lessons cost the most time.

1. **Get the matching real frame from the oracle** before trusting a reference picture. A video still
   is from some moment; "too dark" against one turned out to match exactly when the oracle's frame at
   the same moment was used.
2. **Sync on an event, not a frame number.** Loading differs by about a second between runs; the
   real game's shot timing even varies ~2 s run to run against the opening's clock. Compare by the
   opening's clock or by **camera position** (`TOMI_SCAN_CAMPOS=1` + `tools/lightpairs_compare.py`
   pairs frames with the same camera agent, position within 0.05, clock within 3 s).
3. **Compare numbers, not impressions**: mean colour of a region, contrast, per-cell brightness over a
   4 × 8 grid, positions and forward vectors of bones (`tests/oracle/bonesweep.txt` +
   `tools/bonesweep_compare.py`), light intensities over time.
4. **Random things never match exactly**: idle speeds and start points, lightning flashes, the grate
   monkeys. Don't chase them.
5. **Isolate by removing**: don't draw an agent (`TOMI_SKIP_AGENTS`), a light (`TOMI_SKIP_LIGHTS`), a
   lightmap, a part — in the port, and the same in the real game by script.
6. **When a difference resists, snapshot the real frame mid-draw** (`snap`). A multi-day hunt for the
   haze over the rock island ended in one run: after the opaque pass the real rock looked like the
   port's; the haze came from three see-through mist meshes drawn later.
7. **Look for a second case.** A rule "pinned" by one real-game case can be wrong (the walk-idle rank
   of -3 was pinned by a case the opening chore itself explained). Look for a case that could prove
   the rule wrong.
8. **Two runs' screenshots are only comparable at the same moment.** "The Telltale card is blank with
   depth of field on" (Vita run r53d against r53) was a screenshot taken a few seconds later, at the
   end of the card's shot, as the camera turned to the sky; the subtitles under the next shots
   showed the time difference. Check what else in the picture tells you the moment.
9. **"The chapter can be finished" is not "it looks right".** The automatic player won the chapter
   while a character sat down at every choice and stood up at every line. Look at whole conversations
   as pictures too.

## 5.4 The regression gates

Before a change is committed:

- **Ten fixed frames, byte-identical before/after**: 600 1050 1500 1650 1770 2130 2600 3200 4000 4600
  of the PC opening. Known build-dependent pixels: (473, 502) at 2130, one pixel at 4000, LeChuck's
  face at 4600. When a change is *meant* to change them (the animation rework of 2026-12-23 changed
  1500-4600 by 0.04-1 % of the pixels; the docks' camera fix changed 4000 and 4600), the new pictures
  are checked by eye and against the oracle and become the gates from then on.
- **Hold the clock**: the scripts seed their random numbers with `os.time()`, which in a Lua number (a
  32-bit float) moves every 128 seconds. Two runs a few minutes apart differ in the hair and the idles
  (up to 15,000 pixels at 2130), whatever the build. On Linux a two-line library that fixes `time()`
  (`LD_PRELOAD`) does it; without one, render "before" and "after" side by side within the same two
  minutes.
- Since patch 0076 (rotations in 16 bits) the ten frames differ from older ones at edges, by up to 25,000 pixels of a
  hair's breadth. Compare with `TOMI_KEYS_EXACT=1` (the same to the last bit), or take new reference pictures.
- `script_run` 0 script errors over 9000 frames; `lua_check` 100/100; all `meta_check` file types.
- **The automatic player**: "THE CHAPTER IS WON", 0 script errors in 250,000 frames (5.2).
- `load_many_check` and `later_loads_check`: every model and picture the same read ahead, in the
  background and read plainly.
- Before a version goes out: the game's own code on the Vita's kind of processor (5.2), the memory checker and the
  thread checker through several places of each chapter.
- Sound: `script_run -a` byte-identical.
- For caches: run both paths and compare on every reuse (`TOMI_PROP_MEMO_CHECK=1`,
  `TOMI_INHERIT_CHECK=1`, `TOMI_SAVE_CHECK=1`, `TOMI_SNAP_CHECK=1` over 4800 frames). **Test the
  checker too**: `TOMI_SNAP_SKIP_VALUES` makes the copy skip values on purpose, and the check must
  catch it.
- For changes to the drawing's work: a small library between the program and OpenGL turns everything
  each draw call would draw with into a number; over the whole chapter (about 186,000 frames) the
  numbers must be the same before and after.
- For performance changes on the PC: `render_shot --bench`, alternating old and new builds, three
  pairs; or count instructions per frame.
- Build the PC and the Vita program (and all test programs: `script_run` links less than the game).
  Read the build's own output to be sure it really ran.
- A change to the location change (scene closing, freeing memory): also run each location from the
  title menu or the deck (`Game_EndScene('Beach')`, `Dock`, `VoodooLady`, `Lab`,
  `FlotsamJungleDay_1`, `Finale`, or the Go To row) with 0 script errors; the opening never changes
  location, so the ten frames don't see it.

### Another chapter's original on Linux

> **Spoiler warning:** this part names a story moment of chapter 2.

Chapter 2's real program also runs without a graphics chip: Wine on a virtual screen (Xvfb), Mesa's
software drawing (`LIBGL_ALWAYS_SOFTWARE=1`, llvmpipe), in a folder of its own with a copy of the
game's files. Films of that screen (ffmpeg, a few pictures a second) settled how animations place
people at the loss of the hand. For what is where at a moment of a scene that is quicker than the
oracle; for when, use the oracle, since this one runs with long frames. Pictures and films stay out of
git like all game data.

**Its sound can be recorded too** (PulseAudio with a null sink, `parec` from its monitor). Which sound
is played when and how loud is found by laying each sound file over the recording (cross-correlation
of both, whitened): a sharp peak is the sound's start to the sample, its height the loudness. The same
done with the port's own `-a` recording gives the two side by side; the long frames shift the
original's times by up to 0.2 s, the loudness is exact to 2 %.

**It can be steered with a script of one's own** (chapter 2, 2026-12-27): the original reads an encoded script beside its
archives in place of the archive's (`legal.lenc`, in a test copy of the game only). From there
`Game_EndScene('SpinnerIsland')` goes to any place, and holding `ChorePlayAndWait` gives a quiet page for sound tests. Traps:
a change of place ends the script's threads; the game's numbers are floats, so `os.time() + 3` equals `os.time()`: wait with
`Sleep(3)`.

### A clean "before" build

Build "before" in a separate **git worktree** with its own build folder (for example `tmp/wt` and
`tmp/wt/build`). Trap: **new, untracked files must be copied into the worktree**, or CMake's
reconfigure fails silently and the "after" build is really the old one. This happened once and gave a
meaningless A/B. Likewise, a working folder with unfinished edits in it can crash where a clean copy
of the same commit does not: compare and install only from a clean copy. For snapshot builds made
with `git archive`, see [Testing on the Vita](Testing-on-the-Vita) (9.4: extract with `tar -m`).

## 5.5 Both games side by side, chapter by chapter (2026-12-30)

> **Spoiler warning:** names places and characters of all five chapters.

All five chapters of the original ran on Linux (Wine, no graphics chip) and were led through the same places as the
port, by the same script. That found some forty differences that nobody had reported, because hardly one looks like a
fault without the original beside it. What they were is in [Chapter 1 inside](Chapter-1-inside), 6.14; the rules
behind them in [How Telltale Tool works](How-Telltale-Tool-works), 2.7, 2.9 and 2.12. The scripts for it are not in
the repository yet.

- **The tour**, a script and a list of places: each row has a scene, its script and the story's switches as the
  automatic player's saved game has them. The script opens the place, waits until the player could act, goes through
  all of the place's cameras and keeps a picture of each. 1,519 pictures, both games. A row can also ask questions:
  where every agent stands, which lights are on, what a scene does second by second.
- **The draw calls**: a `d3d9.dll` between the game and Wine's writes down every draw of the pictures that are kept:
  triangles, pictures (by a checksum of their first 4 KB, so they have names), blending, depth, culling, the shaders'
  numbers. The port writes the same for its own. Scripts lay both lists over each other: some 180,000 draws, compared
  in depth, blending, culling, order, pictures, lights and the lamps' reach. What was left over was a rule not known
  yet, each time.
- **The conversations**: a click on each person who can be talked to, then always the line chosen least so far. Each
  change of the camera, the spoken line, the moods, what is shown and which lamps are on is written down with its
  time. 36 conversations, 559 camera cuts and 711 changes of mood: the same in both, but for a greeting that is drawn
  by lot and for one picture of the walking camera that the original shows before the choices. What did differ was how
  long a mood lasts (2.7).
- **Trying a rule out**: change *one* thing in the original at a quiet place (a lamp's distances, a thing's layer, a
  priority) and look at what changes in its draws. All the numbers in chapters 2.7, 2.9 and 2.12 that say "tried" or
  "measured" come from this.

**Look at old beside new as well.** Chapter 1 had been held against the original long before, so at first it was only
compared with the state before these changes. Two things came up: LeChuck's eyes had just become dull by a change made
for chapter 3, and De Singe's lab looked the same before and after, but not like the original: its cameras had been
wrong since the beginning. Nobody had seen that, because the lab was only ever looked at without its original.

Traps: the original seeds its idles by the clock, so arms and faces differ from picture to picture; it runs at 5 to 10
pictures a second here, so its times are coarse; `ControllerFind` finds a chore only while it plays;
`Game_RunSceneDialog` and `Dialog_Run` start no conversation from outside, a click does (`Game_OnMouseL`,
`Game_OnMouseLUp`); on a place's first pictures the light may still be fading in.
