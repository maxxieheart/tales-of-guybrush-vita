# Tales of Guybrush for PS Vita

An unofficial, non-commercial fan port of all five chapters of Telltale Games' 2009 adventure
*Tales of Monkey Island* to the **PS Vita**. Chapter 1 is the furthest along; see [Status](#status) for
what has and has not been tested.

It is not an emulator and not a recompilation. The game's engine (Telltale Tool) is rewritten as
readable C++. The iPad release's debug symbols and the PC release, run side by side for comparison,
served as the guide. The game's own Lua scripts run on that engine unchanged. On the Vita the port
reads the data files of the PC release, which you copy from your own copy of the game.

> **This repository contains no game data and no original code.** To play, you need your own legally
> owned copy of the PC release of *Tales of Monkey Island* (chapter 1, and any of chapters 2 to 5).
> The port reads everything from the files you copy from it.
>
> Three generated tables (`src/engine/meta/meta_schema.inc`, `meta_schema_pc.inc` and
> `src/engine/script/api_names.inc`) list the names and layouts of the engine's data types and script
> functions, read from the game's programs. The port needs them to understand the files.

The full story of how the port was made, how the engine works and what was learned along the way is
in the [wiki](https://github.com/maxxieheart/tales-of-guybrush-vita/wiki).

## Status

- Chapter 1 runs on a real PS Vita. It covers walking (touch or left stick), talking, the inventory
  and combining items, the island map, cut-scenes with lip sync, saving and loading, and the settings.
- On the PC development build, an automatic player (`tests/port/player.lua`) plays the whole chapter
  by itself, from a new game to the end credits, with no script errors. The pictures, cameras, timings
  and script calls are compared with the real PC game (see [Verification](#verification)).
- Speed: loading a place takes several seconds. Some scene changes and first-time events still cause
  short pauses. Reducing them is ongoing work, recorded in [`RECON.md`](RECON.md).
- Chapters 2 to 5 also play from a new game to the end credits on the PC development build, by the
  automatic player and with no script errors. **None of them has been played through on the Vita yet.**
  Chapter 2 has been played there for about 1.5 hours (with the code of version 1.0) without a crash or a script
  error; places took up to a few seconds to open. The speed of chapters 3 to 5 there is not known.
- New in version 1.2: L names the places on the maps of chapters 2 and 5 too. A sound that several things
  play at once is heard once, as in the original (the waterfalls of Spinner Cay in chapter 2 were three
  times as loud), and the muttering in the throne room there is quieter. In chapter 1 the merfolk's tool
  stands open at the open idols, and with chapter 2 installed Morgan's sword mirrors the sunset at the
  end. These last two repair slips of the original.
- New in version 1.1: scenes that had lost their own cameras show the right picture again (Winslow at the
  wheel at the end of chapter 1, for example), and lines that were silent have their voices (chapter 4's
  courtroom, the manatees in chapter 3). In chapter 3's finale Morgan now calls out, which she does not
  do in the original because of a slip in its script. **None of the changes of 1.1 and 1.2 has been tried
  on a Vita yet** (1.1 ran there for about 3 minutes, in a part of chapter 2 without any of them). The
  automatic player took all five chapters to the credits on the PC with no script errors. That run checks
  the scripts only: the pictures have not all been compared with the real game.
- With more than one chapter installed, the game opens with a choice of chapter. Use the d-pad, the stick,
  L/R or a swipe to browse, CROSS, START or a tap to play, and CIRCLE to leave. Quit in the game goes back
  to the choice. Each chapter keeps its own saves.
- Known differences and open bugs are listed in [`RECON.md`](RECON.md) (the full working log) and on the
  wiki's [What is ported](https://github.com/maxxieheart/tales-of-guybrush-vita/wiki/What-is-ported) page.

## What you need

- A PS Vita that runs homebrew (HENkaku / h-encore / Enso), with **VitaShell**.
- The Vita's shader compiler module `ur0:data/libshacccg.suprx`. The usual way to get it is the
  ShaRKBR33D app.
- **Enable Unsafe Homebrew** turned on in *Settings → HENkaku Settings*, because the port raises the
  clock speeds.
- Your own PC copy of the game. The port was checked with these files (SHA-256). Chapter 1:

| File | Size (bytes) | SHA-256 |
|---|---|---|
| `MonkeyIsland101.exe` | 6,003,200 | `c7bd3b40fd67aabde0130e8e73fe8ef227a6e41a7519a216c517cb6c0161ce03` |
| `Pack/1_MonkeyIsland101_pc_data.ttarch` | 125,174,824 | `f04b7719928b0d265be0ee13cfd4837792b804fd1138f79473476377df56ed5b` |
| `Pack/2_MonkeyIsland101_pc_voice.ttarch` | 31,613,220 | `83cec77d68fd224783bac0b23093ecb808211c3b5dcd5570e54a9fb146425d9f` |
| `Pack/3_MonkeyIsland101_pc_ms.ttarch` | 39,793,526 | `13553abfd27c12a760cb3b6734fca6bd30dc6edaadf4e40fd7e4a3f5155f0770` |
| `Pack/4_MonkeyIsland101_pc_tx.ttarch` | 73,071,741 | `a0bad1f08fee612e40729dd353bc0d95744633159570f972ae9786dc8e8f2d12` |

Chapter 2 (optional; its `0_shaders` and `0_t3_fx` archives are not needed):

| File | Size (bytes) | SHA-256 |
|---|---|---|
| `MonkeyIsland102.exe` | 6,320,128 | `35939e882bcdbc7f2061faa56bb4c8c62d86e79db8cc8378405439c9643ee7ae` |
| `Pack/1_MonkeyIsland102_pc_data.ttarch` | 58,177,975 | `9563fe04de42455efe7d126891d2e21acb45359b96dd2ed066d5748886aebcef` |
| `Pack/2_MonkeyIsland102_pc_voice.ttarch` | 49,376,822 | `22b5e10b68013c3bf122340cd8a7f5d9de0780162aa7e60e7251f822f25908aa` |
| `Pack/3_MonkeyIsland102_pc_ms.ttarch` | 22,365,040 | `b2ab9344a978e441880240a2e893e96944f207ff345c325caf7a71e6d9a251f4` |
| `Pack/4_MonkeyIsland102_pc_tx.ttarch` | 60,978,985 | `687f6e0c33c7e3e8eb5d8549ca39bcf574f9b73a904f158c0a0f6748bc7f9094` |

Chapter 3 (optional):

| File | Size (bytes) | SHA-256 |
|---|---|---|
| `MonkeyIsland103.exe` | 6,009,344 | `e96bf6cf81ad148ce674247aa6778af9bdb9d744263f58f5d82e3c7a07ad694e` |
| `Pack/1_MonkeyIsland103_pc_data.ttarch` | 55,064,332 | `ae5ea376b0a863eafc91b821c3dc3cf37554df5bbd6de604dd569c0cee07358e` |
| `Pack/2_MonkeyIsland103_pc_voice.ttarch` | 52,825,016 | `07487e47c539d36d1b4b6a49ec4495aeabcd9f405680cdfd2a9a5cf8f8c3296a` |
| `Pack/3_MonkeyIsland103_pc_ms.ttarch` | 34,217,939 | `ecc8393e21313b13ae39280bfdeb627016911b1dea3b7cb9c9aaace1441d2f5a` |
| `Pack/4_MonkeyIsland103_pc_tx.ttarch` | 61,125,051 | `18a931c8cd621da5b401ec9e416f2e8f62315776d0b8a975fbe04fdbbca6e1b7` |

Chapter 4 (optional):

| File | Size (bytes) | SHA-256 |
|---|---|---|
| `MonkeyIsland104.exe` | 6,009,344 | `33bd393273e93dd882113c2b85e949299cf7010274feebe720ec666325f126d7` |
| `Pack/1_MonkeyIsland104_pc_data.ttarch` | 70,068,427 | `7781e00a44de1916a69d3308fc729fc5238ac1f9266f0338328d1b1688c88b26` |
| `Pack/2_MonkeyIsland104_pc_voice.ttarch` | 65,098,946 | `8aa4c245997a0428f4ed25c2c2e86ee3d2eec08a93c23efbcd4b009f4941c18d` |
| `Pack/3_MonkeyIsland104_pc_ms.ttarch` | 30,679,604 | `ed3b2e92ce4f18d0617f08be7aeb36885920d1a7115f94fe6c8f85d660218520` |
| `Pack/4_MonkeyIsland104_pc_tx.ttarch` | 70,835,108 | `aa22bdb96a2f9708f159537d10aa5962bc6fa9f779ce745c238c529d8dc1f03a` |

Chapter 5 (optional):

| File | Size (bytes) | SHA-256 |
|---|---|---|
| `MonkeyIsland105.exe` | 6,009,344 | `43ce5d0316735ecd4f355512c6814b87f9a0a1a3b18cc292dc6fa2202ddfc2dc` |
| `Pack/1_MonkeyIsland105_pc_data.ttarch` | 41,261,041 | `a25c47e87dc4318ab2a9b916d84be2d993f264c6bf911847fc6be5303e674dcc` |
| `Pack/2_MonkeyIsland105_pc_voice.ttarch` | 57,077,480 | `476ae59eb63a33d1113d3e6f83c4087384132b75c2aeed62a9a22b5f758adea6` |
| `Pack/3_MonkeyIsland105_pc_ms.ttarch` | 29,164,593 | `d9e4a4f9e608c7a0f34506fb4fdfa9d55ab894448d071ccd0084426356560b04` |
| `Pack/4_MonkeyIsland105_pc_tx.ttarch` | 67,882,100 | `8a06145ce089d6c96851e0ce50ab0fceccf42c7fd9da8369680718fd77706b28` |

These are the files of the GOG release. Other releases, such as Steam's, may work, but they have not been tested.

## Installing on the Vita

### The easy way: the installer

`TOMIVitaInstaller.exe` (from a release, or built from `tools/installer/`) makes the whole folder for the
Vita from your own PC copy of the game, for chapters 1 to 5. Point it at the "Tales of Monkey Island"
folder or at any one chapter's folder, or let it find a GOG install by itself (then Steam). It checks each
chapter's files against the checksums above and writes:

- `tomi_pc\`, chapter 1's four archives and `MonkeyIsland101.exe`, for `ux0:data/tomi_pc`;
- `tomi_pc2\` to `tomi_pc5\`, the same for each of the other chapters you have, for the folders of the
  same names in `ux0:data`;
- `TOMI.vpk`, with the game's own pictures on the bubble and the LiveArea, made from your copy
  (chapter 1's pictures when it is there);
- `READ ME - how to copy.txt`, with the steps.

Then do steps 3 and 4 below. To build the installer yourself, run
`powershell -ExecutionPolicy Bypass -File tools\installer\build_installer.ps1`. It needs Python 3 with
PyInstaller and Pillow, and the program lands in `build\installer\`. To run it without a window:
`python tools\installer\tomi_installer.py --pc <game folder> --out <folder> [--vpk TOMI.vpk] [--chapters 1,2,3,4,5] [--no-pictures] [--check]`.

### By hand

1. On the memory card, create the folder `ux0:data/tomi_pc/`.
2. From your game folder (`Tales of Monkey Island 1`), copy `MonkeyIsland101.exe` and the four
   `.ttarch` files from `Pack` into `ux0:data/tomi_pc/`. That is about 270 MB. With VitaShell you can
   copy over FTP (SELECT) or USB (START → USB).
   For another chapter, do the same with its own `MonkeyIsland10<n>.exe` and its four `.ttarch` files, into
   `ux0:data/tomi_pc2/` to `ux0:data/tomi_pc5/` (about 197 to 243 MB each).
3. Copy `TOMI.vpk` (from a release, or built as below) to `ux0:` and install it in VitaShell (X → Install).
4. Start *Tales of Monkey Island* from the home screen. The first start prepares the shaders behind a
   progress bar, so it takes longer.

The game writes its log, for every chapter, to `ux0:data/tomi_pc/log.txt`. Please attach it when you report a problem.

### Controls

| Vita | What it does |
|---|---|
| Front touch screen | Tap to use things, hold and drag to walk (as on the iPad) |
| Left stick | Walk |
| START | Menu |
| SELECT / TRIANGLE | Inventory |
| CROSS | Choose in dialogs, the inventory and menus |
| SQUARE | Examine the item in the inventory |
| CIRCLE | Look at a thing, drop the item in hand, or skip a spoken line |
| L (held) | Combine items; show and name the hotspots |
| R (held) | Run |
| D-pad | Move through menus and save slots |

## Building

The steps were tested on Windows with MSYS2 (UCRT64).

Prerequisites:
- [VitaSDK](https://vitasdk.org)
- CMake and Ninja
- Python 3
- For the PC development build: MSYS2's SDL2, zlib, libvorbis and libogg packages

```bash
# once: vitaGL with the port's patch (tools/vita/vitagl_tomi.patch), into tmp/vitagl/libvitaGL.a
sh tools/vita/build_vitagl.sh

# the Vita package: build/vita/TOMI.vpk (VITASDK must point at the VitaSDK folder)
export VITASDK=/c/vitasdk PATH=/c/vitasdk/bin:$PATH
cmake -S . -B build/vita -G Ninja -DTOMI_PLATFORM=vita -DCMAKE_BUILD_TYPE=Release
cmake --build build/vita
```

The PC build exists only for development and testing: the comparison tools and the automatic player
run on it. It is not a release.

```bash
cmake -S . -B build/pc -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/pc
cd "<game folder>/Tales of Monkey Island 1/Pack"
<project>/build/pc/play.exe . $(ls *.ttarch) --pc ../MonkeyIsland101.exe
```

## Verification

The port is checked against the original game:

- **Script calls and states.** The real PC game runs with a small logging DLL
  (`tests/oracle/d3d9_proxy`), which records what the scripts ask the engine and what they get back. The
  port's log of the same moments is compared line by line (`tools/oracle_diff.py`).
- **Pictures.** `tests/render_shot.cpp` renders a frame of the port from a given moment, to compare with
  a screenshot of the real game.
- **Headless checks.** The `tests/*_check.cpp` programs read every archive, mesh, texture and animation,
  and `tests/port/player.lua` plays chapter 1 through. Together with `player_2.lua` to
  `player_5.lua` it plays the other chapters. These scripts give away puzzle solutions.

The method and the results are in [`docs/verification.md`](docs/verification.md) and on the wiki's
[Checking against the real game](https://github.com/maxxieheart/tales-of-guybrush-vita/wiki/Checking-against-the-real-game)
page.

## Project layout

| Folder | What is in it |
|---|---|
| `src/engine/` | The engine rewrite (portable C++17): archives, metadata, properties, scenes, animation, dialog, sound, the renderer |
| `src/app/` | The game program (boot, loading screens, the main loop) |
| `src/platform/` | The platform layer: `vita/` (VitaSDK + vitaGL) and `pc/` (SDL2 + OpenGL, for development) |
| `src/lua/`, `src/speex/` | Lua 5.1.4 and Speex, the versions the game uses |
| `tests/` | Headless checks, the picture tool, the automatic player and the comparison DLL |
| `tools/` | Python readers for the game's formats, Ghidra scripts, Vita helpers |
| `docs/` | Design notes and format descriptions |
| `RECON.md` | The working log: every finding, fix and measurement, by date |

## Credits

- **Telltale Games**, for *Tales of Monkey Island*.
- [**Lua 5.1.4**](https://www.lua.org) (MIT), PUC-Rio. It is included in `src/lua` with the changes
  described in [`docs/lua-vm.md`](docs/lua-vm.md).
- [**Speex**](https://www.speex.org) (BSD-3-Clause), Xiph.Org Foundation, for the voice lines.
- [**libvorbis / libogg**](https://xiph.org) (BSD-3-Clause), Xiph.Org Foundation, for the music.
- [**zlib**](https://zlib.net) (zlib licence).
- [**vitaGL**](https://github.com/Rinnegatamante/vitaGL) (LGPL-2.1), Rinnegatamante, with a small patch in
  `tools/vita/vitagl_tomi.patch`.
- [**VitaSDK**](https://vitasdk.org) and the PS Vita homebrew community (HENkaku, VitaShell, ShaRKBR33D,
  ssh-vita, [Vita3K](https://vita3k.org)).
- [**SDL2**](https://libsdl.org) (zlib licence), for the PC development build.
- [**Ghidra**](https://ghidra-sre.org) (Apache-2.0), for studying the iPad and PC executables.
- **PT Serif** and **EB Garamond** (SIL Open Font License; see `tools/fonts/PT_Serif_OFL.txt` and
  `tools/installer/fonts/EBGaramond-OFL.txt`).
- The platform layer started from an earlier PS Vita port by the same author.

## Licence

The port's own code is under the [MIT licence](LICENSE). The third-party parts keep their own licences
(see Credits).

## Disclaimer

This is an unofficial fan project. It is not affiliated with, endorsed by or connected to Telltale
Games, LucasArts, Lucasfilm, Disney or Sony Interactive Entertainment. *Tales of Monkey Island*, *Monkey
Island* and Guybrush Threepwood are trademarks of their respective owners. No game data, original code
or copyrighted game assets are included. Please buy the game.
