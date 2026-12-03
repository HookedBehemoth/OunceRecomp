# VFX: what is not in libs

How effects are emitted, updated and drawn is in [the effects reference](../../libs/docs/vfx.md) and in `libs/src/vfx`.
This page keeps the `STOPGAP` sources, the shader recipes and the open questions. ELink (which effects exist) and
ground emission are in [vfx-sim.md](vfx-sim.md). The fog pre-pass pair is in [fog.md](fog.md).

Tools: `tools/dump/ptcl.py` (the file format; `--keys`, `--census`, `--extract`, `-v`), `tools/dump/elink.py`. Decompiled
shaders: `work/handover/vfx_ir/` (made with `work/handover/tools/stagetool.cpp`).

Marks: C = read in the code, the shaders, the files or a capture; I = inferred; U = unknown.

## STOPGAP(vfx-wind): c14 +0x1c0

`vfx_system_wind_set` 0x812ac520 is called only from `f_832c4c40` (0x832c7234), with the world's wind object
`[[[g_84c9e898]]+0x578]`: direction (vfunc +0x100) × speed (+0xf8). The old renderer used the HF capture's (−4.82764, 0, −2.53643, 0).
To close it, model the wind object.

## STOPGAP(vfx-camera-area): the Camera user's area values

The Camera user's trees switch on 環境エフェクトの種類 (global) and 雲環境の種類 (local). Their writers (`f_80e3a970`,
`f_80e90180`, `f_81002c60`, `f_80e8dee0`) are not traced. The old renderer picked by the map's name (I, from captures):

| Scene | 環境エフェクトの種類 | 雲環境の種類 |
|---|---|---|
| Hyrule Field | `HyruleField` | `HyruleField` |
| Kokiri Forest | `KokiriForest` | `Kokiri` |
| Kakariko Village | `KakarikoVillage` | `FixedSunMid` or `FixedSunHigh` |

It assumes clear weather (rates 0), 天候 "Bluesky" and dry land (water rate −1).

## STOPGAP(vfx-tie): the draw list's order on equal keys

List, key and sort are `System::BuildDrawList` and `SortDrawList`. Equal keys have no fixed order (introsort). The old renderer kept
the HF capture's rt 44 order: the order the esets entered the system's group lists (I). Two facts are open: eset +0xa0 is
the translation (w unused), c13 +0x60 is the view's column 2, so the term is a view depth only if the matrix is stored
transposed (I); and eset +0x28 and +0x38's writers (`vfx_eset_create` 0x8126f440 sets 0.0 and 0). The old renderer took the eset
term as 0, which agrees with HF's order. To close it, trace the group list's insertion and the column question.

## STOPGAP(vfx-c13-30): c13 +0x30

`draw_method_dispatch` sets π/2, then `vfx_view_param_finish` 0x8027cde0 takes `[[sys+0x1030]+0x22d0]`. Its writer is not
traced. The HF capture holds 0x3fc8f5c3 (1.57), which the old renderer wrote.

## STOPGAP(vfx-cb3): the u7 block

`NnVfx3CustomShaderConstantBuffer3` (0x200 bytes); names CustomShaderConstantBuffer0..4 are bound by
`vfx_custom_shader_slot_names` 0x801a2530. The writer is not traced. Contents look like gsys's: camera direction and eye
+0x00 / +0x10, matrices +0xc0 / +0x100, wind +0x140 (I). The old renderer bound HF's rt 44 block for every draw.

## What the old renderer did not draw

In the fog pair: the continuous emitters, RandomType 0 and 1 emitters (`HrlField_Desert_00`'s `Single_SmokeFar_*`, 7 draws of
HF rt 44), the eset cull's method 5 exemption ([fog.md](fog.md)), the DeathMountain clouds and the sun. Outside the pair it draws
no particle. In the Kokiri capture these programs match by shader key (C, `ptcl.py --keys` over 543 files):

| Program | Pass | Emitter, variation |
|---|---|---|
| `7eba43f8` / `8c51d220` | rt 0 | `Env_LeafFall_Ply_00/LeafMain_Green_Copy2` `_1` v263 / `_0` v262 |
| `56a351bf` / `eb5d8904`, `2e56722b` / `3bc546b9` | rt 0, half rt 50 | `FishMigration_00` / `_01` `Fish` `_0` / `_1` |
| `c13bf5fa`, `6e8edac7`, `8eb68d09` | rt 0 | `Env_KokiriForest_Insect_OutdoorOnly` v256, v257, v258 |
| `f4ac85cb`, `51b6efd7` | rt 35 | `Anml_KokiriInsectC_Move_00/Glow`, `D` |
| `8aeb6b45` | rt 35 | `Env_Fog_Kokiri_00/Single_Smoke` v236 |
| `7732511a` / `9664d94c` | rt 37, rt 4 | `Env_CloudSetSky_01/FarCloud` `_0` v161 / `_1` v162 |
| `93dc0d46` | rt 60 | `Npc_Navi_Trail_00/FairyDust_Follow_00` v375 |
| `325574c7`, `25c55a26`, `a4c901de`, `2cf0528d` | rt 60 | dust: v206, v194, v209, v212 |

### The eset cull

Code: `gsys::CullVfxEmitterSet`. Also before drawing: eset +0x19 and +0x1a bit
0 clear and |alpha| > eps, then the system callbacks. The occlusion grid test runs only with eset +0xb0 == 1 (writer not
found). The old renderer had neither it nor the clip planes (views with +0xa8 ≠ −1).

### The DrawPass values and the `_1` variation

The table is in the [reference](../../libs/docs/vfx.md). Value 6 (before DOF) is named from the code path only. Variations
are named `_N`; `f_8087fec0` fills the table. `pass_water_caller` 0x80279b30: key 1 draws `_0` of methods 0xc, 0xd; keys 2
and 3 tail-call `pass_water` 0x80279400, which turns colour writes off and draws them with kind 3, so selector
`[mgr+0x1404]` (1). `pass_water_depth_copy` passes 1 for methods 1, 0x16 and 7 (the half-size pass, I for 21, 26, 28).

### Render state

`vfx_particle_renderer_res_init` 0x8128e0c0 reads: `IsZBufferTestEnabled`, `IsZBufferWriteEnabled`; `ZBufferTestPassType` (0
never, 1 always, 2 equal, 3 not-equal, 4 less, 5 less-equal, 6 greater, 7 greater-equal); `IsBlendEnabled`; `BlendType` (0 normal
SRC_ALPHA, 1−SRC_ALPHA; 1 additive; 2 subtractive, reversed; 3 multiply; 4 screen; 5 premultiplied); `DisplaySurfaceType`
(0 none, 1 back, 2 front); `IsParticleRenderingEnabled`. `ptcl.py` has the maps. The old renderer fixed BlendType 0 and
LEQUAL except on the fog pair.

### Where the game reads the channels

| Function | What it does |
|---|---|
| `vfx_channel_path_join` 0x81463f30, `_join3` 0x81463f80 | "owner/path" in a 0x100 buffer |
| `cityhash64` 0x80882590 | the path hash (FarmHash64, same up to 32 bytes) |
| `vfx_channel_table_find` 0x812f0130 | (table, out, hash, 1) |
| `vfx_renderer_channel_int` 0x81256370, `_bool` 0x81256450 | renderer vfuncs +0x40 / +0x48 |
| `vfx_emitter_channel_hashes` 0x81269280, `vfx_particle_renderer_hashes` 0x8128fcf0 | fill the hash fields |
| `vfx_attr_channel_defaults` 0x81337e80, `vfx_channel_float3_const` 0x812c6030, `vfx_const_table` 0x812c6650 | constant kinds (171 floats at 0x83e7aaf8) |
| `vfx_random_resource_init` 0x8127e120 | caches `RandomType`, `RandomSeed` |

Curves in files: every channel is a constant (kinds 0x33–0x7c have handlers no file uses). What moves is in the shaders.

## Recipe: CPU emission

In libs: `Emitter::Calc`, `EmitParticles`, the modules (`vfx_Emission.h`). Two things in older notes were wrong. Emission
runs before the live list is built. An emitter that reaches its duration restarts, unless its owner is endless.
"The per-frame calc", "EmissionTimeBased" and "A new batch" are those functions.

Record layout (Glow, stride 0x100; FairyDust 0x120): `EmitterMatrixPerParticle0-2` +0x10..+0x30, `ParticlePosition` +0x80,
`ParticleVelocity` +0x90, `ParticlePositionDelta` +0xa0, `ParticleVelocityDelta` +0xb0, scale +0xc0 / +0xe0, rotation
+0xd0 / +0xf0, `ParticleRandomValueX..W` +0xdc / +0xfc, birth +0xec / +0x10c, `RandomMomentum` +0xf0 / +0x110, life +0xf4 /
+0x114 (0x10000000 endless). Instance block: `EmitterRandomValueX..W` +0x60 (+0x6c), `Time` +0x70 (+0x7c). Unused records
hold 0x6f bytes.

## Recipe: randomness

The draw order is in the [reference](../../libs/docs/vfx.md). `vfx_random_property_init` 0x8127e430 makes the seed; type 1
takes `[[ctx+0x18]+0x3b4]` (the eset's, drawn at `vfx_eset_create` 0x8126f500). Sage capture: system draw 7 = 0x9710aac8 =
Glow_Outside's seed, 8 = 0xf7c38fb8 = Glow_Inside's. Glow_Outside's draws 6–9 and 16–19, and Glow_Inside's 6–9 and 22–25
match the capture; the sparkle's seed 0x2a20cb72 gives 16–19. Tools: `work/handover/tools/vfx_tinymt.py <seed> <n>`,
`vfx_tinymt_seed.c`, `vfx_tinymt_sys.c`. To seed a code-only run: [vfx-sim.md](vfx-sim.md) "Inputs a code-only run needs".

## Recipe: the compute update

Static compute variations 6 (`755a777a`, stride 0x100) and 274 (0x120) are the same (C; I for the global words):

1. One thread per record. t = c14 +0x16c (time at the frame's start, t − 1), step = c14 +0x15c (1).
2. Dead: birth < 0, t < birth, or t − birth ≥ life: no write.
3. d = velocity · (RandomMomentum · step); position += d; life = int(float(life)), clamped.
4. `ParticlePositionDelta` = d when |d| ≥ 1e-8, except when 0 < step·|vel| < 0.001 and |d| < 0.001: then vel·step
   (normalised × 1e-6 below 1e-8). When |d| < 1e-8: keep the old one if its length ≥ 1e-8, else vel·1e-6/|vel|, else
   pos·1e-6/|pos|, else (0, 1e-6, 0).

With velocity 0 a record never changes. Draws read the other copy of a double-buffered record buffer (I). Modules with history
need the compute every frame: Vfx2Physics with drag, noise, GlobalWind, WaterFlow, FluidInteraction, MagneticForce,
collision, moving emitters, InheritEmitterVelocity, EmissionDistanceBased, the stripe renderers.

## Recipe: Navi's glow and sparkle

The user `Npc_Navi` names `Npc_Navi_Wait_00`, `Npc_Navi_Trail_00 / 01`, Talk, LockOn, Attention and demo variants. Wait's
emitters: PointLight, Glow_Outside, Glow_Inside (octagon mesh, 24 u32 indices, 9 vertices). Sage draws (C):

| Draw | Program | VS / FS | Emitter, variation | Target | Blend |
|---|---|---|---|---|---|
| 1344 | `b26602e2` | 376a150f / 85ee1d5a | Glow_Outside `_1` v379 | half res | SRC_ALPHA / ONE |
| 1346 | `88d8dec2` | fe727cd0 / 12eee547 | Glow_Inside `_1` v381 | half res | SRC_ALPHA / 1−SRC_ALPHA |
| 1355 | `93dc0d46` | 8988fc48 / 5df53670 | FairyDust_Follow_00 `_0` v375 | full res | SRC_ALPHA / ONE, cull 2, 4 vertices |
| 1357 | `3c7a05d5` | 376a150f / a47e0f10 | Glow_Outside `_0` v378 | full res | SRC_ALPHA / ONE |
| 1359 | `cdf1f603` | fe727cd0 / 45843d11 | Glow_Inside `_0` v380 | full res | SRC_ALPHA / 1−SRC_ALPHA |

Depth test on, write off, no cull except 1355. Glow emitters are DrawPass 28. The demo's `Npc_Navi_Wait_01` has the same FS
but another VS. Each is one-time with an infinite life: one particle at t = 0 in record 0.

**Bindings:** c13 view, c14 instance (0x1d0), FS c12 `Context`, c15 `Env` (+1504..+1676), s11 instance block, s12 records (0x4000,
64), s15 live list (u32 record at instance × 16). Sage c14: three matrix copies at +0x00, +0x40, +0x80 (translation
(0.554015, 101.292, −0.14841)), identities +0xc0 / +0x100, scale +0x140 / +0x160, +0x14c 1, +0x16c t − 1, colour +0x170,
alpha +0x1a0 / +0x1a4 1, wind +0x1c0 (0.835, 0, 0.471).

**Textures.** Outside: VS `Noise_Gaussian_00_Fi`; FS `Gradation_Ramp_Color_00_Fc` (2×256, clamp), `Noise_Cloud_02_Fi`,
`Flare_Ghost_Noise_00_Fc`, sky table, three 128×72×96 froxel volumes, depth. Inside: `Gradation_Ramp_Color_01_Fc`,
`Noise_Gaussian_00_Fi`. Sparkle: `Glow_Sphere_03_Fi` and a distortion map; no depth.

**Glow VS (378; 380 with Inside's numbers):**

1. idx = s15[instance·16]; rec = s12 + idx·0x100. age = t − c14[+0x14c] − birth; culled when birth < 0, t' < birth or age > life.
2. world = c14 · rec.position; culled behind the eye. pulse = 0.975 − 0.025 cos(age · 0.20943953).
3. scale = rec.scale · pulse · c14[+0x160] · c14[+0x140] · (dist + 0.05) / dist.
4. The mesh xy is displaced by the noise's alpha at uv·0.2 − 0.1 − (age·(0.02, 0.01) + (fract(sin(r0·555.555)·333.333),
   fract(sin(r1·444.444)·444.444))·2 − 1) + 0.5, × 0.1 / max(|xyz|, 0.001), as x, y·(1 + n) when |xyz|² ≥ 0.01; rotated by
   rec.rotation, on a camera-facing basis (eye − world, c13's +0x44 / +0x54 / +0x64).
5. dist < 2 shrinks the quad: offset · min(dist, 2)·0.5 / ((dist + 0.05)/dist).
6. clip = c13 projection (+0x80) · view (+0x40) · pos; near fade v = saturate(view_z·−2 − 1), culled at v ≤ 0.
7. Generic0.x = pulse · c14[+0x1a0] · c14[+0x1a4] · v; Generic2 = colour (rgb, a·0.2); 3 uv, 6 mesh xy, 13 clip, 15 world.

**Glow FS (378):** colour = ramp at (0, f), f from the radial distance; alpha = Generic2.w · `Noise_Cloud_02_Fi`.a
(uv·(2, 1.2) + scroll) · f³ · soft depth (saturate(|Δdepth|·5)) · Generic0.x · position.w; then fog terms; out alpha 1 when
|a − 1| < 1e-6. Port it from `static_s_378_fragment.ir.c`.

**Sparkle VS (375)** (stride 0x120; one camera-facing quad):

1. rec = s10 + idx·0x120; age as above; culled to (0, 0, 5·far).
2. Centre C = R_birth · rec.position + c14 translation. d = C − eye; culled if dot(d, c13 +0x10) ≤ 0; n = d/|d|;
   C' = C + 0.06 n, g = |d + 0.06 n| / |d|.
3. F = normalize(eye − C), U = c13 (+0x44, +0x54, +0x64), Rt = normalize(cross(U, F)), Up = cross(F, Rt).
4. Corner cx, cy = ±0.5 from the vertex id (bits 0, 1); qx = g·scale.x·c14[+0x160]·c14[+0x140]·cx, qy with +0x164, +0x144.
5. Rotation a, b, c = rot · s_i, s_i = +1 if int(r_i·10000 − 5000) is even (randoms +0xfc, +0x100, +0x104), else −1:
   qx·(cb·cc·Rt + (ca·cb·sc + sa·sb)·Up + (sa·cb·sc − ca·sb)·F) + qy·(−sc·Rt + ca·cc·Up + sa·cc·F). Navi's is 0.
6. P = C' + that; Generic17 = P; clip. Generic12 = uv (vid&1, !(vid&2)); Generic14 = uv − (fract(sin(r0·666.666)·444.444)·2 − 1,
   fract(sin(r1·555.555)·555.555)·2 − 1); Generic2.w = Generic11.w = c14 +0x17c; Generic9.x = c14 +0x1a4.

**Sparkle FS (375)**, in screen space around the projected centre; r0..r3 the record's randoms:

1. s = saturate(−10·view_z(C))². P = ((ndc.x − C.x)·0.5·1.7777778, (C.y − ndc.y)·0.5).
2. m = `Glow_Sphere_03_Fi`(uv).a · Generic2.w; D = 3·tex(c2+0x48, Generic14).xy.
3. Two star layers (A: θ = 2π·r2, k = 300 s; B: 2π·r3, 500 s). u = (P.x sinθ + P.y cosθ)·k, row = ceil(u),
   h = fract(sin(row·91.2228)·43758.547); v = (P.x cosθ − P.y sinθ)·k + rX·h (r0 for A, r1 for B).
   x0 = sin((r0·2π + ceil(v)·1.7 − row·0.01) mod 2π)·10000, y_k = 1 − fract(x_k), x_(k+1) = 100.3·y_k (y0 twinkle, y1 presence,
   y2 hue, y3 size). w = 1/(0.5·y3² + 0.5); local (fract(u)·2 − 1, fract(v)·2 − 1)·w + D.yx; ρ its length.
   τ = |fract(age/60 + y0)·2 − 1|, tw = 0.01(1 − τ)/(1 − 0.99(1 − τ)²); presence = saturate((y1 − (1 − 1.1 m))·10).
   IA = (1 − saturate(6ρ − 5))⁶ / (2 − saturate(1.2ρ)²) · tw² · presence. IB: e = min(0, 1 − 2s), ρB = (1.2 − 1.2e)ρ,
   (1 − saturate((ρB − 1)/(0.2 − 1.2e)))⁶ / (1 + (1 − saturate(ρB)²)·max(0, 1 − 2s)) · tw² · presence.
4. q = saturate(y2), T = saturate(age/100): rgb = lerp((180 − 170q, 240 − 220q, 360 − 300q), (40 − 35q, 70 − 60q, 90 − 60q), T).
   c = rgbA·IA + rgbB·IB; c *= s²·max(IA + IB, 1)·(max3(rgbA) + max3(rgbB)) / max(0.27 c.r + 0.55 c.g + 0.1 c.b, 1e-5).
5. α = saturate((IA + IB)·Generic11.w·Generic9.x), discard ≤ 0; then the Glow FS's fog tail on c (`static_s_375` lines
   301–490).

## Open questions

- **The DrawPass 5 haze** over HF's far mountains was too strong in the old renderer (I: missing draws in front, [fog.md](fog.md)).
- **Flags 5 and 6** (`f_81255240`, instance +0x10): the channel that fills them.
- **The emitter time:** the old renderer passed HF's 1144.35; the game's is accumulated since creation (the frame is U).
- **c14 +0x15c / +0x16c** against `Time`: (1, t − 1) in both captures (I).
- **Emission modules:** shapes other than point and circle, Spin, GpuNoise; the CPU path (`e+0x20 == 1`, `f_8125ff80`).
- **The sparkle's texture:** the file names `Noise_Perlin_Distrotion_03_Dst`; the capture bound `Noise_Abstract_FlowMap_00_Dst`.
- **The half-size composite:** `dof_final` samples image #2092 (I: rt 42's colour).
- **LightRenderer:** what it writes and where it enters the scene.
- **The instance count** of a draw (I: the live count).
