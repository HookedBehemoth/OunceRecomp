# Water: stopgap sources, the surface simulation recipe and open questions

The zoo reproduces the water-volume routing, `pass_closest_surface` and the slot-9 binder: see
`hr/model.cpp` and `hr/renderer.cpp`. This page keeps the sources behind the water STOPGAP tags, the
surface simulation the zoo does not run, and open questions.

Marks: C = read in the game's code; D = seen in a capture's drawlog, blockdump or texdump; I = inferred; U = unknown.
Captures: `work/oot/runs/sample_hyrulefield_child`.

## STOPGAP(water-view-test): the per-view list

`water_volume_view_list_build` 0x8034cea0 (obj, view, viewctx) builds the list every frame. Per view (obj+0x10, stride
0xc8): +0 count, +8 the item pointers, +0x10 / +0x18 a pool of 0x60 ubo objects (0x70 bytes), +0x30 the storage ubo
(0x60 × 16 bytes, zeroed every frame), +0x48 its mapping. It walks the registered items (`[obj+0xb8]` count,
`[obj+0xc0]` pointers) (C):

- **A primitive item** (item+0xd8 bit 3 clear): its sphere item+0x50 (r at +0x5c) against the view matrix
  (viewctx+0x108), near / far (+0x1c8 / +0x1cc) and the four planes (viewctx+8); if visible, +0xc0 = 1 and the item is
  appended. Its block: rows 0-2 item +0x20..+0x4f, rows 3-5 that matrix times a rotation from sincos(`g_83e60c3c`).
- **A shape item** (bit 3 set): the model's view bits (`[item+0xb8]+8` / `+0xc` has 1 << view, or, with
  `[item+0xb8]+0x48` set, `[item+0xc0]+0x86` bit 0 and `+0x70`) and the model's sphere; if visible, +0xc1 = 1 and the
  item is appended. Its block: rows 0-2 and 3-5 the model's world matrix (`[item+0xb8]` vtable +0x78, or
  `f_8034d670([item+0xc0])`).

The zoo draws every instance with water-volume shapes: 14 in the HF view, where the game draws 2. All divergence of
the `water_surface_depth`, `water_front_depth` and `water_merge` targets in `verify_hf_batch15` is the 12 extra
volumes (rows 128-175); where both draw, the texels are equal (D).

The shape item's test, in order (C, 0x8034cf20..0x8034d05c):

1. The model `[item+0xb8]` has the view's bit in both `+8` and `+0xc` (its per-view visibility words). The game's
   two volumes are the two instances whose water surfaces it also draws in the colour pass; it draws nothing of
   the other 12 instances in any pass (D). So gate a volume by the same per-view visibility as its instance's
   other draws (I for the meaning of the two words).
2. The sphere (x, y, z, r) at `[model+0x60]`: c = view × centre; keep when near − r ≤ −c.z and −c.z − r ≤ far, and
   max over the four planes of (n · c − d) < r (planes at viewctx+8, 16 bytes each: n, d).

The passes' state (D): each of the surface, front and merge passes clears depth to 1 (the addition pass does not)
and the colour to 50000 (surface), 0 / 0 (front info, front depth), 0 (addition), (50000, 50000, 0, 0) (merge).

## STOPGAP(water-volume-index): the volume's index

Row 6 of the block is (float(idx), 0, 0, 0), idx = item+8, + 0x40 when item+0x18 is set (a model item). The storage
entry idx is (float(WaterFogType item+0x74), CausticsRatio +0x78, (flags & 0xc0) ? 1 : 0, the matrix's row 1 .w) (C).
The zoo numbers the frame's volumes 0x40 + k; only the pairing of block and storage entry matters (I).

The items (C):

- `water_volume_items_init` 0x80c61ad0 makes 0x40 items of 0xe0 bytes at obj+0x68 (free list +0x98 / +0xa0, in use
  +0xa8 / +0xb0) and 0x20 at obj+0x18 (+0x48 / +0x50, +0x58 / +0x60).
- `water_volume_register_model` 0x808a5120 registers a model item (from `f_8050d9f0` 0x8050e56c / 0x8050e5d4 by the
  instance's +0x128 bits 20 / 19); `water_volume_register_actor` 0x808a5260 an actor item (from `f_8002b300`).
- `water_volume_item_params` 0x808a53e0 reads the parameters: defaults WaterFogType 0, CausticsRatio 1.0, bits 6 / 7
  clear; actors read "WaterFogType", "CausticsRatio", "IsMainVolume" (bit 6) and "IsFollowMainVolumeHeight" (bit 7);
  the model path reads hashed tables (keys 0x97ec0313, 0x3f97d6c6 and two more); an override from `[x20]+0x7c..+0x7f`
  sets WaterFogType 1-4. The zoo writes the defaults, which the HF capture's two entries hold (D: entries 94 / 95 =
  (0, 1, 0, 145.5) / (0, 1, 0, 147.6); entry 62 = (1, 1, 0, 132.8) is an item not drawn this frame).

The index is the item's pool slot (C): `f_80c61a10` (0x80c61a80) numbers each pool's items 0..n−1 and pushes them
on the free list in that order; `water_volume_register_model` (0x808a516c..0x808a5178) pops the last entry. So the
first registered model volume is 0x40 + 31, the next 0x40 + 30 (HF: 95 and 94), and a freed slot is reused first.
`water_front_info` holds this index, so it differs from the zoo's 0x40 + k on every covered texel (HF: 95 against
68) while the depth and merge texels agree. The registration order is game state.

## STOPGAP(water-sim): view slot 13

`view_system_slots_env_write` 0x803503c0 stores the water surface simulation's output to view slot 13
(`gsys_gbuffer_shadow`, the surface program's L5) at 0x803504ac: `[scene+0xc58]` record view·0x8b8 + 0x718, while the
sim timer `+0x1e4` > 0 (0x80350480..88); else the default `[g_84ea1ba8+0x18]` (C). In HF it is id872, a 256×256
RGBA16F with x ≈ 0 and y, z in ±0.8 (D; I: a ripple normal or gradient). The surface program samples it in 2D at an
fma of the interpolants with context words 166 / 167 (C, the IR of `8303d6314a008f98`).

The zoo binds the BlackOpaque dummy, so its surface stays flat grey where the game's is blue with ripples. The recipe
is below.

## STOPGAP(lightmap-slots)

The sampler names 30 and 31 (`gsys_lightmap_diffuse`, `gsys_lightmap_specular`) are matched by the shading-model
setup but not bound by `draw_material_bind`'s 30-slot loop ([blocks-environment.md](blocks-environment.md)). Their
binder is U. The zoo binds Black.

## Recipe: the water surface simulation (`[scene+0xc58]`)

### The object (C)

- **Ctor** `water_surface_sim_ctor` 0x80ecc740: type string "water_surface_simulation"; its textures are made through
  `texdata_model_procedural` (0x80ddb588 / 0x80ddb590).
- **Set-up** `water_surface_sim_init` 0x809e58d0 (`texdata_model_procedural` 0x80ddb5b4, right after the ctor). The
  program is the AglShader program "water_surface_simulation" (`shader_program_find_by_name` 0x809e5914 → `+0x10`).
  Per view (count `+0x20`, records `+0x28`, stride 0x8b8):

  | Record | What | Made at |
  |---|---|---|
  | `+0x8` / `+0xc8` (select `+0x208`) | the velocity pair: RG16F 256×256 (agl 0x19) | 0x809e5994 / 0x809e59fc |
  | `+0x218` / `+0x2d8` (select `+0x418`) | the height pair: R16F 256×256 (agl 9) | 0x809e59c0 / 0x809e5a38 |
  | `+0x428` | the output: RGBA16F 256×256 (agl 0x2c); its view `+0x718` is view slot 13 | 0x809e5a74, view 0x809e5ba4 |
  | `+0x528` / `+0x620` | sampler views of the current velocity / height texture | 0x809e5b0c / 0x809e5b50 |
  | `+0x810` | cUBO: one raw member of 0x80 bytes, 2 copies | 0x809e5aac..0x809e5ad4 |

- On the object: `+0x38` and `+0x100` are two ubo objects of {type 9 × 1, type 8 × 0x100} (cConstantVelocityUBO and
  cRippleUBO, 0x1040 bytes bound), each with a 0x1e00-byte list of 128 × 0x3c records (`+0xe8`, `+0x1b0`); `+0x1e8` is
  a parameter resource found by name (0x809e5d64..0x809e5dd4; its type is U).
- **Name slots** (`water_surface_sim_program_names` 0x80b69ea0, from the AglShader registration `f_80b696d0`): ubo 0
  cUBO, 1 cConstantVelocityUBO, 2 cRippleUBO; tex 0 cVelocity, 1 cHeight, 2 cHeightMap; img 0 Velocity, 1 Height, 2
  OutImage1, 3 OutImage2 (images at `[var+0x80]` + slot·0x10, `f_80b6ad10`).

### The gate (C)

`water_surface_sim_gate` 0x80067160 (called by `pass_scene_pipeline` at +0xccc and +0x3040):

1. Return unless `+0xc == 1` (0x80067164) and flag word `+8` bit 3 is set (0x80067170); clear bit 3.
2. With any of bits 0x1c0: set the timer `+0x1e4` = 3.0 and tail-call `pass_mip_chain_compute` (0x80067188 /
   0x8006718c).
3. Else, with the timer below 0: set bit 0 (the reset request) and return (0x80067198 → 0x800672c0).
4. Else store timer − dt (dt = `[per-core g_84eb4b20 record]+8`, 0x800671c8) and tail-call `pass_mip_chain_compute`
   (`b 0x800672e0`).

So the sim runs every frame for 3 s after the last disturbance.

**Disturbances.** `water_surface_vfx_draw` 0x80278650 (`pass_scene_pipeline` 0x80660b14, before both gate calls):
skipped with `+8` bit 4. When the vfx system's `+0x13ee` bit 0 is set and group 0x10000 ("countup") has emitters
(`vfx_group_has_emitters` in group 0 or `f_8007f690`'s, 0x802786c8 / 0x802786e8), it sets `+8` bit 8 and draws them
(`draw_method_dispatch` 0x80278cec) into the record's current velocity texture (`+8 + [+0x208]·0xc0`, 0x8027882c);
otherwise it clears bit 8 (0x802786f4).

### The compute chain: `pass_mip_chain_compute` 0x800672e0 (C)

x21 = the sim, x23 = the view's record `[+0x28] + view·0x8b8` (view = `[a2+8]` byte when below the count, else 0).

1. **Reset**, when `+8` bit 0 (0x800674c0): the holder's separate entry `[[sim+0x10]+8]+0x10`; img 2 OutImage1 = the
   current velocity texture, img 3 OutImage2 = the current height texture (0x8006a3e8..0x8006a468); one 32×32×1
   dispatch (0x8006a4ac); clear bit 0 (0x8006a4d8).
2. **Substeps** n = `[res+0x4c]` (int) × (int)`[per-core g_84c9e890 record]+0` (0x800675f4..0x8006760c), res =
   `[[sim+0x1e8]+0x150]` after its parent walk (0x800675c0..0x800675f0). For i = 0..n−1 (0x80067660..0x8006769c): the
   variation is 1 for i = 0, else 0 (with `+8` bit 2: 3, else 2), so TYPE 2, then TYPE 1. Each:
   - ubo 0 = record `+0x810` (0x800677f0), ubo 1 = sim `+0x38` (0x80067994), ubo 2 = sim `+0x100` (0x80067b34);
   - tex 0 cVelocity = view `+0x528` (0x80067c34), tex 1 cHeight = view `+0x620` (0x80067d34), tex 2 cHeightMap = ctx
     `+0xf0` (0x80067dc0..0x80067e44);
   - img 2 OutImage1 = the other velocity texture, img 3 OutImage2 = the other height texture (0x800680b8 / 0x800682a8),
     img 0 Velocity = the current velocity (0x80068488), img 1 Height = the current height (0x80068684);
   - dispatch 32×32×1 (0x800686a4), two barriers (0x800686d0 / 0x800686fc), then both selects flip
     (0x80068700..0x8006871c) and the views `+0x528` / `+0x620` point at the new current textures.
3. **Final** (0x80069540..): variation 4 (TYPE 5) when there are ≥ 5 variations; ubo 0 = `+0x810` (0x80069578), img 2
   OutImage1 = `+0x428` (0x80069594 / 0x800695ac), img 1 Height = the current height (0x800695d0 / 0x80069600), tex 2
   cHeightMap (`f_802a67c0(…, 2, [a2+0xf0])`, 0x80069634); dispatch 32×32×1 (0x80069640).

**The capture agrees** (D, sample_hyrulefield_child log lines 423..466): `27e4d19777b634e0` (TYPE 2) once,
`48590e0b8589d6ca` (TYPE 1) five times, `2872d9926efb8a87` (TYPE 5) once: n = 6. The first reads tex 868 (velocity A)
and the HeightMap array 2096 (1800×1380×8) and writes 870 / 0x12f0b0000. The textures alternate 868 ↔ 870 per substep;
the final reads the height 0x12f050000 and writes id872 (0x12f0d0000). Formats: velocity NVN 0x11 (RG16F), height 0x5
(R16F), 872 0x29 (RGBA16F).

### The cUBO: `water_surface_sim_update` 0x8048d9a0 (C)

`scene_env_procedural_update` calls it at +0xd8 with the sim `[scene+0xc58]`. It runs only when the sim's `+0xc` is 1
and the "Main" camera exists. Per frame, for the view's record (`[+0x28]` + view·0x8b8):

1. **+8 bit 6:** set when bit 5 is clear; otherwise set when bit 9 of (`[g_84c9e878]+0x120` | `[g_84c9e870]+0x2fc`) is
   set or `[g_84c9e740]+0x2b0` ≤ 16, else cleared (0x8048d9e8..0x8048da34).
2. **Water y** (word 0x74): `[g_84c9e870]+0x468`, or `+0x3ac` when that word is NaN 0x7fc00000; record `+0x8b4` = 1 in
   the first case.
3. **Grid centre:** d = normalise(look − eye) of the Main camera (`[cam+8]` +0x38 eye, +0x44 look), 0 when |d| ≤
   `g_83e604ac`; centre = (eye.x + 8 d.x, eye.z + 8 d.z) (0x8048da94..0x8048db04), stored at record `+0x8a8` / `+0x8b0`.
   The origin is floor(centre) − 8 per axis: the old one stays at `+0x8a0` / `+0x8a4` for the delta, the new one is
   stored there and at `+0x898` (floor) (0x8048dbd0 / 0x8048dbd4).
4. **Step:** f = SimulationSpeed / SubStep when |`[a1]+0x1b30`| > `g_83e61234`, else 0 (paused).
5. Fill the block below on the stack (sp+8) and memcpy its 0x80 bytes into the record's cUBO buffer at `+0x828` +
   the member offset (0x8048e13c..0x8048e154).
6. sim `+0x1e0` += f; `+0x1c0` / `+0x1c4` = origin / 16; `+0x1c8` = (1/16, 1/16) (0x8048e1b4..0x8048e1e4).
7. **+8 bit 3** when f ≠ 0, else bit 4 (0x8048e1dc / 0x8048e258). So the gate runs the sim every unpaused frame, and
   `water_surface_vfx_draw` skips while paused.
8. **+8 bit 2** = (`f_8048e9a0(env)` word == 0xf), env `+0x2c4` with its parent walk (0x8048e0d4..0x8048e0f0): this
   picks variation 3 over 2 in the substeps.

P is `[[sim+0x1e8]+0x150]`, a `game::gfx::WaterSurfaceSimulationParam`. Each field falls back to the `$parent` when
its flag byte is clear. The names are from `water_sim_param_fields_visit` 0x831da060 and the defaults from
`water_sim_param_ctor` 0x80fffd10. The only file of the type is
`System/GameGraphics/WaterSurfaceSimulationParam/Default.game__gfx__WaterSurfaceSimulationParam.bgyml`; it sets only
NormalHeight 100 and the Weapon fields.

| P | Name | Default | Default.bgyml |
|---|---|---|---|
| +0x38 | HeightDamping | 0.992 | |
| +0x3c | HeightDiff | 0.02 | |
| +0x40 | NormalHeight (via `f_8048e940`) | 40 | 100 |
| +0x44 | NormalOffset (int) | 1 | |
| +0x48 | SimulationSpeed | 9 | |
| +0x4c | SubStep (int) | 6 | |
| +0x50 | VelocityDamping | 0.999 | |
| +0x54 | VelocityDiff | 0.04 | |
| +0x58 | WaterDepth | 0.045 | |
| +0x5c / +0x60 / +0x64 / +0x68 | WeaponFrame (int) / WeaponIntensity / WeaponRadius / WeaponRadiusMin | 1 / 0.1 / 1 / 0.5 | 1 / 0.2 / 1 / 0.5 |

The cUBO (0x80 bytes):

| Offset | Value | HF capture |
|---|---|---|
| 0x00 / 0x04 | (new − old origin) × 16, x / z | 0 / 0 |
| 0x08 / 0x0c | origin × 16, x / z | −144 / 448 |
| 0x10 | f × (VelocityDamping − 1) + 1 | 0.9985 |
| 0x14 | f × (HeightDamping − 1) + 1 | 0.988 |
| 0x18 | f | 1.5 |
| 0x1c | NormalOffset (int) | 1 |
| 0x20 | sim `+0x1e0` (the sum of f) | 1626 |
| 0x24 | VelocityDiff | 0.04 |
| 0x28 | HeightDiff | 0.02 |
| 0x2c | 1.0 | 1 |
| 0x30 | NormalHeight × 8 | 800 |
| 0x34 | 0 | 0 |
| 0x38 | WaterDepth | 0.045 |
| 0x3c | s, the scene scale below | 10 |
| 0x40..0x4c | 0 | 0 |
| 0x50..0x6c | `scene_env_height_map_params(water y, …)`: cHeightMapParam0 / 1, as in foliage | −500, −40, 100, 0.5 / 1/900, 1/690, 100, 0 |
| 0x70 / 0x74 / 0x78 | centre.x / water y / centre.z | −0.045 / 150.61 / 36.33 |
| 0x7c | not written (stack) | 0 |

s (0x8048dc00..0x8048ddd0):
- 4.0 when the env has no resource; otherwise by the env name `f_8048d940`: HyruleField_Adult or HyruleField_Child →
  1, KakarikoVillage or Dungeon → 2, else (float) `f_8048f450(res+0x40)` (4.0 when `f_8048f3f0`'s string is empty);
- then 10 when `[g_84c9e090]` is set and its `+0x68` is nonzero.

All 32 words equal the HF blockdump (u0 0x12c181e00 at the `27e4` dispatch); the HF capture takes the 10.

**Substeps (C):** n = SubStep × (int) frame-time record +0 = 6 × 1 at the 60 Hz fixed step (record +0 = 1, as in
[fluid.md](fluid.md) "Time and step rate").

**Ripple UBOs (D):** in HF, u1 / u2 (cConstantVelocityUBO / cRippleUBO, 0x1040 bytes each) are all zero at the `27e4`
dispatch, so a scene with no disturbers binds zeros. Their writer is still U.

### Steps for the zoo

1. Make the per-view textures and the cUBO / ripple UBOs as above.
2. Run the gate each frame; the disturbance is the vfx "countup" group's draw into the current velocity texture.
3. Run the reset, the n substeps and the final pass; bind the output as `gsys_gbuffer_shadow` while the timer runs.

With no disturbers the ripple UBOs are zero; their writer is open (see "Open questions").

## The surface colour: the output's terms, measured (HF, `Land_HrlField_ZoraRiver_A_03`, FS `4618c6bbcae37d84`)

The FS's output (C, its IR) is `out.rgb = X.rgb × U.w + U.rgb`. U is `gsys_user5` (c2+0x70, the fog pre-pass's
AfterWater, #4205), which is (0, 0, 0, 1) on both rivers in both renderers (D). X is C blended with the volume fog
(the froxel samples c2+0x48 / +0x50, about 1 % here). C = A + (B − A) × t, where:

- A = R × c5 +0x1a8 + S.
- R = h × (`gsys_color_buffer` × c5 +0x80..+0x88) + c5 +0xc0 × k. `gsys_color_buffer` is c2+0xb0, the half-size
  colour #4214 (R11G11B10F), sampled at the refracted uv.
- S is the specular term: the probe cube (c2+0x98, #469) × the env factors c3 +0x400 / +0x404 × c7 +0x24.

Probe values: `%9529 / %9534 / %9539` give C; `%9504 / %9519 / %9484` give A.g, (B − A).g and S.g. The game's
values are from `debug.fsprobe` runs `water_probe_C` and `water_probe_Ag`; the reference is `verify_hf_batch15`.

| Mean over the region | Game | Zoo before | Zoo now |
|---|---|---|---|
| Output, water_right (1590, 740)–(1720, 790) | 0.131 0.160 0.195 | 0.232 0.505 0.467 | 0.056 0.073 0.114 |
| Output, water_left (190, 740)–(280, 790) | 0.135 0.140 0.144 | 0.214 0.458 0.405 | 0.071 0.083 0.120 |
| `gsys_color_buffer` under water_right | 0.052 0.040 0.030 | 0.572 1.346 1.090 | 0.036 0.027 0.018 |
| A.g / (B − A).g / S.g, water_right | 0.156 / 0.233 / 0.131 | 0.84 / 0.001 / 0.06 | 0.080 / 0.313 / 0.064 |
| A.g / (B − A).g / S.g, water_left | 0.133 / 0.246 / 0.101 | 0.83 / 0.002 / 0.05 | 0.086 / 0.276 / 0.065 |

The first operand that differed was `gsys_color_buffer`. The zoo drew the water planes' depth programs (fs
`8c76bc51`) in its main prepass. The game draws them only in `pass_fog_prepass_depth`, into its own depth target
#4196 (D: rt 32). So the zoo's river bed failed the depth test, and the half copy held the cyan clear colour. The
zoo now leaves the water draws out of the prepass (`renderer.cpp`, `Item::water`).

The next operand that differs is S, about 2× higher in the game than in the zoo on both rivers. Its factors are
S = `%8555` × cube.rgb × exp2(log2|cube.a| × c3 +0x404) × c3 +0x400 × `%8532` × `%9437`. Probes (runs
`water_probe_S1` / `_S2`) give the following region means:

| Value | water_right, game / zoo | water_left, game / zoo |
|---|---|---|
| cube.g `%8351` (c2+0x98, #469, explicit LOD) | 0.308 / 0.146 | 0.224 / 0.127 |
| cube.a `%8353` | 0.653 / 0.633 | 0.604 / 0.584 |
| `%8532` | 0.267 / 0.257 | 0.258 / 0.248 |
| `%8555` | 0.629 / 0.622 | 0.589 / 0.581 |
| `%9437` (× c7 +0x24) | 0.637 / 0.619 | 0.596 / 0.575 |

So the probe cube's colour is the operand that differs. The dumped faces differ too: at mip 0, layer 0 is game
(0.044, 0.055, 0.068) against zoo (0.090, 0.075, 0.072), and layer 1 is (0.062, 0.081, 0.091) against (0.079, 0.070,
0.074). The zoo's cube is redder and the game's bluer. The upward face, which the water reflects, is not in the
game's dump. See [frame-passes.md](frame-passes.md) W6 / W7: the zoo fills the probe cube once from its own
capture, while the game blends faces over frames.

## The surface colour draw: inputs that differ (D: `verify_hf_batch15` list 261408 draw 1 against the zoo's pass 79)

The draw is `Land_HrlField_ZoraRiver_A_04`, VS `e7d552678e8e86c2`, FS `8303d6314a008f98`. All 67 VS words and 206
of the 223 FS words are equal. The terms are from the FS's IR (C).

| Input | Game | Zoo | Term it feeds |
|---|---|---|---|
| env 0x408 | 1 | 0 | Gates the FS's own cascade lookup: without it the surface takes no sun shadow. The gate is `env 0x408 != 0` and sat(z') ≤ the slot-18 texel (`gsys_static_depth_shadow`; the 4×4 white dummy in HF, so always true) |
| env 0x40c | 1 | 0 | Gates the clustered light loop (camera block +0x940.., bank 0 +0x510): no local lights |
| env 0x3d0, 0x3d4 | 0, 0.02 | 1e30, 0 | The cloud projection's fade-in: sat((d − 0x3d0) × 0x3d4) × c3 +0x290 × (1 − `gsys_projection0`.x) |
| slot 5 `gsys_gbuffer_shadow`, env 0x290..0x29c | the sim's 256×256 image; (−0.5625, 1.75, 0.0625, 0.0625) | BlackOpaque; zeros | The ripple normal: uv = world xz × (0x298, 0x29c) − (0x290, 0x294); .y / .z perturb the normal (STOPGAP(water-sim)) |
| env 0x430..0x438, 0x70c | 0.001, 0.0005, 2; 1 | 0 | The shadow lookup's receiver offset |
| slot 11 `gsys_user5` | the fog pre-pass's second target (#4205) | BlackOpaque | out = colour × .w + .rgb. In HF the image is (0, 0, 0, 1) except 840 texels |
| c7 +0x24 | 1.00822 | 1 | A factor on the reflection term |
| env 0x284 | 1e6 | 0 | Not read by this FS's live code |
| camera block +0x3170..0x31af | uninitialised | 0 | The static shadow's matrix: the uv of the slot-18 lookup; the dummy makes it irrelevant |

The rules for the env words are in [blocks-environment.md](blocks-environment.md) ("Words only a few programs
read", and the cloud fade words). The other bindings have a counterpart in the zoo: the merge target, the three fog
volumes, the cascades, both projection textures, the probe cube, the sky LUT, the half-size colour and the linear
depth. Their contents are not compared here.

State of the game's draw: cull back (2), depth test LEQUAL-class (function 3) with depth write, no blend, colour
write mask 0xf, 4,062 indices. The zoo's trace holds no state or samplers to compare.

## Slots the surface reads that the zoo does not bind

L14 / L15 (`gsys_projection0` / `1`, view slots 7 / 8) are the env's ProjShadowA / ProjShadowB textures, written at
0x80359744 / 0x803597cc (C). In HF, id895 is `ShadowClouds.ftxb` (EnvSetParam MainField ProjShadowA) and id898
`ShadowHyrule_Child.ftxb` (HyruleField_Child ProjShadowB), read by `f_8357e250` / `f_8357f660` (C). The surface samples
them projectively (u/w, v/w). See [shadows.md](shadows.md). The zoo binds White.

## Open questions

- The consumer that keeps a 0x40000 / 0x80000 drawable out of the gbuffer, prepass, shadow and cube render jobs (the
  render-job keys' masks; `render_pass_desc_init` 0x80554440 sets masks such as 0x80000000 / 0x80000200 / 0x86800000,
  not decoded).
- The setter of item +0xb8 / +0xc8 / +0xd0 (I: the instance's `o_water_volume` / `_surface` shapes; the index counts
  match).
- The model path's parameter tables (keys 0x97ec0313, 0x3f97d6c6, …).
- The agl depth format 0x5c of the pass's depth target (the zoo uses D32F, I).
- Kokiri's primitive volumes (a cube from `g_84ca9c38` / `g_84ca9c30`): not built.
- The sim: the writer of the ripple lists `+0xe8` / `+0x1b0` (zero in HF); the setter of the gate's `+8` bit 7 (no
  `orr #0x80` store on the sim's `+8` found); the meaning of `[a1]+0x1b30` (written by `dynres_a` 0x8034def0), `[g_84c9e090]+0x68`
  and `f_8048f450`.
- Fog view `+0x8a8`'s base (I: `+0x1b0`, by the allocation order; the zoo binds set A's MulA).
