# Tales of Monkey Island on the PS Vita: what we learned

This wiki collects what was learned while porting Telltale's *Tales of Monkey Island* (2009),
all five chapters, to the PS Vita: about the Telltale Tool engine, about this game, about the Vita, and about
how to work on all of it. It is written for two kinds of readers:

- **people** who want to understand how a port like this is made, without having to read the code
  first;
- **people who want to work on the port** (or on a port like it), who need the hard-won details (the
  numbers, the traps, the commands) before they start changing things.

Each page is written to be read on its own. Plain words come first; the exact details (addresses,
file names, switch names, measured numbers) follow, so that nothing has to be rediscovered. The full
day-by-day record is the working log
[`RECON.md`](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/RECON.md); this wiki is
its organised summary, up to date as of 2026-12-31. Paths like `src/engine/render/renderer.cpp` are
files in the [repository](https://github.com/maxxieheart/tales-of-guybrush-vita). Short commit ids
such as `dd44fdd` come from the project's development history before it was published. They are not in
the public repository, but `RECON.md` says what each one changed.

> **The repository holds version 1.2 of the port, this wiki already describes version 1.3.** What it says about patches 0096 to 0117 is
> not in the repository's code or in its `RECON.md` yet. What is new in 1.3: [How this port was made](How-this-port-was-made), 1.7.

> No game data, original code or anything extracted from the game is in this wiki or the repository.
> Names of game files and agents are given only so you can find things in your own copy.

> **Spoiler warning:** [Chapter 1 inside](Chapter-1-inside) gives away the story and puzzle solutions of all five chapters.
> Some other pages use scenes from the game as examples; such sections carry a warning at their top.

## The chapters

| # | Page | What it covers |
|---|---|---|
| 1 | [How this port was made](How-this-port-was-made) | What the port is, the approach, the rules it follows, the history, where things are, how to build, the status |
| 2 | [How Telltale Tool works](How-Telltale-Tool-works) | The engine for newcomers: scripts, property sets, scenes, chores, animation mixing, dialogs, sound, drawing, lighting, saved games |
| 3 | [Data formats](Data-formats) | How the game's files are stored: archives, meta streams, animation keys, meshes and textures, iPad vs PC vs Wii |
| 4 | [Reverse engineering](Reverse-engineering) | Ghidra with the iPad symbols, where the decompiler lies, running code instead of reading it, the PC exe without names, the shaders, which library versions are inside a finished program |
| 5 | [Checking against the real game](Checking-against-the-real-game) | The oracle proxy DLL, `render_shot`, `script_run`, the automatic player, the game's code on the Vita's kind of processor, comparing without fooling yourself, the regression gates, both games side by side in all five chapters |
| 6 | [Chapter 1 inside](Chapter-1-inside) | This game: the boot and menus, the opening, the ship and its 47 interactions, Flotsam, the end cut-scene, the Wii version, open items; what chapters 2 to 5 needed and how their stories go (6.10 to 6.13); what holding all five against the original brought (6.14). **Spoilers** |
| 7 | [Porting to the PS Vita](Porting-to-the-PS-Vita) | The hardware, the build, the port's vitaGL, GPU quirks, threads, the world copy, Vita3K |
| 8 | [Vita performance](Vita-performance) | From 6 to 52 fps in the opening run by run, what helped and what didn't, how to measure, the way to 60, Flotsam, stutters, memory, loading (what is read when), where things stand |
| 9 | [Testing on the Vita](Testing-on-the-Vita) | The everyday loop: SSH, installing (clean builds, the extended memory, without a PC), the runner, the log, torn screenshots, crash dumps, Vita3K |
| 10 | [Mistakes and lessons](Mistakes-and-lessons) | Every wrong turn, grouped by the lesson it teaches |
| 11 | [Tips for developers](Tips-for-developers) | Checklists for starting, changing code, optimising and measuring, and the open threads |
| 12 | [Switches reference](Switches-reference) | Every switch file and `TOMI_*` variable |
| 13 | [Script API](Script-API) | All 896 functions the game's scripts can call, with what each does and whether the port has it |
| 14 | [Engine functions](Engine-functions) | The functions of the original engine that were studied, each with a short sketch of its rule in the port's own words |
| 15 | [What is ported](What-is-ported) | How much of the script API the port has, in numbers, with every function ticked off |
| 16 | [Hidden content](Hidden-content) | What the data of the five chapters holds that a player never sees: a developer menu, cut conversations and lines, the makers' notes, unused music and pictures, leftovers, and how to search for them |
| 17 | [Glossary](Glossary) | The words used here, in plain language |

## The lessons that matter most

1. **Ask the real game, don't guess.** The oracle
   ([Checking against the real game](Checking-against-the-real-game)) settled questions that weeks of
   guessing could not. Reading the scripts tells you what should happen; only the real game tells you
   what does.
2. **The PC is not the Vita.** GPU rounding, uploads during drawing, copies the graphics chip refuses without a word,
   missed GPU signals, mutexes, waits hidden in the C++ library, job deadlocks: all showed only on the console
   ([Porting to the PS Vita](Porting-to-the-PS-Vita)). Vita3K hid several of them.
3. **Measure before optimising, and measure the same thing.** Align runs, compare like with like,
   count what a path does ([Vita performance](Vita-performance)). Most of the Vita's stutter was work
   done in the frame that first needed it; doing it while loading or in the background cured it.
4. **"The chapter can be finished" is not "it looks right".** The automatic player is the end-to-end
   test, but faults it never sees (a character sitting down at every choice) showed in pictures of
   whole conversations, and some forty more only when the original stood beside the port, place by place
   ([Mistakes and lessons](Mistakes-and-lessons)).
5. **A cure for a fault nobody could make happen is a guess.** Make the fault happen first (on the
   Vita, in the emulator, or in a model of the hardware), then fix it, then show it gone.

## Where the rest is

- [`README.md`](https://github.com/maxxieheart/tales-of-guybrush-vita#readme): what the port is, how
  to build it and how to install it.
- [`docs/`](https://github.com/maxxieheart/tales-of-guybrush-vita/tree/main/docs): design notes
  (formats, script system, Lua VM, renderer, animation, verification, Vita testing).
- [`RECON.md`](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/RECON.md): the
  day-by-day working log from the first survey on.
- [`wiki/`](https://github.com/maxxieheart/tales-of-guybrush-vita/tree/main/wiki): the files of these pages. A
  correction belongs there; a small job copies them into the wiki.
