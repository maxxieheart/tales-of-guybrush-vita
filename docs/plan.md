# Plan

> **This is the plan of December 8, 2026, kept as a record.** What became of it (2026-12-26): phases 0
> to 3 are done, and phase 4 mostly. The port runs the **PC data**, not the iPad's (decided on
> 2026-12-10, for the PC release's look), so chapter 4 needed no iPhone formats: its archives and chapter 3's
> are encrypted with the scripts' key, which the port reads from the player's own exe. All five chapters
> play to their credits on the PC. Left: playing chapters 2 to 5 on the Vita, and speed there. Today's
> state: [How this port was made](https://github.com/maxxieheart/tales-of-guybrush-vita/wiki/How-this-port-was-made), 1.7; open points: [Tips for developers](https://github.com/maxxieheart/tales-of-guybrush-vita/wiki/Tips-for-developers), 11.7.

Readable C++ rewrite of Telltale Tool (T3 Trunk) guided by the iPad build's names; the game's
own Lua scripts run unchanged on it. The Windows (GOG) build is the runtime oracle.

## Sources of truth
- **iPad HD Ch. 1 v1.1 `MonkeyIsland101`** (ARMv7, full symbols + source files): names,
  classes, module structure, the OpenGL ES renderer, touch input. Ghidra project
  `ghidra/tomi_ios`, every function tagged with its source file.
- **iPad data** (`.ttarch` v9): the data the port loads (decided, see below).
- **Windows build** (x86, MSVC, stripped, same Trunk engine): runtime oracle through a proxy
  `d3d9.dll` (docs/verification.md); its data (v8) for comparisons.
- **Lua 5.1.4** (MIT): linked, with the changes in docs/lua-vm.md.

## Data source: decided (Phase 0)
**iPad data** for chapters 1, 2, 3, 5: same engine as the reference, unencrypted scripts that
the stock Lua loader reads, textures already PVRTC (the Vita GPU's own format, nothing to
convert), reduced for a mobile memory budget. The PC data differs only in render formats
(meshes, textures, shaders) and the dialog/language databases; scenes, chores, animations,
props are the same format. Keep the PC reader for oracle comparisons.

**Chapter 4**: exists only as the iPhone build (later `Branches/DecemberIOS` engine). Its data
has newer `Animation`, `Chore`, `ChoreResource`, `D3DMesh`, `T3VertexBuffer` versions than the
iPad Trunk engine, so it needs those serializers from the iPhone build (which also has symbols).
Alternative: PC chapter 4 data, but its archive file table is encrypted (Blowfish, key in the
exe) and its render data is D3D9. Decide in Phase 4 after chapters 1-3 work; both are bounded.

## Phases
| Phase | What | Estimate |
|---|---|---|
| 0 | Repo, tools, Ghidra project, archives, VM check, API map, data decision, oracle plan | **done** (1 day) |
| 1 | Meta-stream reader for every type Ch. 1 uses (scene, prop, chore, anm, skl, d3dmesh, d3dtx, dlg/dlog, landb, wbox, imap, style, ptable); Lua VM (5.1.4 + changes) + script threads; first ~100 API functions; a scene's scripts running headless; oracle DLL logging API calls | 3-4 weeks |
| 2 | Renderer (iPad GL ES path -> GL / vitaGL), skinning + animation, chores, walk boxes and movement, dialog and inventory | 4-5 weeks |
| 3 | Audio (FMOD formats -> the platform layer's sound mixer), cut-scenes, save/load, menus, Vita controls | 2-3 weeks |
| 4 | Vita backend and performance; Ch. 1 playthrough; chapters 2, 3, 5; chapter 4 data route | 3-4 weeks |

Total after Phase 0: **12-16 weeks** (about 3-3.5 months).

## Open items
- 20 meta type names still unresolved (mostly shader / style internals).
- PC chapter 4's encrypted archive table (Blowfish key) - only if the PC route is taken.
- The `luaV_equalval` change in detail; float number formatting.
- Audio payload formats (`.aud`, `.vox`: FMOD Ex / Speex) - Phase 3.
- Lua run from data (`.dlg`, chores, props) - added to the API map in Phase 1.
