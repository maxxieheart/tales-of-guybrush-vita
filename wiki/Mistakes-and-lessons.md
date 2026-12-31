# 10. Mistakes and lessons

[Home](Home) · previous: [Testing on the Vita](Testing-on-the-Vita) · next: [Tips for developers](Tips-for-developers)

Every project makes wrong turns. These are this port's, grouped by the lesson they teach, so that
nobody has to repeat them. Each line: what happened → the real cause → the fix.

---

> **Spoiler warning:** some lessons below name scenes and puzzles of chapters 1 to 3.

## 10.1 "Read the real thing, don't guess"

- **Lua disassembly was nonsense** → Telltale renumbered the opcodes → read the opcode table and the
  interpreter's jump table; renumber the port's Lua the same way.
- **Every stored false read as true** → meta-stream bools are the characters `'0'`/`'1'` → fixed; but
  `CompressedKeys<bool>` stores raw 0/1, the one exception.
- **PC textures parsed as nonsense** (width 131,121) → the PC build has its own class layouts →
  recovered from the PC exe; one member was a single value, not a list as its name suggested.
- **`.dlg` read as the newer dialog system** → in this build the extensions are swapped → always read
  the class table.
- **Vertex alpha read wrong twice** (byte/255, then byte/128 — the second fitted the rain by
  statistics) → it's a float per vertex → found by tracing the real game's vertex layout. Lesson:
  trace, don't fit statistics.
- **"Walk Radius" used as the path radius** → every path failed → the original passes 0; the decompiler
  hid the float argument in a register.
- **Directional lights pointed the wrong way**, **ambient lights summed**, **negative light not
  clamped**, **zero lights dropped** → each found from the PC shaders and oracle traces, not by tuning.
- **Look-at measured from the head** (LeChuck ~14° low) → the original turns a node at the neck.
  Five other theories were each measured and ruled out first.
- **Lighting tuned to a reference picture** ("too dark") → the reference was a different moment → the
  oracle's frame at the same moment matched. Lesson: get the matching real frame.
- **"The deck has no music in the real game either"** (a reading of the scripts) → a playthrough
  video had music there; the oracle showed the music resuming at the opening's end → the port's
  callbacks passed a Symbol where the script compares with a string. Reading scripts tells you what
  *should* happen; only the real game tells you what does.
- **A hole in Guybrush's cheek** → five causes ruled out first (bone weights, palettes, a head
  gesture, alpha cut-outs, GPU vs CPU skinning) → the PC mesh's triangle strips after the listed
  triangles were never read. The clue was there all along: `mNumTotalIndices` was larger than three
  times the triangle count. When geometry is missing, check that every index is used.
- **A flag bit nobody read** → `use_jacques` put Guybrush on the upper deck → bit 0 of a blocking
  track's flags means "off". Read every bit of a flag, and ask what the odd one out means.
- **The hotspot dim built from the PC exe's `fx_dimselection` shader** → the whole frame's darkness
  matched, but a trace later showed the real dimmed frame never draws that effect (it ends with a
  blended overlay), and an alpha-only pass first taken for the mask was the depth of field's. A
  shader in the exe is not proof that the game uses it: trace the real frame.
- **The finale's dark horizon** stayed open for days (a 0.719 ambient with no known source) → it is the
  part's own `mAmbientColor`, used when the part's light group has no ambient light; the oracle's old
  logs had shown it all along on three other parts. Look again at what is already recorded.
- **A camera that never moved** (the docks' follow camera after the Winslow talk) → the port skipped
  nav cameras without an animation, and read a dampen of 0 as "never move"; in the original 0 means
  "move at once", and the per-mode part of `NavCam::Update` places such cameras → read the original's
  whole function, including the branches the common case does not take.

## 10.2 "Measure before optimising"

- **r25 cached light sets** → slower → the ship rocks, the cache never hit. Check the hit rate first.
- **r28/r29 moved and merged data** → no change → the cost was cold memory, paid by whoever touches it
  first. A cost that moves with the code is a cache miss.
- **"407 slow visits"** → wrong count → `render_shot` without `--bench` draws only one frame.
- **r53/r54 split and reordered poses** → no gain → the big poses were in a different batch. Check
  where the time is before optimising a path.
- **r57 moved threads to other cores** → looked worse, then the same → fixed windows compared
  different scenes; after aligning, no gain; and that day was ~2 fps slower anyway.
- **"Only less GPU work helps"** → wrong → `gpu-time.txt` showed GPU ~14 ms vs CPU ~45 ms.
- **LeChuck and Guybrush silently skinned on the CPU** → found only because timers left ~2.4 ms
  unexplained. Unexplained time between timers is where silent fallbacks hide.
- **Dropping specular on lightmapped parts to speed up the beach** → no gain → Flotsam's buildings
  aren't lightmapped in the port yet, so they kept it; and the same change made buildings black on the
  Vita. Check which parts a rule really covers before measuring it.
- **"The end cut-scene runs 15 s behind"** → matched by frame numbers, while the real game under the
  proxy doesn't run a steady 60 frames a second → by the chore's own clock both run together.
- **Hitches at the first words of a conversation** → less the reading of files than the *parsing*
  of them: the world, the sound and the subtitles each parsed every chore that starts, in that
  frame, and a parsed chore is forty times its file → parse once, in the background. Measure what the
  time is spent on, not only where.

## 10.3 "The PC is not the Vita"

- **Spiky characters** → blamed on the bone array size (tested 160 / 100 / CPU; 100 "partly fixed" it
  by chance) → the Vita GPU rounds float-to-int to nearest even → `int(floor(x + 0.5))`. Vita3K hid it.
- **r34 wrong textures on the Vita only** → uploads during GPU work are corrupted there → wait before
  uploads. PC-identical pictures don't prove a GPU-ordering change right.
- **An explanation that fitted, and was wrong** (broken pictures at the docks). They looked like r34's,
  so r34's cure went in, a wait before every upload, without anyone having seen the fault happen. It
  changed nothing. What found the cause: taking one broken picture from a screenshot apart (its noise
  was another picture's data, from exactly 5,376 bytes further on), then running the game's own upload
  code and vitaGL as ARM code on a pretended graphics chip that refuses what the real one refuses:
  vitaGL's memory pool handed out pieces without alignment, and the chip refuses DXT3/DXT5 copies
  that do not start at a multiple of 16, without vitaGL looking at the answer. 17 to 20 of the docks'
  286 pictures broken, none after the change. **A cure for a fault nobody could make happen is a
  guess**, and a library's calls can fail without telling anyone: look at their answers.
- **`std::mutex` did nothing on the Vita** → weak pthread linking → `--whole-archive -lpthread`.
- **A thread made with `sceKernelCreateThread`** crashed at once in `std::condition_variable::wait`
  on the Vita (Vita3K did not show it) → threads that use the C++ library's waits are made as pthreads.
- **A `static` inside a function crashed the game** (2026-12-30, version 1.2, on arriving at Spinner Cay, once in five
  plays) → two helper threads and the main thread came to the same `static const bool ... = getenv(...)` for the first
  time at the same moment. C++ lets one of them set it up; the others wait in libstdc++'s `__cxa_guard_acquire`, and
  that waits with `pthread_cond_wait`. A thread made with `sceKernelCreateThread` has no pthread data, so
  `pte_osSemaphoreCancellablePend` read address 8: the bullet above once more, in a place where nobody had written a
  wait. There are more than 300 such statics in the port → since version 1.3 it has its own `__cxa_guard_acquire`
  (`src/platform/vita/static_guard_vita.c`), which waits with the kernel (chapter 7.2 says how to see that it is the
  one in use). The rule behind it: **a thread made with `sceKernelCreateThread` may lock a `std::mutex`, but never
  wait on a condition variable, a `std::future` or a join.**
- **One `std::istringstream` made the program 0.4 MB bigger** (2026-12-31, at the first link for the Vita): it brings
  C++'s streams and all its locales along, and nothing else here uses them → the line was taken apart by hand. Look at
  `arm-vita-eabi-size` when a new library header comes in; `<sstream>`, `<iostream>`, `<fstream>` and `<regex>` stay
  out of what the Vita links.
- **Two installs of the same tools are not the same tools** (2026-12-31): the newest VitaSDK packages on another
  machine had a newer C library, zlib and `SceShaccCgExt` than the program that had been played for hours. It would
  have been a new program in a hundred places at once → the versions were read off the installed program and built
  again (chapters 4.8 and 7.2). Change one thing at a time.
- **r55 froze on the Vita only** → a waiting job could run a job that depended on it, on the same
  thread; the PC has no helpers → waits that only wait.
- **r38 crashed at script load** → loading-screen Lua ran and drew from deep inside a resource load,
  with a 256 KB main stack → the engine turns the ring itself, on the main thread; 1 MB stack.
- **The game ran in 256 MB for weeks** → the package's `param.sfo` had `ATTRIBUTE2 = 0` (the
  `vita-mksfoex` used writes 0 when not told), so it never asked for the extended memory → 12: 365 MB,
  C heap 200 MB. Check what the package asks the system for, not only what the code does.
- **A bigger C heap made things worse** (before the extended memory) → 128 → 160 MB fixed the dock's
  `std::bad_alloc` but left vitaGL 0.1 MB, and the jungle crashed → free animations at location
  changes, heap 136 MB. On the Vita the heap and vitaGL share one budget.
- **Freeing everything at each location change** → each animation freed was read again mid-play → free
  only when memory is short. Freeing has a cost too.
- **Freeing pictures crashed the first location change** → small RGBA mip levels had quietly damaged
  vitaGL's pool long before → stop RGBA chains at 16 × 16. A crash at freeing can come from the
  upload.
- **The port's own shader cache crashed the real Vita's start** (in `vglGetShaderBinary`), though it
  worked elsewhere → vitaGL's built-in cache instead. Prefer the library's own way when there is one.
- **More threads made the drawing slower** → the mesh parts on the helper cores looked right on the
  PC, but on the Vita they took 4.3 ms against 2.2 ms on the main thread: the helpers share cores 1-2
  with the game update, so there was no idle core to give the work to → off by default. Before
  spreading work over cores, check which cores are really free on the Vita.
- **"46 MB free" and still out of memory** (a dock crash after ~25 minutes) → only 89.9 MB was in use,
  but the C heap had grown to 132.8 of its 136 MB, a third of it gaps, and a 1-3 MB picture found no
  gap → the guards looked at "limit − used" and never acted → count the gaps at half, and skip one
  picture instead of ending the game. Free memory in pieces is not room for a big block.
- **A guard that throws everything away** (the animations, under 56 MB left) → once the heap was in
  pieces it struck at nearly every change of place, 40 times in the last 48 minutes of a 75-minute
  play, each time a freeze of 1 to 3 seconds → give back only what is missing, what was used longest
  ago first (patch 0072). No run of under 20 minutes had shown it: **look at a long play's log from its
  end as well, minute by minute, not at its averages** (30.1 fps hid it).
- **Tested on the road that the Vita does not take** (2026-12-24). Patch 0043 read the inventory's pages ahead, and
  the PC's tests, one thread and the live game drawn, showed it at work. The Vita draws from the *copy* of the game,
  which knew nothing of hidden scenes, so there it did nothing for a day, until a log from the Vita said so. Test what
  is drawn with the copy (`render_shot --snap`, the game's own `snap-serial.txt`), as the Vita does it. The same with
  the over-bright docks: they showed on the PC only with both of the Vita's drawing switches on.
- **The C library is part of the difference.** With glibc's malloc a second thread that takes files apart costs the
  others nothing; with newlib's it stood in everybody's way for seconds. The PC showed it at once when the game ran over
  newlib's own malloc (chapter 5.2).
- **Half-second freezes** (seven in 64 minutes of play, always ~530 ms in "GPU sync") → the wait for
  the graphics chip sometimes missed the chip's signal and woke only at its time limit → watch the
  number the chip writes at each scene's end instead. A delay that is always the same length is a
  time-out, not work.
- **The sound's core was overloaded** (stutter growing with every location change) → the sound
  thread has the highest priority on core 2, so posing work placed there waited; the old locations'
  looping noises were still being unpacked → end them, keep short sounds unpacked, skip silent ones.
  A high-priority thread makes everything else on its core slow.

## 10.4 "Screenshots and impressions can lie"

- **"Stale tiles"** → a costly `glFinish` added (fps down to 10-13) → most likely the screenshot tool
  tearing all along; a run watched on the screen showed no split.
- **Two different problems seen as one** (r33/r34): torn screenshots (harmless) and wrong textures
  (real). Separate them.
- **The real game seemed 0.5-1 s ahead** → the oracle counted loading frames as 1/60 s.
- **"Guybrush in the foreground"** → it was Elaine.
- **"The Telltale card is blank with depth of field on the Vita"** → two runs' screenshots were a few
  seconds apart; the "blank" one showed the card leaving at the end of its shot. A PC test of a guess
  (the Vita ignoring a colour mask) was made and dropped. Check that two pictures show the same moment
  before calling a difference.
- **A "low angle with Guybrush pointing" difference** → a bad frame mapping; the port had it too.
- **"The port's voodoo swirl covers more of the sky"** → the real picture had another camera →
  measured, the swirl's size and place were the port's exactly. Again: the same moment first.
- **"LeChuck is not green enough in the opening"** → the compared frame was before Guybrush arrives,
  where the real LeChuck is not green either; the green light comes with play, in both.
- **"The chapter can be finished" is not "it looks right".** The automatic player won the chapter at
  30 and at 60 updates a second without an error while Nipperkin sat down at every choice and stood up
  at every line, seven characters had no mood faces, and Guybrush stood on his own ship with his arms
  straight out. A player saw the first of these within one conversation. Look at whole conversations
  as pictures, and let `TOMI_POSE_CHECK=1` say when a character jumps between two frames.
- **A run from New Game never sees what comes after it.** The automatic player won chapter 2 again
  and again while the ship kept its night pictures from the finale into the next game, floor pieces
  stayed off in an older game loaded later, and a game saved in the bait shop could not be finished
  (2026-12-24). Load games into a program that has played already, compare the picture before saving
  and after loading, and play on from the saved games, not only from the beginning.
- **Some forty differences that nobody had reported** (2026-12-30). All five chapters could be won, they had been
  looked at, and chapters 1 and 2 had been played on a Vita for hours. Only with the original beside the port, place
  by place and from every camera, did it show that a chest closed again, that the camera showed a pair of boots
  instead of a face, that a monkey spat no fire. Hardly one of them looks like a fault by itself: a shot of an empty
  table looks like a shot. What is right can only be seen beside the original (chapters 5.5 and 6.14).
- **"The gangplank is missing after the fire"** → the game's own swap of the plank for a burnt one.
  Check the scripts before calling a disappearance a fault.

## 10.5 "A rule pinned by one case can be wrong"

- **Which lights a part gets** was read three times from one case each (by strength, by the far distance, no reach when
  near and far are equal), and each reading failed in another place. Reading the program's own function again, whole,
  settled it (chapter 2.12, "Lighting").
- **Walk-idle rank -1, then -3, then -30000**: -3 was pinned by a real-game case that the opening chore itself
  explained. Look for a second case that could prove the rule wrong. (In the end it was measured: -1000, patch 0105.)
- **The tree mixer** fixed LeChuck's hat but raised MonkeyB's hand, so all layers of all controllers went into one
  row. That was wrong as well: in the original each controller is mixed on its own and then enters at its height
  (measured on 2026-12-30, patch 0105, chapter 2.7).
- **"Hold the first frame of the upcoming block"** is right for node animations, wrong for bones (bent
  LeChuck's wrists). A narrower form was right for bones: only for an agent **none** of whose
  animations in the chore has started or ended yet (Marshall waiting on the beach). It was checked
  against the cases that had matched (heads, the end cut-scene, the opening's shots).
- **A priority test via `ControllerFind`** was weak: it returns one of several instances of an idle.
- **The look-at "cover rule"** fixed Guybrush's head at Winslow but made the Elaine conversation
  worse; the second case pointed to the real rule ("look-ats off" that hold). Check a new rule against
  the cases that already matched.
- **Four rules that were one.** A finished pose holds; a pose holds into the next round of a loop; the
  first frame is held before its block; the weight follows the keys after the block. Each was found
  by one real case and was right for it. Together they are one plain rule, "an animation counts by
  its keys at every moment", and what lay between them was wrong all along. When the third exception
  to a rule turns up, doubt the rule.
- **And three more that were one** (patch 0060). An animation's single place for the whole agent was
  used for an attached rope, for one idle and for one camera, each against the real game. Chapter 2
  showed the rule: it always counts, unless the chore's resource is marked. In chapter 1 twenty camera
  shots had been wrong for two weeks, and nobody had seen it, because a shot of an empty dock looks
  like a shot.
- **A fix that overshot**: the running fix ranked the bare walk over every chore, and weeks later
  Guybrush walked instead of floating in the end cut-scene. A rank change needs a look at the
  cut-scenes too.

## 10.6 "Small sloppiness, big hunts"

- **Removing debug lines with `sed '/TEMP/d'`** deleted a real call on the same line (the finish of a
  pending pose); the bone check points caught it. Put debug code on lines of its own.
- **CRC constants computed at start-up in another file** came out wrong (the CRC table wasn't built
  yet). Compute on first use.
- **0/0 at the first mouse frame** made a NaN rotation; with NaN every trigger box "overlapped" and a
  dialog started and ended the walk.
- **Trailing spaces in names** (`"fx_lightningstorm.chore "`, a light name) made lookups and a
  real-game test silently miss.
- **A random idle change** made every run different (the generator was the scripts' shared one,
  reseeded from the clock) → its own generator with a fixed seed.
- **A per-agent texture-animation fix lost the stars**: a chore agent named "default" means the
  controller's owner. And inside a nested chore it means the agent that lists the nested chore: taken
  as the outer owner, the beach's paper only blinked in place while its parent moved.
- **Every new agent forgot every remembered answer.** Making a property set counted as a structure
  change, and the dock's 20 new effect agents made 3-9 s of slow frames on the Vita. Ask what a change
  can really affect: a brand-new set nobody inherits from affects nobody.
- **A fix that made something quadratic.** After that change, opening a location searched every
  property set for every set (the dock: 2,363 million instructions) → count heirs per parent as
  parents come and go (206 million). Measure the cost of a fix in the biggest location too.
- **A system tied to the wrong key.** The walk animator ran only for agents with footstep sounds, so
  Nipperkin (no sounds) slid. In the original the footsteps listen to the walk animator, not the other
  way round.
- **Handles by memory address.** The scripts' handles to agents and threads were addresses; an ended
  thread's or a closed scene's address soon belongs to a new one. Results: a view that stopped
  answering at its eighth opening, `ThreadIsRunning` saying a location change was still going on (a
  random hang), and `ThreadKill` able to stop the wrong thread → handles are numbers never used twice,
  and closed scenes' agents leave the table.
- **A reference into a list that grows.** Path finding kept a reference into the vector it was adding
  to, and read freed memory: a wrong path or none, at random. Found only by playing the whole chapter
  under AddressSanitizer.
- **The Wii unpacker** joined the archive's absolute build-machine path and wrote 37 MB to a folder at
  the root of the system drive → it now keeps only the file name. Watch where tools write.
- **An invalid A/B**: a new untracked file missing from the comparison worktree made the "after"
  build silently the old one.
- **Leftover switch files** made later Vita runs into timer runs.
- **Unfinished edits got into a Vita build** (r16) → build comparisons and installs from a clean
  checkout of one commit.
- **A negative number used as "no value".** The stick's left and down are negative, so they became
  "use the cursor's position" and Guybrush walked one way only. Use NaN or a separate flag.
- **A report isn't always what it seems.** "LeChuck in front of the camera" was the inventory tab
  drawn huge after a failed close-up. Read the log and screenshots before guessing.
- **A guess from coarse samples.** "The walk cycle jumps 0.1 s at the stairs" came from samples 0.1 s
  apart; per-frame samples showed small steps at turns instead.
- **A change that only worked on the PC.** The half-size rain switched drawing targets mid-scene; the
  Vita lost the depth and the whole picture hazed. Every drawing change gets looked at on the Vita.
- **A timer run that measured the menu.** The New Game tap missed, and the run timed the main menu.
  Check the screenshots of every run before trusting its numbers.
- **One variable for two jobs.** The nearest-walkable-point search kept the target and the best
  candidate in the same variable, so it measured from the wrong place. It went unseen until walking
  was compared with the real game for the first time: compare every system at least once.
- **Stubs that silently do nothing.** `Save` of the preferences, `CursorSet`, `EngineQuit`,
  `GetAverageFrameTime`, `TextGetNumLines`, `TextAdvancePage`: each a stand-in that returned nothing,
  each a visible fault (settings forgotten, a vanished item, a black screen at Quit, a dead hotspot
  key, broken scrolling, no way to skip a line). A survey of every call site in the PC scripts and data
  then found 12 more on live paths (`api_extra.cpp`). Later, `ControllerDisableTimeSync` (a flag that
  did nothing) and `SoundPlay`'s ignored volume and fade-in made the jungle's monkey calls jump and
  blare. Survey call sites instead of waiting for reports, and check that every argument is used.
- **Keeping what the original frees.** The port never freed finished controllers; on the beach they
  piled up to thousands and the chapter card "never left". Later the scripts' sounds outlived their
  location: each jungle screen added another set of looping monkeys, boars and bees, still playing at
  the dock. Ask where the original lets go of things.
- **Stand-ins that hid the real rule.** The vignette needed a reversed winding and a mirrored texture
  to look right; both were really the missing half turn of the camera-facing rule, which then also
  fixed the inventory's combine circles. When a fix needs a special case, suspect the general rule.
- **A loading-screen rule that assumed a fast game.** "End after one smooth second" never came true
  on a location that runs slowly, so the loading screen stayed for ever. Give every wait a time limit.
  (Later every loading screen ran into that limit, 4 s, because the frames just after a load are
  never smooth; it now ends after half a smooth second.)
- **A frame-rate rule that counted loading.** The Frame Rate setting "Auto" counted each loading
  screen as a time when 60 could not be kept; after five location changes it wanted a whole minute of
  light frames before it tried 60 again → loading is not judged any more.
- **An order that came from the loading order.** Opaque parts were sorted by their GL names and
  addresses, so by the order they were loaded in, and of two parts at the same depth the first drawn
  wins. Loading ahead changed the order and the pictures → sort by the order of first use.
- **Work done again at the moment it is shown.** A sound's length came from reading the whole file
  (1.4 MB) once more; the specular fit computed 120,000 powers in the frame that first showed a model;
  the game's automatic save copied every changed property set in one frame. Each was a hitch of
  0.15-0.6 s → do it while loading, in the background, or a little each frame.
- **Two oracle runs at once** killed each other's game (the runner stops any running copy first).
  Shared tools need a lock, or one user at a time.
- **A "Vita compile check passes" that never ran.** The command couldn't find `cmake`, and an output
  filter hid that message, so a passing Vita build was reported several times, falsely; a missing
  header then broke the real Vita build. Check that a check actually ran (look for its own output,
  not just the absence of errors).
- **A fidelity bug that was chance.** The Telltale card's ripple looked three times too bright; after
  long work it turned out to be the random phase of an idle, reversed in a second real run. Before
  hunting a difference in anything an idle drives, **run the real game twice**.
- **"Extra" real draws caused by the measuring tool.** The inventory tab showed in the real game only
  because the oracle parks the mouse over its trigger. Ask what the measuring setup itself changes.
- **The PC stalled for seconds one day** → other heavy work was running on the same PC. PC timings
  are noise when other work runs.
- **The same fault fixed twice in parallel** → two changes each added "a location change ends the
  dialogs" (one in the script manager, one in the world) → with both, arriving at a new location
  crashed → the duplicate was removed. Before fixing an open item, check the log and the recent
  commits for the same fix.
- **A new test overwrote two existing oracle scripts.** Check a file name is free before writing.
- **A mixed build crashed on the Vita**: a snapshot extracted without `tar -m` kept an object file
  from an older snapshot ([Testing on the Vita](Testing-on-the-Vita), 9.4).
- **A helper in the wrong library** broke `script_run`'s link. Build every program before calling a
  change done.
- **The drive holding the project disconnected** during a long test run (it was nearly full at the
  time, which may have caused it); a run of all the Voodoo Lady's and the lab's actions was cut off.
  Watch the free space (old worktrees, build folders, shots and emulator copies pile up) and re-run
  whatever was cut off.

## 10.7 "Small things the original does that matter"

Each of these was missing at first and broke something visible:

- the boot script is queued, not run at once; `_project.lua` runs once at start-up;
- `InputMapperDeactivateAll()` before each Lua restart;
- `error()` doesn't throw;
- camera-change callbacks run as direct calls, also on chore camera switches;
- "Scene: Start Visibility" at set-up; the `_shadow` and `obj_lookAt` helper agents;
- referenced scenes' agents merged in; `SceneGetAgents` in file order;
- `DoString` (PC menu buttons);
- dialog background chores loop; single-clip walk idles wrap;
- tracks hold their first key before it starts;
- nested chores' attachments made at activation; their keyed properties weighted;
- a sound's drift resync, and the clock that stops while loading;
- finished controllers freed (the port: after 2 s);
- property callbacks get the key's name as a string;
- nested chores' spoken lines; blocking tracks with flag bit 0 left out; animations that hide single
  textures; `ChorePlay`'s agent pairs;
- a bare forward animation above the idle;
- camera-facing meshes turned half a turn about the up axis;
- texts depth-tested, at their own depth with "Text World Space Z"; texts drawn at their "Text Render
  Layer"; "Text Background" boxes (the game's fades and dark sheets);
- the preferences saved to `prefs.prop`; Quit ending the program;
- a scene agent's start visibility hides its whole scene; a location change ends the dialogs, the old
  location's chores and animations, and the sounds its scripts started that do not drift;
- CR and LF each a line break; each texture's own wrap mode; triangle sets on their own bones;
- finished poses holding; nested chores' values layered by priority; `ChorePlay`'s priority;
- animations counting by their keys, not by their blocks; a clip's end showing its last frame; the
  priorities scripts give deciding whose pose is on top; three idles at once; "User Idle N" while the
  player chooses; "default" meaning the player of a chore for its bones too; keyed sizes;
- camera cuts for a scene that is not open; lines that borrow another line's recording;
- target-less look-ats ("look-ats off"); a camera's keyed field of view ending with its chore;
- a looping chore's poses holding over the loop's start (no T-pose); every agent with a walk
  animation walking; an agent not yet animated by a chore waiting in its next animation's first frame;
  a nested chore's "default" meaning the agent that lists it;
- the walking and running speeds kept in the clips' keys (Guybrush on Flotsam: 1.6 and 3.2 m/s);
- nav cameras without an animation that place themselves; a dampen of 0 meaning "at once";
- "Game Selectable" as the one flag for what can be clicked (`AgentSetSelectable` writes it);
- time sync off (`ControllerDisableTimeSync`) and drift (`ControllerDrift`) on sounds; `SoundPlay`'s
  volume and fade-in;
- a part's own ambient colour when its light group has none;
- a saved game remembering the bone a thing hangs on;
- the PC's choice of the three nearest point lights;
- `Symbol == string` in scripts;
- what an inner chore does counting only for the agents that list it; several that place one agent mixed;
- the sounds of inner chores and of idles; a sound going round only if its time keys do; a sound of one
  channel at 71 % on each side;
- a bone staying where the last animation left it; a look-at turning a thing that has no animation at all, and one
  without a node of its own setting the bone instead of adding to it;
- dialog choices that stand in when nothing else is left; clicks and triggers finding what hangs on a bone; attaching
  to "nothing" meaning to let go;
- lights chosen for each part, by the part's own sphere; see-through parts in the order their agents were made;
- chores, moods, idles and walks each at a height of their own, and each controller mixed by itself before it meets
  the others;
- poses that stand: what fades out leaves a bone where it is; a mood that lasts as long as the conversation, not as
  long as the line;
- "cam" as the camera in use; cameras and use positions that hang on a bone; following cameras that glide in space;
- a lamp's two distances, the lights of the group "default" for a part without any, lamps that take light away, parts
  that shine by themselves;
- a change of layer putting a thing behind the others of its new layer; which see-through parts leave depth; what may
  glow and what hides it.

The bone and the look-ats had been wrong from the start and the automatic player won the chapter all the same: it asks
the scripts for the idol wheels' state and knows the way. **What a player has to read off the picture (a puzzle's faces,
a pointer) needs a look at the pictures.**
