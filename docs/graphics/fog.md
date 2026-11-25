# Fog: every pass that fogs the frame, its gate, and its inputs

C = confirmed (code or a capture), I = inferred, G = guess. This page is an index: the details stay in the pages it
points to. Written 2026-11-25 (deep RE). No new code was read for fog in that session beyond what is cited; the
"Open" list is the work left.

## 1. The passes, in GPU order

| # | Pass | Recorder (address) | Gate | Writes | Details |
|---|---|---|---|---|---|
| 1 | volume fog froxel chain: 879, 881, 882, 889 (async compute, kind 5) | `f_802b22a0` (frame-passes.md M27a); set-up `gfx_volume_fog_init` 0x80b64d80, images `gfx_volume_fog_tex3d_create` 0x80b653d0, bindings `gfx_volume_fog_bind_names` 0x80b6a7f0 | the palette's VolumeFogIsEnabled (I: the zoo's gate, `hr::volume_fog_scene`) | set A / set B 128x72x96 volumes, LightProbe, HalfInfo | post-chain.md 3a (C: build-ready, run by the zoo) |
| 2 | fog pre-pass depth " Depth For FogPrePass " | `pass_fog_prepass_depth` 0x8028a7f0 (fog view +0x20, cleared 1.0) | fog object present | `cWaterDepth` D32 1920x1080: water key draws (FogPrePass::OpaWaterDepth / XluWaterDepth) | frame-passes.md M27i |
| 3 | fog half depth | `pass_fog_half_depth` 0x80289590 (its depth copy at 0x80289cc0) | | `cHalfNLD` 960x540 R32F | frame-passes.md M27i |
| 4 | ReducePrePass (vfx method 0x16) | `pass_reduce_prepass` 0x8027a310 (fog view +0x10, cleared to fog +0x28) via `vfx_draw_by_method` 0x8027bfe0 | | the reduce buffer (cFogPrePassBeforeWater's twin, M37c's cReducedBuffer) | frame-passes.md M27j |
| 5 | FogPrePass BeforeWater / AfterWater (vfx methods 5, then 3), fluid fog | `pass_fog_water` 0x8028b110; `pass_fluid_fog` 0x80295650 | | `cFogPrePassBeforeWater` (c0), `cFogPrePass` (c1), 960x540 RGBA16F, each cleared (0, 0, 0, 1) | frame-passes.md M27j |
| 6 | **composite TYPE 2** (fog_pre_pass variation 2) | `f_802a7380` (`[scene+0xb80]`, the fog object: `fog_object_ctor` 0x80dd9800, `fog_object_init` 0x80dd9ae0) | every frame | the scene colour, in place | post-chain.md 3; formula below |
| 7 | fog TYPE 3, the reduce-buffer composite (Kokiri only) | `pass_fog_type3` 0x802a54e0 < `pass_vrs_bilateral`+0x404 | I: a reduce buffer with content | HDR colour, blend on | frame-passes.md P5, post-chain.md 10 |

Besides these, every Model / foliage FS applies its own distance fades from env 0x3c8..0x3f0
(blocks-environment.md; `saturate((-z - start) · scale)`), and the sky draw fogs itself from the view block's palette
words (sky.md, `sky_draw` 0x802a5e20).

## 2. The composite (TYPE 2), what it reads

From zoo.md "Fog" and post-chain.md 3 (C, the IR of `2407c9a1…`):

1. Distance (sky) fog, only when `c4[0x658] != 0`: `X = scene + (fog − scene) · s`, fog colour from
   `cSkyNormalFogColor` (env +0x680) and the in-scatter LUT `cSkyInScatter`; `s` from `cSkyNormalFogDistance`
   (+0x650 / +0x654 = 1 / (FogEnd − FogStart), FogStart / (FogEnd − FogStart)).
2. Volume: `X = X · 2^-(f · Mul(uv, w)) + f · Add(uv, w)`, `f = sat(viewZ / c4[0x5f0])`, `w` the log slice
   coordinate from env 0x5f0..0x5f8 and 0x608.
3. Pre-pass: `out = FogPrePass.w · (BeforeWater.w · X + BeforeWater.rgb) + (water ? FogPrePass.rgb : 0)`.

The env words (blocks-environment.md, Sage values): `cSkyScatterFogDistance` +0x640 (1/15000 = 1/SfParam_far),
`cSkyNormalFogDistance` +0x650, `cSkyScatterFogCoeff` +0x660 (15, 2.4), `cSkyNormalFogParam` +0x670 (AfParam 1.6, 2;
FogColor.a 0.7 at +0x67c), `cSkyNormalFogColor` +0x680 (FogColor.rgb), `cVolumeFogParams` +0x5f0, `cResolutionScale`
+0x600. The palette sources: SfParam values 0x43..0x47 and FogStart / FogEnd (0x4d / 0x4e, `env_palette_value_get`
cases 77 / 78: FogStart +0x128, FogEnd +0x124) through `scene_env_wm_apply` (sky.md).

## 3. What the zoo runs today (read from zoo/main.cpp, not changed)

The froxel chain and the composite run in scene mode (`g_volume_fog`, `--no-volume-fog`; main.cpp 1011..1013,
1352..1361). The pre-pass pair is **cleared, not drawn** (so step 3 of the composite is the identity), the water depth
is cleared, and the env words come from the zoo's environment build.

## 4. Open: why fog differs in every scene (none of these was traced in the deep RE session)

1. **The writer of env +0x640..+0x690** (sky fog words). It is not in `f_80494700`'s store list; the struct sits at
   the env object's +0x430.. (blocks-environment.md). Until it is read, the zoo's values for `c4[0x658]` (the distance
   fog's switch) and the coefficients are a reconstruction. Next: `re xref` the palette getters for cases 0x43..0x4e
   and follow their results to the env member writes (ubo descriptor member stores, as in foliage.md 6).
2. **The pre-pass pair (passes 4, 5) is vfx-drawn** (methods 0x16, 5, 3). With them cleared the zoo drops every
   particle / fluid fog contribution and the BeforeWater multiply. Which vfx draw into them per scene needs a capture's
   drawlog filtered to those targets (capture question).
3. **Fog TYPE 3** (Kokiri) is not run by the zoo. Its gate and its inputs are only in frame-passes.md P5 (I).
4. **Volume fog inputs still stand-ins** (post-chain.md 3a Open): the noise `#582` (generator not settled), the
   SceneContext (fog +0x11c8) writer and its clock, `cGlobalFogParams`, the probe data behind ProbeReference (879's
   LightProbe; the same light_probe_interpolator data the Deku mushrooms read, light-probes.md).
5. Per-model distance fades (env 0x3c8..0x3f0): their writer is in blocks-environment.md 6a for the shadow pairs; the
   fog pairs' (0x3e0..0x3ec) writer is not cited there.

Recipe order: (1) the env writer, since it changes every pixel past FogStart in every scene; (4) the probe data; then
(2) and (3), which need a capture.
