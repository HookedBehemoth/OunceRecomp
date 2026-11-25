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
| 0x84.. + i·0x40 | IntensityTexture%d (+0x84), ScrollAddTexture%d (+0x88), ScrollInitTexture%d (+0x90), ScaleTexture%d (+0x98), PeriodTexture%d (+0xa0, 0x80ebd9e0), PhaseDiffTexture%d (+0xa4, 0x80ebdaac), phase A (+0xa8, zeroed at 0x80ebd9f4), InitPhaseTexture%d = phase B (+0xac, 0x80ebda48), StandardTexture%d (+0xb0, 0x80ebdb10) | cTextureParam[i] (`fluid_update` loop 0x8048c7e0, section 4a) |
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

- **Values: section 3a** (Deep RE 7). The "actor" is a Vfx3 **VolumeRenderer** (the renderer of a 2dVolume emitter),
  and its parameters are ordinary emitter channels, hashed.
- **Per frame** `fluid_area_calc` 0x811417c0 (vtable entry, the actor's calc):
  - needs `[[g_84e5e258]+0x1e8]+0xb68` (the fluid); actor byte +0x3e8 == 1 clears itself and returns;
  - if actor byte +0x3e9 bit 0 is clear: `fluid_area_register` 0x81141960(fluid, rec), fluid+0x88 += 1, +0x3e9 = 1;
  - with EnableInterpolation: t = dot(camera pos `[g_84c9e870]+0x3f0` − BasePosition, Dir) / |Dir|, divided by
    Distance and clamped to [0, 1] (0x8114185c..0x81141920, 0x81141954); writes into the **fluid's** record k
    (= +0x3c0): +0x10 = lerp(SigmaE, TargetSigmaE), +0x98/+0x9c = lerp(ScaleTexture0), +0x104 =
    lerp(IntensityTexture2) (each target only when > 0). The bases are the actor's copies made at read time
    (+0x414 = SigmaE at 0x80ebe430, +0x418/+0x41c = ScaleTexture0 at 0x80ebe46c, +0x420 = IntensityTexture2 at
    0x80ebe4a4), the targets actor +0x408 / +0x40c / +0x410. TargetScaleTexture0 is read with the **float** getter
    (vtable +0x18, 0x80ebe478) although the files store it as a float2; in both captures the scale stays at
    ScaleTexture0 while SigmaE and IntensityTexture2 are lerped (C, capture), so the getter does not deliver it (I:
    type mismatch) and the scale lerp is a no-op.
  - The camera position used is `[g_84c9e870]+0x3f0`; in both samples it equals the main camera's eye (t checked:
    Kokiri 0.432, Deku 0.761 → the captured cBaseDensity, section 3a).
- **Register** `fluid_area_register` 0x81141960 (under the mutex): for each of the 3 texture names at rec+0x78+i·0x40,
  resolves the texture (`f_80793250`) into the set `fluid+0xb40 + k·0x600 + i·0x100` (descriptor refcounts at
  `[g_84ca2d60]`, `desc_register_view` "countup"; count +0xf8 = 1); then memcpy 0x219 bytes of rec into
  `fluid+0xa0 + k·0x220` (k = rec+0x1f8, record 0 when k ≥ 4); sets fluid+8 bit 25.
- **Unregister** `fluid_area_unregister` 0x80e0ed90: clears rec+0x1ff, `fluid_area_texture_release` 0x80e0ee90 ×3,
  fluid+0x88 −= 1. `f_83b41870` copies +0x1fe → +0x1ff from +0x204 (not read further).
- **The active area** (`fluid_update` 0x8048bcb8..0x8048bd34): k = the largest record +0x1f8 (Priority) among records
  with byte +0x1ff != 0, else −1; stored at +0x90 and +0x8c. Since slot = Priority, k is also the record index.

## 3a. The area values: where they live, and the Kokiri / Deku tables (C, Deep RE 7)

- **The class.** `fluid_area_param_init` is slot 104 of the vtable at 0x84b3f0a0 (its start: the only code reference is
  the store in `f_80c31c10` at 0x80c31c48, the constructor, which also writes the defaults; the slot pointer is at
  0x84b3f3e0). Slot +0x18 = `f_81252f10`: it gets a prefix from `[this+0x190]`'s vtable +0x2b8 (through slot +0x2c0,
  `f_81252390`), joins `"<prefix>/<name>"` (`vfx_channel_path_join`, 0x81252f14..) and calls `[this+0x188]` vtable
  +0x18 with it. This is the Vfx3 renderer channel lookup (the same shape as `f_812557a0`, the particle renderer's;
  the emitter side `f_8126a6a0` hashes the path with `cityhash64` = FarmHash64 and looks it up). Slot +0x20 is the
  float2 getter, +0x48 the bool getter, +0x308 the texture getter (`f_812524d0` → `[this+0x190]` vtable +0x2f8).
- **The hash path** (C, data): every name of the reader matches a channel of the emitter as
  `FarmHash64("<emitter>/VolumeRenderer/<Name>")`, e.g. `Volume_Base/VolumeRenderer/SigmaE`. All the names but
  `Texture0..2` are channels; `Texture%d` resolves to the renderer's sampler table `NnVfx3SamplerTexture%d`
  (C, capture: the sim binds cTexture0 = `2dVolume_Texture_00_Density_Fi` (id 309), cTexture1 =
  `2dVolume_Texture_00_Dst` (310), cTexture2 = `2dVolume_Texture_00_Height_Fi` (311); the getter's own code is not
  read).
- **The files.** The emitter sets `Env_2DVolume_<area>` are in the resident `Effect/static.Nin_Ounce_NVN2.vsetb.byml.zs`
  (34 of them, one emitter each with a VolumeRenderer); a few more in level effect files (`EftLoc_*_2dVolume_*`). The
  ELink2 file names `Env_2DVolume_KokiriForest` and `2DVolume_InsideDekuTree` (which user spawns them is not read).
  `tools/dump/fluid_area.py <file> <eset>` prints the record of one.
- **Which one is active.** Kokiri: `Env_2DVolume_KokiriForest_00` / emitter `Volume_Base`. Deku (InsideTheDekuTree):
  `Env_2DVolume_InsideDekuTree_00` / `Volume_Main_Test01`. Both Priority 0, so k = 0. Proof: every area-sourced cUBO
  word of the two captures (u0 of `6f2a263d`, 0x124cb6a00) equals these files' values (below), including the
  interpolated ones.

| rec+ | Name | Kokiri_00 | InsideDekuTree_00 | cUBO (Kokiri / Deku capture) |
|---|---|---|---|---|
| 0x0 | MainLightIntensity | 1 | 1 | (scale of 0x20) |
| 0x4 | ViewCorrectionFactor | 0.95 | 0.95 | 0x24c 0.95 / 0.95 |
| 0x8 | DensityCorrection | 0.15 | 0.225 | 0x220 = 1/(x + 1e-5) 6.66622 / 4.44425 |
| 0xc | MaxAlpha | 0.99 | 0.99 | 0x224 0.99 / 0.99 |
| 0x10 | SigmaE (→ TargetSigmaE) | 55 → 70 | 90 → 40 | 0x228 61.477 (t 0.432) / 51.956 (t 0.761) |
| 0x14 | ScatterAnisotropy | 0.1 | 0.5 | 0x22c |
| 0x18 | FluidHeight | 100 | 90 | 0x230 |
| 0x1c / 0x20 / 0x24 | ProbeIntensity / ProbeLuminanceMin / DynamicLightIntensity | 1 / 0.01 / 1.75 | 1 / 0.05 / 1.75 | 0x234..0x23c |
| 0x28 | EdgeDecrease | 0.2 | 0.25 | 0x4c = 1/x: 5 / 4 |
| 0x2c | DensityBoostRatio | 0 | 0 | 0x2c |
| 0x30 | VolumeLevelAdd | 0.725 | 0.5 | 0xc |
| 0x34..0x58 | FootStep RadiusMult/Intensity/Radius/Frame; Shootable Intensity/Radius/Frame; Weapon Intensity/Radius/Frame | 1/10/0.3/5; 1/0.5/1; 10/2/1 | same | force UBOs (not in cUBO) |
| 0x5c | BaseColor | (0.45, 0.45, 0.45) | (0.4, 0.4, 0.4) | 0x240 |
| 0x68 | Emission | 0 | 0 | 0x270 |
| tex 0 | Intensity / ScrollAdd / ScrollInit / Scale / Period / PhaseDiff / InitPhase / Standard | 0.0015 / (0.02, −0.02) / 0 / 4.5 (target 4, no effect) / 10 / 0.25 / 0.6 / 0.175 | 0.00125 / (0.01, −0.01) / 0 / 5 (target 5) / 20 / 0.25 / 0.5 / 0.2 | 0x90.. |
| tex 1 | same | 0.012 / (0.1, −0.1) / 0 / 2 / 25 / 0.2 / 0.5 / 0 | 0.0075 / (0.05, 0.05) / 0 / 3 / 25 / 0.2 / 0.5 / 0 | 0xc0.. |
| tex 2 | same (Intensity → TargetIntensityTexture2) | 0.0016 → 0.0018 / (−0.01, 0.01) / 0 / 2 / 13 / 0.17 / 0.5 / 0.28 | 0.0065 → 0.0055 / (0.05, −0.05) / 0 / 3 / 26 / 1 / 0.2 / 0.45 | 0xf0..: intensity 0.00168636 / 0.00573913 |
| 0x1f8 | Priority | 0 | 0 | k |
| 0x1fc / 0x1fd | HighQuality / DrawModeThin | false / false | false / false | |
| 0x1fe | EnableVolumeRender | true | true | the draws run |
| 0x200 | EnableForceY | false | false | TYPE 13, FORCE_Y 0 |
| 0x201 | FlowMapIndoorAttenuation | false | false | 0x27c = 1 (true would give 0.1, g_83e60fb4) |
| 0x202 | InnerRoomFix | false | false | 0x28c = 0 |
| 0x203 | PreCalc | true | true | |
| 0x204 | ForcedY | 0 | 0 | 0x26c |
| 0x208 | WorldWindMultiplier | 1 | 1 | 0x25c |
| 0x20c | ForceCalc | 0 | 0 | |
| 0x210 / 0x214 | OverwriteCameraRadius / CameraRadius | true / 1.25 | false / 2 | 0x8c = 1.25 / fluid+0x74 = 2 |
| 0x218 | EnableResetOnSwitch | true | true | reset on the first frame (section 5a) |
| actor | EnableInterpolation, BasePosition, VectorDir, Distance | true, (22.2, 11.41, 0.39), (0.7049, 0.0322, −0.7086), 31 | true, (0, 46, 0), (0, 1, 0), 74 | t (section 3) |

## 4. Per frame: `fluid_update` 0x8048b8a0 (from `scene_env_procedural_update` 0x80494700 +0xc8) (C)

Gate fluid+0x30 == 1. Picks k, the grid size, the height-map params (`scene_env_height_map_params` 0x8048c5f4), then
builds the cUBO at sp+0x58 and copies 0x2c0 bytes into the view's ubo at 0x8048caa4. x28 = area record, x19 = fluid.

| cUBO | Name | Source |
|---|---|---|
| 0x0 / 0x4 / 0x8 | cResolution / cResByFluidSize / cGridNum | +0x2888 / 16.0 / [sp+0x48] |
| 0xc | cVolumeLevelAdd | area+0x30 |
| 0x10 / 0x14 | — / cVelocityDamping | pow(fluid+0x50, cStepRate) / pow(fluid+0x54, cStepRate) (0x8048c548, 0x8048c558): sqrt(0.995) = 0.997497 in both captures |
| 0x18 | — | fluid+0x64 · env[0x46c] + fluid+0x4c (0x8048ca4c); env = `[g_84c9e870]`, +0x46c the world wind strength (Kokiri 0.7785, Deku 0.902 from the captured words) |
| 0x1c | cStepRate | frame-time record +0 × 0.5 (`ldr s9, [x24]` 0x8048bad8, `fmul s9, s9, s13` 0x8048bcc8, s13 = 0.5; stored 0x8048c724); 0 with +8 bit 1 (0x8048c468). The record is `[g_84c9e890]+0x20` (+0x30·core on a worker). 0.5 in both captures. **Correction:** the 12 / 28 (bit 23) of 0x8048b918 is not cStepRate: it is how far ahead of the camera the grid centre sits (centre = camera + forward·12, 0x8048b9e8 / 0x8048b9f0) |
| 0x20..0x28 / 0x30..0x38 | cMainLightColor / cMainLightDir | area+0 × `[[scene]+0x9a8]+0x178` × its +0x128..+0x130 / its +0x198..+0x1a0 |
| 0x2c / 0x3c | — | area+0x2c / fluid+0x68 |
| 0x40 / 0x48 / 0x4c | cBasePos / — / cInvEdgeDecrease | s14, s8 / s10 / 1/area+0x28 |
| 0x50..0x8f | cReferencePosParam | grid ints ×16, view+0x15e0..0x15e8, fluid+0x70, fluid+0x6c·0.5, camera deltas, area+0x214 or fluid+0x74 |
| 0x90..0x1af | cTextureParam[3] | loop 0x8048c7e0, stride 0x30 (section 4a) |
| 0x1b0 | cViewProjMtx | camera matrices |
| 0x1f0 / 0x200 | cHeightMapParam0 / 1 | height-map params |
| 0x210 | cCameraPos | s17..s19 |
| 0x220..0x23c | cInvDensityCorrection, cMaxAlpha, cBaseDensity, cScatterAnisotropy, cFluidHeight, cProbeIntensity, cProbeLuminanceMin, cDynamicLightIntensity | area+0x8..0x24 |
| 0x240 / 0x24c | cBaseColor / cViewCorrectionFactor | area+0x5c..0x64 / area+4 |
| 0x250..0x25c | cWorldWindParam | fluid+0x5c·env[0x46c]·env[0x478] / ·env[0x480], fluid+0x60·env[0x46c], area+0x208 |
| 0x260 / 0x268 / 0x26c | cCurrReferencePosWorld / cCurrBasePosY / — | float grid ints / s12 / area+0x204 |
| 0x270 / 0x27c | cEmissionColor / cFlowMapIndoorAttenuation | area+0x68 / area byte +0x201 ? g_83e60fb4 : 1 |
| 0x288 / 0x28c / 0x290 / 0x2a0 / 0x2a4 | — / cInnerMaskType / — / — / — | fluid+0x54 / area byte +0x202 / [sp+0x28]·16 / +8 bit 20 / (1.0, 0.04) |

**The fluid+0x4c..+0x78 constants** (C): written once by `fluid_ctor` (0x80ec6c40..0x80ec6c7c) and by nothing else
found; every one matches both captures.

| fluid+ | Value | Use |
|---|---|---|
| 0x4c | 0.04 | cUBO 0x18 base |
| 0x50 / 0x54 / 0x58 | 0.995 / 0.995 / 0 | cUBO 0x10 / 0x14 (pow), 0x288 (0.995) |
| 0x5c / 0x60 / 0x64 | 0.0005 / 0.2 / 0.005 | cWorldWindParam.xz scale, .y scale, cUBO 0x18 scale |
| 0x68 | 1.0 | cUBO 0x3c |
| 0x6c / 0x70 | 1.0 / 0 | cUBO 0x7c (= ·0.5), 0x78 |
| 0x74 | 2.0 | cUBO 0x8c unless OverwriteCameraRadius |

**Time.** `view+0x15e8` += the frame-time record +8 (dt, seconds) at 0x8048bbc8..0x8048bbd0, every update; only
`fluid_update` writes it (`re field 0x15e8`), so it is the seconds since the view record was made (I: its memory
starts at 0). cUBO 0x74 = time; 0x290 = 16·dt (0x8048c9f4; with +8 bit 22 also × (0.5 + 0.5·sin(+0x15ec·k)), not
set in the samples). Captures: time 18.6199 (Kokiri), 18.9857 (Deku); dt = 1/60 (0x290 = 0.266667).

## 4a. cTextureParam[i] and the phase state (C, 0x8048c7e0..0x8048c86c, 0x8048cd68..0x8048cdf8)

Per texture i (R = area record + i·0x40, E = cUBO 0x90 + i·0x30, time T = view+0x15e8 after this frame's add,
T0 = the value before it, s15 at 0x8048baf0):

| E+ | Value |
|---|---|
| 0x0 | R+0x84 Intensity (for i = 2 after the interpolation) |
| 0x4 | w = 1 − \|1 − 2·frac(T / R+0xa0)\| (triangle, 0x8048c844..0x8048c85c) |
| 0x8 | R+0xb0 Standard |
| 0xc, 0x28, 0x2c | 0 (the block is memset at 0x8048c528) |
| 0x10 / 0x14 | R+0x88·T + R+0x90, R+0x8c·T + R+0x94 (scroll) |
| 0x18 / 0x1c | R+0x98 / R+0x9c (scale) |
| 0x20 / 0x24 | phase A = R+0xa8, phase B = R+0xac |

The phases are state in the fluid's record: f = frac(T/P), f0 = frac(T0/P). If f < f0 (the period wrapped):
A = frac(A − 1 + r) (B134); else if f0 ≤ 0.5 < f: B = frac(B − 1 + r) (B133); r ∈ [1, 2) from the xorshift128 at
`[g_84c9df08]` (`mov w12, #0x3f800000; bfxil w12, w13, #9, #23`). So A starts at 0 and is redrawn at each wrap, B starts
at InitPhase and is redrawn at each half period, each when its weight is (I) zero. PhaseDiffTexture is not read here.
Checked on both captures: Deku tex 1 (period 25, T 18.99 < 25) still has A = 0; every wrapped one has a random value.

## 4b. The ping-pong flips (C, 0x8048bdbc..0x8048bdec)

Every update: sel +0xe68 (density pair +0xc68), +0x730 (pair +0x530), +0x208 (velocity pair +0x8) := 1 − sel. Then
view +0x1060 := pair +0x530 current (0x8048bdf0..0x8048be44). +8 bit 3 (run the sim) is set on every update that
reaches the cUBO copy (0x8048cb10..0x8048cb64), so the sim runs once per frame. +8 bit 25 (reset) is set when the
active area changes (0x8048cf78, B151) or by `fluid_area_register`.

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

**The bindings in the Kokiri capture (C, capture; the view record offsets by allocation order, I).** The view
textures are allocated in `fluid_init`'s call order (0x809e740c..0x809e7708: +0x8, +0x530, +0x848, +0xc8, +0x5f0,
+0x908, +0x218, +0x740, RG16F +0x320, +0x3e0, +0xa58, R16F +0xb60, +0xc68, +0xd28), and the captured addresses
step exactly so (0x12aa70000 + 0x200000 each for RGBA16F, 0x100000 for RG16F), which gives: id 853 = +0x8, 854 =
+0x530, 855 = +0x848, 856 = +0xc8, 13476 = +0x5f0, 13462 = +0x218, RG 0x12ba7.. = +0x320, 0x12bb7.. = +0x3e0,
0x12bc7.. = +0xa58, 865 = +0xc68, 13477 = +0xd28.

| Dispatch | Reads | Writes |
|---|---|---|
| TYPE 10 `6f2a263d` 64×64 | cHeightMap (scene height map, id 2047), cVelocity = +0x8 (853), cNoise (4271, 128² R8), cTexture1 Dst (310) | +0x218 (img 3) |
| TYPE 1 `0f3a461a` 64×64 | +0x218 | +0xa58 (divergence) |
| TYPE 2 `45ab4d73` 64×16 | +0xa58 | +0x3e0 |
| TYPE 3 `a95d2355` 64×16 | +0x3e0 | +0x320 |
| TYPE 4 `14058c1a` 64×64 | img +0x218, +0x320 (pressure), **img 1 = +0x530 current** (854; was U) | +0xc8 (velocity other) |
| TYPE 11 `9273a012` 64×64 | cVelocity +0xc8 (856), **tex 1 = +0x530 current** (854; was U) | +0x848 |
| TYPE 13 `35de103a` 64×64 | cHeightMap, cVelocity +0xc8, cNoise, cTexture0 Density_Fi (309), cTexture2 Height_Fi (311), cPredictor = +0x848 (855), img 0 = +0x848 | img 3 / 4 (the log line is cut here) |

**TYPE 13's images, from the code** (0x802afaf4..0x802afc08, `texview_mip_chain_register` in slot order): img 0 =
x27 = pair +0x848 side `[sp+0x28]` (0x802af430), img 1 = x23 = pair +0x530 **current** (0x802ae1c8; +0x740 on a reset,
0x802b03e8), img 3 = pair +0x530 other, img 4 = pair +0xc68 other. The IR reads img 0 (`ImageRead c0[0x88]` at the
own texel) and img 1 (`c0[0x90]`, at back-traced texels: the advected previous state), and writes two images
(`c0[0x98]`, `c0[0xa0]`) = img 3 / 4. So **pair +0x530 is the persistent fog state** (advected, injected, decayed),
and pair +0xc68 (the draws' cDensity) is derived from it each step.

## 5a. Reset, history, and what the zoo must reproduce (C unless marked)

- **Reset.** On a frame with +8 bit 0, or bit 25 with (bit 26 or area +0x218), or bit 26 (0x802ae1a0..0x802ae1ac,
  0x802b03d4): cVelocity (view+0xf68) = the velocity pair's *other* side and view+0x1060 / TYPE 13 img 1 = **+0x740**
  instead of pair +0x530 current (0x802b03e0..0x802b03e8). +0x740 is created in `fluid_init` (0x809e75ac) and no traced
  dispatch writes it, so the state restarts from its contents (I: zero; the zoo should clear it). Bits 0 and 25 are
  cleared at 0x802afeb8..0x802afec0, after TYPE 13, so a reset lasts one frame. `fluid_area_register` sets bit 25 and
  both sample areas have EnableResetOnSwitch, so the first frame after the area registers is a reset.
- **+0x740.** `re field 0x740` finds only `fluid_init`'s address computation besides the reset bind; no dispatch or
  copy writes it. Its contents are whatever the texture memory holds at creation (U: whether the allocator clears it;
  the zoo clears it, a labelled assumption).
- **The decay, per channel** (C, IR of `35de103a233e6361`, the four state outputs %2069 x, %2061 y, %2065 z, %2052 w):
  `x' = (inj_x · %1698 + MacCormack(x)) · exp2(c3[0x1c] · −0.0740006) · c3[0x14]` (injection from cTexture0
  Density_Fi, `tex[c0[0x70]]`, c3[0x90..0x98]); `w' = MacCormack(w) · exp2(c3[0x1c] · −0.04394331) · c3[0x14]`;
  **y and z have no exp2**: `y' = (inj_y + MacCormack(y)) · c3[0x14]`, same for z (injection from cTexture2 Height_Fi,
  `tex[c0[0x78]]`, c3[0xf0..]). (Correction: Deep RE 7's first pass said xyz share k.) The force loop over c4
  (footsteps etc.) follows; with no force entries the values pass through (I: the Phis at the writes). Per step at
  cStepRate 0.5: x ×0.9722 (τ ≈ 35 steps), w ×0.9825 (τ ≈ 57), **y, z ×0.997497 (τ ≈ 400 steps, 6.7 s)**.
- **The velocity** (C, IR of `6f2a263dfafb02fe`, %496..%738 and the write at its last line): TYPE 10 back-traces the
  previous cVelocity in three steps (weights 2/9, 3/9, 4/9 of cStepRate: RK3), then
  `v' = (sat(min(1 − 4h, h + 3)) · v_adv + (lerp(Dst(phase B), Dst(phase A), c3[0xc4]) − c3[0xc8]) · (1 + c3[0x258])
  · c3[0xc0] · mask) · c3[0x14]` (h a height-map difference along the step), then the force loops (c6, c7), then
  `+ c3[0x25c] · c3[0x250 / 0x254]` (the world wind) and a clamp to length 10. So the velocity decays ×0.997497 per
  step on flat ground (τ ≈ 400 steps), driven by the wind and the cTexture1 (Dst) injection.
- **So the visible state depends on about the last 1000+ steps** (y, z and the velocity: 0.997497^1117 ≈ 6%), i.e.
  most of the game's run from the reset at area registration to the capture.
- **The phases cannot be reproduced from code.** The RNG at `[g_84c9df08]` is the game's one global sead xorshift128
  (322 code references: UI animation, actors, ...). It is created and seeded once in `f_809ddfc0` (called from
  `sead_heap_mgr_init` at 0x809ddf94) by `sead_random_init_tick` 0x80fd7080: seed = `nn::os::GetSystemTick()`,
  w_i = (w_{i−1} ^ w_{i−1} >> 30) · 0x6c078965 + i. The boot tick, and every other draw from the same generator before
  the fluid's, decide the phases. Each phase is redrawn only while its sample has weight 0 (A at a wrap, B at the half
  period), but the old value was in use until then, and y / z / velocity remember ~400 steps. Example: Kokiri
  cTexture2 (period 13) redrew A at T = 13.0, 337 steps before the capture; 0.9975^337 ≈ 43% of what was injected
  with the old A is still in y / z.
- **What the zoo must do (STOPGAP, labelled):** the area values, constants, cUBO and dispatches are exact from code;
  the random phase history (and the camera history, below) are not. For a still sample the zoo takes **the fluid
  state from the capture**: pair +0x530 current (the persistent state; capture ids 854 / 13476 by side), the velocity
  pair +0x8 / +0xc8 (853 / 856) and the cUBO phase words, then runs the frame's 7 dispatches and the draws. The
  code-only fallback (reset to zero, n = round(T/dt) steps with the captured phases and a static camera) is exact for
  x and w (τ ≤ 57 steps; no phase event in the last 217 steps, true in both samples) but not for y, z and the
  velocity.
- **Grid recentring**: read in full in section 5b (Deep RE 9; it corrects the Deep RE 7 note that bit 14 leads to
  0x8048ce54: it is the other way round). The captured ref deltas (cUBO 0x50 / 0x54) are 0, so the grid did not move
  at the captured frame; whether it moved in the last ~400 steps is FL1. The zoo assumes a static camera at the
  sample eye.

## 5b. Determinism: every RNG draw, the patch point, time and camera inputs (C unless marked, Deep RE 9)

The user's plan: in capture mode a fixed tick and a fixed 1/60 step, the fluid's phase draws on their own xorshift128
with a known seed, the fluid view record's creation logged, and the zoo running the same steps.

**Every RNG draw of the fluid chain.** `fluid_update` is the only fluid function that touches the global RNG: `re fn`
of `pass_fluid_sim`, `fluid_sim_gate`, `pass_fluid_depth`, `pass_fluid_fog`, `fluid_area_calc`,
`fluid_area_register`, `fluid_area_param_init`, `fluid_init`, `fluid_ctor`, `fluid_area_ctor` and of fluid_update's
callees (`scene_env_height_map_params`, f_8035a0f0, f_80bec0b0, f_80839480, f_8048f450, f_8113f450, depth 3) has no
reference to 0x84c9df08 / 0x84e9f788, `sead_random_*` or GetSystemTick. In `fluid_update` the generator is **inlined**
(no call), at exactly two places, both inside the cTextureParam loop (0x8048c7e0..0x8048c86c, i = 0, 1, 2 in order,
area record R = x28 + i·0x40):

| Draw | Address | Condition (f = frac(T/P), f0 = frac(T0/P), P = R+0xa0) | Computes |
|---|---|---|---|
| A | 0x8048cdbc..0x8048ce04 | `fcmp s4, s5; b.mi` at 0x8048c82c..0x8048c830: f < f0 (the period wrapped this frame) | A = frac(A − 1 + r) into R+0xa8 |
| B | 0x8048cd68..0x8048cdb4 | else `fcmp s5, s1; fccmp s4, s1, #4, ls; b.gt` at 0x8048c834..0x8048c83c: f0 ≤ 0.5 < f | B = frac(B − 1 + r) into R+0xac |

At most one draw per texture per update, so 0..3 draws per update, in texture order. Each draw: `ldr x12, [x10]` (the
generator object), the four words w0..w3 at [x12] (ldp at +0 / +8), `t = w0 ^ (w0 << 11)`, new words (w1, w2, w3,
`w3 ^ (w3 >> 19) ^ t ^ (t >> 8)`) stored back (stp at +0 / +8), r = the float with bits `0x3f800000 | (new w3 >> 9)`
(`bfxil` at 0x8048cda0 / 0x8048cdf0), so r ∈ [1, 2); −1 is s2 (`fmov s2, #-1.0` at 0x8048c7c0; the 1.0 loaded at
0x8048c68c is overwritten). The draws' state at R+0xa8 / +0xac is the fluid's area record (the copy made by
`fluid_area_register`), so a re-registration resets A to 0 and B to InitPhase (the 0x219-byte copy).

**The generator.** 0x84c9df08 is a pointer slot holding **0x84e9f788** (C, image word), the global `sead::Random*`
variable that `sead_random_global_create` 0x809ddfc0 fills (heap 0x30 bytes; the state is the object's first 16 bytes,
seeded by `sead_random_init_tick` 0x80fd7080: s = (u32)GetSystemTick, w0 = (s ^ s >> 30)·0x6c078965 + 1, w_i =
(w_{i−1} ^ w_{i−1} >> 30)·0x6c078965 + (i+1), 0x80fd7098..0x80fd70d4, 32-bit arithmetic).

**The patch point (one instruction).** `0x8048c7cc  f947854a  ldr x10, [x10, #0xf08]` loads the slot address
0x84e9f788 into x10 once per update, before the loop; the two draws are the only users of x10 until it is rewritten at
0x8048c9bc (C, every x10 reference of `re fn fluid_update` between 0x8048c7cc and 0x8048c9bc is the two `ldr x12, [x10]`).
So `PATCH_AT(0x8048c7cc, word(0xf947854a), instead, x10, fluid_phase_rng, ...)` returning the address of a host
variable that holds the address of a private 16-byte state (guest pointers are host pointers here: runtime/hos.h
`GP` is the identity) redirects exactly the fluid's phase draws and nothing else; returning `IMG64(0x84c9df08)` keeps
the game's behaviour outside capture mode. At that instruction x19 = the fluid object, x23 = the view record (T at
+0x15e8, already advanced this update), x28 = the active area record, x20 = fluid + 0x2000 (all C: 0x8048b99c,
0x8048bd70, 0x8048bae4). Seeding the private state with `sead_random_init_tick`'s expansion of a known u32 makes it
the same generator as the game's.

How it would be written (not written: RE only): in a games/oot/patches file, as frame_counters.c / hooks.c do it
(`PATCH_AT(pc, word(W), instead|after, <result reg>, fn, operands...) { body }`, runtime/patch.h). The body returns
`(uint64_t)&slot` where `static uint64_t slot = (uint64_t)state; static uint32_t state[4]` is seeded once (capture mode)
or returns the game's value. The view-record pointer is an operand `as(x23, view)` to log T and the update count. The
capture-mode switch itself (fixed tick through `hos_tick_read`, `input.fixed_step`) is runtime-side.

**The frame to log: the view record's creation.** `fluid_init` 0x809e72e0 calls `f_80ec7530` (0x809e739c, labelled
`fluid_views_create`): allocate count × 0x1600, then `fluid_view_ctor` 0x80ec75e0 on each, which zeroes +0x15c0..
+0x15fc (0x80ec78d4..0x80ec78f8), so **T (+0x15e8) starts at 0** (C; it was I in section 4), as do the grid ints
+0x15e0 / +0x15e4 and the previous centre +0x15d4..+0x15dc. `fluid_init` is called once, from
`texdata_model_procedural` 0x80ddab00 (from f_80dd9190). T then grows only in updates that pass the gates (fluid
+0x30 == 1 and the camera "Main" found, 0x8048b964 / 0x8048b968); every such update runs to the single exit through
T += dt (0x8048bba8), the phase loop, the cUBO copy and bit 3 (C: the only `ret` is B106, reached from B0 / B1 before
the T add and from B105 at the end). So the patch's own call count at 0x8048c7cc equals the number of T additions,
and the zoo's n is that count.

**dt and cStepRate.** Both come from the frame-time record of the running core: `[g_84c9e890]` + 0x20, or + 0x20 +
0x30·core when `[g_84c9e890]+0x1c4 != 0` and the thread is a job worker (TLS record +0xd0 == 0x10, its id in the list
at `[g_84c9dc40]+0x80`) and core < 6 (0x8048ba24..0x8048bad0 for +0, 0x8048baf4..0x8048bba0 for +8). +8 = dt (added to
T), +0 × 0.5 = cStepRate (0x8048bad8, 0x8048bcc8). **The writer** (C, Deep RE 10) is `frame_seconds_from_ratio`
0x83b6e300, called from `module_calc` (0x80706dd8) with ratio = ((`[mod+0x24f]` & 1) ? 30 : 60) / `[mod+0x2c8]`
(0x80706c98..0x80706cc4): record +0 = ratio·T[0x1c0]·(the time-scale slot), **+8 = that·(1/60 f32)**; per core k the
same at +0x20+0x30k with slot `(T[0x1c4] >> 4k) & 0xf` (0x83b6e500..0x83b6e5bc). With the runtime's
input.fixed_step = 60, `[mod+0x2c8]` = 60 and the ratio is exactly 1.0, so **dt = 1/60 f32 and cStepRate = 0.5
exactly** (the time-scale slots' defaults are not read, U; the captures' cStepRate 0.5 shows them at 1).

**The camera and the grid.** f_8035a0f0(`[g_84c9e888]`, "Main") (0x8048b964) returns the camera; with c = its +8:
eye (s5, s6, s7) = c+0x38..+0x40, the second point c+0x44..+0x4c; d = that point − eye (3D), normalised (0 when |d| ≤
g_83e604ac); the grid centre is (eye.x + 12·d.x, eye.z + 12·d.z) (28 with +8 bit 23) (0x8048b9a0..0x8048b9f0). The
centre's y is not the camera's: s12 = `[env]+0x450 + 4` unless the word at +0x450 is the NaN 0x7fc00000, else
`[env]+0x3a8 + 4` (env = `[g_84c9e870]`, 0x8048b930..0x8048b948; I: a player / focus position). Every update stores the
centre at view +0x15d4 / +0x15d8 / +0x15dc and the grid ints floor(centre) − 16 (32 with bit 23) at +0x15e0 / +0x15e4
(0x8048ba0c..0x8048bc60), after copying the previous +0x15c8 / +0x15d0 to +0x15f0 / +0x15f8 (0x8048bbac, 0x8048bbc4).

**Recentring (bit 14 and the rebase), corrected.** s0 = dx² + dz² of the centre since the previous update (0x8048bcc4;
dx, dz = previous − new), s1 = cStepRate² (0x8048bd48). At 0x8048bd74..0x8048bda8 and 0x8048ce30..0x8048ce50:
- s0 < s1 (moved less than cStepRate): bit 14 **set**, no rebase;
- else if `[env]+0x2fc` bit 9 is set now: bit 14 clear, **rebase**;
- else: bit 14 = (byte fluid+0x2894 == 0); rebase iff that byte's bit 0 is set. fluid+0x2894 is the previous update's
  `[env]+0x2fc` bit 9 (stored at 0x8048c438 from [sp+4] >> 9).
- Rebase (sp+0x44 = 1, 0x8048ce88): the cUBO grid ints are the new ones (+0x15e0 / +0x15e4, else the previous ones
  kept at sp+0x50), +0x15f0 / +0x15f8 get this update's +0x15c8 / +0x15d0, and the draws' cDensity view (+0x1250)
  takes the **other** side of pair +0xc68 (B148 0x8048cf60: 1 − sel). I: env +0x2fc bit 9 marks a camera cut.
- Bit 14's only reader is `fluid_sim_gate` 0x831f4514: set, it calls f_834bbe40(scene+0x13d0, …) (a query / marker
  through g_84d68168, not read further) and then the sim; clear, it clears bits 3 and 14 (0x831f45c4) and runs the
  sim. **The sim runs the same either way**; bit 14 does not change the image.
- For a static camera: the first update moves from (0, 0) (ctor zeros), so it follows the byte +0x2894 branch; from
  the second update on, s0 = 0 < s1: no rebase. Moving cameras need the per-frame centre (log cUBO 0x260 / view
  +0x15d4..).

**Other per-frame inputs a deterministic run needs** (from `fluid_update`): the world wind `[env]` +0x46c / +0x478 /
+0x480 (cUBO 0x18, 0x250..0x25c; **writer not found**: `re field 0x46c` lists 119 functions, none storing through
`[g_84c9e870]`; U whether it varies with time or randomly), the main light `[[scene]+0x9a8]`, the camera matrices
(`[a2+0x18]` +0x108.., +0x1a8..), the height map, the force UBOs (footsteps of actors), and +8 bit 22's sine
(`view+0x15ec` += dt, not set in the samples). A capture that logs, per update, T, the update count, cUBO 0x18 /
0x250..0x25c / 0x260 and the three phase pairs would let the zoo replay them.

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
| cUBO | **ready** | sections 4, 4a (fluid constants from the ctor; area values 3a) |
| sim | **ready**; its history is not | section 5 (all bindings); 5a: the phases come from the tick-seeded global RNG, so y / z / velocity (τ ≈ 400 steps) need the captured state (STOPGAP) |
| depth + fog draws | ready | section 6 + fog.md 5 |
| turf velocity | ready | section 7 (zero velocity when no fluid) |
| area parameter values | **ready** | section 3a; `tools/dump/fluid_area.py` |
| inputs from other systems | needed | the scene height map (ctx+0xf0, cHeightMapParam0/1), cNoise (`texdata_noise_gradient`), the main light (`[[scene]+0x9a8]`), the world wind (`[g_84c9e870]` +0x46c / +0x478 / +0x480), the camera matrices; sample values in the captured cUBO |
| which ELink user spawns the area eset | open (not needed for the samples) | the ELink2 user whose asset is `Env_2DVolume_KokiriForest_00` / `_InsideDekuTree_00` |
