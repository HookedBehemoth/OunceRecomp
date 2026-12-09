# Water: open questions

How water volumes and the surface simulation work: [gsys: water](../../libs/docs/gsys-water.md) (`gsys_Water.h`:
`BuildWaterVolumeViewList`, `WaterVolumeItem`, `UpdateWaterSurface`, `WaterSurfaceBlock`, `WriteViewSystemSlotsEnv`;
`gsys_SurfaceVfx.h`: the gate, the disturbance and the compute chain). This page keeps the engine code that makes the
simulation's objects, the surface shader's inputs, and open questions.

Marks: C = read in the game's code; D = seen in a capture; I = inferred; U = unknown. Capture:
`work/oot/runs/sample_hyrulefield_child`.

## The volumes

- STOPGAP(water-view-test): the per-view list is `BuildWaterVolumeViewList` (`water_volume_view_list_build` 0x8034cea0).
  HF draws 2 of the 14 instances with water-volume shapes. Clears (D): depth 1 (not the addition pass), colour 50000
  (surface), 0 / 0 (front info, front depth), 0 (addition), (50000, 50000, 0, 0) (merge).
- STOPGAP(water-volume-index): the index is the volume's place in its pool (`WaterVolumeItem`; the rule is in the
  reference). Pools: `water_volume_items_init` 0x80c61ad0 (0x40 at obj+0x68, 0x20 at obj+0x18), `f_80c61a10` numbers
  them. HF entries: 94 (0, 1, 0, 145.5), 95 (0, 1, 0, 147.6); 62 (1, 1, 0, 132.8) is not drawn.
- STOPGAP(water-sim): `WriteViewSystemSlotsEnv` stores the simulation's output into view slot 13 (`gsys_gbuffer_shadow`)
  while the timer +0x1e4 is above 0, else a default. In HF it is id872, 256×256 RGBA16F, x ≈ 0, y and z within ±0.8 (D; I:
  a ripple gradient). The surface program `8303d6314a008f98` samples it.

## STOPGAP(lightmap-slots)

Sampler names 30 and 31 (`gsys_lightmap_diffuse`, `_specular`) are matched by the shading-model set-up but not by
`draw_material_bind`'s 30 slots ([blocks-environment.md](blocks-environment.md)). Their binder is U.

## The water surface simulation (`[scene+0xc58]`)

### The object (C, engine code)

`water_surface_sim_ctor` 0x80ecc740, `water_surface_sim_init` 0x809e58d0 (from `texdata_model_procedural`). Program
"water_surface_simulation" in AglShader. Per view (+0x28, stride 0x8b8): velocity pair +8 / +0xc8 (select +0x208) RG16F;
height pair +0x218 / +0x2d8 (+0x418) R16F; output +0x428 RGBA16F (its view +0x718 is slot 13), all 256×256; sampler
views +0x528, +0x620; the uniform block +0x810 (0x80 bytes, 2 copies). On the object: ubo objects +0x38 and +0x100
(cConstantVelocityUBO, cRippleUBO: {float4, 0x100 float}; 0x1040 bytes bound) with lists +0xe8, +0x1b0 (128 × 0x3c).
Slots (`water_surface_sim_program_names` 0x80b69ea0): ubo 0..2, tex 0 cVelocity, 1 cHeight, 2 cHeightMap, img 0
Velocity, 1 Height, 2, 3 OutImage.

### The gate (C)

`water_surface_sim_gate` 0x80067160: returns unless +0xc is 1 and flag bit 3 is set (cleared). With any of bits 0x1c0 it
sets the timer to 3.0 and runs; below 0 it sets bit 0 (reset request); else it subtracts dt and runs. The chain
(`pass_mip_chain_compute` 0x800672e0): a reset with bit 0, then SubStep × frames substeps (TYPE 2, then TYPE 1), then
TYPE 5 writes +0x428 from the height and the height map. HF (D): `27e4d19777b634e0` ×1, `48590e0b8589d6ca` ×5,
`2872d9926efb8a87` ×1. `water_surface_vfx_draw` 0x80278650 draws the disturbance (group 0x10000, "countup").

### The cUBO

`gsys::UpdateWaterSurface` writes `WaterSurfaceBlock`; all its words matched the HF capture. 0x7c is not written. The
ripple blocks are all zero in HF; their writer is U.

## The surface colour (HF, `Land_HrlField_ZoraRiver_A_03`, FS `4618c6bbcae37d84`)

out.rgb = X.rgb × U.w + U.rgb, U = `gsys_user5` (fog pre-pass's AfterWater: (0, 0, 0, 1) here); X = C blended with the
volume fog (about 1 %); C = A + (B − A) × t; A = R × c5 +0x1a8 + S; R = h × (`gsys_color_buffer` × c5 +0x80..+0x88) + c5
+0xc0 × k; S = specular: probe cube (c2+0x98, #469) × c3 +0x400 / +0x404 × c7 +0x24. S depends on the probe cube, which
the game blends over frames ([frame-passes](frame-passes.md) W6 / W7).

- The water planes' depth programs (fs `8c76bc51`) are drawn only in `pass_fog_prepass_depth` (D), not in the prepass.
- `Land_HrlField_ZoraRiver_A_04` (VS `e7d552678e8e86c2`, FS `8303d6314a008f98`): the ripple normal reads slot 5 at
  uv = world xz × (env 0x298, 0x29c) − (0x290, 0x294), HF (−0.5625, 1.75, 0.0625, 0.0625). Env 0x408 gates the cascade
  lookup, 0x40c the clustered lights, 0x3d0 / 0x3d4 the cloud projection's fade-in. Projection textures (slots 7 / 8)
  are `ShadowClouds.ftxb` and `ShadowHyrule_Child.ftxb` in HF (`f_8357e250`, `f_8357f660`).

## Open questions

- The consumer that keeps a 0x40000 / 0x80000 drawable out of the gbuffer, prepass, shadow and cube jobs (the pass mask
  bits in `RenderPassKey`).
- The setter of item +0xb8 / +0xc8 / +0xd0 (I: `o_water_volume` shapes; counts match); the model path's parameter tables
  (keys 0x97ec0313, 0x3f97d6c6).
- The sim: the ripple lists' writer, bit 7 of the flags, `[a1]+0x1b30` (written by `dynres_a` 0x8034def0),
  `[g_84c9e090]+0x68`, `f_8048f450`.
- Fog view +0x8a8's base (I: +0x1b0).
