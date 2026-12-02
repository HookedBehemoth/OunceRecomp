# Shadows: what is not in libs

How the ported shadow code works is in [gsys: shadows](../../libs/docs/gsys-shadows.md). Culling is in
[gsys: culling](../../libs/docs/gsys-culling.md). This page keeps three things: the passes that are still engine code,
values seen in captures, and the sources behind the `STOPGAP` tags (stand-in values).

Marks: C = read in the code or the bytes; I = inferred; U = unknown. `[x]` is the pointer at x; `b[x]` is a byte.

## STOPGAP(shadow-mode): when the sun shadow is drawn

The zoo draws it after the prepass. The game has three call sites; see "When the sun shadow is drawn" in the
[reference](../../libs/docs/gsys-shadows.md). ModelSceneConfigParam Main's `DepthShadowDrawTiming` is 2 (I: the same value).

## The rendering mode

The mode, its sources and its effects are in the [reference](../../libs/docs/gsys-shadows.md) and in
`gsys::ApplySceneRenderingMode`. The graphics system applies the requested byte (+0x2e4) as the current one (+0x2e5).
`wm_env_scene_apply` 0x803edad8 stores the request on the first apply after a WorldParam is selected (C).

Without cascades (the Deku Tree) the mask merge is `shadow_pre_pass_merge` variation 36 (VS `bdf04fe642c233dc`,
FS `a6ca4fba6181d394`). It reads only c3 and, at c2 + 0x20 + 8L, the linear depth (L 0), the half one (1) and SSAO (2).
G stays 1 (C: capture verify_seed_dekutree).

## STOPGAP(rendering-mode-links): the zoo's gate and 0x4cc

The zoo takes the mode from the stage's GameBancParam. Cascades are drawn unless the mode is 1, 4 or 6. Two links are I:
the env object's virtual +0x180 returns this index, and the shadow module's parameters are the Main scene's `[L+0x168]`.
Not known: who writes parameter `disableFlags` (+0x19f8).

## Env 0x4cc

The smaller of two numbers, `[scene+0xdc4]` and `[scene+0xdc8]` (`UpdateSceneEnv`). It is used only in the caustics
term: caustics × (1 + (lit − 1) × value). The first is palette value 0x39, CausticsShadowAffectedRatio (I, by the
field order); no palette of the samples sets it. The second is 0 in mode 1, else 1. It was 0 only in the Deku Tree, whose
CausticsIntensity is 130.

## STOPGAP(shadow-env-words): env 0x410..0x42c and 0x700..0x70c

`gsys::UpdateSceneEnv` writes them from `ModelSceneEnvParam` and the shadow quality. Captured: 0x410..0x418 margins 1;
0x41c 1 (not written there; I: the initial value); 0x420 1/80; 0x424 1; 0x428 0.4; 0x42c 0; 0x430..0x43c 0.001, 0.0005,
2, 0; 0x700..0x70c 0.01, 0.005, 3, 1. The two fields missing from `Default.bgyml` take class defaults 80 and 0 (I).

## STOPGAP(shadow-focus): the cascade focus distance

A sample carries the focus as captured state (c3 +0x3a0 − 6). Other scenes use the camera's look-at distance. In
verify_hyrulefield_child the game's focus is 3.84035 and the look-at distance 3.8301.

### The focus measurement (engine code, C)

1. The GPU depth grid pass writes a result block. `depth_grid_result_read` 0x80652a80 maps it and turns each depth d
   into n + (f − n) · d: the grid points, a center triple, and the word that becomes the focus.
2. `depth_grid_view_record_update` 0x831e3140 copies the word into the per-view record (stride 0x7408, at +0x73f8) and
   keeps the last 10 center values in a ring. `scene_resolution_update` 0x831f3864 takes it as the target, or a default
   (I: 1) when it is NaN.
3. `gsys::SmoothViewFocus` eases to the target. `UpdateSceneEnv` copies the result into the shadow quality.

U: the program that writes the measured word and where it samples (I: the screen center), and who writes the easing rate
and mode.

## STOPGAP(static-shadow-gate): whether the static depth shadow runs

The gate byte is `staticDepthShadowOn` of the scene (+0x11d5). `gsys::ApplySceneBancShadowSetting` sets it from
`SceneShadowSetting.IsEnableStaticDepthShadow`, so the zoo's reading of that flag is the game's. The other condition is
that two bits of the scene's `envFlags` are clear; who sets them is U. Off, the words are 0 and 1e-7.
Settings `[[g_84c9e740]+0x1e8]+0xe30` bits 0 and 1 clear the dynamic caster bits of a model (0x80514944..0x80514b04);
their writer is U.

## STOPGAP(static-bias): the coarse static map's bias

The game's coarse map (4096², D32F) is the fine map's center plus a bias that grows with the depth slope s per texel, about
0.09·√s: 8e-5 below s = 1e-5, 5.2e-4 at 5e-5, 1.7e-3 at 3e-4, 4.9e-3 at 3e-3 (C: Kokiri texdump). It is not a plain
polygon offset. It holds negative values down to −0.066 where casters lie above the box, so depth is not clamped. How
it is made is not read (leads: the computes `592079442d7129da` and `6214a97bec4cc0bf`, or `StaticDepthShadowGaussianNum`).

## STOPGAP(static-fade-words): env 0x404 − 0x400 and 0x3cc

- 0x404 − 0x400 is 5 and 0x3f0..0x3fc are 1/8192, 0, 0.5: constructor defaults of `LocalShadowManager` (`unkC24`,
  `unkB88` / 12288, `unkBa4`, `unkBa8`). `UpdateSceneEnv` writes them. Whether a file overrides them is U.
- 0x3c8 and 0x3cc come from X = 25 (`EnvCf8::unk528`, I: the `ao_far` parameter of the `aglssao` object, default 200).
  They are written whenever the SSAO object exists, static shadow or not. No pack holds the name, so who stores 25 is U.

## STOPGAP(shadow-sampler): the system shadow samplers

The zoo uses one default sampler for these textures. The game's (C, drawlogs):

- `gsys_depth_shadow_cascade` (and the mask's c2+0x30): linear, border / border / edge, compare LEQUAL, border 1.
- `gsys_static_depth_shadow`: linear, border / border / edge, border 1; in 3 Kokiri draws a D16 with a LEQUAL compare.
- The mask's fine static map (c2+0x38): compare LEQUAL, white border. Its coarse map (c2+0x40): linear, no compare.

`ShadowTextureSampler` holds the parameters; what its values select is not decoded.

## The shadow mask's target and view swizzle

`pass_shadow_prepass` 0x8065e180 (not ported) makes the mask "shadow_prepass_light_buffer" and its two views (C).

- Let `full` be the OR of four `aglshpp` parameters: is_useStaticDepthShadow, is_useDecalAo, is_useDepth2Normal,
  is_usePreCombSsao. The format is RGBA8 when full, else RG8. The size is the scaled view size, 1 level, 1 or 2 layers.
- The draws go to an identity view. Every reader of `gsys_shadow_prepass` uses a view with swizzle (G, A, B, R) when
  full, else (G, 1, 1, R). So a sample's x is the mask's G, y its A, z its B, w its R.
- Every env set file sets IsUseDecalAo, so every map is full. hr reads the four from the env set's `ShadowPrePassParam`.
  The in-game host does not hand it over yet: STOPGAP(shadow-prepass-host).
- The prepass reruns when its key changes ([M+0x268], the view's word, [M+0x288], M+0x4e8). The four are not in the key,
  so changing them alone keeps the old target.
- `pass_shadow_prepass_temp` 0x8065ddf0 picks the same format for its "_temp" and "_half" targets, no swizzle (I for the
  identity).

**A texture object's swizzle (C).** Bytes +0xe8..+0xeb (NVN values: 2..5 = R..A), a flag at +0xf0 bit 1, a dirty flag at
+0xec bit 0. `gsys::ShadowTextureSampler` has these fields. A binder applies it when dirty (`sysbind_system` 0x801043ac,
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

**The Kokiri tunnel (open).** In sample_kokiri_day the near left wall is too bright in the zoo: mean 27.3 against the
game's 8.9. With `--no-static-shadow` it is 11.2; with `--bakeable-cascades` 3.3. The baked light and the merged mask are
not the cause (mask equal to one level in every row). The probable cause is the wet term of the same shader
([blocks-environment](blocks-environment.md), "Recipe: the wet, cloud-fade and caustics words") (I). It does not explain
the Deku Tree's floor, where the humidity is 0. Not checked per pass. `tools/verify` should take it from the first pass
that differs. The leads are: which inputs `--no-static-shadow` changes on the wall's draw; its AO input; its indirect light.

## The depth bias

NVN's call takes (factor, units, clamp); the state audit's tuple is (units, clamp, factor). `JobRecord` code applies it.

**The table per view (engine code, C).** `view_bias_table_update` 0x807ce270 fills it from P (the Main scene's
`[scene+0x168]`) for views with `+0x54dc` bit 0. Mode m holds units and factor at view +0x4c8 + 8m:

- m 1 opaque: P+0x1008, +0x1028 (default −1, −1); 2 translucent: +0x1048, +0x1068; 3: +0x1088, +0x10a8.
- m 4..7 sun cascades 0..3: P+0x1c38, +0x1c58 (default 0.2, 2.7). Captured 0, 0.
- `UpdateSceneEnv` writes the modes 1..3 of one view again, less a term (its `offset` / `margin`), and cascade 0's (6, 7).
- File parameters of the same names: `gsys::ModelSceneConfigParam` OpaPolygonOffset and others, SceneShadowSetting
  `IsOverwritePolygonOffset`. How they reach P is U; offset = units and scale = factor is I.

**Local shadows.** `pass_local_shadow` sets mode 1's pair per light: the light's own (`ownBias`, with kOwnBias), the
manager's `defaultBias` (7, 0.2 as factor, units) or the wind's. `draw_bias_per_shape` 0x831e5d50 gives a shape with
its entry flag bit 7 factor 5, units 100000 instead. In a capture 19 draws get (7, 0.2) and one gets (5, 100000).
`local_depth_shadow_ctor` 0x80d05a10 holds the constants. The light's `LocalDepthShadowParam` can override the pair
(`IsOverwritePolygonOffset`; its PolygonOffset object has Offset 3 and Scale 0.2); the copy is not traced (U).

Run request: log the two flags of "Cascade 0's depth bias" in the reference per frame with the view's +0x4e8 / +0x4ec.

## Local depth shadows: the light's values and the resolve shader

**The map size** (0x8049dd00, at 0x8049f1f0, engine code): int(min(a1, 1) × clamp(f27, 0.01, cap) × L+0x6b0), cap 5, 3 or
20 by type and mode, at L+0x5e8. The host rounds it up to its classes (I): the player's 807 becomes 1024, foliage's about
2400 becomes 2432.

**The shader settings** (`light_shadow_params_write` 0x831eb120, engine code). Let T be the light's type, M the manager,
b4 = (mode 0, M+0xc34 below a constant, T < 2), b5 = (mode 0, M+0xc34 = 0, T = 0xb), b3 = the wind path, b2 = the AO is on:
false when L+0x828 ≤ 0, or when mode is not 1 or 2, not b4, not b5, and (M+0xc34 ≤ 0 or T = 9).

- `shadowPcfOffset` = L+0x7dc / size. `aoPcfOffset` = 15 / size with b4, else the same; 0 without b2.
- `shadowAlpha` = L+0x7c8 × L+0x7c0 × L+0x7c4 (× M+0xac0 in the wind) when the mode is 0 and M+0xc3c, else 0.
- `aoScale` = L+0x828 × f16 with b2, else 0; L+0x828 = L+0x7fc × L+0x7f8 (× M+0xc38 for type 0).
- `glass` = −1 with the negative sign flag, 1 with the positive, else 0. `pcfType` = L+0x7d8.
- `aoType` = 3 with b5 or b3, 2 with b4, else 1; 0 without b2.

In the capture: the player's is b4 (size 807, 2 / 807 and 15 / 807). Foliage's is b5 or b3 (0.0025 in all four).
A light of L+0x860 = 0 and L+0x854 ≤ 0 is not resolved.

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

**Captured values** (Hyrule Field, `verify_hf_batch15`; player / foliage): heightDamp (0, 0.3) / (0, 0.2);
shadowAlpha 1 / 0.97; box y (150.47, 151.897) / (138.008, 165.986); upper damp (0.4, 0.6) / (0.999, 1);
distance fade (100000, 200000) / (31, 40); aoScale 1 / 0.388; sphere radius 0.3; direction (−0.0445, −0.6727, 0.7385).

Run request A20 in [run-requests](run-requests.md): which list entry is the foliage light, b5 or b3, and turf's cascade bit.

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

Weight words c3 m6 (captured): Kokiri and Deku (0, 1), Hyrule Field (0.85, 1). 0.85 is MainField's Density (I). The zoo's m5
and m6 equal the game's in 672 matched draws (`verify_hf_batch15`).

Item 0's weight factor is at item +0x5c4 (`scene_env_wm_apply`, engine code): wm+0xb70 × (1 − wm+0xaec). wm+0xb70 =
palette value 0x48 when the last WorldParam node's byte +0x16c is set, else 0; also 0 with wm+0xcf8 bit 1 or a2[2] bit 6.

Open: the writers of item +0x5cc (animation rate), +0x5d1 (animated), the module's `frameStep`, `multiplyInverseView`;
the wind input of the cloud scroll (M+0xe60, +0xe6c, +0xe70) by name.

## Open questions

- SSAO: what fills the Detect block (I: `ModelSceneShadowParam` SSAO, visitor 0x83502460). cSpiralTurns has no parameter.
- The mask's normal reconstruction (three cross products) is the remaining error of the emulation.
- The cascade draws' depth compare, bias and depth clamp are I: the drawlog does not log them.
- Degenerate fits: the light along the view (`sun_shadow_lispsm_fit` 0x80733be0).
- The occluder, terrain and Bakeable questions are in the two references.

## Old section names

Patches and code comments cite sections that moved:

- "Recipe: the per-cascade CPU cull", "Per-cascade size thresholds", "Recipe: instanced models", "Instanced models", "The per-instance
  draw test", "Recipe: the per-view instance cull", "Recipe: per-submesh selection", "Recipe: the occluder build", "The
  frustum class F", "Which loop draws the instances", "The model flags": [gsys: culling](../../libs/docs/gsys-culling.md)
  and the libs headers it names.
- "Recipe: the focus distance": STOPGAP(shadow-focus). "Recipe: the depth bias": The depth bias. "Recipe: the texture object's view swizzle": the mask's target.
- "Recipe: what a light hands over", "Recipe: the local depth shadows on the mask": the local shadows section above.
- "Recipe: the projection shadows", "The bias rows", "The projector's M", "Item 0's BiasTrans": the libs reference.
