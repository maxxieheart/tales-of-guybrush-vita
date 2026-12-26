# Port architecture

```
src/app/           the game program for the PC and the Vita (game_main), the choice of the chapter
                   (episodes), loading screen, fps counter, the update's own thread
src/engine/        the Telltale Tool rewrite, portable C++17, no OS calls (only platform.h)
  ttarch.*         .ttarch archives v8/v9, encrypted ones too (docs/formats.md 1)
  resource.*       files by name out of the archives
  meta/            meta streams: class descriptions, CRC64 names, the PC's and the iPad's layouts
  props/           property sets and their inheritance
  script/          script threads (Yield/Sleep), the script API (api_*.cpp), .lenc, the port's menu rows
  scene/           scenes, agents, chores, walking, triggers, cameras, the drawing's copy of the game
  anim/            animations, the mixer, look-ats, reading ahead
  dialog/          talks, language database, subtitles
  render/          meshes, textures, lights, text, glow, depth of field on gfx_gl
  sound/           the FMOD Ex replacement on sound_mix, reverb
  input/, math/, save/
src/platform/      from an earlier port's platform layer: platform.h, pc/ (SDL2 + GL), vita/ (vitaGL), gfx_gl, jobs
                   (helper threads), sound_mix, blocks (small memory blocks), save_later (saves in the background)
src/lua/, src/speex/   Lua 5.1.4 with Telltale's changes (docs/lua-vm.md); the Speex decoder
tests/             headless checks; tests/oracle/ the proxy-DLL side (Windows build); tests/port/ the
                   automatic player
```

Module names follow the iPad build's source files (`GameEngine/<Name>.cpp`): the Ghidra
project tags each function with its file, and `out/survey/modules.tsv` lists functions and
code size per file (`tools/survey/modules.py`).

## Code size (iPad build, by area; `modules.py --areas`)

| area | files | functions | KB | note |
|---|---:|---:|---:|---|
| meta (reflection, PropertySet, handles) | 40 | 7,769 | 1,155 | mostly template instances; one generic implementation in the port |
| dialog / text / language | 99 | 4,583 | 746 | |
| other (StdGlobals, LipSync, FootSteps, NavCam, Style, file systems ...) | 96 | 3,557 | 552 | SyncFs, Mail, Http, Zip: not needed |
| script API (Lua*.cpp) | 51 | 1,295 | 476 | 326 functions used by Ch. 1 |
| scene / agent / camera / input / walk boxes | 25 | 2,360 | 405 | |
| render (T3*, D3DMesh, textures, shaders) | 51 | 1,822 | 338 | |
| animation | 14 | 1,847 | 297 | |
| third party (curl, yajl, zlib, speex, md5) | 92 | 618 | 206 | zlib from the SDK; speex for voices; rest not needed |
| save / engine / threads / prefs | 17 | 639 | 118 | |
| Lua VM | 28 | 570 | 95 | stock source |
| resource I/O, archives | 11 | 270 | 72 | |
| chore | 5 | 245 | 51 | |
| iOS platform, GL backend | 26 | 448 | 63 | replaced by src/platform |

26,398 of the 28,606 functions have a source file; the rest are template / library code.
The rewrite is much smaller than the binary: the reflection system alone is a quarter of it
and collapses into one registry.

## Rules (as in the earlier port)
- Behaviour follows the original; code is rewritten for readability. Each module names the
  original functions it replaces (iPad address + name).
- Quirks are kept and documented, never fixed silently.
- Every ported piece is checked against the original: data readers over all game files
  (byte-exact round trip where possible), the script API against the oracle's call log.

## Memory and floats
The Vita has 512 MB (+128 MB video memory). The PC data the port runs is larger than the iPad's, so memory
is managed place by place ([Vita performance](https://github.com/maxxieheart/tales-of-guybrush-vita/wiki/Vita-performance), 8.9). Lua numbers are floats as in the original (bit-identical script arithmetic on
ARM). Engine maths: IEEE single precision, as on the iPad.
