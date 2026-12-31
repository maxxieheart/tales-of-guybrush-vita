# 7. Porting to the PS Vita

[Home](Home) · previous: [Chapter 1 inside](Chapter-1-inside) · next: [Vita performance](Vita-performance)

What the Vita is like as a target, how the port is built for it, and the hardware and library quirks
that cost the most time. Speed work is in [chapter 8](Vita-performance); the day-to-day routine
on the real console in [chapter 9](Testing-on-the-Vita).

---

## 7.1 The machine

- Four ARM Cortex-A9 cores (a game gets three, plus part of the fourth), clocked by the port at **ARM 444 MHz, GPU
  222, bus 222, GPU crossbar 166** (needs "unsafe" homebrew permissions).
- **512 MB RAM + 128 MB video memory.** In the opening the game used ~25-28 MB of C heap and vitaGL's
  pools had 60 MB RAM and 55 MB VRAM free. Flotsam needs far more. A game normally gets 256 MB of main
  memory; with **the extended memory** it gets 365 MB. The game has to ask for it in its `param.sfo`
  (`ATTRIBUTE2 = 12`; 9959043): the `vita-mksfoex` used here writes 0 unless told, so the port ran in
  the standard 256 MB until 2026-12-22. The setting is read from the installed app, so it takes **one
  install of the `.vpk` itself** (with VitaShell); copying `eboot.bin` over an old install does not
  change it. The C heap's size is chosen as the program starts (`ld --wrap=_init_vita_heap` in
  `src/platform/vita/plat_vita.c`): **200 MB** when at least 300 MB are free, else **136 MB** as
  before, so a new `eboot.bin` on an old install still runs. The log says which: "memory: ... the
  extended memory" or "... the standard memory (install the .vpk once ...)". The rest goes to vitaGL.
  Both sides can run out; the whole story is in
  [chapter 8.9](Vita-performance#89-memory-running-out-of-room).
- A **tile-based GPU** (PowerVR SGX543MP4+). It reads PVRTC and DXT (S3TC) textures directly.
- The CPU is slow next to a PC: the same step costs **20-30 times** more than on the test PC. A rule
  of thumb from the logs: a million instructions of file parsing cost the Vita 7 to 9 ms.
  Anything that allocates memory, builds strings, lower-cases names or looks keys up by name per agent
  per frame hurts.
- Writing one log line from the game thread to the memory card could take ~50 ms: the log is buffered
  and written by a low-priority thread.

## 7.2 Toolchain and build

| Tool | Where |
|---|---|
| VitaSDK (GCC 15.2, SDL2, vitaGL, vitashark, libvorbis/ogg) | the folder in `VITASDK` |
| MSYS2 UCRT64 (cmake, ninja, the PC build) | `ucrt64/bin` in the MSYS2 folder |

```bash
export PATH=/c/msys64/ucrt64/bin:$PATH
VITASDK=/c/vitasdk cmake -S . -B build/vita -G Ninja -DTOMI_PLATFORM=vita -DCMAKE_BUILD_TYPE=Release
cmake --build build/vita      # -> build/vita/tomi.self (the program) and build/vita/TOMI.vpk
```

Title id **TOMI00001**. Link details that matter (all in `CMakeLists.txt`, each with its reason):

- **`-Wl,--whole-archive -lpthread`**: libstdc++ refers to the pthread mutex functions only weakly.
  Without the whole archive, **every `std::mutex` lock was silently a no-op on the Vita**: the sound
  mixer raced the game and crashed. Nothing warns you about this.
- **`src/platform/vita/static_guard_vita.c`** (version 1.3) is a source of `tomi_game` itself, not of a library: the
  port's own lock for the `static`s inside functions, so that it wins over libstdc++'s (7.5, [chapter
  10.3](Mistakes-and-lessons)). After the link `arm-vita-eabi-nm tomi_game` must show `__cxa_guard_acquire` exactly
  once.
- **No `<sstream>`, `<iostream>`, `<fstream>`, `<regex>`** in what the Vita links: a single `std::istringstream`
  brought C++'s streams and all its locales along, 0.4 MB of program. `arm-vita-eabi-size tomi_game` shows it at once.
- **`tools/vita/text_gap.ld`** (from an earlier port): keeps a gap between code and data, or
  `vita-elf-create` crashes.
- A wrap of vitaGL's shader compiler call to choose shader precision.
- `UNSAFE` in `vita_create_self`, for the clock settings.
- **vitaGL is linked from `tmp/vitagl/libvitaGL.a` when that file exists** (d2525f6): the SDK's own
  vitaGL source (version 2bdbe89) rebuilt with `make HAVE_SHADER_CACHE=1`, so it keeps compiled
  shaders (lesson 19 below), and with `tools/vita/vitagl_tomi.patch`. Otherwise the SDK's vitaGL is linked,
  which has no shader cache and none of the patch's hooks (`TOMI_VITAGL_HOOKS`). **When the patch changes, build
  the library again** (`tools/vita/build_vitagl.sh`); with an older one the link stops at `vglTomi...`. CMake
  prints `vitaGL: <which>`; `-DTOMI_VITAGL_LIB=<file>` picks another one (the Vita builds since
  2026-12-21 were made with `TOMI_VITAGL_LIB=tmp/vitagl/libvitaGL.a`). Since 4a25666 / 6059e3b the patch
  also stores compressed pictures by the processor (`vglTomiTextureMemory`) and waits on the chip's
  fence (`vglTomiFinish`): a build linked with the SDK's vitaGL lacks both. Under MSYS2's `make` the
  compilers found no temporary folder (they tried the Windows folder), so
  `build_vitagl.sh` passes `-pipe` to them (dfc907a); `nm` on the library should show `vglTomiTextureMemory`
  and `vglTomiFinish`.
- The patch also has **hooks for drawing through GXM directly**, beside vitaGL (ce23072: the context,
  the shader patcher, a program's compiled shaders and attribute registers, a buffer's GPU address, a
  texture's descriptor). The first step (edd8983, `render/gxm_direct`) reads at start-up what vitaGL
  compiled for each of the ten shader variants; nothing draws through it yet. With `fine-timers.txt`
  timers inside the patched vitaGL's draw show where its ~8.5 µs a draw go (a11d726).

**The same program from another machine** (2026-12-31). Version 1.3 was linked on Linux, with VitaSDK built from its
sources (`vitasdk/buildscripts`). Two installs of VitaSDK can hold different library versions, and what has been
played on a Vita for hours is worth more than what is newest. So the versions were read off the installed `eboot.bin`:
unpacked to an ELF, each function of each library looked for in it, with all addresses left out ([Reverse
engineering](Reverse-engineering), 4.8). They are: GCC 15.2.0; newlib 6cba981 with `--enable-newlib-mb` (newlib 4.6
came after); pthread-embedded 11d2e57; zlib 1.3.2; SceShaccCgExt 1.0.1; libogg 1.3.6; libvorbis 1.3.7; vitaShaRK 1.7;
vitaGL 2bdbe89 with the port's patch. With these the version that was installed came out with every function the same,
the port's own and the libraries'. Before a program goes to a Vita:

- the functions that it asks the system for (its import table) against the last one that ran there: 243, the same ones;
- `param.sfo` (`ATTRIBUTE2 = 12`, the title id) and what is in the `.vpk`;
- `nm`, for the lock above.

**A `.vpk` without the game's own pictures** (one that must hold no game data): `tools/vita/plain_pictures.py <build
folder>/sce_sys` draws simple ones for the bubble and the LiveArea. Leaving them out altogether is worse: the bubble
is blank, and a LiveArea that was once installed without its files does not come back with a later package.

The Vita needs once: `ur0:data/libshacccg.suprx` (the system shader compiler, vitaGL compiles shaders
on the console) and "Enable Unsafe Homebrew" in HENkaku Settings. See
[docs/vita-testing.md](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/docs/vita-testing.md) for the install steps. Install the `.vpk` once with VitaShell (for the extended
memory, see 7.1); later builds can replace only `eboot.bin`. Compare the checksum of the copied file
with the built one after each install.

## 7.3 The program's layout

- `src/engine/`: the engine rewrite, portable C++17, no OS calls; only `src/platform/platform.h`.
- `src/platform/`: taken from an earlier port's platform layer. `pc/` (SDL2 + OpenGL), `vita/` (VitaSDK + vitaGL),
  shared `gfx_gl`, `jobs` (helper threads), `sound_mix`.
- `src/app/game_main.cpp`: one game program for both. It mounts every `.ttarch` in the data folder,
  reads the script key from the chapter's exe beside them (`MonkeyIsland101.exe` ... `105.exe`, PC data),
  and runs the loop.
- On the Vita: data in **`ux0:data/tomi_pc/`** (the four PC archives, 257 MB, plus the exe), the iPad
  data in `ux0:data/tomi/` as a fallback (`use-ipad.txt` forces it), saves in `ux0:data/TOMI00001_pc/`
  (also the game's settings, `prefs.prop`, since 17f0b40), log in `ux0:data/tomi_pc/log.txt` (the
  runs before: `log-previous.txt`, `log-previous2.txt` ... `log-previous4.txt`).
- **Several chapters** (`src/app/episodes.cpp`, patches 0063 and 0064; on the Vita since 2026-12-24, all five chapters
  since 2026-12-26; chapter 2 has been played there for about three hours, no play of 3 to 5 is recorded yet). Each
  chapter is a game of its own: chapter 1 in `ux0:data/tomi_pc/` as always, chapter 2 in `ux0:data/tomi_pc2/` ...
  chapter 5 in `tomi_pc5/`, each with its archives and its exe; saves in `ux0:data/TOMI00001_pc/`, `TOMI00001_pc2/`
  ... `TOMI00001_pc5/`. With chapter 1 alone the game starts at once, as before. With more, the main menu's wooden
  frame is shown for each chapter with its own title (from the player's own files): d-pad, stick, L / R or a finger
  drawn across to go through them, CROSS, START or a tap to play, CIRCLE to leave. It begins with the one played last
  (`port-chapter.txt`). The compiled shaders, the port's own settings (`port-*.txt`, `resolution.txt`) and the log are
  shared and stay in the first chapter's folders (`plat_set_shared_roots`). On the PC: `tomi --chapters <chapter 1's
  folder>`.
- **Quit** in the game's menu ends the program; on the Vita `main` returns and the console goes back
  to its home screen (065a947). With several chapters it goes back to the choice: the system starts the
  program anew (`sceAppMgrLoadExec`), so nothing of the chapter stays in memory.
- **Saves are written on a thread of their own** (`plat_save_write_async`: a Vita thread at priority
  0x10000110, a Windows thread on the PC). One write at a time. Since patch 0074 what is still to be
  written is a list in memory that every reader looks into first, so nobody waits for the card (only quitting does). The autosave's write took ~1.1 s on the Vita and used to
  freeze the game for that long.
- **The Vita's C library differs from the PC's**: `os.date("%c")` gives another text form, and there
  is no time zone (everything is UTC). The port's Lua (`src/lua/loslib.c`, see `docs/lua-vm.md`)
  writes the PC's form and asks the system (`sceRtcConvertUtcToLocalTime`) for the local time.

### Controls

| Vita | does |
|---|---|
| front touch | the iPad's touch: tap to click, hold and drag to walk |
| left stick | walks Guybrush (event 1024 → the scripts' left-stick handler → direct control, relative to the camera) |
| START | menu (Esc) |
| SELECT / TRIANGLE | inventory (I) |
| CROSS | Enter: choose in dialogs, the inventory, menus |
| SQUARE | examine the inventory item (E) |
| L (held) | combine (C) and show the hotspots (F4; works since fd1c296) |
| R (held) | run (Shift) |
| CIRCLE | right mouse button at the last touch: look at it, drop the item in hand, or skip a spoken line |
| d-pad | arrows: moves through the main menu's buttons and the Settings rows (the port's own Lua), the save slots |

The buttons are mapped onto the **PC version's keyboard keys** (from its `.imap` input maps; fd6f387).
The PC binds no button to "use": objects are used by clicking, which is the touch screen here. Using
the nearest object with a button while walking with the stick would be new behaviour, not the
original's. A stick bug to remember: the stick's direction runs from -1 to 1, so never use a negative
number as "no value".

Every buffered touch sample since the last frame is passed on, oldest first, so a quick tap still
clicks.

The Vita has no mouse pointer, and the port draws none on the PC either. The one exception is a held
inventory item, which the game shows as the cursor: the port draws it at the last touch (6b3d737).

**The hints fit the Vita** (patch 0114). Chapter 1 tells the player how to walk, choose, open the inventory, combine
things and turn De Singe's table: "click and drag your mouse", "using A and D". Its archives have the same hints for
the iPad (`ui_text_ipad.dlg`: "hold and drag", "tap it") and for a pad (`ui_text_ps3.dlg`: "the left stick") too, in
files that the PC's scripts never ask for. `DialogGetText` takes those on the Vita where they exist in the chosen
language: English all of them; German the walk and the table; French and Russian only the table (their pad texts speak
of the Wii). `mouse-hints.txt`: the PC's.

### Switch files instead of environment variables

The Vita has no environment variables, so tests are switched with **empty files in the data folder**
(`fine-timers.txt`, `dof-on.txt`, `early-sync.txt`, `skip-agents.txt` ...). The full list is in
[chapter 12](Switches-reference). Every switch found is written to the log, so the log shows
which were active. **Leftover switch files silently change later runs.**

## 7.4 GPU lessons (the expensive ones)

1. **Float-to-int rounding.** The Vita's GPU converts a float to an int by **rounding to nearest
   even** (3.5 → 4); PC GPUs and the Vita3K emulator truncate. The skinning shader's `int(fi + 0.5)`
   made every odd bone read the next bone's data: characters turned into long spikes. Fix:
   **`int(floor(x + 0.5))`** for every float-to-int in a shader. Vita3K never showed it; an earlier
   port had already found it.
2. **`discard` kills the tile GPU's hidden-surface removal.** One shader with a cut-out `discard` for
   every draw cost the whole frame. Splitting into shader variants (no `discard` when the part has no
   alpha threshold) took the opening **from 11.0 to 20.4 fps** and the GPU wait from 39 ms to 0.5 ms:
   the largest single gain of the project.
3. **Texture and mesh uploads are GPU transfers.** On the Vita, uploading while the GPU still draws
   the last frame corrupted textures (dark Telltale card, white dots for clouds). The PC driver copes,
   so **PC-identical pictures don't prove the Vita right** for GPU-ordering changes. The renderer
   waits for the GPU before any upload, and since 0f74bb7 also when pictures are handed over in the
   middle of a frame while something may still be drawing (the loading ring between two pictures of
   `load_ahead`; `loose-uploads.txt`: without that wait). That was not the cause of the docks' broken
   pictures, though: see the next paragraph.
   **And the GPU can refuse a transfer without a word** (2026-12-23, the docks' sky as blue blocks of
   noise): `sceGxmTransferCopy` wants DXT3 / DXT5 data, units of 16 bytes, to start at a multiple of 16.
   vitaGL takes a picture's data from a ring buffer that did not keep to that, and does not look at the
   answer. A DXT1 picture with a 4 x 4 level (8 bytes) moves everything after it in the frame by 8, so
   about every second DXT5 picture that followed one was never copied: its memory kept what had been there, the
   beach's red wood in the place of the docks' clouds. With one picture a frame it never happened; loading several in
   one frame (`Renderer::load_ahead`) brought it out. Since then **the processor puts DXT pictures into their
   memory itself** (`src/platform/dxt_store.h`, `vglTomiTextureMemory`): one allocation for all levels, one copy, no
   transfer, nothing to wait for. `chip-uploads.txt`: the old way. The ring buffer's pieces now start at multiples
   of 16 as well, and every refused copy is counted: "pictures: the graphics chip refused ..." in the log.
4. **vitaGL has no fence functions** (it declares `GLsync` but nothing to use it): `glFinish` was the
   frame sync. But it has the chip write a number at the end of each scene (`query_fence`), and since 2026-12-23 the
   game looks at that every 0.1 ms (`vglTomiFinish`, `plat_video_sync`) and leaves `glFinish` alone: `sceGxmFinish`
   sleeps until the chip's signal and now and then slept half a second too long (chapter 8.7).
   `gpu-wait-sleep.txt`: as before.
   (No say either in **which memory** a picture goes into: video memory while there is any, then main memory.
   What stays loaded all the time but is seldom drawn is wanted in main memory: `plat_video_ram_first(1)` takes the free video
   memory away with `vglAlloc` while such a picture is handed over, and gives it back after.)
5. **A GL error left behind shows up at the next check.** With depth of field on, a "DXT5 upload
   ... GL error 0x500" was probably not the upload's fault: the depth-of-field target asked for a
   24-bit depth format vitaGL may not know, and the error waited for the next check. Clear errors
   where they happen. (The "blank" Telltale card with depth of field on turned out not to be blank:
   the screenshot was taken a few seconds later, at the end of the card's shot. Its GL error came 1 s
   after the depth-of-field targets were made, consistent with this left-over error, cleared since
   4d979fd.)
   The same trap: **`GL_TEXTURE_MAX_LEVEL` is unknown to vitaGL** and leaves a `GL_INVALID_ENUM` behind, which then
   shows up as a misleading "upload ... GL error 0x500" on the next check. vitaGL takes the mip count
   from the levels you upload.
6. **DXT mip chains**: stop at the last level of at least 4 × 4 (smaller ones damaged vitaGL's pool);
   wait for transfers before each further level (only with `chip-uploads.txt` now, see 3); DXT pictures with a side
   under 16 px are decoded to
   RGBA and enlarged. The PC data stores only level 0, so the port **re-encodes** smaller levels in
   the picture's own DXT format (mean error 0.3-3/255). **RGBA mip chains stop at 16 × 16** too
   (b8ed67a, a rule from an earlier port): smaller uploads damage vitaGL's memory pool,
   and the crash comes later, **when textures are freed** — the first location change crashed once
   the port began to free pictures there. Freeing also waits for the GPU first and logs its steps.
7. **PC textures stay DXT-compressed** on the Vita; decoding to RGBA would not fit in memory.
8. **GLSL ES**: a uniform used by both vertex and fragment shader must have the same precision
   (`highp`).
9. **Screen copies are expensive**: the full glow after-effect (two screen copies; on vitaGL each copy waits for the
   frame drawn so far) took the title card to 6 fps, and depth of field (`dof-on.txt`) drops the opening to 13.7 fps
   and ran out of video memory for a texture. Without any glow, LeChuck's green voodoo rings in the sky were hard
   bright lines. Since 0ef7235 the Vita has a **lite glow** (`render/glow.h`): no screen copies; the glowing parts are
   drawn straight into the first small blur target (256 wide at 1024), blurred as before and added onto the picture.
   On the PC it looks close to the full glow (the rings' area: full (63, 114, 94), lite (73, 126, 95), none (44, 89,
   92)). `glow-on.txt`: the full glow, `glow-off.txt`: none; the PC shows the lite one with `TOMI_GLOW_LITE=1` or
   `TOMI_LIKE_VITA=1`. Its cost on the Vita is not measured yet. **Hidden by what stands before it** (patch 0111):
   until then it was added over everything, so lamps shone through walls, masts and people. Now the glow is made
   **before** the picture (lesson 14: the Vita loses a picture's depth when the target changes in the middle of it)
   and added at its end as a **net of triangles that stands where the glowing parts stand**, with the depth test: what
   is nearer hides it. A box around each piece of a glowing part, made when the model is loaded, says where. Faint
   glows over much of the view (the fog) don't bring a lamp's glow nearer. And up to 16 small solid parts right before
   the strongest glows go into the small target first, their depth alone (a rip's filling, the shutters of a balcony
   door). `glow-through.txt`: over everything, as before; `glow-same.txt`: without the original's rules of [chapter
   2.12](How-Telltale-Tool-works#the-glow).
10. **Lighting moved per pixel** for bump-mapped lightmaps on the PC; the Vita uses a lighter
    per-vertex shader variant (`TOMI_SHADER_LITE` shows it on the PC). `shader-full.txt` gives the Vita
    the PC's shaders, to measure what they cost. Since 7be276f the Vita does not even load the bump
    maps its lighter shaders do not use: at the docks 56 of 406 pictures, 15 of 82 MB
    (`relief-loaded.txt`: as before).
11. **Skinning on the GPU** with a palette of up to **160 bones** (320 vec4 uniforms). LeChuck's mesh
    has 148 bones and Guybrush's 104: with the old 100-bone limit both were **silently skinned on the
    CPU** and re-uploaded every frame. It was found only because the timers left ~2.4 ms unexplained.
    Since then the palette is **112 bones** (the opening's skinned meshes use at most 108: LeChuck
    108, Guybrush 98, Elaine 93, the monkeys 90 / 41) plus a **16-bone variant** for sails, cannons,
    the flag, waves and Elaine's rope (3–11 bones). `TOMI_GPU_BONES=160` and `TOMI_ONE_PALETTE` bring
    back the old way.
12. **vitaGL sends a shader program's whole set of uniforms with every draw.** The scene shader's bone
    palette (~5 KB) was in every variant, so the ~three quarters of draws that aren't skinned paid for
    it too: about 10 µs a draw. Variants built without the palette (`TT_NO_SKIN`) for those draws cut
    the deck's draw calls from 3.5 to 2.6 ms a frame (+2 fps there). Lesson: **keep the per-draw
    uniform set small**; whatever a variant declares costs on every draw.
13. **The Vita compiler is stricter about missing headers.** A file that used `strlen`/`printf` without
    `<cstring>`/`<cstdio>` built on the PC and broke the Vita build. Always run the real Vita build
    before calling a change done, and make sure the check really ran (see chapter 10.6).
14. **Switching the drawing target in the middle of the scene loses the scene's depth on the Vita.**
    The first half-size rain drew the rain into a small target mid-scene; on the PC it was fine, on
    the Vita everything after it (mist, clouds) covered the picture in a pale haze. The fix: draw
    the rain into its small target **before** the scene, clear the depth, draw the scene, and add the
    rain picture at the first rain draw's place. Rule: do off-screen passes before or after the
    scene, never in its middle.
15. **Half-size rain** (`HalfLayer`, default on the Vita since 716cab0; `rain-full.txt` brings back
    the full rain; the PC keeps the full rain for comparisons). The rain is additive, so drawing it
    at half width and height and adding it back changes little: on the PC a mean difference under
    0.5/255, streaks a little softer. On the deck +5 fps.
16. **Cut-outs need a cheap shader too.** Lesson 2 keeps `discard` only for parts with an alpha
    threshold, but those parts still ran the full scene shader. The start screen draws seven
    full-screen tree layers and its background as cut-outs (1024 × 1024 RGBA textures): only 21
    draws and 212 triangles, yet it ran at **28 fps** with the GPU at ~35 ms a frame, because every
    pixel of every layer did the lightmap and depth-of-field work. Since 1d99400 a plain variant that
    keeps the `discard` (variant 9: no lightmap, not skinned; for cut-outs without lightmap, bump,
    reflection or specular) draws them (the Vita's lighter shader only; `plain-cutout-off.txt` turns
    it off). The new speed on the Vita is still to be measured.
17. **New shading paths are built on the PC first, then need the Vita.** Specular highlights are summed per vertex in
    the Vita's lighter shader (per pixel on the PC), and reflection maps use a fourth texture unit. vitaGL compiles
    the shaders on the console itself, so read the log's shader lines on the first Vita run after such a change.
    **Specular on the Vita is now for characters only** (skinned meshes; 6bb4458). It cost ~22 ms of the beach's 38 ms
    GPU frame. Taking it off lightmapped parts first (1703c0f) didn't help, because Flotsam's buildings are not
    lightmapped in the port yet (their HDR lightmaps aren't read) and took it as lit parts. A side effect to remember:
    the lightmapped `_vnd` rule sends the ambient as 0 *because* those parts get the point lights' specular; with no
    specular, Flotsam's Club 41 and courthouse came out **black**. So on the Vita lightmapped parts kept their ambient
    unless their specular was drawn (0ef7235). That was too much: it made the docks half as bright again as the real
    game's. Since 2026-12-25 only the lights marked "Dynamic on LightMap" light such a part, the ambient one too, as
    on the PC ([How Telltale Tool works](How-Telltale-Tool-works), 2.12). One thing beside the characters shines since
    patch 0109: the glass over chapter 4's idols, some 300 triangles that look empty without (`glass-dull.txt`: as
    before). `spec-lm.txt` (lightmapped parts too) and `spec-all.txt` (everything, the PC's way) bring it back;
    `no-spec.txt` / `no-env.txt` turn specular / reflection maps off.
18. **Tell the GPU library each draw's vertex range** (0c39d1a). With `glDrawElements` vitaGL scans
    every index of the draw to find the highest vertex; `glDrawRangeElements` with each part's known
    range skips that (`draw-no-range.txt`: the old call). Together with light sets kept from frame to
    frame (keyed by a fingerprint of the scene's lights, `TOMI_LIGHTS_PER_FRAME=1`: as before) the
    beach's lighting went 3.6 → 2.3 ms and its light sets 2.2 → 1.0 ms (fine timers, on the Vita).
19. **Shader compiling at every start, and three tries to keep the results.** vitaGL compiles every
    shader on the console at start-up: ~25 s each time by 2026-12-17.
    - The port's own cache (e1e403c: compiled shaders kept in `<data>/shader_cache` by a fingerprint
      of their source) **crashed the real Vita's start** inside vitaGL's `vglGetShaderBinary`; a first
      fix (277104b: no empty shader made and deleted, and a marker file `shader_cache/storing.txt`
      around the first keep that turns the cache off if a start dies there) came first; then the own
      cache was made opt-in only (`shader-cache-own.txt`).
    - **vitaGL's own cache** (`HAVE_SHADER_CACHE`, a rebuilt vitaGL, see 7.2) is used instead
      (d2525f6). Its folder is set by the port to `<data>/vgl_shader_cache`, because vitaGL's own
      folder name, made from the title id, came out garbled (the id read into 12 bytes without an end)
      and nothing was kept. In Vita3K: shaders 14 s → 0.1 s, the menu up after 9.4 s instead of 23.6 s
      on a second start.
    - On a **first start** vitaGL makes 512 cache folders before the screen is up: ~50 s of black on
      the Vita. The port now makes them itself after the screen is up, behind a **progress bar**, then
      the compiles (2082836).
20. **Drawing fewer pixels** (5093620, toward 60 fps): `res-720.txt` draws at 720 × 408 (56 % of the
    pixels) and `res-640.txt` at 640 × 368 (45 %); the Vita's display scales the picture up to
    960 × 544. Not measured yet, and not a default. Since 185d425 / cfe3452 the
    player can choose 720 × 408 in Settings > Graphics > Resolution > Performance (saved as
    `resolution.txt` in the save folder). The size is fixed when vitaGL starts, so the choice applies
    from the next start (chapter 8.8).
21. **Handing a compressed picture over costs 14 ms a megabyte**, because the processor writes into memory that it
    does not cache. Since patch 0100 the background thread does it for pictures of 64 KB and more: the main thread
    asks vitaGL for the memory (`gfx_gl_texture_dxt_begin`), the other one fills it (`_fill`), and only then does the
    main thread give the picture to the renderer (`_end`), so nothing can free it while it is being filled.
    `fill-here.txt`: as before.
22. **How much graphics memory is free is a dear question**: `vglMemFree` goes through every block. Ask once a second
    and before giving up on room, not in every frame.

## 7.5 Threads and cores (current layout)

| Thread | Core | Job |
|---|---|---|
| Main | 0 | input poll, the world copy, all drawing and GL, uploads, presents, loading ring |
| Update worker | 1-2 | the game update (scripts, chores, sound control), 1 MB stack, priority just under the posing helpers |
| Posing helpers | 1-2 | character poses and bone palettes |
| Audio (`plat_audio`) | 2 | mixing and decoding; priority above the helpers |
| Log writer | 1 | low priority |
| Read-ahead (`tomi_read_ahead`, `anim/read_ahead`) | 1-2 | low priority (0x10000110), 512 KB stack: reads the chores and animations of dialogs and places ahead, and since 2026-12-23 also the models and pictures shown later (`render/later_loads.h`) and music files; it steps back while the game itself reads. In version 1.3 also a chapter's small files at the start, what the next places need (chapter 8.10), the filling of pictures (lesson 21), and taking old animations apart |
| Archive reader (`render/load_many.cpp`) | — | only while a new place loads: reads a few runs of chunks ahead of the cores that unpack them (f6a2c65) |
| Save writer | — | writes a save file (one at a time) |

- The main thread's stack is set to 1 MB: `sceUserMainThreadStackSize = 1024 * 1024` (newlib's default
  is 256 KB, too small once the loading screen ran Lua from deep inside a resource load).
- The audio thread needs 512 KB (Vorbis decoding).
- **Make threads that use `std::condition_variable` as pthreads**, not with `sceKernelCreateThread`.
  The read-ahead thread made the Vita's way crashed at its first wait
  (`pte_osSemaphoreCancellablePend`); Vita3K did not show it. Now it is a pthread whose priority and
  cores are set from inside the thread (1b043ed).
- **The same wait hides in the C++ library.** When two threads come to a `static` inside a function for the first time
  at the same moment, one sets it up and the other waits in `__cxa_guard_acquire`, on a pthread condition variable.
  The posing helpers are kernel threads without pthread data, so the game crashed there, once in five plays
  (2026-12-30). The port has its own `__cxa_guard_acquire` since version 1.3, which waits with the kernel (7.2;
  [chapter 10.3](Mistakes-and-lessons)).
- **The audio thread's high priority on core 2 makes whatever else lands there wait.** In a 2026-12-23
  play log 195 of 267 frames over 70 ms had 20 ms and more of "pose jobs": the posing piece on core 2
  waited for a sound thread that had too much to do (the old places' looping sounds, never ended, each
  unpacked on and on). With those ended and the sound's own work cut (chapter 2.11) the same 80 s of
  mixing went from 7,677 to 2,120 million instructions. A sign to look for: "audio: peak" comes every
  5.1 s when the sound keeps up, and the gap grows when it does not.
- Moving helpers to cores 1 and 3 (r57) did not help.
- **There is no spare core for more drawing work.** Giving the draw list's mesh parts to the posing
  helpers (9a3c970) made that step slower on the Vita, 4.3 ms against 2.2 ms on the main thread,
  because the helpers share cores 1-2 with the game update, which runs at the same time as the drawing.
  It is off since 73de4ab (`parts-cores.txt` turns it on; chapter 8.8).
- **Lock and job bugs only show on the Vita**: the PC runs pose pieces in order on one thread. Run r55
  froze because a job waited in a way that let it pick up a job that depended on it — on the same
  thread. Rule: **a waiting job must never run a job that depends on it.**

## 7.6 The update beside the drawing (the "world copy")

Since r44 the game update for the next frame runs on its own thread **while the main thread draws
the current one**. The drawing never reads the live game; it reads a **copy**:

- `WorldMirror` (`src/engine/scene/world_mirror.h`) is a second world on a second property cache,
  synced once per frame. Sets marked on write get their values copied **in place**; objects keep their
  addresses (the renderer's caches are keyed by pointers).
- Scenes and agents are rebuilt only when lists change. Agents in scenes nobody draws (hidden menu,
  inventory, dialog box, debug — about half of them) only get their idles updated; a scene that comes
  into view is copied in full that frame.
- The copy has **its own structure counter**. One shared counter made each thread throw away the
  other's remembered lookups mid-frame (stalls of up to 1.2 s).
- After a structure change, that frame's update starts after the drawing (both rebuilding caches at
  once took 2.5× as long).
- Checks: `TOMI_SNAP_CHECK=1` / `snap-check.txt` compares the copy with the live world after every
  sync (0 differences over 4,800 frames). Fallbacks: `serial.txt` (old single thread),
  `snap-serial.txt` (copy, one thread), `tandem.txt` (always side by side).
- Rule for anyone adding a field: **if the drawing reads it, the copy must copy it.** Recent
  examples: the hotspot dim's amount and the selectable marks, the cursor's look, and each agent's
  hidden textures (the seagull's wings) all had to be added to `WorldMirror`.

Design notes: [docs/frame-snapshot.md](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/docs/frame-snapshot.md).

## 7.7 The Vita3K emulator

`tools\vita\run_vita3k.ps1 [-Seconds 90] [-Shots 20,45,80] [-Autorun "300:Game_New()"] [-GpuPvrtc]`
installs the vpk into Vita3K (the folder in `VITA3K_DIR`), links the data folder in (a junction, nothing copied),
runs it, takes screenshots and collects the log.

Good for: boot, menus, script logic, logs. **Not** the Vita: it hides the GPU rounding fault, draws
some PVRTC textures as flat bands (the script decodes them on the CPU unless `-GpuPvrtc`), draws the
depth-of-field composite black, and its timings vary up to 2× between runs. All performance numbers in
this wiki are from the real console unless they say otherwise.

For what the PC forgives and the Vita's processor does not (crooked addresses, `char` without a sign, 32-bit sizes)
there is a quicker way than the emulator: the game's own code as ARM code under `qemu-arm` ([Checking against the real
game](Checking-against-the-real-game), 5.2).

It **is** good for memory: the dock's `std::bad_alloc` happened in Vita3K exactly as on the Vita, so
memory fixes were tried there first. A second copy of the emulator in the project's `tmp/vita3k-e`
(with its own memory card in `tmp/vita3k-pref`), driven by `tmp/vita/emu_dock.ps1`, was used for that:
see [Testing on the Vita](Testing-on-the-Vita).

---

Next: [8. Making it fast on the Vita](Vita-performance)
