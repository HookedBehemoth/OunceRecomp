# The post chain: from the finished scene colour to the present

This page lists every pass between the end of the scene's translucent jobs and the present, for the two captures
(Sage Room and Kokiri at night, present 1500). It is written so the zoo can reproduce the chain. The machine-readable
form is [tools/dump/post_chain.json](../../tools/dump/post_chain.json).

Marks are as in [blocks-camera.md](blocks-camera.md): **C** means confirmed (archive reflection, captured bytes, the
code scan, or the game's code), **I** means inferred.

## Sources

- **Draw logs:** `work/oot/runs/blocks_{sage,kokiri}/log.txt` (`debug.drawlog=1500`). The main pass list is `kind 3 lr
  0x8007b0c8`, and its draws are logged in recording order. That order matches the GPU order of the Kokiri manifest run.
- **GPU timestamps:** `work/oot/runs/manifest/pstats.csv` (Kokiri, sorted by `t_begin_ns`) **C**.
- **Block bytes:** `blockdump.{tsv,bin}`.
- **Archive reflection:** the programs, variations and member offsets come from `tools/dump/sharcb.py`, and the code
  scan from `work/graphics/manifest/manifest.json` (`read_end` per slot). `sharcb.py` gives the third word of a
  reflection entry as the byte offset of a member and as the location of a block or sampler.
- **Conventions:**
  - Block location L is constant buffer c(3+L). Sampler location L is texture word c2+0x20+8L.
  - Formats are VkFormat numbers: 122 B10G11R11_UFLOAT, 97 RGBA16F, 37 RGBA8, 43 RGBA8_SRGB, 81 RG16_UINT, 16 RG8,
    100 R32F, 126 D32.
  - Sampler filters and wraps are NVN enums: min 5 is LINEAR_MIPMAP_LINEAR, 1 is LINEAR, 0 is NEAREST; wrap 7 is
    CLAMP_TO_EDGE. Every post sampler is clamp-to-edge.
  - Blend factors are Vk numbers: 1 ONE, 6 SRC_ALPHA, 7 ONE_MINUS_SRC_ALPHA, 10 CONSTANT_COLOR.

### RegisterUBO: captured from the command stream

Every agl post program (bloom, DOF, copies) reads its parameters from a block named `RegisterUBO` at c3. That block
lives in agl's 64 KB inline-update buffer (`0x623d0000`). The game fills it with `UpdateUniformBuffer` packets in the
command stream, so guest memory holds zeros there; the first captures (blocks_sage, blocks_kokiri) show only zeros.

`debug.blockdump` now writes such a buffer as type **`U`**: one record per draw, holding the bytes the program reads of
the list's shadow copy with every update so far applied (renderer/vk_draw.cpp, `blockdump_draw`). The draw log ends
each draw line with the blend constant (`bc r,g,b,a`). The new captures are `work/oot/runs/blocks2_sage` and
`blocks2_kokiri` (present 1500, same overlays). `work/handover/tools/` decodes them.

**One register file, not one block per pass.** Every draw binds the same buffer at offset 0, and each pass updates only
its own members. The rest keeps what earlier passes wrote: the Gaussian passes still carry the bloom mask's
`cLuminanceWeight` at +0x00 and the DOF's `cNearFarParam` at +0x60. Only the members a stage reads matter. Those are the
offsets below, taken from the reflection and checked against the IR.

The stage code below comes from the translator's IR (`work/irexec/irexec <seed> --key K --ir` on a seed made of the
sharcb stages) **C**.

## Frame order (GPU), with the scene colour image

The scene colour is image #2067 in the Sage Room (`0x10026ec0000`, texture ids 2393 and 13070 are two views of it) and
#4412 in Kokiri. It is 1920x1080 vk122. Everything below reads it or writes back into it until the tonemap.

| # | Pass | Program (VS/FS or CS) | Archive · program · variation | Target | Sage | Kokiri |
|---|---|---|---|---|---|---|
| 1 | stars | `11663c87…` (`a499530a…`/`8d11b498…`) | agl_technique · star_render · 1 | scene colour, blend SRC_ALPHA + ONE, depth test on | - | yes |
| 2 | sun occlusion | CS `600f56f6…` 1x1x1 | AglShader · effect_sun_occlusion_cs · 0 | storage 0x120671fc0 | yes | yes |
| 3 | volume fog composite | `1c3387c4…` (`a91f8e8c…`/`2407c9a1…`) | AglShader · fog_pre_pass · 2 (TYPE 2) | scene colour, in place (I), no blend | yes | yes |
| 4a | sky occlusion copy | `3a537638…` (`f2f1fee7…`/`8a0f095a…`) | agl_common · texture (= reduce_2 = image_filter_blur, same pair) · 0 | 480x270 vk122 | yes | yes |
| 4b | occlusion queries | `950563ab…` (`3e6311f0…`/`b020efb8…`) | agl_technique · occlusion_query · 2 | 480x270, colour writes off | 96 | 43 |
| 5 | half-res colour | `ba5be890…` (`4bb0450e…`/`0f3bb2e4…`) | common (gsys) · render_buffer_color · 3 | 960x540 vk122 (#2092) | 1 | 2 |
| 6 | half-res particles | `b26602e2…`, `88d8dec2…` (Kokiri also `eb5d8904…`, `3bc546b9…`) | (Vfx) | 960x540 | yes | yes |
| 7 | depth analysis (async, after the frame in GPU time) | CS `0ba2f076…` 9x5x1, `53fcaee4…` 1x1x1 | agl_common · depth_buffer_ex_analyze_depth · 1, 3 | storage 0x124c50000 | yes | yes |
| 8 | DOF CoC / mip | `0f72307d…` (`fd4febf7…`/`f587b7b6…`) | agl_technique_pfx · dof_mipmap · 1 | 960x540 vk122, writes RGB | yes | yes |
| 9 | DOF final | `fde3faeb…` (`036a3d0d…`/`7ec46e12…`) | agl_technique_pfx · dof_final · 208 | scene colour, RGB, blend SRC_ALPHA / 1-SRC_ALPHA, depth test on | yes | yes |
| 10 | fog TYPE 3 | `1371acdc…` (`a91f8e8c…`/`0996f709…`) | AglShader · fog_pre_pass · 3 | scene colour, blend ONE + dst·SRC_ALPHA | - | yes |
| 11 | full-res particles | `3c7a05d5…`, `cdf1f603…`, `93dc0d46…` (Kokiri +4) | (Vfx) | scene colour | yes | yes |
| 12 | bloom mask | `3d60e929…` (`04667446…`/`8b9e43ed…`) | agl_technique_pfx · bloom_mask · 3 | 480x270 vk122 (#2156), 2 targets | yes | yes |
| 13 | bloom blur x4 levels | reduce `0ec6887a…`, gauss-x `90fcf91a…`, gauss-y `3fd7fda7…` | agl_technique_pfx · bloom_compose · 2; bloom_gaussian · 0 / 1 | 240x135 → 30x16 | 12 draws | 12 |
| 14 | bloom upsample x3 | `327d63b5…` (`13f29497…`/`1a856d5d…`) | agl_technique_pfx · bloom_compose · 0 | 60x33, 120x67, 240x135, blend ONE + dst·CONSTANT | 3 | 3 |
| 15 | **tonemap** | `e3e07e0e…` (`7429ff0f…`/`73320e72…`) | AglShader · hdr_compose · 1920 | 1920x1080 vk122 (#2107) | yes | yes |
| 16 | SMAA x3 | CS `26fe0c70…`, `685adb41…` (indirect), `e7a39928…` | agl_ndsr_vr.pck items 0-2 (no BAHS) | #649 1920x1080 vk122 | yes | yes |
| 17 | UI | MergeShader `68fd29ea…`, `3e4e0083…` (list lr 0x8006d258) | Layout2Shader | #649 | yes | yes |
| 18 | **present** | `3a537638…` (list kind 4, lr 0x802eb3fc) | agl_common · texture · 0 | window 1920x1080 vk43 (sRGB) | yes | yes |

Notes on the order:

- Kokiri's GPU times (µs from frame start):
  - translucent jobs 5420;
  - stars 6609, sun occlusion 6645, fog 6649, copy 6737;
  - half-res colour 6792, DOF 7053-7069, fog TYPE 3 7097;
  - bloom 7163-7277;
  - tonemap 7285, SMAA 7335-7400, UI 7428-7457;
  - present 7481;
  - depth analysis 7528 (async queue).
- In the Sage Room, the shading-rate image (`b565bc4f…`, AglShader · shading_rate_image · 4, 120x68 R8_UINT) is drawn
  just before pass 2. Kokiri draws `d930e2ba…` in that place. It is a VRS input, not colour.
- **Not in this part of the frame:** these passes run at the start of the GPU frame (pstats t 0-1200 µs). In the
  recording they come after the SMAA.
  - the 256x144 occlusion-test depth: `d31709d4…`, then `950563ab…` x43;
  - `sky_bake_inscatter` (`37178ba0…`, 256x256 x2);
  - **`sky_analyze`** (`499dbfd0…`) and `cube_map_probe_analyze` (`ab7699ee…`): the exposure light measurement. They
    write the exposure record 0x120671f00 that `exposure_light_readback` reads ([blocks-sky-exposure.md](blocks-sky-exposure.md));
  - the env cube: `sky_postfx_sky`, `9664d94c…`, `bake_light_resource`, then the **cube refilter** (agl_common
    `texture_cube_map`, `1edafd48…`, 16 draws 128 → 1).

  None of these reads the scene colour.

## The passes

Draw geometry, unless stated otherwise: a fullscreen triangle with 3 indices. The VB is 3 x 16 B: `a0` RGB32F position
at +0, `a1` (format 0x11) texcoord at +12. The viewport is y-flipped (`vp 0,H Wx-H`), and culling is mode 2 **C** (log).
The bytes of the VB are not dumped; the zoo can use its own triangle or quad, because these VS stages only pass
position and texcoord through (I).

### 1. Stars (Kokiri only)

- **Program:** star_render, options OCCLUDER_TYPE 0, USE_STAR_DATA_SSBO 1.
- **Draw:** non-indexed, 4 vertices a star, instanced from the `StarData` SSBO (0x30d400 B).
- **State:** blend SRC_ALPHA + ONE (additive), depth test on, depth write off.
- **Texture:** `uOccluderTex` gets id 263 = White2D (agl primitive 7; id 256+i, texture-fallback.md), so nothing occludes **C**.
- **Block `StarCtx`** (VS+FS c3, `0x62997f00`, 256 B, captured **C**):

| Member | Offset | Kokiri | Source |
|---|---|---|---|
| `uViewProj` | +0x00 | 4 rows | equal to camera block c3 +0x30..+0x6f **C** (numerically) |
| `uInvProjViewNoTrans` | +0x40 | 3 rows | I: the inverse without translation |
| `uStarParam` | +0x70 | (0.01, 2, 4.48504, 1) | ? |
| `uRandomParam` | +0x80 | (1, 0.2, 0.15, 0.2) | ? |
| `uGroundParam` | +0x90 | (0, 1e10, 0, 1e8) | ? |
| `uRenderSize` | +0xa0 | (1/1920, 1/1080, 0, 0) | screen size **C** |
| `uRotateQuat` | +0xb0 | (0, 0.422618, 0, 0.906308) | a 50° turn about y; I: the time of day |
| `uTwinkleParam` | +0xc0 | (0.2, 0.6, 0.1, 5.15854) | .w I: time |

The writer is not found. The zoo can skip this pass for the Sage Room.

### 2. Sun occlusion (compute)

- **Program:** effect_sun_occlusion_cs, 1x1x1.
- **Reads:**
  - c3, 8 B (code scan **C**) at `0x124c96d00`: Sage (0.5, -5.581), Kokiri (-0.467, -1.766). I: the sun's
    reduced-buffer UV (`cReducedBufferUV`). It lies outside 0..1 in both captures, so the sun is off screen;
  - the 960x540 RGBA16F half-res buffer.
- **Writes:** the 16 B at `0x120671fc0` (exposure object +0xc0). Before the dispatch it holds 1000 in both captures.
- **Use:** it feeds the lens flare (I). The zoo can skip it.

### 3. Volume fog composite, fog_pre_pass TYPE 2

- **Target:** the scene colour. The pass samples `cDstBuffer` (the scene, nearest) and writes without blending, so it
  writes in place **I**.
- **Samplers (C, reflection against the log):**

| Location | Sampler | Bound texture | Filter |
|---|---|---|---|
| 0 | `cVolumeFogAdd` | 128x72x96 B10G11R11 | linear |
| 1 | `cVolumeFogMul` | 128x72x96 | linear |
| 2 | `cVolumeShadow` | 128x72x96 R16F | linear |
| 3 | `cWaterDepth` | 1920x1080 D32 (Sage id 2700) | |
| 4 | `cWaterVolumeMask` | Sage: a 4x4 dummy; Kokiri: 480x270, vk109 | |
| 5 | `cSkyInScatter` | 256x256 RGBA16F | |
| 6 | `cNLD` | R32F linear depth | nearest |
| 7 | `cHalfNLD` | 960x540 R32F | |
| 8 | `cFogPrePass` | 960x540 RGBA16F | |
| 9 | `cFogPrePassBeforeWater` | 960x540 RGBA16F | |
| 10 | `cDstBuffer` | the scene colour | nearest |

- **Blocks:**
  - c3 `Context` = the camera block at `0x124ca3500`, a copy 0x10000 after the main `0x124c93500`. It is read to
    3060 B. See [blocks-camera.md](blocks-camera.md); its `mNear`, `mRange`, `mTanFovyHalf` and `mViewZReconstruct*`
    sit at +0x9d0 to +0xbf0.
  - c4 `Env` = the environment block `0x124c84300`, read to 1680 B. Its fog members: `cEnvExt` +0x210,
    `cWaterFogOffset` +0x22c, `cSkySunDir` +0x5e0, `cVolumeFogParams` +0x5f0, `cResolutionScale` +0x600, `cNsEnvExt`
    +0x610, `cSkyScatterFogDistance` +0x640, `cSkyNormalFogDistance` +0x650, `cSkyScatterFogCoeff` +0x660,
    `cSkyNormalFogParam` +0x670, `cSkyNormalFogColor` +0x680. See [blocks-environment.md](blocks-environment.md).
- **For the zoo:** the froxel volumes come from the async compute list (engine-frame #244), which the zoo does not run.
  Skipping the pass gives an unfogged scene **I**.
- **The Sage Room is fogged (correction, 2026-11-25).** The blue-grey haze on the rock band (game − zoo in img2067 ≈
  1.1·zoo + (0.011, 0.021, 0.033); darkest pixels (0.008, 0.016, 0.026) at any height, and the same floor on every
  upper-frame surface; it moves over time in the shots) is this pass's in-scatter, not a Model-FS term (see
  "Why not the rock FS" below). Evidence: the running sum along z of the dumped `#606` sampled at each pixel's froxel
  matches the residual's pattern (30x30-block correlation 0.92 in blue over the band) and its colour ratio (1 : 2.1 :
  3.4 vs the floor's 1 : 1.9 : 3.1). The earlier "volume term only 2-3 %" (volfog.py) read `#606` as already
  integrated, but the dumped `#606` is **not** the integrator's output: 25 % of its z steps decrease, which the
  integrator below cannot produce (the texdump copied it when the k2 water draw bound it, not after compute 889).
  Treat the texdump's `#606/#608/#610` as unreliable; the zoo needs the compute chain:

| Order | Program (dispatch) | Grid | Reads | Writes |
|---|---|---|---|---|
| 879 | `ee7764a6b1ef459c` | 8x9x12 | sun cascades `#2078`, static shadow, water dummy `#605` | `#612`, `#613` 64x36x96 B10G11R11, `#614` 64x36x48 (fmt 0xd) |
| 881 | `735456b1f220de07` | 8x5x6 | `#614` | `#615` 64x36x48 (a filter of `#614`) |
| 882 | `27ee9883e2a20323` | 16x9x12 (128x72x96) | cascades, the 64³ R8 noise `#582` (id 849: the animation), `#605`, last frame's `#606`/`#608`/`#610` (temporal history), `#612`, `#615`, caustics volume `#579` | `#607` scatter, `#609` extinction (B10G11R11), `#611` R16F |
| 889 | `1e2fcee33a0c7209` | 16x9x1 (one thread per 128x72 column, loop over 96 slices) | `#607`, `#609`, `#611` | `#606` = running Σ Δk·scatter_k·2^-(τ before k), `#608` = running τ (Σ Δk·ext_k), `#610` running R16F; Δk from c3 +0x180..+0x18c (log slice spacing), grid fractions c3 +0x200..+0x208 |

  Code keys are the program ids (seed `work/shadercensus/m0/oot.seed`, e.g. `irexec --key 1e2fcee33a0c7209 --ir`).
  A capture that copies `#606`/`#608` just before draw 1063 would settle the magnitudes.
- **Why not the rock FS (C, `d6c27ce7433e3f36` run on the capture's blocks and storage with
  `work/handover/tools/irpy.py`):** with the rocks' c4 +0x84/+0x88 = 0x02000000 (bits 31-30 not 10b → user2 record 0,
  all handles 0, in the game too) the probe-SH weights that multiply `gsys_user1` +0x30..+0x6c default to 0, so the SH
  ambient is 0; the specular cube is × min(SH luminance / user1 +0x8c, 1) (0x440 = 1) = 0 too; the diffuse cube is ×
  (1 − 0x440) = 0; the caustics volume (slot `gsys_gbuffer_material_id`) runs only inside water (the water-data dummy
  `#605` = (50000, 50000, 0, 0) keeps it off); with albedo 0 the output is ≤ 0.002 (direct specular). Every remaining
  term is albedo-weighted. So unbaked props get no ambient in this FS at all.

### 4. Sky occlusion copy and occlusion queries

- **Copy:**
  - 6 indices (a quad), scene colour → 480x270, sampled linear;
  - c3 `RegisterUBO`: `cTexSize` +0x00 = (480, 270, 1/480, 1/270); `uProjViewWorld` +0x20, captured as the rows
    (2,0,0,0), (0,2,0,0), (0,0,0,−1), (0,0,0,1). That doubles the ±0.5 quad and puts z at −1.
- **Queries:**
  - each query draws a cylinder (192 indices) with colour writes off;
  - c3 `View` (`cViewProj`, `0x124c21600`), c4 `Cylinder` (`cCylinderCenterHeight` +0, `cCylinderRadius` +0x10; a
    new 16 B record a query, `0x1258…`).
- **For the zoo:** the results go to the CPU and are used the next frame (frame-to-frame state, I). No colour comes
  out, so skip both.

### 5-6. Half-res colour and half-res particles

`render_buffer_color` DRAW_COLOR 3 samples the scene linear into 960x540. It reads no block. Kokiri draws it twice
(the second time after its particles). The half-res particles are Vfx draws into a 960x540 target. Skip them for
models-only frames.

### 7. Depth analysis (async compute)

- **Programs:** `depth_buffer_ex_analyze_depth`:
  - variation 1 (TYPE 0, SRC_DEPTH_IS_RAW 1), dispatched 9x5;
  - variation 3 (TYPE 1), dispatched 1x1.
- **Reads:** the scene depth (D32) and the linear depth (R32F).
- **Writes:** `AglDepthBufferExWork` at `0x124c50000`. The next frame's passes read that buffer: `600f56f6` binds it
  as s1, and the DOF focus is I.
- **c3 `AglDepthBufferExView`** (`0x124c20400`, 960 B; read to 816 and 840 B), the same in both captures **C**:

| Member | Offset | Value |
|---|---|---|
| `mNear` | +0x00 | 0.1 |
| `mFar` | +0x04 | 25000 |
| `mAspect` | +0x08 | 16/9 |
| `mRange` | +0x18 | 24999.9 |
| `mRangeInv` | +0x28 | 4e-6 |
| `mTanFovyHalf` | +0x34 | 0.46631 |
| `mFovy` | +0x38 | 0.8727 (50°) |
| `mNearMulFar` | +0x220 | 2500 |
| `mAnalyzeDivideNum` | +0x320 | (9, 5), which matches the 9x5 grid **C** |
| `mAnalyzeDivideNumInv` | +0x328 | (1/9, 1/5) |
| `mAnalyzeFetchDepthNum` | +0x344 | 1 |
| `mAnalyzeDepthFetchCoord[0]` | +0x350 | (0.5, 0.5): the screen centre, I the autofocus point |
| `mGeneration` | +0x338 | Sage 1190, Kokiri 1034 (a frame counter) |

The rest is the view frustum record: matrices at +0x40/+0x70/+0xa0/+0xe0, planes at +0x120/+0x1a0.

### 8-9. Depth of field

**dof_mipmap MIPMAP_DRAWTYPE 1** (VS `fd4febf7`, FS `f587b7b6`), C:

- a 4-tap box downsample at ±`cTexParam.xy`, scene → 960x540, RGB only (out.a = 0);
- the VS writes z = `cDepthParam.x`.

| Member | Offset | Both scenes |
|---|---|---|
| `cDepthParam` | +0x70 | (−1, 1, 0, 0) |
| `cTexParam` | +0x80 | (1/3840, 1/2160): half a scene texel |

**dof_final** (DOF_FAR 2, DOF_NEAR 0, FINAL_FILTER 2, VIGNETTING 0, VIEW_DEPTH 0; VS `036a3d0d`, FS `7ec46e12`):

- **State:** draws into the scene colour (RGB) with SRC_ALPHA / ONE_MINUS_SRC_ALPHA and depth test on.
- **Samplers:** `cTexDepth` (the scene depth) and `cTexMipMap` (the 960x540 colour of pass 8).

What the code shows **C**:

```
VS: z = clamp(cNearFarParam.z, cDepthParam.x, cDepthParam.y)   // -0.99964 (-w..w): window depth 0.000178, just past the
                                                              // near plane (view 0.100018), so the LEQUAL test passes
                                                              // every pixel drawn and the clear (zoo.md slice 13)
FS: viewZ = 1 / (cNearFarParam.x - depth * cNearFarParam.y)  // (10, 9.99996) = (1/n, 1/n - 1/f): view distance
    t     = sat(viewZ * cMulParam.x + cAddParam.x)
    lod   = log2(t * (cParam0.y - 1) + 1) - 1                // then a bicubic (B-spline) fetch of cTexMipMap at that level
```

| Member | Offset | Both scenes | Meaning |
|---|---|---|---|
| `cParam0` | +0x00 | (0.75, 1.681793 = 2^0.75, 5600, 0) | .y = 2^.x the blur scale; .z ? |
| `cMulParam.x` | +0x40 | 0.0004071641 = 1/2456 | the far ramp: t = 0 at 550.75, t = 1 at 3006.75 view units |
| `cAddParam.x` | +0x50 | −0.2242446 | |
| `cNearFarParam` | +0x60 | (10, 9.99996, −0.9996448, 0) | 1/n, 1/n − 1/f, the triangle's z |
| `cDepthParam` | +0x70 | (−1, 1, 0, 0) | z clamp |

- **Sources:** the values are equal in both scenes and none matches a palette field: constants or agl defaults **I**.
  The depth analysis (pass 7) does not move them in these captures.
- **Effect:** the blur starts at 551 units from the camera. The Sage Room's geometry is closer than that (I), so the
  pass changes nothing there. A still frame without DOF differs only in the far field.

### 10. fog_pre_pass TYPE 3 (Kokiri only)

- **Blend:** ONE + dst·SRC_ALPHA, so out = in-scatter + scene × transmittance **I**.
- **Samplers:** `cNLD`, `cHalfNLD`, `cFogPrePass` (locations 0-2).
- **Block:** c3 `Context` (`0x124ca3500`).

### 11. Full-res particles

Vfx draws into the scene colour. Skip them.

### 12-14. Bloom

agl's `pfx` bloom, driven by `pass_bloom_detect` (f_8026a9e0, the "detect0/1" targets) and `pass_bloom_blur`
(f_80267200) **C** (labels).

| Step | Program | Source → target (Sage images) | State |
|---|---|---|---|
| mask | bloom_mask var 3 (LUMINANCE_CLAMP 1, MULTI_SAMPLE_REDUCE 1; variations 35, 259 and 291 share the pair) | scene (trilinear) → 480x270 #2156; pstats shows 2 colour targets, but the FS writes target 0 only | no blend |
| reduce | bloom_compose var 2 (BLM_STEP 3) | L(n-1) → L(n): #2156 → #2157 240x135, → #2158 120x67, → #2159 60x33, → #2160 30x16 | RGB only |
| gauss x | bloom_gaussian var 0 | L(n) → ping(n): #2166 / 2167 / 2168 / 2169 | |
| gauss y | bloom_gaussian var 1 | ping(n) → L(n) | |
| upsample | bloom_compose var 0 (BLM_STEP 2, BLM_POWER 0) | #2160 → into #2159, #2159 → #2158, #2158 → #2157 | blend src ONE + dst CONSTANT_COLOR, RGB only; the blend constant is **(1, 1, 1, 1)** in both captures, so the blend adds |

- **Order:** reduce, gauss x and gauss y run per level, levels 1-4. Then the three upsamples run from small to large.
- **The tonemap's `cBloom`** is level 1, #2157 (240x135) **C** (texture id 8613 in both passes).

**Mask (FS `8b9e43ed`), C.** The VS sets four taps at ±half a source texel (`cNearFarTexSize.zw` = 1/1920, 1/1080).
The FS then computes:

```
C = min(avg4(scene.rgb), cThresholdParam.w)          // the 2x2 box of the 4 taps
A = avg4(scene.a)                                    // B10G11R11 has no alpha: A = 1
L = dot(C, cLuminanceWeight.xyz)
f = sat(L + A * cLuminanceWeight.w) * sat(cThresholdParam.x / L) * cThresholdParam.z
out.rgb = C * f,  out.a = A * f
```

| Member | Offset | Sage | Kokiri | Source |
|---|---|---|---|---|
| `cLuminanceWeight.xyz` | +0x00 | (0.2989117, 0.5866104, 0.1144779) | same | constant (Rec. 601 luma) |
| `cLuminanceWeight.w` | +0x0c | 0.4 | 0.5 | −palette `BloomThreshold` (SageRoom −0.4, KokiriForest_Night −0.5) **C** (both) |
| `cThresholdParam.x` | +0x10 | 10 | 10 | palette `BloomClampedLuminance` (10 in both) **C** |
| `cThresholdParam.y` | +0x14 | 0 | 0 | ? (not read) |
| `cThresholdParam.z` | +0x18 | 0.15 | 0.1 | palette `BloomIntensity` (0.15 / 0.1) **C** |
| `cThresholdParam.w` | +0x1c | 10000 | 10000 | constant: the colour clamp |
| `cNearFarTexSize` (VS) | +0x40 | (0.999996, 4.0e-6, 1/1920, 1/1080) | same | (1 − n/f, 1/(f − n), 1/source size), n 0.1, f 25000 |

**Reduce (FS `b49333f3`), C:** one bilinear tap per pixel, half size. It reads no block.

**Gaussian (VS `ba0dfb09` / `7fa82c67`, FS `cedbbdbd` / `a9948d1f`), C:**

- 5 bilinear taps at 0, ±1.3846154 and ±3.2307692 texels along the axis;
- weights 0.2270270, 0.3162162 and 0.0702703 (a 9-tap binomial Gaussian folded into 5 linear taps; the sum is 1);
- the weights and offsets are code constants;
- `cGaussianParam` (+0x70) is the step: (1/W, 0) for x and (0, 1/H) for y, with W×H the level's size. Captured:
  1/240, 1/135, 1/120, 1/67, 1/60, 1/33, 1/30, 1/16, the same in both scenes.

**Upsample (VS `13f29497`, FS `1a856d5d`), C:**

```
e = max(exp2(log2(|cTextureAutoExposure(0,0).w|) * cParam6.x), 1)   // AE = White2D (id 263), cParam6.x = 1: e = 1
out.rgb = cTextureColor(uv).rgb * cComposeColor.rgb * e
dst = dst * blend constant (1,1,1) + out
```

- `cComposeColor` (+0x60) = (1, 1, 1, 1) and `cParam6` (+0x80) = (1, 0, 0, 0) in both scenes. They are constant here
  (I: `cParam6.x` may be the palette's `BloomComposePower`, which is 1 in both).
- So level 1 ends up as blur(L1) + up(blur(L2) + up(blur(L3) + up(blur(L4)))). The Gaussian and the reduce keep the
  mean, so each level carries the mask's energy at a wider radius, and the sum is about 4× the mask at low frequency
  (computed from the chain).

**Does the Sage Room have bloom? Yes, everywhere the scene is lit.**

- `BloomThreshold` is negative (−0.4) and the target has no alpha (A = 1), so f = 0.15·sat(L + 0.4) for L < 10.
- Every pixel with L ≥ 0.6 sends 15% of its colour into the mask; dimmer pixels send 6% to 15%.
- After the 4-level sum, the bloom added before the tone curve is about 0.24 to 0.6 × the blurred scene. That is a
  broad glow, not a highlight effect.
- Kokiri: 0.1·sat(L + 0.5).

A zoo that feeds a black `cBloom` gets a visibly darker, harder picture: bloom is needed.

### 15. Tonemap, hdr_compose 1920

- **The formula:** in [blocks-sky-exposure.md](blocks-sky-exposure.md) **C**.
- **Samplers:** `cHDRImage` = the scene, `cBloom` = bloom level 1 (both trilinear, clamp).
- **Target:** 1920x1080 vk122 (#2107).
- **Block:** `HdrComposeParam`, FS c3 and VS c4 (Sage `0x62a7b000`, Kokiri `0x62998000`), captured **C**:

| Member | Offset | Sage | Kokiri |
|---|---|---|---|
| `cColorTransformRow0` | +0x00 | (0.98336, -0.02459, -0.00443, 0) | (0.96336, -0.05532, -0.01008, 0) |
| `cColorTransformRow1` | +0x10 | (0.00117, 1.00541, -0.00163, 0) | (0.00262, 1.01318, -0.00373, 0) |
| `cColorTransformRow2` | +0x20 | (0.00205, 0.00740, 1.08219, 0) | (0.00468, 0.01689, 1.18894, 0) |
| `cBaseParam` | +0x30 | (0, 1, 1, 1) | (0, 1, 1, 1) |

- **Sources:** the rows are the palette's white balance ([palette-chain.md](palette-chain.md), exact in both). In
  `cBaseParam`, p = 1 and k = 1 are constants.
- **Colour grading:** this variation has no colour-grading LUT. AglShader has `hdr_color_mapping_*` programs, but the
  frame does not use them **C**. There is no local exposure (LOCAL_EXPOSURE 0) and no gamma.

### 16. SMAA (ndsr::smaa, compute)

The three programs are in `agl_ndsr_vr.pck` (and the same bytes in `agl_ndsr_vr_light.pck`), items 0-2 **C** (code
keys). `pass_smaa` / `pass_smaa_edge` / `pass_smaa_output` (`f_80270da0`, `f_80271be0`, `f_802715b0`) allocate the
transient targets and call `pass_texture_clear` (`f_81503660`) followed by `smaa_ndsr_blend_dispatch` (`f_81503720`) **C**.

| Step | Program | Grid | In | Out |
|---|---|---|---|---|
| clear | `pass_texture_clear` (`nvnCommandBufferClearTexture`) | - | - | zeroes `ndsr::smaa_edge` (480x270) and `ndsr::smaa_blendweights` (1920x1080) **C** |
| edges | `26fe0c70…` (`[x19+0x00]`) | `60x45x1` (workgroup `32x24` px, `[x19+0x320]`) | `t3` tonemapped #2107 (`c0+0x148`, sampler 264 linear clamp) | `i0` 480x270 `RG16_UINT` (`c0+0x150`); `s8` edge list (`0x10022d30000`, `0xfd200` B); `s9` atomic count + indirect `groups_x` (`0x66720a00`, 16 B) **C** |
| blend weights | `685adb41…` (`[x19+0xa0]`) | indirect at `0x66720a04` (`s9+4`) | `t4` edges (`c0+0x1f0`, sampler 267 nearest clamp), `t6` **area texture** 192x128 RG8 (id 289, `c0+0x200`, sampler 264 linear clamp), `s8` edge list, `u10` (`= s9`, `edge_count` at `+0`) | `i1` 1920x1080 RGBA8 viewed as `R32_UINT` (NVN fmt `0x0b`, `c0+0x210`) **C** |
| neighbourhood | `e7a39928…` (`[x19+0x140]`) | `120x68x1` (`16x16` px, `[x19+0x324]`) | `t3` tonemapped (`c0+0xa8`, sampler 264 linear clamp), `t5` weights (`c0+0xb8`, sampler 267 nearest clamp) | `i2` #649 1920x1080 vk122 (`c0+0xd0`), persistent output **C** |

**Exact NVN bindings (`smaa_ndsr_blend_dispatch` `0x81503720`, C):**

- **Push constants (`u0`, `0x124c96c00`, `0x74` = 116 B via `nvnCommandBufferPushComputeConstants`):**
  - `+0x00`: `float2 inv_input_size` (`1/1920, 1/1080`); `+0x08`: `float2 input_size` (`1920, 1080`)
  - `+0x10`: `float2 inv_edges_size` (`1/480, 1/270`); `+0x18`: `float2 edges_size` (`480, 270`)
  - `+0x20`: `float2 inv_weights_size` (`1/1920, 1/1080`); `+0x28`: `float2 weights_size` (`1920, 1080`)
  - `+0x30`: `float2 uv_min` (`(off.x + 0.5)/W, (off.y + 0.5)/H`); `+0x38`: `float2 uv_max` (`(off.x + w - 0.5)/W, (off.y + h - 0.5)/H`)
  - `+0x40..+0x4f`: `u32x4 quant_mask` selected by output NVN format (`0x3f` R11G11B10F -> `{0xffff, 0xffff, 0x1ffff, 0}`; `0x29` RGBA16F -> `{0xfff, 0xfff, 0xfff, 0}`; else `{0, 0, 0, 0}`)
  - `+0x50`: `int2 offset` (`0, 0`); `+0x58`: `int2 size_minus_1` (`1919, 1079`); `+0x60`: `int2 sub_offset` (`0, 0`)
  - `+0x68`: `u32 edge_list_capacity_u32` (`edge_list_bytes >> 2` = `0x3f480` = `259,200`); `+0x6c..+0x73`: `0`
- **Images (`BindImages` slots `0..2`):** `i0` = edges (`480x270` `RG16_UINT`), `i1` = blendweights (`1920x1080` `RGBA8` registered with an `NVNtextureView` of format `0x0b` `R32_UINT`), `i2` = output (`1920x1080` vk122 `#649`).
- **Textures + samplers (`BindTextures` slots `3..7`):**
  - `t3` = tonemapped input (`0x108009c1`: sampler `264` = `LINEAR` min/mag, `CLAMP_TO_EDGE`)
  - `t4` = edges (`0x10b009c2`: sampler `267` = `NEAREST` min/mag, `CLAMP_TO_EDGE`)
  - `t5` = blendweights (`0x10b009c3`: sampler `267` = `NEAREST` min/mag, `CLAMP_TO_EDGE`, RGBA8 view)
  - `t6` = area texture (`0x10800121`: texture `289` `192x128 RG8` + sampler `264` = `LINEAR` min/mag, `CLAMP_TO_EDGE`)
  - `t7` = `0` (no search texture)
- **Storage & uniform buffers (`BindStorageBuffers` slots `8..9`, `BindUniformBuffer` slot `10`):**
  - **`s8`** (`0x10022d30000`, `((W * H) >> 3) * 4 = 0xfd200` B = 1,036,800 B at 1920x1080, `ndsr::smaa_edge_list`): written by `26fe0c70` (active edge coordinates), read by `685adb41`.
  - **`s9`** (`0x66720a00`, 16 B, `[x19+0x470]`): `{u32 edge_count, u32 groups_x, u32 groups_y, u32 groups_z}`. Initialized with `groups_y = 1, groups_z = 1`; `26fe0c70` atomically increments `edge_count` (`+0x00`) and updates `groups_x` (`+0x04`); `685adb41` is launched via `DispatchComputeIndirect(0x66720a00 + 4)`.
  - **`u10`** (`0x66720a00`, 16 B): bound to the exact same 16 B buffer as `s9` so `685adb41` reads `edge_count` as a uniform.
  - **`s0..s3` and `u4, u9, u12` in the drawlog are stale bindings** left over on the command buffer from earlier compute passes; `smaa_ndsr_blend_dispatch` never binds or reads them **C**.
- **Barriers and counter reset:** `nvnCommandBufferBarrier(9)` between edges and blend-weights; `nvnCommandBufferBarrier(1)` between blend-weights and neighbourhood; then **`nvnCommandBufferClearBuffer(0x66720a00, size=8, value=0)` immediately after neighbourhood** (`0x81503b28`), zeroing only `+0x00` (`edge_count`) and `+0x04` (`groups_x`) for the next run while keeping `+0x08 = 1` and `+0x0c = 1` intact **C**. (When `[x20+0x80] == 1` for NDSR upscaling, `smaa_ndsr_blend_dispatch` selects `[x19+0x1e0]` or `[x19+0x280]` instead of `[x19+0x140]` to write sqrt-encoded colour; in native post-AA `[x20+0x80] == 0` -> `e7a39928`.)
- **The area texture** ships in the pck:
  - a type-11 item at 0x98890 is its header: `u16 192, u16 128, u16 0x0302, u16 0, u32 0xd` (NVN RG8);
  - a type-12 item at 0x400 holds its 0xc000 texel bytes;
  - the texels are block-linear: 192x128 RG8 is 384 B x 128 rows = 6 GOBs wide x 16 GOBs tall. With the GOB bit order of
    runtime/nvn_layout.c and **block height 16** they are SMAA's area texture (4x4 orthogonal 32x32 tiles, 4x4 diagonal
    16x16 tiles beside them) **C** (the zoo, slice 15; other heights and the textbook Tegra bit order give stripes). The
    `0x0302` header word is not traced to `nvnTextureBuilderSetPackagedTextureLayout`.
  - the weight pass reads `edge_count` (u10) through c0's uniform-table entry as a global address, not as a bank (its
    code reads only c0) **C** (zoo slice 15).
- **No history:** SMAA keeps no state from frame to frame (provided `s9[0..7]` is zeroed before `edges` and `s9[8..15] = {1, 1}`).
- **For the zoo:** can either run the 3 compute stages with the bindings above or copy the tonemapped image to `#649` (no AA).

### 17-18. UI and present

- **UI:** MergeShader draws into #649. Skip it.
- **Present:**
  - agl_common `texture` variation 0, 6 indices, blend off;
  - #649 → the window, sampled trilinear clamp;
  - the window is 1920x1080 R8G8B8A8_SRGB, so the sRGB encode is the format's **C**;
  - VS c3 `RegisterUBO` (the present list's own shadow): `cTexSize` +0x00 = 0 (never set in that list);
    `uProjViewWorld` +0x20 = rows (2,0,0,0), (0,2,0,0), (0,0,0,−1), (0,0,0,1) in both captures **C**. The zoo uses
    the same x/y scale of 2; its z row differs (it has (0,0,1,0)), which does not matter with depth off.

## What a still, models-only frame needs

| Pass | Needed? | Constant / neutral feed |
|---|---|---|
| 1 stars, 2 sun occlusion, 4 queries, 6/11 particles, 17 UI | no | skip |
| 3 / 10 fog composite | only for fogged scenes | skip (no froxel volumes in the zoo) |
| 5, 8, 9 DOF | no for the Sage Room (it starts at 551 units); optional elsewhere | skip |
| 12-14 bloom | **yes**: about 0.24-0.6 × the blurred scene is added before the tone curve | palette BloomThreshold / BloomIntensity / BloomClampedLuminance, the rest constants (above) |
| 15 tonemap | **yes** | captured bytes above |
| 16 SMAA | optional | copy instead |
| 18 present | **yes** | as the zoo does |

The tonemap adds the bloom unscaled: x = (c + b)·k with p = k = 1. The bloom is broad and always on (see Bloom).

## State carried between frames

- **Exposure:** the three moving averages in `exposure_light_readback`, fed by the frame-start `sky_analyze` and
  `cube_map_probe_analyze` and the exposure sum passes (blocks-sky-exposure.md). The tonemap itself uses k = 1, so the
  exposure reaches the picture through the Model shaders' env 0x380.
- **Depth analysis:** the work buffer is read by the next frame (DOF focus I, the sun occlusion's s1).
- **Occlusion queries:** the results are read back on the CPU the next frame (I).
- **Image #649:** it persists (UI layer and AA output), but it is written in full each frame.
- **None of the colour passes keeps a history:** no TAA, no temporal bloom. `cTextureAutoExposure` is a 4x4
  constant.

## Open

- The second colour target of the bloom mask: the FS writes only target 0.
- `cParam0.z` (5600) of dof_final, and the writer of the DOF constants.
- The VB bytes of the fullscreen triangle.
- The writers of the star block and of the sun-occlusion c3.
- Whether the fog TYPE 2 pass really writes in place (its target image is not logged).
