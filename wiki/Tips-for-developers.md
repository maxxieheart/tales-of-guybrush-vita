# 11. Tips for developers

[Home](Home) · previous: [Mistakes and lessons](Mistakes-and-lessons) · next: [Switches reference](Switches-reference)

A practical checklist for anyone picking the port up: before starting, while working out what the
original does, while changing code, while optimising and measuring on the Vita, and the open threads.
Short on purpose; each point links to the page that explains it.

---

## 11.1 Before you start

- [ ] Read the repository's
      [README](https://github.com/maxxieheart/tales-of-guybrush-vita#readme), the latest sections of
      [`RECON.md`](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/RECON.md) (the
      working log) and [Vita performance](Vita-performance)'s "where the time is now".
- [ ] Build both the PC and the Vita program ([How this port was made](How-this-port-was-made), 1.6),
      and the port's vitaGL (`tools/vita/build_vitagl.sh`) for the Vita.
- [ ] Know the rules ([How this port was made](How-this-port-was-made), 1.4): no game data or
      original code in git; everything extracted stays in `tmp/`.
- [ ] Most bugs can be reproduced on the PC build first, which is much faster than the Vita.
- [ ] If you run more than one Ghidra job at a time, copy the project and set `TOMI_GHIDRA_PROJECT`.

## 11.2 When working out what the original does

- Look up the iPad symbol names first, then decompile; check float/bool arguments and flag constants in
  the disassembly ([Reverse engineering](Reverse-engineering), 4.3).
- For any file format, read the class table, not the extension.
- For behaviour, **ask the real game**: a probe script through the oracle
  ([Checking against the real game](Checking-against-the-real-game)). Engine calls through
  `ThreadStart`; lines under 511 characters.
- For a visual difference that resists: `trace` the draw and `snap` the frame mid-draw in the real
  game.
- Compare by the opening's clock or camera position, never by frame number. Random idles and
  lightning never match exactly; record the real game twice.
- When a rule is pinned by one real-game case, look for a second. When a third exception turns up,
  doubt the rule.
- **One oracle run at a time**: check `tasklist | grep MonkeyIsland101` first, copy the shots out right
  after the run, give long runs a longer watchdog (900-1100 s), and never reuse an existing script's
  name.
- In a cut-scene compare by the chore's own time (`ControllerGetTime`), not by frame number; sample
  fast motions every frame.
- To name the shader program a real draw used, match its checksum against the data's programs
  ([Data formats](Data-formats), 3.7).
- Something missing on screen? Check for an unported script function first (the log names each
  stub's first use), then whether every argument of the functions involved is used, and read every
  flag bit and every count of the data involved.

## 11.3 When changing code

- **Put every behaviour change behind a `TOMI_...` switch that restores the old way.** It makes A/B
  one environment variable (or one switch file on the Vita); list it in the
  [Switches reference](Switches-reference).
- Run the regression gates ([Checking against the real game](Checking-against-the-real-game), 5.4):
  ten fixed PC frames byte-identical (rendered side by side within the same two minutes: the clock
  matters), 0 script errors, the automatic player winning the chapter, the sound WAV identical, the
  cache checks.
- For a new cache: compute both ways on every reuse once, and test that the checker catches a missing
  case.
- If the drawing reads a new field, **the world copy must copy it**
  ([Porting to the PS Vita](Porting-to-the-PS-Vita), 7.6).
- Never use a memory address as a handle that outlives its object; never keep a reference into a
  vector you are adding to. Play the chapter under AddressSanitizer after changes of this kind.
- Put debug lines on lines of their own. Compute CRC constants on first use.
- **Build for the Vita too** before calling a change done (the Vita compiler is stricter), with
  `cmake` on the `PATH`, and read the build's own output to be sure it ran. A change to a shared
  header (for example `world.h`) needs a whole rebuild.
- **Before every version for the Vita, run the game's own code on the Vita's kind of processor**
  (`tests/arm/build.sh`, `qemu-arm`; [Checking against the real game](Checking-against-the-real-game), 5.2): New Game
  to the credits in all five chapters, on any Linux PC. It shows crooked addresses, `char` without a sign and 32-bit
  sizes, which the PC forgives. Then compare the system functions the program asks for with the last version's
  ([Porting to the PS Vita](Porting-to-the-PS-Vita), 7.2).
- No `<sstream>`, `<iostream>`, `<fstream>` or `<regex>` in code that the Vita links (0.4 MB of program for one line).
- Before fixing something listed as open, **check `RECON.md` and the recent commits**: someone may
  already have fixed it (a duplicate dialog stop crashed the game).
- Keep an eye on the drive's free space; clear old worktrees, build folders and shots.
- Small commits with a plain description: what was wrong, why, how it was checked, with numbers.
- Write what you did and found in `RECON.md`.

## 11.4 When optimising for the Vita

- Know the conversion: **1 ms on the PC is about 20 ms on the Vita**, and a million instructions of
  file parsing cost the Vita 7-9 ms. Counting instructions per frame on the PC is a repeatable way to
  compare two builds.
- **Don't do work in the frame that first needs it.** Reading, parsing, unpacking, saving and
  pre-computing all caused hitches of 0.15-1.7 s; the cure each time was to do it while loading, on
  the background thread, or a little each frame ([Vita performance](Vita-performance)).
- **Work out only what changed.** Of ~460 parts in view at the docks only ~40 differ from the frame
  before; keeping the rest cut the drawing's work about three times on the PC.
- Count what each path does before changing it (fine timers, counters). If moving code moves the time,
  it's memory, not code.
- Anything per frame per agent that allocates, builds strings or looks up keys by name is expensive:
  keep it per scene and rebuild only when the agent list or property structure changes. A new property
  set that nobody inherits from must not throw away anyone else's remembered answers.
- Never put `discard` in a shader used by opaque draws. Use `int(floor(x + 0.5))` for float-to-int.
- Any change to GPU ordering or uploads: **test on the Vita**, not only the PC. Look at the answers of
  the library's calls: the graphics chip refuses some copies without a word.
- Keep each draw's uniform set small: vitaGL sends a program's whole set with every draw. Use shader
  variants that declare only what the draw uses, and send only values that differ.
- Look for objects that **share a model** (ships, barrels, domes): a per-part cache that remembers one
  agent misses every time.
- Measure the deck shot (t0+32..46 s) separately from the whole opening; it is the slowest stretch
  of the opening. Flotsam's beach is slower still and limited by the graphics chip, not the CPU.
- On the PC, `TOMI_SLOW_FRAMES` and `TOMI_LATE_LOAD_LOG` find most stalls before a Vita run does.
- Full-screen cut-out layers need the plain cut-out shader, not the full one
  ([Porting to the PS Vita](Porting-to-the-PS-Vita)).
- In threaded code: a waiting job must never run a job that depends on it. Threads that use the C++ library's waits
  must be pthreads on the Vita: one made with `sceKernelCreateThread` may lock a `std::mutex`, but never wait on a
  condition variable, a `std::future` or a join. A `static` inside a function hides such a wait; the port has its own
  lock for those since version 1.3 ([Mistakes and lessons](Mistakes-and-lessons), 10.3).
- **A loading screen is short when there is nothing left to load.** What a place needs is known while the player is
  still at the one before ([Vita performance](Vita-performance#810-loading-what-is-read-when), 8.10). A new place
  needs its line in `kWays`.
- **There is no free core.** The posing helpers and the game update share cores 1-2 while the main
  core draws, and the sound thread has the highest priority on core 2; moving drawing work to the
  helpers made it slower on the Vita (4.3 against 2.2 ms).
- For memory, read the heap's **area** against its limit (200 MB with the extended memory, 136 MB
  without), not only what is in use: the heap fragments over long play.

## 11.5 When measuring on the Vita

- [ ] Try it in Vita3K first where it can show the problem (memory, crashes, start-up;
      [Testing on the Vita](Testing-on-the-Vita), 9.9), knowing what Vita3K cannot show.
- [ ] Build from a clean worktree or a `tar -m` snapshot, install, and verify by sha256
      ([Testing on the Vita](Testing-on-the-Vita), 9.4). Keep that build folder: its `tomi_game`
      reads a crash dump.
- [ ] `ps` before every step; stop if another app is open.
- [ ] Look at the log's third line: is it the version and the build time that you installed?
- [ ] Check no switch files are left in `ux0:data/tomi_pc/` (the log lists those it found).
- [ ] Keep-awake as found; never the timed form.
- [ ] Align fps to the loading screen's end; compare like with like (the same stretch, the same
      settings, a plain run and a fine-timer run per build).
- [ ] Re-run before chasing a single long frame.
- [ ] Don't trust a split screenshot; watch a run on the screen with `NOSHOT=1`.
- [ ] Copy `log.txt` and `log-previous.txt` off the Vita before the next install.
- [ ] Record in `RECON.md`: run name, commit, sha256 prefix, fps windows, ms per part, long frames,
      drift jumps, what the pictures showed.

## 11.6 Explaining the work

- Write for someone who has not seen the code: plain words first, then the exact details (addresses,
  file names, switches, numbers).
- Say what was checked and how, and what was **not** checked yet (for example "not run on a Vita
  yet"). Many changes below are checked on the PC only.

## 11.7 Open threads to pick up

> **Spoiler warning:** names places, puzzles and scenes of several chapters.

As of 2026-12-31:

- **Version 1.3 on a Vita.** Nobody has reported from there yet. Is the crash on arriving at Spinner Cay gone? How
  long are the loading screens now ([Vita performance](Vita-performance), 8.10 and 8.11, with the numbers of version
  1.2 beside them)? What does the glow cost that is hidden by what stands before it, and is the frame rate at least
  that of 1.2? Do the hints speak of the touch screen and the stick? If something looks wrong there that is right on
  the PC, try these one at a time: `glow-through.txt`, `forced-no-depth.txt`, `draw-whole.txt`; if it is slower,
  `glow-through.txt`, then `old-heights.txt` together with `pose-from-rest.txt` ([Switches
  reference](Switches-reference)). In a long play look again at the minutes after each change of place, from the log's
  end as well as its start.
- **Chapters 2 to 5 on the real Vita** ([Chapter 1 inside](Chapter-1-inside), 6.10 to 6.13): chapter 2 has been played
  there for about three hours, as far as the sea battle; of 3 to 5 no play is recorded. First: does each chapter
  start, does Quit go back to the choice? Then speed and memory in each chapter's heaviest places, and the loading of
  chapters 3 and 4, whose archives are decrypted as they are read.
- **Version 1.1's camera cuts and voices** (patches 0085 to 0090): look on the Vita at the end of chapter 1 (Winslow in
  the crow's nest and at the wheel), LeChuck's entrance in chapter 2, and the manatees' voices and the opening of the sea
  floor in chapter 3 (268 KB of `french.langdb` are read there; the log says "manatees: 86 lines take another line's
  recording").
- **Version 1.2's sounds** (patches 0092, 0093): listen on the Vita to music and voices in the merfolk leader's room (chapter
  2), and for sounds that are missing. Look at how long chapter 1 takes to start, since it opens chapter 2's picture archive
  too (log: "the sword's reflection: from chapter 2").
- **Against the real game:** is the dock's own camera seen for a moment while the sailing scene of chapter 1 fades
  out? Is Morgan silent in chapter 3's finale? The small differences left at the end of [Chapter 1
  inside](Chapter-1-inside), 6.14.
- **CIRCLE after loading a saved game**: no cause found; a log of build 9bbec58d or later has lines for it.
- **What still drops frames** should be the graphics chip, vitaGL or the memory card: on the PC, 96
  minutes of play had only 69 updates over 2 ms and no single cause.
- **60 fps** ([Vita performance](Vita-performance)): cheaper draw-list building, collect and submit.
  The next big step looked at is handing the draws to the chip directly through GXM (estimated ~6 ms
  saved). Step 1 is done: `render/gxm_direct` reads what vitaGL compiled for each renderer variant
  through the port's vitaGL hooks; nothing draws through it yet.
- **Finished drawing programs instead of a compiler on the console** (an idea, tried on a PC only).
  [vita-shaderc](https://github.com/nas-t/vita-shaderc) (MIT, first published on 2026-12-27) translates GLSL into the
  format of the Vita's graphics chip. On 2026-12-31 it was given the port's own shaders: all 42 (21 pairs) were
  translated, and in that project's software model of the chip each one gave the same results as its source, for 200
  random inputs. vitaGL loads such files (`vglShaderGxpBinary`). It could make `libshacccg.suprx` unnecessary for this
  game and shorten the first start after an update by the time the console compiles, about half a minute. Before that:
  the loading screens, the choice of the chapter and the frame counter still draw with OpenGL's fixed functions
  (`gfx_gl_draw_quad`), for which vitaGL needs Sony's compiler; and in the three scene programs with `discard` the
  pictures for the shine and the reflection have to be read before the branch, not behind it, because that has stopped
  the chip there. How fast the results draw beside Sony's is not known.
- **Flotsam's beach on the Vita**: the specular (~22 of 38 ms of GPU) is on characters only; measure
  the beach again with that, the vertex ranges and light-set cache, the lite glow and the
  Performance resolution (720 × 408).
- **Memory**: the C heap fragments over long play; the crash is stopped (a picture that finds no room is skipped) but
  the gaps are not, and a skipped picture is simply not drawn. Watch the log's "memory now" lines. In version 1.2's
  plays of chapter 2 it stood at 120 to 128 MB at the end, its area at 138 to 178 of 200. Version 1.3 keeps up to 40
  MB of packed files there as well, and gives them back when room is needed: to be watched.
- **The memory and thread checkers** have run on version 1.3's code through several places of each chapter: no
  finding, but for an old one in the PC's sound output (`plat_audio_sdl.c`). Whole chapters under them were last run
  with earlier versions.
- **The walk after a turn**: the port's step is up to 0.15 s behind the real one's (the original's
  previous-frame transform). And after a click Guybrush sets off about 0.3 s later in the original.
- **1,086 ms in "scripts"** once, just after arriving in jungle 5 on the Vita, with nothing known that
  takes that long.
- **An idol of the jungle after loading a game saved next to it** needed a call the scripts leave out;
  it may be the original's own fault (the oracle could tell: save next to an idol, load, click it).
- **"Text Background" boxes**: whether real words get a margin; whether the inventory's rolled edge
  is darkened in the original too.
- Run every Voodoo Lady and lab action in a row (the earlier run was cut off).
- The hotspot dim's strength: the real game draws it as a blended overlay, and its usable objects
  stand out less ([How Telltale Tool works](How-Telltale-Tool-works)). By default the hotspot key now
  shows names instead (also the place names on the island's map), so this matters only with
  `PortDimHotspots`.
- ~~The glowing cutlass at 43.8 s of the end cut-scene~~: it is there (looked at again with patch 0070).
- The deck barrels' catch-all PC program with an ambient texture; the sky clouds' blend of two chores;
  the gameplay sky's green streaks (not yet compared at the same chore time).
- Whether CROSS should use the nearest object in front of Guybrush when walking with the stick (a
  design choice, not a fidelity question).
- Fidelity: LeChuck at 79 s, one glow ball's colour value, the deck after the opening in more detail
  ([Chapter 1 inside](Chapter-1-inside), 6.8).
- A Vita check of things so far seen only on the PC: specular highlights, the coffin's reflection,
  Guybrush's cheek, `prefs.prop`, Quit, save dates, the menus' d-pad, and the Telltale card with
  depth of field on.
- To check that every interaction still runs after a change: the automatic player and the
  `Game_RunSceneDialog` runs ([Checking against the real game](Checking-against-the-real-game), 5.2);
  to compare them with the real game, the oracle's `allitems.txt` / `allitems2.txt`.

Solved since the last list: the engine's own heights for idles, moods and triggers (measured, chapter 2.7), chapter
4's places and all others against the real game, poses and look-ats compared in pictures (chapter 6.14), the names on
the sea maps. Solved before: chapters 3 to 5 on the PC with their encrypted archives and automatic players, the
over-bright docks on the Vita, the idols' wheels and the weather vane; the finale's dark horizon (a part's own ambient
colour), the voodoo swirl's size (it matched), the deck's music, the "blank" Telltale card (screenshot timing), the
docks' broken pictures, the half-second freezes, the endless monkey calls, the docks' follow camera.
