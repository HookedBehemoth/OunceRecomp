# Water: stand-ins, the simulation pass and open questions

How the parts in libs work: [gsys: water](../../libs/docs/gsys-water.md). The zoo draws the volumes (`hr/model.cpp`,
`hr/renderer.cpp`) but not the surface simulation. This page keeps the sources of the stand-ins, the engine's
simulation, and what was measured.

Marks: C = read in the game's code; D = seen in a capture; I = inferred; U = unknown. Capture:
`work/oot/runs/sample_hyrulefield_child`.

## STOPGAP(water-view-test): the per-view list

The game's list is `gsys::BuildWaterVolumeViewList` (`water_volume_view_list_build` 0x8034cea0). The zoo draws every
instance with water-volume shapes: 14 in HF where the game draws 2 (rows 128-175 of the targets differ by the 12 extra;
where both draw, the texels are equal, D). To fix it, gate a volume by the same per-view bits as its instance's other
draws (I). Passes: each clears depth to 1 (not the addition pass) and colour to 50000 (surface), 0 / 0 (front info,
front depth), 0 (addition), (50000, 50000, 0, 0) (merge) (D).

## STOPGAP(water-volume-index): the volume's index

Row 6 of the block and the storage entry hold the index; `gsys::WaterVolumeItem`. The zoo numbers the volumes 0x40 + k
(I: only the pairing matters). `water_front_info` therefore differs on every covered texel (HF: 95 against 68). HF
entries: 94 (0, 1, 0, 145.5), 95 (0, 1, 0, 147.6); 62 (1, 1, 0, 132.8) is not drawn. The registration order is game
state. Pools: `water_volume_items_init` 0x80c61ad0 (0x40 at obj+0x68, 0x20 at obj+0x18), `f_80c61a10` numbers them.

## STOPGAP(water-sim): view slot 13

`WriteViewSystemSlotsEnv` stores the simulation's output into slot 13 (`gsys_gbuffer_shadow`) while the timer +0x1e4 is
above 0, else a default. In HF it is id872, 256×256 RGBA16F, x ≈ 0, y and z within ±0.8 (D; I: a ripple gradient). The
surface program `8303d6314a008f98` samples it. The zoo binds BlackOpaque, so its water stays flat and grey.

## STOPGAP(lightmap-slots)

Sampler names 30 and 31 (`gsys_lightmap_diffuse`, `_specular`) are matched by the shading-model set-up but not by
`draw_material_bind`'s 30 slots ([blocks-environment.md](blocks-environment.md)). Their binder is U; the zoo binds
black.

## Recipe: the water surface simulation (`[scene+0xc58]`)

### The object (C)

`water_surface_sim_ctor` 0x80ecc740, `water_surface_sim_init` 0x809e58d0 (from `texdata_model_procedural`). Program
"water_surface_simulation" in AglShader. Per view (+0x28, stride 0x8b8): velocity pair +8 / +0xc8 (select +0x208) RG16F;
height pair +0x218 / +0x2d8 (+0x418) R16F; output +0x428 RGBA16F (its view +0x718 is slot 13), all 256×256; sampler
views +0x528, +0x620; the uniform block +0x810 (0x80 bytes, 2 copies). On the object: ubo objects +0x38 and +0x100
(cConstantVelocityUBO, cRippleUBO: {float4, 0x100 float}; 0x1040 bytes bound) with lists +0xe8, +0x1b0 (128 × 0x3c).
Slots (`water_surface_sim_program_names` 0x80b69ea0): ubo 0..2, tex 0 cVelocity, 1 cHeight, 2 cHeightMap, img 0
Velocity, 1 Height, 2, 3 OutImage.

### The gate (C)

`water_surface_sim_gate` 0x80067160 (`pass_scene_pipeline` +0xccc, +0x3040): returns unless +0xc is 1 and flag bit 3 is
set (cleared). With any of bits 0x1c0 it sets the timer to 3.0 and runs; below 0 it sets bit 0 (reset request); else it
subtracts dt and runs. **Disturbance:** `water_surface_vfx_draw` 0x80278650 draws group 0x10000 ("countup") into the
current velocity texture when `vfx_group_has_emitters` says so (bit 8 of +8); it does nothing while bit 4 is set.

### The compute chain: `pass_mip_chain_compute` 0x800672e0 (C)

Reset entry with bit 0 (32×32×1), then n = SubStep × (int) frame-time record = 6 substeps: the variation is 1 for the
first, else 0; with bit 2: 3, 2; TYPE 2, then TYPE 1; velocity and height switch each step. Final: variation 4 (TYPE 5)
writes +0x428 from the height and the height map. HF (D): `27e4d19777b634e0` ×1, `48590e0b8589d6ca` ×5,
`2872d9926efb8a87` ×1; velocity RG16F, height R16F, id872 RGBA16F.

### The cUBO: `gsys::UpdateWaterSurface` (C)

Words are in `WaterSurfaceBlock`; HF values: 0x00 / 0x04 0 / 0; 0x08 / 0x0c −144 / 448; 0x10 0.9985; 0x14 0.988; 0x18
1.5; 0x1c 1; 0x20 1626; 0x24 0.04; 0x28 0.02; 0x2c 1; 0x30 800; 0x38 0.045; 0x3c 10; 0x50 (−500, −40, 100, 0.5); 0x60
(1/900, 1/690, 100, 0); 0x70 (−0.045, 150.61, 36.33). The stage scale: `gsys::CalcStageScale`. 0x7c is not written.
Ripple blocks: all zero in HF; writer U.

### Steps for the zoo

Make the textures and blocks; run the gate each frame; run the reset, the n substeps and the final pass; bind the output
while the timer runs. With no disturbers the ripple blocks are zero.

## The surface colour, measured (HF, `Land_HrlField_ZoraRiver_A_03`, FS `4618c6bbcae37d84`)

out.rgb = X.rgb × U.w + U.rgb, U = `gsys_user5` (fog pre-pass's AfterWater: (0, 0, 0, 1) here); X = C blended with the
volume fog (about 1 %); C = A + (B − A) × t; A = R × c5 +0x1a8 + S; R = h × (`gsys_color_buffer` × c5 +0x80..+0x88) + c5
+0xc0 × k; S = specular: probe cube (c2+0x98, #469) × c3 +0x400 / +0x404 × c7 +0x24. Probes `%9529 / %9534 / %9539` C;
`%9504 / %9519 / %9484` A.g, (B − A).g, S.g.

- Fixed: the zoo's river bed failed the depth test because it drew the water planes' depth programs (fs `8c76bc51`) in
  its prepass. The game draws them only in `pass_fog_prepass_depth` (D). The zoo leaves them out.
- Left: S is about twice as high in the game. Cause: the probe cube. cube.g is 0.308 / 0.146 (right river, game / zoo)
  and 0.224 / 0.127 (left); mip 0 layer 0 (0.044, 0.055, 0.068) / (0.090, 0.075, 0.072). The zoo fills the cube once;
  the game blends faces over frames (frame-passes W6 / W7).
- Now: output right 0.131 0.160 0.195 (game) against 0.056 0.073 0.114; left 0.135 0.140 0.144 against 0.071 0.083
  0.120.

## The surface colour draw: inputs that differ (D: list 261408 draw 1)

`Land_HrlField_ZoraRiver_A_04`, VS `e7d552678e8e86c2`, FS `8303d6314a008f98`. All VS words and 206 of 223 FS words are
equal.

| Input | Game | Zoo | Feeds |
|---|---|---|---|
| env 0x408 | 1 | 0 | the cascade lookup (gate: != 0 and the slot-18 texel) |
| env 0x40c | 1 | 0 | the clustered lights |
| env 0x3d0, 0x3d4 | 0, 0.02 | 1e30, 0 | the cloud projection's fade-in |
| slot 5, env 0x290..0x29c | the sim image; (−0.5625, 1.75, 0.0625, 0.0625) | BlackOpaque; 0 | ripple normal, uv = world xz × (0x298, 0x29c) − (0x290, 0x294) |
| env 0x430..0x438, 0x70c | 0.001, 0.0005, 2; 1 | 0 | receiver offset |
| slot 11 `gsys_user5` | #4205 | BlackOpaque | 840 texels differ in HF |
| c7 +0x24 | 1.00822 | 1 | reflection |

State: cull back, LEQUAL with depth write, no blend, 4,062 indices. Env words:
[blocks-environment.md](blocks-environment.md). Projection textures (slots 7 / 8) are `ShadowClouds.ftxb` (id895) and
`ShadowHyrule_Child.ftxb` (id898) in HF (`f_8357e250`, `f_8357f660`); the zoo binds white.

## Open questions

- The consumer that keeps a 0x40000 / 0x80000 drawable out of the gbuffer, prepass, shadow and cube jobs (the pass mask
  bits in `RenderPassKey`).
- The setter of item +0xb8 / +0xc8 / +0xd0 (I: `o_water_volume` shapes; counts match); the model path's parameter tables
  (keys 0x97ec0313, 0x3f97d6c6).
- The depth format 0x5c of the volume pass (the zoo uses D32F, I). Kokiri's primitive volumes (`g_84ca9c38` /
  `g_84ca9c30`) are not built.
- The sim: the ripple lists' writer, bit 7 of the flags, `[a1]+0x1b30` (written by `dynres_a` 0x8034def0),
  `[g_84c9e090]+0x68`, `f_8048f450`.
- Fog view +0x8a8's base (I: +0x1b0; the zoo binds set A's MulA).
