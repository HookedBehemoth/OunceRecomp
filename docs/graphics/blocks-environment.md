# Environment block: what is not in libs

How the block is filled each frame is in [gsys: environment](../../libs/docs/gsys-environment.md): `gsys::UpdateSceneEnv`
(`gsys_Env.h`; `RmItem` item +X is env +X + 0x1f0), `WorldEnv::Apply` (`gsys_WorldEnv.h`,
`scene_env_wm_apply`), the block's light members `gsys_EnvBlock.h` (`ubo_env_block_write`), the character lights
`gsys_CharaLight.cpp`, the fluid's words `gsys_Fluid.h`. This page keeps facts the code does not hold and open
questions. The block's layout is in [`tools/dump/block_layouts.json`](../../tools/dump/block_layouts.json).

Marks: C = read in the code or the bytes; I = inferred; U = unknown. `[x]` is the pointer at x; `b[x]` a byte.
env X is an offset in the block. G = `[[g_84c9e740]]`, and "scene" is `[G+0x1e8]`. W is the world manager's environment
object + 0x10.

## The block's light members

Model fragment shaders read only m2 and m5 (the vertex stage m6). m7 (env 0x190) has no writer found. The archive
declares 1,824 bytes; the game binds 16,960 (0x4030 bytes of it for the last member).

## Recipe: the procedural struct's light set

The light set (`RmScene::lights`, `[scene+0x9a8]`) is filled by `env_light_set_fill` 0x8049c200 (engine code) and used by
`gsys::UpdateProceduralLights`. Which light takes which slot is in [gsys: lights](../../libs/docs/gsys-lights.md).

### The slot rule

A slot takes object i of the directional range of the list `[[mgr+0x3af8]]`: i = 0..3 at +0x00..+0x18, 4 at +0x30, 5 at
+0x20, 6 at +0x28, 7 at +0x38, 8 at +0x40. Objects from 3 on need a cast. The hemisphere range then fills +0x58 on.
Callers: `texdata_model_procedural` 0x80ddba54, `env_static_shadow_update` 0x8049a7e0. The list's order as object names
is I (the hemisphere `dungeon_hemi` is left out). The scene files add one projector each.

## Words only a few programs read

Land_HrlField_FarWheat reads env 0x210, 0x280, 0x284, 0x390..0x3ac, 0x408, 0x40c, 0x430..0x43c, 0x700..0x70c. 0x408
and 0x40c are bits 41 and 40 of `[scene+0xe20]`; their setters are U. The draws' c3 +0x3170..+0x31a8 words hold stale
bytes and are not inputs. Other words are in [shadows](shadows.md) STOPGAP(shadow-env-words).

## Recipe: the player and wind words

Stored by `UpdateSceneEnv` from the scene and G. What is still game code:

- **G+0x2a8** (env 0x23c): `player_param_env_words_set` 0x80a634d0 stores word 0 of the PlayerGameParam sub-struct
  +0x3d0 (`f_80621d80`). It is PlayerHeight (I: it alone equals 1.17 for the child and 1.68 for the adult). The
  registration that names +0x3d0 is U.
- **G+0x29c..+0x2b0**: `f_832c4c40` (vtable, 0x84bc1db8) copies the player actor's +0x31c..+0x324 (I; written by
  `actor_pose_from_matrix` 0x80156ae0) and a word at P+0x188c, P = `[[O+0x270]+0x358]`. P's class is U. The watch also
  saw `f_80d465e0` write the position; the store is in a callee (U).

### The wind words

`f_803e9130` (engine code) runs on the wind object W' = `[[[g_84c9e898]]+0x578]`. It moves the speed W'+0x1320 towards
virtual +0x138, by at most −0.05 to +0.02 per update, and takes the direction from virtual +0x140. Both go to
scene+0xdf8 and +0xdec..+0xdf4.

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

`UpdateSceneEnv` and `WorldEnv::Apply` write them. Kokiri's 0.4 at env 0x370 (RainExposureRate) matches
`Kokiri.game__wm__ResWeatherInfluenceParam` (I: how weather enters is not read).

**What the Model shader does with them** (FS `96f6b8e9adb4ffe1`, C for the reads):

1. wet = sat(max(max(0, s × c5[0x328]), max(m, env 0x374)) + env 0x37c); m is a sampled pair's maximum, s a sample.
2. When c5[0x324] ≠ 0 the albedo moves toward a darker copy by sat((wet − 0.45) / 0.55).
3. env 0x378 scales s × c5[0x328]. The tunnel wall's c5 has 0x324 = 0.775, 0x328 = 1.

## System texture slots

`g_84c274d0` holds 32 names; the loop at 0x8017f178 (in `vfx_boot_effect_setup`) matches them to a program's samplers.
`draw_material_bind` binds slots 0 to 29 (0x800939ac); names 30 and 31 (`gsys_lightmap_*`) are matched but not bound by
it. The handles come from the view's 30 texture objects (ctx+0x20 + 8i; `system_texture_table_write`, now
`hr_host_spine_system_textures_write`). Formats and sizes seen are in the JSON (`system_textures.observed_*`).

Slot 26 `gsys_user2` is the scene height map (C): `scene_height_map_load` 0x80843bd0 takes the stage's HeightMapParam
(the first up the chain with +0x3c5 bit 0) and requests its `FtxbName` texture into `[scene+0xbe0]`+0x10;
`view_system_slots_env_write` 0x803503c0 binds it per view, else `[g_84ea1ba8+0x20]`. HF: `HyruleField_Child`, 1800 ×
1380, 8 layers, R16_UNORM. Slot 25 (`gsys_user1`) is noise generator 1's 3D texture ([foliage](foliage.md)).

## Recipe: env 0x2d0..0x7a8, field by field

The fields are `RmItem`'s (`UpdateSceneEnv`) and `WorldEnv::Apply`'s. Still U: the writers of W+0x9e0..+0xa57 (the
weather, `WorldEnvWeather`) and +0xb7c..+0xb84; env 0x450 (`[scene+0x1534]`, 1 in Kokiri and Deku); 0x500 and 0x508
(Kokiri 1 and −0.5); 0x710 (1000); 0x518, 0x520, 0x538, 0x53c (HF 0.5, 1.05, 0.001, 20).

## Open questions

- The light classes' names (the four `g_84ca*` ids) and which asset fields feed the light objects.
- The system slots the common opaque program does not use: 0, 2, 3, 6, 10, 11, 13–17, 21, 24, 27–29.
