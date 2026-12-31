# 3. Telltale data formats

[Home](Home) · previous: [How Telltale Tool works](How-Telltale-Tool-works) · next: [Reverse engineering](Reverse-engineering)

This chapter describes how *Tales of Monkey Island*'s files are stored, as far as the port needed to
read them. It describes formats only: no game data is in this project, and you need your own copy of
the game. The full byte-level reference is [docs/formats.md](https://github.com/maxxieheart/tales-of-guybrush-vita/blob/main/docs/formats.md); this chapter explains
the ideas and the traps.

---

## 3.1 Where the files are

The game ships its files inside **archives** (`.ttarch`). Chapter 1 comes in three releases the
project has looked at:

| Release | Archives | Archive version | Notes |
|---|---|---|---|
| iPad HD (`.ipa`, a zip) | 7 English + German ones, `Payload/MonkeyIsland101.app/Pack/` | 9 | Executable has a **full symbol table**: the map for the rewrite |
| PC (GOG) | 4: data (9,100 files), voice (1,650), ms (261), textures (1,091) | 8 | The data the Vita port runs; the real game is the reference |
| Wii (WiiWare) | inside the Wii's own U8 container | 7 | Studied only, to see what Telltale simplified |

The iPad `.ipa` and the iPhone "`.7z`" files of later chapters are really **zip** files.

## 3.2 Archives (`.ttarch`)

An archive is a header, a table of folders and files, and the data:

- Little-endian numbers. Version 8 (PC) or 9 (iPad/iPhone).
- The data may be **compressed in chunks** of 64 KB or 128 KB with raw deflate (zlib window bits
  -15). File offsets point into the *uncompressed* stream.
- Chapters 1, 2 and 5 are **not encrypted**. On the PC, archives of **chapters 3 and 4** are (the header's
  `info_mode` is 1): the file table, once unpacked, and each data chunk, as it lies packed in the file, are
  Blowfish in whole 8-byte blocks with the scripts' key of that chapter, which the port reads at run time from the
  player's own exe; the bytes left over at a chunk's end are in clear. The port reads them since 2026-12-25
  (8b52828), decrypting piece by piece while it unpacks. (The survey of 2026-12-21 had taken the chunks for plain
  deflate; its results are in [chapter 15](What-is-ported).)
- Readers: `tools/formats/ttarch.py` (Python; no encrypted archives) and `src/engine/ttarch.cpp`. The check `ttarch_check`
  reads every file of every archive: 27,371 files, 0 failures.
- **Read neighbouring chunks together.** A new place's files are spread over many chunks of ~40 KB.
  Read one by one, the dock took 560 reads from the memory card; since a51703b neighbouring chunks
  come in one read of up to 512 KB (124 reads for the dock; `small-reads.txt` / `TOMI_SMALL_READS=1`:
  as before), and since f6a2c65 a thread of its own does the reading a few runs ahead of the
  unpacking, so the card and the processor cores work at the same time (`render/load_many.cpp`;
  `read-inline.txt` / `TOMI_READ_INLINE=1`: as before).

## 3.3 Meta streams: the format of nearly everything

Every file except scripts is a **meta stream**: it starts with `ERTM`. The header lists the C++
classes the file uses, each as two numbers:

- a **type id** = CRC-64 (ECMA-182 polynomial, not reflected, start 0) of the **lower-case C++ type
  name** (`scene`, `propertyset`, `handle<scene>` ...). Telltale writes container names without
  `std::`.
- a **version id** = a checksum of the class's layout. **Two builds with the same version id store
  that class the same way.** Comparing version ids between builds tells you, before reading a single
  byte, which formats differ.

### The rules for reading a class

The engine has one generic reader. For each member of a class, in declaration order:

1. If the type or member has **flag bit 0**, skip it (not stored).
2. Otherwise the member is wrapped in a **block**: a 4-byte size (counting itself) then the data,
   **unless flag bit 1** says it is stored bare (`int`, `float`, `bool`, `Symbol` ...).

And the basic types:

| Type | Stored as |
|---|---|
| `bool` | **one byte, the character `'0'` or `'1'`** (the first reader took every `'0'` as true) |
| `String` | 4-byte length + bytes, no terminator |
| `Symbol` | 8-byte CRC-64 + a debug string (always empty in shipped files, so 4 more zero bytes) |
| `Handle<T>` | the file name as a String |
| `DCArray`, `List`, `Set` | count + elements (no block per element) |
| `Map<K,V>` | count + key/value pairs |
| Vectors, quaternions | raw floats |

About 45 classes have **their own** serializer (property sets, scenes, animations, chores, dialogs,
meshes, textures...). Only those need to be read from the original code; the rest follow the generic
rule, so a **schema** (the list of classes, members, types and flags) is enough.

### Where the schema came from

The member lists are not stored anywhere as data: they are built at start-up by code. The project
ran each of those builder functions in **Ghidra's emulator** and read out what they built (543
classes, 1,670 members, 631 type descriptions, 0 failures). The result is
`src/engine/meta/meta_schema.inc`. Chapter 4 explains how. Some classes build their descriptions
inline and had to be written by hand (Skeleton, `UID::Generator`, `DlgObjID`, `LocalizeInfo`).

**Work out each type's reading once.** The generic reader first looked up a class's members, flags
and types every time it met the class. Since adf0eba each type's way of being read is worked out once
(`MetaPlan`) and names are kept as pointers (`MetaName`): animations take 5.7 times fewer
instructions to read, chores 3.7, dialogs and language files 4 to 6. All 11,302 files give the same
tree as before.

### Property sets inside files

A PropertySet stores a version, flags and a list of parent `.prop` files, then a block of **groups**:
per value type, the type name's Symbol, a count, and that many key/value pairs. Two traps:

- Flag `0x400`: a **second** property set follows inside the same block; the original reads it and
  throws it away. It was the last unread data in chores.
- The value type is identified by name (`Map<String,String,less<String>>`), so the exact Telltale
  spelling matters.

## 3.4 Scenes, props, chores, animations, skeletons

These are the same on the iPad and the PC (same version ids):

- **Scene**: members, then a block with the list of agents (name + property set).
- **Chore**: header members, then the resources and the agents **without** a block around them. Each
  resource carries a whole **Animation** (its control animation) and its own property set; 844 of
  them in chapter 1 embed a look-at object, stored like an animation.
- **Animation** (`.anm`, version 4 in all of chapter 1): a list of animated values, each of a value
  class, then per-value flags and names (bit-packed symbols).
- **Skeleton** (`.skl`): a list of bones: name, parent, rest position and rotation, scales, group
  membership.

### Compressed animation keys

Most bone animation is stored as **bit-packed deltas**:

- **CompressedTransformKeys** (78,004 values in chapter 1): a header with the key count, seven bit
  widths (rotation x y z w, position x y z), a bound from a fixed table, then blocks of keys. Each key
  adds a delta to the previous one; rotations are renormalised.
- **CompressedTimeKeys**: the key times, also as deltas from 1/30 s steps. A plain 30 fps track is one
  block with 0-bit samples. Time coding is lossy: 51 phoneme tracks step back by up to 5 ms.
- **CompressedPhonemeKeys**: mouth shapes, stored absolute (no deltas).
- **CompressedVector3Keys2**: scale tracks.
- **CompressedKeys<T>**: plain keys; **`CompressedKeys<bool>` stores raw 0/1 bytes**, the one
  exception to the `'0'`/`'1'` rule.

The decoders were written in Python first (`tools/formats/animkeys.py`), then in C++, and the two
compared: they agree to 4e-9.

- A survey of every non-bone value in every `.anm` (`meta_check -anmprops`): "Runtime: Visible"
  (yes/no, 111 animations), "Field of View" (72 camera animations), stride and relative-node vectors,
  phonemes, and two yes/no names that were not identified at first. Those two turned out to be
  **texture names** (the seagull's `sk37_seagull_wingsfolded.d3dtx` and `sk37_seagull_wings.d3dtx`):
  a yes/no value with flags `0x17000000` says whether that texture's parts show (chapter 2.6).
- Animations (`.anm`) can carry `CompressedKeys<bool>` tracks for properties such as
  "Runtime: Visible", not only bone transforms. A reader that skips them loses visibility changes.
  Some yes/no values are stored as a single constant instead of keys; read those too.
- **Value flags matter beyond the kind.** A blocking track's Transform value normally has flags
  `0x4000100`; with bit 0 set (`0x4000101`) the real game ignores it (chapter 2.6).
- **`KeyframedValue<Transform>`** tracks (plain keyed transforms, not compressed) exist too: the real
  run animation `sk20_move_guybrushrun.anm` is made only of them, with a constant "relative node"
  value of 3.2 (the stride).

## 3.5 Dialogs and text

- `.dlg` = `DialogResource` (the system all 26 game dialogs use). `.dlog` = `Dlg` (newer, 2 files).
  **Read the class table, not the extension.**
- Dialog elements can carry **rules**, **style guides**, and **editor notes** (author, date, text:
  shipped in the files).
- Text is not in the dialog: it is a **language database** id (`english.langdb`). 2,322 of 2,324
  text ids resolve.
- An entry of a language database can name another line's voice and mouth animation (`mhVoiceData`, `mhAnimation`;
  [How Telltale Tool works](How-Telltale-Tool-works), 2.10).
- `.landb` = LanguageDB (with `.dlog`), `.langdb` = LanguageDatabase.
- The PC data has four language databases: `english`, `french`, `german`, `russian.langdb` (each a
  full translation, ~2,400 entries). The text is 8-bit: Western letters for French and German, and
  **Windows-1251 for Russian** (Cyrillic at codes 0xC0-0xFF). The game's fonts have only Western
  letters at those codes, so Russian showed as accented Latin until the port added its own Cyrillic
  glyphs (36cc58f, chapter 6.2). Which versions have which languages:
  [chapter 16](Hidden-content).
- Plain text files exist too: `credits.txt` (read by `GetTextFileContents`) has Windows line ends
  (CR LF); the original counts each of CR and LF as a line break (chapter 2.12, "Text").

## 3.6 Sound and voices

- `.aud`: a short header and a WAVE format block, then an **Ogg Vorbis stream at offset 56**. A
  sound's length can be read from the first 4 KB of the file; the port no longer reads a whole music
  file (1.4 MB) just to learn its length (1350e65).
- `.vox` (iPad voices): Speex ultra-wideband, 32 kHz, 640 samples a packet, with a packet position
  table. Every 64th packet could be Blowfish-encrypted; none are in chapter 1.
- The PC keeps most voice lines as `.aud` (Ogg) and only a few as `.vox`. The port first looked only
  for `.vox` and the PC opening had almost no voices.

## 3.7 Meshes and textures: where iPad and PC differ

Only the render classes and the dialog/language databases differ between iPad and PC (10 classes
with a different version id, 28 iPad-only, 2 PC-only).

### Textures

| | iPad | PC |
|---|---|---|
| Picture data | a **PVR v2 file** inside the texture: PVRTC 2 or 4 bits per pixel (the Vita's GPU reads PVRTC directly) | a **whole DDS file** inside the texture: mostly DXT1 (551) and DXT5 (377) |
| Mip maps | stored | **only the top level is stored; the engine builds the chain at load** (see below) |
| Bump maps | — | 129 `bmap_*` textures keep their picture in a nested texture (a raw section), top level empty |

Reading the PC texture with the iPad layout gave nonsense (a width of 131,121): the PC build's class
description differs. The PC has 27 members, in another order, and `mSamplerState` is **one 4-byte
value**, not a list as a guess by member name suggested. The PC layouts were recovered from the PC
executable (chapter 4) into `meta_schema_pc.inc`; the reader switches to them when it opens a
version 8 archive.

**Building the PC's mip maps is costly.** The smaller sizes the PC files leave to the engine were most
of the processor's work when a new place loaded: 3.0 thousand million ARM instructions for the dock's
pictures, four times the unpacking of the archives. Since b222b36 they are made straight from the
compressed DXT blocks (`render/dxt_mips`, no detour through RGBA: about a quarter of the
instructions), and since 6a147d7 with NEON, eight blocks at a time (0.66 thousand million for the
dock). Both give the same bytes as before (`tests/dxt_mips_check`; `TOMI_SLOW_MIPS=1`: the earlier way).

**`mSamplerState` holds the texture's wrap mode**: bits 0-3 for the U direction and bits 4-7 for V,
1 = repeat, 0 = clamp (stop at the edge). In the PC files 955 pictures have 0x11 (repeat both ways);
0x00 (clamped) is on the end cut-scene's "Tales of" banner and its title, the chapter screen's
background, `beckmann_lookup` and `ui_item_coffinmonkey`; 0x01 and 0x10 once each. The port reads it
since c8f009d (`TextureImage::sampler_state`; `TOMI_SAMPLER_LOG=1` prints each).

### Meshes

- The PC `D3DMesh` differs from the iPad one only in its texture lists.
- After the members come the **index buffer** (iPad: compressed with a run/delta bit stream; PC: plain)
  and one **vertex buffer per stream**: positions, normals, weights, bone indices, UVs, tangents,
  colours.
- **Bone indices on the PC are four bytes, each an index into the triangle set's bone palette** (a
  short list of bones per part, because each bone matrix takes four shader registers).
- **PC vertex alpha is one 32-bit float per vertex.** This took three tries: first read as byte 3 /
  255 (the rain nearly vanished), then as byte 2 / 128 (worked for the rain by luck), and finally,
  after tracing the real game's vertex layout, as a float (the mist over the sea appeared).
- PC characters have 5-12 % more vertices (the iPad build welded them). The PC meshes also contain
  16-20 % **degenerate** (zero-area) triangles.
- Triangle sets carry the alpha mode, double-sided flag, lighting group, glow intensity, bump height,
  and texture names.
- **Rigid triangle sets.** A mesh can move parts without any per-vertex bones: no `mWeights` or
  `mBoneIndices`, empty `mSkinningData` / `mBoneData`, but one `mBonePalettes` entry with several
  bones, and each triangle set names **its** bone (`mBoneMatrixIndex`). The set then moves whole with
  that bone. Club 41's door (`obj_doorflotsamtownclub41.d3dmesh`): sets 0-2 on bone 0, set 3 (the
  slit plate, 12 triangles) on bone 1, which the slit animations turn. The port drew such meshes
  unposed until d60984c, so the slit never opened. Others: the Keelhauler weathervane and printing
  machine, the town bell, `obj_coffinmonkey`, `fx_cloudedeyes`. Meshes whose sets name only one bone
  stay unskinned (cheaper). `TOMI_NO_RIGID_SETS=1`: as before.
- **A PC triangle set can end in triangle strips.** Besides `mNumPrimitives` (the listed triangles) a
  set has `mNumTotalIndices` (its whole length in the index buffer) and `mTriStrips` (where each strip
  starts). Guybrush's face set: 552 listed triangles = 1,656 indices, but 1,679 in total; the last 23
  indices are one strip of 21 triangles (13 of them not zero-area), and they are his left cheek. The
  port drew only the list, so the sea showed through his face on the deck. Strips are in **105 sets**
  of the 357 PC meshes; since 788668f the port turns them into listed triangles (every second one's
  winding reversed, zero-area ones left out). It also filled the pirate ship's diamond windows, holes
  in the barrels and in Elaine. Lesson: when triangles are missing, compare the index counts first.
- **Other set fields found by a survey of all 357 PC meshes:** reflection maps (`mhEnvMap`, with
  `mfReflectivity`) in 5 sets, and **specular colour maps** (`mhSpecularColorMap`) in 77 sets, all in
  Flotsam's locations. The specular values themselves are the set's specular colour,
  `mfEccentricity`, `mfReflectivity` and "specular on alpha" (chapter 2.12). There are no
  vertex-animated, toon or generated-texture-coordinate sets in chapter 1. (Chapters 4 and 5 have sets with
  `mUVGenMode` 1, whose picture lies on the screen: chapter 6.12.) "Camera Facing Type" is set
  only in `module_renderable.prop` and on one glow bottle, both 0.
- **Chapters 2-5 use the same file formats** as chapter 1: every class version in every file header
  is the same, except one: `D3DMesh::TriangleSet` has a newer version (hash `b3c77f19`) in chapters
  2-5, with one member more at its end (`mOverride3DAlpha`, as in the iPad's files), which the port reads
  since 2026-12-24 (all 323 meshes of chapter 2 to the last byte). (The survey of 2026-12-21
  could not read 26 files of chapter 3 and 61 of chapter 4; it did not know yet that the chunks are encrypted.)

### Shaders

- PC `.t3fxb` files are Direct3D 9 shader bytecode, disassembled with the system's
  `d3dcompiler_47` (`tools/d3d9_disasm.py`) to read the formulas. iPad `.t3fxb` files are GLSL text.
- The port does **not** use the original shaders; it writes its own GLSL that computes the same thing.
  Disassemblies stay in `tmp/` only.
- **Naming the program a real draw used.** The PC data holds 1,951 shader programs in 1,124 `.t3fxb`
  files. The oracle logs a checksum (CRC32) of each program a draw uses; matching those against all
  the files' programs names them (`normalmap3lights_spc`, `..._lgt_vnd` and so on). The program names
  say what is computed: `spc` specular, `env` reflection map, `lgt` lightmap, `bmp` bump map, `scm`
  specular colour map, `Nlgt` the number of dynamic lights.

## 3.8 Scripts

- iPad: plain Lua 5.1 bytecode (with renumbered opcodes, chapter 2), 100 files.
- PC: `.lenc` = Blowfish ECB over whole 8-byte blocks with a **changed subkey order for decrypting**
  (Telltale's twist). The key lives in the user's `MonkeyIsland101.exe`; the port **reads it from the
  user's exe at run time** and never stores it. On the Vita the exe is copied next to the archives for
  this reason.
- Chapters 2-5 each have their own key, in their own exe (the 2026-12-21 survey decrypted 69 / 71 /
  55 / 67 / 62 scripts for chapters 1-5, to `tmp/chapters/` only). It stands at another address in each: the
  port looks for the tables beside it (since 2026-12-24).
- Decrypted scripts (`script_run --decrypt`) and disassemblies go to `tmp/` only.

## 3.9 The Wii's formats (version 7)

Read to answer "did the Wii simplify the work?" (chapter 6 has the answer: no).

- No size blocks around members; a Symbol is only its 8-byte hash.
- Older member lists (animation "version 1", chores with extra bools, skeletons without
  constraints).
- Rotation and position are **separate** animation channels (two mixers), where the PC stores one
  combined transform channel.
- Member names for unknown fields were recovered from the Wii executable's strings.
- Self-checks that prove a reader right without documentation: index count = 3 × triangle count;
  vertex count = highest index + 1; decoded key times end exactly at the animation's length.

## 3.10 How to check a reader

The project's standard, inherited from earlier ports: a reader is done only when it reads **every
file of the chapter** and **accounts for every byte** (`meta_check`, `metaread.py check`), and where
possible writing back gives the same bytes (`lua_check` re-dumps all 100 scripts byte for byte).

---

Next: [4. Reverse-engineering methods](Reverse-engineering)
