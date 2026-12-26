# How the original engine draws a frame

A description, in our own words, of Telltale Tool's draw pipeline as the iPad build of Tales of
Monkey Island has it. Worked out from the build's debug symbols and decompiled functions (kept in
`tmp/` only, never in the repository): `Scene::Render`, `GameRender::RenderPreZPass` /
`RenderScenePass` / `RenderSceneFX_NoAfterEffects`, `T3RenderInstManager::AddRenderInst` /
`SortPass` / `ExecutePass`, `RenderInstSort`, `RenderObject_Mesh::Render` /
`RenderTriangleSetFX` / `_DrawPrimitives` / `PrepareToDraw`, `T3RenderBucket::Execute`
(2026-12-12). Where something is a reading of the code and not yet checked against the running
game, it says so.

## Two phases: collect, then draw

1. **Collect.** For each scene, `Scene::Render` first copies the scene's or the camera's global
   effect settings into the shader globals (ambient, fog, radial and motion blur). Then every
   render object of the scene that is not hidden is asked to *submit*: it does no drawing itself,
   it adds **render instances** to the scene's **instance manager**. An instance is one draw: an
   effect (the shader program variant), its parameters (matrices, textures, lights), a render
   state block, and an index range.
2. **Sort.** The manager keeps one list per **pass**. After all objects have submitted, each
   pass's list is sorted (below).
3. **Draw.** `GameRender` runs the passes in order (a depth pre-pass, then the scene passes,
   then the after-effects). `ExecutePass` walks a pass's sorted list.

## Passes

Instances go into numbered passes; `T3RenderPasses` says which passes a given render runs
(`smAllPasses`, `smColorPasses`, `smAfterEffectPasses`, `smGlowPasses`, `smShadowPasses`).
`RenderTriangleSetFX` decides, per mesh part, which passes it joins, each with the effect variant
the part's triangle set names for that pass:

- **pass 0**: the depth pre-pass (depth only; sorted by its own order, `RenderInstSortPreZ`).
- **passes 1 and 2**: the colour passes of opaque parts; a part joins 2 as well under a further
  condition (reading: the glow / second-effect case - to be confirmed).
- **pass 4**: parts drawn with depth writes off (the instance's state block turns them off) -
  the blended ones. This pass is **not sorted**: its instances stay in submission order.
- **pass 3**: tested early on; not yet worked out.

(The PC draw trace agrees on the broad shape: every mesh drawn as a depth pre-pass with colour
writes off, then a colour pass, then the depth-of-field alpha pass; blended parts last.)

## Sorting

`RenderInstSort` orders a pass's instances by:

1. a **sort layer** (from the instance's parent object),
2. then the **effect** (shader program variant),
3. then the effect's further state (its texture and parameter set),
4. and finally **depth**.

So within a layer, everything that uses the same effect and textures sits side by side.

## Drawing a pass

`ExecutePass` draws the sorted list in **runs of instances that share the same effect**: the
effect is begun once for the run (and once per pass of a multi-pass effect), each instance only
commits its own parameters and issues its draw (`T3RenderInst::CommitParameters`,
`DrawPrimitive`), and the effect is ended when the next instance uses a different one. Instances
without an effect are drawn by their parent object directly with a default render-state block.

## How the port differs (today)

- The port builds one item list per scene and draws it directly: no per-pass lists, no depth
  pre-pass (on the Vita's tile-based GPU one would be wasted work anyway).
- It sorts opaque items by mesh; blended ones in submission order, as the original (checked against the
  PC draw trace, 2026-12-26).
- It has one shader program and sets the full uniform set per item; the original groups draws by
  effect and only changes per-instance parameters inside a run.

## The rendering code as a whole (2026-12-13)

All 1,013 rendering functions of the iPad build (scenes, mesh objects, meshes, cameras, the render
device and state blocks, text, effects and shader parameters, after-effects and render targets,
lights and shadows, textures, render buckets) were decompiled for reference into
`tmp/ios_render/*.c` (not in the repository), with an index `tmp/ios_render/INDEX.tsv` (address,
size, file, name). The largest pieces: effect parameter set-up, text layout, the per-part pass
choice (`RenderObject_Mesh::RenderTriangleSetFX`), the mesh object's submit
(`RenderObject_Mesh::Render`), the device's state-block switch, and the effect interfaces that
fill matrices, lights, textures and skinning into a draw.

What bears on speed:

- **Posing is lazy.** A mesh object poses its character's skeleton only while it submits, and only
  after its bounding box passed the camera's visibility test: characters off screen are never
  posed. The port does the same (culling before posing and skinning).
- **Lights are found per mesh object per frame** (`_FindLights`, once per lighting group of the
  object). The port caches the light set per frame by agent, group, texture and position, so it
  does less here than the original.
- **Skinning matrices are shared within a frame.** The skinning interface keeps a per-frame cache
  keyed by the skeleton instance, the part's bone palette and an offset: every mesh part of a
  character that uses the same bones reuses one set of matrices. The port builds a palette per
  mesh; sharing them per agent and bone set is a candidate saving (skinning 5.2 ms a frame on the
  Vita, run r13).
- **Software skinning** is used only where the device cannot skin on the GPU (the OpenGL ES 1
  iPhones); the iPad's GLES2 path skins in the vertex program.
