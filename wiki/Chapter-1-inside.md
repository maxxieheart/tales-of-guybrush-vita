# 6. Tales of Monkey Island: what we learned about this game

> **Spoiler warning:** this page gives away the story and puzzle solutions of all five chapters. The sections that do so carry a
> warning of their own.

[Home](Home) · previous: [Checking against the real game](Checking-against-the-real-game) · next: [Porting to the PS Vita](Porting-to-the-PS-Vita)

Facts specific to *Tales of Monkey Island* chapter 1 ("Launch of the Screaming Narwhal"), mostly
about the boot sequence and the opening on LeChuck's ship, where most of the comparing was done; the other
chapters have sections of their own at the end. Names are the game's agent and file names so you can find them again; no game content
is reproduced.

6.1 to 6.9 are chapter 1; 6.10 is chapter 2 ("The Siege of Spinner Cay"), 6.11 chapter 3 ("Lair of the Leviathan"),
6.12 chapter 4 ("The Trial and Execution of Guybrush Threepwood"), 6.13 chapter 5 ("Rise of the Pirate God"), 6.14 what
holding all five chapters against the original brought.

---

## 6.1 The releases and which one the port uses

- **iPad HD v1.1**: the engine map (symbols). Its data was the port's first choice: PVRTC textures
  are the Vita GPU's own format, scripts are plain Lua, the data was cut for small memory.
- **PC (GOG)**: the port was later switched to **the PC release's look**, so the Vita now runs the
  **PC data**, with the PC executable copied next to it for the script key. The real PC game is the
  ground truth.
- The iPad release is **simpler** than the PC one in ways that show: no depth-of-field shaders, its own
  logo screen, simpler effects, **no rain at all** (the iPad prologue has no rain code or rain agents),
  a black vignette texture (so the vignette never shows), flatter lighting (the first wide shot has
  contrast ~2 against 14-22 on the PC), touch-redrawn interface pictures.
- iPad vs PC assets: 764 of 798 shared textures are close (mean difference 3/255); 356 shared meshes
  match (the PC's have 5-12 % more vertices on characters).
- **Chapter 4** exists only as an iPhone build with a newer engine branch (newer animation and chore
  formats) or as PC data with encrypted archives. The port uses the PC data, as for all chapters (2026-12-25).

## 6.2 Boot

- `_system.lua` runs after every Lua restart (it registers the loading screen call, platform checks,
  adds the logic, UI, dialog and subtitle scenes). `_project.lua` runs **once** at start-up (save name,
  the **audio mix**). Then `_boot.lua` is queued.
- The iPad `_boot.lua` goes into Telltale's **store front-end** (`cms_ui_main.lua`) if it exists; it
  needs downloaded store data and never reaches the menu offline (the "2 known store errors" of early
  runs). The port reports that file as absent (`TOMI_STORE=1` keeps it), so the game goes: legal
  screen → episode boot → main menu.
- PC menu buttons store their action as a string run with `DoString`. Until `DoString` was ported the
  "Yes, I am!" button silently did nothing (the iPad scripts never call it).
- New Game: "Ready to start a new game?" (shown when a save exists) → `Game_New()` → `Prologue.lua` →
  `adv_ocean_demo.scene` (**347 agents**) plus 12 UI scenes; about 900 agents after the opening.

### The menus (checked end to end on 2026-12-17)

- **The main menu's six buttons are never linked for a gamepad** (`Buttons_Add` without
  `Buttons_SetVertical`; the New Game and Quit pages and the dialog boxes do link theirs). On the PC
  the mouse's roll-over picks one. The port's own Lua after `menumain.lua` (`port_menu.cpp`) links
  them in a round column, so the Vita's d-pad moves through them and Cross presses one (e0ad250).
- **The highlight**: the selected word grows to 1.1 through `ChorePlay`'s agent pair (chapter 2.6);
  it never showed in the port before e0ad250.
- **Settings** has no d-pad handling of its own. The port's Lua adds it (24cf5f4): Up / Down go
  through the shown page's title and its rows in screen order (Gameplay: hints, pop-up text,
  subtitles; Audio: music, voice, sounds; Graphics: FPS counter, depth of field, frame rate), marked
  with the menu's own selection arrow; Left / Right turn pages on the title, step a value or switch
  On / Off; Cross switches or turns the page. All of it goes through the menu's own click handler, so
  the settings are set, shown and saved as by touch. A tap forgets the d-pad's row.
- **Save & Load** already had d-pad handling (Left / Right the slot, Up / Down the story text). Its
  "story so far" text scrolls since db897b7, goes behind the frame since 987663e and shows only the
  four lines of its box since patch 0032 (chapter 2.12, "Text"). Save and Load themselves have
  no d-pad handling: they are tapped.
- **Where the game saves and where not** (checked 2026-12-23): in a conversation the save page
  refuses (the game's own rule); with the map open it saves, and loading puts Guybrush back at the
  place under the map. Saving, saving over, loading from the pause menu and the title screen, the
  autosave and Resume Game were all checked with clicks on the PC; the automatic player saved at 100
  points of the story and each save was loaded, saved again and compared part by part (chapter 2.13
  for the three faults this found).
- **Quit → Yes** ends the game (`EngineQuit`, 065a947); it used to leave a black screen.
- **The settings are kept between launches** in `prefs.prop` (17f0b40), and save dates look as on the
  PC on the Vita too (56ede72). See chapter 2.13. The save slots' descriptions (place, date, story)
  are kept in the preferences too, so they also needed 17f0b40.
- **The pause menu and the inventory already work with the d-pad** (checked, nothing changed): the
  inventory links its 20 slots itself, and Cross picks the selected item up as a tap does. **Load from
  the title screen** goes straight to the save (no confirmation, as the script means). The left stick
  in menus steps once per direction change, as the original's handler wants.
- **Go To** (the port's own, 2f25a5b): a fourth row in Settings > Gameplay, built from
  copies of the game's own row parts, jumps to a place of the chapter: Prologue (the ship), Beach,
  Dock, Voodoo Lady, Lab, the jungle (`FlotsamJungleDay_1`), Finale. Chapters 2 to 5 have their own lists of
  places (3 to 5 since 382adb8 and fb55193). Go closes the menu, turns the
  tutorial hint off and calls `Game_EndScene` as the scenes' own exits do. The row reads like
  "Voodoo Lady < Go >"; Left / Right choose, Cross goes. Its Go button is the Subtitles button
  narrowed by "Render Axis Scale" (0.3), but the click box ("Extents Min / Max") is not changed by that
  scale, so a tap on the right arrow pressed Go. The port now narrows Go's box itself (c934ea9,
  7dfe52d): arrows at 2.80-3.44 and 4.98-5.62, Go at 3.67-4.75 in the row's frame.
- **Languages** (the port's own choice on the title screen; the PC game itself takes the file named
  in `prefs_language.prop`): the plank under the main menu, where the iPad's menu has its language flags,
  shows a **flag per language in two rows** (English, French above; German, Russian below), the
  chosen one bright and the others faded (b4862ac, 426497e, 663a6dc, ebd0b7c). A tap on a flag chooses
  it; Cross steps to the next. The choice is kept with the preferences. The voices stay English (as
  in the PC release). The flags are drawn by the port in code (the PC data has no flag pictures); the
  **Russian letters** come from the free font PT Serif Bold (SIL Open Font License,
  `tools/fonts/make_cyrillic.py` → `src/engine/render/cyrillic_glyphs.inc`, 66 letters, one 2 MB
  page per loaded font; 36cc58f). `TOMI_LANG_NAMES=1` shows the language's name instead of flags.
  Which language each release has: [chapter 16](Hidden-content).

## 6.3 The opening

> **Spoiler warning:** the opening of chapter 1, and its end cut-scene.

- About 100 seconds, run by the dialog `cs_demoOpening` and the chore
  `demo_cs_demoopening_e1_25.chore`. LeChuck's lip sync alone has over 200 mouth keys.
- Shots: night storm with the title card, the LucasArts card swapped for the Telltale card at
  16.25 s by a keyed string, a wide shot (sky domes and ocean lit only by ambient lights), the
  "Deep in the Caribbean" shot, the ships, LeChuck with the monkey, Elaine tied up, the over-the-shoulder
  shots, the deck.
- The opening clock runs with the game's total time; camera cuts at about 40.6 s and 76.4 s of chore
  time. The real game's shot timing per line still varies about 2 s from run to run.
- **Guybrush is attached to the moving ship** (`obj_shipPirateB`) for the opening (a chore
  attachment); without it he ended the dialog in the wrong place.
- **The ships rock**: `obj_shipPirate_waterMovement.anm` and the violent version are node animations
  on the ships. LeChuck's height swings between 0.76 and 1.43 during it — so world-space heights are
  not comparable between runs.
- **Rain**: three additive spheres (`fx_sphererain1-3`, PC up to 6) under `fx_rain_parent`, which the
  prologue's camera-change callback attaches to the view camera. The streaks are texture animation
  (translate, scale 1.7 × 1.9, a few degrees of rotation). Rain is the GPU's biggest single cost on
  the Vita (about 3.5 ms).
  - The rain holder's spot in front of the camera comes from a **2 s loop** (`fx_sphererainidle.chore`)
    nested inside the storm chore (`fx_lightningstorm.chore`), which offsets it 0.11 m and turns it
    91.6° with a slight sway. The port ignored nested chores' placement until b4a0dd1; the camera-
    held sphere then sat on the eye and put ten times the rain on the lower half of the deck view.
    After the fix the deck's added rain is 0.69 (real 0.66), the lower half 0.42 (real 0.44).
  - To measure rain alone, the oracle saved the real game's picture **just before the first and just
    after the last rain draw** of one frame (`rainsnap.txt`); the port does the same by showing and
    hiding the rain.
- **Lightning**: `light_lightningShips` switches to `fx_lightningstorm.chore` through its idle. The
  storm's idle has a random speed (0.85-1.15) and start point, so **flashes are random in the real game
  too**.
- **Title cards**: additive glow copies lit only by `light_logos_glow`, kept at 0 between pulses. With
  lights wrong they turn flat white.
- **The rock island's haze** is three see-through mist meshes (`fx_smokewavebocean1-3`) over the sea.
  They were invisible until PC vertex alpha was read as a float.
- **The vignette**: four quads in `fx_overlay.scene` drawn with reverse-subtract blending. In the real
  game **the bottom-right corner is never darkened**: one panel gets another's matrix with the
  unmirrored culling and never shows. The port copies that.
- **30 `fx_fireMonkey*` effects** stay hidden through the whole opening.

### LeChuck and the monkey

- LeChuck holds MonkeyA through `sk14_action_raisemonkey.chore` (nested in the opening chore), which
  **attaches the monkey to LeChuck's `wrist_L` bone**. The attachment is made when the chore becomes
  active, not per block.
- His body turns about 138 degrees through the hold-monkey clips; with layers mixed by priority he
  faces Elaine.
- **"The monkey looks wrong"** was reported several times and had three causes, fixed in turn: layers
  applied in start order instead of priority; two equal-ranked layers averaged; the walk idle ranked
  too high (it belongs under every chore; its height, -1000, was measured later: chapter 2.7).
- The monkey's **clouded eyes** (`fx_cloudedEyes_monkeyA`) are a mesh with no vertex weights that
  borrows MonkeyA's skeleton ("Render Share Skeleton With Agent"): each part follows one bone whole.
- In the monkey close-up the camera is **inside LeChuck's hat** in both games; a pose 10 cm too crouched
  put the brim into view as a dark wedge.

### Elaine

- She sits tied inside a rope coil (`obj_ropeElaine`) attached to her root bone via "Scene: Attach
  Node".
- Her tied-up pose comes **only** from dialog background chores (which must loop).
- Her hair and LeChuck's feather move through `PlayAnimation` (bare clips, not chores).
- The foreground figure in the over-the-shoulder shots is **Elaine** (purple bandana), not Guybrush.
  Guybrush is about 130 units away on the other ship then. In the real game he does not move at all
  while nobody sees him.

### Moods and voices

- Moods switch at the same points every run (Elaine Default → Angry → Stern → Worried → Surprised...;
  LeChuck Default / Devilish / Surprised / Angry).
- 1,646 voice lines in the chapter, 5,791 seconds of speech. PC voices are mostly Ogg `.aud`.
- **"LeChuck says 'monkey' twice"**: long frames at a camera cut made the port's game clock lose
  ~0.8 s (the clock was capped at 1/15 s per frame); the engine's drift resync then jumped every sound
  back. Fixed by raising the cap to 0.5 s (and stopping the clock only under the loading screen).
- **"Subtitles missing at the end of long lines"**: the subtitle box shows "Max Lines To Display"
  lines; the original pages through the text by time. Implemented the original's paging.
- **Guybrush silent in the end cut-scene** (`cs_demoEnd`, seen on the Vita): three of his replies
  sit in chores nested inside `demo_cs_demoend_e1_35`, and the port took lines only from a chore's
  own resources. Fixed in 35673e7 (chapter 2.6).
- **A spoken line can be skipped** with the right mouse button (Circle on the Vita) since ab6e7d4;
  the ship's wheel line then ends at the click and the dialog goes on.

### The end cut-scene (`cs_demoEnd`, after the explosion)

> **Spoiler warning:** how the ship part of chapter 1 ends.

Checked shot by shot against the real game on 2026-12-17 to 2026-12-21, after play on the Vita
showed the part after the explosion still differed. What was wrong and what fixed it:

- **The logo card** showed a full-screen mirrored parchment with "TALES OF" several times. The banner
  slides in by moving its texture, and its texture is marked "clamp"; the port repeated every texture.
  Fixed by reading each texture's wrap (c8f009d, chapter 2.12). The same fixed the teal night-flight
  view.
- **The credits' lighting**: three nested lighting chores (night, dawn, day) were written in turn, so
  the night flight was lit like dawn. Now layered by priority, the contribution squared, and the
  chore's own keys left alone (c8f009d, 0020be2; chapter 2.6). The 84 light values are within 0.05 of
  the real ones.
- **The credits' lines overlapped**: CR LF counted as one line break (bd8510e, chapter 2.12).
- **The camera "inside LeChuck"** after his strike: the camera matched the real one; LeChuck's pose
  didn't. The real LeChuck keeps the grab animation's last pose; the port let him stand up into the
  camera. Fixed with the held-pose rules (chapter 2.6, "Finished poses hold"); LeChuck's root and
  wrist now match to the millimetre.
- **Guybrush fell out of LeChuck's grip** at 15.8-17.6 s (the cutlass vanished with him) and stayed up
  at 24.2-26.4 s: two more held-pose bugs (845b480). Real against port over 23-63 s: Guybrush's
  place 0.105 → 0.007 m mean.
- **Guybrush walked instead of floating** on his way to the plank: the bare walk animation ranked over
  the chores (990e5d8, chapter 2.7).
- **No timing lag**: the port's cut-scene runs with the real one (a "15 s behind" came from matching
  frame numbers; chapter 5.1). The last part (the ship's windows, the hull, a sun in a blue sky to
  the end) is the same in both games.
- Still open: the port's voodoo swirl covers more of the sky than the real one (its size and place
  not looked at); the cut edges at 24.1 / 26.3 s.

## 6.4 The deck after the opening

> **Spoiler warning:** the ship's puzzles in chapter 1.

- **Checked against the real game and matching:** walking up the deck stairs (path, height on the
  stairs, speed, arrival at 4.4 s, all within ~3 cm; the turning now too); a target off the deck
  (the nearest walkable point); taking the voodoo recipe (Guybrush's end place within 2 cm, the same
  cameras). Root, pelvis and head stay within ~5 cm on the stairs; wrists and ankles drift 15–30 cm
  after the sharp turn because the step cycle is about two frames behind (open, minor).
- **Every one of the ship's 47 interactions** (`use_*`, `combine_*`, `hint_*` in `demo.dlg`) runs to
  its end without a script error (`tests/port/run_demo_items.lua` runs them one after another). One
  exchange (combining the cutlass with the root beer) has no lines and no chore; it ends at once, as
  in the original.
- **And they match the real game** (oracle `allitems.txt` / `allitems2.txt`: all 47 in turn, with
  Guybrush's place, the camera and the mode at each one's start and end). The real run got through
  26 before the game stopped by itself; the other 21 were run from a fresh deck in both games. Every
  item ends with Guybrush at the same place under the same camera; most last the same within 0.05 s.
  The differences are explained: the real game's own loading stalls (+3.5 s, +3.6 s, +0.4 s, +5 s in
  four items) and "deck time" (the deck's idles and LeChuck's ship's rocking at a different phase).
  Run alone from the same idle time, `use_cutlass_chuckThePlant` follows the real Guybrush within
  ~0.1 m, and `use_breathMints_elaine` is identical frame for frame.
- **`use_jacques` was the one real fault**: the port put Guybrush on the upper deck at (-0.83, 1.37,
  -8.40); the real one stays where he is. The chore's blocking track has flag bit 0 set, which means
  "off" (chapter 2.6). Fixed in 6d934be; the item now matches the real one frame for frame, camera
  included.
- **Running** (R held on the Vita) moved Guybrush with his legs still; fixed in 7b8aa69 (chapter 2.7).
  The step cycle is now 1.2-1.4 × faster than walking.
- **Guybrush's left cheek had a hole** on the deck when he faced right (seen in a Vita screenshot): the PC
  mesh's triangle strips weren't drawn (chapter 3.7). Fixed in 788668f, also the pirate ship's
  windows.
- **The hotspot key** (L on the Vita) showed nothing until fd1c296; it then darkened the deck except
  the usable objects (still not quite the real game's look), and since f6f3121 it shows **the names
  of the usable objects** instead, a change of the port's own (chapter 2.12).
- **Inventory**: a held item shows as the cursor (6b3d737), and an item put on a golden combine circle
  no longer vanishes (c1354e1, the camera-facing rule).
- **Every combine failed**: mints + root beer played the failure. The script compares a
  Symbol with a string, which the port's Lua never got right (47a92f5, chapter 2.3). Now the circles
  light and the success line plays, as in the real game (oracle `combine.txt`).
- **An item scene did not stop the ship's background chatter**, which could talk over the item's lines
  (5b7e1f5, chapter 2.10).
- **The pirate ship's rope hung through Elaine's legs** after the bottle scene (seen in a Vita
  screenshot): fixed in ec4a03c (chapter 2.6). Rope minus Elaine: real (0.46, 6.02, -1.49), port
  (0.82, 6.30, -1.42).
- **The tap targets match the real game** (oracle `pickmap.txt`, a 48 × 24 grid of
  `AgentAtScreenPos`): LeChuck, Jacques, and a large area of the Rock of Gelato (its box covers the
  upper deck behind Guybrush in both games).
- **The monkey coffin** has its reflection-map sheen (6f84805), and the characters their specular
  highlights (68fb480); both not yet seen on the Vita.
- **The deck's music** comes back after the opening, as in the real game (6809475; chapter 2.11).
- Seen, not changed: on the deck the real sky clouds (`obj_skydomeClouds`) sit at a height between
  two of their chores' values (a blend by weight); the port's alternate between the two.
- **Fixed after the first play on the Vita:**
  - The **inventory** never opened: `SceneHide` must hide the scene's own agent too (chapter 2.12).
  - The **recipe close-up** didn't start (a script-thread error in `examine.lua`), and its leftover
    inventory tab was drawn huge on the right, where it looked like LeChuck in front of the camera.
  - The **sword vanished** at the grog barrel: an animation's visibility track (chapter 2.6).
  - An **orange patch** on Guybrush's hand after the explosion: a texture name with a trailing dot.
  - **Walking with the left stick went one way only**: left and down are negative, and the port took
    a negative position to mean "use the cursor". "No position" is now NaN.
  - Not differences: the close-up's missing subtitles (the oracle's preferences), and its camera (the
    random idle, once aligned).
- An autosave `101_auto.save` is made after the opening; loading it skips the opening (the prologue
  checks the last script).
- Cameras: `cam_nav_wobbleAnimation` (a rocking camera on a dummy) and three more switched by trigger
  boxes as Guybrush walks. The wobble-position nav cams are "Always Active".
- Walk boxes `obj_shippirateb.wbox`; walk 1.6 m/s; wooden footsteps by the heel bones.
- Selectables: the wheel, Jacques, LeChuck, the recipe. Clicking LeChuck runs a close-up dialog.
- LeChuck's idle after the opening is a 70 s chore that also places the ship and the nav cameras; the
  monkeys' idle walks all three monkeys.
- The green glow around LeChuck is `fx_energyLeChuckA/B/Monkey`: camera-facing spheres with blend
  mode 5. Glow balls pulse each with its own phase.
- The cabin door was **bright blue**: the port summed all ambient lights; the real game uses only
  one. After the fix the panel is (46, 58, 95) against the real (54, 64, 84).
- Comparison results: Guybrush within 0.12 of the real game all along; Elaine, Jacques, LeChuck within
  0.12 but for single samples; the camera's bobbing the same; deck lighting 0.98-1.03 per frame. Only
  the grate monkeys differ (random idles).
- 105 agents the port doesn't draw on the deck are hidden in the real game too.
- **The real frame's extra draws are all explained; none is a fault** (found by matching the proxy's
  saved textures against the archives' pictures):
  - **The inventory tab** at the right edge: background, frame, orange arrow, nine light-shaft strips,
    a glow sphere and the tutorial text. It shows only because the oracle parks the mouse over the
    tab's trigger. In normal play it slides out when the cursor goes there, in the port too.
  - **The voodoo swirl drawn twice and LeChuck's beard swirls**: the glow effect's colour pass and
    alpha pass. The port has both.
  - **The glow balls** (voodoo glow balls A–G and the energy spheres) each pulse their transparency
    on their own random idle, so how many show at a moment is chance. One ball is drawn with a
    different blend setting that gives the same picture with its data; it also carries a greenish
    colour value whose use couldn't be read (minor, unexplained).
- **The rock island's place in the sky is chance.** Its idle is a 300 s orbit with a random start;
  the real game put it at the same spot in two runs only because the oracle fixes the clock, which
  the scripts seed their random numbers from.
- **The deck "looks softer" in the real game**, but no cause was found. Ruled out: a blur after-
  effect (the real depth-of-field step returns the sharp picture in focus), the rain texture's mip
  levels (the real ones are plain 2 × 2 averages, as the port's), the sampler settings (LOD bias 0,
  anisotropy 4 in both). Single-frame comparisons go either way, so much of it is mismatched frames.
- **Guybrush in a T-pose now and then** (seen on the Vita at some scenes): fixed in bd2ea7b. His 60 s deck idle starts its body animation 0.198 s into each loop, and the port
  showed his bare rest pose in that gap, about 5 frames every ~53 s; Jacques the same at the start
  of LeChuck's idle. Now the pose from the loop before holds (chapter 2.6). Over the deck to frame
  9000 Guybrush was bare 3 times before the fix and never after; no character is bare any more
  (only props without animations, such as sails and cannons, have no animation at all).
- **LeChuck's voodoo swirl matches the real one** (checked 2026-12-21, f29522a): same size, parent
  (`obj_shipPirateA`) and place; the "too big" note came from pictures of different moments
  (chapter 5.1).

## 6.5 The loading screen

- The original shows a loading ring (three `ui_loading` pictures cycled by `System_Loading` in
  `_system.lua`) while resources load after New Game. The port shows it only **after New Game**
  (not at start-up), once 30 smooth frames have run, and at every change of place.
- It ends when the newly opened **location** has been drawn and then three frames in a row took under 100 ms (half a
  second of frames under 70 ms before patch 0100, a whole one before fb350cb; `loading-half.txt`), or 1.5 s after it
  was first drawn when no frame of the last half second took 250 ms, **or at the latest 4 s after the location was
  first drawn** (cfd1848). A location is a scene that was opened by itself (`Scene::place`), whatever its name: until
  patch 0100 `ui_legal` and `ui_menu` did not count, and back from the credits the ring turned for 16 s before the
  title menu (`TOMI_LOADING_NAMES_ONLY=1`: as before). Without the 4 s limit the loading screen never went on
  Flotsam's beach, where the Vita's frames take ~100 ms (a Vita log: the beach drawn at 1,054 s, still hidden at 1,235
  s). Under the loading screen the Vita's frames were slower than the same frames after it (~100 ms against ~33 in the
  jungle), so every load in one 2026-12-23 play ran the full 4 s; the 1.5 s rule (2952024) and the half second
  (fb350cb) came from that. Earlier rules (a draw count) hid the Telltale card shot.
- Under it the game clock counts at most 1/30 s per frame, as the original's stops while loading.
- **The places have much in common.** The jungle's thirteen are built from the same trees, rocks and
  bushes: going from one to another, a half to nine tenths of the models and pictures stay the same
  (jungle 7 to 10: 60 of 63 pictures). Since 976606b they stay loaded: the old place's things
  are freed when the new place's own scene can be drawn, not when the old scenes close.
- **The scripts begin anew with every change of place** (`ScriptManager::initialize`): about 40 of the 69
  script files were read and decrypted again each time. Their text (0.5 MB for all) now stays in memory
  (004b7e4).
- **What the next places need is loaded while the player is still here** (patch 0100): the table of the ways between the
  places is in `src/app/next_places.cpp`; how it all fits together is in
  [chapter 8.10](Vita-performance#810-loading-what-is-read-when).
- **The ring's three pictures** stay loaded, compressed as their files have them (3 × 0.5 MB). Unpacked
  they were 12 MB of the Vita's 58 MB of video memory at the very time a place's pictures came, and
  were read again every time (976606b).
- **How long a change of place takes** (loading screen on to off, Vita): before the loading work of
  2026-12-22 the beach took 46.1 s and the dock 46.2 s; with the extended memory and loading on all
  cores (play of 2026-12-23) the beach took 12.3 s, the dock 14.3 s and a jungle screen 8 to 9 s. The
  changes of 2026-12-24 (what both places use stays, reads of up to 512 KB, a reader thread, NEON mip
  maps, half a smooth second) brought it to 1.5 to 6 s (play8, 115 changes of place; chapter 8.11). In version 1.2
  (2026-12-30, chapter 2, 113 changes of place) it was 1.5 s on average in the jungle and 3.2 s elsewhere, 8.2 s at the
  longest (Spinner Cay). What version 1.3 does about it is in chapter 8.10; it has been measured on the PC only.

## 6.6 What the Wii version shows

Does the Wii version (weaker hardware) show what to cut? Answer: **no**.

- Same characters, bones (Elaine 101, LeChuck demon 113, Guybrush 104, monkey 97), chores, layers,
  scenes and lights. 1,701 of 1,895 chores identical; the rest are content revisions, not cuts.
- Its 15 % fewer triangles are just the PC's zero-area triangles left out. No lower-detail models.
- Its savings are storage formats and textures (10 % smaller textures, 25 % smaller meshes, 38 %
  smaller animations).
- Run in the Dolphin emulator, **the Wii itself doesn't hold 30 fps** in the opening: about 20 fps
  in LeChuck's close-ups (200-330 draw calls). The Vita port already beats that.

## 6.7 The PC original's own cost

Measured with the oracle's `timing` line: about **6 ms of work per frame** on the test PC, with
**~550 draw calls** on average (up to ~990): a depth pass, the colour pass, a depth-of-field pass,
glow. The port on the same PC does the same frame in about 2.4 ms of CPU with half the draws. The
original leans on a strong GPU; none of the releases shows a cheaper way to pose or mix characters.

## 6.8 Still open (as of 2026-12-31)

> **Spoiler warning:** mentions scenes from all of chapter 1, its finale among them.

- ~~The Telltale card's water ripple too bright~~: not a fault. Its brightness is the random phase of
  its 5 s idle in both games; in a second real run the real ring was the bright one.
- ~~Rain on the deck too strong~~: fixed in two steps (nested placement b4a0dd1, chore over script
  7fa634d). The rain holder's matrix matches the real draw to about 0.001; added rain: sky 1.26
  (real 1.33), whole 0.70 (0.66), lower half 0.47 (0.44). In the opening the real rain holder sits
  12 m off the camera from about 27 s (at the animation's key, though a script sets it to the camera)
  and under the camera from 41 s; the port now matches.
- ~~`use_jacques` puts Guybrush on the upper deck~~: fixed (blocking flag bit 0, 6d934be).
- The greenish colour value on one deck glow ball (minor, unexplained).
- Characters off screen are animated in the port; the real game skips them. Invisible, it only costs
  time.
- LeChuck faces the wrong way for about two seconds around 79 s, as a speck on the far ship.
- The walk cycle runs ~0.06 s behind the real one after turns (two frames of step timing).
- Stutters in free play on the Vita (chapter 8.7): the recipe close-up, the opening's end, effects'
  first shots and the inventory's first opening are fixed on the PC (not yet measured on the Vita);
  the ~0.5 s frames that came every 2 to 10 minutes (the wait for the graphics chip) have a fix that is
  not yet seen on the Vita (6059e3b, chapter 8.7); still unexplained are ~180-270 ms at a door
  click and at the first opening of `ui_joymouse.scene` (the click-and-drag walking circle; on the PC
  its opening costs under 25 ms). Since cd79cf4 every frame over 70 ms writes its own time breakdown
  to the log; the first such log (build 61ca05c8) named the slow seconds after each arrival (fixed,
  040cb00) and the stalls listed below. The ship's load (7 s of long frames) is open.
- Some lightning flashes land at different moments (random in the real game too).
- The lightmap HDR term partly; relief (bump maps) and depth of field on the Vita (too heavy).
- ~~The deck has no music~~: fixed, it does in the real game too (6809475).
- ~~The Telltale card blank with depth of field on the Vita~~: not a fault, a screenshot taken a few
  seconds later (chapter 5.3, point 8). Still to confirm on the Vita.
- **The hotspot dim's strength**: the whole frame matches (0.35 vs 0.365), but the usable objects stand
  out less in the real game (LeChuck's hat 0.55 of its brightness, port 0.75), and the real game
  draws the dim as a blended overlay, not as the port's composite.
- The deck's barrels use a catch-all PC program with an ambient texture that the port doesn't have.
- The sky clouds' height on the deck (the real game blends two chores by weight).
- **Not yet seen on the Vita** (built, run only on the PC): specular highlights, reflection maps,
  the triangle strips, `prefs.prop`, Quit, save dates, Text World Space Z, the beach's lightmap rule,
  the plain cut-out shader's look. Check the coffin, Guybrush's face, the log's shader lines. Also
  built since and not yet run on the Vita by 2026-12-21: the language flags and Russian letters, the
  Go To row, the hotspot labels, the lite glow's cost, the end cut-scene fixes. (Build 2780898,
  sha256 61ca05c8..., with all of these, was installed and played for 24 minutes
  through the ship, the beach and the dock; it crashed at ~1473 s, see 6.9. Those 24 minutes didn't
  report on each item above one by one.)
- **Flotsam's beach on the Vita**: 17-19 fps, limited by the graphics chip; the specular highlights
  were ~22 ms of its 38 ms GPU frame. On the Vita only characters get them now (6bb4458; chapter 8.8).
  Since then the graphics chip's share is 13-19 ms a frame there; Settings > Graphics > Resolution >
  Performance (720 × 408, from the next start) is meant to bring it under 16.7 ms (not yet measured on
  the Vita; chapter 8.8).
- **Elaine's head and swing in her conversation** (15° and 0.3-1.5 m off against one real run): not a
  port difference but the ship's rocking phase, which differs between real runs too (chapter 5.1).
- ~~**The voodoo swirl in the sky** covers more of it than the real one~~: not a fault; measured, it
  matches (pictures of different moments, f29522a; 6.4).
- ~~**The finale's horizon** is a dark brown band in the port, dark teal sea in the real game~~:
  solved (a349359). The band is the sea plane `obj_oceanMonkey`, lit with Guybrush's character lights.
  The extra grey ambient of 0.719 the real game gives it is the part's own `mAmbientColor`: the real
  game uses it as the ambient light of a part whose light group has no ambient light; with one, that
  light alone counts; parts with a lightmap get none. 48 parts have one and no lightmap
  (`TOMI_NO_OWN_AMBIENT=1`: as before).
- ~~The glowing cutlass in the end cut-scene~~: the port's Guybrush holds it at 43.8 s as the real one
  does (looked at again with the chores-inside-chores fix of 2026-12-24, patch 0070).
- **Stalls seen in a 24-minute Vita log** (build 61ca05c8, 2026-12-21; chapter 8.7): dialog files
  read ahead on the frame (1.8-3.2 s each in play; since ce1572a on a thread of their own), video
  memory running out at location changes (since the extended memory and loading on all cores much
  shorter), a cut-scene's first pose (1.6 s at Winslow's), dialog starts (0.2-0.7 s; the first words
  with someone made ready in the background since 46f58b3).
- **The builds of 2026-12-23 and 2026-12-24 on the Vita**: eboot 08f12314 (with all of chapter 8.7's
  fixes) was played for 75 minutes (play8): loading screens of 1.5 to 6 s, frames of 200 ms or more 0.8
  a minute, but from minute 27 on freezes after nearly every change of place, fixed afterwards (patch
  0072, chapter 8.9). The next one, f5654e18, showed the heap's lock (play9, chapter 8.7), and there CIRCLE no longer
  skipped spoken lines: since 22663b2 a line sequence whose chore no longer plays is dropped, but the cause on the Vita
  is not proven. In a later play (chapter 2, the code of version 1.0) CIRCLE skipped
  lines again. Version 1.2 was played there for 85 minutes (chapter 2, 2026-12-30): 0 script errors and one crash, on
  arriving at Spinner Cay (chapter 10.3), fixed in version 1.3. No play of 1.3 there is recorded yet.
- After a turn the port's step is up to 0.15 s behind the real one's (on the stairs).
- ~~The engine's own priorities of the walk animator, moods, triggers and glances are not known~~: measured in the
  original on 2026-12-30 (patch 0105, chapter 2.7).
- One 1,086 ms frame in "scripts" just after the loading screen in jungle 5 (play of 2026-12-23) is
  not explained.
- **Flotsam's Voodoo Lady and lab interactions**: only 16 and 5 run in a row so far (the
  run was cut short); run all of them.
- `DeveloperKeyPressed` is not ported (always false), so the PC's developer menu (Ctrl + Shift + D +
  F1, [chapter 16](Hidden-content)) doesn't open in the port.

## 6.9 Flotsam: the first steps beyond the ship

> **Spoiler warning:** the story and puzzles of chapter 1 on Flotsam, up to its finale.

After the ship, chapter 1 goes on on the island of Flotsam. It has been played on the Vita, and
tests on the PC reach it with `LoadScript('Beach.lua')` (or `Dock.lua`) from the opening. Since
2026-12-22 the **whole chapter can be played to the credits**: the automatic player
(`tests/port/player.lua`, `script_run --play`) wins it in about 2 minutes on the PC, and it found the
last five things that blocked it (chapter 2.3 and 2.5: the clickable flag, the finale's map, dead
handles, old chores, thread handles). What has been learned there:

- **The chapter card before the beach "never left"** (a Vita play log). Guybrush's pox-hand effect
  starts new controllers about 18 times a second and the port never freed finished ones (chapter
  2.6, "Playback controllers"); every pass over them grew until the frame was mostly that. Fixed in
  37cd362.
- **The beach's lighting is different from the deck's**: none of its lights is marked "Dynamic on
  LightMap", so lightmapped parts get only their lightmap plus the point lights' specular (chapter
  2.12). The beach's lights: a key light (1, 0.95, 0.6) and fill lights (0.3, 0.41, 0.75) in the
  "objects" group; its lightmap HDR value is 0. Matched since 6a622d5 (port frame 3000 against real
  frame 4799: sand (179, 149, 62) against (179, 150, 62)).
- **77 mesh sets with specular colour maps** are all in Flotsam's locations; the port draws them since
  68fb480. The beach's lightmapped highlights (`_lgt_spc_vnd`) followed in 6a622d5.
- **The seagull on the dock** showed both wing sets at once; fixed with the animations' texture
  visibility (7aeff50, chapter 2.6).
- **Script functions the beach needs**: the Vita logs hit four functions the port lacked
  there (`ShaderSetLightGroup`, `ControllerSetContribution`, `ContainerGetElementName`,
  `GarbageCollect`). A survey of every call site found 12 such functions on paths that run; all are
  ported in `api_extra.cpp` ([chapter 13](Script-API)).
- **The loading screen never ended** on the beach on the Vita (frames over 70 ms all the time); it now
  ends at most 4 s after the location is drawn (6.5).
- **Speed**: the beach ran at about **17-19 fps** on the Vita, and the frame time was the graphics
  chip's, not the processor's. Measured (chapter 8.8): the specular highlights cost ~22 of the 38 ms;
  on the Vita only characters get them now (1703c0f, 6bb4458).
- **The chapter card hid the welcome cut-scene** (play could not go on past the beach): the
  card's scene starts hidden by its scene agent's start visibility, which the port ignored (0426624,
  chapter 2.5). Now the sunrise cut-scene and Nipperkin's dialog show, the card appears after the
  dialog's last choices and flies off.
- **The way to the dock crashed on the Vita**, first from **running out of memory** (fixed in steps:
  models, pictures and animations freed at a location change, a bigger C heap, the dialogs'
  read-ahead limited; [chapter 8.9](Vita-performance#89-memory-running-out-of-room)), then from
  the beach's idles still pointing at deleted agents (5b44269, chapter 2.5). The loading screen could
  also take the beach for the ship and never end (9b68f21, chapter 2.14).
- **Black buildings on the Vita** (Club 41, the courthouse): when the Vita's specular was taken off
  lightmapped parts, the ambient went with it. Then lightmapped parts kept their ambient unless their
  specular was drawn (0ef7235), which made the docks over-bright; since 2026-12-25 a part's own marked lights decide
  (chapters 2.12 and 7.4).
- **Club 41's door slit** didn't open while the bouncer talked: a rigid triangle set (d60984c,
  chapter 3.7).
- **The Voodoo Lady's purple glow** was missing: the PC's point-light picking (1792f18, chapter 2.12).
- **The jungle's door, well and hole** could be walked through: `WalkBoxesDisableAreaAroundAgent` as
  the original (80a7a3d, chapter 2.8).
- **Cameras**: the finale kept a field of view an ended chore had keyed (error against the real frame
  47.5 → 24.2), and the jungle's start picked the wrong camera through a trigger in its first frames
  (50.2 → 13.0); both fixed in a308943 (chapter 2.9 and 2.8). The deck, beach and dock starts differ
  by a few hundred pixels of idle phase; the Voodoo Lady and the lab not at all.
- **Guybrush's head thrown back at Winslow** on the dock: "look-ats off" (3a517b3, chapter 2.7).
- **Every action of the dock (52) and beach (40) runs to its end** without a script error (chapter
  5.2).
- **The crash at the dock, ~1473 s into play** (build 61ca05c8 = 2780898, 2026-12-21): out of
  memory while a picture was being unpacked (`decode_texture`). Not because too much was in use (89.9
  MB) but because the C heap was **fragmented**: its area had grown to 132.8 of the 136 MB limit, a
  third of it gaps, and a picture's 1-3 MB found no gap big enough. Fixed in two steps: a picture that
  finds no room is now skipped (not drawn) instead of ending the game (3381f22), and the memory guards
  now see the gaps (45bbd3a); chapter 8.9.
- **Slow seconds after arriving at the beach and the dock**: 3-9 s of 0.2-0.6 s frames, because each
  of the dock's 20 new effect agents made the port forget every remembered property answer. Fixed in
  040cb00 (chapter 2.4, 8.7).
- **The beach's flying paper** (a piece of paper seemed to loop): `obj_paper2` only blinked in
  place; in the real game it flies across the beach in gusts on a 36.8 s loop. The port had attached
  and moved the wrong object (the paper's parent) because of how "default" is read inside a nested
  chore; fixed in 00c4f18 (chapter 2.6). The path now matches the real one point for point.
- **Marshall's legs filled the beach arrival shot** at 15.5-20 s; the real game shows only Guybrush
  on the sand there. Marshall now waits 0.9 m back in the first frame of his coming animation, as in
  the real game (1831d60, chapter 2.6).
- **Nipperkin slid instead of walking**: only agents with footstep sounds got the walk
  animation. Now every agent with a walk animation walks (bd2ea7b, chapter 2.8); Marshall walks too.
- **Nipperkin sat down whenever Guybrush did not talk to him and stood up for every line** (seen on
  the Vita, 2026-12-23). While the player chooses a line, the talk's waiting chore gives both speakers their "User
  Idle 1", and the port didn't know that name (patch 0022, chapter 2.7). The same talk went wrong
  with everyone who has one: D'Oro, McGee, Winslow, Crimpdigit, De Singe.
- **What else moved wrongly** was found by going through all the animations of the chapter and against the
  recordings of the real game (patches 0022 to 0027, chapters 2.6 to 2.8): no mood faces for the
  seven pirate characters; Guybrush with his arms straight out on his own ship in the last part; the lab's
  table half tilted and jumping; the green glow of the poxed hand at his feet; Guybrush walking too slowly
  on Flotsam with sliding feet; the risen idols and the opened stone door shown in their first frame.
  Later (2026-12-26) also:
  - *The mysterious idols showed the same picture at every click*: each wheel went back to its first face when its turn
    was over, while the script counted on, so the puzzle could only be solved blind (patch 0080, chapter 2.6).
  - *The ancient weather vane pointed the wrong way*, in the hand and on the idols (patch 0081, chapter 2.7). Its wheel
    stood wrong too: on an idol it turns the card with that idol's face to the player. The same patch puts Winslow's left
    hand on the ship's wheel (it was stretched out behind him) and tilts Guybrush's head less far in a few short scenes.
  - *Winslow disappeared at the end of the chapter, when he should take the wheel* (2026-12-27): `cs_sailAway` plays at the
    dock, but its camera cuts are for the scene it was made in, and the port dropped them. He was there all the time,
    outside the picture (patch 0088, chapter 2.9). Twelve more of the chapter's scenes got their cameras back. Open: while
    the picture fades out afterwards, the dock's own camera is seen for a moment; whether the real game does that too is
    not known.
  - *De Singe's lab was shown from the wrong places* (2026-12-30, patch 0112): three cameras hang on the examination
    table to which Guybrush is strapped, and the port had them at its foot. Some fifty lines showed his legs and a
    hand instead of his face, and the lab's own camera did not turn with the table (6.14, chapter 2.9).
  - *The hints speak of the touch screen and the stick on the Vita* (2026-12-30, patch 0114), not of a mouse and the
    keys W, A, S and D ([Porting to the PS Vita](Porting-to-the-PS-Vita), 7.3).
  - *Two files the game asks for and does not have* (2026-12-27, patch 0093): `flotsamjungleday.lua` wants the merfolk's
    tool open once the idols are, but by a name that no file has; and Morgan's sword at the end mirrors a sunset that only the
    later chapters' data hold. The port opens the tool, and takes the picture from chapter 2 where that is installed. Both
    differ from the original (`TOMI_NAME_SLIPS=1`, `TOMI_NO_BORROW=1`: as it is).

  `TOMI_POSE_CHECK=1` reports every jump of a character between two frames: over the chapter 2,331
  before, 1,547 after, most of them at cuts, the rest looked at one by one. All bones of every
  character find their joint, and the rest poses agree.
- **The jungle's endless monkey noises**: the looping sounds of each jungle screen went on after
  Guybrush left, one more set per screen, and all played at the dock (chapter 2.11; 3edfaa7).
- **Broken pictures at the docks** (blue blocks of noise in the sky, on the grass before Club 41 and in
  the jungle's bushes): the graphics chip refused some copies of compressed pictures without a word.
  Since 4a25666 the processor writes them into their memory itself (chapter 7.4, lesson 3).
- **The finale crashed when the map on the deck was clicked**: its chore attaches the spyglass to
  Winslow, who is not in that scene, and the port used the missing agent's name for a log line before
  it checked (e1c8858).
- **The dock's follow camera after the talk with Winslow** stood still and Guybrush walked off the
  screen (54b529a, chapter 2.9).
- **The gangplank "missing" after the fire** is the game's own swap: the burnt one is shown instead.
- **An idol of the jungle did not answer after loading a game saved next to it** (03f8381, chapter
  2.13). Perhaps a fault of the original too; the oracle could tell.
- **The hotspot key on the island's map** names the places one can go to since 2026-12-24 (b5ed756,
  chapter 2.12).

## 6.10 Chapter 2, The Siege of Spinner Cay (2026-12-24)

> **Spoiler warning:** the story of chapter 2 and how its puzzles are solved.

**Where it stands:** the same program plays chapter 2 from New Game to the credits with the PC data of that chapter,
by itself (the automatic player, 135,000 updates, 75 minutes) and with 0 script errors, on the PC. **On the real Vita
it has been played for about 1.5 hours, up to Spoon Isle and Roe Island** (2026-12-27, the code of version 1.0): 0
script errors, no crash, but frames of 1 to 3.7 s when a place opens (its files in `ux0:data/tomi_pc2/`); **and for 85
minutes more, on to the sea battle with McGillicutty** (2026-12-30, version 1.2): 0 script errors, 32 pictures a
second on average, one crash on arriving at Spinner Cay, fixed in version 1.3 (chapter 10.3). What was checked: a
picture every 100 updates of the whole run, looked at; the memory checker over the whole chapter and the thread
checker through seven of its places, no finding; 119 saved games loaded, compared and played on from; graphics memory,
C heap and work per place against chapter 1 (chapter 8.9).

**What it needs:** the four archives `1_...102_pc_data`, `2_..._voice`, `3_..._ms`, `4_..._tx` and
`MonkeyIsland102.exe` (about 200 MB) in a folder of its own, `ux0:data/tomi_pc2/`. `0_..._shaders` and
`0_t3_fx` are not used. The installer makes that folder from the player's own copy
([Testing on the Vita](Testing-on-the-Vita), 9.4). The choice between the chapters at the start is
described in [Porting to the PS Vita](Porting-to-the-PS-Vita) (7.3).

**What was different from chapter 1** (patches 0056 to 0071):

- **The script key** stands at another address of each chapter's exe. It is now looked for (Blowfish's
  tables stand beside it), in whichever chapter's exe is there.
- **A triangle set has one member more** (`mOverride3DAlpha`, as in the iPad's files). No mesh of
  chapter 2 sets it.
- **Animations with one single place for the whole agent** were used in three special cases only; now
  everywhere, unless the scene says that the agent stays (chapter 2.6). This also put 20 camera shots of
  chapter 1 right.
- **Quarrels of minutes in one chore** (the merfolk's hall: 161 s, 80 animations), started by a script and
  not by a dialog: the background reading did not know of them (chapter 8.7).
- **Places with several floors** in one scene (the bait shop, the throne room and LeChuck's ship's deck are
  part of the city): the floor now belongs to the saved game (chapter 2.13).
- **A place left in the same update in which a script made something there** (the sea map) crashed.
- **Not chapter 2's alone:** the picture of a held item stayed on the screen during talks; the ship kept
  its night pictures after the finale; floor pieces stayed off in an earlier game loaded later.
- **Chores inside chores** (patches 0070, 0071): the ship at sea hangs on four sways at once and stood
  still in the sword fight; Guybrush was in the air at the raft's arrival at Spinner Cay; the clashing
  swords and 430 more sounds were not heard (chapters 2.6 and 2.11). Held against a film and a sound
  recording of the original's opening.

**The story as the automatic player goes through it** (`tests/port/player_2.lua`; useful to know where
one is when a log or a save says something):

1. *Sword fight on the ship* (`Prologue`): four stations; the hook at 3, the hooked cable at 4, the knot
   at 1, the wheel at 4, the seagull at 3.
2. *Isle of Ewe*, then the *sea map*, then *Spinner Cay* (`SpinnerIsland`): Elaine and the ring, the fish's
   eye, the merfolk leader (transit pass), Anemone's shop (mast, bucket).
3. *Roe Island*: the locket on the manatee gives the paper; the locket goes with the fish eye.
4. *Spinner Cay*: Tetra's book of fish, the coupons and the baits.
5. *Spoon Isle's jungle* (`SpoonJungleSunset_1` to `_12`): the golden fish at 4, the oyster, the pearl,
   LeChuck, the key, the pry tool, the falls and the turtle; the pirates at 1, the parrot in the chest.
6. *Brillig Island*: the sea horse. Then act 2: the statue has fallen, the hot tub's lever, the coals,
   the barbecue at 8, the molten bowl to the cliff at 11, the false turtle at 3, LeChuck at 7.
7. *The blockade*, the *open sea*, the *battle with McGillicutty* (`ShipBattle`), Brillig's rubber tree,
   Anemone's rubber mast, the battle again, the merfolk leader's summoning ball, *Spinner Cay*'s sea.
8. *The finale* and the credits, then the main menu.

**Changed on 2026-12-27:** ten scenes, LeChuck's entrance among them, have their own cameras back (patch 0088, chapter
2.9). The waterfalls of Spinner Cay and the muttering in the throne room are as loud as in the original (patch 0092,
chapter 2.11), and the hotspot key names the islands on both sea maps (patch 0095, chapter 2.12). **On 2026-12-30**
the whole chapter was held against the original: 6.14.

**Open:** the end of the chapter on the real Vita; version 1.3's loading there; a save made through the menu by
a person.

## 6.11 Chapter 3, Lair of the Leviathan (2026-12-25)

> **Spoiler warning:** places and moments of chapter 3's story, and an object used in a puzzle.

**Where it stands:** the same program plays chapter 3 from New Game to the credits with its PC data, by itself
(`tests/port/player.lua` with `player_3.lua`; won at update 143,370) and with 0 script errors, on the PC. **No full play
on the real Vita is recorded yet** (it has been in the build there since 2026-12-26).
Pictures of six of its places
were held against the real game's.

**What it needs:** `1_...103_pc_data`, `2_..._voice`, `3_..._ms`, `4_..._tx` and `MonkeyIsland103.exe` (209 MB)
in `ux0:data/tomi_pc3/`.

**What was different from chapters 1 and 2:**

- **Encrypted archives:** the list of files, and in the data archive the files themselves (chapter 4 has the same). The
  port decrypts them with the key that it reads at run time from the player's own exe
  ([Data formats](Data-formats), 3.2).
- **Dialog choices that stand in** when no other is left, and no call for new choices after a branch that ended
  without any.
- **Things that hang on a bone** can be clicked (the Voodoo Lady's locket).
- **Drawing:** a light with equal near and far distances (the manatee's mouth), "Render Cull" off (Morgan in the
  opening), the lights of each part (the Voodoo Lady's chair; chapter 2.12).
- **Rotations between keys go the shorter way** (chapter 2.6): the camera at the bottom of the sea stood 9 degrees off.
  45, 21 and 29 tracks of chapters 1, 2 and 3 have such keys.

**Changed on 2026-12-27:** the manatees sing in English and German too: 67 lines, Guybrush's answers in their language
among them, were silent because only the French and the Russian text name their recordings (patch 0090;
`TOMI_MANATEES_SILENT=1`). Morgan shouts in the finale, which she does not in the original because of a slip in its script
(patch 0086; `TOMI_MORGAN_SILENT=1`). More in [Hidden content](Hidden-content), 16.4. What the comparison of 2026-12-30
brought is in 6.14.

**Open:** a run on the real Vita: speed, and above all loading, since each piece of the data archive has to be
decrypted.

## 6.12 Chapter 4, The Trial and Execution of Guybrush Threepwood (2026-12-26)

> **Spoiler warning:** the story of chapter 4 and how its puzzles are solved.

**Where it stands:** it plays from New Game to the credits by itself on the PC, with 0 script errors
(`tests/port/player.lua`, `player_late.lua`, `player_4.lua`, in this order). It has been in the build on the Vita since
2026-12-26; no full play there is recorded yet.

**What it needs:** `1_...104_pc_data`, `2_..._voice`, `3_..._ms`, `4_..._tx` and `MonkeyIsland104.exe` (243 MB)
in `ux0:data/tomi_pc4/`. Its archives are encrypted like chapter 3's.

**What was different from chapters 1 to 3:**

- **Triggers that hang on a bone** are where that bone is (fdedfe3): the steps on the club's rug.
- **Pictures that lie on the screen**, not on the model (`mUVGenMode` 1: the place on the screen about the model's
  centre): Stan's coat, chewed or not, and `obj_laesponjagrandepenultimate` (7cb4fef).
- **See-through models put their depth down first** ("Render 3D Alpha", 9711ee5; chapter 5 shows it best).

**Changed on 2026-12-27:** four silent lines in the courtroom have their voices (they borrow another line's recording,
patch 0085), and twelve scenes, De Singe's flight among them, have their own cameras back (patch 0088, chapter 2.9).

**The story as the automatic player goes through it** (the player's file has every step):

1. *The courtroom*: the four cases against Guybrush (McGee, Krebbs, D'Oro, Hardtack), each won with something from
   the beach, the dock or Club 41: the glass eye, the magnetic beard, the monkey Jacques, the leg lamp.
2. *Act 2*, the courses of the Voodoo Lady's menu, each put into the sponge: a napkin from Stan's jacket (moths from
   the jungle), the jungle beast's paw (sugared leg on the altar), the pepper (with a numb tongue), the tarot cards
   behind the **folded jungle**, a shock from the club's rug.
3. *The merfolk machine* in the jungle at night, De Singe, and the end.

The jungle's thirteen clearings (`FlotsamJungleNight_1` to `_13`) are joined differently for each way the menu, used as
a map, is folded; `paths()` in `player_4.lua` has the table.

**On 2026-12-30** every place was held against the original from all of its cameras, Stan's coat too: 6.14. **Open:**
the Vita.

## 6.13 Chapter 5, Rise of the Pirate God (2026-12-26)

> **Spoiler warning:** the story of chapter 5, its puzzles and the end of the whole game.

**Where it stands:** it plays from New Game to the credits and its epilogue by itself on the PC, with 0 script errors
(`player.lua`, `player_late.lua`, `player_5.lua`). It has been in the build on the Vita since 2026-12-26; no play there
is recorded yet.

**What it needs:** `1_...105_pc_data`, `2_..._voice`, `3_..._ms`, `4_..._tx` and `MonkeyIsland105.exe` (201 MB)
in `ux0:data/tomi_pc5/`. Not encrypted.

**What was different from the other chapters:**

- **A chore that attaches something to "nothing" lets it go** (6a028cb). Without it nothing could be used after the
  ferry.
- **Ghosts:** a see-through model goes into the depth first, whole and without colour, and then its colours
  ("Render 3D Alpha"); else mouths and belts show through the backs. A model with "Render Force As Alpha", or any
  "Render Constant Alpha" from 0 up, is drawn among the see-through parts (9711ee5): the filling of the rips
  was painted over by the sky.
- **The rips' picture lies on the screen** (as Stan's coat, 6.12; 7cb4fef).

**The story as the automatic player goes through it:**

1. *Act 0*, the grave and the ferryman at the crossroads.
2. *Act 1*, the crossroads (Gateway, Center, Sword Fight, Thieves' Den, Treasure Hunt; a boat and a map between them):
   anchor, dog and grog for the spell, then Morgan.
3. *Act 2*, through the rips to the raft, the sea floor, Club 41, the jail and the clearing, as a ghost and for a
   while in the old body; LeChuck's ship.
4. *Act 3*, five more things into the sponge at the crossroads (deodorant, a jar of parrots, a feather, a secret, a
   blindfold) and the chewing gum.
5. *The finale* on the ship, going from station to station (`nCurrentStation`), and the credits.

**On 2026-12-30** the whole chapter was held against the original (6.14). The rips' haze and the lamps, a little too
bright until then, follow its rules now, and what is behind the rips takes its light from the group "default" (chapter
2.12). **Open:** whether `obj_ripcrossroadsbackgroundscreen` has a shader of its own in the real game; the Vita.

## 6.14 All five chapters held against the original (2026-12-30)

> **Spoiler warning:** places and moments of all five chapters, the finale of the game among them.

Every place of the five chapters from all of its cameras, every draw call of these pictures, and the conversations
(how: [chapter 5.5](Checking-against-the-real-game#55-both-games-side-by-side-chapter-by-chapter-2026-12-30)). What
was different and is as in the original since version 1.3:

- **Chapter 1:** **De Singe's lab.** Three cameras hang on the examination table, on which Guybrush lies strapped;
  some fifty lines are shown by them. The port had them at the table's foot: his legs and a hand while he speaks. And
  the lab's own camera turns with the table as the player turns and tilts it; here it stood still, with the skeleton
  and its key outside the picture. The walking cameras at the third idol, at the jail and on the ship near the end
  stand where they should. The rock island of the opening is a little less red.
- **Chapter 2:** the bottom of the cliff at Spoon Isle left depth where the original has none; the cameras at the
  blockade; the shrine's candles.
- **Chapter 3:** the wreck's figurehead in the belly was dark; a row of bright dots along the sail's hem and the
  railing in the manatee's mouth (the lantern on the deck shone without end); LeChuck's eyes and the glass of
  Winslow's lantern shine by themselves; the camera at the bottom of the sea while Guybrush is out of the manatee's
  sight.
- **Chapter 4:** the chest in the jungle closed again after it had fallen open; the sword fight in the club, filmed at
  the fighters' feet; McGee and Hardtack in the courtroom looked straight ahead; the flying paper on the night beach
  shone white; the moon over the docks had a glow; De Singe's balcony door was one white spot; **the monkey at the
  docks spits fire** (nothing was to be seen of it); the glass over the idols shines on the Vita too.
- **Chapter 5:** "Whoaaaa!" in the finale shows Guybrush's face, not his boots; the ghosts had a glow around them;
  Guybrush's ghost was drawn before the rips and the Ferryman's jar, not after; what is behind the rips had no light
  of its own; the rips' edges glowed through what fills them.
- **All chapters:** moods end with the conversation, not with each line; Guybrush and others look at the player where
  they should; how strongly gestures, moods and idles count against each other; following cameras glide as the
  original's; lamps no longer shine through walls, masts and people on the Vita.

**Still different, on purpose** (the Vita's lighter picture): light per corner, not per pixel, no relief, only
characters shine, no blurred background. **Still different, small:** Guybrush sets off about 0.3 s later in the
original after a click; for a yes / no or a text keyed by two chores of the same height the older one wins there; a
chore that stands still and is given another time shows it here only when it goes on.

---

Next: [7. Porting to the PS Vita](Porting-to-the-PS-Vita)
