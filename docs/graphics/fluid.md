# Fluid (2D volume) simulation

The fluid is a 2D Eulerian fluid on a 512² (or 1024²) grid around the camera. It produces two things:

- the Deku and Kokiri ground fog, drawn as a height-field volume by mesh shaders;
- the turf's `cFluidSimulationVelocity` input ([gsys: foliage](../../libs/docs/gsys-foliage.md)).

In libs: the update `gsys::UpdateFluid` (`fluid_update` 0x8048b8a0, `gsys_Fluid.cpp`), the simulation
`gsys::SimulateFluid` (`pass_fluid_sim` 0x802adf20, `gsys_FluidSim.cpp`), the draws `DrawFluidDepth` / `DrawFluidFog`
(`pass_fluid_depth` 0x802ad020, `pass_fluid_fog` 0x80295650, `gsys_FluidFog.cpp`). The object is `gsys::EnvFluid`
(`gsys_Env.h`), its views `FluidView` and its areas `FluidArea` (`gsys_Fluid.h`, `gsys_FluidArea.h`). The fog side is in
[fog.md](fog.md) "The fluid fog"; the noise texture is `gsys::GradientNoiseTexture`.

Not in libs: the object's creation (`fluid_ctor`, `fluid_init`) and the area actors (`fluid_area_*`), which are Vfx3
VolumeRenderers. This page keeps those and what the code does not show.

Marks: C = read in the listing at the cited address; I = inferred; U = unknown.

## Inputs and where they come from

| Input | Source | Mark |
|---|---|---|
| Area values (one record per active area) | The `VolumeRenderer` channels of the `Env_2DVolume_<area>` emitter set in `Effect/static.Nin_Ounce_NVN2.vsetb.byml.zs`. Print one with `tools/dump/fluid_area.py <file> <eset>`. | C |
| Area textures cTexture0..2 | The emitter's sampler table `NnVfx3SamplerTexture0..2`. Kokiri: `2dVolume_Texture_00_Density_Fi`, `_Dst`, `_Height_Fi`. | C (capture) |
| World wind | `[g_84c9e870]` (`gsys::VfxGsysState`): +0x46c strength, +0x478 / +0x480 direction. Kokiri 0.7785, Deku 0.902. | C read; writer U |
| Camera | the "Main" camera of `[g_84c9e888]` | C |
| Phase random draws | The global sead xorshift128, see [Determinism](#determinism-and-the-capture-patch) | C |

## The fluid object

`texdata_model_procedural` 0x80ddab00 creates it at 0x80ddb514..0x80ddb544:

1. Allocate 0x28a8 bytes and call `fluid_ctor` 0x80ec6bc0 (vtable `g_84baa238`).
2. Store the pointer at `[scene+0xb68]`.
3. Call `fluid_init` 0x809e72e0(fluid, heap, 0, view count `[x20+0x130]`, the shader archive). It makes the view records
   (0x1600 bytes each) through `fluid_views_create` 0x80ec7530 and `fluid_view_ctor` 0x80ec75e0. The view ctor zeroes
   +0x15c0..+0x15fc, so time, grid ints and the previous centre start at 0.

The constants are written only by `fluid_ctor` (0x80ec6c40..0x80ec6c7c); libs leaves most of them unnamed. Both captures
match them.

| fluid+ | Value | Use |
|---|---|---|
| 0x4c | 0.04 | cUBO 0x18 base |
| 0x50 / 0x54 / 0x58 | 0.995 / 0.995 / 0 | cUBO 0x10 / 0x14 (as pow), 0x288 |
| 0x5c / 0x60 / 0x64 | 0.0005 / 0.2 / 0.005 | cWorldWindParam.xz scale, .y scale, cUBO 0x18 scale |
| 0x68 | 1.0 | cUBO 0x3c |
| 0x6c / 0x70 | 1.0 / 0 | cUBO 0x7c (·0.5), 0x78 |
| 0x74 | 2.0 | cUBO 0x8c unless OverwriteCameraRadius |
| 0x2888 / 0x288c | 0x200 / 1 | N / the projection loop count |

The view textures are 0xc0-byte records from `gfx_texture_info_init` 0x809e9140. Formats: 0x2c → RGBA16F, 0x19 → RG16F,
9 → R16F. `fluid_init` allocates them in this order (0x809e740c..0x809e7708): +0x8, +0x530, +0x848, +0xc8, +0x5f0,
+0x908, +0x218, +0x740, +0x320, +0x3e0, +0xa58, +0xb60 (R16F 256², use U), +0xc68, +0xd28. Kokiri capture ids in that
order: 853 = +0x8, 854 = +0x530, 855 = +0x848, 856 = +0xc8, 13476 = +0x5f0, 13462 = +0x218, 865 = +0xc68, 13477 = +0xd28.
Nothing writes +0x740, the fog state after a reset (I: zero).

## Areas

An area is a Vfx3 VolumeRenderer, the renderer of a 2dVolume emitter. Its parameters are emitter channels.

- **Reader.** `fluid_area_param_init` 0x80ebd5d0 (slot 104 of vtable 0x84b3f0a0; ctor `fluid_area_ctor` 0x80c31c10) reads
  each name through the vtable +0x18 getter `vfx_renderer_find_float` 0x81252f10. It looks up
  `FarmHash64("<emitter>/VolumeRenderer/<Name>")`, for example `Volume_Base/VolumeRenderer/SigmaE`. Slot +0x20 is the
  float2 getter, +0x48 the bool getter, +0x308 the texture getter.
- **Record.** rec = actor+0x1c8 (0x220 bytes, `gsys::FluidArea`); slot = rec+0x1f8 (Priority).
- **Stored as read**, except: DensityCorrection is stored as 1 / (x + 1e-5) (`g_83e6138c`); Phase A (R+0xa8 of texture i)
  is zeroed and InitPhaseTexture%d becomes phase B (R+0xac); PhaseDiffTexture%d is stored but the update does not read
  it. TargetSigmaE and TargetIntensityTexture2 are kept in the actor for the interpolation below.
- **Active sets.** Kokiri: `Env_2DVolume_KokiriForest_00`, emitter `Volume_Base`. Deku: `Env_2DVolume_InsideDekuTree_00`,
  emitter `Volume_Main_Test01`. Both have Priority 0, so k = 0. Every area word of both captured cUBOs equals the file's
  values (C). The actor values: Kokiri EnableInterpolation, BasePosition (22.2, 11.41, 0.39), VectorDir (0.7049, 0.0322,
  −0.7086), Distance 31; Deku (0, 46, 0), (0, 1, 0), 74.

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

## Time and history

- The step: `frame_seconds_from_ratio` 0x83b6e300 (from `module_calc` 0x80706dd8) writes the frame-time record
  `[g_84c9e890]+0x20`: +8 = dt, +0 × 0.5 = cStepRate. With `input.fixed_step` = 60, dt = 1/60 f32 and cStepRate = 0.5
  exactly. Captures: T = 18.6199 (Kokiri), 18.9857 (Deku); cUBO 0x290 = 0.266667.
- A reset (fluid+8 bit 25, set by a registration) lasts one frame. Both sample areas have EnableResetOnSwitch, so the
  frame after registration resets.
- The visible state depends on about the last 1000 steps. Per step at cStepRate 0.5, x decays ×0.9722 (τ ≈ 35 steps),
  w ×0.9825 (τ ≈ 57), and y, z and the velocity ×0.997497 (τ ≈ 400 steps).
- The phases A and B come from the game's single global RNG (two xorshift128 draws per texture and period, at
  0x8048cd68 and 0x8048cdbc). So two runs differ in y, z and the velocity unless they are seeded
  ([sead](../../libs/docs/sead.md)).

## Determinism and the capture patch

- **RNG.** `fluid_update` is the only fluid function that draws (inlined, the two draws above). Its callees and the
  sim, draw and area functions have no reference to `0x84c9df08`, `0x84e9f788`, `sead_random_*` or GetSystemTick (C).
- **Generator.** Slot `0x84c9df08` holds `0x84e9f788`, the global `sead::Random*` that `sead_random_global_create`
  0x809ddfc0 fills. `sead_random_init_tick` 0x80fd7080 seeds it: s = (u32)GetSystemTick;
  w0 = (s ^ s >> 30)·0x6c078965 + 1; w_i = (w_{i−1} ^ w_{i−1} >> 30)·0x6c078965 + (i+1), 32-bit (0x80fd7098..0x80fd70d4).
- **Patch point.** `games/oot/patches/determinism.c` (0x8048c7cc): the update's state is replaced with a private one in capture mode.
- **Step count.** Every update that passes the gates adds dt to T and reaches the patch point once (the only `ret` is
  B106). The patch's call count is the step count n.
- **Other inputs to log per update**: T, the update count, cUBO 0x18, 0x250..0x25c, 0x260, the three phase pairs, the
  world wind, the main light, the camera, and the force UBOs.

## Open questions

- Writer of the world wind `[g_84c9e870]` +0x46c / +0x478 / +0x480 (`re field 0x46c` lists 119 functions; none store
  through `[g_84c9e870]`).
- Whether the allocator clears +0x740.
- The force UBO writers (footsteps and hits).
- Which code emits the Camera user's `2DVolumeFog` key, the Switch that creates `Env_2DVolume_<area>_00`
  ([vfx-sim](vfx-sim.md) "The Camera user").
- ProbeReference contents (shared with the volume fog).
