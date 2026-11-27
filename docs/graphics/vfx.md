# VFX: stopgap sources, recipes and open questions

The zoo draws the scenes' single-particle fog emitters into the fog pre-pass pair. It does the following:

- loads the Vfx3 effect files (`hr/vfx.{h,cpp}`, a port of `tools/dump/ptcl.py`): the BYML, the PtclBin's
  esets, emitters, constant channels (FarmHash64 paths), renderers, shader containers and static meshes;
- solves the one-time single-particle emitter in closed form and writes its c14, instance block, record 0 and live
  list (`vfx_single_particle`, `vfx_single_particle_blocks`);
- culls esets with the gsys eset callback's sphere test (`vfx_eset_in_view`);
- creates the esets of the banc's `EftLoc_*` actors, the Camera user's FieldEnvEffect / CloudSet trees for Hyrule Field,
  Kokiri and Kakariko, and `Land_HrlField_ZoraRiverFar_A_01`'s (`zoo/main.cpp`);
- builds the draw-list key and sorts the list (`zoo/main.cpp`);
- builds c13 `NnVfx3ViewParam`, the sampler state and the static meshes, and draws DrawPass 5, then DrawPass 3, into
  the pair (`hr/renderer.cpp`).

The code cites the game functions. This page keeps the sources behind the vfx STOPGAP tags, recipes for the emitters
and passes the zoo does not draw, and open questions. The continuous emitters and the ELink are in
[vfx-sim.md](vfx-sim.md); the pre-pass pair itself is in [fog.md](fog.md) "The pre-pass pair".

Tools: `tools/dump/ptcl.py` (the file format; `--keys`, `--census`, `--extract`, `-v`), `tools/dump/elink.py`. Decompiled
programs: `work/handover/vfx_ir/` (`static_s_<variation>_<stage>.ir.c`, made with `work/handover/tools/stagetool.cpp`).
Captures: `work/oot/runs/blocks2_sage`, `blocks2_kokiri`, `sample_hyrulefield_child` (present 1500, drawlog and
blockdump).

Marks: C = read in the code, the IR, the files or a capture; I = inferred; U = unknown.

## STOPGAP(vfx-wind): c14 +0x1c0

`vfx_particle_stream_write` 0x81260600 writes c14 +0x1c0 from `[sys+0xea0]` (`vfx_system_wind_get` 0x812ac530). Its only
setter, `vfx_system_wind_set` 0x812ac520, is called only from `f_832c4c40` (0x832c7234), with the world manager's wind
object `[[[g_84c9e898]]+0x578]`: vfunc +0x100 (a direction) × vfunc +0xf8 (a speed) (C).

The zoo writes the HF capture's value, (−4.82764, 0, −2.53643, 0), the same in every HF emitter draw. To close it,
model the wind object's direction and speed.

## STOPGAP(vfx-camera-area): the Camera user's area values

The Camera user's FieldEnvEffect and CloudSet trees switch on 環境エフェクトの種類 (global) and 雲環境の種類 (Camera
local) (C, the ELink file). Their writers, `f_80e3a970`, `f_80e90180`, `f_81002c60` and `f_80e8dee0`, are not traced.
The zoo picks the values by the banc's name, from the captures' draws (I):

| Scene | 環境エフェクトの種類 | 雲環境の種類 |
|---|---|---|
| Hyrule Field | `HyruleField` | `HyruleField` |
| Kokiri Forest | `KokiriForest` | `Kokiri` |
| Kakariko Village | `KakarikoVillage` | `FixedSunMid` or `FixedSunHigh` |

It also assumes clear weather (雨の遷移率 and 曇りの遷移率 0), 天候 "Bluesky" and dry land (the water rate −1). The trees,
the property rules and the water rate's writer are in [vfx-sim.md](vfx-sim.md) "The ELink".

## STOPGAP(vfx-tie): the draw list's order on equal keys

`vfx_draw_list_build` 0x8027ce80 (called from `draw_method_dispatch` at 0x8027cc74 / 0x8027cca8) builds the list
(C):

- **Gates:** eset +0x18 == 1; eset +0x1a bit 0 clear; (eset +0x30 & a3) and (eset +0x38 & a2);
  `f_81271130(eset)` == −1.
- **Key** (0x8027cef4..0x8027cf30): dot((c13 +0x60, +0x64, +0x68, 0), eset +0xa0) + c13 +0x6c + `[eset+0x50]` (the
  SortingOffset channel, 0 when the pointer is null) + eset +0x28; then key = min(key, 0). When a0+0x930 is set, a
  callback computes the key instead.
- **Entries:** 16 bytes {eset, key, 0} in `[a0+0x50]` + core × 0x18 (`f_812b9c10`).
- **Sort:** `vfx_draw_list_sort` 0x8027ce10 calls std::sort (`std_sort_vfx_draw_entries` 0x812afcc0, introsort). It is
  not stable, and n ≤ 5 uses sorting networks. `vfx_draw_list_reset` 0x8027cdc0 sets the end to the begin.

The eset terms (C unless marked):

- **eset +0xa0** is the fourth 16-byte column `vfx_eset_set_matrix` 0x8012ba70 copies (`stp x11, x8, [x0, #0xa0]` at
  0x8012baa4, from `[x1+0x30]` / `[x1+0x38]`). The setter takes +0x70 / +0x80 / +0x90 as the axis columns, so +0xa0 is
  the eset's translation (x, y, z, w), the same value as +0x2a0. The key uses x, y, z (w times 0.0, 0x8027cf0c).
- **c13 +0x60..+0x6c** is V's column 2 with c13's V stored column-major at +0x40, not row 2. So the term is the view
  depth of the translation only if V is stored transposed there (I).
- **eset +0x28** is a float set to 0.0 by `vfx_eset_create` (`str wzr, [x20, #0x28]` at 0x8126f4ac); no other writer
  was read (U).
- `vfx_eset_create` also sets +0x30 = −1 and +0x38 = 0 (`stp x10, xzr, [x20, #0x30]` at 0x8126f560); +0x38 is set later
  (not read).
- SortingOffset on HF: HyruleCastle main −1000, Desert −1000, DeathMountain Cloud MidRange Grave −2500, the rest 0.

The zoo takes the eset term as 0 (`zoo/main.cpp`), which agrees with the HF capture's order; with the translation the
order would contradict it. Which reading is right is U. Equal keys keep the HF capture's rt 44 order of the esets: the
zoo's note says that is the order the esets entered the system's group lists (a0+0x20, ranges a0+0x38), whose
creation is not modelled (I). To close it, trace the group lists' insertion and settle the +0xa0 / column-2 question
against the capture.

## STOPGAP(vfx-c13-30): c13 +0x30

`draw_method_dispatch` 0x8027c9e0 sets c13 +0x30 = π/2, then `vfx_view_param_finish` 0x8027cde0 (at 0x8027cc30)
overwrites it with `[[sys+0x1030]+0x22d0]` (C). The writer of that word is not traced. The HF capture holds 0x3fc8f5c3
(1.57, not π/2). The zoo writes the captured word.

## STOPGAP(vfx-cb3): the u7 block

`NnVfx3CustomShaderConstantBuffer3` (u7, 0x200 bytes). `vfx_custom_shader_slot_names` 0x801a2530 binds the names
CustomShaderConstantBuffer0..4; it is called from `vfx_particle_renderer_res_init` 0x8128e0c0 and three sibling renderer
inits (C). The writer of the contents is not traced. They look like gsys's: the camera direction and eye at +0x00 /
+0x10, matrices at +0xc0 / +0x100, the wind at +0x140 (I). The zoo binds the HF capture's rt 44 block
(`hr/vfx_stopgap.h`) for every scene's draws, DrawPass 5 too.

## What the zoo does not draw

### In the fog pre-pass pair

- **The continuous emitters.** 107 of the HF rt 42's 164 draws are the Zora River waterfall (`Env_Hyrule_Fog_ZoraRiver_00`,
  continuous); `Hyrule_MorningFog` and `HyruleField_KokiriFog_00` are continuous DrawPass 3 emitters. Recipe:
  [vfx-sim.md](vfx-sim.md) "Recipe: the continuous fog emitters".
- **Emitters with RandomType 0 or 1.** `HrlField_Desert_00`'s `Single_SmokeFar_*` (7 draws in HF rt 44) take their seed
  from the system TinyMT, whose creation order is not traced. The zoo skips them. See "Recipe: randomness".
- **The DrawPass 5 cull.** With the main camera, the gsys eset cull rejects DeathMountain main and ZoraArea main (a
  side plane), yet the game draws them in rt 42: the method 5 draw is exempt from the cull (C, [fog.md](fog.md)
  "Recipe: the eset cull does not apply to method 5"). The zoo still culls them. The zoo's side planes are the
  symmetric frustum's from fovy and aspect (I: the planes' writer is not traced). The cull itself is below.
- **The DeathMountain clouds and the sun** (`Env_Cloud_DeathMountain_*`, `Obj_Sun`): not read. The HF cloud esets
  (`Env_Basic_Cloud_Final_00` Tex00..02 / Near_Tex00..02, `Env_CloudSetSky_00/FarCloud`) are drawn from the curves in
  [vfx-sim.md](vfx-sim.md) "Curve params (reference type 2)".
- **Render state.** The zoo fixes BlendType 0 and LEQUAL; the table below has the rest. For the fog targets the
  game does not blend with the file's state: gsys rebinds its own blend state per draw (C, [fog.md](fog.md) "Recipe:
  the blend states of the fog targets"). The zoo's pair therefore keeps alpha 1.

### The eset cull (`vfx_draw` 0x81270d60), C

- Per eset: +0x19 bit 0 and +0x1a bit 0 clear, |+0x32c| > eps; then the system callbacks' eset check (list sys+0xc58,
  count +0xc60, vfunc +0xf8, through `vfx_callback_eset_draw_check` 0x812ad700).
- Per emitter: `emitter+0x28 & mask` (the draw pass's bit), the emitter callbacks (+0xc70 / +0xc78, vfunc +0x100,
  through `vfx_callback_emitter_draw_check` 0x812ad7a0), then `vfx_emitter_draw` 0x81261320.
- gsys's VfxSystemCallback (vtable 0x84b3ffb8): +0x100 = 0x812bb1a0 returns 1; +0xf8 = `vfx_gsys_eset_cull`
  0x82bf1020:
  - drawn without a test when the view's draw method `[view+0xbc]` is 4, 5, 16 or 25 (the method `vfx_draw_by_method`
    stores), `[a1+0x380]+0xb` bit 2 is set, eset +0xb4 != 1, or the debug bit `g_84e41668+0x300` bit 2 is set;
  - otherwise the sphere test the zoo implements;
  - then, only when eset +0xb0 == 1, an occlusion grid test (the writer of +0xb0 is not found);
  - views with +0xa8 != −1 add clip planes (+0x494).

The zoo implements the sphere test, not the occlusion test or the clip planes.

### Other passes

The zoo draws no particle outside the pair: no DrawPass 22 (the ReducePrePass, [fog.md](fog.md)), no `_1` variation,
and none of the other DrawPass values (Navi, dust, insects, leaves, fish, the sky cloud). In the Kokiri capture these
programs are matched by VS and FS code key (C, `ptcl.py <file> --keys` over the 543 files that hold a captured
texture):

| Program | Pass | Emitter | Variation |
|---|---|---|---|
| `7eba43f8` / `8c51d220` | rt 0 | static `Env_LeafFall_Ply_00/LeafMain_Green_Copy2` | `_1` v263 (blend off, depth write on) / `_0` v262 |
| `56a351bf` / `eb5d8904`, `2e56722b` / `3bc546b9` | rt 0 / half rt 50 | `EftLoc_Animal_KokiriForest_FishMigration_00` / `_01` `Fish` | `_0` v0 / `_1` v1 |
| `c13bf5fa`, `6e8edac7`, `8eb68d09` | rt 0 | static `Env_KokiriForest_Insect_OutdoorOnly` `Env_KokiriInsect_C_Glow`, `_C`, `Env_KokiriInsect` | v256, v257, v258 |
| `f4ac85cb`, `51b6efd7` | rt 35 | `Anml_KokiriInsectC_Move_00/Glow`, `Anml_KokiriInsectD_Move_00/Glow` | v0, v1 |
| `8aeb6b45` | rt 35 | static `Env_Fog_Kokiri_00/Single_Smoke` | v236 |
| `7732511a` / `9664d94c` | rt 37 / rt 4 (128×128) | static `Env_CloudSetSky_01/FarCloud` | `_0` v161 / `_1` v162 |
| `93dc0d46` | rt 60 | static `Npc_Navi_Trail_00/FairyDust_Follow_00` | v375 |
| `325574c7`, `25c55a26`, `a4c901de`, `2cf0528d` | rt 60 | static `Env_Dust_Outside_01/DustCamFront_Large`, `Env_Dust_00/Dust_Near_01`, `Env_Dust_Outside_Hyrle_00/Dust_Near_00`, `/DustCamFront_Large` | v206, v194, v209, v212 |

Plus Navi's four Glow draws ("Recipe: Navi's glow"). Where two emitters share code, their c14 / record contents tell
them apart.

### The DrawPass values and the `_1` variation, C

`vfx_renderer_res_base_init` 0x81290e30 keeps the channel `DrawPass/DrawPass` at renderer +0x38. gsys's
VfxSystemCallback (vtable 0x84b3ffb8: `f_80559ea0`, `f_80559f70`, `f_8003bf90`, `f_8002e240`, `f_80105170`) maps it:

| DrawPass | `_0` drawn in | `_1` drawn in |
|---|---|---|
| 1 | scene translucent (rt 0) | - |
| 3 | the fog pre-pass pair, method 3 | - |
| 5 | the fog pre-pass pair, method 5 (`sky_cloud+cubemap`, 960×540; the Kokiri capture's rt 37) | the 128×128 env cube (rt 4), unless `NSurface/DisableCubeMapDraw` |
| 7 | after DOF, full res (rt 50 / 60); switches to 6 (before DOF) past `dof_dist + NSurface/AfterDofAutoSwitchDist` | - |
| 12, 13 | the opaque / alpha-test scene colour pass (rt 0), depth write forced off (`f_80105ec0`) | the depth pass, keeping `IsZBufferWriteEnabled` |
| 21 | as 22 | the half-res particle pass (rt 42 / 50) |
| 22 | the ReducePrePass (960×540) | - |
| 26 | as 1 | the half-res particle pass |
| 28 | as 7 | the half-res particle pass |

`ptcl.py` has the names (`DRAW_PASS_NAMES`). Value 6 (before DOF) is named from the code path; no file sample was
checked for it.

#### How the passes select `_0` and `_1` for DrawPass 12 and 13, C

The variation selector N names the ptcl variation `_N`. `f_8087fec0` fills the resource's byte table at res+8: entry
N holds the record index of the variation named `_N`, or -1 when it has none. `vfx_particle_renderer_draw`
(0x81290300..0x8129030c) reads the selector from the render info +0xac, loads the signed byte res+8[selector], and
draws nothing when the byte is negative.

`pass_water_caller` 0x80279b30 picks the route by the pass key's +0x34 (ctx+0x9c):

- **Key 1, the scene colour pass (`_0`):** `vfx_draw_scene_method` with methods 0xc and 0xd and selector 0. It also
  draws methods 0x14 and 0x15 when `[g_84ea2ea8]+0x1378` (masked) is 8.
- **Keys 2 and 3, the depth pass (`_1`):** a tail call to `pass_water` 0x80279400. `pass_water` turns colour writes off
  (`f_80105fa0` with mask 0 at 0x802794f4). It then calls `vfx_draw_view_kind_method` 0x8027b740 for methods 0xc and
  0xd with kind 3 (0x80279520, 0x8027954c). That function sets the selector (CB+0xc0) to
  `[mgr + {0x1404, 0x1404, 0x1404, 0x1408}[kind - 1]]` (0x8027b918..0x8027b93c), so kind 3 reads `[mgr+0x1404]` and
  kind 4 reads `[mgr+0x1408]`. The manager's constructor `vfx_manager_init` 0x8087c1d0 sets both
  selector words to 1 (0x8087c2cc, 0x8087c2d4), and no later writer was found (I). This matches the captured `_1`
  keys in the depth pass, for example `Env_Grass_00/Debris_Grass_M` v239.

`pass_water_depth_copy`, the half-res particle pass, passes selector 1 for methods 1, 0x16 and 7. That this is the
`_1` column of DrawPass 21, 26 and 28 is I.

### Render state, C

`vfx_particle_renderer_res_init` 0x8128e0c0 (HistoricalStripe1 / 2 and StripeConnection have the same code) reads these
renderer channels (`vfx_renderer_channel_int` / `_bool`) and builds the blend, depth / stencil and polygon states
(`f_802fd650`):

| Channel | Becomes |
|---|---|
| `RenderSettings/IsZBufferTestEnabled`, `IsZBufferWriteEnabled` | depth test / write enable |
| `RenderSettings/ZBufferTestPassType` | 0 never, 1 always, 2 equal, 3 not-equal, 4 less, 5 less-equal, 6 greater, 7 greater-equal (byte table 0x0604030105020700) |
| `RenderSettings/IsBlendEnabled` | blend enable |
| `RenderSettings/BlendType` | 0 normal (SRC_ALPHA, 1−SRC_ALPHA; alpha ONE, 1−SRC_ALPHA), 1 additive (SRC_ALPHA, ONE; alpha ONE, ONE), 2 subtractive (as 1 with REVERSE_SUBTRACT), 3 multiply (ZERO, SRC_COLOR), 4 screen (1−DST_COLOR, ONE), 5 premultiplied (ONE, 1−SRC_ALPHA) |
| `DisplaySurfaceType/DisplaySurfaceType` | cull: 0 none, 1 back, 2 front |
| `ParticleRenderingEnabled/IsParticleRenderingEnabled` | checked by the init |

The factors are in Vulkan / nn::gfx numbering (they coincide). `ptcl.py` holds the maps (`BLEND_TYPES`, `Z_TEST_PASS`,
`DISPLAY_SURFACE_CULL`).

### Curves

- Every channel in every file is a constant kind (< 0x33; 10.9 M of 10.9 M) (C). The kinds 0x33-0x7c have handlers
  (`f_813581e0`, `f_8134b500`, `f_8133a2b0`, `f_813396d0`, ...) that no file uses.
- The animated values are baked into the shader code as literals: Navi's pulse `0.975 − 0.025 cos`, the noise scroll
  0.02 / 0.01 and the inner colours are VS / FS constants (C). So the CPU evaluates no curve to draw a file's emitter.
- The evaluator families, from the executable's `SetEvaluator` overloads (C): constant arrays of bool, int, float,
  Float2-4 and Float4x4; key arrays (`FloatKey`, `Float4Key`, …) with 1-4 `string_view`s naming the time inputs; a value
  array (I: a random choice or a weighted table); a bare `string_view` (a native or expression function;
  `ExpressionCodeBinaryResData`, `expression::DefaultBackend`).
- The curves that matter are the ELink asset params with reference type 2: the clouds' RotationY, Alpha and
  ShaderParam0..7, `Env_Fog_02`'s Alpha, `Env_Dust_Outside_01`'s EmissionRate. They are decoded in
  [vfx-sim.md](vfx-sim.md) "Curve params (reference type 2)". `Obj_Sun`'s Red / Green / Blue are not read yet.

## Where the game reads the channels

For patching or porting the parts of the loader the zoo does differently (C):

| Function | What it does |
|---|---|
| `vfx_channel_path_join` 0x81463f30, `vfx_channel_path_join3` 0x81463f80 | "<owner>/<path>" and "<a>/<b>/<c>" in a 0x100 buffer |
| `cityhash64` 0x80882590 | the path hash: FarmHash64 (equal to CityHash64 v1.1 up to 32 bytes) |
| `vfx_channel_table_find` 0x812f0130 | (table, out, hash, 1): the table's map at +0x58; 0 and *out = the value when found |
| `vfx_renderer_channel_int` 0x81256370, `_bool` 0x81256450 | renderer vfunc +0x40 / +0x48: "<prefix>/<path>" (prefix from vfunc +0x2b8) through the emitter's vfunc +0x210 / +0x218 |
| `vfx_emitter_channel_hashes` 0x81269280 | hashes the emitter's "<emitter>/Module/Channel" paths into its fields from +0x320 |
| `vfx_particle_renderer_hashes` 0x8128fcf0 | `ParticleRotation/ParticleInitialRotation` (+0x160) and `ParticleScale/ParticleScale` (+0x168) |
| `vfx_attr_channel_defaults` 0x81337e80, `vfx_channel_float3_const` 0x812c6030, `vfx_const_table` 0x812c6650 | the constant kinds (the table: 171 floats at 0x83e7aaf8) |
| `vfx_random_resource_init` 0x8127e120 | caches the `RandomType` / `RandomSeed` channels at +0x20 / +0x28 |

About 60 channels per emitter are named by hashing the executable's identifier strings with the module types; the rest
(about 90 %) are read only by the shaders, by offset, and their names are not shipped (C). `ptcl.py --names <list> -v`
prints them; `work/handover/tools/vfx_channel_names.py --list <files>` makes the list.

## Recipe: CPU emission

Read in `vfx_emitter_calc` 0x8125f0e0, `vfx_particle_init_callbacks` 0x812618c0, the module vtables and
`vfx_emitter_init` 0x8125b9c0 (C unless marked). Fields are emitter-instance offsets (`e+…`). The zoo's closed form
covers the one-time single-particle case; a continuous emitter needs all of it.

### The per-frame calc (step `s` = the calc job's float step)

`vfx_calc_job` 0x8007f340 calls each system's calc (vtable +0xd8) with the step in s0; its source is in
[vfx-sim.md](vfx-sim.md) "Inputs a code-only run needs".

1. `e+0xe4 += s`.
2. CPU emitters only (`e+0x20 == 1`): per live slot, the modules' particle-calc hooks.
3. **The live list (s15)** for GPU emitters: clear `e+0x2c8` (`e+0x2d0` entries of 16 bytes), count `e+0xd0 = 0`. If
   the ring is not empty (`tail = e+0xcc >= 0`, `head = e+0xc8`): advance `tail` over dead slots (birth < 0, or age =
   t − birth outside [0, life)) up to `head`, store it, then write every index from `tail` to `head` (mod `e+0x7c`, the
   record count) at a 16-byte stride; `e+0xd0` = their number. Slots in between that died are still listed: the
   compute and the VS cull them by birth / life. A single-slot ring is listed only if alive. I: `e+0xd0` is the draw's
   instance count.
4. The modules' emission hooks (vfunc +0x338: EmissionTimeBased `vfx_emission_time_calc` 0x8128b800,
   EmissionDistanceBased `vfx_emission_distance_calc` 0x8128a600), then the other per-frame hooks (+0x340, +0x360 /
   +0x4d8 renderers, +0x368 / +0x4e0).
5. `e+0xe8 += s` (the emitter time `t`, written to s11 `BasicChannels/Time`). Before it, an end check: unless the
   emitter resource's byte +0x19 is set (and +0x1a clear) or `e+0x26`, an emitter with `t >= e+0xec` goes to
   `f_81260460` instead (I: the finished emitter's last frame). Emission in step 4 used the time before this increment.
6. The emitter matrix (`e+0xa80..`) from `EmitterTransform` (scale, rotation + `RandomRotation × e+0x568..0x570`,
   position + `RandomPosition × e+0x548..0x550`).

### EmissionTimeBased

Resource (`vfx_emission_time_res_init` 0x8128b0c0) and instance (`vfx_emission_time_init` 0x8128b410) fields: +0x30 →
`EmissionRate`, +0x48 IsOneTimeEnabled, +0x49 the infinite-lifespan flag, +0x4c EmissionDuration, +0x50
float(EmissionInterval), +0x54 float(RandomEmissionInterval), +0x58 EmissionRateRandom, +0x5c the current interval,
+0x60 the particle accumulator, +0x64 the phase, +0x68 first-emission-done, +0x6c float(StartFrame), +0x70
float(StartFrame + Duration). Start and reset (`vfx_emission_time_start` 0x8128b5b0, `vfx_emission_time_reset`
0x8128bd40): +0x5c = +0x64 = interval, +0x60 = 0, +0x68 = 0.

Per frame, at emitter time `t` (before the increment) and step `s`:

```
if !emission_enabled (e+0x83) or t < start: return
if one_time and first_done and end <= t: return
phase   = fmod(+0x64, +0x5c)
rate    = EmissionRate * eset_rate_scale            (f_81270fe0)
k       = 1 - r * EmissionRateRandom / 100   with r = rand01()   -- the draw only when EmissionRateRandom != 0
count   = int(+0x64 / +0x5c) * k * rate             (summed one interval at a time)
if !first_done:
    if interval >= s: count = max(count, 1)
    else: f = ((min(end, t + s) if one_time else t + s) - start) / interval
          count = max(rate * f, rate) if one_time else rate * f;  phase += fract(f)
    first_done = 1
acc += count; n = floor(acc)
if n >= 1:
    vfx_particle_init_callbacks(e, n, ...)
    +0x5c = (EmissionInterval + round(rand01() * RandomEmissionInterval)) * eset_interval_scale   -- always one draw
    acc -= n
+0x64 = phase + (min(s, max(0, end - (t + s))) if one_time else s)
```

The record count is `vfx_emission_time_max_particles` 0x8128b770: 2·ceil(rate) + ceil(rate) · emissions per lifetime,
rounded up by the buffer setup.

### A new batch (`vfx_particle_init_callbacks(e, n, info)`)

1. `info+0x20` = one `rand01()` for the batch; `e+0xc4 = t`.
2. Modules with bit 2 of byte +0xa: vfunc +0x3b8 (per batch; the divided circle uses it).
3. If `EmitterTransform/IsRandomWidthUpdateEnabled`: six `rand11()` into `e+0x548..0x550` and `e+0x568..0x570`.
4. Modules with bit 1 of +0xa: vfunc +0x3b0, may change `n` (some shapes).
5. Per particle:
   1. **Slot** = `vfx_particle_slot_alloc(e, head + 1)` 0x81261700: the first index from `head + 1` (mod the record
      count) whose birth < 0 or whose age is outside [0, life); −1 when all are alive (the batch stops). Records fill
      0, 1, 2, … and wrap, reusing dead ones. `head = slot`; `tail = slot` if the ring was empty.
   2. The shape (bit 3 of +0xa, vfunc +0x3c0): position and direction. EmitterShapePoint (`vfx_shape_point_emit`
      0x81282230): position = `RandomEmissionPositionRadius` × `vfx_random_unit_vector` 0x81464180 (z = rand11, angle
      = 2π·rand01: 2 draws), then direction = normalize(rand11, rand11, rand11) (3 draws). The divided circle is in
      vfx-sim.md.
   3. The modules' particle-init hooks in module order (vfunc +0x358, modules with bit 1 of byte +9), then the
      renderers' (+0x380):

      | Module (vtable) | Particle init | Draws |
      |---|---|---|
      | Randomness (0x84886d88) | `vfx_randomness_particle_values` 0x8127e720: ParticleRandomValueX..W = rand01 ×4 | 4 |
      | EmitterMatrixPerParticle (0x84894bc8) | `vfx_matrix_per_particle_init` 0x8128d140: birth = `t`; the emitter matrix into +0x10..+0x3f | 0 |
      | ParticleLifetime (0x84885da8) | `vfx_lifetime_particle_init` 0x8127d860: infinite (and emitter res +0x19) → life 0x0FFFFFFF; else int(int((100 − rand01·LifespanRandom)·0.01·ParticleLifespan)·eset_life_scale) | 0 / 1 |
      | InitialVelocitySetting (0x84882e08) | `f_8127a980`: velocity from the shape direction; two rand11 only when that direction is ~0 | 0 |
      | Vfx2Physics (0x8488ad08) | `vfx_physics_particle_init` 0x81281db0: RandomMomentum = R + 1 − 2Ru (I: u = ParticleRandomValueX) | 0 |
      | InheritEmitterVelocity (0x84886598) | `f_8127dd60` | 0 |
      | EmissionSettings | vfx-sim.md "EmissionSettings" | 0 |
      | Vfx2ParticleRenderer | `vfx_particle_renderer_particle_init` 0x81291250: the particle scale | 0 |

   4. The slot's birth, life, position, velocity and the hooks' values go into the record through the dirty-range
      setters (`f_805e8ba0` float, `f_812eecd0` int, `f_8003d280` float3).
   5. A hook returning failure kills the particle at once: birth = −1, life = 0.
6. **Death** is passive: a slot is dead when birth < 0, or `t − birth` is outside [0, life). The allocator reuses it and
   the list builder skips it at the tail. The GPU compute rewrites +0xf4 as int(float(life)) every frame, which turns
   the CPU's 0x0FFFFFFF into the 0x10000000 the captures show.

### Record and instance layouts

Named by the channel hashes (Glow, stride 0x100 / FairyDust, stride 0x120): `EmitterMatrixPerParticle0-2` +0x10 /
+0x20 / +0x30, `BasicChannels/ParticlePosition` +0x80, `ParticleVelocity` +0x90, `ParticlePositionDelta` +0xa0,
`Acceleration/ParticleVelocityDelta` +0xb0, the scale +0xc0 / +0xe0 and rotation +0xd0 / +0xf0 (renderer channels),
`Randomness/ParticleRandomValueX..W` +0xdc..+0xe8 / +0xfc..+0x108, `BasicChannels/ParticleBirthTime` +0xec / +0x10c,
`RandomMomentum/RandomMomentum` +0xf0 / +0x110, `ParticleLifetime/ParticleLifespan` +0xf4 / +0x114 (s32; 0x10000000
endless). The instance block (s11): `Randomness/EmitterRandomValueX..W` +0x60..+0x6c (FairyDust +0x6c..+0x78),
`BasicChannels/Time` +0x70 (+0x7c). Unused records hold `vfx_attr_buffer_init`'s 0x6f fill.

## Recipe: randomness

`vfx_random_property_init` 0x8127e430 (C):

- The system TinyMT (`[ctx]+8`) is seeded once with 0x12345678 at `vfx3_pools_create`.
- Each Randomness module's seed comes from the channel `RandomType`: 0 = a u32 from the system TinyMT (order-dependent:
  every earlier creation shifts it); 1 = the parent's seed (`[[ctx+0x18]+0x3b4]`, I: the eset's; `vfx_eset_create`
  0x8126f440 draws it from the system TinyMT at 0x8126f500); 2 = the channel `RandomSeed`.
- The seed goes to +0x38 and a TinyMT at +0x40 (`vfx_random_seed` 0x814e6a10), handed to `vfx_emitter_set_random`
  0x812620a0.

The emitter's random object (vtable 0x8489a3d8): +0x10 u32, +0x20 `vfx_random_f32` (rand01 = (u32 >> 8) / 2^24), +0x28
rand11 = 2·rand01 − 1, +0x30 u32 mod n, +0x38 ±1, +0x40 (u32 & 1) == 0. Each takes one TinyMT u32. The draw order for a
Point-shape emitter with one particle per batch (C):

| Draws | When | What |
|---|---|---|
| 0-5 | creation (`vfx_emitter_init`, end) | rand11 ×6: the EmitterTransform random factors |
| 6-9 | emitter start (`vfx_randomness_emitter_values` 0x8127e560) | rand01 ×4: `EmitterRandomValueX..W` (s11 +0x60) |
| 10 | first batch | rand01: the batch value |
| (+6) | if IsRandomWidthUpdateEnabled | rand11 ×6: the transform factors again |
| 11-15 | per particle | EmitterShapePoint: 2 + 3 |
| 16-19 | per particle | `ParticleRandomValueX..W` (record +0xdc..) |
| (+1) | per particle, finite lifespan | ParticleLifetime's rand01 |
| 20 | after the batch | EmissionTimeBased's next-interval rand01 |

Checked on the Sage capture: system TinyMT draw 7 = 0x9710aac8 = Glow_Outside's seed, draw 8 = 0xf7c38fb8 =
Glow_Inside's (draws 0-6 went to earlier creations, I). Glow_Outside's draws 6-9 and 16-19 equal s11 +0x60 and the
record's randoms; Glow_Inside's are 6-9 and 22-25 (it has IsRandomWidthUpdateEnabled). The sparkle's seed 0x2a20cb72
(found by brute force from its EmitterRandomValueX, Y) gives the record's draws 16-19 exactly (C).

To seed a code-only run: [vfx-sim.md](vfx-sim.md) "Inputs a code-only run needs" has the patch points. Tools:
`work/handover/tools/vfx_tinymt.py <seed hex> <n>`, `vfx_tinymt_seed.c` (brute force over all seeds; run as
`tmseed <A hex> <B hex> 8`), `vfx_tinymt_sys.c` (a value's draw index in the system stream).

## Recipe: the compute update

`vfx_compute_pass` (lr 0x80665580) records one dispatch per GPU emitter (`vfx_compute_2x1`) on the file's compute
program; it updates every live record in place (C). Static compute variation 6 (`755a777a`, stride 0x100) and 274
(stride 0x120) are the same algorithm (C for the code, I for the global words):

1. One thread per record: index = workgroup·64 + local id; record = storage + index × stride.
2. `t` = c14 +0x16c (the time at the frame's start, s11.t − 1) and the step = c14 +0x15c (1). Compute 274 reads them at
   literal offsets of c14; compute 6 takes the address from c0+0xc0 plus its c1 offset (t there, the step 16 bytes
   before).
3. Dead (no write) if birth < 0, `t < birth`, or `t − birth >= float(life)`.
4. `d = velocity · (RandomMomentum · step)`; position += d; velocity written back (no forces in these variations);
   life rewritten as int(float(life)) (clamped to s32, NaN → 0).
5. **ParticlePositionDelta (+0xa0)**: `d` if `|d| >= 1e-8` (not normalised), except when `0 < step·|vel| < 0.001` and
   `|d| < 0.001`: then `vel·step` (normalised × 1e-6 when `|vel·step| < 1e-8`); if `|d| < 1e-8`: keep the old +0xa0
   when its length >= 1e-8, else `vel·1e-6/|vel|`, else `pos·1e-6/|pos|`, else (0, 1e-6, 0) (what the captures show).

With velocity 0 the record never changes after emission, so a closed form is exact. The draws read the other copy of
a double-buffered record buffer (I: the compute writes s8 = 0x68553000+0x4000, the draws read s12 =
0x6854e200+0x4000). Modules that need history (Vfx2Physics with drag, CurlNoise / GpuNoise, GlobalWind, WaterFlow,
FluidInteraction, MagneticForce, collision, a moving emitter with ParticleFollowType, InheritEmitterVelocity,
EmissionDistanceBased, the historical stripe renderers) need the compute run every frame.

## Recipe: Navi's glow and sparkle

The ELink user `Npc_Navi` names `Npc_Navi_Wait_00` (static; `Npc_Navi_Wait_01` in Dm_Npc_Navi), `Npc_Navi_Trail_00 /
01`, Talk_00 / 01, LockOn_*, Attention_* and demo variants. Wait's emitters are PointLight (LightRenderer), Glow_Outside
and Glow_Inside (octagon mesh `Shape_Plane_Octagon_Low_Mesh_00`, 24 u32 indices, 9 vertices). The Sage capture's
draws (C):

| Draw | Program | VS / FS keys | Emitter, variation | Target | Blend |
|---|---|---|---|---|---|
| 1344 | `b26602e2` | 376a150f / 85ee1d5a | Glow_Outside `_1` v379 | half res, rt 42 | SRC_ALPHA / ONE |
| 1346 | `88d8dec2` | fe727cd0 / 12eee547 | Glow_Inside `_1` v381 | half res | SRC_ALPHA / ONE_MINUS_SRC_ALPHA |
| 1355 | `93dc0d46` | 8988fc48 / 5df53670 | `Npc_Navi_Trail_00/FairyDust_Follow_00` `_0` v375 | full res | SRC_ALPHA / ONE, cull 2, 4 vertices |
| 1357 | `3c7a05d5` | 376a150f / a47e0f10 | Glow_Outside `_0` v378 | full res | SRC_ALPHA / ONE |
| 1359 | `cdf1f603` | fe727cd0 / 45843d11 | Glow_Inside `_0` v380 | full res | SRC_ALPHA / ONE_MINUS_SRC_ALPHA |

Depth test on, write off; cull none except 1355. Both Glow emitters are DrawPass 28. `Npc_Navi_Wait_01`'s FS code is the
same but its VS is not: the VS bakes the eset's constants. The compute is static's `755a777a`. The PointLight emitter
is neither dispatched nor drawn (I: it feeds the light list; its `_0` value a6ee70e22f3871b3 is not a key of static's
draw container).

**Emission.** Glow and FairyDust_Follow_00 are one-time (interval 1 / 10, duration 1, rate 1) with an infinite
lifespan: one particle at t = 0 into record 0, live list [0], one instance, no later emission or death. Seeds and
randoms: "Recipe: randomness".

**Bindings** (VS / FS; storage slots differ per program, bind by name): c13 `NnVfx3ViewParam` (per pass; the viewport
and matrices differ between half and full res), c14 `NnVfx3EmitterInstanceNativeChannel` (0x1d0), FS c12 `Context`, c15
`Env` (+1504..+1676 read), s11 `NnVfx3EmitterInstanceChannel` (0x80; +0x70 the time 1204.07), s12
`NnVfx3ParticleChannel` (0x4000, 64 records), s15 `NnVfx3ParticleContext` (0x400: u32 record index at instance × 16).
c14 in the Sage capture: three copies of the emitter matrix at +0x00 / +0x40 / +0x80 (translation (0.554015, 101.292,
−0.14841)), identities at +0xc0 / +0x100, +0x140 scale A (1, 1, 1) and +0x14c 1, +0x160 scale B and +0x16c t − 1,
+0x170 colour (1, 1, 1, 1), +0x1a0 / +0x1a4 alpha multipliers (1, 1), +0x1c0 (0.835, 0, 0.471).

**Textures.** Glow_Outside: VS `Noise_Gaussian_00_Fi`; FS `Gradation_Ramp_Color_00_Fc` (2×256, clamp),
`Noise_Cloud_02_Fi`, `Flare_Ghost_Noise_00_Fc`, the sky in-scatter, the three 128×72×96 froxel volumes, the depth
(soft particles). Glow_Inside: `Gradation_Ramp_Color_01_Fc`, `Noise_Gaussian_00_Fi`. The sparkle: `Glow_Sphere_03_Fi`
and, at c2+0x48, a distortion map (see "Open questions"); no depth.

**The Glow VS (378; 380 with Inside's literals), C:**

1. idx = s15[instance·16]; rec = s12 + idx·0x100.
2. age = s11.t − c14[+0x14c] − rec.birth (1203.074 at the capture); cull if birth < 0, t' < birth, or age > life.
3. world = c14 matrix · rec.position = c14's translation; cull if behind the eye (c13 +0x00, +0x10).
4. pulse = 0.975 − 0.025·cos(age·0.20943953) (period 30).
5. scale = rec.scale · pulse · c14[+0x160] · c14[+0x140] · (dist + 0.05)/dist (pushed 0.05 towards the eye).
6. Vertex: the mesh xy displaced by `Noise_Gaussian_00_Fi`'s alpha at uv·0.2 − 0.1 − (age·(0.02, 0.01) +
   (fract(sin(r0·555.555)·333.333), fract(sin(r1·444.444)·444.444))·2 − 1) + 0.5, times 0.1 / max(|xyz|, 0.001),
   applied as x, y · (1 + n) when |xyz|² >= 0.01; rotated by rec.rotation and laid on a camera-facing basis (eye −
   world, and c13's view row +0x44 / +0x54 / +0x64).
7. Near the eye (dist < 2) the quad shrinks: offset · min(dist, 2)·0.5 / ((dist + 0.05)/dist).
8. clip = c13 projection (+0x80) · c13 view (+0x40) · pos; near fade v = saturate(view_z·−2 − 1), culled at v <= 0.
9. Outputs: Generic0.x = pulse · c14[+0x1a0] · c14[+0x1a4] · v, Generic2 = c14 colour (rgb, a·0.2), Generic3 = uv,
   Generic6 = mesh xy, Generic13 = clip, Generic15 = world.

**The Glow FS (378):** colour = the ramp at (0, f), f from the radial distance; alpha = Generic2.w ·
`Noise_Cloud_02_Fi`.a (uv·(2, 1.2) + scroll) · f³ · soft depth (saturate(|Δdepth|·5)) · Generic0.x · position.w; then
the fog / in-scatter / volume terms from c15 and the 3D textures; out alpha forced to 1 when |a − 1| < 1e-6. Port it from
`work/handover/vfx_ir/static_s_378_fragment.ir.c`.

**The sparkle VS (375)** (record stride 0x120; one endless camera-facing quad with procedural stars):

1. `idx = s15[instance·16]`, `rec = s10 + idx·0x120`; Generic4.x = idx.
2. `age = s9.t − c14[+0x14c] − rec.birth`; culled (position (0, 0, 5·far)) if birth < 0, `s9.t − c14[+0x14c] < birth`, or
   age > float(life).
3. Centre `C = R_birth · rec.position + c14 translation` (R the 3×3 of record +0x10..+0x3f; ParticleFollowType 2).
4. `d = C − eye`; culled if `dot(d, c13 +0x10) <= 0`; `n = d/|d|`; `C' = C + 0.06·n` (culled again if behind), grown by
   `g = |d + 0.06·n| / |d|`.
5. Basis: `F = normalize(eye − C)`, `U` = c13 (+0x44, +0x54, +0x64), `Rt = normalize(cross(U, F))`, `Up = cross(F, Rt)`.
6. Corner from the vertex id: `cx = vid&1 ? +0.5 : −0.5`, `cy = vid&2 ? +0.5 : −0.5`; `qx = g · scale.x · c14[+0x160] ·
   c14[+0x140] · cx`, `qy = g · scale.y · c14[+0x164] · c14[+0x144] · cy`.
7. Rotation: `a = rot.x · sx`, `b = rot.y · sy`, `c = rot.z · sz`, `s_i = +1` if `int(r_i·10000 − 5000)` is even else −1
   (r = randoms +0xfc, +0x100, +0x104). The corner maps to `qx·(cb·cc·Rt + (ca·cb·sc + sa·sb)·Up + (sa·cb·sc − ca·sb)·F)
   + qy·(−sc·Rt + ca·cc·Up + sa·cc·F)`. Navi's rotation is 0.
8. `P = C' + that`; Generic17 = P; clip = c13 proj · c13 view · P.
9. Generic12 = uv = (`vid&1 ? 1 : 0`, `vid&2 ? 0 : 1`); Generic14 = uv − (fract(sin(r0·666.666)·444.444)·2 − 1,
   fract(sin(r1·555.555)·555.555)·2 − 1); Generic2.w = Generic11.w = c14 +0x17c; Generic9.x = c14 +0x1a4.

**The sparkle FS (375)**, in screen space around the projected centre; `r0..r3` = the record's randoms:

1. `s = saturate(−10 · view_z(C))²`.
2. `P = ((frag_ndc.x − C_ndc.x)·0.5·1.7777778, (C_ndc.y − frag_ndc.y)·0.5)` (the 16/9 is a literal).
3. Mask `m = Glow_Sphere_03_Fi(uv).a · Generic2.w`; distortion `D = 3 · tex(c2+0x48, Generic14).xy`.
4. Two star layers, A (angle `2π·r2`, scale `300·s`) and B (angle `2π·r3`, scale `500·s`). Per layer (θ, k):
   - `u = (P.x·sinθ + P.y·cosθ)·k`, row = ceil(u), `h = fract(sin(row·91.2228)·43758.547)`; `v = (P.x·cosθ −
     P.y·sinθ)·k + rX·h` (rX = r0 for A, r1 for B);
   - `x0 = sin((r0·2π + ceil(v)·1.7 − row·0.01) mod 2π) · 10000`, then `y_k = 1 − fract(x_k)`, `x_(k+1) = 100.3·y_k`:
     y0 the twinkle phase, y1 presence, y2 hue, y3 size;
   - `w = 1/(0.5·y3² + 0.5)`; local `(fract(u)·2 − 1, fract(v)·2 − 1)·w + D.yx`; distance `ρ`;
   - `τ = |fract(age/60 + y0)·2 − 1|`, `tw = 0.01·(1 − τ) / (1 − 0.99·(1 − τ)²)`;
   - presence `saturate((y1 − (1 − 1.1·m))·10)`;
   - `IA = (1 − saturate(6ρ − 5))⁶ / (2 − saturate(1.2ρ)²) · tw² · presence`; `IB = (1 − saturate((ρB − 1)/(0.2 −
     1.2·min(0, 1 − 2s))))⁶ / (1 + (1 − saturate(ρB)²)·max(0, 1 − 2s)) · tw² · presence`, `ρB = (1.2 − 1.2·min(0, 1 −
     2s))·ρ`.
5. Colour per star: `q = saturate(y2)`, `T = saturate(age/100)`: `rgb(q) = lerp((180 − 170q, 240 − 220q, 360 − 300q),
   (40 − 35q, 70 − 60q, 90 − 60q), T)`. `c = rgbA·IA + rgbB·IB`, then `c *= s² · max(IA + IB, 1) · (max3(rgbA) +
   max3(rgbB)) / max(0.27·c.r + 0.55·c.g + 0.1·c.b, 1e-5)`.
6. `α = saturate((IA + IB) · Generic11.w · Generic9.x)`; discard if α <= 0.
7. The same fog / in-scatter / volume tail as the Glow FS, on `c` with Generic17 as the world position
   (`static_s_375_fragment.ir.c` lines 301-490).

## Open questions

- **The DrawPass 5 haze** over the HF far mountains is too strong in the zoo (slice 58). I: the draws the zoo lacks
  lie in front of it ([fog.md](fog.md) "The haze draws of Hyrule Field the zoo still lacks"). Check again once the
  blend states and those draws are in.
- **The renderer flags 5 and 6** (instance vfunc +0x2e0, `f_81255240`: the table at instance +0x10) pick the gsys
  blend state. Which file channel fills them is not read.
- **The emitter time.** The zoo passes the HF capture's 1144.35 (`--vfx-time`) to every scene's emitters. The game's
  is the calc job's accumulated step since the eset's creation (C, "Recipe: CPU emission"); the creation frame per
  scene is U. Whether the shaders use the age beyond the 10-frame FadeIn is not checked.
- **c14 +0x15c / +0x16c** against s11 `BasicChannels/Time`: (1, t − 1) in both captures; I: +0x15c is the step and
  +0x16c the time at the frame's start.
- **Emission modules** not in Navi's or the fog emitters: other shapes' +0x3c0 / +0x3b0, Spin, GpuNoise,
  EmissionDistanceBased in detail; the CPU-emitter path (`e+0x20 == 1`, `f_8125ff80`); the emitter's end (`e+0xec`,
  `f_81260460`); the eset scales (`f_81270fe0` rate, `f_81270ff0` interval, `f_81271000` life).
- **The sparkle's texture:** the file names `Noise_Perlin_Distrotion_03_Dst` for Texture3; the capture bound
  `Noise_Abstract_FlowMap_00_Dst` at c2+0x48.
- **The half-res particle composite** (DrawPass 21 / 26 / 28 `_1`): I, `dof_final` samples image #2092 (960×540
  RGBA16F, written by `render_buffer_color` 3), which is probably rt 42's colour. To settle it, log the colour
  attachment's image per drawlog "rt N".
- **The LightRenderer** (PointLight): what it writes and where it enters the scene pass.
- **RandomMomentum's u** (I: the float at `[info+0x28]+0x18`, ParticleRandomValueX; equal to the capture on seeds 403
  and 793).
- **The instance count** of a draw (I: `e+0xd0`); the drawlog does not print it.
