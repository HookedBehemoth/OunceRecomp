# The fluid (2dVolume) simulation: object, areas, sim, depth, fog

The Deku / Kokiri ground fog and the turf's `cFluidSimulationVelocity` come from one object: a 2D Eulerian fluid
simulated on a 512² (or 1024²) grid around the camera, then drawn as a height-field volume by mesh shaders. This page
is everything traced about it (Deep RE 3). C = read in the listing at the cited address; I = inferred; U = unknown.
The fog side (the pair it draws into, the gates in `pass_fog_water`) is fog.md 5.

## 1. The object and its creation (C)

- **Created** by `texdata_model_procedural` 0x80ddab00 at 0x80ddb514..0x80ddb544: 0x28a8 bytes, ctor `fluid_ctor`
  0x80ec6bc0 (vtable g_84baa238), stored at `[scene+0xb68]`, then `fluid_init` 0x809e72e0(fluid, heap, 0, view count
  `[x20+0x130]`, the shader archive).
- **Ctor:** +0x2888 = 0x200 (N, the grid size), +0x288c = 1 (the projection loop count), byte +0x30.
- **Grid size:** N = 0x200, or 0x400 when +8 bit 23 (`fluid_update` 0x8048b908..0x8048b91c).

| Offset | Contents |
|---|---|
| +8 | flags: bit 1 (cStepRate 0), bit 3 (sim this frame; cleared by the gate), bit 6/7/9/10/12 (draw gates, below), bit 13 (alt TYPE 16..19 loop), bit 20 (cUBO 0x2a0), bit 23 (1024² grid, 28 steps, 0x40 mesh tasks), bit 25 (reset: set by `fluid_area_register` 0x81141cc0) |
| +0x10 | the area mutex |
| +0x30 | byte == 1: enabled (every user checks it) |
| +0x38 / +0x40 | sim / draw program holders (`eularian_fluid_simulation`, `eularian_fluid_simulation_draw` in AglShader.sharcb) |
| +0x4c..+0x74 | cUBO sources (section 4) |
| +0x78 / +0x80 | view count / view records, 0x1600 bytes each (section 2) |
| +0x88 | registered-area count: +1 in `fluid_area_calc` 0x81141940 (ldadd), −1 in `fluid_area_unregister` 0x80e0ed90; `pass_fluid_fog` / `pass_fluid_depth` need != 0 |
| +0x8c / +0x90 | the active area k (section 3) |
| +0xa0 + k·0x220 | area records ×4 (0x219 bytes copied per register) |
| +0xb40 + k·0x600 | area texture sets ×4: three 0x100 texture descriptors (+0, +0x100, +0x200; count at +0xf8) → cTexture0/1/2 |
| +0x2348 / +0x2448 / +0x2548 / +0x2648 / +0x2748 | ubo objects cConstantVelocityUBO / cRadialVelocityUBO / cFootStepUBO / cBlurUBO / cObstacleUBO |
| +0x2880 | noise holder; +0xf8 = cNoise (`texdata_noise_gradient_ctor` in init) |
| +0x2888 / +0x288c / +0x2890 | N / loop count / height-map id |
| +0x2898 + byte +0x289c | override area index (used instead of +0x8c when the byte is set) |

## 2. Per view record (`fluid_init` 0x809e72e0, x21 = `[fluid+0x80] + view·0x1600`) (C)

Textures are 0xc0-byte records made by `gfx_texture_info_init` 0x809e9140 (agl format → NVN via g_83f4848c:
0x2c → RGBA16F, 0x19 → RG16F, 9 → R16F). A pair has a selector int: current = base + sel·0xc0, other = base −
sel·0xc0 + 0xc0.

| Offset | Texture | Use |
|---|---|---|
| +0x8 / +0xc8, sel +0x208 | RGBA16F N² pair | velocity |
| +0x218 | RGBA16F | temp velocity (TYPE 10 out, projection in/out) |
| +0x320 / +0x3e0, sel +0x520 | RG16F pair | pressure (sel flipped at 0x802aef54, 0x802af074, 0x802b0fdc, 0x802b1124) |
| +0x530 / +0x5f0, sel +0x730 | RGBA16F pair | (TYPE 10 img 4) |
| +0x740 | RGBA16F | U |
| +0x848 / +0x908, sel +0xa48 | RGBA16F pair | TYPE 11 out |
| +0xa58 | RG16F | divergence |
| +0xb60 | R16F 256² | U |
| +0xc68 / +0xd28, sel +0xe68 | RGBA16F pair | density (the fog's cDensity; id 865 in the capture) |

Views: +0xe70 velocity current (→ `cFluidSimulationVelocity`), +0xf68 velocity (sim cVelocity), +0x1060 pair +0x530,
+0x1158 / +0x1250 pair +0xc68 (+0x1250 = the draws' cDensity), +0x1348 +0xb60. cUBO = ubo object +0x1538 (one
0x2c0-byte member, init 0x809e7730..0x809e775c). +0x15c0 = the fluid-depth target. +0x15c8..+0x15e8 = grid origin
ints and time.

## 3. The areas: actor, parameters, registration, the active one (C unless marked)

- **The actor.** One class (vtable around 0x84b3f3e0..0x84b3f5e8; class name U) holds its area record at actor
  +0x1c8 (0x220 bytes) and its slot at +0x3c0 (= record +0x1f8). I: these are the `EftLoc_*_2dVolume_*` actors
  (`EftLoc_HyruleField_2dVolume_InArea_Kokiri_00`, …; actor packs inherit `EftLoc_CameraEnvEffect`, an area with an
  ELink user).
- **Parameter read** `fluid_area_param_init` 0x80ebd5d0 (vtable ptr 0x84b3f3e0): each name through the actor's vtable
  +0x18 getter (name, length). Record offsets (rec = actor+0x1c8):

| rec+ | Name | cUBO use |
|---|---|---|
| 0x0 | MainLightIntensity | cMainLightColor scale |
| 0x4 | ViewCorrectionFactor | cViewCorrectionFactor |
| 0x8 | 1 / (DensityCorrection + g_83e6138c) | cInvDensityCorrection |
| 0xc | MaxAlpha | cMaxAlpha |
| 0x10 | SigmaE | cBaseDensity |
| 0x14 | ScatterAnisotropy | cScatterAnisotropy |
| 0x18 | FluidHeight | cFluidHeight |
| 0x1c / 0x20 / 0x24 | ProbeIntensity / ProbeLuminanceMin / DynamicLightIntensity | same names |
| 0x28 | EdgeDecrease | cInvEdgeDecrease = 1/x |
| 0x2c | DensityBoostRatio | cUBO 0x2c |
| 0x30 | VolumeLevelAdd | cVolumeLevelAdd |
| 0x34..0x58 | FootStep{RadiusMult,Intensity,Radius,Frame}, Shootable{Intensity,Radius,Frame}, Weapon{Intensity,Radius,Frame} | the force UBOs (writers not traced, U) |
| 0x5c (x20) | BaseColor (vec, `f_80ebe510`) | cBaseColor |
| 0x68 | Emission (vec) | cEmissionColor |
| 0x78 + i·0x40, i<3 | Texture%d (name) | cTexture{i} (registered, below) |
| 0x84.. + i·0x40 | IntensityTexture%d, ScrollAddTexture%d (+0x88), ScrollInitTexture%d (+0x90), ScaleTexture%d (+0x98), PeriodTexture%d / InitPhaseTexture%d / PhaseDiffTexture%d (+0xa0, +0xa4, +0xb0), StandardTexture%d | cTextureParam[i] (`fluid_update` loop 0x8048c7e0) |
| 0x1f8 | Priority | **the slot** and the selection key |
| 0x1fc / 0x1fd | HighQuality / DrawModeThin | U |
| 0x1fe | EnableVolumeRender | the depth / fog draw gate |
| 0x200 | EnableForceY | draw variation FORCE_Y, sim TYPE 14 instead of 13 |
| 0x201 | FlowMapIndoorAttenuation | cFlowMapIndoorAttenuation |
| 0x202 | InnerRoomFix | cInnerMaskType |
| 0x203 | PreCalc | U |
| 0x204 | ForcedY | cUBO 0x26c |
| 0x208 | WorldWindMultiplier | cWorldWindParam.w |
| 0x20c | ForceCalc | U |
| 0x210 / 0x214 | OverwriteCameraRadius / CameraRadius | cReferencePosParam (area+0x214 or fluid+0x74) |
| 0x218 | EnableResetOnSwitch | sim gate B0 |
| 0x222..0x258 | EnableInterpolation, InterpolationBasePosition, InterpolationVectorDir, InterpolationDistance, TargetSigmaE, TargetScaleTexture0, TargetIntensityTexture2 | per-frame lerp (below) |

- **Values: U.** No romfs file holds these names as text (all 102185 `.zs` decompressed and searched, and the raw
  files): the getter probably hashes the name; the data behind it is not traced.
- **Per frame** `fluid_area_calc` 0x811417c0 (vtable entry, the actor's calc):
  - needs `[[g_84e5e258]+0x1e8]+0xb68` (the fluid); actor byte +0x3e8 == 1 clears itself and returns;
  - if actor byte +0x3e9 bit 0 is clear: `fluid_area_register` 0x81141960(fluid, rec), fluid+0x88 += 1, +0x3e9 = 1;
  - with EnableInterpolation: t = dot(camera pos `[g_84c9e870]+0x3f0` − BasePosition, Dir) / |Dir|, divided by
    Distance and clamped to [0, 1] (0x8114185c..0x81141920, 0x81141954); writes into the **fluid's** record k
    (= +0x3c0): +0x10 = lerp(SigmaE, TargetSigmaE), +0x98/+0x9c = lerp(ScaleTexture0), +0x104 =
    lerp(IntensityTexture2) (each target only when > 0).
- **Register** `fluid_area_register` 0x81141960 (under the mutex): for each of the 3 texture names at rec+0x78+i·0x40,
  resolves the texture (`f_80793250`) into the set `fluid+0xb40 + k·0x600 + i·0x100` (descriptor refcounts at
  `[g_84ca2d60]`, `desc_register_view` "countup"; count +0xf8 = 1); then memcpy 0x219 bytes of rec into
  `fluid+0xa0 + k·0x220` (k = rec+0x1f8, record 0 when k ≥ 4); sets fluid+8 bit 25.
- **Unregister** `fluid_area_unregister` 0x80e0ed90: clears rec+0x1ff, `fluid_area_texture_release` 0x80e0ee90 ×3,
  fluid+0x88 −= 1. `f_83b41870` copies +0x1fe → +0x1ff from +0x204 (not read further).
- **The active area** (`fluid_update` 0x8048bcb8..0x8048bd34): k = the largest record +0x1f8 (Priority) among records
  with byte +0x1ff != 0, else −1; stored at +0x90 and +0x8c. Since slot = Priority, k is also the record index.

## 4. Per frame: `fluid_update` 0x8048b8a0 (from `scene_env_procedural_update` 0x80494700 +0xc8) (C)

Gate fluid+0x30 == 1. Picks k, the grid size, the height-map params (`scene_env_height_map_params` 0x8048c5f4), then
builds the cUBO at sp+0x58 and copies 0x2c0 bytes into the view's ubo at 0x8048caa4. x28 = area record, x19 = fluid.

| cUBO | Name | Source |
|---|---|---|
| 0x0 / 0x4 / 0x8 | cResolution / cResByFluidSize / cGridNum | +0x2888 / 16.0 / [sp+0x48] |
| 0xc | cVolumeLevelAdd | area+0x30 |
| 0x10 / 0x14 | — / cVelocityDamping | pow(fluid+0x50, s9) / pow(fluid+0x54, s9) |
| 0x18 | — | fluid+0x64 · env[0x46c] + fluid+0x4c |
| 0x1c | cStepRate | s9 = 12, 28 with bit 23; 0 with +8 bit 1 |
| 0x20..0x28 / 0x30..0x38 | cMainLightColor / cMainLightDir | area+0 × `[[scene]+0x9a8]+0x178` × its +0x128..+0x130 / its +0x198..+0x1a0 |
| 0x2c / 0x3c | — | area+0x2c / fluid+0x68 |
| 0x40 / 0x48 / 0x4c | cBasePos / — / cInvEdgeDecrease | s14, s8 / s10 / 1/area+0x28 |
| 0x50..0x8f | cReferencePosParam | grid ints ×16, view+0x15e0..0x15e8, fluid+0x70, fluid+0x6c·0.5, camera deltas, area+0x214 or fluid+0x74 |
| 0x90..0x1af | cTextureParam[3] | loop 0x8048c7e0, area+0x84+i·0x40: intensity, scroll = area[0x88..]·t + area[0x90..], scale area[0x98], phases from time / area[0xa0]; stride 0x30 |
| 0x1b0 | cViewProjMtx | camera matrices |
| 0x1f0 / 0x200 | cHeightMapParam0 / 1 | height-map params |
| 0x210 | cCameraPos | s17..s19 |
| 0x220..0x23c | cInvDensityCorrection, cMaxAlpha, cBaseDensity, cScatterAnisotropy, cFluidHeight, cProbeIntensity, cProbeLuminanceMin, cDynamicLightIntensity | area+0x8..0x24 |
| 0x240 / 0x24c | cBaseColor / cViewCorrectionFactor | area+0x5c..0x64 / area+4 |
| 0x250..0x25c | cWorldWindParam | fluid+0x5c·env[0x46c]·env[0x478] / ·env[0x480], fluid+0x60·env[0x46c], area+0x208 |
| 0x260 / 0x268 / 0x26c | cCurrReferencePosWorld / cCurrBasePosY / — | float grid ints / s12 / area+0x204 |
| 0x270 / 0x27c | cEmissionColor / cFlowMapIndoorAttenuation | area+0x68 / area byte +0x201 ? g_83e60fb4 : 1 |
| 0x288 / 0x28c / 0x290 / 0x2a0 / 0x2a4 | — / cInnerMaskType / — / — / — | fluid+0x54 / area byte +0x202 / [sp+0x28]·16 / +8 bit 20 / (1.0, 0.04) |

The fluid+0x4c..+0x74 sources (damping, wind, radius) have no traced writer (U).

## 5. `pass_fluid_sim` 0x802adf20 (C)

Called from `fluid_sim_gate` 0x831f44f0 (`pass_scene_pipeline`+0x3080) when +0x30 == 1 and +8 bit 3 (cleared); the
same function stores view +0xe70 into ctx+0xa8 when ctx byte +0xa bit 1 is clear. B0 gates on +8 bits 0 / 25 / 26
and area +0x218. Groups (N/8, N/8), TYPE 2 / 3 (N/8, N/32). The variation array: 0x170-byte entries, index i = TYPE
i+1 (all 7 captured keys match); [holder+0x10] is the separate entry.

Name slots (`fluid_program_names_register` 0x80b6ad70): ubo 0 cUBO, 1..5 the force UBOs, 6 cFieldUBO, 7 cRaycastUBO,
8 Context, 9 Env; ssbo 0 LightProbeSSBO, 1 ViewProjData, 2 EnvObjData, 3 SceneShadingAnalyzeInfo, 4
ProbeReference; tex 0 cVelocity, 1 cDensity, 2 cPressure, 3 cBacktraceUV, 4 cNoise, 5 cHeightMap, 6 cProbe, 7
cShadow, 8 cZPrePass, 9 cDepth, 0xa cShadowPrePass, 0xb cVolumeFogAddition, 0xc cVolumeFogAttenuation, 0xd..0xf
cTexture0..2, 0x10 cInnerMask, 0x11 cPredictor; img 0 Velocity, 1 Density, 2 Pressure, 3..6 OutImage1..4.

1. **TYPE 10 `6f2a263d`** (bind 0x802ae5b8, dispatch 0x802ae908; [holder+0x10] instead with +8 bit 13): ubos 0..5 =
   view+0x1538, fluid+0x2348..+0x2748; tex 0 = view+0xf68, 1 = view+0x1060, 5 = ctx+0xf0 (cHeightMap), 4 = cNoise
   (the default with +8 bit 0, or bit 25 with area+0x218), d/e/f = the area texture set (0x802ae73c..0x802ae7ec);
   img 3 = view+0x218, img 4 = pair +0x530 other, img 5 = pair +0xc68 other. Reads cHeightMapParam0/1,
   cWorldWindParam, cTextureParam and the force UBOs.
2. **Projection loop**, [fluid+0x288c] times (B50..B89, check 0x802af268); +8 bit 13 takes TYPE 16..19 instead
   (B336 / B338):
   - TYPE 1 `0f3a461a` (0x802aea0c): img 0 = view+0x218, img 3 = view+0xa58, tex 0 = a temp view of +0x218;
   - TYPE 2 `45ab4d73` (0x802aee5c): img 0 = +0xa58 → pressure other;
   - TYPE 3 `a95d2355` (0x802aef7c): pressure current → other;
   - TYPE 4 `14058c1a` (0x802af09c): cUBO; img 0 = +0x218, img 2 = pressure current, velocity pair other, img 1 =
     [sp+0x68] (U).
3. B90 0x802af27c: the velocity other record is copied into view+0xf68.
4. **TYPE 11 `9273a012`** (0x802af458): cUBO; tex 0 = +0xf68, tex 1 = view+x24 (U); img 3 = pair +0x848 [sel
   +0xa48].
5. **TYPE 13 `35de103a`** (TYPE 14 when area byte +0x200 != 0; 0x802af548..0x802af580): ubos 0..5; tex
   0/1/5/4/d/e/f; tex 0x11 cPredictor = a temp view; img 0 [x27], img 1 [x23], img 3 / 4 = the other sides. Writes
   Velocity, Density, OutImage1, OutImage2.

Other variations under other flags: TYPE 15/16 (0x802b024c), 5 (0x802b042c), 15 (0x802b05b8), 17..20
(0x802b0e24..0x802b114c), 6 (0x802b1318); not followed.

## 6. `pass_fluid_depth` 0x802ad020 and `pass_fluid_fog` 0x80295650 (C)

- **Depth:** draw TYPE 2 FORCE_Y 0 (mesh `5215d3b1`, frag `4a9b89f5`; +[x10+0x28] when area byte +0x200 == 1).
  Gates +8 bit 7, bits 9 and 10, bit 12; +0x88 != 0; area +0x1fe. Its 960x540 target at view+0x15c0. ubo cUBO =
  view+0x1538, tex 1 = view+0x1250, tex 5 = ctx+0xf0. `DrawMeshTasks(0, 0x10)` (0x40 with bit 23).
- **Fog:** draw TYPE 0 FORCE_Y 0 = `128f711b` (mesh `4de96741`, frag `b9e7976b`, task `563d4c2d`); gates and
  bindings in fog.md 5. The FS reads Context, Env, ProbeReference, SceneShadingAnalyzeInfo, EnvObjData, ViewProjData,
  and cDensity, cZPrePass, cDepth, cProbe, cShadow, cShadowPrePass, cVolumeFogAddition / Attenuation, cInnerMask.

## 7. The turf's velocity (C)

`vegetation_mesh_placement` 0x808833e0 at 0x8088349c..0x808834b8: when `[[g_84c9e740]+0x1e8]+0xb68` has +0x30 == 1,
t0 = `[fluid+0x80] + 0xe70` (view 0's current velocity); else `[[g_84ca2d50]+0x18]` (the default texture). Bound in
slot 0 at 0x808836f8 (also 0x80883ca0, 0x8088409c, 0x80884564).

## 8. Gap → recipe

| Gap | State | Recipe |
|---|---|---|
| fluid object + view textures | ready | sections 1, 2 |
| cUBO | ready except the fluid+0x4c..0x74 constants and the area values | section 4; the area values are U (capture: blockdump of the cUBO, u?.0 of `6f2a263d`) |
| sim | ready except TYPE 4 img 1, TYPE 11 tex 1, TYPE 13 img 0/1 sources (U) | section 5 |
| depth + fog draws | ready | section 6 + fog.md 5 |
| turf velocity | ready | section 7 (zero velocity when no fluid) |
| area parameter values | **open** | find the vtable +0x18 getter's data (hash lookup); or read them from a capture's cUBO |
