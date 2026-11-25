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
| 4 | 0x101 (0x8029c1b4) | 1622, 1624, rt18 | var 11: DRAW_TYPE 3; vs `6bf65827f38fe7c5` fs `58116debc3508d5f` | the boxes; mask f; samples id5194 (480x270 vk100), id5195 (vk76), id5196 (vk100), id5197 (vk83) through `f_802a67c0` (locations 0, 1, 2, 3: c2+0x20..+0x38) |

All at 480x270, on the main thread's list (lr 0x8007b0c8), interleaved with the colour pass's worker draws (HF 1570-1624),
before the volume-fog dispatch at 1632 (`ee7764a6b1ef459c`, reads id5193 and id5007). Per-draw UBOs: u0.5
0x124c94300, u0.6 0x12f162900 / 0x12f162700 (per volume), u1.3 / u1.4.

The result (D, img4183 = id5193, RGBA32F 480x270): .x 9.46..23 where water is, else 50000; .y 10000 or 50000; .z
-4.3970947 or 0; .w 0.1 or 0. 40449 texels (rows 177-269) are not the dummy value. blocks-environment.md slot 9 gives
the channels' use in the model programs (.x/.y depths against -z and near, .z a height (+ camera Y), .w a clamped
thickness).

### 4a. Gate, targets and sub-passes (C, slice 48)

- Gate: `[obj+0x290]` bit 0 (set unconditionally by `f_80ea2840` at 0x80ea2928, so always on), then the pass-bit union
  test above or a non-empty per-view list. At entry obj+0x198 = obj+0xd8 (the dummy); 0x802997bc stores the merge target
  there once the pass runs.
- Targets (`dta_alloc`, viewport / 4 = 480x270; agl format codes): "merge" 0x2f RGBA32F (id5193), "depth" 0x5c (a depth
  format; the zoo uses D32F, I), "closest_surface_depth" 0x14 R32F (id5194), "closest_front_info" 9 R16F (id5195),
  "closest_front_depth" 0x14 R32F (id5196), "addition" 0x19 RG16F (id5197).
- Draw state (`f_802a2bf0` init, `draw_state_blend` 0x802a2fc0): +0 depth test / write, +0x64 func (4 LEQUAL), +0x65 cull
  (NVN 1 front, 2 back), +0x4 bit 0 blend, +0x1c colour mask (a nibble a target), +0x28 factors, +0x2c equation.
  `pass_rt_setup` 0x8028f500 (x3 targets, x4 clears; bit i colour target i, bit 8 depth): clear colours at x5, depth at
  x5+0x80.

| sub-pass | targets, clears | state | draws | program |
|---|---|---|---|---|
| 1 (0x8029a1e8) | closest_surface_depth (50000, 0, 0, 0) + depth 1.0 | LEQUAL test + write, cull front, mask R, no blend | the surfaces (item +0xd0) | DRAW_TYPE 0 (var 2) |
| 2 (0x8029ab64) | closest_front_info 0 + closest_front_depth 0 + depth 1.0 | LEQUAL, cull back, masks R / R | the boxes (item +0xc8) | DRAW_TYPE 1 (var 5) |
| 3 (0x8029b36c) | addition 0, no depth | no depth, blend ONE + ONE add, mask RG | the boxes culled back, then again culled front (0x8029b97c) | DRAW_TYPE 2 (var 8) |
| 4 (0x8029c1b4) | merge (50000, 50000, 0, 0) + depth 1.0 | LEQUAL, cull front, mask RGBA | the boxes | DRAW_TYPE 3 (var 11) |

- Bindings per draw (C + D): vertex u0.3 the context (`[ctx+0x18]+0x3e0`), u0.4 the shape's block (`f_8029ffa0`), u0.5
  the environment (`[x0+0x598]`, the 0x4240 block other programs bind as their fragment c6), u0.6 the volume's ubo object,
  s0 the list's storage. Fragment: DRAW_TYPE 1 / 2 u1.3 the volume; DRAW_TYPE 3 u1.3 the context, u1.4 the volume, s0, and
  samplers by the stage's reflection (sharcb): cClosestSurfaceDepth 0, cClosestFrontInfo 1, cClosestFrontDepth 2,
  cAddition 3 (the capture's c2+0x20..+0x38). Vertex reflection: Context L0, ShpMtx L1 (cShpMtxData, mWorldTrans +0x40),
  Env L2, cPrimitive L3 (cParams +0x60), cSSBOParams storage 0.
- The programs (C, their IR): DRAW_TYPE 2 writes (front ? 1 : -1, front ? idx : -idx) — with the two cull batches the
  addition holds the net count of box faces crossed (0 for a pixel outside every volume or through a closed box).
  DRAW_TYPE 3 reads the four targets and the storage entry of the front volume's index (clamped 0..95) and subtracts
  the context's c3+204 (camera Y) from the entry's height.

### 4b. The per-view list and the per-volume blocks (C, slice 48)

`f_8034cea0(obj, view, viewctx)` builds the list each frame (its callers are mislabelled dynres_*). Per view (obj+0x10,
stride 0xc8): +0 count, +8 the item pointers, +0x10 / +0x18 a pool of 0x60 ubo objects (0x70 bytes), +0x30 the storage
ubo (0x60 x 16 = 0x600 bytes, zeroed each frame), +0x48 its mapping. It walks the registered items (`[obj+0xb8]` count,
`[obj+0xc0]` pointers):

- a primitive item (item+0xd8 bit 3 clear): its sphere item+0x50 (r at +0x5c) against the view matrix (viewctx+0x108),
  near / far (+0x1c8 / +0x1cc) and four planes (viewctx+8); visible: +0xc0 = 1, appended. Its block: rows 0-2 item
  +0x20..+0x4f, rows 3-5 that matrix times a rotation from sincos(`g_83e60c3c`).
- a shape item (bit 3 set): the model's view bits (`[item+0xb8]+8` / `+0xc` has 1 << view, or with `[item+0xb8]+0x48`
  set `[item+0xc0]+0x86` bit 0 and `+0x70`) and the model's sphere; visible: +0xc1 = 1, appended. Its block: rows 0-2 and
  3-5 the model's world matrix (`[item+0xb8]` vtable +0x78, or `f_8034d670([item+0xc0])`).
- row 6: (float(idx), 0, 0, 0), idx = item+8, + 0x40 when item+0x18 is set (a model item). Storage entry idx:
  (float(WaterFogType item+0x74), CausticsRatio +0x78, (flags & 0xc0) ? 1 : 0, the matrix's row 1 .w).

D (HF blockdump): u0.6 0x12f162900 = (M, M, (95, 0, 0, 0)) with M = the ZoraRiver_A_03 instance's world (rotation 180
degrees about Y, translation (61.97, 147.6, 49.56)); 0x12f162700 the same for A_04 with 94; storage entries 94 / 95 =
(0, 1, 0, 145.5) / (0, 1, 0, 147.6), and 62 = (1, 1, 0, 132.8) (an item not drawn this frame).

Items (0xe0 bytes, `f_80c61ad0`): the ctor makes 0x40 at obj+0x68 (free list +0x98 / +0xa0, in use +0xa8 / +0xb0) and
0x20 at obj+0x18 (+0x48 / +0x50, +0x58 / +0x60). `f_808a5120(obj, x1, flag)` registers a model item (from `f_8050d9f0`
0x8050e56c / 0x8050e5d4 by the instance's +0x128 bits 20 / 19); `f_808a5260` an actor item (from `f_8002b300`).
`f_808a53e0` reads the parameters: defaults WaterFogType 0, CausticsRatio 1.0, bits 6 / 7 clear; actors read
"WaterFogType", "CausticsRatio", "IsMainVolume" (bit 6), "IsFollowMainVolumeHeight" (bit 7); the model path reads
hashed tables (keys 0x97ec0313, 0x3f97d6c6 and two more); an override from `[x20]+0x7c..+0x7f` sets WaterFogType 1-4.

### 4c. The binder (C)

`pass_scene_pipeline` B341 / B342 (0x80663064-0x8066308c), after the deferred lighting: unless `[x20+0xa]` bit 1, the
system texture table's slot 9 (+0x68, `gsys_gbuffer_albedo`) = water obj+0x198: the merge target when the pass ran this
frame, else the dummy. At 0x80662fec `f_802a81e0` gets obj+0x290 bit 4 (the volume fog: its dispatch reads id5193 at
c0+0x88). So the dummy means "no water volume in this view".

Open: the setter of item +0xb8 / +0xc8 / +0xd0 (the box and surface; I: the instance's o_water_volume / _surface
shapes, the counts match); how item+8 is numbered; the model path's parameter tables; the render-job key mask that keeps
pass bits 0x40000 / 0x80000 out of the other jobs; the agl depth format 0x5c; Kokiri's primitive volumes (a cube from
`g_84ca9c38` / `g_84ca9c30`), not built.

## 5. In the zoo

- Slice 47: model.cpp skipped the o_water_volume / _surface shapes (the green blobs in Hyrule Field).
- Slice 48: the shapes go to `GpuModel::water_draws` (their position stream, indices and world), and renderer.cpp records
  M21 before the colour pass: one volume per placed instance with water-volume shapes, the 0x70-byte block (world,
  world, idx) and the 0x600-byte storage (the defaults 0, 1.0, 0 and the world's row 1 .w), the four sub-passes as 4a.
  When it ran, `gsys_gbuffer_albedo` and the fog's water slot read the merge target, else the dummy.
  - Check (D): on the 40449 texels the game's id5193 covers, the zoo's merge matches it within 1.6e-4 (.x 9.46..29.95,
    .y 10000, .z -4.397, .w 0.1).
  - Not as the game: no view test. The zoo draws every volume (14 in the HF view, the game 2), so 6534 more merge
    texels (rows 128-176) hold far volumes. The index is 0x40 + the zoo's volume order (I; only the pairing of block
    and storage entry matters).

## 6. What the water surface (xlu_water) reads beyond the merge (D, HF draw 1953 vs the zoo's draw dump)

The game's fragment samplers for Mt_Water_HrlField_ZoraRiver_B (program 1602, fs `8303d6314a008f98`) by location, and
what the zoo binds:

| L | game | zoo |
|---|---|---|
| 0-2 | the material's textures (flow map, Ind, Water_Common Fx) | the same |
| 4 | id5193 merge | the merge (slice 48) |
| 5 | id872 256x256 (f 0x29) | gsys_gbuffer_shadow: BlackOpaque |
| 6, 7 | id874 / id876 128x72x96 (f 0x3f: the volume fog's set A) | gsys_gbuffer_emission / gsys_depth_shadow_half: Black |
| 8 | id878 128x72x96 (f 0x5, R16F: the fog's shadow) | gsys_user3: Black |
| 11 | id5224 960x540 | gsys_user5: BlackOpaque |
| 13 | id5198 cascades | the cascades |
| 14, 15 | id895 / id898 1024x1024 L11 | gsys_projection0 / 1: White |
| 16 | id736 cube | the probe cube |
| 17 | id726 256x256 | gsys_user0: BlackOpaque |
| 19 | id5226 960x540 | the half-size colour |
| 20 | id4889 1920x1080 R32F (M19's linear depth) | the linear depth (slice 48; was Depth1) |

The zoo's surface stays a flat grey where the game's is blue with ripples.

### 6a. Who fills those slots (C, deep RE 4)

There is no water-specific binder. The zoo column above already names the right system slots. The game overrides
those slots for the whole view, and every draw in Hyrule Field reads ids 874/876/878/895/898/726, not only the water
(D). Each override stores the texture object to `ctx+0x20+8·slot` and clears bit 0 of the slot's flag byte
`ctx+0x188+0x10·slot`.

| L | slot | written at | source | gate |
|---|---|---|---|---|
| 5 | 13 gbuffer_shadow | `f_803503c0` 0x803504ac | water surface sim: `[scene+0xc58]` record `view·0x8b8 + 0x718` | sim timer `+0x1e4 > 0` (0x80350480..88); else `[g_84ea1ba8+0x18]` |
| 6 | 11 gbuffer_emission | `pass_scene_pipeline` 0x80661ab0 | volume fog `[scene+0xc50]+0x7b0` | ctx `+0xa` bit 1 clear (0x80661a98) and fog `+0x18 == 1` (0x80661aa4); else the default `[[g_84ca2d50]+0x28]` (0x80663478) |
| 7 | 2 depth_shadow_half | 0x80661ad0 | fog `+0x8a8` | the same |
| 8 | 27 user3 | 0x80661af0 | fog `+0x9a0` | the same |
| (none) | 28 user4 | 0x80661b10 | fog `+0xb90` (the view of `+0x570`, made at `gfx_volume_fog_init` 0x80b65078) | the same |
| 14, 15 | 7, 8 projection0/1 | 0x80359744, 0x803597cc | the env's ProjShadowA / ProjShadowB textures | see shadows.md 6c |
| 17 | 24 user0 | `f_803503c0` 0x80350418 | sky `[scene+0xc98]+0x528` set + 8: the sky in-scatter LUT | sky `+0xbc0` bit 2 set, and a bit of 0x60 set, and ctx `+0xa` bit 1 clear (0x803503f8..0x8035040c) |

- **Fog slots 11 / 2 / 27 (C).** They are written right after `f_802b22a0` (the volume fog chain, 0x80661a90). In
  `f_802b22a0` the three views `+0x7b0` / `+0x8a8` / `+0x9a0` copy the descriptor of
  `base + ((fog+0x28 + 1) & 1)·0xc0` (0x802b55c8, 0x802b5778, 0x802b5928). That is the ping-pong set that is *not*
  current.
  - Bases: `+0x7b0` from fog `+0x30` (0x802b3474/0x802b3484); `+0x9a0` from `+0x330` (x25, 0x802b3788).
  - `+0x8a8` uses x26. Its base is not confirmed (I: `+0x1b0`, by the allocation order).
  - So L6 / L7 / L8 are the accumulated in-scatter (B10G11R11) / attenuation / shadow (R16F) froxel volumes
    (post-chain.md 3a). The capture agrees: they are written by 889 and read by the composite (D).
- **Projections (C, romfs).** In HF, id895 is `ShadowClouds.ftxb` (EnvSetParam MainField ProjShadowA), and id898 is
  `ShadowHyrule_Child.ftxb` (HyruleField_Child ProjShadowB). The strings are read by `f_8357e250` / `f_8357f660`.
- **Sim slot 13.** id872 is a 256x256 RGBA16F. Its texdump has x ≈ 0 and y, z in ±0.8 (I: a ripple normal or
  gradient).

**The surface program's use (C, the IR of `8303d6314a008f98`, sampler names `fs_tex2_<0x20+8L>`):**
- L5 (`0x48`): 2D, at an fma of the interpolants with context words 166/167.
- L6/L7/L8 (`0x50/0x58/0x60`): 3D, at (x, y, z) · context words 384..386: the froxel lookup.
- L14/L15 (`0x90/0x98`): projective (u/w, v/w), the projection-texture rows.
- L17 (`0xa8`): x = angle · 2/π (0.636619747) and y clamped to [0.5, 0.5]. This is the sky in-scatter LUT lookup by
  angle.

### 6b. The water surface simulation (`[scene+0xc58]`) (C unless marked)

- **Ctor `f_80ecc740`.** Type string "water_surface_simulation". Its textures are made through
  `texdata_model_procedural` (0x80ddb588 / 0x80ddb590). Per-view records have stride 0x8b8, and the sim texture is at
  record `+0x718`.
- **Gate `f_80067160`.** `pass_scene_pipeline` calls it at +0xccc and +0x3040. Its object is the sim (I: from the
  shared timer at `+0x1e4`).
  1. It returns unless `+0xc == 1` (0x80067164) and flag word `+8` bit 3 is set (0x80067170). It then clears bit 3.
  2. With any of bits 0x1c0, it sets the timer `+0x1e4` to 3.0 and tail-calls `pass_mip_chain_compute`
     (0x80067188 / 0x8006718c).
  3. Else, with the timer below 0, it sets bit 0 and returns (0x80067198 → 0x800672c0).
  4. Else it subtracts `[g_84eb4b20]+8` (I: the frame's dt) from the timer (0x800671c8..d4). The rest of that path is
     not read.

  `pass_mip_chain_compute` records the sim's compute dispatches: 7 in HF (D).
- **Disturbances.** `f_80278650` draws the vfx group 0x10000 ("countup") into the 256x256 target.
- Open: the 7 dispatches' programs and their order, from `pass_mip_chain_compute`'s listing.
- **Recipe for the zoo.**
  - L6..L8: bind the fog's previous-set volumes.
  - L5: bind the sim texture when the sim is active, else the `g_84ea1ba8` default (the zoo's BlackOpaque stands in).
  - L14/L15: bind the EnvSetParam projection textures.
  - L17: bind the sky LUT.
  - The sim itself needs the vfx disturbance pass and the compute chain (open).
