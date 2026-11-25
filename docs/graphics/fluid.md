# Fluid (2D volume) simulation

The fluid is a 2D Eulerian fluid on a 512² (or 1024²) grid around the camera. It produces two things:

- the Deku and Kokiri ground fog, drawn as a height-field volume by mesh shaders;
- the turf's `cFluidSimulationVelocity` input.

The zoo does not implement it yet. It binds zero velocity to the turf and skips the fluid fog draw. This page is the
recipe to write it. The fog side (the target pair it draws into and the gates in `pass_fog_water`) is in
[fog.md](fog.md) "The fluid fog".

Marks: C = read in the listing at the cited address; I = inferred; U = unknown.

## Inputs and where they come from

| Input | Source | Mark |
|---|---|---|
| Area values (one record per active area) | The `VolumeRenderer` channels of the `Env_2DVolume_<area>` emitter set in `Effect/static.Nin_Ounce_NVN2.vsetb.byml.zs`. Print one with `tools/dump/fluid_area.py <file> <eset>`. | C |
| Fluid constants | `fluid_ctor` 0x80ec6bc0, table in [The fluid object](#the-fluid-object) | C |
| Area textures cTexture0..2 | The emitter's sampler table `NnVfx3SamplerTexture0..2`. Kokiri: `2dVolume_Texture_00_Density_Fi`, `_Dst`, `_Height_Fi`. | C (capture) |
| cNoise | `texdata_noise_gradient_ctor`, made in `fluid_init` | C |
| cHeightMap, cHeightMapParam0/1 | The scene height map (ctx+0xf0) and `scene_env_height_map_params` 0x8048c5f4 | C |
| Main light | `[[scene]+0x9a8]` +0x178 (scale), +0x128..+0x130 (colour), +0x198..+0x1a0 (direction) | C |
| World wind | env = `[g_84c9e870]`: +0x46c strength, +0x478 / +0x480 direction. Kokiri 0.7785, Deku 0.902. | C read; writer U |
| Camera | `f_8035a0f0([g_84c9e888], "Main")`; c = its +8: eye c+0x38..+0x40, look point c+0x44..+0x4c | C |
| Interpolation camera | `[g_84c9e870]+0x3f0`; equals the main eye in both samples | C |
| dt, step rate | Frame-time record, see [Time](#time-and-step-rate) | C |
| Phase random draws | The global sead xorshift128, see [Determinism](#determinism-and-the-capture-patch) | C |

## The fluid object

`texdata_model_procedural` 0x80ddab00 creates it at 0x80ddb514..0x80ddb544:

1. Allocate 0x28a8 bytes and call `fluid_ctor` 0x80ec6bc0 (vtable `g_84baa238`).
2. Store the pointer at `[scene+0xb68]`.
3. Call `fluid_init` 0x809e72e0(fluid, heap, 0, view count `[x20+0x130]`, the shader archive).

N (the grid size) is 0x200, or 0x400 when +8 bit 23 is set (0x8048b908..0x8048b91c). Every user checks byte +0x30 == 1
(enabled).

| Offset | Contents |
|---|---|
| +8 | Flags. Bit 1: cStepRate 0. Bit 3: run the sim this frame. Bits 6, 7, 9, 10, 12: draw gates. Bit 13: alternate TYPE 16..19 loop. Bit 14: see [Grid recentring](#grid-recentring). Bit 20: cUBO 0x2a0. Bit 22: time sine. Bit 23: 1024² grid. Bit 25: reset. |
| +0x10 | Area mutex |
| +0x38 / +0x40 | Sim / draw program holders: `eularian_fluid_simulation`, `eularian_fluid_simulation_draw` in `AglShader.sharcb` |
| +0x78 / +0x80 | View count / view records (0x1600 bytes each) |
| +0x88 | Registered-area count. `pass_fluid_fog` and `pass_fluid_depth` need it != 0. |
| +0x8c / +0x90 | Active area index k |
| +0xa0 + k·0x220 | Area records ×4 |
| +0xb40 + k·0x600 | Area texture sets ×4: three 0x100-byte descriptors (+0, +0x100, +0x200) → cTexture0..2 |
| +0x2348 .. +0x2748 (step 0x100) | UBO objects cConstantVelocityUBO, cRadialVelocityUBO, cFootStepUBO, cBlurUBO, cObstacleUBO |
| +0x2880 | Noise holder; +0xf8 = cNoise |
| +0x2888 / +0x288c / +0x2890 | N / projection loop count (ctor: 1) / height-map id |
| +0x2894 | Previous update's env +0x2fc bit 9 |
| +0x2898, byte +0x289c | Override area index, used instead of +0x8c when the byte is set |

The constants are written only by `fluid_ctor` (0x80ec6c40..0x80ec6c7c). Both captures match them.

| fluid+ | Value | Use |
|---|---|---|
| 0x4c | 0.04 | cUBO 0x18 base |
| 0x50 / 0x54 / 0x58 | 0.995 / 0.995 / 0 | cUBO 0x10 / 0x14 (as pow), 0x288 |
| 0x5c / 0x60 / 0x64 | 0.0005 / 0.2 / 0.005 | cWorldWindParam.xz scale, .y scale, cUBO 0x18 scale |
| 0x68 | 1.0 | cUBO 0x3c |
| 0x6c / 0x70 | 1.0 / 0 | cUBO 0x7c (·0.5), 0x78 |
| 0x74 | 2.0 | cUBO 0x8c unless OverwriteCameraRadius |

### View record

`fluid_init` makes each view record at `[fluid+0x80] + view·0x1600` through `fluid_views_create` 0x80ec7530 and
`fluid_view_ctor` 0x80ec75e0. The ctor zeroes +0x15c0..+0x15fc, so time, grid ints and the previous centre start at 0.

Textures are 0xc0-byte records from `gfx_texture_info_init` 0x809e9140. Formats: 0x2c → RGBA16F, 0x19 → RG16F,
9 → R16F. A pair has a selector int: current = base + sel·0xc0, other = base − sel·0xc0 + 0xc0.

| Offset | Format | Use |
|---|---|---|
| +0x8 / +0xc8, sel +0x208 | RGBA16F N² pair | Velocity |
| +0x218 | RGBA16F | Temporary velocity |
| +0x320 / +0x3e0, sel +0x520 | RG16F pair | Pressure |
| +0x530 / +0x5f0, sel +0x730 | RGBA16F pair | **Persistent fog state** (advected, injected, decayed) |
| +0x740 | RGBA16F | Reset source for the fog state; nothing writes it (I: zero; clear it) |
| +0x848 / +0x908, sel +0xa48 | RGBA16F pair | TYPE 11 output (predictor) |
| +0xa58 | RG16F | Divergence |
| +0xb60 | R16F 256² | U |
| +0xc68 / +0xd28, sel +0xe68 | RGBA16F pair | Density (the draws' cDensity) |

`fluid_init` allocates them in this order (0x809e740c..0x809e7708): +0x8, +0x530, +0x848, +0xc8, +0x5f0, +0x908,
+0x218, +0x740, +0x320, +0x3e0, +0xa58, +0xb60, +0xc68, +0xd28. Kokiri capture ids by the same order: 853 = +0x8,
854 = +0x530, 855 = +0x848, 856 = +0xc8, 13476 = +0x5f0, 13462 = +0x218, 865 = +0xc68, 13477 = +0xd28.

| Offset | Contents |
|---|---|
| +0xe70 | Velocity current view → `cFluidSimulationVelocity` |
| +0xf68 | Sim cVelocity view |
| +0x1060 | Fog state view (pair +0x530) |
| +0x1158 / +0x1250 | Density views; +0x1250 is the draws' cDensity |
| +0x1538 | cUBO object (one 0x2c0-byte member) |
| +0x15c0 | Fluid-depth target, 960×540 |
| +0x15c8 / +0x15d0 | Centre kept for recentring; copied to +0x15f0 / +0x15f8 |
| +0x15d4..+0x15dc | Grid centre |
| +0x15e0 / +0x15e4 | Grid ints |
| +0x15e8 | Time T (seconds) |
| +0x15ec | Sine time (bit 22) |

## Areas

An area is a Vfx3 VolumeRenderer, the renderer of a 2dVolume emitter. Its parameters are emitter channels.

- **Reader.** `fluid_area_param_init` 0x80ebd5d0 (slot 104 of vtable 0x84b3f0a0; ctor `f_80c31c10`) reads each name
  through the vtable +0x18 getter `f_81252f10`. It looks up `FarmHash64("<emitter>/VolumeRenderer/<Name>")`, for example
  `Volume_Base/VolumeRenderer/SigmaE`. Slot +0x20 is the float2 getter, +0x48 the bool getter, +0x308 the texture
  getter.
- **Record.** rec = actor+0x1c8 (0x220 bytes); slot = rec+0x1f8 (Priority).
- **Active sets.** Kokiri: `Env_2DVolume_KokiriForest_00`, emitter `Volume_Base`. Deku: `Env_2DVolume_InsideDekuTree_00`,
  emitter `Volume_Main_Test01`. Both have Priority 0, so k = 0. Every area word of both captured cUBOs equals these
  values (C).

| rec+ | Name | cUBO | Kokiri_00 | InsideDekuTree_00 |
|---|---|---|---|---|
| 0x0 | MainLightIntensity | scale of 0x20 | 1 | 1 |
| 0x4 | ViewCorrectionFactor | 0x24c | 0.95 | 0.95 |
| 0x8 | DensityCorrection, stored as 1 / (x + `g_83e6138c` = 1e-5) | 0x220 | 0.15 | 0.225 |
| 0xc | MaxAlpha | 0x224 | 0.99 | 0.99 |
| 0x10 | SigmaE (→ TargetSigmaE) | 0x228 | 55 → 70 | 90 → 40 |
| 0x14 | ScatterAnisotropy | 0x22c | 0.1 | 0.5 |
| 0x18 | FluidHeight | 0x230 | 100 | 90 |
| 0x1c / 0x20 / 0x24 | ProbeIntensity / ProbeLuminanceMin / DynamicLightIntensity | 0x234..0x23c | 1 / 0.01 / 1.75 | 1 / 0.05 / 1.75 |
| 0x28 | EdgeDecrease | 0x4c = 1/x | 0.2 | 0.25 |
| 0x2c | DensityBoostRatio | 0x2c | 0 | 0 |
| 0x30 | VolumeLevelAdd | 0xc | 0.725 | 0.5 |
| 0x34..0x58 | FootStep RadiusMult / Intensity / Radius / Frame; Shootable Intensity / Radius / Frame; Weapon Intensity / Radius / Frame | force UBOs (writers U) | 1 / 10 / 0.3 / 5; 1 / 0.5 / 1; 10 / 2 / 1 | same |
| 0x5c | BaseColor | 0x240 | (0.45, 0.45, 0.45) | (0.4, 0.4, 0.4) |
| 0x68 | Emission | 0x270 | 0 | 0 |
| 0x78 + i·0x40 | Texture%d | cTexture{i} | | |
| 0x1f8 | Priority | k | 0 | 0 |
| 0x1fc / 0x1fd | HighQuality / DrawModeThin | U | false / false | false / false |
| 0x1fe | EnableVolumeRender | depth and fog draw gate | true | true |
| 0x200 | EnableForceY | TYPE 14 instead of 13; FORCE_Y | false | false |
| 0x201 | FlowMapIndoorAttenuation | 0x27c = true ? `g_83e60fb4` (0.1) : 1 | false | false |
| 0x202 | InnerRoomFix | 0x28c | false | false |
| 0x203 | PreCalc | U | true | true |
| 0x204 | ForcedY | 0x26c | 0 | 0 |
| 0x208 | WorldWindMultiplier | 0x25c | 1 | 1 |
| 0x20c | ForceCalc | U | 0 | 0 |
| 0x210 / 0x214 | OverwriteCameraRadius / CameraRadius | 0x8c = rec+0x214 if set, else fluid+0x74 | true / 1.25 | false / 2 |
| 0x218 | EnableResetOnSwitch | sim reset gate | true | true |
| actor | EnableInterpolation, BasePosition, VectorDir, Distance | t | true, (22.2, 11.41, 0.39), (0.7049, 0.0322, −0.7086), 31 | true, (0, 46, 0), (0, 1, 0), 74 |

Per texture i, at R = rec + i·0x40:

| R+ | Name | Kokiri tex 0 / 1 / 2 | Deku tex 0 / 1 / 2 |
|---|---|---|---|
| 0x84 | IntensityTexture%d (tex 2 → TargetIntensityTexture2) | 0.0015 / 0.012 / 0.0016 → 0.0018 | 0.00125 / 0.0075 / 0.0065 → 0.0055 |
| 0x88 / 0x8c | ScrollAddTexture%d | (0.02, −0.02) / (0.1, −0.1) / (−0.01, 0.01) | (0.01, −0.01) / (0.05, 0.05) / (0.05, −0.05) |
| 0x90 / 0x94 | ScrollInitTexture%d | 0 / 0 / 0 | 0 / 0 / 0 |
| 0x98 / 0x9c | ScaleTexture%d | 4.5 / 2 / 2 | 5 / 3 / 3 |
| 0xa0 | PeriodTexture%d | 10 / 25 / 13 | 20 / 25 / 26 |
| 0xa4 | PhaseDiffTexture%d (not read by the update) | 0.25 / 0.2 / 0.17 | 0.25 / 0.2 / 1 |
| 0xa8 | Phase A (zeroed at read, 0x80ebd9f4) | 0 | 0 |
| 0xac | InitPhaseTexture%d = phase B | 0.6 / 0.5 / 0.5 | 0.5 / 0.5 / 0.2 |
| 0xb0 | StandardTexture%d | 0.175 / 0 / 0.28 | 0.2 / 0 / 0.45 |

### Area registration and per-frame calc

`fluid_area_calc` 0x811417c0 runs per frame for each area actor:

1. Get the fluid `[[g_84e5e258]+0x1e8]+0xb68`. If actor byte +0x3e8 == 1, clear it and return.
2. If actor byte +0x3e9 bit 0 is clear: call `fluid_area_register` 0x81141960(fluid, rec), add 1 to fluid+0x88 and set
   +0x3e9 = 1.
3. With EnableInterpolation: t = clamp(dot(cam − BasePosition, Dir) / |Dir| / Distance, 0, 1), with cam =
   `[g_84c9e870]+0x3f0` (0x8114185c..0x81141954). Write into the fluid's record k:
   - +0x10 = lerp(SigmaE, TargetSigmaE, t), from the actor copy +0x414 and target +0x408;
   - +0x104 = lerp(IntensityTexture2, TargetIntensityTexture2, t), from +0x420 and +0x410;
   - each only when its target > 0.
   - Do not lerp ScaleTexture0. The reader gets TargetScaleTexture0 with the float getter, but the file stores a float2,
     and both captures keep ScaleTexture0 (C capture, I cause).
   - Check values: Kokiri t = 0.432 → cBaseDensity 61.477; Deku t = 0.761 → 51.956.

`fluid_area_register` 0x81141960, under the mutex:

1. For each texture name at rec+0x78+i·0x40, resolve the texture (`f_80793250`) into `fluid+0xb40 + k·0x600 + i·0x100`.
2. Copy 0x219 bytes of rec into `fluid+0xa0 + k·0x220` (k = rec+0x1f8; record 0 when k ≥ 4). This resets phase A to 0
   and phase B to InitPhase.
3. Set fluid+8 bit 25 (reset).

`fluid_area_unregister` 0x80e0ed90 clears rec+0x1ff, releases the 3 textures (`fluid_area_texture_release` 0x80e0ee90)
and subtracts 1 from fluid+0x88.

## Per-frame recipe

`scene_env_procedural_update` 0x80494700 calls `fluid_update` 0x8048b8a0 at +0xc8. Then `pass_scene_pipeline`+0x3080
calls `fluid_sim_gate` 0x831f44f0, which runs `pass_fluid_sim` 0x802adf20. The draws follow in their passes.

### Update (`fluid_update`)

1. Return unless fluid+0x30 == 1 and the "Main" camera exists (0x8048b964 / 0x8048b968).
2. Pick k: the largest Priority (+0x1f8) among records with byte +0x1ff != 0, else −1 (0x8048bcb8..0x8048bd34). Store
   at +0x90 and +0x8c. If k changed, set bit 25 (0x8048cf78).
3. Compute the grid centre (0x8048b9a0..0x8048b9f0): d = normalise(look point − eye), 0 when |d| ≤ `g_83e604ac`;
   centre = (eye.x + 12·d.x, eye.z + 12·d.z), 28 with bit 23. Centre y = env+0x450 + 4, or env+0x3a8 + 4 when the
   word at +0x450 is NaN 0x7fc00000 (I: a player or focus position).
4. Copy +0x15c8 / +0x15d0 to +0x15f0 / +0x15f8. Store the centre at +0x15d4..+0x15dc and the grid ints
   floor(centre) − 16 (32 with bit 23) at +0x15e0 / +0x15e4.
5. T0 = T; T += dt (0x8048bba8..0x8048bbd0).
6. Decide recentring (see [Grid recentring](#grid-recentring)).
7. Flip the pairs (0x8048bdbc..0x8048bdec): sel +0xe68, +0x730, +0x208 := 1 − sel. Set view +0x1060 := pair +0x530
   current.
8. Build the cUBO (table below), including cTextureParam with the phase draws.
9. Copy 0x2c0 bytes into view +0x1538 (0x8048caa4). Set +8 bit 3 (0x8048cb10..0x8048cb64).

| cUBO | Name | Value |
|---|---|---|
| 0x0 / 0x4 / 0x8 | cResolution / cResByFluidSize / cGridNum | N / 16.0 / [sp+0x48] |
| 0xc | cVolumeLevelAdd | rec+0x30 |
| 0x10 / 0x14 | — / cVelocityDamping | pow(fluid+0x50, cStepRate) / pow(fluid+0x54, cStepRate); 0.997497 at cStepRate 0.5 |
| 0x18 | — | fluid+0x64 · env+0x46c + fluid+0x4c (0x8048ca4c) |
| 0x1c | cStepRate | frame-time record +0 × 0.5; 0 with bit 1 |
| 0x20..0x28 | cMainLightColor | rec+0 × light+0x178 × light+0x128..+0x130 |
| 0x2c / 0x3c | — | rec+0x2c / fluid+0x68 |
| 0x30..0x38 | cMainLightDir | light+0x198..+0x1a0 |
| 0x40 / 0x48 / 0x4c | cBasePos / — / cInvEdgeDecrease | s14, s8 / s10 / 1 / rec+0x28 |
| 0x50..0x8f | cReferencePosParam | grid ints ×16, view+0x15e0..+0x15e8, fluid+0x70, fluid+0x6c·0.5, centre deltas (0x50 / 0x54; 0 in both captures), 0x8c camera radius |
| 0x74 | time | T |
| 0x90..0x1af | cTextureParam[3] | stride 0x30, below |
| 0x1b0 | cViewProjMtx | camera matrices `[a2+0x18]` +0x108.., +0x1a8.. |
| 0x1f0 / 0x200 | cHeightMapParam0 / 1 | `scene_env_height_map_params` |
| 0x210 | cCameraPos | eye |
| 0x220..0x23c | cInvDensityCorrection .. cDynamicLightIntensity | rec+0x8..+0x24 |
| 0x240 / 0x24c | cBaseColor / cViewCorrectionFactor | rec+0x5c..+0x64 / rec+4 |
| 0x250 / 0x254 / 0x258 / 0x25c | cWorldWindParam | fluid+0x5c·env+0x46c·env+0x478 / fluid+0x5c·env+0x46c·env+0x480 / fluid+0x60·env+0x46c / rec+0x208 |
| 0x260 / 0x268 / 0x26c | cCurrReferencePosWorld / cCurrBasePosY / — | float grid ints / s12 / rec+0x204 |
| 0x270 / 0x27c | cEmissionColor / cFlowMapIndoorAttenuation | rec+0x68 / see area table |
| 0x288 / 0x28c / 0x290 | — / cInnerMaskType / — | fluid+0x54 / rec byte +0x202 / 16·dt (× (0.5 + 0.5·sin(+0x15ec·k)) with bit 22) |
| 0x2a0 / 0x2a4 | — | bit 20 / (1.0, 0.04) |

Zero the block first (memset at 0x8048c528).

**cTextureParam[i]** (loop 0x8048c7e0..0x8048c86c, i = 0, 1, 2; R = rec + i·0x40; E = cUBO 0x90 + i·0x30):

1. f = frac(T / P), f0 = frac(T0 / P), P = R+0xa0.
2. If f < f0 (the period wrapped): A = frac(A − 1 + r) into R+0xa8 (draw at 0x8048cdbc..0x8048ce04).
3. Else if f0 ≤ 0.5 < f: B = frac(B − 1 + r) into R+0xac (draw at 0x8048cd68..0x8048cdb4).
4. Write E:

| E+ | Value |
|---|---|
| 0x0 | R+0x84 Intensity (tex 2: the interpolated value) |
| 0x4 | w = 1 − \|1 − 2·f\| |
| 0x8 | R+0xb0 Standard |
| 0x10 / 0x14 | R+0x88·T + R+0x90, R+0x8c·T + R+0x94 |
| 0x18 / 0x1c | R+0x98 / R+0x9c |
| 0x20 / 0x24 | A / B |

r is a float in [1, 2) from one xorshift128 step: `t = w0 ^ (w0 << 11)`; words become (w1, w2, w3,
`w3 ^ (w3 >> 19) ^ t ^ (t >> 8)`); r = bits `0x3f800000 | (new w3 >> 9)`.

### Time and step rate

- The frame-time record is `[g_84c9e890]+0x20`. On a job worker core k < 6 with `[g_84c9e890]+0x1c4 != 0`, it is
  +0x20+0x30·k (0x8048ba24..0x8048bba0).
- +8 = dt; +0 × 0.5 = cStepRate.
- The writer is `frame_seconds_from_ratio` 0x83b6e300 from `module_calc` 0x80706dd8. ratio = ((`[mod+0x24f]` & 1) ?
  30 : 60) / `[mod+0x2c8]`. Record +0 = ratio · T[0x1c0] · time scale; +8 = that · (1/60 f32).
- With the runtime's `input.fixed_step` = 60, dt = 1/60 f32 and cStepRate = 0.5 exactly. The time-scale defaults are
  U; the captures show 1.
- Captures: T = 18.6199 (Kokiri), 18.9857 (Deku); cUBO 0x290 = 0.266667.

### Grid recentring

s0 = dx² + dz² of the centre since the previous update; s1 = cStepRate² (0x8048bd74..0x8048bda8,
0x8048ce30..0x8048ce50):

- If s0 < s1: set bit 14, no rebase.
- Else if env+0x2fc bit 9 is set: clear bit 14 and rebase.
- Else: bit 14 = (byte fluid+0x2894 == 0); rebase if that byte's bit 0 is set.
- Store env+0x2fc bit 9 into fluid+0x2894 (0x8048c438).

A rebase (0x8048ce88) does three things:

1. The cUBO grid ints take the new +0x15e0 / +0x15e4; without a rebase they keep the previous ones.
2. +0x15f0 / +0x15f8 take this update's +0x15c8 / +0x15d0.
3. view +0x1250 (the draws' cDensity) takes the other side of pair +0xc68 (0x8048cf60).

Bit 14 does not change the image: `fluid_sim_gate` runs the sim either way. For a static camera, the first update
moves from (0, 0) and takes the +0x2894 branch; later updates have s0 = 0 and do not rebase.

### Sim (`pass_fluid_sim` 0x802adf20)

`fluid_sim_gate` 0x831f44f0 runs it when +0x30 == 1 and bit 3 is set, and clears bit 3. It also stores view +0xe70
into ctx+0xa8 when ctx byte +0xa bit 1 is clear.

The variation array has 0x170-byte entries; entry i is TYPE i+1. Groups are (N/8, N/8); TYPE 2 and 3 use (N/8, N/32).

Name slots (`fluid_program_names_register` 0x80b6ad70):

| Kind | Slots |
|---|---|
| UBO | 0 cUBO, 1..5 force UBOs, 6 cFieldUBO, 7 cRaycastUBO, 8 Context, 9 Env |
| SSBO | 0 LightProbeSSBO, 1 ViewProjData, 2 EnvObjData, 3 SceneShadingAnalyzeInfo, 4 ProbeReference |
| Texture | 0 cVelocity, 1 cDensity, 2 cPressure, 3 cBacktraceUV, 4 cNoise, 5 cHeightMap, 6 cProbe, 7 cShadow, 8 cZPrePass, 9 cDepth, 0xa cShadowPrePass, 0xb cVolumeFogAddition, 0xc cVolumeFogAttenuation, 0xd..0xf cTexture0..2, 0x10 cInnerMask, 0x11 cPredictor |
| Image | 0 Velocity, 1 Density, 2 Pressure, 3..6 OutImage1..4 |

**Reset.** The frame resets when bit 0 is set, or bit 25 with (bit 26 or rec+0x218), or bit 26
(0x802ae1a0..0x802ae1ac, 0x802b03d4). On a reset:

- cVelocity (view+0xf68) is the velocity pair's other side;
- view+0x1060 and TYPE 13's image 1 are +0x740 instead of pair +0x530 current (0x802b03e0..0x802b03e8);
- TYPE 10's cNoise is the default.

Bits 0 and 25 are cleared after TYPE 13 (0x802afeb8..0x802afec0), so a reset lasts one frame. Both sample areas have
EnableResetOnSwitch, so the frame after registration resets.

Dispatches in order (texture ids from the Kokiri capture):

1. **TYPE 10 `6f2a263d`** (bind 0x802ae5b8, dispatch 0x802ae908; with bit 13, [holder+0x10] instead).
   - UBOs 0..5 = view+0x1538, fluid+0x2348..+0x2748.
   - Textures: 0 = view+0xf68, 1 = view+0x1060, 4 = cNoise, 5 = ctx+0xf0, 0xd..0xf = area set k (0x802ae73c..0x802ae7ec).
   - Images: 3 = +0x218, 4 = pair +0x530 other, 5 = pair +0xc68 other.
   - Velocity: RK3 back-trace of cVelocity (weights 2/9, 3/9, 4/9 of cStepRate), then
     `v' = (sat(min(1 − 4h, h + 3)) · v_adv + (lerp(Dst(B), Dst(A), c3[0xc4]) − c3[0xc8]) · (1 + c3[0x258]) · c3[0xc0] · mask) · c3[0x14]`,
     h a height-map difference along the step; then the force loops (c6, c7); then `+ c3[0x25c] · c3[0x250 / 0x254]`
     and a clamp to length 10 (IR of `6f2a263dfafb02fe`).
2. **Projection loop**, `[fluid+0x288c]` times (check 0x802af268); bit 13 uses TYPE 16..19:
   1. TYPE 1 `0f3a461a` (0x802aea0c): +0x218 → +0xa58 (divergence).
   2. TYPE 2 `45ab4d73` (0x802aee5c): +0xa58 → pressure other (+0x3e0); flip pressure sel.
   3. TYPE 3 `a95d2355` (0x802aef7c): pressure current → other (+0x320); flip pressure sel.
   4. TYPE 4 `14058c1a` (0x802af09c): img 0 = +0x218, img 1 = pair +0x530 current, img 2 = pressure current →
      velocity other (+0xc8).
3. Copy the velocity other record into view+0xf68 (0x802af27c).
4. **TYPE 11 `9273a012`** (0x802af458): tex 0 = +0xf68, tex 1 = pair +0x530 current → img 3 = pair +0x848.
5. **TYPE 13 `35de103a`** (TYPE 14 when rec+0x200 != 0; 0x802af548..0x802af580, images 0x802afaf4..0x802afc08).
   - Textures 0, 1, 5, 4, 0xd..0xf as TYPE 10; 0x11 cPredictor = pair +0x848.
   - Images: 0 = pair +0x848 side `[sp+0x28]`, 1 = pair +0x530 current (+0x740 on reset), 3 = pair +0x530 other,
     4 = pair +0xc68 other.
   - It writes the new fog state (img 3) and the density (img 4). Per channel (IR of `35de103a233e6361`):
     - `x' = (inj_x · %1698 + MacCormack(x)) · exp2(c3[0x1c] · −0.0740006) · c3[0x14]`; injection from cTexture0,
       c3[0x90..0x98];
     - `w' = MacCormack(w) · exp2(c3[0x1c] · −0.04394331) · c3[0x14]`;
     - `y' = (inj_y + MacCormack(y)) · c3[0x14]`, z the same; injection from cTexture2, c3[0xf0..];
     - then the force loop over c4 (I: no force entries pass through).

Other TYPEs under other flags are not followed: 15/16 (0x802b024c), 5 (0x802b042c), 15 (0x802b05b8), 17..20
(0x802b0e24..0x802b114c), 6 (0x802b1318).

### Draws

- **Depth, `pass_fluid_depth` 0x802ad020.** TYPE 2 FORCE_Y 0 (mesh `5215d3b1`, fragment `4a9b89f5`; +[x10+0x28]
  when rec+0x200 == 1). Gates: +8 bits 7, 9, 10, 12; +0x88 != 0; rec+0x1fe. Target view+0x15c0. cUBO = view+0x1538,
  tex 1 = view+0x1250, tex 5 = ctx+0xf0. `DrawMeshTasks(0, 0x10)`, 0x40 with bit 23.
- **Fog, `pass_fluid_fog` 0x80295650.** TYPE 0 FORCE_Y 0 = `128f711b` (mesh `4de96741`, fragment `b9e7976b`, task
  `563d4c2d`). Gates and bindings: [fog.md](fog.md) "The fluid fog". The fragment shader reads Context, Env, ProbeReference,
  SceneShadingAnalyzeInfo, EnvObjData, ViewProjData, cDensity, cZPrePass, cDepth, cProbe, cShadow, cShadowPrePass,
  cVolumeFogAddition, cVolumeFogAttenuation and cInnerMask.

### Turf velocity

`vegetation_mesh_placement` 0x808833e0 (0x8088349c..0x808834b8) binds t0: view 0's +0xe70 when
`[[g_84c9e740]+0x1e8]+0xb68` has +0x30 == 1, else `[[g_84ca2d50]+0x18]` (the default texture). Slot 0 binds at
0x808836f8, 0x80883ca0, 0x8088409c and 0x80884564.

## History and the capture STOPGAP

The visible state depends on about the last 1000 steps. Per step at cStepRate 0.5, x decays ×0.9722 (τ ≈ 35 steps),
w ×0.9825 (τ ≈ 57), and y, z and the velocity ×0.997497 (τ ≈ 400 steps).

The phases A and B come from the game's single global RNG, so code alone cannot reproduce y, z and the velocity. For a
still sample:

1. Load the fog state pair +0x530 current (capture id 854, or 13476 by side) and the velocity pair (853 / 856) from the
   capture.
2. Take the phase words from the captured cUBO.
3. Run the frame's 7 dispatches and the draws.

The code-only fallback (reset, then n = round(T/dt) steps with the captured phases and a static camera) is exact for x
and w only. Neither sample has a phase event in its last 217 steps.

## Determinism and the capture patch

- **RNG.** `fluid_update` is the only fluid function that draws (inlined, the two draws above). Its callees and the
  sim, draw and area functions have no reference to `0x84c9df08`, `0x84e9f788`, `sead_random_*` or GetSystemTick (C).
- **Generator.** Slot `0x84c9df08` holds `0x84e9f788`, the global `sead::Random*` that `sead_random_global_create`
  0x809ddfc0 fills. `sead_random_init_tick` 0x80fd7080 seeds it: s = (u32)GetSystemTick;
  w0 = (s ^ s >> 30)·0x6c078965 + 1; w_i = (w_{i−1} ^ w_{i−1} >> 30)·0x6c078965 + (i+1), 32-bit (0x80fd7098..0x80fd70d4).
- **Patch point.** `0x8048c7cc f947854a ldr x10, [x10, #0xf08]` loads the slot address once per update. The two draws
  are the only users of x10 until 0x8048c9bc. Replace it with a host slot that points at a private 16-byte state, seeded
  by the same expansion of a known u32. Return `IMG64(0x84c9df08)` outside capture mode. Registers there: x19 = fluid,
  x23 = view record (T already advanced), x28 = active area record, x20 = fluid + 0x2000.
- **Step count.** Every update that passes the gates adds dt to T and reaches the patch point once (the only `ret` is
  B106). The patch's call count is the zoo's step count n.
- **Other inputs to log per update**: T, the update count, cUBO 0x18, 0x250..0x25c, 0x260, the three phase pairs, the
  world wind, the main light, the camera, and the force UBOs.

## Open questions

- Writer of the world wind env +0x46c / +0x478 / +0x480 (`re field 0x46c` lists 119 functions; none store through
  `[g_84c9e870]`).
- Whether the allocator clears +0x740.
- The force UBO writers (footsteps and hits).
- Which ELink2 user spawns `Env_2DVolume_KokiriForest_00` and `_InsideDekuTree_00` (the ELink file names
  `Env_2DVolume_KokiriForest` and `2DVolume_InsideDekuTree`).
- Grid movement in the last ~400 steps before a capture (FL1); the zoo assumes a static camera at the sample eye.
- ProbeReference contents (shared with the volume fog; parked queue item).
