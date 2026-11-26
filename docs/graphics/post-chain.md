# Post chain: stopgap sources, passes not drawn and open questions

The zoo runs the post chain from the sun occlusion to the present (the fog composite and the froxel chain, the half
colour, DOF, bloom, the tonemap, SMAA): see `zoo/render/renderer.cpp`, which cites the game functions and
[tools/dump/post_chain.json](../../tools/dump/post_chain.json)'s code keys. The fog's stopgaps are in
[fog.md](fog.md). This page keeps the sources behind the post STOPGAP tags, the passes the zoo does not draw, and open
questions.

Marks: C = confirmed (archive reflection, captured bytes, the code scan, or the game's code); I = inferred.

Captures: `work/oot/runs/blocks_{sage,kokiri}` and `blocks2_{sage,kokiri}` (present 1500, `debug.drawlog=1500`); GPU
times from `work/oot/runs/manifest/pstats.csv` (Kokiri).

## Reading RegisterUBO from a capture

Every agl post program (bloom, DOF, copies) reads its parameters from `RegisterUBO` at c3, in agl's 64 KB
inline-update buffer (`0x623d0000`). The game fills it with `UpdateUniformBuffer` packets in the command stream, so
guest memory holds zeros there. `debug.blockdump` writes such a buffer as type `U`: one record per draw, with every
update so far applied (`renderer/vk_draw.cpp` `blockdump_draw`). The draw log ends each draw line with the blend
constant (`bc r,g,b,a`). `work/handover/tools/` decodes them.

It is one register file, not one block per pass: each pass updates only its own members, and the rest keeps what
earlier passes wrote (C).

## STOPGAP(dof-params): the dof_final constants

`dof_final` (DOF_FAR 2, DOF_NEAR 0, FINAL_FILTER 2) reads these RegisterUBO members. They are equal in both captures,
and none matches a palette field (I: constants or agl defaults). The depth analysis does not move them in these
captures.

| Member | Offset | Both scenes | Meaning |
|---|---|---|---|
| `cParam0` | +0x00 | (0.75, 2^0.75, 5600, 0) | .y = 2^.x, the blur scale; .z is U |
| `cMulParam.x` | +0x40 | 0.0004071641 = 1/2456 | the far ramp: t = 0 at 550.75, t = 1 at 3006.75 view units |
| `cAddParam.x` | +0x50 | −0.2242446 | |
| `cNearFarParam` | +0x60 | (10, 9.99996, −0.9996448, 0) | 1/n, 1/n − 1/f, the triangle's z |
| `cDepthParam` | +0x70 | (−1, 1, 0, 0) | the z clamp |

`dof_mipmap` reads `cDepthParam` +0x70 = (−1, 1, 0, 0) and `cTexParam` +0x80 = (1/3840, 1/2160), half a scene texel.

The writer is `pass_dof_stage` 0x8027f550's register update; it is not traced. To close it, read the
`UpdateUniformBuffer` calls under it and the source of the far ramp (I: the depth analysis's focus, pass 7 below).

## STOPGAP(bloom-near-far): the bloom mask's cNearFarTexSize

The bloom mask's VS reads `cNearFarTexSize` +0x40 = (1 − n/f, 1/(f − n), 1/1920, 1/1080) with n 0.1, f 25000 in both
captures (C). The zoo writes those numbers whatever the camera. The writer is `pass_bloom_stage` 0x8027e6c0's register
update, not traced (I: the camera's planes).

## STOPGAP(post-sampler): the post passes' samplers

The zoo samples every post pass with one linear, clamp-to-edge sampler. What the captures show (C, the drawlog's
sampler ids, `handle >> 20`; NVN enums: min 5 LINEAR_MIPMAP_LINEAR, 1 LINEAR, 0 NEAREST; wrap 7 CLAMP_TO_EDGE):

- Every post sampler is clamp-to-edge.
- The bloom mask, the tonemap's `cHDRImage` / `cBloom` and the present sample trilinear.
- The fog composite samples `cDstBuffer` and `cNLD` nearest, the accumulated volumes with sampler 407 (linear).
- The froxel chain's 882 / 889 use samplers 400, 258 and 417. 258 is LINEAR_MIPMAP_LINEAR / LINEAR; 400 and 417 are
  not used by any draw in the Sage frame, and the ids move between runs, so their state is U.
- SMAA: 264 LINEAR, 267 NEAREST (both clamp).

The sampler descriptors themselves are not decoded. To close it, decode the descriptor of each id at its pass.

## Passes the zoo does not draw

GPU order in Kokiri (µs from the frame start): translucent jobs 5420; stars 6609, sun occlusion 6645, fog 6649, copy
6737; half colour 6792, DOF 7053-7069, fog TYPE 3 7097; bloom 7163-7277; tonemap 7285, SMAA 7335-7400, UI 7428-7457;
present 7481; depth analysis 7528 (async queue).

### Stars (Kokiri only)

- **Program:** agl_technique `star_render` variation 1 (`11663c87…`), options OCCLUDER_TYPE 0, USE_STAR_DATA_SSBO 1.
- **Draw:** non-indexed, 4 vertices a star, instanced from the `StarData` SSBO (0x30d400 B), into the scene colour.
- **State:** blend SRC_ALPHA + ONE, depth test on, depth write off.
- **Texture:** `uOccluderTex` = id 263 White2D, so nothing occludes (C).
- **Block `StarCtx`** (VS+FS c3, 256 B, C):

| Member | Offset | Kokiri | Source |
|---|---|---|---|
| `uViewProj` | +0x00 | 4 rows | equal to the camera block +0x30..+0x6f (C, numerically) |
| `uInvProjViewNoTrans` | +0x40 | 3 rows | I: the inverse without translation |
| `uStarParam` | +0x70 | (0.01, 2, 4.48504, 1) | U |
| `uRandomParam` | +0x80 | (1, 0.2, 0.15, 0.2) | U |
| `uGroundParam` | +0x90 | (0, 1e10, 0, 1e8) | U |
| `uRenderSize` | +0xa0 | (1/1920, 1/1080, 0, 0) | the screen size (C) |
| `uRotateQuat` | +0xb0 | (0, 0.422618, 0, 0.906308) | a 50° turn about y; I: the time of day |
| `uTwinkleParam` | +0xc0 | (0.2, 0.6, 0.1, 5.15854) | .w I: time |

The block's and the SSBO's writers are not found.

### Sky occlusion copy and occlusion queries

- **Copy:** agl_common `texture` variation 0 (`3a537638…`), 6 indices, scene colour → 480×270 vk122, sampled linear.
  RegisterUBO `cTexSize` +0x00 = (480, 270, 1/480, 1/270); `uProjViewWorld` +0x20 = rows (2,0,0,0), (0,2,0,0),
  (0,0,0,−1), (0,0,0,1).
- **Queries:** agl_technique `occlusion_query` variation 2 (`950563ab…`), a 192-index cylinder each, colour writes off
  (Sage 96, Kokiri 43). c3 `View` (`cViewProj`), c4 `Cylinder` (`cCylinderCenterHeight` +0, `cCylinderRadius` +0x10).
- The results go to the CPU and are used the next frame (I). No colour comes out.

The frame start has a separate 256×144 occlusion-test depth (`d31709d4…`, then `950563ab…` ×43).

### Depth analysis (async compute)

- **Programs:** agl_common `depth_buffer_ex_analyze_depth` variation 1 (TYPE 0, SRC_DEPTH_IS_RAW 1, 9×5 groups) and 3
  (TYPE 1, 1×1).
- **Reads:** the scene depth and the linear depth. **Writes:** `AglDepthBufferExWork` (`0x124c50000`), read by the next
  frame: the sun occlusion binds it as s1 (C); the DOF focus is I.
- **c3 `AglDepthBufferExView`** (960 B; equal in both captures, C):

| Member | Offset | Value |
|---|---|---|
| `mNear` / `mFar` | +0x00 / +0x04 | 0.1 / 25000 |
| `mAspect` | +0x08 | 16/9 |
| `mRange` / `mRangeInv` | +0x18 / +0x28 | 24999.9 / 4e-6 |
| `mTanFovyHalf` / `mFovy` | +0x34 / +0x38 | 0.46631 / 0.8727 (50°) |
| `mNearMulFar` | +0x220 | 2500 |
| `mAnalyzeDivideNum` / `Inv` | +0x320 / +0x328 | (9, 5) / (1/9, 1/5) |
| `mGeneration` | +0x338 | a frame counter (Sage 1190, Kokiri 1034) |
| `mAnalyzeFetchDepthNum` | +0x344 | 1 |
| `mAnalyzeDepthFetchCoord[0]` | +0x350 | (0.5, 0.5): I, the autofocus point |

The rest is the view frustum record: matrices at +0x40 / +0x70 / +0xa0 / +0xe0, planes at +0x120 / +0x1a0.

+0x300 `mOcclusionDivideNum` = u32 (32, 18), followed by (1/32, 1/18), as captured. The zoo writes those words
(`zoo/render/renderer.cpp`, the AglDepthBufferExView it builds). I: ceil(1920/60), ceil(1080/60). The writer is U: find it through the
program block's member index and the ubo member store.

### Others

- **Particles** into the half colour and the scene colour (vfx draw methods other than 3 / 5): [vfx.md](vfx.md).
- **fog TYPE 3**, the ReducePrePass composite: [fog.md](fog.md) "The ReducePrePass and fog TYPE 3".
- **The shading-rate image** before the sun occlusion (Sage `b565bc4f…`, AglShader `shading_rate_image` 4, 120×68
  R8_UINT; Kokiri `d930e2ba…`): a VRS input, not colour.
- **The UI:** Layout2Shader MergeShader (`68fd29ea…`, `3e4e0083…`, list lr 0x8006d258) into #649.

## Open questions

- The bloom mask's second colour target: pstats shows 2, the FS writes only target 0.
- `cParam0.z` (5600) of `dof_final`.
- The writers of `StarCtx`, `StarData` and the sun occlusion's c3 (`cReducedBufferUV`, I).
- Whether the fog composite (`fog_pre_pass` TYPE 2) writes in place: its target image is not logged (I: it samples
  `cDstBuffer` nearest and does not blend).
- The SMAA area texture's header word `0x0302`, not traced to `nvnTextureBuilderSetPackagedTextureLayout`.
- The fog noise: which 64³ generator of `texdata_noise_generators` 0x809eb4a0 is the fog's `#582` (I: gen 2 by creation
  order; the zoo uses gen 2). Generators: 0 caustics `texdata_noise_caustics_ctor` 0x80cfee50 (512×512×64, the
  caustics volume `#579`), 1 cellular `texdata_noise_cellular_ctor` 0x80cff070 (64³), 2 gradient fBm
  `texdata_noise_gradient_ctor` 0x80cfe290 (64³). To settle it, texdump the 882 dispatch's c0+0x88 image (the texdump
  covers only scene-colour draws today).
