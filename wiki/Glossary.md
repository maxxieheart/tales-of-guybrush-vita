# 17. Glossary

[Home](Home) · previous: [Hidden content](Hidden-content)

Words used in this wiki and in `RECON.md`, in plain language.

| Word | Meaning |
|---|---|
| **Agent** | Anything in a scene: character, camera, light, mesh, trigger, text, helper. Has a name and a property set. |
| **A/B** | Comparing the same thing with a change on (B) and off (A). |
| **Additive blending** | A see-through part that only brightens what is behind it (rain, glows). |
| **Alpha** | Transparency. Alpha mode = how a part blends with what is behind it. |
| **Archive (`.ttarch`)** | Telltale's container file holding many game files. |
| **Blocking** | A chore resource that places an agent in the world. |
| **Bone / skeleton** | The hidden joints a character mesh bends around. Posing = working out every bone's place this frame. |
| **C heap** | The memory the program's own `malloc` / `new` use, apart from vitaGL's pools. On the Vita its size is chosen as the program starts: 200 MB when at least 300 MB are free (the extended memory), else 136 MB. |
| **Camera facing** | A mesh that always turns towards the camera (glow balls, the combine circles): the camera's rotation plus half a turn about the up axis. |
| **Camera layer** | A camera slot that a chore creates when it animates the scene. The layer of the higher chore is the view, and among equal ones the newest (see "Height"). |
| **Cut-out** | A mesh part whose see-through pixels are thrown away (`discard`) by an alpha threshold, like leaves on a tree layer. |
| **Chore** | A timeline that animates agents: animations, sounds, voices, property changes, cameras. |
| **Contribution** | A chore resource's weight, 0 to 1 (used to fade in and out). |
| **Controller (PlaybackController)** | The object that plays one animation, chore or sound: time, speed, weight, priority. |
| **Crash dump (`.psp2dmp`)** | The file the Vita writes when a program crashes; read with the matching ELF (chapter 9.8). |
| **CPU-bound** | The processor, not the graphics chip, decides the frame rate. |
| **CRC-64** | A 64-bit checksum; Telltale stores names as their CRC-64. |
| **Decompiler** | A tool (Ghidra) that turns machine code back into readable-ish C. Never committed here. |
| **Depth of field (DoF)** | Blurring what is out of focus. On by default on the PC, off on the Vita. |
| **Drift resync** | The engine seeks a sound that is more than 0.65 s away from where it should be. |
| **DXT / S3TC** | Compressed texture formats of the PC data; the Vita's GPU reads them directly. |
| **eboot.bin** | The program file of an installed Vita app. |
| **ERTM / meta stream** | Telltale's file format for nearly all data: a class list, then the data. |
| **Fine timers** | Detailed timing switched on with `fine-timers.txt`; slows the game slightly. |
| **fps** | Frames per second. 30 fps = 33.3 ms per frame, 60 fps = 16.7 ms. |
| **Fragmentation** | Free memory broken into many small gaps between blocks in use. A big block (a 1-3 MB picture) can fail although the total free is large; the cause of the dock crash at ~1473 s (chapter 8.9). |
| **GOG** | The shop whose PC release the port is made and checked with. |
| **Ghidra** | The free reverse-engineering tool used to read the original programs. |
| **Flotsam** | The island where chapter 1 goes on after the ship; its beach is the first location past the deck. |
| **Glow** | An after-effect that blurs bright parts over the picture. The Vita uses a cheaper "lite glow" without screen copies (since 0ef7235); since patch 0111 it is made before the picture and added where the glowing things stand, so that what is nearer hides it. |
| **Height** | The number that says which of several controllers a bone listens to: 100 for a scene's chore, 0 for a bare animation, -599 for a walk, -600 for a mood, -1000 for the idle. The highest wins, equal ones are mixed (chapter 2.7). |
| **Held pose** | The last frame of a finished chore animation, kept (at its current contribution) under the chore's playing parts and over the idles. Bones that nothing moves any more also stay where the last animation left them (since patch 0080). |
| **Hotspot key** | F4, the Vita's L. In the original, holding it darkens the picture except the objects you can use. The port shows the usable objects' names instead (since f6f3121), and on the island's map the names of the places one can go to (since 2026-12-24). |
| **GXM** | The Vita's own low-level graphics interface; vitaGL is built on it. Sending draws through GXM directly is a possible later 60 fps step; a first step (edd8983) reads what vitaGL compiled for each shader variant, but nothing draws through it yet. |
| **GPU sync / GPU wait** | Time the processor spends waiting for the graphics chip. Since 2026-12-23 the port watches the number the chip writes at the end of each scene (the fence) instead of sleeping until the chip's signal (chapter 8.7). |
| **HENkaku / Ensō** | The homebrew enabler on the test Vita (firmware 3.60). |
| **Installer** | `TOMIVitaInstaller.exe`: makes the Vita's files from a player's own PC copy, for all five chapters. |
| **Idle** | The looping animation a character plays when doing nothing ("Walk Animation - Idle"). |
| **Language database** | The file holding all text lines by id (`english.langdb`). |
| **Leaf rule** | A change to a property set nothing inherits from only invalidates that set's cached answers. |
| **Lightmap** | A pre-baked lighting picture for a surface. |
| **Lip sync / phoneme** | Mouth shapes timed to a voice line. |
| **Loading screen** | The ring of three pictures shown while New Game or a new place loads. It ends once the new place has been drawn and three frames in a row have come quickly (half a second of them before patch 0100). |
| **Location change** | Moving to another place of the game (`Game_EndScene`, a new scene opened): dialogs end, and the port frees what the new place doesn't use. |
| **Look-at** | A procedural head turn towards a target. |
| **Look-ats off** | A look-at resource with no target: it turns nothing, but holds and weakens lower look-ats on the same bone. |
| **Lua** | The script language; the game's scripts are Lua 5.1 bytecode with Telltale's changes. |
| **Mip map** | Smaller copies of a texture used at a distance. |
| **Mixer** | The code that combines many animation layers into one pose. |
| **Nav cam** | A camera that follows a target along its own camera track. |
| **Node animation** | An animation that moves a whole agent (the ships rocking), not its bones. |
| **Oracle** | The real PC game with the project's proxy `d3d9.dll`, used to measure what the original does. |
| **Override (texture)** | Swapping a mesh part's texture through an agent's property. |
| **Phoneme table (`.ptable`)** | Maps each mouth shape to a mouth pose for one character. |
| **`prefs.prop`** | The game's saved settings (volumes, subtitles, hints), kept in the save folder. |
| **ARM run** | The port's own programs built for the Vita's kind of processor and run on a Linux PC by `qemu-arm` (`tests/arm/build.sh`, since version 1.3): no window, no sound and no Vita, but the processor's own rules (chapter 5.2). |
| **Automatic player** | `tests/port/player.lua` run by `script_run --play`: plays chapter 1 from New Game to the credits in about 2 minutes, with clicks through the port's own picking; with `tests/port/player_2.lua` after it, chapter 2 (since 2026-12-24); chapters 3 to 5 have players of their own too (since 2026-12-25 and 26). Used as a check after every larger change ("the chapter is won"). |
| **Background loads** | Models and pictures the open scenes name but do not show yet, read and unpacked by a background thread, so the frame that first shows them does not stall (`render/later_loads.h`, chapter 8.7). |
| **Extended memory** | The larger share of the Vita's main memory a game gets when its `param.sfo` asks for it (ATTRIBUTE2 = 12): 365 MB instead of 256. It takes one install of the `.vpk` with VitaShell. |
| **Read-ahead (preload)** | Loading files before they are needed, under the loading screen or a little each frame, so no frame stalls on them. |
| **Reflection map (`mhEnvMap`)** | A picture of surroundings added to a shiny surface by the view angle (the monkey coffin's sheen). |
| **Property set (`.prop`)** | A bag of named values with parent sets to inherit from. |
| **PVRTC** | The iPad's compressed texture format; also read by the Vita's GPU. |
| **Resolution (setting)** | The port's Settings > Graphics row: Full (960 × 544) or Performance (720 × 408, scaled up by the display), applied from the next start; Vita only. |
| **Rest pose / T-pose** | A skeleton with no animation on it: arms straight out. Seen when no animation drives a character's body for a moment (chapter 2.6); the log line `pose <agent>: no animation on the body` names it. |
| **Rigid triangle set** | A mesh part that moves whole with one bone, named by the part itself, without per-vertex bone weights (Club 41's door slit). |
| **Rank / priority** | Which animation layer wins for a bone. |
| **RECON.md** | The project's running work log, in the repository root. |
| **Regression gate** | A check that must still pass after a change (fixed frames, 0 script errors...). |
| **rNN / rNNf** | A numbered Vita test run / the same build with fine timers. |
| **render_shot** | The port's tool that runs to a frame and saves a picture or numbers. |
| **Sampler state (`mSamplerState`)** | A texture's setting for whether it repeats or stops (clamps) at its edges. |
| **Shader cache** | Compiled shaders kept on the memory card so later starts skip compiling; on the Vita vitaGL's own (`vgl_shader_cache`). |
| **Scene** | A list of agents; several scenes are open at once (game, UI, menu, subtitles). |
| **script_run** | The port's tool that runs the scripts headless. |
| **Selectable** | An agent you can click. |
| **Skinning** | Bending a mesh around its bones; done on the GPU in the port. |
| **Snapshot build** | A build from a `git archive` copy of one commit; extract with `tar -m` or stale object files get mixed in. |
| **Specular highlight** | The small bright spot where a light reflects off a shiny surface; depends on where the eye is. |
| **Stub** | A stand-in for a script function the port doesn't have yet: it does nothing and returns nothing. |
| **ssh-vita** | The plugin that lets the PC run commands on the Vita over Wi-Fi. |
| **Style / mood** | Acting moods (Angry, Worried...) that change a character's idle and mouth shapes. |
| **Switch file** | An empty file in the Vita's data folder that turns a test option on. |
| **Symbol** | A name stored as its CRC-64. |
| **Tile-based GPU** | A graphics chip that draws the screen in small tiles (the Vita's); `discard` hurts it. |
| **Triangle strip** | A compact way to store connected triangles: each new index makes a triangle with the two before it. |
| **Trigger** | An invisible box that runs a script when an agent walks in or out. |
| **Vita3K** | A PS Vita emulator for the PC; useful but not the real console. |
| **vitaGL** | The OpenGL-style library the port draws with on the Vita. |
| **Walk animator** | The part of the engine that turns an agent's movement into its walk animation and stride clock. Every agent with a "Walk Animation - Forward" key has one; footstep sounds only listen to it. It plays three idles at once (since 5a6e535; before, one). |
| **Walk box** | The triangle mesh describing where characters can walk. |
| **World copy (WorldMirror)** | The copy of the game state the drawing reads while the next update runs. |
| **Worktree** | A second checkout of the repository (`tmp/wt`) used to build an older version for comparison. |

---

[Home](Home)
