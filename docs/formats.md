# File formats

Worked out from the files (2026-12-08). Python readers in `tools/formats/`, C++ in `src/engine/`.

## 1. `.ttarch` archives (versions 8 and 9)

`tools/formats/ttarch.py`, `src/engine/ttarch.cpp`. Little-endian.

| field | v8 (PC 2011) | v9 (iPad / iPhone) |
|---|---|---|
| u32 version | 8 | 9 |
| u32 info_mode | 0 (in clear); **1 in PC chapters 3 and 4**: encrypted with the scripts' key (below) | 0 |
| u32 type2 | 2 | 7 |
| u32 files_mode | 1 raw, 2 compressed | same |
| u32 nchunks, nchunks x u32 | compressed chunk sizes (0 when raw) | same |
| u32 data_size | raw: data bytes; compressed: sum of chunk sizes | same |
| u32 priority, u32 9999999, u32 0, u32 0 | | |
| u32 chunk_kb | 64 or 128 (uncompressed chunk size) | 64 |
| u8 0 | | |
| u32 crc | - | present |
| u32 info_size | uncompressed file-table size | same |
| [files_mode 2] u32 zsize + raw deflate | file table compressed | same |

File table: `u32 nfolders`, folders as `(u32 len, chars)`; `u32 nfiles`, files as
`(u32 len, chars, u32 0, u32 offset, u32 size)`. Offsets are into the uncompressed data. Chunks
are raw deflate (zlib window bits -15). Nothing in the iPad or PC chapter 1 archives is
encrypted; the PC scripts themselves are (`.lenc`), the iPad scripts are not.

`info_mode` 1 (PC chapters 3 and 4): the unpacked file table, and each data chunk as it lies packed in the
file, are Blowfish in whole 8-byte blocks with the chapter's script key (the bytes left over at a chunk's end
are in clear). `src/engine/ttarch.cpp` decrypts a chunk piece by piece while it unpacks it.

Chapter 1 archives:

| iPad (`disc/ios-ch1/Pack`) | files | | PC (`pc/.../Tales of Monkey Island 1/Pack`) | files |
|---|---:|---|---|---:|
| `0_cms_prod` (menus, raw) | 92 | | `1_..._pc_data` (raw) | 9,170 |
| `0_mesh` (raw) | 511 | | `2_..._pc_voice` | 1,650 |
| `0_prefs_project` | 1 | | `3_..._pc_ms` (music) | 261 |
| `1_..._english_iphone_data` (compressed) | 8,295 | | `4_..._pc_tx` (textures, compressed) | 1,091 |
| `2_..._english_iphone_voice` | 1,646 | | | |
| `2_..._iphone_textures` (compressed) | 939 | | | |
| `3_..._english_iphone_ms` | 261 | | | |
| `Localized/german/*` (3 archives) | | | | |

## 2. Meta streams (`ERTM`)

Every data file except scripts starts with `"ERTM"`, `u32 n`, then `n` x `(u64 type CRC, u32
version CRC)`: the classes serialized in the file and their layout versions. The type CRC is
CRC-64/ECMA-182 (poly 0x42F0E1EBA9EA3693, not reflected, init 0) of the **lower-case plain C++
type name** (`scene`, `scene::agentinfo`, `propertyset`, `handle<...>`). Names resolve from the
iPad symbol table (`tools/formats/metastream.py --names ...`); 20 of ~160 types are still
unresolved.

Body (`src/engine/meta/meta.cpp`, `tools/formats/metaread.py`; iPad functions in brackets):
- **Generic class** (`Meta::MetaOperation_Serialize` 0x1e99cc): the members in declaration
  order. A member is skipped if its type's flags or its own flags have bit 0 (e.g. `Ptr<T>`,
  members the class writes itself); otherwise it is wrapped in a **block** - `u32 size`
  (counting the 4 bytes) then the data - unless the type's or the member's flags have bit 1
  (`int`, `float`, `bool`, `Flags`, `Symbol` ...). Type flags = the type's getter's flags | its
  builder's flags; both, and the member lists, are dumped from the executable
  (`tools/ghidra/DumpMetaDescs.java` -> `src/engine/meta/meta_schema.inc`).
- **Intrinsics**: little-endian; `bool` is one byte, the character `'0'` or `'1'`
  (`MetaStream::serialize_bool` 0xb72a0). **String**: `u32 length` + bytes (no NUL).
  **Symbol** (0x10e250): `u64 CRC64` + DebugString (`u32 length` + chars, empty in shipped
  data). **Handle<T> / HandleLock<T>** (0x202a84): the file name as a String.
- **DCArray / List / Set**: `i32 count` + elements; **Map<K,V>**: `i32 count` + (key, value)
  pairs; **SArray<T,N>**: N elements. Elements are written by their type's serializer with
  no block around each.
- **Vector2/3/4, Quaternion**: the floats, no blocks (0x11e6e8, 0x11d870). **SingleValue<T>**: T.
- **PropertySet** (0x1396a0): its members (`mPropVersion` int, `mPropertyFlags`, `mParentList`
  = List<Handle<PropertySet>> - the parent .prop files), then a block: `i32 groups`; per group
  the value type (Symbol of the type name - Telltale spells container types without `std::`,
  e.g. `Map<String,String,less<String>>`; a String when mPropVersion is 0), `i32 count`, then
  `count` x (key Symbol, value).
- **Scene** (0x32908c): its members, then a block with `i32 n` and n `Scene::AgentInfo`
  (members `mAgentName` String, `mAgentSceneProps` PropertySet).

- **Dialog and language classes** (`meta_dialog.cpp`, `tools/formats/metaread_dialog.py`).
  In this build **`.dlg` = DialogResource** and **`.dlog` = Dlg**; `.landb` = LanguageDB,
  `.langdb` = LanguageDatabase. What reads more than the members:
  - **DialogResource** (0x2a9ef0): members (`mDialogs`, `mSoloItems`, `mTexts` are the id
    lists), then 6 x `i32` counts (dialogs, branches, items, exchanges, lines, texts), then per
    kind (ReadDialogElems<T> 0x2ae378) `count` x `i32` id followed by `count` x the element
    (DialogDialog, DialogBranch, DialogItem, DialogExchange, DialogLine, DialogText).
  - **DialogBase** (0x27ec28, the base of every element): members, then a **Rule** if `mFlags`
    bit 0, then `DCArray<StyleGuideRef>` if `mbHasStyleGuides`.
  - **NoteCollection** (0x41aeb8): members, `i32 n`, n x Note; **Note** (0x418110): members,
    `i32 n`, n x Note::Entry (author, DateStamp, category, text).
  - **Dlg** (0x2b54b4): members, `i32 n` x DlgFolder, `i32 m` x node. Nodes, children
    (**DlgChildSet** 0x2bee98) and conditions (**DlgConditionSet** 0x2bfcac) are heap objects
    (ReadHeapObjPtrToBase<T> 0x2b7680): a Symbol of the concrete class name, then the object.
    These two sets write no members, only `i32 n` and the objects.
  - **DlgObjectProps** (0x2d2bdc): members, then a PropertySet for each of `mFlags` 1, 2, 4.
    **DlgVisibilityConditions** (0x2d6d44): members, then a Rule if `mFlags` bit 0.
    **DlgNodeExchange** (0x3056cc): members, then by DlgNode `mFlags`: bit 0 a NoteCollection,
    bit 1 a DlgLineCollection.
  - Not in the dumped schema (built inline in `MetaClassDescription_Typed<T>`):
    `UID::Generator` = int, `DlgObjID` = Symbol, `LocalizeInfo` = Flags.
  - **VoiceData** (`.vox`): members (mbEncrypted, mLength, mAllPacketsSize, mPacketSamples,
    mSampleRate, mMode = Speex mode nb/wb/uwb, mPacketPositions), then mAllPacketsSize bytes of
    Speex packets at those positions. Ch. 1: 32 kHz ultra-wideband, 640 samples a packet; all
    1,646 decode (`tests/vox_check`, vendored Speex 1.2.1).
  - Text: elements hold a LanguageResourceProxy (`mLangID`); the text is the game language
    database's LanguageResource `mText` (`mPrefix` = the speaker), with `[director's comments]`
    and `{acting commands}` in it (stripped for display).

- PropertySet, continued: when `mPropertyFlags` has bit 0x400, a second PropertySet follows the
  keys inside the same block; the original reads it and throws it away (Ch. 1 chores' resource
  properties).

Ch. 1 (iPad): all 52 scenes, 744 property sets, 28 .dlg, 2 .dlog, 2 .landb and 3 .langdb parse
with every byte accounted for.

### 2.1 Chores, animations, skeletons (`src/engine/meta/meta_anim.cpp`)

- **Chore** (0x205788): its members (`mName`, `mFlags`, `mLength`, `mNumResources`, `mNumAgents`,
  `mEditorProps`, `mChoreSceneFile`, `mRenderDelay`, `mSynchronizedToLocalization`,
  `mDependencies`), then `mNumResources` x ChoreResource and `mNumAgents` x ChoreAgent, each by
  its serializer and with **no block** around it. ChoreAgent is generic (`mAgentName`, `mFlags`,
  `mResources` = DCArray<int> into the chore's resources, `mAttachment`, `mAABinding`).
- **DependencyLoader<true>** (0xbe5e0): bool; when `'1'` the list's class (Symbol, e.g.
  `DCArray<String>`) and the list (ReadHeapObjPtrToBase 0xb7744). No Ch. 1 chore has one.
- **ChoreResource** (0x2113e0): its members (`mVersion`, `mResName`, `mResLength`, `mPriority`,
  `mFlags`, `mResourceGroup`, `mhObject` (HandleBase = a file name), `mControlAnimation` (an
  Animation, in a block), `mBlocks`, the bools, `mResourceProperties`, `mResourceGroupInclude`,
  `mAAStatus`). When `mbEmbedded`: the object's class and the class it is used as (Strings if
  mVersion is 0, else Symbols), then the object by its class's serializer (Ch. 1: 844 embedded
  `Procedural_LookAt`, which is serialized exactly like an Animation, 0x1f7880).
- **Animation** (0x1f139c; also inside every ChoreResource): its members (`mVersion`, `mFlags`,
  `mName`, `mLength`, `mAdditiveMask`), then a block:

  | field | when |
  |---|---|
  | `i32 nvalues` | |
  | `i32 ntypes`; per type: class (String if mVersion 0, else Symbol), `i32 n`, n values | mVersion < 4 |
  | `i32 buffer size`, `i32 ntypes`; per type: Symbol class, `u16 n`, `u16 flags`; then all values, type by type | mVersion >= 4 (all Ch. 1 files) |
  | nvalues x `i32` (each value's mFlags) | mVersion > 2 |
  | `u16 nbytes`; 0: nvalues x Symbol (each value's mName); else nbytes of bit-packed symbols | mVersion > 1 |

- **Animation values** are read by their virtual `SerializeIn`; the base (0xc7dbc) runs the class's
  serializer, these classes have their own:

  | class | layout |
  |---|---|
  | CompressedTransformKeys, CompressedQuaternionKeys2, CompressedVector3Keys2, CompressedPhonemeKeys | `u8 size` (0xff: `u16 size` follows) + bit-packed keys; then CompressedTimeKeys the same way (0x1fd590) |
  | CompressedVertexPositionKeys / NormalKeys | `u16 size` + keys, `u16`, `u16`, then CompressedTimeKeys |
  | CompressedKeys<T> | `u16 n`; n x (T, `float` time); `(n+3)/4` bytes of 2-bit interpolation modes. T = bool is a raw byte 0/1 here |
  | SingleValue<T> | the T (SingleValue<Transform> 0xc7b9c, <float>, <bool> ...) |
  | SingleVector3Value | `u32`; 0xffffffff: a Vector3 follows, else the u32 is a packed value |
  | KeyframedValue<T> | generic: base class blocks (AnimatedValueInterface<T> > AnimationValueInterfaceBase: mName, mFlags), `mMinVal`, `mMaxVal`, `mSamples` (Sample: mTime, mbInterpolateToNextKey, mTangentMode, mValue) |
  | Procedural_LookAt_Value | nothing |

  Ch. 1 `.anm` value classes: CompressedTransformKeys 78,004, SingleValue<Transform> 58,985,
  CompressedPhonemeKeys 1,629, CompressedKeys<Transform> 340, <bool> 119, <float> 27,
  CompressedVector3Keys2 27, SingleValue<float> 44, <bool> 16, SingleVector3Value 13. Chores'
  control animations hold KeyframedValue<T> (float, String, Transform, PhonemeKey, bool, AnimOrChore,
  Color, Vector3, int, Handle<...>). The bit-packed key buffers are not decoded yet (Phase 2).
- **Skeleton**: one member, a DCArray<Skeleton::Entry> in a block (its description is built inline
  in `MetaClassDescription_Typed<Skeleton>::GetMetaClassDescription` 0x64bf0, which the schema dump
  did not run, so the readers spell it out). Entry: `mJointName`, `mParentName` (Symbols),
  `mParentIndex`, `mLocalPos`, `mLocalQuat`, `mRestXform` (Transform), three Vector3 scales,
  `mResourceGroupMembership` (Map<String,float>), `mConstraints`, `mFlags`.

Ch. 1 (iPad): all 1,908 chores, 4,733 animations and 64 skeletons parse with every byte accounted
for (`meta_check ... -e .chore,.anm,.skl`, `metaread.py check ... --ext .chore,.anm,.skl`).

### 2.2 Compressed transform keys (`src/engine/anim/compressed_keys.cpp`, `tools/formats/animkeys.py`)

A CompressedTransformKeys value is two bit streams: the keys, then CompressedTimeKeys. Both are
little-endian bit streams (bit 0 = lowest bit of the first byte; BitBufferReadOffset reads 32-bit
words). Every key is a **delta from the previous key**, quantised per block. `unpack(v, w, b)` =
`v / (2^w - 1) * 2b - b` (0 when w is 0); bounds = `DecompressBounds(v, w, max)` (0x1f71d0): the
all-ones code is `max`, 0 is 0, else `v * max / (2^w - 1)`.

**Keys** (CompressedTransformKeys::Initialize 0x1fda08, ReadBlock 0x1fd870, ComputeValue 0x1fdd88):

| bits | field |
|---|---|
| 0-13 | number of keys n |
| 14-34 | 7 x 3-bit width of the per-block sample sizes: quaternion x y z w, position x y z |
| 35-38 | width of the block bound |
| 39-42 | bound table index into kMaxBounds {0.01 0.05 0.1 0.5 0.7 0.8 1 1.5 2 3 4 5.5 7 8.5 10}; 15 = a raw float |
| 43-45 | width - 1 of a block's key count |
| 46-47 | interpolation mode (2 bits) |
| 48 | blocks carry their own mode |
| 49- | blocks |

Block: 1 bit "second order", the 7 sample sizes, the key count, the bound (only if a sample size
is not 0; else 0), the mode (2 bits, if bit 48). Then for each of its keys the 7 samples
(`unpack(v, size, bound)`). Start: key = Transform::kIdentity (0 0 0 1, 0 0 0), step = kZero;
per key `step = samples` (or `step += samples` when second order), `key += step` component-wise,
then the quaternion is normalised. ComputeValue keeps 4 keys and interpolates (Catmull-Rom by
the 2-bit modes; mode 1 everywhere in Ch. 1 but 6 values with 0).

**Times** (CompressedTimeKeys::Initialize 0x1fd398, Advance 0x1fd3dc, DecompressSample 0x1fd338):
header bits 0-2 width of the sample size, 3-5 width - 1 of the block key count, 6-9 width of the
bound, 10-12 bound index into kMaxBounds {0.1 1/6 1/3 0.5 2/3 1 2} (7 = raw float); blocks from
bit 13: 1 bit "signed", sample size, key count, bound (if the size is not 0). Start time -1/30,
step 1/30; per key: sample = `unpack` (signed: [-b, b]) or `v / mask * b` (unsigned: [0, b]);
`step = sample` (or `step += sample` when signed); `time += step`. A constant 30 fps track is
one block with 0-bit samples.

Ch. 1: all 78,004 CompressedTransformKeys values (3,527,944 keys) decode with every bit of both
buffers used (only the last byte's padding left), times rising from ~0 to the animation's
mLength (within 0.01 s); C++ and Python agree (`meta_check ... -e .anm -keys`).

**Keys on a skeleton** (`src/engine/anim/pose.cpp`; Skeleton::ComputeRestTransforms 0x267a90,
SkeletonInstance::AddAnimatedValue 0x26631c, SklNodeData::Update 0x265f48): an animation value is
named by its bone's Symbol (mJointName). Rotations are the bone's local rotation. Translations of
values with flag 0x200 (every Ch. 1 bone) are **unit directions in the unscaled space**: the
bone's position = `unscale * (key * mBoneLength)`, where mBoneLength = |mLocalPos| (not stored:
computed at load) and `unscale` rotates `mLocalPos / mAnimTranslationScale` (normalised) onto
`mLocalPos` (normalised). The rest pose then gives mLocalPos exactly (sk20_guybrush). Without
0x200 the translation is multiplied by mAnimTranslationScale. Global = local x parent global, the
root under the agent. The value with flag 0x4000000, "relativeNode", is a Transform whose
translation is the walk cycle's velocity (sk20_move_guybrushwalk: 0, 0, 1.6 m/s, matching its
planted heel moving 0.32 m in 0.2 s). Ch. 1 stores constant bones as `Transform` values (read as
SingleValue<Transform>'s T). `pose_check` prints bones over a cycle.

**CompressedVector3Keys2** (Initialize 0x1fee2c, ReadBlock 0x1fefa4, ComputeValue 0x1ff2ec): the
same delta scheme with 3 components, starting at Vector3::Zero, no normalising. Header: 0-13 n;
14 / 17 / 20 widths x y z; 23-26 bound width; 27-30 bound index into kMaxBounds {0.5 0.6 0.7 0.8
0.9 1 1.5 2 2.5 3 4 5 6 8 10} (15 = raw float); 31-33 block count width - 1; 34-35 mode; 36
per-block modes; blocks from bit 37. Ch. 1 uses them for scale tracks (1 1 1 -> ...).

**CompressedPhonemeKeys** (Initialize 0x1fb8f8, ReadBlock 0x1fbb28, ComputeValue 0x1fbc34,
DecompressSample 0x1fb7b0): **absolute** keys, no deltas. Header: 0-13 n; 14 / 17 / 20 / 23 widths
of the sample sizes of fade in, hold, fade out, contribution; 26-28 block count width - 1; 29-31
width of the phoneme index; blocks from bit 32: the four sample sizes, the key count, a **raw
float** bound. Per key: the phoneme index into `smDefaultPhonemes` {AA EE I O U MM FV TH LL NN SH
Default Neutral} (0x5f4724, built at start-up 0x1b2dc), then the four samples, unsigned:
fade in / hold / fade out = `v / mask * bound` (with 0 bits: bound, 0, bound), contribution =
`v / mask` (0 bits: 1). ComputeValue plays the key whose time is current, no blending between keys.

Ch. 1: 27 Vector3 values (285 keys) and 1,629 phoneme values (36,064 keys) decode with every bit
used; every phoneme index is in the table. 51 phoneme tracks step back in time by up to 5 ms at
their start (lossy time coding); 9 single-key `*_face_default.anm` poses sit at time 0.

### 2.3 Meshes and textures (`src/engine/meta/meta_render.cpp`, `tools/formats/metaread_render.py`)

- **D3DMesh** (0x2475bc): its members (bounding box / sphere, `mTriangleSets`, bone palettes,
  `mSkinningData`, `mBoneData`, texture lists, `mDiffuseScale` / `mLightMapScale`, `mFlags` ...),
  then the buffers its `mFlags` (+0x14) names, in this order: bit 0 the **T3IndexBuffer**; bits 2,
  4, 0x10, 0x40, 0x80, 0x100, 0x200, 0x400 separate position / normal / weight / UV / tangent
  streams with their own compression (PositionDecompress 0x240758 ...) - **no Ch. 1 mesh has
  them**; then 0x20, 0x800 (if `mbVertexAlphaSupport`), 8 (if `mbMeshHasSmoothNormalsSupport`),
  0x200000, 0x400000: a T3VertexBuffer each (generic members `mNumVerts`, `mVertSize`, `mType`,
  `mFlags`, `mUsage`, `mComponents` = SArray<T3VertexComponent,12>) and `mNumVerts x mVertSize` raw
  bytes. Ch. 1 mesh flags: 0x240001 (404), 0x640001 (26, skinned), 0x2c0001 (2).
- **T3IndexBuffer** (0x24469c): members (`mFormat` 0x65 = u16, 0x66 = u32, `mNumIndicies`,
  `mFlags`); `mFlags` bit 0 = compressed (Decompress 0x24443c): `u16` first index, `u32` nbytes,
  then a little-endian bit stream of runs - 4 bits width w, 7 bits count c, c x (1 bit sign, w bits
  magnitude) = deltas from the previous index. All Ch. 1 index buffers are compressed.
- **Vertex components**: `mComponents[slot]` = (offset, count, type); slots (AddVertexComponent):
  0 position, 1 UV, 2 normal, 3 weights, 4 bone indices, 5 colour, 7 tangent, 9 lightmap UV; types
  (VTypeToGLenum 0x24bed4): 1 float, 2 byte, 3 ubyte, 4 short, 5 ushort. Ch. 1: positions float3,
  normals signed bytes (/127), UVs shorts (/32767 x `mDiffuseScale`, lightmap UVs x
  `mLightMapScale`) or float2, colour = 1 float (vertex alpha). Skinned meshes: 0x200000 holds only
  the UVs (4 bytes a vertex), 0x400000 position, normal and 2 float weights (the third = 1 - both);
  the bones come from `mSkinningData` runs (`mNumVerts` consecutive vertices, `mBoneCount`, up to 3
  `mBoneIndex` into `mBoneData`, whose `mBoneName` is the skeleton joint's Symbol).
- **D3DMesh::TriangleSet** (0x246750): members (`mStartIndex`, `mNumPrimitives` triangles,
  `mMinVertIndex` / `mMaxVertIndex`, `mhDiffuseMap`, `mhLightMap`, `mLightMapTextureIndex`,
  `mAlphaMode`, `mbDoubleSided`, `mLocalTransform` ...), then a String, a second String when
  `mbHasPixelShader_RemoveMe`, an Octree_Triangles when `mbHasOctree` (none in Ch. 1).
- **mAlphaMode** -> T3RenderStateBlock::SetBlendMode (0x3f221c): 0 opaque, 1 blend (src alpha,
  1 - src alpha), 2 alpha test (> 127) + blend, 3 alpha test only, 4 inverse test (< 128), 5 add
  (1, 1), 6 multiply (dest colour, 0), 7 (0, 1 - src colour), 8 add (src alpha, 1), 9 like 8 with
  another blend op. RenderObject_Mesh::RenderTriangleSetFX (0x224ffc) turns 1-3 into 0 when neither
  vertex alpha nor the texture's `mExactAlphaMode` say there is alpha; culling: none if
  `mbDoubleSided`, else back faces (front ones for a mirrored scale).
- **T3Texture** (0xe8108): members (`mSamplerState` - T3SamplerStateBlock, one u32 in its block;
  `mToolProps` - ToolProps 0x4050f8: a bool, then a PropertySet if true), then: if
  `mbHasTextureData` an int n + n bytes (skipped); if `mTextureDataFormats` & 2 and
  `mTplTexutreDataSize` > 0 that many bytes (skipped); if & 0x400 an int n + **a PVR v2 file**
  (header 52 bytes: size, height, width, mip count - 1, flags (format in the low byte: 0x0c
  PVRTC 2 bpp, 0x0d PVRTC 4 bpp, 0x10 RGBA4444, 0x11 RGBA5551, 0x13 RGB565), data size, bpp, masks,
  `PVR!`, surfaces), then a nested T3Texture for each of & 8, & 0x20, & 0x10. Ch. 1: 1,129 0x400
  textures, 130 0x20 textures (the picture in the nested one).

Ch. 1 (iPad): all 746 meshes and 1,259 textures parse with every byte accounted for
(`meta_check ... -e .d3dmesh,.d3dtx`, `metaread.py check ... --ext .d3dmesh,.d3dtx`).

iPad vs PC chapter 1 (`tools/survey/meta_compare.py`, `out/survey/meta_compare_ch1.txt`):
**117 types identical**, 10 with different versions (D3DMesh, TriangleSet, T3VertexBuffer,
T3IndexBuffer, T3Texture, T3EffectBinary*, ActingPaletteClass/Group), 28 iPad-only (the
`.dlog` / `.landb` dialog and language formats, mesh bone/skinning entries, GL shader data), 2
PC-only (shader data). So scenes, props, chores, animations, skeletons, walk boxes, dialogs
(`.dlg`), input maps are the same format; render data and the dialog/language databases differ.

## 3. Lua scripts (`.lua`, iPad)

Plain Lua 5.1 bytecode (`\x1bLuaQ`, little-endian, int/size_t/Instruction 4 bytes,
**lua_Number = 4-byte float**), with **renumbered opcodes**: the stock 38 in stock order plus 7
unused dummy slots, 45 in all. `tools/formats/luac51.py` (`TT_OPS`) handles it. Details:
`docs/lua-vm.md`. PC scripts are `.lenc` (encrypted; not needed).

## 4. Textures (`.d3dtx`, iPad)

A `T3Texture` meta stream that contains a PowerVR **PVR v2** image (`PVR!` tag at header +44).
Chapter 1: 1,129 PVRTC 2 bpp, 130 PVRTC 4 bpp, 4 RGBA4444. vitaGL takes
`GL_COMPRESSED_RGBA_PVRTC_*_IMG` as is: **no conversion for the Vita**. The PC development build
will need a PVRTC decoder (or the PC's DXT textures for viewers).

## 5. Other types (chapter 1, iPad counts)

`.anm` 4,733, `.chore` 1,908, `.vox` 1,646 (voice), `.d3dtx` 1,259, `.d3dmesh` 746, `.prop` 744,
`.aud` 261 (AudioData + WAVE format block + Ogg Vorbis at offset 56: music / sound), `.lua` 100, `.ptable` 74, `.skl` 64, `.t3fxb` 55 (shaders),
`.scene` 52, `.dlg` 28 (DialogResource), `.wbox` 26, `.style` 21, `.imap` 14, `.font` 4, `.langdb` 3,
`.dlog` 2 (Dlg), `.landb` 2. Audio payloads (FMOD Ex; `.vox` probably Speex - the engine links
speex) are Phase 3.
