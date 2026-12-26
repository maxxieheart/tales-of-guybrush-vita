# Playing on the PS Vita

The game program for the Vita is `build/vita/TOMI.vpk` (title id TOMI00001, "Tales of Monkey Island").
It needs a Vita that runs homebrew (HENkaku / h-encore / Enso) with **VitaShell**.

## The easy way: the installer

`TOMIVitaInstaller.exe` (`tools/installer/`) makes a folder with everything below from your own PC copy
of the game, for the chapters you have, with a "READ ME - how to copy.txt". Steps 1 and 2 are still yours.

## Step 1 - once: the system's shader compiler

The drawing library (vitaGL) builds its shaders on the Vita, with Sony's compiler module.
`ur0:data/libshacccg.suprx` must exist. If you have not set it up for another homebrew game already,
the usual way is the ShaRKBR33D app (it extracts the module from the system for you).

## Step 2 - once: allow "unsafe" homebrew

The game raises the Vita's clock speeds (444 MHz), which needs extended permissions:
in **HENkaku Settings** (Settings -> HENkaku Settings) turn on **Enable Unsafe Homebrew**.

## Step 3 - copy the game data

Each chapter has a folder of its own on the memory card. Into it go five files of the PC game: the
chapter's four archives from its `Pack` folder and its `MonkeyIsland10<n>.exe` (the port reads the
scripts' key from it).

| Chapter | Folder on the Vita | Files | About |
|---|---|---|---:|
| 1 Launch of the Screaming Narwhal | `ux0:data/tomi_pc/` | `1_` ... `4_MonkeyIsland101_pc_*.ttarch`, `MonkeyIsland101.exe` | 276 MB |
| 2 The Siege of Spinner Cay | `ux0:data/tomi_pc2/` | the same with `102` (not `0_shaders`, `0_t3_fx`) | 197 MB |
| 3 Lair of the Leviathan | `ux0:data/tomi_pc3/` | the same with `103` | 209 MB |
| 4 The Trial and Execution of Guybrush Threepwood | `ux0:data/tomi_pc4/` | the same with `104` | 243 MB |
| 5 Rise of the Pirate God | `ux0:data/tomi_pc5/` | the same with `105` | 201 MB |

In VitaShell press **SELECT** to start the FTP server, or connect the USB cable (START -> "USB"), then
copy the folders over from Windows Explorer. (The iPad data in `ux0:data/tomi/` still works for chapter 1,
when there is no PC data or `use-ipad.txt` is there.)

## Step 4 - install the app

1. Copy `build\vita\TOMI.vpk` to `ux0:` (the top of the memory card).
2. In VitaShell go to `ux0:`, highlight `TOMI.vpk`, press **X** and choose "Install".
3. A "Tales of Monkey Island" bubble appears on the home screen. The first start prepares the shaders
   behind a progress bar.

With more than one chapter on the card the game begins with the choice: d-pad, stick, L / R or a finger
drawn across to go through them, CROSS, START or a tap to play, CIRCLE to leave.

## Controls

| Vita | does |
|---|---|
| front touch screen | tap to click, hold and drag to walk |
| left stick | walks Guybrush |
| CROSS | choose, in talks, the inventory and menus |
| CIRCLE | look at what was touched last, put the item in hand away, skip a spoken line |
| SQUARE | examine the item in the inventory |
| SELECT or TRIANGLE | the inventory |
| START | the menu |
| L (held) | show the names of what can be used (on the map: of the places); combine in the inventory |
| R (held) | run |
| d-pad | moves through menus, settings and saved games |

## When something goes wrong

- The app's log: `ux0:data/tomi_pc/log.txt`, for every chapter (the runs before it: `log-previous.txt`,
  `log-previous2.txt` ... `4.txt`). Copy it back to
  the PC and share it.
- Saved games and settings: `ux0:data/TOMI00001_pc/` (chapter 1), `TOMI00001_pc2/` ... `TOMI00001_pc5/`.
- A crash leaves files named `psp2core-...` in `ux0:data/`.
- If parts of the picture show as flat see-through bands (the emulator does this with the
  compressed iPad textures), create an empty file `pvrtc-off.txt` in the data folder: the textures are
  then unpacked on the CPU (more memory, slower loading).
- `autorun.txt` in the chapter's data folder (tests only): lines `frame:lua code`, run at that frame, for example
  `300:Game_New()`. Delete it for normal play.

## On the PC, in the Vita3K emulator

`& tools\vita\run_vita3k.ps1 [-Seconds 90] [-Shots 20,45,80] [-Autorun "300:Game_New()"]` installs
the vpk into Vita3K (`C:\vita3k`), links the data folder in (a junction, nothing copied), runs it,
saves screenshots in `tmp\vita3k` and the app's lines in `build\vita\vita3k_log.txt`. Mouse clicks
on Vita3K's window are front-panel touches (hold the button a moment).
