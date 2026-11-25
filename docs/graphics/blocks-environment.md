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
| 0 | 0x000 | 0x10 | raw | env_write | ambient light (type `g_84cb5788`): `color * [+0x150]`; `(0, 0, 0, 1)` without one (bytes: (0, 0, 0, 1) in both scenes) | none |
| 1 | 0x010 | 0x30 | raw | env_write | hemisphere light (type `g_84caa4c0`), below | none |
| 2 | 0x040 | 2 x 0x30 | raw | env_write | **directional lights** 0 and 1 (type `g_84caa4b8`), below | FS 0x40 (1,250), 0x50 (8,653), 0x70-0x8c (2,367); VS 0x50 |
| 3 | 0x0a0 | 4 x 0x30 | raw | env_write | 4 range-based entries (type `g_84caa4c8`), each a blend of two objects by a weight, below **W** | none |
| 4 | 0x160 | 0x0c | float3 | env_write | the hemisphere vector (`obj+0x198`), **world space**: (0, 1, 0) in both scenes; m1 +0x20 = view3x3 · m4 **C** | none |
| 5 | 0x170 | 0x0c | float3 | env_write | (bytes: world space, C) directional light 0's second per-view vector (`[obj+0x1e0][view]`): the **world-space direction the light travels**; the fragment shader lights with `L = -m5` against world-space normals **C** | FS 8,647 |
| 6 | 0x180 | 0x0c | float3 | env_write | the same for directional light 1: unit, world space; m2[1].dir = view3x3 · m6 **C** | none (VS 11) |
| 7 | 0x190 | 0x60 | float4[6] | none found | | none |
| 8 | 0x1f0 | 0x20 | raw | env_write | 32 bytes from the global `[g_84ca2bc8]+0x1a68` **W** | none |
| 9 | 0x210 | 0x4030 | raw | memcpy from the user data | 0x210-0x840: the 0x630-byte procedural environment struct; 0x840-0x4240 is not written on this path and is past the 1,824 bytes the archive declares | FS 0x210-0x714 |

### m1: the hemisphere light (0x010, 0x30 bytes)

- +0x00: `color * intensity` (float4).
- +0x10: `color2 * intensity` (float4).
- +0x20: the per-view vector `[obj+0x1b0][view]` (float3): **view space**, = view3x3 · m4 **C** (both scenes).

+0x00 and +0x10 are (0.5, 0.5, 0.5, 1) in both scenes, although the Sage Room palette's HemiLightIntensity is 0: m1
does not come from the palette's `HemiLight*` fields (I: another hemisphere light object).

### m2: the directional lights (0x040, two entries of 0x30)

The type is `g_84caa4b8`. Entry 0 is the sun (or the moon, by time of day, I).

| Offset in the entry | Contents |
|---|---|
| +0x00 | float3 direction, `[obj+0x1d0][view]`: **view space**, = view3x3 · m5 (unit) **C** |
| +0x0c | intensity (= +0x1c) **C** |
| +0x10 | `color * intensity`, float4 |
| +0x20 | `color * intensity` again (= +0x10 in both captures) **C** |

- **Shader use.** The fragment shader multiplies the lighting by +0x10.rgb (c6 80, 84, 88) and uses -m5 as the
  light's direction. **C** for the colour and, from the bytes, for the pairing: +0x00 is the view-space form of m5.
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
| 0x370-0x39c (880-924) | 0x380: the exposure (= exposure record +0x10); 0x38c: an EV; 0x384 = 2^-[0x38c]; 0x388 = [0x380]/[0x384] (bytes, both scenes; see the capture section); 884 a max clamp; 888, 892 scale and bias | C (values), I (names) |
| 0x3c8-0x3f0 (968-1004) | pairs `(start, inverse range)` applied to the view-space depth: `saturate((-z - start) * scale)`: distance fog fades. **0x3e0-0x3ec are (start, end) pairs of the sun-shadow / baked-shadow fade** (shadows.md 6a: BakeShadowStartDist, StaticDepthShadowEndDist) | C (form), I (names); C for 0x3e0-0x3ec |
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

## The light direction: world space, the direction the light travels

The fragment shader of the common opaque program (`db42548a80196b9a`, program 22248) lights in **world space**:

- **The normal.** It takes the view-space normal from the vertex stage and turns it back with the camera block's
  inverse view rows (c3 0xb0, 0xc0, 0xd0).
- **The light.** It builds `L = -m5` and `H = normalize(V + L)`, then computes `NdotL = saturate(dot(N, -m5))`
  (IR lines 2128-2170).

So m5 is the **world-space direction the light travels**: a sun straight overhead gives m5 = (0, -1, 0). **C**
(shader). The writer fills m5 from the light's second per-view array (`[obj+0x1e0][view]`). m2[0].dir comes from the
first array (`[obj+0x1d0]`) and is read by only 1,250 programs; it is the **view-space** form, `view3x3 · m5` (C, both
captures).

**Where m5 comes from:** the world's WorldParam `MainLightAzimuth` / `MainLightElevation`, as
`m5 = -normalize(sin A cos E, max(sin E, sin Emin), cos A cos E)`. This is bit-exact in both captures. Not
`dir_main.Direction`. See [sun-direction.md](sun-direction.md).

## What a static opaque model reads: the "must fill" list

The list is ranked by how many of the 9,042 Model/model fragment stages read each range (the constant-offset scan).
The roles come from the decompiled IR of `db42548a80196b9a` and `bb83f8098cd9dd77`. Anything not listed can be zero.

| Rank | Block, offset | Reads | Role | Value for one sun + constant ambient, no fog, no GI |
|---|---|---|---|---|
| 1 | c3 0x00-0x30 | 8,938 | view 3x4 | camera |
| 2 | c3 0xa0-0xe0 | 8,812 | projection row 3; inverse view | camera |
| 3 | c3 0x128, 0x12c | 8,808 | 1/render size (screen UV) | 1/w, 1/h |
| 4 | c6 0x50-0x5c | 8,653 | sun colour × intensity (light 0, +0x10) | sun RGB × intensity |
| 5 | c6 0x170-0x17c | 8,647 | m5, the sun's direction of travel (world) | normalize(sun direction of travel) |
| 6 | c3 0x230-0x298 | 8,504 | m5 projection matrices, m6 projection strengths: `shadow = sat((-z - c6[976]) * c6[980]) * m6.x * (1 - proj0.x) + m6.y * (1 - proj1.x)` **C** | **m6 = 0** (then the matrices and textures do not matter) |
| 7 | c6 0x3c8-0x3f0 (968-1004) | 8,504 | distance ranges on the view depth: `saturate((-z - start) * scale)`, and `(end - start)` | scale 0, start 1e30 (I: the sign of what each fade does is unchecked) |
| 8 | c6 0x408-0x44c | 7,634 | 0x440 (1088): the SH ambient switch (the bake/sky SH branch × 0x440, the diffuse cube × (1 - 0x440)); 0x444 (1092): `lerp(1, x, c)` (both 1 in all six captures; writers in [ambient-probe.md](ambient-probe.md) 3) | 0x440 = 0x444 = 1 with the bake and the ambient record (ambient-probe.md); 0x440 = 0 only for a zoo without them |
| 9 | c3 0x400 | 7,504 | m12: cube decode scale | 1 with a black cube, or the game's 1024/4 with a real cube |
| 10 | c6 0x610 | 7,502 | cube LOD scale **C** | mip count - 1 |
| 11 | c3 0x940-0x974 | 6,540 | m21 cluster grid | the defaults (below) |
| 12 | c6 0x700-0x714 | 6,417 | 0x710: maximum lights per tile; 0x700-0x70c: ranges and scales | 0x710 = 0; the rest 0 |
| 13 | c6 0x370-0x39c | 4,859 | 884: a floor (max) on a sampled pair; 888: a scale; 892: a bias before a saturate; 0x380 (896): **the exposure**; 0x38c: an EV e; 0x384 (900) = 2^-e; 0x388 = [0x380]/[0x384] (captured) | the Sage Room's: 0x374.. 0, 0.2, 0, then 0.125, 0.125, 1, 3 (Kokiri: 2^-8, 0.01473, 0.2651, 6.085) |
| 14 | c6 0x490-0x4ac | 4,810 | **hemisphere ambient**: `ambient = lerp(c6[0x4a0..0x4a8], c6[0x490..0x498], 0.5 + 0.5*N.y)`, times albedo **C** (form) | both = the ambient colour (sky and ground) |
| 15 | c6 0x4b0-0x4f8 | 4,272 | 1200-1212: the scale and offset of a 3D volume sample (slot 12); 1224, 1228: its weights; 1264: an offset | 0 (the sample is skipped when the program's volume flag is clear) |
| 16 | c3 0x3040-0x31b0 | 1,586-4,398 | m25 shadow block (cascades, static shadow) | 0, with the shadow textures as below |
| 17 | c6 0x220-0x228 | 2,673 | 0x220 = DirectionalLightBounceScale (the bake SH term), 0x224 = SkyLightBounceScale (the sky SH L0 × 0.2820948) ([ambient-probe.md](ambient-probe.md) 3) | the palette's values |
| 18 | c6 0x70-0x8c | 2,367 | directional light 1 (moon) | 0 |

Two storage buffers matter too (the program's storage locations; driver bank c0 +0x510 + 16·loc):

- **`gsys_view_proj_data`.** For programs with local lights, it holds the per-tile light lists the m21 grid indexes.
  Bind zeros.
- **`gsys_user1` (192 bytes): the exposure record** (see the capture section below): +0x10..+0x2c = 2^-EV; +0x30..+0x60
  the GPU's ambient SH. Fill +0x10..+0x2c with the exposure and +0x30.. with zeros, or with the Sage Room values.

### "No local lights"

- **The camera block's m21.** Use the defaults:
  - +0x00 u32 1, 1; +0x08 0, 0; +0x10 0; +0x14 1; +0x18 1;
  - +0x38 0.1; +0x40 1.0, 1.0; +0x48 u32 1, 1; +0x50 10000.0, 1.0; +0x58 1000.0, 1.0;
  - zeros elsewhere.

  That is a 1x1x1 grid with words_per_tile 0, so every fragment reads tile word 0 of `gsys_view_proj_data`.
- **The count.** With zeros there, the count is 0.
- **The clamp.** env 0x710 = 0 clamps any count to 0. The shader then computes `min(count, c6[0x710]) + 1` as its loop
  bound (I: check that one pass with a zero light record adds nothing; a zero record has zero colour).

### The rest of the environment

| Part | Value |
|---|---|
| m2[0] | direction = m5; +0x0c intensity; +0x10 and +0x20 = colour × intensity |
| m2[1], m6 | zero |
| m0, m1, m3, m4, m7, m8 | zero (the model stages do not read them) |
| the rest of m9 | zero |

c7: `p_dynamic_diffuse_ambient_intensity` and `p_dynamic_specular_ambient_intensity` scale the cube terms. With a
black cube their value does not matter; set them to 1.

## The per-view system textures

### Slot order (C)

- **The name table.** `g_84c274d0` holds 32 `{char*, u64 length}` entries.
- **The location words.** The shading-model setup (the loop at `0x8017f178`, inside the function labelled
  `vfx_boot_effect_setup`, a label that undersells it) matches each name against the program's sampler dictionary. It stores the program's
  location (a byte per stage, `0xff` none) at `table+8+4*i`.
- **The bind.** `draw_material_bind` loops over i = 0..29 (`cmp x21, #0x1e` at 0x800939ac) over the program's slot
  mask, and binds the view's handle `table[view_ctx[+0x189+16*i]]` at that location (BindTexturesDeferred, 0x80093a98).
- **The view's textures.** `system_texture_table_write` (`f_80667d20`) fills the handles from the view's 30 texture
  objects at `ctx+0x20+8*i`.

So slot *i* is name *i* of this table. Names 30 and 31 (`gsys_lightmap_diffuse`, `gsys_lightmap_specular`) are matched
but not bound by this loop.

### What each slot is

Types: the translator's descriptor for every system sampler, over 600 Model/model fragment stages and 600 vertex
stages (`texinfo`, a scratch tool on `offline.h`). "cmp" means a depth-compare sampler (Dref).

The **archive's names do not always match the use**. Slots 9, 11, 12 and 18 are used as below in the common opaque
program `db42548a80196b9a`, whatever their names say. Bind by slot and by type, and choose the neutral value by the
use.

| i | Name | Type | Use in the common opaque FS | Neutral 1x1 substitute and its effect |
|---|---|---|---|---|
| 0 | `gsys_depth_shadow` | | | 2D R32F 1.0 |
| 1 | `gsys_depth_shadow_cascade` | 2D array, cmp | sun cascades: Dref = `saturate(z)` from the cascade matrix; the result enters as `1 - r` | 4 layers D32 1.0, with the zoo's own compare sampler. Which compare value means lit is unchecked: compare ALWAYS gives r = 1; try that first |
| 2 | `gsys_depth_shadow_half` | 3D (in these programs) | a volume | 1x1x1 zero |
| 3 | `gsys_depth_shadow_quarter` | 2D | | R 1.0 |
| 4 | `gsys_static_depth_shadow` | 2D, raw | `shadow = (saturate(z) > tex.x) ? 1 : 0`, then 1 skips the cascades **C** | R32F **1.0**: not shadowed |
| 5 | `gsys_shadow_prepass` | 2D at the screen UV | `lit = min(1, x)`; .y and .w enter as `1 - v` occlusions **C** | **white**: lit, unoccluded |
| 6 | `gsys_light_prepass` | 2D | | black |
| 7 | `gsys_projection0` | 2D | `.x` at m5 rows 0-2; enters as `1 - x` times m6.x **C** | any; m6 = 0 |
| 8 | `gsys_projection1` | 2D | the same with m5 rows 3-5 and m6.y **C** | any; m6 = 0 |
| 9 | `gsys_gbuffer_albedo` | 2D at the screen UV | **water/volume depth**: .x and .y are depths compared with `-z` and `near`, .z a height (+ camera Y), .w a clamped thickness. `WaterVolumeDataDummy` sets `(50000, 50000, 0, 0)` **C** | RGBA32F **`(50000, 50000, 0, 0)`** (`WaterVolumeDataDummy`) |
| 10 | `gsys_gbuffer_normal` | 2D (VS only) | | (0.5, 0.5, 1, 0) |
| 11 | `gsys_gbuffer_emission` | 3D (in these programs) | a volume | 1x1x1 zero |
| 12 | `gsys_gbuffer_material_id` | **3D** | a volume sampled at `view_pos * c6[1212] + c6[1200..1208]` under a program flag (irradiance or fog volume, I) | 1x1x1 zero; env 1200-1212 = 0 |
| 13 | `gsys_gbuffer_shadow` | 2D (cmp in some) | | **`Black2D` `(0, 0, 0, 1)`** (dummy C in Kokiri) |
| 14 | `gsys_dynamic_reflection` | 2D | | black |
| 15 | `gsys_local_reflection` | | | black |
| 16 | `gsys_ssao` | | | white |
| 17 | `gsys_sssss` | 2D (VS) | | black |
| 18 | `gsys_color_buffer` | 2D | colour copy (refraction); in Sage binds `#2141` (960x540 R11G11B10F pre-translucent copy, distinct from post-chain pass 5's `#2092`) | black |
| 19 | `gsys_depth_buffer` | 2D | scene depth | the zoo's depth, or R32F 1.0 |
| 20 | `gsys_normalized_linear_depth` | 2D (cmp in a few) | linear depth 0..1 | R32F 1.0 |
| 21 | `gsys_half_normalized_linear_depth` | | | R32F 1.0 |
| 22 | `gsys_cube_map` | **cube** | IBL: `textureLod(cube, R, rough * c6[0x610]) * exp2(a * m12.y) * m12.x`, diffuse and specular **C** | 6 faces **black**: no IBL. Ambient then comes from the hemisphere colours (c6 0x490/0x4a0) |
| 23 | `gsys_normal_modify` | 2D at the screen UV | `max(x, y)` floored by c6[884], then + c6[892]; z * 2π an angle; w * c5[808] | zero |
| 24 | `gsys_user0` | 2D | | zero |
| 25 | `gsys_user1` | 3D | | 1x1x1 zero |
| 26 | `gsys_user2` | 2D array | | zero |
| 27 | `gsys_user3` | 3D | | 1x1x1 zero |
| 28 | `gsys_user4` | | | zero |
| 29 | `gsys_user5` | 2D | 960x540 RGBA16F render target | RGBA16F **`(0, 0, 0, 1)`** |

- **Locations against slots.** A program's sampler *location* (its c2 word `0x20+8*loc`) is not the slot: the bind
  maps slot *i* to the location of the program's sampler named *i*. `db42548a` has `gsys_shadow_prepass` (slot 5) at
  location 18.
- **Formats and samplers.** The game's own formats and samplers per slot are not decoded. The view's texture objects
  carry them (`+0x68` the texture id, `+0xf2` the sampler id, `+0xc0..+0xe6` the sampler parameters).

## Producer of the procedural struct (env m9) and the asset chain

### The producer (C)

- **`scene_env_procedural_update` (`f_80494700`, 5,131 instructions, from `scene_env_state`).** It fills the
  0x8d0-byte items at `[x19+0x990]`. The struct `S` sits at item+0x20, so env offset = `item_offset + 0x1f0`.
  - It writes from the scene's environment object (`x19`): for example, `x19+0xd58/0xd68` → S hemisphere colours
    (env 0x490/0x4a0).
  - It also reads `x19+0xc98`, the parameter object of `diag_env.c` (fields 0x880-0x9cc), `x19+0xba8`, and
    `x19+0xebc..0xec8` (→ item+0x80, env 0x270).
- **`scene_env_procedural_lights` (`f_80493480`).** It fills S from the light set at `x19+0x9a8`: each set entry is a
  directional light object, stored as `color*intensity` (`+0x128 × +0x178`) and the per-view direction
  (`[+0x1d0][view]`).

Stores found:

| Light set entry | S offset | env offset |
|---|---|---|
| `[+0x10]` | +0x350 / +0x360 | 0x560 / 0x570 (read by 2,367 programs) |
| `[+0x18]` | +0x330 / +0x340 | 0x540 / 0x550 |
| `[+0x20]` | +0x370 / +0x380 | 0x580 / 0x590 |
| `[+0x28]` | +0x390 / +0x3a0 | 0x5a0 / 0x5b0 |
| `[+0x30]` | +0xa0 / +0xb0 | 0x2b0 / 0x2c0 |
| `[+0x40]` (normalised and blended) | +0x260 / +0x270 | 0x470 / 0x480 |

`f_80494700`'s direct stores, as env offsets: 0x22c, 0x240-0x25c, 0x270, 0x280-0x284, 0x290, 0x350-0x37c (884-924),
0x3e0-0x40c, 0x440-0x44c (the 1088 blend), 0x490-0x4a8 (hemisphere), 0x4b0-0x4fc (volume and 1264), 0x5c0-0x5d4,
0x5f0-0x60c, 0x7f0-0x83c.

### The assets (C for the file contents)

1. **`gsys/EnvSetParam/Dungeon`** is only references:
   - its parent is MainField;
   - Bloom, ColorCorrect, DoF, LocalExposure, Shadow, ShadowPrePass, Sky (`agl/SkyParam/MainField`);
   - Light = `gsys/ModelSceneGIParam/Common`;
   - EnvSet = `gsys/EnvObjSetMgrParam/Main`;
   - EnvObj = `agl/EnvObjMgrParam/{Main, Visualize, Snapshot}`;
   - ProjShadowA = the ShadowClouds texture.
2. **`agl/EnvObjMgrParam/Main`** lists the light objects: `dir_main`, `dir_chara`, `dir_chara_sub`,
   `dir_chara_field_obj`, `cloud_proj` (Projector), `dir_chara_item`, `dir_chara_item_sub`, `dungeon_hemi`,
   `dir_static_shadow`, `dir_add_spec`.
   - `dir_main`: DiffuseColor (1.302, 0.945, 0.654), Intensity 41.27, Direction (-0.3975, -0.6179, -0.6784),
     ViewCoordinate false.
   - `dungeon_hemi`: Sky (1, 1, 1), Ground (0, 0, 0), Intensity 0.
   These static values are overridden per frame by the palette below.
3. **The per-room palette** `Pack/EnvPalette.pack` → `WorldMgr/ResEnvPalette/SageRoom.game__wm__ResEnvPalette`
   (parent `Parent_Dungeon`). The Chamber of Sages values:

| Field | Value |
|---|---|
| BgDifColor | (0.714, 0.918, 1.0), with BgDifUseTemperature and BgDifTemperature 7500 K: the main light's colour |
| BgDifIntensity | 18.0 |
| ExposureValue | 3.0 (IsExposureLow) |
| AmbientIntensity | 1.0 |
| HemiLightColorTop / Bottom | 0 / 0 |
| HemiLightIntensity | 0 |
| FogColor | (0, 0.023, 0.052, a 0.7) |
| FogStart / FogEnd | 20 / 101.85 |
| SpecularIntensity | 1 |
| AddSpecLightIntensity | 0.4 |
| CubeMapAmbientColor | white |
| SkyCubeMapCoef | 1 |
| VolumeFog | on, two layers (densities 7 / 1.5) |
| Bloom | 0.15 at threshold -0.4 |
| WhiteBalanceTemperature | 6000 |

   The whole file is in `tools/dump/block_layouts.json` (`palette_sage_room`). `Pack/DungeonRoomEnvParam.pack` holds 5
   room-type overrides (Scorching, HotSpot, Cold, SandStorm, KokiriForest); none for the Sage room.

### The palette object's field offsets (C)

`f_834552c0` is the ResEnvPalette's field visitor: name → getter `x0+off`, with a parent fallback. For example:

| Field | Offset | Field | Offset |
|---|---|---|---|
| ExposureValue | +0x10c | FogEnd | +0x124 |
| BgDifColor | +0x60 | FogStart | +0x128 |
| BgDifIntensity | +0x70 | HemiLightColorBottom | +0x12c |
| BgDifTemperature | +0x74 | HemiLightColorTop | +0x13c |
| FogColor | +0x114 | HemiLightIntensity | +0x14c |
| AmbientIntensity | +0x5c | SpecularIntensity | +0x218 |
| CubeMapAmbientColor | +0x9c | | |

All 83 are in the JSON (`env_palette_fields`).

### Not established

The step palette → scene environment object (`x19+0xd58...`, `+0xc98`) → S, field by field. The time-of-day
interpolation and the wm environment manager are not followed. So the zoo cannot yet turn a palette into env bytes
mechanically.

Recipe meanwhile:

- sun direction from the WorldParam ([sun-direction.md](sun-direction.md), C), with colour = BgDifColor (or a 7500 K blackbody) × BgDifIntensity;
- hemisphere colours = HemiLightColorTop/Bottom × HemiLightIntensity (0 here);
- fog off.

All of this is I until the chain is read.

## Checked against captured bytes (`debug.blockdump=1500`, Sage Room and Kokiri)

Runs `work/oot/runs/blocks_sage` (zoo_static) and `blocks_kokiri` (kokiri_outdoor), present 1500. The environment block
is the 0x4240-byte c6 bound by the most draws (308 in the Sage Room). The Sage Room's whole 0x840 bytes are in
`block_layouts.json` → `reference_sage_room.environment_0x000_0x840` (checked word for word). Bytes past 0x840 are
zero.

**Confirmed (C), both scenes unless named:**

| Field | What the bytes show |
|---|---|
| m0 | (0, 0, 0, 1): no ambient light object |
| m1 | +0x00 = +0x10 = (0.5, 0.5, 0.5, 1); +0x20 = view3x3 · m4 (view space) |
| m4 | (0, 1, 0): the hemisphere's world axis |
| m2[0] | dir = view3x3 · m5, unit; +0x0c intensity = +0x1c = +0x2c; +0x20 = +0x10 |
| m2[0], Sage Room | dir (0, -0.985, -0.174); intensity 2.25; colour × intensity (2.191, 2.227, 2.646) |
| m5 | unit, world space, the direction the light travels: (0, -1, 0) Sage Room, (0.284, -0.775, -0.565) Kokiri |
| m2[1], m6 | m2[1].dir = view3x3 · m6, unit; intensity 0 in both |
| m3 | the four entries are `0..0, +0x1c = 1, +0x24 = 1`: no range light in either scene (the layout is not checked) |
| 0x210 | the camera's world position (= the inverse view's translation exactly) |
| 0x610 | 7 (the cube has 8 mips) |
| 0x710 | u32 1000 |

**Against the Sage Room palette** (`block_layouts.json` → `palette_sage_room`):

- sun intensity 2.25 = BgDifIntensity 18 × 0.125; Kokiri (KokiriForest_Night) settles it: 4480 × env 0x384 =
  66.0061, so the intensity is scaled by 0x384 (2^-EV'), not 0x380 (C).
- the sun colour is (0.974, 0.990, 1.176) = (colour × intensity) / 2.25, **not** BgDifColor (0.714, 0.918, 1.0): the
  palette has BgDifUseTemperature on at 7500 K, and the colour is the Planckian-locus white at 7500 K as linear sRGB
  at Y = 1 (C, error 1.5e-6; [palette-chain.md](palette-chain.md)).
- m1 is 0.5 grey although HemiLightIntensity is 0 (see m1).
- the hemisphere ambient colours at 0x490, 0x4a0 are 0, matching HemiLightIntensity 0.
- 0x4c0 = (75, 75, 75, 1) and 0x4e0 = 300 x4: CausticsIntensity 75 and CausticsReflectionIntensity 300 (so the slot 12
  volume is the caustics volume, I).
- 0x640-0x690, sky fog: 1/15000 (SfParam_far) at 0x640, 15 (attenuation) 0x660, 2.4 (horizontal) 0x664, AfParam 1.6 at
  0x670 and 2 at 0x678, 0.7 (FogColor.a) at 0x67c, FogColor rgb (0, 0.023, 0.052) at 0x680.
- 0x3c8: (22.5, 25.0, 0, inf); FogStart 20 / FogEnd 101.85 do not appear there (I).

**Other m9 values:** 0x220 (1, 1); 0x230 a position near Link's ((0.09, 100.15, 0), w 1.17: the player or focus, I);
0x440 = 1.0 (ambient/IBL blend), 0x444 = 1.0.

**The exposure words (correction).** The earlier reading "0x380 = 0x384 = 2^-EV, 0x38c = EV" holds only in the Sage
Room, where everything is 0.125. Kokiri shows:

| env offset | Sage Room | Kokiri | Reading |
|---|---|---|---|
| 0x380 | 0.125 | 0.003906 (2^-8) | the exposure: = exposure record +0x10 in both |
| 0x384 | 0.125 | 0.01473 | 2^-[0x38c] |
| 0x388 | 1.0 | 0.2651 | [0x380] / [0x384] |
| 0x38c | 3.0 | 6.085 | an EV (the palette's ExposureValue in the Sage Room; in Kokiri not 8) |

So c6 900 (0x384) is not "the probe SH weight", but it is also not the applied exposure in general. The producer
(`exposure_env_set`) and the adaptation of EV' are in [palette-chain.md](palette-chain.md): 0x380 = 2^-ExposureValue,
0x38c = EV' (ExposureValue plus the palette's bake-light / shadow corrections times GPU-measured averages), 0x384 =
2^-EV', and the sun's intensity is BgDifIntensity × 2^-EV' (C, both captures). A zoo filling a
fixed exposure E with EV e = -log2(E) sets 0x380 = 0x384 = E, 0x388 = 1, 0x38c = e (what the Sage Room shows).

**`gsys_user1` is the exposure record** (192 B bound, `exposure_light_readback`'s +0xc0 block; one address in both
scenes):

| Offset | Sage Room | Kokiri |
|---|---|---|
| +0x00..+0x0c | 0 | 0 |
| +0x10..+0x2c | **0.125** x8 | 2^-8 x8 |
| +0x30..+0x6c | ambient SH, 4 float4 (0.056, 0.183, 0.488, 0), ... | (0.264, 0.598, 1.099, 0), ... |
| +0x80 | (0.0328, 0.0586, 0.0981, 0.0554) | (0.0071, 0.0127, 0.0056, 0.0102) |
| rest | 0 | 0 |

That the Model shaders read +0x30..+0x60 as ambient and divide by the exposure is from the shader reading, not the
bytes (I). The tonemap's k is 1 in both captures (C), so the HDR target is already exposed.

**The system textures both captures bind.** The full lists are in `block_layouts.json` →
`system_textures.observed_sage_room` / `observed_kokiri`, and each slot has a one-line `observed`. The table is after
this one.

**The Sage Room** (NVN formats):

| Slot | Texture | NVN format | Sampler |
|---|---|---|---|
| cube | 128x128x6, 8 mips | 0x3f R11G11B10F | trilinear |
| cascade | 1600x1600x3 | 0x32 D16 | compare (cmp 1, func 4), border 1 |
| static shadow | 4096x4096 | 0x0a R32F | border 1 |
| depth | 1920x1080 | 0x34 D32F | |
| linear depth | | 0x0a R32F | |
| projection0 | 1024x1024 BC4 ShadowClouds | | |
| projection1, normal_modify, gbuffer_albedo, user2 | 4x4 dummies (RGBA8 / RGBA32F) | | |
| shadow_prepass | 1920x1080 | RGBA8 | |
| gbuffer_material_id | 512x512x64 3D | 0x3d RGB10A2 | |
| depth_shadow_half, gbuffer_emission, user3 | 128x72x96 3D froxel volumes | R11G11B10F / R16F | |
| user1 | 64x64x64 BC4 3D (noise) | | |

### Both captures, per slot

Method: the drawlog lines at present 1500, with the `drawlog+` continuation lines joined per thread. A texture word at
`c2+off` is sampler location `(off-0x20)/8`, which maps to a sampler name through the program's reflection, matched on
its stage code hashes. Script: `work/handover/tools/systex.py <run>` / `systex_obs.py`. Formats are NVNformat
values. Samplers: min 5 = linear-mip-linear, 3 = linear-mip-nearest, 1 = linear, 0 = nearest; wrap 1 repeat,
5 clamp to border, 7 clamp to edge. "written" is the bridge's write record: A render target, C copy, T CPU upload,
S asset, *never* = no draw or copy wrote it (compute writes are not tracked). **C** for format, size, target and
sampler in every row. The contents are **unconfirmed** wherever the texture is never written: the bridge has no texture-content dump.
The dummies' contents come from the code (texture-fallback.md).

| i | Name | Sage Room | Kokiri | Sampler | Neutral (I unless marked) |
|---|---|---|---|---|---|
| 0 | depth_shadow | - | - | | not sampled |
| 1 | depth_shadow_cascade | 1600x1600x3 D16 2D array (A) | same | lin-mip-lin, border/border/edge, **compare LEQUAL**, border 1 | D16 cleared to 1.0 with the same LEQUAL sampler: every Dref <= 1 passes (C for the sampler; that 1 means lit is I) |
| 2 | depth_shadow_half | 128x72x96 R11G11B10F 3D (never) | same | linear, edge, lod 0 | zero (a compute froxel volume) |
| 3 | depth_shadow_quarter | 480x270 R11G11B10F (A) | same | lin-mip-lin, edge | |
| 4 | static_depth_shadow | 4096² R32F (never), border 1 | 4096² D32F (A); a D16 with LEQUAL compare in 3 draws | lin-mip-lin, border/border/edge, border 1 | 1.0 (far: not shadowed) |
| 5 | shadow_prepass | 1920x1080 RGBA8 (A) | same | lin-mip-lin, edge | white |
| 6 | light_prepass | - | - | | not sampled |
| 7 | projection0 | ShadowClouds 1024² BC4, 11 mips (S); dummy A in 7 draws | same | lin-mip-nearest, repeat | any; m6 = 0 |
| 8 | projection1 | dummy A | KokiriForest_shadow_leaves 2048² BC4 (S), clamp to edge; or dummy A | | any; m6 = 0 |
| 9 | gbuffer_albedo | dummy E (RGBA32F 4x4); dummy A in 7 draws | 480x270 RGBA32F (A) | lin-mip-lin, edge | (50000, 50000, 0, 0): WaterVolumeDataDummy |
| 10 | gbuffer_normal | - | - | | not sampled |
| 11 | gbuffer_emission | 128x72x96 R11G11B10F 3D (never) | same | linear, edge, lod 0 | zero |
| 12 | gbuffer_material_id | 512x512x64 RGB10A2 3D (A), the same image in both | same | linear, **repeat**, lod 0 | zero, with env 1200-1212 = 0 |
| 13 | gbuffer_shadow | - | dummy C | lin-mip-lin, edge | Black2D (0,0,0,1) (I, see below) |
| 14-16 | dynamic/local_reflection, ssao | - | - | | not sampled |
| 17 | sssss | - | dummy C, or 512x512 RGBA16F (A, border 0) | | black |
| 18 | color_buffer | 960x540 R11G11B10F (A; Sage `#2141`, pre-translucent copy; post-chain pass 5 writes `#2092` separately for DOF) | same | linear, edge | black |
| 19 | depth_buffer | 1920x1080 D32F (A, C) | same | **nearest**, edge | the zoo's depth |
| 20 | normalized_linear_depth | 1920x1080 R32F (A) | same | linear, edge | R32F 1.0 |
| 21 | half_normalized_linear_depth | - | - | | not sampled |
| 22 | cube_map | 128² cube R11G11B10F, 8 mips (A) | same | lin-mip-lin, edge | black |
| 23 | normal_modify | dummy B | 480x270 RGBA8 (A) | lin-mip-lin, edge | zero |
| 24 | user0 | 256² RGBA16F (A) | same | lin-mip-lin, edge | zero |
| 25 | user1 | 64x64x64 BC4 3D | same | lin-mip-lin, repeat | zero |
| 26 | user2 | dummy D (RGBA8 4x4 2D array) | R16 1360x1000x8 2D array (S), border 0 | lin-mip-lin | zero |
| 27 | user3 | 128x72x96 R16F 3D (never) | same | linear, edge, lod 0 | zero |
| 28 | user4 | - | - | | not sampled |
| 29 | user5 | 960x540 RGBA16F (A) | same | lin-mip-lin, edge | RGBA16F (0,0,0,1) |

The dummies are 4x4 CPU uploads the engine binds where a feature is off. The same image appears in several slots.
Four of them are agl primitive textures, the fifth is the water-volume dummy (texture-fallback.md, section 4; the
fills are C, the match I):

- A: 0x63571800, RGBA8 (image #11): White2D, (1,1,1,1);
- B: 0x63571a00, RGBA8: Zero2D, (0,0,0,0);
- C: 0x41cb1a00, RGBA8 (image #6): Black2D, (0,0,0,1);
- D: 0x41cb1c00, RGBA8, 2D array: Black2DArray, (0,0,0,1);
- E: 0x125f71e00, RGBA32F: WaterVolumeDataDummy, every texel (50000, 50000, 0, 0).

So the "Neutral" column above should follow these where a dummy is bound. gbuffer_shadow (Kokiri, dummy C) reads
black (0,0,0,1), not white. gbuffer_albedo (Sage Room, dummy E) reads (50000, 50000, 0, 0), not zero.

## Gaps

- **The palette → struct mapping** (see above). Old leads:
  - the items `[obj+0x990]` (0x8d0 bytes);
  - `scene_env_state` (0x8049465c) and `f_80494700` (+0x48c0) index the same array;
  - `diag_env.c` names the environment parameter object `[[[0x84c9e740]]+0x1e8]+0xc98`.
- The light classes' names (RTTI ids `g_84caa4b8`, `g_84caa4c0`, `g_84caa4c8`, `g_84cb5788`) and which asset fields
  feed `+0x128`, `+0x150`, `+0x178` and the per-view arrays.
- The roles of the slots not used by the common program (0, 2, 3, 6, 10, 11, 13-17, 21, 24-29).
- `f_83485280`: not covered by this pass. (c12/c15 are the context and environment blocks: [sky.md](sky.md).)
- The site that scales the sun's intensity by 2^-EV' (the relation is C from the bytes, see palette-chain.md).
