# Post chain: what is not in libs

The post passes are code: [gsys: post effects](../../libs/docs/gsys-post.md) (`gsys_PostStage.h`, `gsys_DofFinal.cpp`,
`gsys_Bloom.cpp`, `gsys_Smaa.h`, `gsys_Stars.h`, `gsys_ShadingRateImage.h`, `gsys_SceneDispatch.h` for the sun occlusion
and fog TYPE 3). The passes' code keys are in [tools/dump/post_chain.json](../../tools/dump/post_chain.json). This page
keeps how to read the post programs' registers from a capture, the depth analysis, and open questions.

Marks: C = confirmed (archive reflection, captured bytes, the code scan, or the game's code); I = inferred.

GPU order in Kokiri (µs from the frame start): translucent jobs 5420; stars 6609, sun occlusion 6645, fog 6649, copy
6737; half colour 6792, DOF 7053-7069, fog TYPE 3 7097; bloom 7163-7277; tonemap 7285, SMAA 7335-7400, UI 7428-7457;
present 7481; depth analysis 7528 (async queue).

## Reading RegisterUBO from a capture

Every agl post program (bloom, DOF, copies) reads its parameters from `RegisterUBO` at c3, in agl's 64 KB
inline-update buffer (`0x623d0000`). The game fills it with `UpdateUniformBuffer` packets in the command stream, so
guest memory holds zeros there. `debug.blockdump` writes such a buffer as type `U`: one record per draw, with every
update so far applied (`libs/src/vk/vk_draw.cpp` `blockdump_draw`). The draw log ends each draw line with the blend
constant (`bc r,g,b,a`). Each line of `blockdump.tsv` names a binding (list kind, pass, program, stage, type, slot,
address, size) and where its bytes are in `blockdump.bin` (offset, length); a `U` record's bytes are RegisterUBO as
that draw read it.

It is one register file, not one block per pass: each pass updates only its own members, and the rest keeps what
earlier passes wrote (C).

## Depth analysis (async compute)

- **Programs:** agl_common `depth_buffer_ex_analyze_depth` variation 1 (TYPE 0, SRC_DEPTH_IS_RAW 1, 9×5 groups) and 3
  (TYPE 1, 1×1).
- **Reads:** the scene depth and the linear depth. **Writes:** `AglDepthBufferExWork`, read by the next frame: the sun
  occlusion binds it as s1 (C); the DOF focus is I.
- **c3 `AglDepthBufferExView`** (960 B). It starts with the camera
  ([agl_OcclusionDepth.h](../../libs/include/agl/agl_OcclusionDepth.h)). After it: `mAnalyzeDivideNum` +0x320 (9, 5) and its
  inverse +0x328, `mGeneration` +0x338 a frame counter, `mAnalyzeFetchDepthNum` +0x344 1,
  `mAnalyzeDepthFetchCoord[0]` +0x350 (0.5, 0.5) (I: the autofocus point).

+0x300 `mOcclusionDivideNum` = u32 (32, 18), followed by (1/32, 1/18), as captured. I: ceil(1920/60), ceil(1080/60). The
writer is U: find it through the program block's member index and the ubo member store.

## Open questions

- `cParam0.z` (5600) of `dof_final`; the source of its far ramp (`cMulParam` / `cAddParam`: t = 0 at 550.75, t = 1 at
  3006.75 view units in both captures; I: the depth analysis's focus).
- The writers of `StarCtx`'s `uStarParam`, `uRandomParam`, `uGroundParam` (Kokiri (0.01, 2, 4.48504, 1),
  (1, 0.2, 0.15, 0.2), (0, 1e10, 0, 1e8)) and of `StarData`.
- Whether the fog composite (`fog_pre_pass` TYPE 2) writes in place: its target image is not logged (I: it samples
  `cDstBuffer` nearest and does not blend).
- The SMAA area texture's header word `0x0302`, not traced to `nvnTextureBuilderSetPackagedTextureLayout`.
- The fog noise: which 64³ generator of `texdata_noise_generators` 0x809eb4a0 is the fog's `#582` (I: gen 2 by creation
  order). Generators: 0 caustics `texdata_noise_caustics_ctor` 0x80cfee50 (512×512×64, the caustics volume `#579`), 1
  cellular `texdata_noise_cellular_ctor` 0x80cff070 (64³), 2 gradient fBm `texdata_noise_gradient_ctor` 0x80cfe290 (64³).
  To settle it, texdump the 882 dispatch's c0+0x88 image.
