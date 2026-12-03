# Environment block: what is not in libs

How the block is filled each frame is in [gsys: environment](../../libs/docs/gsys-environment.md). The code is
`gsys::UpdateSceneEnv`. This page keeps the parts that are still engine code, values seen in captures, and the
`STOPGAP` sources. The block's layout is in [`tools/dump/block_layouts.json`](../../tools/dump/block_layouts.json).

Marks: C = read in the code or the bytes; I = inferred; U = unknown. `[x]` is the pointer at x; `b[x]` a byte.
env X is an offset in the block. S is the procedural struct (env X = S + X − 0x210). G = `[[g_84c9e740]]`, and
"scene" is `[G+0x1e8]`. W is the world manager's environment object + 0x10.

## Where the block lives

A pipeline holds `[+0x590]` blocks of 0xc8 bytes at `[+0x598]` (`ubo_view_env_blocks_create` 0x80c5b2b0). The archive
declares 1,824 bytes; the game binds 16,960 (0x4030 bytes of it for the last member). `ubo_env_user_data_set` 0x80dd9020
puts the 0x630-byte procedural struct (item + 0x20) into a block; `ubo_env_user_data_set_all` 0x80dd9060 does all.

## `ubo_env_block_write` 0x808a3050 (engine code)

Runs at a block's first bind in a frame. It writes members 0 to 6 and 8 from the light objects, calls the block's
callback (default does nothing), then copies the procedural struct into member 9 (env 0x210..0x840). A light object
holds: enabled +0x60, colour +0x128, second colour or intensity +0x150, intensity +0x178, vector +0x198, per-view
directions +0x1d0 (view space) and +0x1e0 (world).

| Member | env | Light type | Value |
|---|---|---|---|
| m0 | 0x000 | ambient `g_84cb5788` | colour × +0x150; (0, 0, 0, 1) without an object |
| m1 | 0x010 | hemisphere `g_84caa4c0` | colour × intensity, second colour × intensity, the per-view vector |
| m2 | 0x040 | directional `g_84caa4b8`, two | direction (view), intensity, colour × intensity twice |
| m3 | 0x0a0 | range `g_84caa4c8`, four | two objects blended; +0x1c = −start / (end − start), +0x20 = 1 / (end − start) |
| m4 | 0x160 | hemisphere | world vector |
| m5, m6 | 0x170, 0x180 | directional 0, 1 | world travel direction |
| m8 | 0x1f0 | none | 32 bytes from `[g_84ca2bc8]+0x1a68` |

Model fragment shaders read only m2 and m5 (the vertex stage m6). m7 (0x190) has no writer found. Captured: m1 both
colours (0.5, 0.5, 0.5, 1), m4 (0, 1, 0), m2[1] and m6 intensity 0, m3 all zero but +0x1c = +0x24 = 1.

## Recipe: the procedural struct's light set

The light set (`RmScene::lights`, `[scene+0x9a8]`) is filled by `env_light_set_fill` 0x8049c200 and used by
`gsys::UpdateProceduralLights`. Which light takes which slot is in
[gsys: lights](../../libs/docs/gsys-lights.md).

### The slot rule

A slot takes object i of the directional range of the list `[[mgr+0x3af8]]`: i = 0..3 at +0x00..+0x18, 4 at +0x30, 5 at
+0x20, 6 at +0x28, 7 at +0x38, 8 at +0x40. Objects from 3 on need a cast. The hemisphere range then fills +0x58 on.
Callers: `texdata_model_procedural` 0x80ddba54, `env_static_shadow_update` 0x8049a7e0. The list's order as object names
is I (the hemisphere `dungeon_hemi` is left out). The scene files add one projector each.

Captured words that agree: HF 0x550 = (0, −1, 0) is `dir_chara_field_obj`'s direction, 0x580 = 10 is `dir_chara_item`'s
intensity, 0x5a0 = 1.5 `dir_chara_item_sub`'s; Deku 0x480 is `dir_add_spec`'s direction, 0x560 is
(0.05, 0.05, 0.05, 0) because `dir_chara_sub`'s alpha is 0.

### STOPGAP(light-palette-intensity)

- `env_chara_light_apply` 0x803dfa90 stores the intensity (+0x178) of lights 1 to 3 = palette value 7 + k × curve(r).
  The curve is CharaLightAutoExposureCurve (evaluated by `f_8064a130`); r comes from the analyzer +0x2f8..+0x304. All
  captures imply a factor of 1 (I).
- `dir_add_spec`: `scene_env_wm_apply` 0x803dacf8 stores palette value 0xa, or the override's.
- With an override palette, `env_chara_light_apply_override` 0x803e5420 runs instead (table 0x83f38344).

### STOPGAP(add-spec-blend)

env 0x480 = normalise(lerp(d_main, d_add, `[scene+0x1530]`)), or d_add alone in mode 1 or 6, or the override direction
(code: `UpdateProceduralLights`). The writer of `[scene+0x1530]` is U. The fields have 0, Deku has d_add.

## Words only a few programs read

Land_HrlField_FarWheat reads env 0x210, 0x280, 0x284, 0x390..0x3ac, 0x408, 0x40c, 0x430..0x43c, 0x700..0x70c. 0x408
and 0x40c are bits 41 and 40 of `[scene+0xe20]`; their setters are U. The draws' c3 +0x3170..+0x31a8 words hold stale
bytes and are not inputs. Other words are in [shadows](shadows.md) STOPGAP(shadow-env-words).

Hyrule Field, captured: 0x210 (−0.045, 152.0, 28.33, 1), 0x284 1e6, 0x390 (−500, −40, 100, …) and (1/900, 1/690, 100, …),
0x408 and 0x40c both 1, 0x430 (0.001, 0.0005, 2, 0).

## Recipe: the player and wind words

Code: `RmItem::playerPosition` to `windDirection`, `timeHours` to `unkBc`, stored by `UpdateSceneEnv` from the scene and
G. What is still engine or game code:

- **The fluid's words** env 0x240..0x25c: `fluid_update` 0x8048b8a0 writes `[scene+0xb68]`+0x2860..+0x287c at its end:
  the old grid ints / N (V+0x15e0, +0x15e4, saved at the start), 1 / N, the old grid centre y, the area record's +0x18,
  0, 0, 0. N is 32, or 64 with bit 23 of fluid +8. It writes nothing unless fluid+0x30 == 1. See [fluid](fluid.md).
- **The clock.** scene+0xeb4 = (wm+0x864) / 3600, stored by `scene_env_wm_apply` 0x803dd124.
- **G+0x2a8** (env 0x23c): `player_param_env_words_set` 0x80a634d0 stores word 0 of the PlayerGameParam sub-struct
  +0x3d0 (`f_80621d80`). It is PlayerHeight (I: it alone equals 1.17 for the child and 1.68 for the adult). The
  registration that names +0x3d0 is U.
- **G+0x29c..+0x2b0**: `f_832c4c40` (vtable, 0x84bc1db8) copies the player actor's +0x31c..+0x324 (I; written by
  `actor_pose_from_matrix` 0x80156ae0) and a word at P+0x188c, P = `[[O+0x270]+0x358]`. P's class is U. The watch also
  saw `f_80d465e0` write the position; the store is in a callee (U).

### The wind words

`f_803e9130` runs on the wind object W' = `[[[g_84c9e898]]+0x578]`. It moves the speed W'+0x1320 towards virtual +0x138,
by at most −0.05 to +0.02 per update, and takes the direction from virtual +0x140. Both go to scene+0xdf8 and
+0xdec..+0xdf4.

- Direction (`wind_direction_get` 0x803e9970): W'+0xe94 when W'+0xe80 bit 0 is set, else W'+0xea0.
- Speed (`wind_speed_get` 0x803e9ad0): W'+0xe90 when ≥ 0, else g₁ + W'+0xec4 · (g₂ − g₁), where gᵢ is
  `wind_gust_speed`(S = W'+0xe78, p, dᵢ), d₁ = W'+0xeac, d₂ = W'+0xeb8. p is a camera position (I).
- `wind_gust_speed` 0x803e9b40(S, p, d), with v = S+0x14 and t = S+0x10:
  1. a = clamp(v / 15), φ = −0.022295 (d.x p.x + d.z p.z) + 7t.
  2. A = S+0x240[i], B = S+0x340[i], i = trunc(63a) (0 above 63); Δ = 1.6129 (B − A).
  3. f = 1. If Δ > 0.01: g = 1.4285714 clamp(a − 0.3); h = clamp(2 min(a, 1 − a));
     q = clamp(0.48387 (0.23333 h (1 − h cos 4πφ cos 6πφ cos 10πφ) + g (1 + 0.6 g sin 14πφ sin 6πφ sin 10πφ)));
     f = (q − 1.6129 A) / Δ.
  4. Result v (0.7 + 0.3 (f + (1 − f) clamp(v − 15))).

U: the writers of S+0x10, +0x14, the two 64-entry tables and W'+0xe80..+0xec4, and the position p.

## Recipe: the wet, cloud-fade and caustics words

`UpdateSceneEnv` writes env 0x370..0x37c, 0x3d0..0x3d4 and 0x4b0..0x4f0. Game code gives the scene's values:

- env 0x370 = palette value 0x5e (RainExposureRate), 0x374 = 0x7e (HumidityWetRatio), stored by `scene_env_wm_apply`
  (0x803de1d4, 0x803dd058). It also stores the blend weight scene+0xdd4 = min(2 × value 0x65, 1). Kokiri's 0.4 matches
  `Kokiri.game__wm__ResWeatherInfluenceParam` (I: how weather enters is not read).
- env 0x4f0 = `[[scene+0xc60]+0x29c]`; 0 in all captures. Its source is not read.

Captured Kokiri / Deku / HF: 0x370 0.4 / 0 / 0; 0x374 0.5 / 0 / 0; 0x378 0.2; 0x3d0 10 / 0 / 0; 0x3d4 0.05 / inf / 0.02;
0x4b0 (1.694, 8.469, 1.694); 0x4c0 150000 / 130 / 1e6; 0x4cc 1 / 0 / 1; 0x4d0 (−0.381, −1.906, 0.381); 0x4e0
1 / 300 / 150000. The caustics clock at present 1500: 1524.5, 1513.4, 1531.5. The scene scale `[scene+0xe5c]` went
1.0 → 0.75 (frames 7–13) → 1.0; its writer `scene_resolution_update` 0x831f3f48 takes 0.5 or 0.75 by
`[scene+0xe20]` & 0x18, else `dynres_config_update`'s float when `[scene+0xe2c]` bit 3 is set (that bit is set when byte 4
of its return is 0). `[scene+0xe50]` is not named.

**What the Model shader does with them** (FS `96f6b8e9adb4ffe1`, C for the reads):

1. wet = sat(max(max(0, s × c5[0x328]), max(m, env 0x374)) + env 0x37c); m is a sampled pair's maximum, s a sample.
2. When c5[0x324] ≠ 0 the albedo moves toward a darker copy by sat((wet − 0.45) / 0.55).
3. env 0x378 scales s × c5[0x328]. The tunnel wall's c5 has 0x324 = 0.775, 0x328 = 1.

The old renderer's and the game's vertex paths of the tunnel wall differ (VS `59a6bbb603ae0214`, task and mesh
`98a50f9353dce7ec`); their N·L inputs were not compared (U).

## System texture slots

`g_84c274d0` holds 32 names; the loop at 0x8017f178 (in `vfx_boot_effect_setup`) matches them to a program's samplers.
`draw_material_bind` binds slots 0 to 29 (0x800939ac); names 30 and 31 (`gsys_lightmap_*`) are matched but not bound by
it. `system_texture_table_write` 0x80667d20 fills the handles from the view's 30 texture objects (ctx+0x20 + 8i). Formats
and sizes seen are in the JSON (`system_textures.observed_*`).

### Recipe: slot 26 `gsys_user2` is the scene height map (C)

- `scene_height_map_load` 0x80843bd0: takes the stage's HeightMapParam (the first up the chain with +0x3c5 bit 0) and
  requests its `FtxbName` texture into `[scene+0xbe0]`+0x10 (+0xa bit 0 set).
- `view_system_slots_env_write` 0x803503c0 writes slot 26 per view (0x8035054c): that texture, else `[g_84ea1ba8+0x20]`.
- HF: `HyruleField_Child`, 1800 × 1380, 8 layers, R16_UNORM, sampler 405 (min 5, mag 1, wrap 5, border 0). The water sim
  reads the same handle. The Sage Room binds Black2DArray.
- Slot 25 (`gsys_user1`) is noise generator 1's 3D texture ([foliage](foliage.md)).

## Recipe: env 0x2d0..0x7a8, field by field

Written by `UpdateSceneEnv` (fields of `RmItem`): 0x2d0..0x34f (the water types' table), 0x350..0x37c, 0x3c0..0x45c,
0x490..0x4fc, 0x5c0..0x5d4, 0x5e0..0x638, 0x640..0x68c, 0x700..0x70c, 0x7e0 on. Lights: 0x2b0, 0x470, 0x540..0x5b0.
By game code (`scene_env_wm_apply`), from W:

| env | Source |
|---|---|
| 0x490..0x4ac | palette colours 0x72 and 0x73 × value 0x74 (× 2^−EV' with flag 0x75), through scene+0xd58 (0x803dab88) |
| 0x4f4 | palette value 0x3a (SSRIntensityScale, I) through scene+0xeb0 |
| 0x3c0, 0x3c4 | WorldParam StaticDepthShadowClampMin, ClampMax through scene+0x1508; Kokiri sets 0.1, 0.05 is the default (I) |
| 0x720..0x76f | 0x50 bytes of W+0xa08 |
| 0x770 | the clock in seconds / 86400, skipped when b`[W+0x850]` == 1 |
| 0x780..0x788 | W+0xb7c..+0xb84, with scene+0xe20 bit 1 (I: a second sky direction) |
| 0x790..0x7ac | W+0x9e0, +0x9f0, +0x9f4, +0x9e4, +0x9e8, +0x9f8, +0x9fc, +0x9ec |

U: the writers of W+0x9e0..+0xa57 and +0xb7c..+0xb84; env 0x450 (`[scene+0x1534]`, 1 in Kokiri and Deku); 0x500 and
0x508 (Kokiri 1 and −0.5); 0x710 (1000); 0x518, 0x520, 0x538, 0x53c (HF 0.5, 1.05, 0.001, 20).

Captured: 0x350 (0.235273, 0.0586068, 0.0618838), 0x360 2; HF 0x2d0 (0.3385, 0.0651, 0.0091), 0x300 (15, 15). Run
requests A23 and G3 in [run-requests](run-requests.md); A23's writer question is answered for 0x2d0 by
`UpdateSceneEnv`, which fills it from the water fogs.

## Open questions

- The light classes' names (the four `g_84ca*` ids) and which asset fields feed the light objects.
- The system slots the common opaque program does not use: 0, 2, 3, 6, 10, 11, 13–17, 21, 24, 27–29.
