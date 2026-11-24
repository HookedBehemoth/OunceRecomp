# The environment block (`gsys_environment`)

This page gives the layout of the environment block, the program's fragment c6 (c4 in Foliage mesh stages). The
archive declares 1,824 bytes; the game binds 16,960. The page also says what a blank zoo scene should put in each
part, and which of the 30 per-view system textures a model draw samples. The same layout is in
[`tools/dump/block_layouts.json`](../../tools/dump/block_layouts.json). The marks are those of
[blocks-camera.md](blocks-camera.md): **C** confirmed, **W** writer read but no shader check, **I** inferred.

## Where it lives and who writes it

- **The blocks.** The pipeline object (the views' owner, see the camera page) holds `[+0x590]` environment blocks of
  0xc8 bytes each at `[+0x598]`.
  - Each is an `agl::UniformBlock` with two copies, made in `ubo_view_env_blocks_create` (`f_80c5b2b0`).
  - The last member's size comes from the creation parameters (`[cfg+0x10]` → `pipe+0x5d4`). It is 0x4030 for the
    16,960-byte block the census measured.
- **The block's own fields.** Beyond the UniformBlock:
  - `+0x88`: a short;
  - `+0x90`: a user data pointer;
  - `+0x98`: the user data size;
  - `+0xa0`: a fill delegate, `g_84c29820`, whose default slot 0 `f_835c3bc0` is a bare `ret`.
- **The writer.** `ubo_env_block_write` (`f_808a3050`, `x0` the pipeline, `w1` the block index) fills one block on
  its first bind each frame. It does three things:
  - it looks up light objects by type in the pipeline's light set `[pipe+0x518]`;
  - it writes members 0-6 and 8;
  - it calls the delegate, then copies `[+0x98]` bytes from `[+0x90]` into member 9.
- **The user data.** It is installed by `ubo_env_user_data_set` (`f_80dd9020`, `(pipe, index, ptr, size)`) and its
  broadcast to every pipeline, `ubo_env_user_data_set_all` (`f_80dd9060`).
  - Both callers (`texdata_model_procedural` 0x80ddbae0 and `f_80dd91f0` 0x80dd96c4) pass a **0x630-byte struct**:
    item+0x20 (or +0x18) of the 0x8d0-byte items at `[obj+0x990]`.
  - It is initialised by `f_80dd9970`.
  - So member 9's first 0x630 bytes are that struct: the procedural environment (fog, sky, ambient and probe
    parameters). Its per-frame producer is not found yet (see Gaps).

The light objects share a layout:

| Field | Contents |
|---|---|
| `+0x60` | an "enabled" byte (1) |
| `+0x128` | colour, float4 |
| `+0x150` | second colour, float4, or the intensity in the ambient class |
| `+0x178` | intensity |
| `+0x198`, `+0x1a8` / `+0x1b0` | vector, count / per-view array (hemisphere class) |
| `+0x1c8` / `+0x1d0`, `+0x1d8` / `+0x1e0` | two per-view float3 arrays (directional class) |

`math_vec4_scale(color, intensity)` gives `color.rgba * intensity`.

## Layout

The layout comes from the member list in `f_80c5b2b0` (types, counts and sizes stored directly, the same layout
arithmetic as the camera block). **C** for the offsets: 10 members, ending at 0x4240 = 16,960.

The "Reads" column counts the fragment stages of the 9,019 Model/model programs that bind the block, at constant
offsets (the vertex stages, 1,535, are noted where they read).

| m | Offset | Size | Type | Writer | Contents | Reads |
|---|---|---|---|---|---|---|
| 0 | 0x000 | 0x10 | raw | env_write | ambient light (type `g_84cb5788`): `color * [+0x150]`; `(0, 0, 0, 1)` without one **W** | none |
| 1 | 0x010 | 0x30 | raw | env_write | hemisphere light (type `g_84caa4c0`), below | none |
| 2 | 0x040 | 2 x 0x30 | raw | env_write | **directional lights** 0 and 1 (type `g_84caa4b8`), below | FS 0x40 (1,250), 0x50 (8,653), 0x70-0x8c (2,367); VS 0x50 |
| 3 | 0x0a0 | 4 x 0x30 | raw | env_write | 4 range-based entries (type `g_84caa4c8`), each a blend of two objects by a weight, below **W** | none |
| 4 | 0x160 | 0x0c | float3 | env_write | the hemisphere vector (`obj+0x198`) **W** | none |
| 5 | 0x170 | 0x0c | float3 | env_write | directional light 0's second per-view vector (`[obj+0x1e0][view]`); the fragment shader lights with `-m5` against view-space normals, so it is the view-space direction (I) | FS 8,647 |
| 6 | 0x180 | 0x0c | float3 | env_write | the same for directional light 1 | none (VS 11) |
| 7 | 0x190 | 0x60 | float4[6] | none found | | none |
| 8 | 0x1f0 | 0x20 | raw | env_write | 32 bytes from the global `[g_84ca2bc8]+0x1a68` **W** | none |
| 9 | 0x210 | 0x4030 | raw | memcpy from the user data | 0x210-0x840: the 0x630-byte procedural environment struct; 0x840-0x4240 is not written on this path and is past the 1,824 bytes the archive declares | FS 0x210-0x714 |

### m1: the hemisphere light (0x010, 0x30 bytes)

- +0x00: `color * intensity` (float4).
- +0x10: `color2 * intensity` (float4).
- +0x20: the per-view vector `[obj+0x1b0][view]` (float3).

**W**

### m2: the directional lights (0x040, two entries of 0x30)

The type is `g_84caa4b8`. Entry 0 is the sun (or the moon, by time of day, I).

| Offset in the entry | Contents |
|---|---|
| +0x00 | float3 direction, `[obj+0x1d0][view]` |
| +0x0c | intensity |
| +0x10 | `color * intensity`, float4 |
| +0x20 | `color * intensity` again |

- **Shader use.** The fragment shader multiplies the lighting by +0x10.rgb (c6 80, 84, 88) and uses -m5 as the
  light's direction. **C** for the colour, **W** for the direction pairing.
- **Without a light.** The direction defaults to `g_84c9e518`, and the colour is not written.

### m3: the range entries (0x0a0, four entries of 0x30)

Each entry blends two objects with a weight w:

| Offset in the entry | Contents |
|---|---|
| +0x00 | float4 `color*(1-w) + color'*w` (`+0x178` scaled) |
| +0x10 | normalised float3 |
| +0x1c | `-start/(end-start)` |
| +0x20 | `1/(end-start)` |
| +0x24 | a weighted scalar (`+0x158`) |

**W**

### m9: the procedural environment

Fragment-shader uses (`db42548a80196b9a`, `0ec1a5c374593fda`, `bb83f8098cd9dd77` decompiled with the translator), as
offsets from the block start:

| Offset | Use | Mark |
|---|---|---|
| 0x220 (struct +0x10), 0x224 | scaled by 0.2820948 = SH Y00: the ambient's SH L0 scale and band | I |
| 0x2d0 + 32*i (struct +0xc0, 5 entries of 32 bytes) | the only **dynamically indexed** range: per-entry u32 and u32x2 at +0, +8, +0x10. `f_80dd9970` zeroes +0xc0..+0x160 | C (indexing), I (meaning) |
| 0x370-0x39c (880-924) | 900 (0x384) is a common multiplier of the lighting terms; 884 a max clamp; 888, 892 scale and bias | I |
| 0x3c8-0x3f0 (968-1004) | pairs `(start, inverse range)` applied to the view-space depth: `saturate((-z - start) * scale)`: distance fog fades | C (form), I (names) |
| 0x408-0x44c (1032-1100) | 1088 (0x440) is a blend weight for the ambient and IBL term, also `1 - w` with c7 `p_dynamic_diffuse_ambient_intensity` | I |
| 0x490-0x4f8 (1168-1272) | sky or fog colour lerps (`a + t*(b-a)` over 1168..1192) and a fog colour scale and bias (1200-1212, 1264) | I |
| 0x610 (1552) | the `gsys_cube_map` sample's LOD bias/maximum: `textureLod(cube, dir, roughness * c6[0x610])` | C |
| 0x700-0x714 (1792-1808) | 1792/1796 a range pair; 1800, 1804 scales; 1808 a **u32 maximum light count** that clamps the tile's count | C (1808) |

The struct's defaults (`f_80dd9970`, offsets in the struct, env = +0x210):

- +0xc0..+0x160 zero;
- +0x2f0: `0, 0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 1, 1, 1, 1` (16 words, `f_80dd99f0`);
- +0x400 0, +0x408 0, +0x430 0.0005 and 0.00005, +0x440 1;
- +0x450 1, 1;
- +0x460 1;
- +0x468 1;
- +0x470 1, 1;
- +0x478 1.

### What changes every frame (the census's 17 ranges)

| Range | Contents |
|---|---|
| 0x30-0x70 | the hemisphere's per-view vector (m1+0x20) and directional light 0 (m2[0]) |
| 0x180-0x18c | m6, directional light 1's view vector |
| 0x2a0-0x2ac, 0x490-0x4bc, 0x730-0x7a0 | the procedural struct's +0x90, +0x280..+0x2ac and +0x520..+0x590: time-of-day colours and wind (I) |

## Neutral values for a blank scene

The zoo can light a model with one sun and a constant ambient:

| Part | Value |
|---|---|
| m2[0] | direction = the zoo's sun (world, I); +0x0c intensity; +0x10 and +0x20 = colour × intensity |
| m5 | `view3x3 * sun_direction`: the vector the shader negates is the direction the light travels, so a light from above gives m5.y < 0 (I: check the sign on the first picture) |
| m2[1], m6 | zero |
| m0, m1, m3, m4, m7, m8 | zero (the model stages do not read them) |
| m9 | the struct's defaults, with the overrides below |

The overrides in m9:

- **No local lights:** 0x710 (u32) = 0. The 1x1x1 grid in the camera block, with a zero tile buffer, then reads no
  light.
- **No distance fog:** each (start, scale) pair at 968-1004 = (1e30, 0), which gives a factor of 0.
- **Cube LOD:** 0x610 = the cube map's mip count - 1.
- **Ambient:** 0x220/0x224 = 1 (I).

## The per-view system textures

`draw_material_bind` (`f_8008fc00`) binds a table of 30 handles per view, filled by `f_80667d20`
(engine-materials.md §5). The slot order in that table is not decoded here. The archive names each sampler a program
takes. The table counts the Model/model programs (of 23,346) that sample each one, and gives a neutral substitute and
what the shader then computes (I unless marked):

| Sampler | Programs | What it is | Neutral substitute |
|---|---|---|---|
| `gsys_gbuffer_albedo` | 15,170 | G-buffer albedo, sampled at the fragment's screen UV (light pre-pass and forward materials) | the scene's own albedo target, or 1x1 mid-grey |
| `gsys_projection0` / `1` | 14,923 | projection textures (cloud or projector shadows), sampled `.x` at m5's projective UV **C** | 1x1 white R8: a factor of 1 |
| `gsys_cube_map` | 12,813 | the environment cube for IBL, sampled with an explicit LOD (env 0x610), decoded with the camera block's m12 **C** | a 1x1x6 cube of the ambient colour |
| `gsys_static_depth_shadow` | 8,413 | the baked static shadow map | 1x1 depth = far (a compare result of lit) |
| `gsys_shadow_prepass` | 7,631 | the screen-space shadow mask of the shadow pre-pass | 1x1 white |
| `gsys_normal_modify` | 6,949 | a screen-space normal-modification target | 1x1 (0.5, 0.5, 1) or zero, as the shader's decode expects (unchecked) |
| `gsys_gbuffer_material_id` | 6,789 | G-buffer material id | 1x1 zero |
| `gsys_depth_shadow_cascade` | 5,309 | the sun cascades (array) | 1x1x4 depth = far |
| `gsys_depth_buffer` | 4,697 | the scene depth | the zoo's depth, or 1x1 far |
| `gsys_gbuffer_emission` | 3,030 | G-buffer emission | 1x1 black |
| `gsys_depth_shadow_half` | 3,030 | half-resolution shadow | 1x1 far / white |
| `gsys_user0`..`5` | 184-3,888 | per-pass user textures (terrain, deformable) | 1x1 zero |
| `gsys_normalized_linear_depth` | 1,640 | linear depth, 0..1 | 1x1 1.0 |
| `gsys_half_normalized_linear_depth` | | the same at half resolution | 1x1 1.0 |
| `gsys_sssss` | 783 | screen-space subsurface scattering | 1x1 black |
| `gsys_color_buffer` | 522 | a copy of the scene colour (refraction) | the zoo's colour copy, or 1x1 black |
| `gsys_depth_shadow_quarter` | 270 | quarter-resolution shadow | 1x1 far / white |
| `gsys_gbuffer_shadow` | 261 | G-buffer shadow | 1x1 white |
| `gsys_dynamic_reflection` | 36 | dynamic reflection | 1x1 black |
| `gsys_gbuffer_normal` | 12 | G-buffer normal | 1x1 (0.5, 0.5, 1) |
| `gsys_light_prepass` | | light pre-pass accumulation | 1x1 black |

What a model draw then needs to be lit on a blank scene:

- a material whose program has fog and dynamic shadows on or off as the bfres says (the options are static in the
  program);
- the sun (m2[0], m5);
- the ambient (cube map, env 0x220, c7 ambient intensities = 1);
- every shadow texture at "lit" and both projection textures white.

`bake0` and `bake1` (the material's own baked lighting maps) belong to the material, not to this table. A blank
scene keeps the bfres's textures there.

## Gaps

- **The per-frame producer of the 0x630-byte procedural struct**, and its mapping from EnvSetParam / EnvPalette /
  `GameScene.genvb` parameters. Leads:
  - the items `[obj+0x990]` (0x8d0 bytes);
  - `scene_env_state` (0x8049465c) and `f_80494700` (+0x48c0) index the same array;
  - `diag_env.c` names the environment parameter object `[[[0x84c9e740]]+0x1e8]+0xc98`.
- The light classes' names (RTTI ids `g_84caa4b8`, `g_84caa4c0`, `g_84caa4c8`, `g_84cb5788`) and which asset fields
  feed `+0x128`, `+0x150`, `+0x178` and the per-view arrays.
- m5's sign convention and the world/view split between m2.dir and m5, to be checked against a capture.
- The slot index of each system texture in `f_80667d20`'s table, their formats and their samplers.
- Sky blocks c12/c15 (`sky_inscatter_ubo_write`), skeleton palette details, the exposure record (`+0xc0`, 0x90 bytes)
  and `f_83485280`: not covered by this pass.
