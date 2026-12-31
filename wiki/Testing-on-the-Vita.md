# 9. Testing on the Vita

[Home](Home) · previous: [Vita performance](Vita-performance) · next: [Mistakes and lessons](Mistakes-and-lessons)

The everyday loop on a real PS Vita, driven from the PC: the connection, installing a build, running
the opening, reading the log, screenshots, crash dumps, and Vita3K as a test bed.

---

## 9.1 Precautions

The Vita used for testing is also a console someone plays on, so the test routine is careful by
design:

- **Check what is running first** (`ps`, below) before every step. Stop if another app is open or the
  port (`TOMI00001`) is already running. Never overwrite the program of a running game, and never
  kill a game while it loads or saves.
- **Keep-awake as found.** Turn it on for a run only if it was off, and restore it afterwards. Never
  use the timed form (`awake <seconds>`): it turns a permanent "on" into a countdown, and the Vita then
  sleeps.
- **Wi-Fi drops**: retry for a minute or two; if the Vita stays gone, stop rather than carry on later
  in an unknown state.
- **Use key login only.** Run ssh with `BatchMode=yes`, so that a key problem fails at once instead of
  asking for a password.
- Back up a file (`scp`) before changing it, and be careful with `ur0:` and `ux0:/tai/` (plugins and
  system configuration live there).
- Never press buttons in a PSN sign-in window, and check screenshots for account details before
  keeping or sharing them.
- **Remove switch files after a test.** A leftover switch file silently turns later runs into test
  runs.
- Never call something working without a log line or a picture that shows it.

## 9.2 The connection

- The test Vita (firmware 3.60, HENkaku Ensō) runs the **ssh-vita** plugin. The PC reaches it through
  a host alias **`vita`** in its SSH config, with key login. (Keep the Vita's network address in your
  own SSH config, not in the project.)
- `ssh -o BatchMode=yes vita '<cmd>'` runs one command; `scp vita:ux0:/path .` copies files.
- The shell is ssh-vita's own, not bash. Useful commands: `ps`, `log [N]`, `apps`, `launch <TITLEID>`,
  `kill <TITLEID>`, `screenshot -`, `tap <x> <y> [ms]`, `press <button>`, `stick ...`,
  `awake on|off|status`, `sha256sum`, `ls`, `cat`, `rm`.
- `ps` prints `PID TITLEID`, then `main` (the home screen) and any running title.
- `launch` works only while ssh-vita runs as a background service with its app closed.
- On firmware 3.60 ssh-vita's kernel helper needed a patch to run in the background. Reinstalling or
  updating ssh-vita undoes it; symptoms: no background SSH, no Select + D-pad Left menu.
- Timeout = the Vita is asleep, off Wi-Fi, or ssh-vita stopped. After a reboot SSH can take 1-2 minutes.

## 9.3 What lives where

| Path | What |
|---|---|
| `ux0:app/TOMI00001/eboot.bin` | the installed program (= `build/vita/tomi.self`) |
| `ux0:data/tomi_pc/` | PC data (4 archives, 257 MB) + `MonkeyIsland101.exe`; switch files go here |
| `ux0:data/tomi_pc2/` ... `tomi_pc5/` | chapters 2 to 5, each with its archives and `MonkeyIsland10<n>.exe` (chapter 2: `1_`, `2_`, `3_` and `4_MonkeyIsland102_pc_*.ttarch`; about 200 to 245 MB each); with none there the game starts chapter 1 at once |
| `ux0:data/tomi/` | iPad data (fallback) |
| `ux0:data/TOMI00001_pc/`, `TOMI00001_pc2/` ... | saves, a folder for each chapter (up to `TOMI00001_pc5/`); the port's own settings (`port-*.txt`, `resolution.txt`, the Resolution setting) in the first |
| `ux0:data/tomi_pc/log.txt`, `log-previous.txt`, `log-previous2.txt` ... `log-previous4.txt` | the game's log, and the four runs before (with several chapters Quit starts the program anew, so one evening can fill more than one). The other chapters' logs are here too |
| `ux0:data/*.psp2dmp`, `psp2core-*` | crash dumps (how to read one: 9.8) |
| `ux0:data/tomi_pc/vgl_shader_cache/` | vitaGL's kept shaders (512 folders, made at the first start behind a progress bar) |
| `ux0:data/tomi_pc/shader_cache/` | the port's own shader cache (only with `shader-cache-own.txt`); `storing.txt` there means a start died while keeping a shader, and the cache stays off until it is deleted |

## 9.4 Installing a new build

**The first install is the `.vpk` through VitaShell.** A new `.vpk` is needed again when the LiveArea
pictures or the app's settings change. One such setting matters a lot: the port asks for the Vita's
**extended memory** through `param.sfo`'s `ATTRIBUTE2 = 12` (365 MB of main memory instead of 256;
older `vita-mksfoex` versions write 0 when not told). The setting is read from the *installed* app,
so it takes one VitaShell install of a `.vpk` that has it; the log's first lines then say
`memory: ... C heap 200 MB - the extended memory`.

After that, a code change only needs the program file replaced:

1. Build: `cmake --build build/vita` → `build/vita/tomi.self`. Note the commit it was built from.
2. `ssh vita ps` (with retries): continue only if the `PID TITLEID` header shows and no line has a
   title id other than `main`.
3. Copy: `scp build/vita/tomi.self vita:ux0:/app/TOMI00001/eboot.bin`, retried if Wi-Fi drops.
4. **Verify**: `sha256sum` on the PC against `ssh vita 'sha256sum ux0:/app/TOMI00001/eboot.bin'`. Only a
   matching hash counts as installed. Write the first 8 hex digits down with the run.
5. (Optional) back up the old program first to `tmp/vita/backup/`.

**Build what you install from a clean copy of one commit**, not from a working folder with unfinished
edits in it. Two ways have been used:

- a **fresh worktree** with a clean rebuild (`ninja clean`), with `TOMI_VITAGL_LIB=<path to the port's
  libvitaGL.a>` (built by `tools/vita/build_vitagl.sh`; see
  [Porting to the PS Vita](Porting-to-the-PS-Vita));
- a **snapshot**: `git archive <commit> | tar -x -m` into a folder (`tmp/snap/...`). The `-m` matters:
  without it the files get the commit's time, and an object file compiled minutes earlier from an
  older snapshot looks newer, so ninja keeps it. One build crashed at start-up that way: `game_main`
  was compiled before a field was added to the renderer, `renderer.cpp` after, so the two disagreed by
  4 bytes about where a member sits (the crash: program counter 0 in `Renderer::run_gpu_wait`). After
  any cancelled or restarted snapshot build run `ninja -t clean`.

**Keep the build folder of every installed build** until the next install: its unstripped
`tomi_game` is the straight way to read that build's crash dumps (9.8 says what to do without it).

**Installing a new version without a PC.** Everything can be done on the Vita itself: put the `.vpk` on the memory
card, and in VitaShell press X on it and choose Install. It goes over the old version; the bubble need not be deleted
first. The game's files, the saved games and the settings are in `ux0:data` and stay as they are. The first start of a
version whose shaders changed takes about half a minute longer (vitaGL compiles and keeps the new ones). The third
line of the log then names the version (9.6).

### The installer for players

`tools/installer/tomi_installer.py`, built into one `TOMIVitaInstaller.exe` by
`tools/installer/build_installer.ps1` (Python 3 with PyInstaller and Pillow; the program lands in `build/installer/`),
is what a player uses instead of the steps above. Version 1.2 handles all five chapters. It works like this:

1. It takes the player's own PC game folder: the "Tales of Monkey Island" folder that holds the chapters, or any
   one chapter's folder ("Tales of Monkey Island 1", its `Pack` folder, and so on). It finds a GOG install by
   itself (the registry and the usual folders), then Steam libraries.
2. It finds the chapters there and checks each one's five files against the GOG release's SHA-256s (`CHAPTERS` in
   the script) on its own. Another release, such as Steam's, passes with a warning.
3. It copies each chapter's five files (four archives and `MonkeyIsland10<n>.exe`): chapter 1's into
   `<folder>/tomi_pc/`, for `ux0:data/tomi_pc`, the others' into `<folder>/tomi_pc2/` ... `tomi_pc5/`, for
   `ux0:data/tomi_pc2` ... `tomi_pc5`. Chapter 2's `0_shaders` and `0_t3_fx` archives are not needed and are left out.
   Each chapter's exe is copied last, because the game takes a chapter for present once its exe is there. The window
   has a row per chapter; without the window, `--chapters 1,2,3,4,5` picks some of those found (all by default).
4. It copies `TOMI.vpk` (beside the program, or chosen) and puts the game's own pictures into it:
   `sce_sys/icon0.png` (the chapter screen's ship), `livearea/contents/bg.png` (the title card and the ship over a
   night sea), `startup.png` (the chapter's title) and `template.xml`. They are made by `tomi_pictures.py` from
   the chapter's `4_..._pc_tx.ttarch`: a PC `.d3dtx` is the game's header followed by a DDS that Pillow reads, saved
   as 256-colour PNGs, as the Vita wants. One app holds all chapters, so the pictures are those
   of the first chapter that is there.
5. It writes a "READ ME - how to copy.txt" with the steps.

Version 1.1 was checked by making the folders of chapters 1 and 2 (7 minutes): chapter 1 run from its made folder gives frames 1500
and 3000 byte-identical to those from the original files and 9,000 frames without a script error, and the
automatic player plays chapter 2 from its made folder exactly as from the original (160 steps to Spinner Cay's
bait shop, 0 script errors). Version 1.2 made all five chapters (25 files, SHA-256 equal
to the game's) and `TOMI.vpk` with the pictures; its window was looked at, but its Install button was not clicked in that check.

The published `TOMI.vpk` has no pictures, so the Vita shows its default ones. The installer's window is drawn with
Tk, in EB Garamond (SIL OFL); no game picture is in the program.

Without a window, run
`python tools/installer/tomi_installer.py --pc <game folder> --out <folder> [--vpk TOMI.vpk] [--chapters 1,2,3,4,5] [--no-pictures] [--check]`.
`TOMI_INSTALLER_SHOT=<png>` (with `TOMI_INSTALLER_DEMO=1`) saves a picture of the window and closes it.

## 9.5 Running the opening from the PC

A small local runner script (`tmp/vita/run_pc.sh`; `tmp/` is not in the repository) does one test
run of the opening with all the precautions above:

```bash
sh run_pc.sh r59                          # a plain run
sh run_pc.sh r59f fine-timers.txt         # with switch files
YES_TAP=1 NOSHOT=1 sh run_pc.sh r59w      # runner switches go in front
```

What it does:

1. Every Vita command goes through a retry helper (6 tries, 5 s apart); if the Vita never answers it
   stops instead of carrying on later.
2. Checks `ps`: only `main` may run. Another app → "stopped, nothing touched".
3. Saves the keep-awake state, writes the switch files, turns keep-awake on **only if it was off**.
4. `launch TOMI00001`, waits 30 s, checks `ps` again (now only the port), taps **New Game** (262, 145).
5. `YES_TAP=1`: taps **"Yes, I am!"** (388, 383) on the "Ready to start a new game?" page (shown when a
   save exists).
6. Waits 45 s for the load, then takes 10 screenshots 3 s apart, checking `ps` before each.
7. Copies the log back, kills the game, removes the switch files, restores keep-awake.
8. Prints the leftover check (`ls ux0:data/tomi_pc; ps; awake status`) and the last fps lines, and
   makes `grid.png` of the shots.

If another app appears mid-run, it removes its switch files, restores keep-awake, leaves the other
app alone and stops. (Added after an interrupted run left `fine-timers.txt` behind and made the next
runs timer runs by accident.)

| Runner switch | Effect |
|---|---|
| `YES_TAP=1` | also tap "Yes, I am!" |
| `NOSHOT=1` | no screenshots, for runs watched on the screen itself |
| `BOOTSHOTS=1` | two screenshots during start-up |
| `LOADSHOT=1` | one screenshot 6 s into the New Game load |

Run names: `rNN` plain, `rNNf` fine timers, `rNNw` watched, `rNNa/b` switch variants. Each run's
folder holds `log.txt`, the screenshots and `grid.png`. Longer plays by hand (through Flotsam) are
kept the same way: copy `log.txt` and the `log-previous*.txt` files off the Vita before the next install,
since each start moves the last log to `log-previous.txt` (and that one on to `log-previous2.txt` ...)
and drops the oldest: five logs are kept.

## 9.6 Reading the log

Lines to look for:

- the third line, `Tales of Monkey Island (tomi-vita) 1.3, built <date> <time>, data in ux0:data/tomi_pc`: the **build
  date and time** and, since version 1.3, the version (check it's the build you installed);
- `clocks: ARM 444, GPU 222, bus 222, GPU bus 166 MHz` (the first line), one line per
  switch file found;
- `memory: N MB free at the start, C heap 200 MB - the extended memory` (136 MB without it), and
  vitaGL's free RAM at the start;
- every second `fps N, update X ms, draw Y ms (game time T s)` and a `per frame (ms):` line (with
  `fine-timers.txt` also `vgl ...` timers inside vitaGL's draw and a `vgl per stretch` line);
- `long frame: N ms`, `sound drift: ... jumped`, `loading screen: on/off` (and why it ended),
  `update after the drawing`, `snapshot check: N differences`;
- `audio: peak` lines come every 5.1 s while the sound keeps up; a growing gap means the sound's core
  is overloaded;
- a freeze shows as the log stopping with only the sound's peak lines going on;
- `long frame N ms (sync to sync), timed (ms): ...`: a frame over 70 ms with its own timers. A frame
  of ~500 ms almost all in "GPU sync" was a missed signal from the graphics chip (fixed by watching
  the chip's counter, [Vita performance](Vita-performance));
- `memory now: ...` at each location change and now and then, and
  `dialogs: N running, M queued ended` at a location change;
- what the memory card took for a location's files (reads and time);
- since version 1.3, what was read before it was needed: `small files: ... in memory`, `the next places: ... loaded in
  the background`, `... more read into memory as they are packed`, `the archives' pages in memory: ...` ([Vita
  performance](Vita-performance#810-loading-what-is-read-when), 8.10);
- copies the graphics chip refused are counted and logged (they were the docks' broken pictures);
- `drawing at W x H` (`res-720.txt` / `res-640.txt`, or the Resolution setting), `glow lite / full /
  off`, `vitaGL started` (with "smaller memory pools" when vitaGL couldn't get its full size), and
  `shaders: an earlier start stopped while keeping a shader - the cache is off` (delete
  `shader_cache/storing.txt` to retry);
- `pose <agent>: no animation on the body (...)`: that agent is drawn in its bare rest pose (a
  "T-pose") this frame ([How Telltale Tool works](How-Telltale-Tool-works));
- `texture X: out of memory - not drawn`: a picture found no room in the C heap and was skipped
  instead of ending the game ([Vita performance](Vita-performance)).

## 9.7 Screenshots tear: don't believe a split

`ssh-vita`'s `screenshot` copies a screen buffer while the game keeps drawing into the buffers in turn.
At 30+ fps **1-2 of 10 screenshots come out split** between two camera shots, or show "stale tiles".
A run watched on the screen itself (r36w) showed **no split**. Weeks earlier, the "stale tiles" had
led to a costly `glFinish` sync; they were most likely the screenshot all along.

- A split or stale-looking screenshot is **not** proof of a drawing fault.
- **Wrong textures or colours** in a screenshot **are** real (r34, and the blue noise at the docks).
- To settle it: watch a run on the screen with `NOSHOT=1`.

## 9.8 Reading a crash dump

When the game crashes the Vita writes a dump (`ux0:data/*.psp2dmp`); copy it off next to the log.
Not every dump on the card is the port's: check that it names the `tomi` module. To turn the crash
address into a place in the code:

1. **Use the ELF of exactly that build**: `tomi_game` (not the stripped `tomi.self`) from the same
   build folder that made the installed program. Another build's ELF gives wrong answers.
2. **Find where the program was loaded.** The dump's `MODULE_INFO` gives the module's base address;
   it is **not** the ELF's own and differs from build to build (0x81016000, 0x8102a000 and
   0x8103d000 have been seen, against the ELF's 0x81000000). Subtract the difference from the crash
   address before looking it up with `addr2line` (VitaSDK's `arm-vita-eabi-` tools).
3. Read the log's last lines too, and the kind of error: the dock's crashes were a
   `std::length_error` in `apply_chore_props` (an agent deleted under a controller) and a
   `std::bad_alloc` (out of C heap). One crash read `draw_scene` → `Renderer::texture` →
   `load_texture` → `decode_texture` → `operator new` → `abort`: out of memory, though the log's last
   "memory" line showed only 89.9 MB in use, while the heap's area stood at 132.8 of 136 MB
   (fragmentation, [Vita performance](Vita-performance)). Look at the heap's area, not only at what is
   in use, before believing "plenty free".

**What else is in a dump.** It is an ELF file (packed with gzip), and what it knows is in its notes: `MODULE_INFO`
(which programs were loaded, and where), `THREAD_INFO` (each thread's **name**, why it stopped, and where),
`THREAD_REG_INFO` (its registers) and `TTY_INFO2` (**the last lines that the program logged**, also those that never
reached the card). So look first at which thread stopped, and write its place as `tomi_game@1+offset` (first segment,
address less that segment's beginning): that is the same number whatever address the program was loaded at. The memory
behind the registers is in the file too, as far as the Vita wrote it.

**Without the build folder** (2026-12-31). The program that is installed can be turned back into an ELF, because
`eboot.bin` is only packed, not encrypted ([Reverse engineering](Reverse-engineering), 4.8). It has no names. Build
the same commit again with the same versions of the libraries: every function comes out the same, only at other
addresses, and that build's `tomi_game` has the names. This way the crash at Spinner Cay was traced from
`pte_osSemaphoreCancellablePend` up to a `static` inside a function that three threads had come to at once ([Mistakes
and lessons](Mistakes-and-lessons), 10.3).

A crash right at start-up after a code change that adds a field to a shared class, with nonsense
like "program counter 0", points to a **mixed build** (some files compiled before the change): see
9.4.

## 9.9 Vita3K as a test bed

`tools/vita/run_vita3k.ps1` installs `build/vita/TOMI.vpk` into Vita3K (the folder in
`VITA3K_DIR`), runs it for a while, takes screenshots (`tools/vita/vita3k_shot.ps1`) and collects the
app's log lines. It refuses to start if a Vita3K is already running.

A second Vita3K copy kept inside the project's `tmp/` (its own memory card and settings) was used for
a long scripted route: New Game → the beach → the dock via an `autorun.txt`, up to 14 minutes,
reporting "reached the dock" / "CRASHED" / "no crash (150 s at the dock)". It reproduced the dock's
out-of-memory crash exactly as on the Vita, so each memory fix was checked there before a Vita run. It
also showed the start-up times of the shader cache.

What the emulator does **not** show: the Vita GPU's float-to-int rounding, uploads corrupted during
drawing, copies the graphics chip refuses, the Vita's own pthread faults (a thread made with
`sceKernelCreateThread` crashed at once in `std::condition_variable::wait` on the Vita only), and its
timings are not the Vita's ([Porting to the PS Vita](Porting-to-the-PS-Vita)).

**A third way, before either**: the game's own code as code for the Vita's kind of processor, run on a PC under
`qemu-arm` (`tests/arm/build.sh`; [Checking against the real game](Checking-against-the-real-game), 5.2). It needs no
Vita and no emulator, takes chapters from New Game to the credits by itself, and shows what the processor does not
forgive.
