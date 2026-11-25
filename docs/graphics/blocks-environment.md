# Environment block: writers the zoo does not reproduce

The environment block `gsys_environment` is the Model programs' fragment c6 (c4 in Foliage mesh stages). The archive
declares 1,824 bytes; the game binds 16,960. The layout, the writer of each member, the procedural struct's defaults,
the system texture slots and the captured reference words are in
[`tools/dump/block_layouts.json`](../../tools/dump/block_layouts.json). The zoo generates its offsets from that file
(`zoo/render/gen_layouts.py`) and fills the block in `BlankScene::environment` (`zoo/render/scene_inputs.cpp`).

The zoo writes only the main light, the exposure words, the shadow, ambient, fog and sky-fog words, and the hemisphere
colours. This page gives the game's writers for the rest: the light objects, the procedural struct's light set, and
the system texture binding.

Marks: C = read in the code or the bytes; W = writer read, no shader check; I = inferred; U = unknown.

## Where the block lives (C)

- The pipeline object holds `[+0x590]` environment blocks of 0xc8 bytes at `[+0x598]`. Each is an
  `agl::UniformBlock` with two copies, made in `ubo_view_env_blocks_create` 0x80c5b2b0. The last member's size comes
  from the creation config (`[cfg+0x10]` → `pipe+0x5d4`): 0x4030 for the 16,960-byte block.
- The block's own fields: +0x88 a short; +0x90 the user data pointer; +0x98 the user data size; +0xa0 a fill delegate
  (`g_84c29820`, default slot 0 `f_835c3bc0`, a bare `ret`).
- `ubo_env_user_data_set` 0x80dd9020 `(pipe, index, ptr, size)` installs the user data;
  `ubo_env_user_data_set_all` 0x80dd9060 broadcasts it to every pipeline. Both callers (`texdata_model_procedural`
  0x80ddbae0, `f_80dd91f0` 0x80dd96c4) pass the 0x630-byte procedural struct at item+0x20 (or +0x18) of the 0x8d0-byte
  items at `[scene+0x990]`. `f_80dd9970` sets its defaults.

## Recipe: `ubo_env_block_write` 0x808a3050

`ubo_env_block_write(pipe, index)` fills one block on its first bind each frame:

1. Look up the light objects by type in the pipeline's light set `[pipe+0x518]`.
2. Write members 0-6 and 8 from them (below).
3. Call the delegate at +0xa0.
4. Copy `[+0x98]` bytes from `[+0x90]` into member 9 (env 0x210..0x840: the procedural struct).

The light objects share this layout (W):

| Field | Contents |
|---|---|
| +0x60 | enabled byte (1) |
| +0x128 | colour, float4 |
| +0x150 | second colour, or the intensity in the ambient class |
| +0x178 | intensity |
| +0x198; +0x1a8 / +0x1b0 | vector; count / per-view array (hemisphere class) |
| +0x1c8 / +0x1d0, +0x1d8 / +0x1e0 | two per-view float3 arrays (directional class) |

`math_vec4_scale(color, intensity)` gives `color.rgba × intensity`.

| Member | Offset | Light type | Written value | Zoo |
|---|---|---|---|---|
| m0 | 0x000 | `g_84cb5788` (ambient) | colour × [+0x150]; (0, 0, 0, 1) with no object | writes (0, 0, 0, 1) |
| m1 | 0x010 | `g_84caa4c0` (hemisphere) | +0x00 colour × intensity, +0x10 colour2 × intensity, +0x20 `[obj+0x1b0][view]` (view space = view3x3 · m4) | not written |
| m2 | 0x040 | `g_84caa4b8` (directional), two entries | +0x00 `[obj+0x1d0][view]` (view space), +0x0c intensity, +0x10 and +0x20 colour × intensity. With no light, the direction defaults to `g_84c9e518` and the colour is not written | entry 0 only |
| m3 | 0x0a0 | `g_84caa4c8` (range), four entries | each blends two objects by w: +0x00 colour·(1 − w) + colour'·w (+0x178 scaled), +0x10 a normalised float3, +0x1c −start / (end − start), +0x20 1 / (end − start), +0x24 a weighted +0x158 | not written |
| m4 | 0x160 | hemisphere | `obj+0x198`, world space | not written |
| m5 | 0x170 | directional 0 | `[obj+0x1e0][view]`, world-space travel direction | written |
| m6 | 0x180 | directional 1 | the same for light 1 | not written |
| m8 | 0x1f0 | — | 32 bytes from `[g_84ca2bc8]+0x1a68` | not written |

The Model fragment stages read only m2 and m5 (and VS m6). Captured values for the unwritten members, both scenes: m1
+0x00 = +0x10 = (0.5, 0.5, 0.5, 1) although the Sage Room's HemiLightIntensity is 0 (I: another hemisphere object);
m4 = (0, 1, 0); m2[1] and m6 intensity 0; m3 entries all zero but +0x1c = +0x24 = 1.

## Recipe: the procedural struct's light set

`scene_env_procedural_lights` 0x80493480 fills the struct S (env = S + 0x210) from the light set at `scene+0x9a8`.
Each entry is a directional light object, stored as colour × intensity (+0x128 × +0x178) and the per-view direction
`[+0x1d0][view]` (C):

| Light set entry | S offset | env offset | Zoo |
|---|---|---|---|
| [+0x10] | +0x350 / +0x360 | 0x560 / 0x570 (read by 2,367 programs) | not written |
| [+0x18] | +0x330 / +0x340 | 0x540 / 0x550 | written: (1, 1, 1, 1) and the main light's view direction |
| [+0x20] | +0x370 / +0x380 | 0x580 / 0x590 | not written |
| [+0x28] | +0x390 / +0x3a0 | 0x5a0 / 0x5b0 | not written |
| [+0x30] | +0xa0 / +0xb0 | 0x2b0 / 0x2c0 | not written |
| [+0x40] (normalised and blended) | +0x260 / +0x270 | 0x470 / 0x480 | not written |

- The Sage Room's 0x540 = (1, 1, 1, 1) is U: the light object's colour and intensity writer is not found.
- `agl/EnvObjMgrParam/Main` names the light objects: `dir_main`, `dir_chara`, `dir_chara_sub`,
  `dir_chara_field_obj`, `cloud_proj` (projector), `dir_chara_item`, `dir_chara_item_sub`, `dungeon_hemi`,
  `dir_static_shadow`, `dir_add_spec`. Their static values (for example `dir_main` Intensity 41.27) are overridden by
  the palette each frame. Which object sits in which light set entry is U.

`scene_env_procedural_update` 0x80494700 stores directly, as env offsets: 0x22c, 0x240-0x25c, 0x270, 0x280-0x284,
0x290, 0x350-0x37c, 0x3e0-0x40c, 0x440-0x44c, 0x490-0x4a8, 0x4b0-0x4fc, 0x5c0-0x5d4, 0x5f0-0x60c, 0x7f0-0x83c. The
sources it reads: the scene's environment object (for example `scene+0xd58` / `+0xd68` → env 0x490 / 0x4a0),
`[scene+0xc98]` (the sky, fields 0x880-0x9cc), `scene+0xba8`, and `scene+0xebc..+0xec8` (→ env 0x270).

Captured words the zoo does not produce: 0x230 a position near Link's ((0.09, 100.15, 0), w 1.17; I: the player or
focus); env 0x2a0-0x2ac, 0x490-0x4bc and 0x730-0x7a0 change every frame (time-of-day colours and wind, I).

## System texture binding (C)

The zoo binds system textures by sampler name. The game binds by slot:

1. `g_84c274d0` holds 32 `{char*, u64 length}` names.
2. The shading-model setup (the loop at 0x8017f178, inside `vfx_boot_effect_setup`) matches each name against the
   program's sampler dictionary and stores its location byte per stage (0xff none) at `table+8+4*i`.
3. `draw_material_bind` loops i = 0..29 (`cmp x21, #0x1e` at 0x800939ac) over the program's slot mask and binds
   `table[view_ctx[+0x189+16*i]]` at that location (0x80093a98).
4. `system_texture_table_write` 0x80667d20 fills the handles from the view's 30 texture objects at `ctx+0x20+8*i`.

Names 30 and 31 (`gsys_lightmap_diffuse`, `gsys_lightmap_specular`) are matched but not bound by this loop. The view's
texture objects carry their formats and samplers (+0x68 texture id, +0xf2 sampler id, +0xc0..+0xe6 sampler
parameters); those are not decoded. The captured formats, sizes and samplers per slot are in the JSON
(`system_textures.observed_*`).

## Open questions

- The light classes' names (`g_84caa4b8`, `g_84caa4c0`, `g_84caa4c8`, `g_84cb5788`), and which asset fields feed
  +0x128, +0x150, +0x178 and the per-view arrays.
- Member 7 (0x190, float4[6]): no writer found.
- The roles of the system texture slots the common opaque program does not use (0, 2, 3, 6, 10, 11, 13-17, 21, 24-29).
