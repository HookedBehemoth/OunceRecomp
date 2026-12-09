# Shadows: what is not in libs

How the shadow code works is in [gsys: shadows](../../libs/docs/gsys-shadows.md) (`gsys_SunShadow.h`, `gsys_LocalShadow.h`,
`gsys_ShadowPrepass.h` and `gsys_LightPrepass.cpp`, `gsys_ScreenSpaceShadow.h`, `gsys_LightElements.cpp`). Culling is in
[gsys: culling](../../libs/docs/gsys-culling.md). This page keeps engine code that libs does not have, facts about the
game's data and shaders, and open questions.

Marks: C = read in the code or the bytes; I = inferred; U = unknown. `[x]` is the pointer at x; `b[x]` is a byte.

## The rendering mode

The mode, its sources and its effects are in the [reference](../../libs/docs/gsys-shadows.md) and in
`gsys::ApplySceneRenderingMode`. The graphics system applies the requested byte (+0x2e4) as the current one (+0x2e5).
`wm_env_scene_apply` 0x803edad8 stores the request on the first apply after a WorldParam is selected (C).

Without cascades (the Deku Tree) the mask merge is `shadow_pre_pass_merge` variation 36 (VS `bdf04fe642c233dc`,
FS `a6ca4fba6181d394`). It reads only c3 and, at c2 + 0x20 + 8L, the linear depth (L 0), the half one (1) and SSAO (2).

## Env 0x4cc

The smaller of two numbers, `[scene+0xdc4]` and `[scene+0xdc8]` (`UpdateSceneEnv`). It is used only in the caustics
term: caustics × (1 + (lit − 1) × value). The first is palette value 0x39, CausticsShadowAffectedRatio (I, by the
field order); no palette of the samples sets it. The second is 0 in mode 1, else 1. It was 0 only in the Deku Tree, whose
CausticsIntensity is 130.

## STOPGAP(shadow-env-words): env 0x410..0x42c and 0x700..0x70c

`gsys::UpdateSceneEnv` writes them from `ModelSceneEnvParam` and the shadow quality. Captured: 0x410..0x418 margins 1;
0x41c 1 (not written there; I: the initial value); 0x420 1/80; 0x424 1; 0x428 0.4; 0x42c 0; 0x430..0x43c 0.001, 0.0005,
2, 0; 0x700..0x70c 0.01, 0.005, 3, 1. The two fields missing from `Default.bgyml` take class defaults 80 and 0 (I).

## The focus measurement (engine code, C)

1. The GPU depth grid pass writes a result block. `depth_grid_result_read` 0x80652a80 maps it and turns each depth d
   into n + (f − n) · d: the grid points, a center triple, and the word that becomes the focus.
2. `depth_grid_view_record_update` 0x831e3140 copies the word into the per-view record (stride 0x7408, at +0x73f8) and
   keeps the last 10 center values in a ring. `scene_resolution_update` 0x831f3864 (libs `gsys_SceneResolution.cpp`) takes it as the target, or a default
   (I: 1) when it is NaN.
3. `gsys::SmoothViewFocus` eases to the target. `UpdateSceneEnv` copies the result into the shadow quality.

U: the program that writes the measured word and where it samples (I: the screen center), and who writes the easing rate
and mode.

## STOPGAP(static-shadow-gate): whether the static depth shadow runs

The gate byte is `staticDepthShadowOn` (+0x11d5), set by `gsys::ApplySceneBancShadowSetting` from
`SceneShadowSetting.IsEnableStaticDepthShadow`. Who sets the two `envFlags` bits that also gate it is U. Settings
`[[g_84c9e740]+0x1e8]+0xe30` bits 0 and 1 clear the dynamic caster bits of a model (0x80514944..0x80514b04); their writer
is U.

## STOPGAP(static-bias): the coarse static map's bias

The game's coarse map (4096², D32F) is the fine map's center plus a bias that grows with the depth slope s per texel, about
0.09·√s: 8e-5 below s = 1e-5, 5.2e-4 at 5e-5, 1.7e-3 at 3e-4, 4.9e-3 at 3e-3 (C: Kokiri texdump). It is not a plain
polygon offset. It holds negative values down to −0.066 where casters lie above the box, so depth is not clamped. How
it is made is not read (leads: the computes `592079442d7129da` and `6214a97bec4cc0bf`, or `StaticDepthShadowGaussianNum`).

## STOPGAP(static-fade-words): env 0x404 − 0x400 and 0x3cc

`UpdateSceneEnv` writes them from `LocalShadowManager`'s constructor defaults (`unkC24`, `unkB88`, `unkBa4`, `unkBa8`) and
`EnvCf8::unk528` (25 in the captures; I: the `ao_far` parameter of the `aglssao` object, default 200). Whether a file
overrides the first, and who stores 25 (no pack holds the name), is U.

## The shadow mask's target and view swizzle

The mask "shadow_prepass_light_buffer" is RGBA8 when any of four `aglshpp` parameters is set (is_useStaticDepthShadow,
is_useDecalAo, is_useDepth2Normal, is_usePreCombSsao), else RG8. The draws go to an identity view. Every reader of
`gsys_shadow_prepass` uses a view with swizzle (G, A, B, R) when full, else (G, 1, 1, R). So a sample's x is the mask's G,
y its A, z its B, w its R. Every env set file sets IsUseDecalAo, so every map is full (STOPGAP(shadow-prepass-host)). The
prepass reruns when its key changes ([M+0x268], the view's word, [M+0x288], M+0x4e8); the four are not in the key, so
changing them alone keeps the old target.

**A texture object's swizzle (C).** Bytes +0xe8..+0xeb (NVN values: 2..5 = R..A), a flag at +0xf0 bit 1, a dirty flag at
+0xec bit 0 (`gsys::ShadowTextureSampler`). A binder applies it when dirty (`sysbind_system` 0x801043ac,
`sysbind_slot_texture` 0x80106f40); the system slot is the position in the name table 0x84c274d0 (5 = `gsys_shadow_prepass`).
The other writers are the noise textures (`texdata_swizzle_broadcast` 0x809e62e0: 1..4 = one channel in all), the
`MultiFilter*` outputs (R, G, B, [filter+0x280]), the pause texture and 0x80bd0b80 (R, G, B, 1 or A). File
textures use the BNTX's channel sources instead (`texdata_init_nvn_texture` 0x807987d0); that includes `gsys_user2`'s
(R, R, R, 1) (I).

## How the Model shader uses the mask

From FS `96f6b8e9adb4ffe1` (C). R, G, B and A are the mask's stored channels (the swizzle above is undone here).

- d is the view distance. f_a = clamp((d − env 0x3e0) / (0x3e4 − 0x3e0)); f_b the same with 0x3e8 / 0x3ec; f_c with
  0x3c8 / 0x3cc. They are all 0 at 3.5 m in Kokiri.
- S is picked per material: a texture value, 0, or the static shadow − 1.
- The sun term: shadow = clamp((1 − A) × (1 − f_a) − f_b × S); visibility = min(1 − shadow, G).
- The sun factor is clamp(visibility × (1 − X) + c7[2]) × c7[1], X another light term.
- The indirect terms: k = AO × lerp(R, 1, f_c), AO = 1 + (ao − 1) × env 0x444. Weights B × k and (0.8 B + 0.2) × k,
  times 1 − clamp(0.5 − 0.5 N·L').

## The depth bias

NVN's call takes (factor, units, clamp); the state audit's tuple is (units, clamp, factor). `JobRecord` code applies it.

**The table per view (engine code, C).** `view_bias_table_update` 0x807ce270 fills it from P (the Main scene's
`[scene+0x168]`) for views with `+0x54dc` bit 0. Mode m holds units and factor at view +0x4c8 + 8m:

- m 1 opaque: P+0x1008, +0x1028 (default −1, −1); 2 translucent: +0x1048, +0x1068; 3: +0x1088, +0x10a8.
- m 4..7 sun cascades 0..3: P+0x1c38, +0x1c58 (default 0.2, 2.7). Captured 0, 0.
- `UpdateSceneEnv` writes the modes 1..3 of one view again, less a term (its `offset` / `margin`), and cascade 0's (6, 7).
- File parameters of the same names: `gsys::ModelSceneConfigParam` OpaPolygonOffset and others, SceneShadowSetting
  `IsOverwritePolygonOffset`. How they reach P is U; offset = units and scale = factor is I.

**Local shadows.** `pass_local_shadow` (libs) sets mode 1's pair per light: the light's own (`ownBias`, with kOwnBias), the
manager's `defaultBias` (7, 0.2 as factor, units) or the wind's. `draw_bias_per_shape` 0x831e5d50 gives a shape with
its entry flag bit 7 factor 5, units 100000 instead. In a capture 19 draws get (7, 0.2) and one gets (5, 100000).
`local_depth_shadow_ctor` 0x80d05a10 holds the constants. The light's `LocalDepthShadowParam` can override the pair
(`IsOverwritePolygonOffset`; its PolygonOffset object has Offset 3 and Scale 0.2); the copy is not traced (U).

Run request: log the two flags of "Cascade 0's depth bias" in the reference per frame with the view's +0x4e8 / +0x4ec.

## Local depth shadows: the light's values and the resolve shader

The settings are `gsys_LightElements.cpp` (`light_shadow_params_write`). **The map size** (0x8049dd00, at 0x8049f1f0,
engine code): int(min(a1, 1) × clamp(f27, 0.01, cap) × L+0x6b0), cap 5, 3 or 20 by type and mode, at L+0x5e8. The host
rounds it up to its classes (I): the player's 807 becomes 1024, foliage's about 2400 becomes 2432.

**Programs.** Player: variation 76 (`c04435cb0d32a44a`). Foliage: 143 (`da501c0f5e68142e`: PCF_TYPE 2, output shadow 1,
AO type 3, distance fade 1). VS `a4786d5409c1b63e`. The box draw culls front faces, depth test without write, writes G|B,
blend MIN.

**What the resolve shader does (C, both shaders' IR).**

1. View position from the linear depth and the ray. Project into the box; discard outside ±0.5.
2. A normal from one depth gather (three cross products).
3. Move the point along the normal by env 0x430 + t^(env 0x438) × (env 0x434 − env 0x430), t = clamp(−n · sun).
4. Sample the map with a compare sampler (linear, border 1). The player's takes 4 taps at ±0.5 of shadowPcfOffset and 9
   taps of aoPcfOffset for AO; foliage's takes one 9-tap mean for both.
5. The fades: height h = clamp(((q.z + 0.5) − start) / (end − start)); a distance fade on h for foliage; an upper fade u from
   the box's y and aoUpperDamp; for the player also r = 1 − clamp(distance to the sphere / radius).
6. G = 1 − h × shadowAlpha × (1 − shadow). B = 1 − (1 − ao) × u × h × aoScale (× r for the player).

Run request A20 in [run-requests](run-requests.md): which list entry is the foliage light, which AO path it takes, and turf's cascade bit.

## The screen-space shadow's merge

The marching pass is dispatched at ((w + 15) >> 4, (h + 7) >> 3, 1), stage `ba798e13d3ea7dfa`; it reads the depth with a
nearest sampler, border 1, and writes an R8 image before the merge. It writes 1 outside its two depth limits.

With it, the mask merge is `shadow_pre_pass_merge` variation 120 (SS_SHADOW_TYPE 1; VS `b25d5396e4398b0b`,
FS `1548f5f99204d503`). Textures at c2: +0x20 linear depth, +0x28 half, +0x30 cascades, +0x38 the R8 (linear, clamped),
+0x40 SSAO. Block c5: (w, h, 1 / w, 1 / h), then 0.05, 5, 1, 1, 1, 1 at +0x10 (cSsShadowFadeParam; who writes them is U).
Passing the merge the texture needs the gate bit too (`pass_scene_pipeline` 0x80662a8c; I for the option select).

Captured context: light (0.02686, 0.72134, −0.73855), near 0.1, far − near 24999.9, depth limits 0.999004 (100 units) and
0.9999707 (3000 units). Size block: light pixel (1029.83, −514.84), step 1.35.

## Projected shadows: the textures per map

From EnvSetParam through `$parent` (C). ProjShadowA is ShadowClouds in all of these:

- ProjShadowB: HyruleField_Child ShadowHyrule_Child; HyruleField_Adult ShadowHyrule_Adult; KokiriForest
  KokiriForest_shadow_leaves; KakarikoVillage ShadowKakariko; DeathMountainTrail_Adult ShadowCastle;
  SacredForestMeadow and ZoraRiver `*_shadow_leaves`; MainField itself and Dungeon none.
- For Dungeon the second ProjName is "", so item 1 is off: identity rows, weight 1.
- The parameter defaults: `cloud_proj` ViewPos (0, 8000, 0), ViewAt (0, 0, 0.1), Fovy 5. HF's `castle_shadow` sets
  only ViewPos, ViewAt and Height, so Fovy 45, Aspect 1.

Weight words c3 m6 (captured): Kokiri and Deku (0, 1), Hyrule Field (0.85, 1). 0.85 is MainField's Density (I).

Item 0's weight factor is at item +0x5c4 (`scene_env_wm_apply`, engine code): wm+0xb70 × (1 − wm+0xaec). wm+0xb70 =
palette value 0x48 when the last WorldParam node's byte +0x16c is set, else 0; also 0 with wm+0xcf8 bit 1 or a2[2] bit 6.

## Open questions

- SSAO: what fills the Detect block (I: `ModelSceneShadowParam` SSAO, visitor 0x83502460). cSpiralTurns has no parameter.
- Who writes the shadow parameter `disableFlags` (+0x19f8).
- The cascade draws' depth compare, bias and depth clamp are I: the drawlog does not log them.
- Degenerate fits: the light along the view (`sun_shadow_lispsm_fit` 0x80733be0).
- The occluder, terrain and Bakeable questions are in the two references.

## Old section names

Patches and code comments cite sections that moved:

- "Recipe: the per-cascade CPU cull", "Per-cascade size thresholds", "Recipe: instanced models", "Instanced models", "The per-instance
  draw test", "Recipe: the per-view instance cull", "Recipe: per-submesh selection", "Recipe: the occluder build", "The
  frustum class F", "Which loop draws the instances", "The model flags": [gsys: culling](../../libs/docs/gsys-culling.md)
  and the libs headers it names.
- "Recipe: the focus distance" and STOPGAP(shadow-focus): The focus measurement. "Recipe: the depth bias": The depth bias. "Recipe: the texture object's view swizzle": the mask's target.
- "Recipe: what a light hands over", "Recipe: the local depth shadows on the mask": the local shadows section above.
- "Recipe: the projection shadows", "The bias rows", "The projector's M", "Item 0's BiasTrans": the libs reference.
