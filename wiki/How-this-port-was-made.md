# 1. How this port was made

[Home](Home) · next: [How Telltale Tool works](How-Telltale-Tool-works)

What the port is, how it approaches the problem, the rules it follows, where things are in the
repository, and how far it has got.

---

## 1.1 What it is

An **unofficial, non-commercial port of Telltale's *Tales of Monkey Island* (2009) to the
PS Vita**: chapter 1 first, chapter 2 since 2026-12-24, chapters 3 to 5 since 2026-12-26. It is not an emulator and not a recompilation. It is a **readable C++ rewrite of the
engine** (Telltale Tool, "T3 Trunk") that runs **the game's own Lua scripts and data unchanged**. A PC
build of the same program is used to develop and test.

The game files are not in the repository. Players supply their own copy (the PC release, for example
from GOG); the port reads it.

## 1.2 The approach in four lines

1. **The iPad build's symbol table is the map.** Its 28,606 named functions tell what the engine
   does and what everything is called ([Reverse engineering](Reverse-engineering)).
2. **Rewrite, don't copy.** Each module is written fresh in readable C++ and names the original
   functions it replaces.
3. **The game's scripts run unchanged.** If the engine behaves like the original, the game does too.
4. **The real PC game is the judge.** Through a proxy DLL it reports every script call, value and draw,
   and the port is compared with it ([Checking against the real game](Checking-against-the-real-game)).

Quirks of the original are kept and documented, never "fixed" silently.

## 1.3 Short history

| When (2026) | What |
|---|---|
| Dec 8 | Phase 0: tools, Ghidra project, archive and meta readers; the iPad data read first |
| Dec 8-9 | Phase 1: every chapter 1 file readable; the opening runs headless without script errors; the oracle built |
| Dec 9-10 | Phase 2: walking, dialogs, subtitles, voices, sound, cameras, meshes, the first pictures; menus, inventory, the Vita app; animation mixing, lip sync, moods |
| Dec 10 | The PC release's look was chosen: the port learned to read the PC data |
| Dec 12 | First runs on the real Vita (6 fps in the opening); the GPU rounding bug |
| Dec 12-14 | Fidelity hunts against the real game (lighting, rain, mist, look-at); speed to ~27 fps |
| Dec 14-15 | The Wii version studied, and run in Dolphin |
| Dec 15-16 | Speed to ~52 fps in the opening; loading screen, subtitle paging, sound fixes; the update moved to its own thread |
| Dec 17 | All 47 interactions on the ship match the real game; Flotsam opens; specular highlights, languages, the menus driven end to end |
| Dec 20-21 | Out-of-memory crashes on the Vita fixed in steps; the end cut-scene matches the real one; the title screen's language flags; a Resolution setting |
| Dec 22 | The Vita asks for its extended memory (365 MB instead of 256); an automatic player plays chapter 1 from a new game to the credits and found the last five blockers; loading on all cores |
| Dec 23 | Animations reworked (keys counted at every moment, three idles, script priorities); the broken pictures at the docks traced to copies the graphics chip refused; the half-second freezes; saving and loading checked; the game's fades |
| Dec 24 | Models, pictures, talks and saves prepared in the background instead of in the frame; the drawing works out only what changed; shorter loading screens; place names on the island's map; a 75-minute play on the Vita and the freezes it showed after changes of place; **chapter 2** plays from New Game to the credits on the PC; the choice of the chapter at the start; an installer for players; saves, inventory and memory without freezes (patches 0074-0079) |
| Dec 25-26 | **Chapters 3, 4 and 5** play from New Game to their credits on the PC; encrypted archives read; lights chosen for each part and see-through parts ordered as the PC game does; the idols' wheels and the weather vane (patches 0080-0082); all five chapters in one Vita build and in the installer |
| Dec 27 | The hidden content of all five chapters written down; lines that borrow a recording, Morgan's shouts and the manatees' voices; 36 scenes have their own cameras back (patches 0085-0090); version 1.1. One of each sound is heard, as in the original; two files the game lacks repaired; L names the places on the maps of chapters 2 and 5 (patches 0092-0095); version 1.2 |

The day-by-day detail is in
[`RECON.md`](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/RECON.md), the
project's working log.

## 1.4 The rules the port follows

- **No game data, original code, decompiled code or anything extracted from the game in git.** (The one exception: three generated tables with the names and layouts of the engine's data types and script functions, which the port needs to read the files.)
  Extracted files, decrypted scripts, dumps, disassembly and screenshots stay in `tmp/` (git-ignored).
  Telltale Editor and similar community projects were used as reference only; no code was copied.
- **Keep the original's behaviour**, document its quirks, and mark the port's own additions as such.
- **Every behaviour change sits behind a `TOMI_...` switch** that restores the old way, so a change
  can be compared on one build ([Switches reference](Switches-reference)).
- **Check every change against the original**: the oracle for game logic, pictures of the real game
  for looks, and the regression gates
  ([Checking against the real game](Checking-against-the-real-game), 5.4).
- **Confirm on the real Vita** before calling something fixed; the emulator hides some faults and has
  others of its own ([Testing on the Vita](Testing-on-the-Vita)).
- **Write down why**: each fix is described in `RECON.md` with what was wrong, why, how it was checked,
  and the numbers.

## 1.5 Where things are

| Folder | What |
|---|---|
| `src/engine/` | the engine rewrite (portable C++17; only `src/platform/platform.h` touches the OS) |
| `src/engine/meta/` | meta-stream reader and the schema (`meta_schema.inc`, `meta_schema_pc.inc`) |
| `src/engine/script/` | the script manager and the API |
| `src/engine/scene/` | scenes, agents, triggers, footsteps, styles, the world copy |
| `src/engine/anim/` | poses, the mixer, look-at, the background read-ahead |
| `src/engine/render/` | the renderer, text, glow, loading ahead and in the background |
| `src/engine/sound/`, `dialog/`, `input/`, `props/`, `save/` | as named |
| `src/app/` | the game program (`game_main.cpp`), loading screen, fps overlay, update worker |
| `src/platform/` | PC (SDL2 + OpenGL) and Vita (VitaSDK + vitaGL) layers, adapted from an earlier port's platform layer |
| `src/lua/`, `src/speex/` | Lua 5.1.4 with Telltale's changes; the Speex decoder |
| `tests/` | `render_shot`, `script_run`, `play`, checks; `tests/oracle/` the proxy DLL and its scripts; `tests/port/player.lua` the automatic player |
| `tools/` | Python format readers, survey tools, Ghidra scripts, Vita scripts (`tools/vita/`, including the vitaGL patch), comparers |
| `docs/` | design notes |
| git-ignored | `disc/` (iPad data), `pc/` (PC game), `exe/`, `ghidra/`, `out/`, `build/`, `tmp/`, `third_party/` |

Design notes in the repository:
[formats](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/docs/formats.md),
[script system](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/docs/script-system.md),
[Lua VM](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/docs/lua-vm.md),
[script API](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/docs/script-api.md),
[original renderer](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/docs/renderer-original.md),
[original animation](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/docs/animation-original.md),
[verification](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/docs/verification.md),
[oracle how-to](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/docs/oracle-howto.md),
[frame snapshot](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/docs/frame-snapshot.md),
[Vita testing](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/docs/vita-testing.md),
[plan](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/docs/plan.md),
[architecture](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/docs/port-architecture.md).

## 1.6 Building and running (quick reference)

On Windows, in an MSYS2 UCRT64 or Git Bash shell, from the project folder:

```bash
export PATH=/c/msys64/ucrt64/bin:$PATH
cmake -S . -B build/pc -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build/pc
VITASDK=/c/vitasdk cmake -S . -B build/vita -G Ninja -DTOMI_PLATFORM=vita -DCMAKE_BUILD_TYPE=Release
cmake --build build/vita
```

The Vita build links the port's own vitaGL, built by `tools/vita/build_vitagl.sh` (a fixed vitaGL
version plus `tools/vita/vitagl_tomi.patch`); `TOMI_VITAGL_LIB=<path to libvitaGL.a>` points CMake at it
([Porting to the PS Vita](Porting-to-the-PS-Vita)).

The PC game: `build/pc/tomi.exe <data folder>`, for example from
`pc/Tales of Monkey Island/Tales of Monkey Island 1/Pack`. An `autorun.txt` there with
`300:ThreadStart(Game_New)` starts a new game automatically (remove it afterwards).

Python tools: `python -I tools/...` (always `-I`, so nothing from the data folders is imported).

## 1.7 Status (2026-12-27)

- **Chapters 1 to 5 each play from New Game to the credits on the PC**, by the automatic player, with 0 script errors
  ([Chapter 1 inside](Chapter-1-inside), 6.9 to 6.13). Version 1.2 did so too. That run checked the
  scripts only: no pictures of it were compared.
- **On the Vita** all five chapters are there, with the choice between them. Chapter 1 has been
  played there for hours (the build of 2026-12-24: 75 minutes in one go). Chapter 2 has been
  played there for about 1.5 hours (the code of version 1.0, 0 script errors). The changes of versions 1.1 and 1.2 have not
  been tried there yet (1.1 ran for about 3 minutes, in a part of chapter 2 without any of them). **None of chapters 2 to 5 has been
  played through on the Vita.**
- **New in version 1.2:** only one of several equal sounds is heard, and a script's marks do not reach a chore's sounds
  ([How Telltale Tool works](How-Telltale-Tool-works), 2.11); the merfolk's tool open and the sunset in Morgan's sword
  ([Chapter 1 inside](Chapter-1-inside), 6.9); L names the places on the maps of chapters 2 and 5 (2.12).
- **New in version 1.1:** lost camera cuts, such as Winslow at the wheel ([How Telltale Tool works](How-Telltale-Tool-works),
  2.9), silent lines (2.10), the manatees' voices and Morgan's shouts ([Chapter 1 inside](Chapter-1-inside), 6.11).
- **The installer** (version 1.2) makes the Vita's files for all five chapters
  ([Testing on the Vita](Testing-on-the-Vita), 9.4).

**In more detail:**

- **Chapter 1 can be played from a new game to the credits** with the PC data. On the Vita it has
  been played through the ship, the beach, the docks and the jungle. The automatic player (`script_run --play tests/port/player.lua`) wins the chapter in about two
  minutes headless with 0 script errors in 250,000 frames.
- The opening and the ship match the real game closely in pictures, animation and sound; all 47 of
  the ship's interactions match. Flotsam's dock, beach, jungle, Voodoo Lady, lab and finale all run.
- **On the Vita** the game asks for the extended memory (365 MB; C heap 200 MB) and runs at 30 fps
  by default (Settings > Graphics > Frame Rate: Auto, 30, 60). The opening once measured about
  **52 fps**; Flotsam is heavier (the docks' drawing took about 27.5 ms in a median frame). Loading a
  location went from about 46 s to 12-14 s, and then to 1.5-6 s.
- The background loading, the drawing that works out only what changed and the shorter loading
  screens of 23-24 December were played on the Vita for 75 minutes on 2026-12-24: loading screens of 1.5 to 6 s, 30.1 fps
  on average ([Vita performance](Vita-performance), 8.10). What came after (patches 0072 to 0082) has not been measured
  there in a long play.
- With more than one chapter on the Vita the game starts with a choice of the chapter. Chapters 3 and 4 have encrypted
  archives; the port decrypts them with the key that it reads at run time from the player's own exe.
- Open items: [Chapter 1 inside](Chapter-1-inside) (6.8) and
  [Tips for developers](Tips-for-developers) (11.7).
