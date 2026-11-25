# Water: the water-volume shapes and the water-volume pass

Status of each statement: C = read in the game's code, D = seen in a capture's drawlog / texdump, I = inferred (named
as such), open = not traced. Captures: work/oot/runs/sample_hyrulefield_child (drawlog + blockdump + texdump).

## 1. The two kinds of water material

A water model (e.g. `Land_HrlField_ZoraRiver_A_0x`, `Obj_LakeHrl_WaterPlane_A_0x`, `Land_ShallowWaterPlane_A_02`,
`Obj_InsideTheDekuTree_WaterPlane_A_01`) has two kinds of shape:

- **The water surface**: `Mt_Water_HrlField_ZoraRiver_A/B` etc., `gsys_pass` = `xlu_water`, `o_water_type` 1 / 2. It is
  drawn by the frame's water key (frame-passes.md L2; HF drawlog 1953-1983: 1920x1080, blending off, depth write on).
  Its programs (HF: Model 1386 / 1368 / 1620 / 1602) sample the water-volume texture as `gsys_gbuffer_albedo` (D: id5193
  at s1+38 / +40).
- **The volume shapes**: material option `o_water_volume` = 1 (the `*_Box` shapes, a closed box around the water) or
  `o_water_volume_surface` = 1 (the `*_Surface` shapes, the water's top), e.g. `Mt_Water_HrlField_ZoraRiver_A_Surface`,
  `Mt_Water_Surface`. These are **not drawn by any model pass** (sections 2, 3). They are drawn only by the water-volume
  pass with its own AglShader program `water_volume`.

## 2. Instance setup routes them out of the model passes (C)

`f_805134c0` (model instance setup) reads the material options through `f_80512b40` with the option names that static
initialisers put in globals: `g_84ca9ff8` "o_inner_material" (`f_831eebe0`), `g_84caa008` "o_indirect_after_opa"
(`f_831eed60`), `g_84caa018` "o_water_volume" (`f_831eeca0`), `g_84caa028` "o_water_volume_surface" (`f_831eed00`),
`g_84caa038` "o_inner_material_probe" (`f_831eec40`).

- 0x8051445c: if any of inner / water_volume / water_volume_surface / indirect_after_opa is set, it branches to B463
  (0x80515504) instead of the material's normal pass setup.
- B463: `f_80518e00` (which 4, 0) and (which 0, 0) clear the variant's dynamic shadow bits; the entry's word-0 bits 0 / 1
  (static shadow) are cleared.
- The 0x14-byte entry `[X+8][mat]` (X = `[instance+0x38]`) gets +4 bit 6 (inner), 7 (water_volume, 0x80515a28), 8
  (water_volume_surface, 0x80515a80), 10 (indirect_after_opa); water_volume or surface also set +0xe |= 0x10
  (0x80515654).

`model_shape_pass_bits_build` (`f_8051f560`), per material: word +8 = 0x80000000; entry +4 bit 6 → 0x80020000
(0x8051ffbc), bit 7 → |= 0x40000 (0x8051ffd4), bit 8 → |= 0x80000 (0x8051ffec), bit 9 → |= 0x100000, bit 10 →
|= 0x200000.

`pass_closest_surface` (0x80299510, below) gates on these bits: at 0x802996b4-0x802996cc it reads the frame's pass-bit
union `[[arg3]+0x600]+0x14` and runs when `& 0xc0000` is set and the count `+0x2c` > 0 (or, else, when the per-view
item `[obj+0x10][view*0xc8]` is non-zero).

D: none of the volume materials' own programs (Model 36 / 37 / 40-43 / 54 / 55 / 58 / 59 / 61 / 62; e.g. 36 = vs
`cc3c0c2552e5b597` fs `f04814f1999b71a6`, 54 = vs `69482c71b6b103b9` fs `768a9f28242f015a`) is drawn anywhere in the HF
drawlog, while their shapes' index counts (A_03 surface 210, A_04 surface 21, A_03 box 852, A_04 box 96) appear in the
`water_volume` draws.

Open: the consumer that keeps a 0x40000 / 0x80000 drawable out of the gbuffer / prepass / shadow / cube render jobs (the
render-job keys' masks; `render_pass_desc_init` 0x80554440 sets masks such as 0x80000000 / 0x80000200 / 0x86800000,
not decoded). The exclusion itself is C by the routing above and D by the drawlog.

## 3. The water-volume object (C)

`texdata_model_procedural` (0x80ddab00) allocates 0x2a0 bytes and calls `0x80c5f1e0` (labelled
`texdata_water_volume_dummy`; it is the water-volume object's constructor) at 0x80ddb63c, storing the object at
scene `+0xc60` (0x80ddb628). The constructor looks up the program "water_volume" (`&g_84bac698`) through `f_80b68b30`
into `[obj+0xc8]` (stride 0x170), allocates per-view 0x3600 UBO pools (`ubo_object_init`, `ubo_object_pool_alloc`)
and makes `WaterVolumeDataDummy` (4x4 RGBA32F (50000, 50000, 0, 0); texture-fallback.md).

Users of scene +0xc60: `pass_scene_pipeline` 0x806616c4 → `pass_closest_surface([+0xc60], …)` at 0x806616dc;
`pass_water_depth_copy` 0x802774bc-0x8027753c (three `f_80277e30` calls with kinds 1, 0x16, 7); `pass_scene_pipeline`
0x80662fec / 0x80663068.

## 4. The water-volume pass: `pass_closest_surface` (0x80299510; C outline, D draws)

frame-passes.md M21. 6175 instructions; per view. It sets `[obj+0x290]` bit 4 when it runs (0x802996f8) and clears it
when it does not (B419, 0x8029d640). Four sub-passes, each `pass_rt_setup` + `draw_state_blend` + `shader_program_bind`
+ indexed draws over the volume shapes:

| sub-pass | pass_rt_setup flags | HF drawlog | program variation | state (D) |
|---|---|---|---|---|
| 1 | 0x101 (0x8029a1e8) | 1570, 1573, rt15 | var 2: DRAW_TYPE 0, SHAPE_TYPE 2; vs `26ba3caa3a445283` fs `b6fcdbae068eae69` | the surface shapes (210, 21); colour mask 1, no blend, cull 1, depth test + write |
| 2 | 0x103 (0x8029ab64) | 1577, 1580, rt16 | var 5: DRAW_TYPE 1; vs `26ba3caa…` fs `e03f8a917371f94c` | the boxes (852, 96); mask 1, cull 2, depth test + write |
| 3 | 1 (0x8029b36c), and a second batch after 0x8029b97c | 1583, 1591 (cull 2), 1612, 1613 (cull 1), rt17 | var 8: DRAW_TYPE 2; vs `9080a6f95c19a709` fs `0f63c5091a0d4668` | the boxes; mask 3, blend on (eq 1/1/0), no depth |
| 4 | 0x101 (0x8029c1b4) | 1622, 1624, rt18 | var 11: DRAW_TYPE 3; vs `6bf65827f38fe7c5` fs `58116debc3508d5f` | the boxes; mask f; samples id5194 (480x270 vk100), id5195 (vk76), id5196 (vk100), id5197 (vk83) through `f_802a67c0` (slots 0, 1, 2, 4) |

All at 480x270, on the main thread's list (lr 0x8007b0c8), interleaved with the colour pass's worker draws (HF 1570-1624),
before the volume-fog dispatch at 1632 (`ee7764a6b1ef459c`, reads id5193 and id5007). Per-draw UBOs: u0.5
0x124c94300, u0.6 0x12f162900 / 0x12f162700 (per volume), u1.3 / u1.4.

The result (D, img4183 = id5193, RGBA32F 480x270): .x 9.46..23 where water is, else 50000; .y 10000 or 50000; .z
-4.3970947 or 0; .w 0.1 or 0. 40449 texels (rows 177-269) are not the dummy value. blocks-environment.md slot 9 gives
the channels' use in the model programs (.x/.y depths against -z and near, .z a height (+ camera Y), .w a clamped
thickness).

Open (the next slice): the per-volume UBO contents and their writer (the 0x3600 pools), the four sub-passes' clears
and exact depth funcs from `pass_rt_setup` / `f_802a2bf0` / `f_8029ffa0`, the formats of id5194-5197, and which binder
picks id5193 vs the dummy (`[obj+0x290]` bit 4, I).

## 5. In the zoo (slice 47)

- model.cpp skips a shape whose material has `o_water_volume` or `o_water_volume_surface` = "1" (section 2). This removed
  the bright green blobs in Hyrule Field (the Surface shapes drawn by Model program 36 in the colour pass, 20620 pixels).
- The water-volume pass is not built. `gsys_gbuffer_albedo` stays `WaterVolumeDataDummy` (the game's own object, section
  3) — a **stopgap**: the game binds this frame's id5193. Effect: the river surface (xlu_water) does not show in Hyrule
  Field (the game's frame has blue water there); its programs read "no water" from the dummy (I: not checked in the programs' IR).
