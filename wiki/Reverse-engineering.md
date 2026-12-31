# 4. Reverse engineering

[Home](Home) · previous: [Data formats](Data-formats) · next: [Checking against the real game](Checking-against-the-real-game)

How the project found out what the original engine does. The guiding rule: **behaviour follows the
original, code is rewritten for readability**. Nothing decompiled goes into git; it is read, then the
port's own C++ is written. Every ported module names the original functions it replaces (address and
name) so that anyone can check.

---

## 4.1 The key that opened everything: the iPad symbols

The iPad HD build of chapter 1 (`MonkeyIsland101`, ARMv7) ships with its **full symbol table**:
28,606 named functions and 565 source file names. That gives the class names, function names and
module structure of the whole engine. The PC executable has no names at all.

So the method is:

1. Look up names in the iPad build (`exe/ios-ch1-1.1/MonkeyIsland101_symbols.tsv`, the symbol table
   of your own copy's executable, git-ignored).
2. Decompile or disassemble there.
3. When the PC behaves differently, find the same function on the PC by its strings, call pattern or
   neighbours.

## 4.2 Ghidra set-up

- Project `ghidra/tomi_ios` (git-ignored). Made by `tools/ghidra/import_ios.sh`: headless import as
  ARM little-endian v7, full analysis, then `ApplySymbols.java`, which created 722 functions the
  loader missed and **tagged 26,398 functions with their source file**. In the Functions window you
  can filter by file (for example `Chore.cpp`).
- The scripts find Ghidra through `GHIDRA_HEADLESS` (default: `analyzeHeadless` on the `PATH`; on
  Windows give the full path to `support/analyzeHeadless.bat`).
- Decompile from the command line: `tools/ghidra/decomp.sh <out.c> <address|name-regex>...`
  (read-only, takes about a minute to start; output usually `out/decomp/`).
- **Ghidra allows one user per project.** For a second job at the same time, copy the project
  (`.gpr` + `.rep`) and set `TOMI_GHIDRA_PROJECT=<copy>`.
- The PC exe is in `ghidra/tomi_pc` (no names) for look-ups.
- Other scripts in `tools/ghidra/`: `DumpMetaDescs.java`, `DumpAsm`, `DumpCallers`, `DumpFuncs`,
  `DumpRange`, `XRefs.java`, `FixNoReturn`, `pc_layouts.py`, `gen_pc_schema.py`.

## 4.3 Don't trust the decompiler on these

The decompiler is fast but wrong in predictable places. Read the **disassembly** or the **call
sites** instead when:

- **Float arguments**: the iPad build uses ARM "softfp", so a float travels in a normal register.
  `PathToPos` passes radius **0** (`mov r3, #0`), which the decompiler hid. That one fact fixed path
  finding.
- **Bool arguments** can vanish. `GetSoloItem(name, bool)` lost its bool; the call sites showed
  which callers pass true. It matters because one dialog has four items with the same name.
- **VFP/NEON maths** comes out garbled (the compressed key decoders were read from the disassembly).
- **Big static initialisers** (the reverb preset table, 30 KB of code) don't decompile at all: the
  project simulated it with a small Python script instead (`tools/survey/reverb_presets.py`).
- **Flag constants** built with `orr` instructions.

## 4.4 Running code instead of reading it

Some answers are easier to get by *running* the original code than by reading it:

- **The schema dump.** Class member lists are built by straight-line code at start-up.
  `DumpMetaDescs.java` runs each builder in **Ghidra's p-code emulator**, with calls stubbed, and
  reads what it built: 543 classes, 1,670 members, 0 failures. Pitfalls in Ghidra 11.4.2: mode
  switching branches (`bx`, `blx`, `pop {pc}`) stop the emulator and had to be handled by hand;
  conditional returns need their condition evaluated.
- **Instruction-pattern scanners** in Python (`tools/survey/`):
  - `lua_reg.py` finds every script-API registration by following PC-relative loads across the whole
    code section. (A first version read only near each constructor and found 709 of the 896.)
  - `symbol_globals.py` recovers 274 property key names built at start-up.
  - `meta_compare.py` compares class version ids between builds.
  - `modules.py` sizes the code by area.
- **The port's own code on a pretended graphics chip.** To find why some pictures at the docks came
  out as noise on the Vita, the port's upload code and vitaGL were run as ARM code against a model of
  the chip that refuses what the real one refuses (unaligned compressed copies). It reproduced the
  fault (17-20 of the docks' 286 pictures broken) and proved the cure (none)
  ([Porting to the PS Vita](Porting-to-the-PS-Vita)). When a fault cannot be made to happen on the
  device, making it happen in a model is the next best thing.

## 4.5 The PC executable without names

To read PC-only behaviour (mainly the PC texture/mesh/style layouts and the PC shaders):

- **Find functions by their strings.** A class builder references its member names as strings, so the
  cross-references of `"mTriangleSets"` lead to the mesh's builder. Found this way: textures, style
  guides, meshes.
- **Crawl the type getters** (`tools/ghidra/pc_layouts.py`): each PC type description is set up with
  an MSVC `type_info` (whose mangled name gives the type) and a builder. Container serializers inline
  their element's getter, so those had to be read too. Primitive types have no `type_info`: they were
  named by matching member names against the iPad schema. Result: 159 types, all typed.
- **Find Lua in the exe** without names: through the standard `luaL_Reg` library tables and the
  `"%s:%d: "` string in `luaL_where`. That gave the addresses the oracle needs
  ([Checking against the real game](Checking-against-the-real-game)).
- **Name property keys from CRCs**: hash every string in the binary with CRC-64 and match against
  the 64-bit keys found in the data (a small throw-away script).
- **Name enum values from the PC exe**: the names of an enum appear in order next to each other
  (the nav camera's modes 1-8, `eNone` to `eDynamicConversationCamera`, were read this way when the
  docks' follow camera did not move).

## 4.6 Reading the original's shaders

The PC's shaders are Direct3D 9 bytecode. Disassembled (`tools/d3d9_disasm.py`, using the system's
`d3dcompiler_47`), they give the exact lighting, fog, depth-of-field and glow formulas. Combined with
the oracle's ability to record the **shader constants** and **vertex layout** of a single draw in the
real game ([Checking against the real game](Checking-against-the-real-game)), this settled questions
that guessing could not: the light clamp, vertex alpha as a float, the bump lookup table, the
one-ambient rule, and a part's own ambient colour (the finale's dark horizon). The disassembly stays
in `tmp/`; only the port's own shaders are in the repository.

## 4.7 Earlier ports

The Vita platform layer was adapted from an earlier Vita port, which saved days twice: the platform
code itself, and the **Vita GPU float-to-int rounding bug**, which had already been solved there. Its
lesson that small RGBA mip levels (under 16 × 16) damage vitaGL's memory pool also carried over.

## 4.8 Which library versions are inside a finished program

To build version 1.3 on another computer than the earlier ones, the versions of all libraries in the port's own
installed program had to be known (2026-12-31). The program itself says it:

1. Turn `eboot.bin` back into an ELF: a program for homebrew is packed, not encrypted, so the pieces only have to be
   unpacked and put at their places.
2. Build each library in the versions in question and take the code of every function out of the `.a`.
3. Look for that code in the program with **all addresses left out** (the relocated places are masked on both sides):
   a function that is there byte for byte except for its addresses is the same version. Look at function by function,
   not at the file as a whole: one longer function moves everything behind it.
4. A single function that differs settles it. The commit between the last build with the old code and the first with
   the new one is the version.

The result is in [Porting to the PS Vita](Porting-to-the-PS-Vita), 7.2. The same comparison afterwards shows that a
build from another machine is the same program.

## 4.9 What *not* to do

- Don't copy code from Telltale Editor or other community projects: reference only.
- Don't commit decompiled code, disassembled shaders, decrypted scripts, dumps, pictures or any game
  file. They live in `tmp/` (git-ignored).
- Don't guess a layout from member names. Assume the build has its own layout and read it.
- Don't trust one reading of the code for what the game does at run time: check it with the oracle.
